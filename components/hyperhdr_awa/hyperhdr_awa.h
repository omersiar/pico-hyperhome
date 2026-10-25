#pragma once

#include "awa_receiver.h"

#include "esphome/components/light/addressable_light.h"
#include "esphome/core/component.h"

namespace esphome::hyperhdr_awa {

/**
 * Receives AWA frames from HyperHDR over USB CDC and paints the addressable light selected by the
 * `hyperhdr_awa` light effect.
 *
 * The receiver lives in a component (not in the effect) for two reasons:
 *  - ESPHome only imports a component module when it appears in the YAML, so the effect alone would not be
 *    discoverable;
 *  - draining the serial port in loop() keeps working no matter which effect is active, and lets the strip
 *    be handed back to Home Assistant while frames are still buffered.
 */
class HyperHdrAwa : public Component {
 public:
  HyperHdrAwa();

  void setup() override;
  void loop() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::LATE; }

  void set_idle_timeout(uint32_t idle_timeout) { this->idle_timeout_ = idle_timeout; }
  void set_send_statistics(bool send_statistics) { this->statistics_replies_ = send_statistics; }
  void set_max_bytes_per_loop(uint32_t max_bytes_per_loop) { this->max_bytes_per_loop_ = max_bytes_per_loop; }
  void set_initial_calibration(uint8_t gain, uint8_t red, uint8_t green, uint8_t blue) {
    this->receiver_.set_calibration(gain, red, green, blue);
  }

  /// Called by the light effect when it becomes active. The effect owns the "HyperHDR owns the strip" state.
  void attach(light::AddressableLight *light);
  void detach();

  /// Returns true exactly once after the stream went idle and the strip was handed back to Home Assistant.
  bool consume_idle_transition() {
    const bool transition = this->idle_transition_;
    this->idle_transition_ = false;
    return transition;
  }

  static HyperHdrAwa *get_instance() { return instance_; }

 protected:
  void drain_serial_(uint32_t now);
  void handle_event_(AwaEvent event, uint32_t now);
  void write_pixel_(uint16_t index, const AwaColor &color);
  void update_statistics_window_(uint32_t now);
  void send_info_();
  void send_statistics_();
  void send_(const char *text);
  size_t free_heap_();

  static HyperHdrAwa *instance_;

  AwaReceiver receiver_{};
  // Identity correction: HyperHDR pixels must reach the strip verbatim, ignoring gamma and brightness.
  light::ESPColorCorrection raw_correction_{};
  light::AddressableLight *light_{nullptr};

  uint32_t idle_timeout_{3000};
  uint32_t max_bytes_per_loop_{2048};
  bool statistics_replies_{true};

  // Last time a complete frame arrived, or the moment the effect attached; drives the idle hand-back.
  uint32_t last_activity_ms_{0};
  bool frame_pending_{false};
  bool idle_transition_{false};
  bool size_warning_{false};
  bool reply_dropped_{false};
  bool stream_logged_{false};

  uint32_t window_start_ms_{0};
  uint16_t window_frames_shown_{0};
  uint16_t window_frames_received_{0};
  uint16_t window_frames_good_{0};
  uint16_t last_frames_shown_{0};
  uint16_t last_frames_received_{0};
  uint16_t last_frames_good_{0};
};

}  // namespace esphome::hyperhdr_awa
