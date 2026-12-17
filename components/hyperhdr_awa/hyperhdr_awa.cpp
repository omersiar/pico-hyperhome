#include "hyperhdr_awa.h"

#include "esphome/core/hal.h"
#include "esphome/core/log.h"

#ifdef USE_RP2
#include <Arduino.h>
#endif

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace esphome::hyperhdr_awa {

static const char *const TAG = "hyperhdr_awa";

HyperHdrAwa *HyperHdrAwa::instance_ = nullptr;  // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

HyperHdrAwa::HyperHdrAwa() { instance_ = this; }

void HyperHdrAwa::setup() {
#ifdef USE_RP2
  // The USB CDC port is also used by the ESPHome logger unless it is disabled with `logger: baud_rate: 0`,
  // in which case we are the ones starting the USB stack.
  Serial.begin(115200);
#endif
  this->receiver_.reset();
  this->receiver_.set_max_leds(AWA_MAX_LEDS);
  this->window_start_ms_ = millis();
  ESP_LOGI(TAG, "AWA receiver ready on USB CDC");
}

void HyperHdrAwa::loop() {
  const uint32_t now = millis();
  this->drain_serial_(now);
  this->update_statistics_window_(now);

  if (this->light_ == nullptr)
    return;

  if (this->frame_pending_) {
    this->frame_pending_ = false;
    this->window_frames_shown_++;
    this->light_->set_effect_active(true);
    this->light_->schedule_show();
  }

  if (this->idle_timeout_ > 0 && this->light_->is_effect_active() &&
      now - this->last_activity_ms_ > this->idle_timeout_) {
    this->light_->set_effect_active(false);
    this->idle_transition_ = true;
    ESP_LOGI(TAG, "No HyperHDR frame for %u ms, handing the strip back to Home Assistant",
             static_cast<unsigned>(this->idle_timeout_));
  }
}

void HyperHdrAwa::attach(light::AddressableLight *light) {
  this->light_ = light;
  this->size_warning_ = false;
  this->frame_pending_ = false;
  this->stream_logged_ = false;
  this->receiver_.reset();
  // Give HyperHDR one idle window to show up before handing the strip back to Home Assistant.
  this->last_activity_ms_ = millis();
  if (light == nullptr)
    return;

  const bool rgbw = light->get_traits().supports_color_capability(light::ColorCapability::WHITE);
  this->receiver_.set_rgbw(rgbw);
  ESP_LOGI(TAG, "Streaming AWA frames to a %d LED %s strip", light->size(), rgbw ? "RGBW" : "RGB");
}

void HyperHdrAwa::detach() {
  if (this->light_ != nullptr)
    ESP_LOGI(TAG, "Effect stopped, AWA receiver released");
  this->light_ = nullptr;
  this->frame_pending_ = false;
  this->idle_transition_ = false;
  this->receiver_.reset();
}

void HyperHdrAwa::drain_serial_(uint32_t now) {
#ifdef USE_RP2
  // NOTE: Serial.read() costs ~15 us per byte here (SerialUSB takes the USB mutex and pumps tud_task() for
  // every single byte), which caps the link at roughly 55-58 kB/s: about 60 fps for 300 LEDs, 30 fps for
  // 600. Reading the TinyUSB FIFO in bulk or pumping tud_task() more often does not raise that ceiling - it is
  // set by how often the USB stack is serviced - so this stays on the simple, supported path. Larger strips
  // need a lower refresh rate, see docs/troubleshooting.md.
  uint32_t budget = this->max_bytes_per_loop_;
  while (budget > 0) {
    const int available = Serial.available();
    if (available <= 0)
      break;

    const uint32_t to_read = std::min<uint32_t>(budget, static_cast<uint32_t>(available));
    for (uint32_t i = 0; i < to_read; i++) {
      const int value = Serial.read();
      if (value < 0)
        break;
      this->handle_event_(this->receiver_.feed(static_cast<uint8_t>(value)), now);
    }
    budget -= to_read;
  }
#else
  (void) now;
#endif
}

void HyperHdrAwa::handle_event_(AwaEvent event, uint32_t now) {
  switch (event) {
    case AwaEvent::FRAME_STARTED:
      this->window_frames_received_++;
      break;

    case AwaEvent::PIXEL:
      this->write_pixel_(this->receiver_.pixel_index(), this->receiver_.pixel());
      break;

    case AwaEvent::FRAME_READY:
      this->window_frames_good_++;
      this->last_activity_ms_ = now;
      this->frame_pending_ = true;
      if (!this->stream_logged_) {
        this->stream_logged_ = true;
        const char *variant = this->receiver_.frame_is_direct_rgbw() ? "AWA v3"
                              : this->receiver_.frame_is_rgbw_protocol() ? "AWA v2"
                                                                         : "AWA v1";
        ESP_LOGI(TAG, "Receiving %s frames from HyperHDR (%u LEDs)", variant,
                 this->receiver_.frame_led_count());
      }
      break;

    case AwaEvent::FRAME_DROPPED:
      if (!this->size_warning_) {
        this->size_warning_ = true;
        ESP_LOGW(TAG, "Ignoring a frame with %u LEDs, the limit is %u", this->receiver_.frame_led_count(),
                 this->receiver_.get_max_leds());
      }
      break;

    case AwaEvent::INFO_REQUEST:
      this->send_info_();
      break;

    case AwaEvent::STATISTICS_REQUEST:
      this->send_statistics_();
      break;

    case AwaEvent::NONE:
    default:
      break;
  }
}

void HyperHdrAwa::write_pixel_(uint16_t index, const AwaColor &color) {
  if (this->light_ == nullptr || this->light_->is_failed())
    return;

  if (index >= static_cast<uint16_t>(this->light_->size())) {
    if (!this->size_warning_) {
      this->size_warning_ = true;
      ESP_LOGW(TAG, "Frame has %u LEDs but the light only has %d; extra pixels are discarded",
               this->receiver_.frame_led_count(), this->light_->size());
    }
    return;
  }

  auto view = (*this->light_)[index];
  // Write raw channel values: HyperHDR pixels must reach the strip verbatim, ignoring gamma and brightness.
  view.set_raw(Color(color.r, color.g, color.b, color.w));
}

void HyperHdrAwa::update_statistics_window_(uint32_t now) {
  if (now - this->window_start_ms_ < 1000)
    return;

  this->last_frames_shown_ = this->window_frames_shown_;
  this->last_frames_received_ = this->window_frames_received_;
  this->last_frames_good_ = this->window_frames_good_;
  this->window_frames_shown_ = 0;
  this->window_frames_received_ = 0;
  this->window_frames_good_ = 0;
  this->window_start_ms_ = now;
}

size_t HyperHdrAwa::free_heap_() {
#ifdef USE_RP2
  return rp2040.getFreeHeap();
#else
  return 0;
#endif
}

void HyperHdrAwa::send_(const char *text) {
#ifdef USE_RP2
  const size_t length = strlen(text);
  if (length == 0)
    return;

  // Arduino-Pico's SerialUSB::write() busy-waits for up to ONE SECOND when the host is not draining the
  // 256 byte USB TX buffer, and it holds the USB mutex while doing so - which also makes available()/read()
  // return 0, so a diagnostic reply would stall frame reception and HyperHDR would start dropping frames.
  // Never write more than the port can take right now.
  const int available = Serial.availableForWrite();
  if (available <= 0 || static_cast<size_t>(available) < length) {
    if (!this->reply_dropped_) {
      this->reply_dropped_ = true;
      ESP_LOGW(TAG, "USB TX is busy, dropping a statistics reply");
    }
    return;
  }
  this->reply_dropped_ = false;
  Serial.write(reinterpret_cast<const uint8_t *>(text), length);
#else
  (void) text;
#endif
}

void HyperHdrAwa::send_statistics_() {
  if (!this->statistics_replies_)
    return;

  uint16_t shown = this->last_frames_shown_;
  uint16_t received = this->last_frames_received_;
  uint16_t good = this->last_frames_good_;
  if (received == 0 && good == 0) {
    // No full one second window yet, report what we have so far.
    shown = this->window_frames_shown_;
    received = this->window_frames_received_;
    good = this->window_frames_good_;
  }
  if (good > received)
    good = received;

  char buffer[192];
  snprintf(buffer, sizeof(buffer),
           "HyperHDR frames: %u (FPS), receiv.: %u, good: %u, incompl.: %u, core0: %i, heap: %u\r\n",
           static_cast<unsigned>(shown), static_cast<unsigned>(received), static_cast<unsigned>(good),
           static_cast<unsigned>(received - good), 0, static_cast<unsigned>(this->free_heap_()));
  this->send_(buffer);

  if (this->receiver_.is_rgbw()) {
    const AwaCalibration &cal = this->receiver_.get_calibration();
    snprintf(buffer, sizeof(buffer), "RGBW => Gain: %u/255, red: %u, green: %u, blue: %u\r\n",
             static_cast<unsigned>(cal.gain), static_cast<unsigned>(cal.red), static_cast<unsigned>(cal.green),
             static_cast<unsigned>(cal.blue));
    this->send_(buffer);
  }
}

void HyperHdrAwa::send_info_() {
  // HyperSerialPico answers the info request with the statistics line, the RGBW calibration and the banner.
  this->send_statistics_();
  this->send_(AWA_HELLO_MESSAGE);
}

void HyperHdrAwa::dump_config() {
  ESP_LOGCONFIG(TAG,
                "HyperHDR AWA:\n"
                "  Transport: USB CDC\n"
                "  Idle timeout: %u ms\n"
                "  Statistics replies: %s\n"
                "  Max bytes per loop: %u\n"
                "  RGBW calibration: gain %u, red %u, green %u, blue %u",
                static_cast<unsigned>(this->idle_timeout_), YESNO(this->statistics_replies_),
                static_cast<unsigned>(this->max_bytes_per_loop_),
                static_cast<unsigned>(this->receiver_.get_calibration().gain),
                static_cast<unsigned>(this->receiver_.get_calibration().red),
                static_cast<unsigned>(this->receiver_.get_calibration().green),
                static_cast<unsigned>(this->receiver_.get_calibration().blue));
}

}  // namespace esphome::hyperhdr_awa
