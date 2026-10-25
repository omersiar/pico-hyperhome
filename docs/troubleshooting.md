# Troubleshooting

## HyperHDR reports `LED0: FPS = 1.00` with thousands of dropped frames

Example:

```
[INSTANCE0: FPS = 30.09, processed = 1805], [LED0: FPS = 1.00, send = 60, processed = 60, dropped = 2943]
```

This is **not** normal. `INSTANCE0` is the frame source (30 fps), `LED0` is the serial device: it accepted only
60 frames in the 60 second window and every other frame was dropped.

The `1.00` is not a coincidence. HyperHDR waits at most **1000 ms** for the device to accept a frame
(`WRITE_TIMEOUT{1000}` in `ProviderSerial`); when that expires the frame is dropped and the next one is tried an
interval later, which lands on exactly 1 frame per second. HyperHDR also logs
`Timeout after 1000ms: N frames already dropped` in its debug log.

So the device is not reading its USB receive buffer for about a second at a time. In order of likelihood:

1. **A stale COM port.** Windows gives the Pico a new port number after a reflash (observed: `COM9` → `COM10`),
   and the previous entry lingers in Device Manager as "Unknown". If HyperHDR keeps pointing at the old port it
   retries forever and drops every frame. Re-select the port after every flash, and check Device Manager for
   ghost entries. A Pico sitting in **BOOTSEL (mass storage) mode** exposes no serial port at all — if the board
   shows up as an `RPI-RP2` drive, no firmware is running.

2. **The refresh rate is above what USB CDC can carry.** Measured on a Pico W with Wi-Fi enabled, effect
   active, zero incomplete frames:

   | LEDs per frame | Frame size | Sustainable |
   |---|---|---|
   | 300 | 909 B | 60 fps |
   | 600 | 1809 B | ~30 fps |
   | 1000 | 3006 B | ~18 fps |

   The link tops out at roughly **55–58 kB/s**. Above that HyperHDR hits its 1000 ms write timeout and starts
   dropping — which is exactly the `FPS = 1.00` signature. Lower `num_leds`/refresh rate in HyperHDR to fit.

3. **ESPHome logging shares the USB CDC port.** Arduino-Pico's `SerialUSB::write()` busy-waits for up to one
   second when the host is not draining the 256 byte USB transmit buffer, and it holds the USB mutex meanwhile.
   `Serial.available()` and `Serial.read()` take the same mutex non-blockingly and then return 0, so reception
   stops while the logger writes. Set:

   ```yaml
   logger:
     baud_rate: 0
   ```

   The component warns about this configuration at validation time.

4. **Something else is using the port**: an open serial terminal, `esphome logs`, the ESPHome dashboard log
   window, or a second HyperHDR instance. USB CDC has a single host connection.

Isolate the two sides with the benchmark tool, which streams frames from the PC exactly like HyperHDR and reports
how long each frame takes to be accepted:

```powershell
python script/awa_benchmark.py --port COM5 --leds 300 --fps 60 --seconds 10
```

- write times in the low milliseconds and the target fps reached → the device is fine, look at HyperHDR and at
  whatever else touches the port;
- write times near 1000 ms and an achieved fps near 1 → the device really is not draining; check items 1 and 3.

## `Unable to find effect with the name 'hyperhdr_awa'`

The top-level `hyperhdr_awa:` block is missing. ESPHome only imports a component when it is referenced in the
YAML; the block is what registers the light effect. Add:

```yaml
hyperhdr_awa:
  idle_timeout: 3s
```

## HyperHDR does not list the Pico

- Check `logger: baud_rate: 0`. With logging enabled the ESPHome logger also writes to the CDC port, which
  confuses some HyperHDR builds and always wastes bandwidth.
- Confirm the port appears in the OS (`COMx` / `/dev/ttyACM*`). If it does not, the USB stack never started: the
  `hyperhdr_awa` component calls `Serial.begin()` in `setup()`, so a broken build or a board without USB CDC
  support is the usual cause.
- Make sure only one program (ESPHome dashboard logs, a serial terminal, …) has the port open; USB CDC has a
  single host.

## HyperHDR connects but the strip stays dark

- Select the **HyperHDR AWA** effect on the light in Home Assistant.
- Check that `num_leds` in ESPHome matches the LED count configured in HyperHDR.
- Watch the ESPHome log with `logger: baud_rate: 115200` and `level: DEBUG` for `Ignoring a frame with … LEDs`.
- If the strip is RGBW, verify `channel_colors: GRBW` and that HyperHDR is configured for a white channel.

## `incompl.` is high, the strip stutters or colours tear

- Lower `max_bytes_per_loop` does **not** help throughput; raise it (for example `4096`) if the main loop is
  slow for other reasons.
- Remove other ESPHome components from the hot path, raise the log level, and avoid Wi-Fi traffic bursts on a
  Pico W while streaming.
- Reduce the LED count or the frame rate in HyperHDR. Each frame is `6 + 3 * LEDs` bytes; 60 fps at 1000 LEDs is
  about 180 kB/s.

## Colours look washed out or too dark

The component writes HyperHDR bytes verbatim, so ESPHome brightness and gamma do not affect HyperHDR frames. If
colours still look wrong:

- Check the RGB order (`channel_colors: GRB` for most WS2812 strips).
- On RGBW strips, tune the white channel calibration in HyperHDR (**Settings → LED Hardware → White channel**).
  The values it sends replace the `rgbw_calibration` defaults at runtime.

## The strip flickers or shows random colours

Almost always wiring: add the 3.3 V → 5 V level shifter (74AHCT125 or a board with one built in), keep the data
line short, use a common ground and inject power along long strips.

## The strip stays on the last ambient frame

Check `idle_timeout`. `0s` disables the hand-back; anything above zero should replace the frame with the Home
Assistant colour after that time.
