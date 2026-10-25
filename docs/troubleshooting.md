# Troubleshooting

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
