#pragma once

#include <cstdint>

namespace esphome::hyperhdr_awa {

// AWA is the "Adalight with AWA extensions" serial protocol spoken by HyperHDR and implemented by
// HyperSerialPico (https://github.com/awawa-dev/HyperSerialPico, MIT, (c) awawa-dev).
//
// Frame layout:
//   'A' 'w' 'a'        protocol v1: RGB payload
//   'A' 'w' 'A'        protocol v2: RGB payload + 4 RGBW calibration bytes (gain, red, green, blue)
//   'A' 'W' 'a'        protocol v3: 4 bytes per LED (RGBW, or APA102 brightness in the 4th byte)
//   count_hi count_lo  number of LEDs minus one
//   crc                count_hi ^ count_lo ^ 0x55
//   payload            RGB(A) triples/quads
//   fletcher1 fletcher2 fletcher_ext
//                      Fletcher-16 over the payload plus an extended position-weighted checksum.
//
// Instead of a checksum byte after the LED count, HyperHDR can send a command packet:
//   'A' 'w' 'a' 0x2A 0xAA <0x15 | 0x35>

static constexpr uint16_t AWA_MAX_LEDS = 4096;

static constexpr uint16_t AWA_MAGIC_COUNT = 0x2AA2;
static constexpr uint8_t AWA_MAGIC_INFO = 0x15;
static constexpr uint8_t AWA_MAGIC_STATISTICS = 0x35;

// Byte-identical to HyperSerialPico's HELLO_MESSAGE so HyperHDR keeps recognising the device.
static constexpr const char *AWA_HELLO_MESSAGE = "\r\nWelcome!\r\nAwa driver 11.\r\n";

struct AwaColor {
  uint8_t r{0};
  uint8_t g{0};
  uint8_t b{0};
  uint8_t w{0};
};

/// RGBW calibration sent by HyperHDR in AWA v2 frames (defaults match HyperSerialPico).
struct AwaCalibration {
  uint8_t gain{0xFF};
  uint8_t red{0xA0};
  uint8_t green{0xA0};
  uint8_t blue{0xA0};

  bool operator==(const AwaCalibration &other) const {
    return this->gain == other.gain && this->red == other.red && this->green == other.green &&
           this->blue == other.blue;
  }
  bool operator!=(const AwaCalibration &other) const { return !(*this == other); }
};

enum class AwaEvent : uint8_t {
  NONE,
  /// A frame header was accepted; "received frames" counters should be bumped.
  FRAME_STARTED,
  /// One LED worth of colour is complete: read pixel_index() and pixel().
  PIXEL,
  /// The frame passed every checksum and can be displayed.
  FRAME_READY,
  /// The frame was rejected before any payload was read (LED count out of range).
  FRAME_DROPPED,
  /// HyperHDR asked for the device banner.
  INFO_REQUEST,
  /// HyperHDR asked for the runtime statistics line.
  STATISTICS_REQUEST,
};

}  // namespace esphome::hyperhdr_awa
