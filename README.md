# pico-hyperhome

An **ESPHome external component** that turns a Raspberry Pi Pico (RP2040/RP2350) into a HyperHDR ambient-light
controller: HyperHDR streams colour frames over USB, the Pico drives the LED strip, and Home Assistant keeps full
control of the strip whenever HyperHDR stops sending.

It is a port of the serial protocol and RGBW handling from
[HyperSerialPico](https://github.com/awawa-dev/HyperSerialPico) into ESPHome, so the firmware is configured with
YAML instead of a CMake build, and the strip stays a first-class Home Assistant light.

## Features

- **Full AWA protocol** — Adalight (`Ada`) plus the AWA extensions, including:
  - AWA v1 (`Awa`): RGB payload
  - AWA v2 (`AwA`): RGB payload + RGBW calibration from HyperHDR
  - AWA v3 (`AWa`): 4 bytes per LED (direct RGBW / APA102 brightness byte)
  - Fletcher-16 + extended checksum validation
  - Info/statistics requests (`0x2AA2`) answered with the same strings HyperSerialPico uses
- **USB CDC transport** — no USB-UART bridge needed; the Pico is a native USB device
- **RGB and RGBW strips** — WS2812 and SK6812, any GPIO, PIO + DMA output via ESPHome's
  `rp2040_pio_led_strip`
- **Verbatim colour output** — HyperHDR pixels bypass ESPHome gamma/brightness correction so colours match the
  source exactly
- **Home Assistant fallback** — after `idle_timeout` without frames the strip is handed back to Home Assistant
  (colour, brightness and all other effects work again)

## Requirements

| Item | Notes |
|---|---|
| ESPHome | 2026.9 or newer (uses `rp2040_pio_led_strip`) |
| Board | RP2040 (Pico, Pico W, Plasma 2040, …) or RP2350 (Pico 2) |
| LEDs | WS2812/WS2812B or SK6812 (RGB or RGBW), single data line |
| Level shifter | 3.3 V → 5 V on the data line, unless the board has one built in |
| HyperHDR | Any version that supports the "Adalight" serial device |

Boards with a built-in level shifter (recommended, same list as HyperSerialPico): Adafruit Feather RP2040
Scorpio, Adafruit ItsyBitsy RP2040, Pimoroni Plasma 2040, Pimoroni Plasma Stick 2040 W, Pimoroni Plasma RP2350.

## Quick start

`examples/` contains ready-to-use configurations. The minimal one:

```yaml
rp2:
  board: rpipico

external_components:
  - source: github://<your-user>/pico-hyperhome@main
    components: [hyperhdr_awa]

logger:
  baud_rate: 0        # keep the USB CDC port free for HyperHDR

hyperhdr_awa:
  idle_timeout: 3s

light:
  - platform: rp2040_pio_led_strip
    id: ambient_strip
    name: Ambient Strip
    pin: GPIO2
    num_leds: 300
    chipset: WS2812B
    pio: 0
    channel_colors: GRB
    effects:
      - hyperhdr_awa:
```

Then select the **HyperHDR AWA** effect on the light (it is also restored automatically if the light was saved
with it selected). See [docs/hyperhdr-setup.md](docs/hyperhdr-setup.md) for the HyperHDR side.

> The `hyperhdr_awa:` block at the top level is not optional: ESPHome only loads a component when it appears in
> the YAML, and that is how the `hyperhdr_awa` light effect gets registered.

## Configuration reference

### `hyperhdr_awa` (top level)

| Option | Default | Description |
|---|---|---|
| `id` | — | Component id, only needed for advanced YAML |
| `idle_timeout` | `3s` | Time without a valid frame before the strip is handed back to Home Assistant. `0s` disables the hand-back |
| `send_statistics` | `true` | Answer HyperHDR's info/statistics requests |
| `max_bytes_per_loop` | `2048` | Upper bound of bytes drained from USB per main loop iteration |
| `rgbw_calibration` | `gain: 255, red: 160, green: 160, blue: 160` | Initial RGB→RGBW calibration for AWA v1/v2 frames. HyperHDR overrides it at runtime with the values it sends |

### Light effect

```yaml
effects:
  - hyperhdr_awa:
      name: HyperHDR AWA     # optional, shown in Home Assistant
```

While this effect is selected the strip is driven by HyperHDR. Selecting any other effect (or `None`) stops the
receiver from painting.

## How it works

```
HyperHDR ──USB CDC──▶ hyperhdr_awa (component, loop)
                        │  AwaReceiver: byte-wise AWA state machine, checksums, calibration
                        ▼
                      AddressableLight buffer (rp2040_pio_led_strip, PIO + DMA)
                        ▲
                        └─ hyperhdr_awa light effect: shows the frame, handles idle hand-back
```

- The component drains the serial port every loop iteration and streams pixels straight into the light buffer as
  they arrive; nothing is buffered twice, so a 1000 LED frame needs no extra RAM.
- A frame is only pushed to the strip after all three checksums pass, so a corrupted frame is never displayed.
- Pixels are written with an identity colour correction: HyperHDR values are emitted verbatim, independent of the
  light's brightness or gamma settings.
- When no frame arrives for `idle_timeout`, `set_effect_active(false)` is called and the strip is repainted with
  the current Home Assistant colour. The next valid frame takes over again automatically.

## Development

```powershell
# parser unit tests (host build, MSVC or g++)
powershell -ExecutionPolicy Bypass -File tests\awa_receiver\run_tests.ps1

# measure the device from the PC, exactly like HyperHDR does
python script\awa_benchmark.py --port COM5 --leds 300 --fps 60 --seconds 10

# validate / build the examples
esphome config  examples\pico-ws2812.yaml
esphome compile examples\pico-ws2812.yaml
esphome compile examples\pico-sk6812-rgbw.yaml
esphome compile examples\pico2-sk6812-rgbw.yaml
```

Documentation:

- [docs/hyperhdr-setup.md](docs/hyperhdr-setup.md) — HyperHDR configuration
- [docs/protocol.md](docs/protocol.md) — AWA frame format as implemented here
- [docs/differences-vs-hyperserialpico.md](docs/differences-vs-hyperserialpico.md) — behaviour differences
- [docs/troubleshooting.md](docs/troubleshooting.md) — common problems

## Licence

MIT. The protocol implementation is derived from HyperSerialPico (© awawa-dev, MIT); see [LICENSE](LICENSE) and
[NOTICE](NOTICE).
