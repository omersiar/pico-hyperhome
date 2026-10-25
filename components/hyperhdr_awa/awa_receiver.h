#pragma once

#include "awa_protocol.h"

namespace esphome::hyperhdr_awa {

/**
 * Byte-at-a-time state machine for the AWA serial protocol.
 *
 * This class is free of any ESPHome or hardware dependency so it can be unit tested on a host and reused
 * for other transports. It is a direct port of HyperSerialPico's frame state machine (include/framestate.h
 * and include/main.h), including its Fletcher checksum quirks.
 *
 * Usage: call feed() for every received byte and react to the returned event. When PIXEL is returned, the
 * colour of pixel_index() is valid. When FRAME_READY is returned the whole frame was received correctly.
 */
class AwaReceiver {
 public:
  enum class State : uint8_t {
    HEADER_A,
    HEADER_W,
    HEADER_w,
    HEADER_a,
    HEADER_HI,
    HEADER_LO,
    HEADER_CRC,
    RED,
    GREEN,
    BLUE,
    EXTRA_COLOR_BYTE_4,
    VERSION2_GAIN,
    VERSION2_RED,
    VERSION2_GREEN,
    VERSION2_BLUE,
    FLETCHER1,
    FLETCHER2,
    FLETCHER_EXT,
  };

  /// Drop any partially received frame and wait for the next header.
  void reset();

  /// Consume one byte from the serial stream.
  AwaEvent feed(uint8_t byte);

  /// True when the strip has a dedicated white channel; enables RGB->RGBW conversion for v1/v2 frames.
  void set_rgbw(bool rgbw) { this->rgbw_ = rgbw; }
  bool is_rgbw() const { return this->rgbw_; }

  /// Largest LED count accepted from a frame (frames above it are dropped without parsing the payload).
  void set_max_leds(uint16_t max_leds) { this->max_leds_ = max_leds; }
  uint16_t get_max_leds() const { return this->max_leds_; }

  void set_calibration(const AwaCalibration &calibration) { this->calibration_ = calibration; }
  void set_calibration(uint8_t gain, uint8_t red, uint8_t green, uint8_t blue) {
    this->calibration_ = AwaCalibration{gain, red, green, blue};
  }
  const AwaCalibration &get_calibration() const { return this->calibration_; }

  uint16_t pixel_index() const { return this->pixel_index_; }
  const AwaColor &pixel() const { return this->color_; }
  uint16_t frame_led_count() const { return this->led_count_; }
  bool frame_is_rgbw_protocol() const { return this->version2_; }
  bool frame_is_direct_rgbw() const { return this->version3_; }
  State state() const { return this->state_; }

 protected:
  void init_(uint8_t count_hi);
  void compute_crc_(uint8_t count_lo);
  void add_fletcher_(uint8_t value);
  uint8_t extended_fletcher_() const;
  AwaEvent emit_pixel_(bool has_white);
  void convert_rgb_to_rgbw_();

  State state_{State::HEADER_A};
  bool version2_{false};
  bool version3_{false};
  bool rgbw_{false};

  uint8_t crc_{0};
  uint16_t count_{0};
  uint16_t led_count_{0};
  uint16_t led_index_{0};
  uint16_t pixel_index_{0};
  uint16_t max_leds_{AWA_MAX_LEDS};
  uint16_t fletcher1_{0};
  uint16_t fletcher2_{0};
  uint16_t fletcher_ext_{0};
  uint8_t position_{0};

  AwaColor color_{};
  AwaCalibration calibration_{};
  AwaCalibration incoming_calibration_{};
};

}  // namespace esphome::hyperhdr_awa
