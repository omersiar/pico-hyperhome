#include "awa_receiver.h"

#include <algorithm>

namespace esphome::hyperhdr_awa {

namespace {

/// HyperSerialPico's ROUND_DIVIDE(x, 0xFF): round half up, saturating at 255.
inline uint8_t scale_channel(uint8_t factor, uint8_t value) {
  const uint32_t scaled = (static_cast<uint32_t>(factor) * value + 127) / 255;
  return scaled > 255 ? 255 : static_cast<uint8_t>(scaled);
}

inline uint8_t subtract_saturating(uint8_t lhs, uint8_t rhs) { return lhs > rhs ? lhs - rhs : 0; }

}  // namespace

void AwaReceiver::reset() {
  this->state_ = State::HEADER_A;
  this->version2_ = false;
  this->version3_ = false;
  this->crc_ = 0;
  this->count_ = 0;
  this->led_count_ = 0;
  this->led_index_ = 0;
  this->pixel_index_ = 0;
  this->fletcher1_ = 0;
  this->fletcher2_ = 0;
  this->fletcher_ext_ = 0;
  this->position_ = 0;
  this->color_ = AwaColor{};
}

void AwaReceiver::init_(uint8_t count_hi) {
  this->led_index_ = 0;
  this->pixel_index_ = 0;
  this->count_ = static_cast<uint16_t>(count_hi) * 0x100;
  this->crc_ = count_hi;
  this->fletcher1_ = 0;
  this->fletcher2_ = 0;
  this->fletcher_ext_ = 0;
  this->position_ = 0;
}

void AwaReceiver::compute_crc_(uint8_t count_lo) {
  this->count_ = static_cast<uint16_t>(this->count_ + count_lo);
  this->crc_ ^= count_lo ^ 0x55;
}

void AwaReceiver::add_fletcher_(uint8_t value) {
  this->fletcher1_ = static_cast<uint16_t>((this->fletcher1_ + value) % 255);
  this->fletcher2_ = static_cast<uint16_t>((this->fletcher2_ + this->fletcher1_) % 255);
  this->fletcher_ext_ = static_cast<uint16_t>((this->fletcher_ext_ + (value ^ this->position_++)) % 255);
}

uint8_t AwaReceiver::extended_fletcher_() const {
  return this->fletcher_ext_ != 0x41 ? static_cast<uint8_t>(this->fletcher_ext_) : 0xAA;
}

AwaEvent AwaReceiver::feed(uint8_t input) {
  switch (this->state_) {
    case State::HEADER_A:
      // Assume the legacy v1 header until the third byte tells us otherwise.
      this->version2_ = false;
      this->version3_ = false;
      if (input == 'A')
        this->state_ = State::HEADER_w;
      return AwaEvent::NONE;

    case State::HEADER_w:
      if (input == 'w')
        this->state_ = State::HEADER_a;
      else if (input == 'W')
        this->state_ = State::HEADER_W;
      else
        this->state_ = State::HEADER_A;
      return AwaEvent::NONE;

    case State::HEADER_W:
      if (input == 'a') {
        this->state_ = State::HEADER_HI;
        this->version3_ = true;
      } else {
        this->state_ = State::HEADER_A;
      }
      return AwaEvent::NONE;

    case State::HEADER_a:
      if (input == 'a') {
        this->state_ = State::HEADER_HI;
      } else if (input == 'A') {
        this->state_ = State::HEADER_HI;
        this->version2_ = true;
      } else {
        this->state_ = State::HEADER_A;
      }
      return AwaEvent::NONE;

    case State::HEADER_HI:
      this->init_(input);
      this->state_ = State::HEADER_LO;
      return AwaEvent::FRAME_STARTED;

    case State::HEADER_LO:
      this->compute_crc_(input);
      this->state_ = State::HEADER_CRC;
      return AwaEvent::NONE;

    case State::HEADER_CRC: {
      if (this->crc_ == input) {
        const uint32_t leds = static_cast<uint32_t>(this->count_) + 1;
        if (leds > this->max_leds_) {
          this->led_count_ = static_cast<uint16_t>(leds > 0xFFFF ? 0xFFFF : leds);
          this->state_ = State::HEADER_A;
          return AwaEvent::FRAME_DROPPED;
        }
        this->led_count_ = static_cast<uint16_t>(leds);
        this->state_ = State::RED;
        return AwaEvent::NONE;
      }

      const bool is_command = this->count_ == AWA_MAGIC_COUNT && (input == AWA_MAGIC_INFO || input == AWA_MAGIC_STATISTICS);
      this->state_ = State::HEADER_A;
      if (is_command)
        return input == AWA_MAGIC_INFO ? AwaEvent::INFO_REQUEST : AwaEvent::STATISTICS_REQUEST;
      return AwaEvent::NONE;
    }

    case State::RED:
      this->color_.r = input;
      this->add_fletcher_(input);
      this->state_ = State::GREEN;
      return AwaEvent::NONE;

    case State::GREEN:
      this->color_.g = input;
      this->add_fletcher_(input);
      this->state_ = State::BLUE;
      return AwaEvent::NONE;

    case State::BLUE:
      this->color_.b = input;
      this->add_fletcher_(input);
      if (this->version3_) {
        this->state_ = State::EXTRA_COLOR_BYTE_4;
        return AwaEvent::NONE;
      }
      return this->emit_pixel_(false);

    case State::EXTRA_COLOR_BYTE_4:
      this->color_.w = input;
      this->add_fletcher_(input);
      return this->emit_pixel_(true);

    case State::VERSION2_GAIN:
      this->incoming_calibration_.gain = input;
      this->add_fletcher_(input);
      this->state_ = State::VERSION2_RED;
      return AwaEvent::NONE;

    case State::VERSION2_RED:
      this->incoming_calibration_.red = input;
      this->add_fletcher_(input);
      this->state_ = State::VERSION2_GREEN;
      return AwaEvent::NONE;

    case State::VERSION2_GREEN:
      this->incoming_calibration_.green = input;
      this->add_fletcher_(input);
      this->state_ = State::VERSION2_BLUE;
      return AwaEvent::NONE;

    case State::VERSION2_BLUE:
      this->incoming_calibration_.blue = input;
      this->add_fletcher_(input);
      this->state_ = State::FLETCHER1;
      return AwaEvent::NONE;

    case State::FLETCHER1:
      this->state_ = input == static_cast<uint8_t>(this->fletcher1_) ? State::FLETCHER2 : State::HEADER_A;
      return AwaEvent::NONE;

    case State::FLETCHER2:
      this->state_ = input == static_cast<uint8_t>(this->fletcher2_) ? State::FLETCHER_EXT : State::HEADER_A;
      return AwaEvent::NONE;

    case State::FLETCHER_EXT: {
      const bool valid = input == this->extended_fletcher_();
      this->state_ = State::HEADER_A;
      if (!valid)
        return AwaEvent::NONE;
      if (this->version2_ && this->incoming_calibration_ != this->calibration_)
        this->calibration_ = this->incoming_calibration_;
      return AwaEvent::FRAME_READY;
    }
  }

  this->state_ = State::HEADER_A;
  return AwaEvent::NONE;
}

AwaEvent AwaReceiver::emit_pixel_(bool has_white) {
  if (has_white) {
    if (!this->rgbw_)
      this->color_.w = 0;  // 4th byte only meaningful for RGBW strips / APA102 brightness
  } else if (this->rgbw_) {
    this->convert_rgb_to_rgbw_();
  }

  this->pixel_index_ = this->led_index_++;
  if (this->led_index_ < this->led_count_) {
    this->state_ = State::RED;
  } else if (this->version2_) {
    this->state_ = State::VERSION2_GAIN;
  } else {
    this->state_ = State::FLETCHER1;
  }
  return AwaEvent::PIXEL;
}

void AwaReceiver::convert_rgb_to_rgbw_() {
  // Port of HyperSerialPico's ::rgb2rgbw(): white is the minimum of the calibrated channels, the white
  // contribution is subtracted from RGB and the white channel itself is scaled by the gain calibration.
  const AwaCalibration &cal = this->calibration_;
  const uint8_t red = scale_channel(cal.red, this->color_.r);
  const uint8_t green = scale_channel(cal.green, this->color_.g);
  const uint8_t blue = scale_channel(cal.blue, this->color_.b);
  const uint8_t white = std::min(red, std::min(green, blue));

  this->color_.r = subtract_saturating(this->color_.r, scale_channel(cal.red, white));
  this->color_.g = subtract_saturating(this->color_.g, scale_channel(cal.green, white));
  this->color_.b = subtract_saturating(this->color_.b, scale_channel(cal.blue, white));
  this->color_.w = scale_channel(cal.gain, white);
}

}  // namespace esphome::hyperhdr_awa
