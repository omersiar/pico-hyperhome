// Host unit tests for the AWA frame parser.
//
// Build & run: tests\awa_receiver\run_tests.ps1  (uses MSVC or g++ if available)

#include "../../components/hyperhdr_awa/awa_receiver.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

#define CHECK(cond)                                                       \
  do {                                                                    \
    if (!(cond)) {                                                        \
      ++g_failures;                                                       \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);         \
    }                                                                     \
  } while (0)

#define CHECK_EQ(actual, expected)                                                              \
  do {                                                                                          \
    const long long a_ = static_cast<long long>(actual);                                        \
    const long long e_ = static_cast<long long>(expected);                                      \
    if (a_ != e_) {                                                                             \
      ++g_failures;                                                                             \
      std::printf("FAIL %s:%d: %s == %s (%lld != %lld)\n", __FILE__, __LINE__, #actual,         \
                  #expected, a_, e_);                                                           \
    }                                                                                           \
  } while (0)

using esphome::hyperhdr_awa::AwaColor;
using esphome::hyperhdr_awa::AwaEvent;
using esphome::hyperhdr_awa::AwaReceiver;

/// Builds a frame the way HyperHDR does, including the Fletcher quirks, so the parser is tested against the
/// wire format rather than against itself.
struct FrameBuilder {
  std::vector<uint8_t> data;
  uint16_t fletcher1{0};
  uint16_t fletcher2{0};
  uint16_t fletcher_ext{0};
  uint8_t position{0};

  FrameBuilder(const char *header, uint16_t led_count) {
    this->data.insert(this->data.end(), header, header + std::strlen(header));
    const uint16_t count = static_cast<uint16_t>(led_count - 1);
    const auto hi = static_cast<uint8_t>(count >> 8);
    const auto lo = static_cast<uint8_t>(count & 0xFF);
    this->data.push_back(hi);
    this->data.push_back(lo);
    this->data.push_back(static_cast<uint8_t>(hi ^ lo ^ 0x55));
  }

  void push(uint8_t value) {
    this->data.push_back(value);
    this->fletcher1 = static_cast<uint16_t>((this->fletcher1 + value) % 255);
    this->fletcher2 = static_cast<uint16_t>((this->fletcher2 + this->fletcher1) % 255);
    this->fletcher_ext = static_cast<uint16_t>((this->fletcher_ext + (value ^ this->position++)) % 255);
  }

  void rgb(uint8_t r, uint8_t g, uint8_t b) {
    this->push(r);
    this->push(g);
    this->push(b);
  }

  void rgba(uint8_t r, uint8_t g, uint8_t b, uint8_t w) {
    this->rgb(r, g, b);
    this->push(w);
  }

  void calibration(uint8_t gain, uint8_t red, uint8_t green, uint8_t blue) {
    this->push(gain);
    this->push(red);
    this->push(green);
    this->push(blue);
  }

  std::vector<uint8_t> finish() {
    this->data.push_back(static_cast<uint8_t>(this->fletcher1));
    this->data.push_back(static_cast<uint8_t>(this->fletcher2));
    this->data.push_back(this->fletcher_ext != 0x41 ? static_cast<uint8_t>(this->fletcher_ext) : 0xAA);
    return this->data;
  }
};

struct Result {
  std::vector<AwaColor> pixels;
  std::vector<uint16_t> indexes;
  int frames_ready{0};
  int frames_started{0};
  int dropped{0};
  int info{0};
  int stats{0};

  void feed(AwaReceiver &receiver, const std::vector<uint8_t> &bytes) {
    for (const uint8_t byte : bytes) {
      switch (receiver.feed(byte)) {
        case AwaEvent::PIXEL:
          this->pixels.push_back(receiver.pixel());
          this->indexes.push_back(receiver.pixel_index());
          break;
        case AwaEvent::FRAME_READY:
          this->frames_ready++;
          break;
        case AwaEvent::FRAME_STARTED:
          this->frames_started++;
          break;
        case AwaEvent::FRAME_DROPPED:
          this->dropped++;
          break;
        case AwaEvent::INFO_REQUEST:
          this->info++;
          break;
        case AwaEvent::STATISTICS_REQUEST:
          this->stats++;
          break;
        case AwaEvent::NONE:
          break;
      }
    }
  }
};

void test_v1_rgb_frame() {
  AwaReceiver receiver;
  receiver.set_rgbw(false);
  FrameBuilder frame("Awa", 3);
  frame.rgb(10, 20, 30);
  frame.rgb(40, 50, 60);
  frame.rgb(70, 80, 90);

  Result result;
  result.feed(receiver, frame.finish());

  CHECK_EQ(result.frames_started, 1);
  CHECK_EQ(result.frames_ready, 1);
  CHECK_EQ(result.pixels.size(), 3u);
  CHECK_EQ(result.indexes[0], 0);
  CHECK_EQ(result.indexes[2], 2);
  CHECK_EQ(result.pixels[0].r, 10);
  CHECK_EQ(result.pixels[0].g, 20);
  CHECK_EQ(result.pixels[0].b, 30);
  CHECK_EQ(result.pixels[0].w, 0);
  CHECK_EQ(result.pixels[2].r, 70);
  CHECK_EQ(result.pixels[2].b, 90);
}

void test_single_led_frame() {
  AwaReceiver receiver;
  FrameBuilder frame("Awa", 1);
  frame.rgb(1, 2, 3);

  Result result;
  result.feed(receiver, frame.finish());

  CHECK_EQ(result.pixels.size(), 1u);
  CHECK_EQ(result.frames_ready, 1);
  CHECK_EQ(result.pixels[0].g, 2);
}

void test_v2_calibration_updates_and_rgbw_conversion() {
  AwaReceiver receiver;
  receiver.set_rgbw(true);
  FrameBuilder frame("AwA", 2);
  frame.rgb(255, 255, 255);
  frame.rgb(0, 0, 0);
  frame.calibration(0xFF, 0xA0, 0xA0, 0xA0);

  Result result;
  result.feed(receiver, frame.finish());

  CHECK_EQ(result.frames_ready, 1);
  CHECK_EQ(result.pixels.size(), 2u);
  // Default calibration (gain 255, 160/160/160) maps pure white to (155,155,155,160).
  CHECK_EQ(result.pixels[0].r, 155);
  CHECK_EQ(result.pixels[0].g, 155);
  CHECK_EQ(result.pixels[0].b, 155);
  CHECK_EQ(result.pixels[0].w, 160);
  CHECK_EQ(result.pixels[1].r, 0);
  CHECK_EQ(result.pixels[1].w, 0);
  CHECK_EQ(receiver.get_calibration().gain, 0xFF);
  CHECK_EQ(receiver.get_calibration().red, 0xA0);
}

void test_v2_calibration_is_applied_to_next_frame() {
  AwaReceiver receiver;
  receiver.set_rgbw(true);

  // The first frame is converted with the calibration that is in force, then the new calibration is stored.
  FrameBuilder first("AwA", 1);
  first.rgb(255, 255, 255);
  first.calibration(0x80, 0x40, 0x40, 0x40);
  Result result;
  result.feed(receiver, first.finish());
  CHECK_EQ(result.frames_ready, 1);
  CHECK_EQ(receiver.get_calibration().gain, 0x80);
  CHECK_EQ(receiver.get_calibration().green, 0x40);
  CHECK_EQ(result.pixels[0].w, 160);  // still the default calibration for this frame

  // The next frame uses gain 0x80 and 0x40 per channel:
  // white = 0x40 * 255 / 255 = 64, remaining rgb = 255 - 16 = 239, white out = 0x80 * 64 / 255 = 32.
  FrameBuilder second("AwA", 1);
  second.rgb(255, 255, 255);
  second.calibration(0x80, 0x40, 0x40, 0x40);
  result.feed(receiver, second.finish());
  CHECK_EQ(result.frames_ready, 2);
  CHECK_EQ(result.pixels[1].w, 32);
  CHECK_EQ(result.pixels[1].r, 239);
}

void test_v2_rgb_strip_ignores_calibration_for_pixels() {
  AwaReceiver receiver;
  receiver.set_rgbw(false);
  FrameBuilder frame("AwA", 1);
  frame.rgb(255, 128, 64);
  frame.calibration(0x80, 0x40, 0x40, 0x40);

  Result result;
  result.feed(receiver, frame.finish());

  CHECK_EQ(result.frames_ready, 1);
  CHECK_EQ(result.pixels[0].r, 255);
  CHECK_EQ(result.pixels[0].g, 128);
  CHECK_EQ(result.pixels[0].b, 64);
  CHECK_EQ(result.pixels[0].w, 0);
  CHECK_EQ(receiver.get_calibration().gain, 0x80);
}

void test_v3_direct_rgbw() {
  AwaReceiver receiver;
  receiver.set_rgbw(true);
  FrameBuilder frame("AWa", 2);
  frame.rgba(1, 2, 3, 4);
  frame.rgba(5, 6, 7, 8);

  Result result;
  result.feed(receiver, frame.finish());

  CHECK_EQ(result.frames_ready, 1);
  CHECK_EQ(result.pixels.size(), 2u);
  CHECK_EQ(result.pixels[0].r, 1);
  CHECK_EQ(result.pixels[0].w, 4);
  CHECK_EQ(result.pixels[1].b, 7);
  CHECK_EQ(result.pixels[1].w, 8);
}

void test_v3_on_rgb_strip_drops_white_byte() {
  AwaReceiver receiver;
  receiver.set_rgbw(false);
  FrameBuilder frame("AWa", 1);
  frame.rgba(9, 8, 7, 6);

  Result result;
  result.feed(receiver, frame.finish());

  CHECK_EQ(result.frames_ready, 1);
  CHECK_EQ(result.pixels[0].r, 9);
  CHECK_EQ(result.pixels[0].g, 8);
  CHECK_EQ(result.pixels[0].b, 7);
  CHECK_EQ(result.pixels[0].w, 0);
}

void test_bad_crc_is_rejected_and_stream_recovers() {
  AwaReceiver receiver;
  FrameBuilder broken("Awa", 2);
  broken.rgb(1, 1, 1);
  broken.rgb(2, 2, 2);
  auto broken_bytes = broken.finish();
  broken_bytes[5] ^= 0xFF;  // corrupt the header checksum

  Result result;
  result.feed(receiver, broken_bytes);
  CHECK_EQ(result.frames_ready, 0);
  CHECK_EQ(result.pixels.size(), 0u);

  FrameBuilder good("Awa", 1);
  good.rgb(3, 4, 5);
  result.feed(receiver, good.finish());
  CHECK_EQ(result.frames_ready, 1);
  CHECK_EQ(result.pixels.size(), 1u);
  CHECK_EQ(result.pixels[0].g, 4);
}

void test_bad_fletcher_is_rejected() {
  AwaReceiver receiver;
  FrameBuilder frame("Awa", 1);
  frame.rgb(10, 11, 12);
  auto bytes = frame.finish();
  bytes[bytes.size() - 3] ^= 0x01;  // corrupt fletcher1

  Result result;
  result.feed(receiver, bytes);

  CHECK_EQ(result.frames_ready, 0);
  CHECK_EQ(result.pixels.size(), 1u);  // the pixel itself was parsed before the checksum failed
}

void test_magic_info_request() {
  AwaReceiver receiver;
  // HyperSerialPico compares the 16 bit LED count against 0x2AA2, i.e. count bytes 0x2A 0xA2.
  std::vector<uint8_t> bytes = {'A', 'w', 'a', 0x2A, 0xA2, 0x15};

  Result result;
  result.feed(receiver, bytes);

  CHECK_EQ(result.info, 1);
  CHECK_EQ(result.stats, 0);
  // Like HyperSerialPico, the frame counter is bumped when the header is parsed, before the magic packet is
  // recognised as such.
  CHECK_EQ(result.frames_started, 1);
}

void test_magic_statistics_request() {
  AwaReceiver receiver;
  std::vector<uint8_t> bytes = {'A', 'w', 'a', 0x2A, 0xA2, 0x35};

  Result result;
  result.feed(receiver, bytes);

  CHECK_EQ(result.stats, 1);
  CHECK_EQ(result.info, 0);
}

void test_oversized_frame_is_dropped_and_resyncs() {
  AwaReceiver receiver;
  receiver.set_max_leds(4);
  FrameBuilder big("Awa", 8);
  for (int i = 0; i < 8; i++)
    big.rgb(1, 1, 1);

  Result result;
  result.feed(receiver, big.finish());
  CHECK_EQ(result.dropped, 1);
  CHECK_EQ(result.pixels.size(), 0u);

  FrameBuilder small("Awa", 2);
  small.rgb(7, 7, 7);
  small.rgb(8, 8, 8);
  result.feed(receiver, small.finish());
  CHECK_EQ(result.frames_ready, 1);
  CHECK_EQ(result.pixels.size(), 2u);
}

void test_garbage_before_header_is_ignored() {
  AwaReceiver receiver;
  std::vector<uint8_t> bytes = {'x', 'A', 'A', 'z', 'w', 0x00};
  FrameBuilder frame("Awa", 1);
  frame.rgb(21, 22, 23);
  auto frame_bytes = frame.finish();
  bytes.insert(bytes.end(), frame_bytes.begin(), frame_bytes.end());

  Result result;
  result.feed(receiver, bytes);

  CHECK_EQ(result.frames_ready, 1);
  CHECK_EQ(result.pixels.size(), 1u);
  CHECK_EQ(result.pixels[0].r, 21);
}

void test_truncated_frame_recovers() {
  // The protocol has no length-independent resync: a frame that is short consumes the checksum bytes, then the
  // start of the following frame, and only gives up when a checksum does not match. The receiver must resync
  // once that happens instead of staying stuck forever.
  AwaReceiver receiver;
  FrameBuilder truncated("Awa", 4);
  truncated.rgb(1, 2, 3);

  FrameBuilder complete("Awa", 1);
  complete.rgb(30, 31, 32);
  auto complete_bytes = complete.finish();

  Result result;
  result.feed(receiver, truncated.finish());
  result.feed(receiver, complete_bytes);  // eaten while resynchronising
  result.feed(receiver, complete_bytes);  // decoded

  CHECK_EQ(result.frames_ready, 1);
  CHECK_EQ(result.pixels.back().r, 30);
  CHECK_EQ(result.pixels.back().g, 31);
}

void test_extended_fletcher_0x41_is_sent_as_0xaa() {
  // A one LED frame of (62, 0, 0) yields an extended checksum of 0x41, which HyperHDR replaces with 0xAA.
  FrameBuilder frame("Awa", 1);
  frame.rgb(62, 0, 0);
  auto bytes = frame.finish();
  CHECK_EQ(bytes.back(), 0xAA);

  AwaReceiver receiver;
  Result result;
  result.feed(receiver, bytes);
  CHECK_EQ(result.frames_ready, 1);
  CHECK_EQ(result.pixels.size(), 1u);
  CHECK_EQ(result.pixels[0].r, 62);
}

void test_reset_mid_frame() {
  AwaReceiver receiver;
  FrameBuilder frame("Awa", 2);
  frame.rgb(1, 2, 3);
  frame.rgb(4, 5, 6);
  auto bytes = frame.finish();

  // Feed the header only, then reset: the following payload must not be interpreted as pixels.
  Result result;
  result.feed(receiver, std::vector<uint8_t>(bytes.begin(), bytes.begin() + 3));
  receiver.reset();
  result.feed(receiver, std::vector<uint8_t>(bytes.begin() + 3, bytes.end()));
  CHECK_EQ(result.frames_ready, 0);

  result.feed(receiver, bytes);
  CHECK_EQ(result.frames_ready, 1);
}

}  // namespace

int main() {
  test_v1_rgb_frame();
  test_single_led_frame();
  test_v2_calibration_updates_and_rgbw_conversion();
  test_v2_calibration_is_applied_to_next_frame();
  test_v2_rgb_strip_ignores_calibration_for_pixels();
  test_v3_direct_rgbw();
  test_v3_on_rgb_strip_drops_white_byte();
  test_bad_crc_is_rejected_and_stream_recovers();
  test_bad_fletcher_is_rejected();
  test_magic_info_request();
  test_magic_statistics_request();
  test_oversized_frame_is_dropped_and_resyncs();
  test_garbage_before_header_is_ignored();
  test_truncated_frame_recovers();
  test_extended_fletcher_0x41_is_sent_as_0xaa();
  test_reset_mid_frame();

  if (g_failures == 0) {
    std::printf("All AWA receiver tests passed.\n");
    return 0;
  }
  std::printf("%d check(s) failed.\n", g_failures);
  return 1;
}
