# Differences from the HyperSerialPico firmware

Both implementations accept the same wire format. The differences are in how the firmware is built and how it
behaves when HyperHDR is not sending.

| Topic | HyperSerialPico | pico-hyperhome |
|---|---|---|
| Configuration | `CMakeLists.txt` / build matrix, one firmware per LED type and pin | YAML, one firmware serves any pin, LED count and RGB/RGBW strip |
| Transport | TinyUSB CDC directly | Arduino-Pico `Serial` (USB CDC), shared with the ESPHome logger unless `logger: baud_rate: 0` |
| Throughput | Higher: TinyUSB is serviced in a tight loop | ~55–58 kB/s through Arduino-Pico's USB stack: 60 fps at 300 LEDs, ~30 fps at 600, measured with the effect active |
| Processing | Core 1 parses frames and renders, core 0 only talks USB | Single core: one state machine in `loop()`, pixels streamed straight into the ESPHome light buffer |
| LED output | Own PIO/DMA/SPI drivers (`leds.h`) | ESPHome's `rp2040_pio_led_strip` (PIO + DMA) |
| Multi-segment / 2 lane parallel output | Supported | Not supported |
| SPI LEDs (APA102, WS2801) | Supported | Not supported (AWA v3's 4th byte is parsed but ignored on RGB strips) |
| LED count | Changed at runtime whenever HyperHDR reports a new count (the strip is re-allocated) | Fixed by `num_leds`; a frame with more LEDs is clamped and a warning is logged once |
| Calibration persistence | Calibration received in AWA v2 frames only lives in RAM | Same — calibration lives in RAM and is re-sent by HyperHDR on connect |
| Statistics | `core0` reports the stack high-water mark | `core0` is always 0, `heap` is the free RP2 heap |
| Idle behaviour | Keeps the last frame on screen | Hands the strip back to Home Assistant after `idle_timeout` |
| Colour handling | Raw bytes to the LED driver | Raw bytes too — an identity colour correction is used so ESPHome brightness/gamma cannot alter HyperHDR frames |
| Power supply / other ESPHome features | Not applicable | The strip is a normal ESPHome light, so effects, transitions and the HA colour picker still work when HyperHDR is idle |

## Notes on the idle hand-back

Calling `set_effect_active(false)` on an addressable light makes ESPHome repaint the buffer from the light's own
state, but only when that state changes. The effect therefore repaints the strip once by itself when the
transition happens, so the strip does not stay frozen on the last HyperHDR frame.

## The light's on/off state

While the **HyperHDR AWA** effect is selected, HyperHDR frames are shown regardless of the light's on/off state in
Home Assistant — same as ESPHome's built-in `adalight` effect and as HyperSerialPico, which has no notion of a
light being off. To stop ambient lighting:

- select a different effect (or `None`) in Home Assistant, which releases the strip immediately, or
- stop the stream in HyperHDR; after `idle_timeout` the strip returns to the Home Assistant colour.

