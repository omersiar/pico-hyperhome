# HyperHDR setup

## 1. Flash the Pico

```powershell
esphome run examples/pico-ws2812.yaml
```

Hold **BOOTSEL** while plugging the Pico in, then let ESPHome copy the UF2 file.

## 2. Find the device

The Pico exposes a USB CDC port. On Windows it shows up as a COM port, on Linux as `/dev/ttyACM0`, on macOS as
`/dev/cu.usbmodem*`.

The Arduino-Pico USB descriptor uses the Raspberry Pi vendor id `0x2E8A` with product id `0x000A`, which HyperHDR
already recognises as a supported serial LED device.

> Keep `logger: baud_rate: 0` in the ESPHome configuration. Otherwise ESPHome logs share the same CDC port and
> consume bandwidth that HyperHDR needs for frames.

## 3. Configure HyperHDR

In HyperHDR: **Settings → LED Hardware**:

| Setting | Value |
|---|---|
| LED Controller | `adalight` |
| Output path / device | the Pico's serial port (`COMx`, `/dev/ttyACM0`, …) |
| Baud rate | `2000000` (the value is ignored by USB CDC, but HyperHDR needs one) |
| Delay after connect | default |
| Number of LEDs | must match `num_leds` in the ESPHome configuration |
| RGB order | `GRB` for WS2812, `GRBW` for SK6812 RGBW |
| White channel / RGBW | enable for RGBW strips to use AWA v2/v3 and HyperHDR's calibration |

The protocol variant is chosen by HyperHDR automatically:

- `Ada` when AWA is not used (old firmware/other software)
- `Awa` when AWA is used without white channel calibration
- `AwA` when AWA is used with white channel calibration (HyperHDR sends 4 calibration bytes per frame)
- `AWa` when the infinite colour engine sends 4 bytes per LED

## 4. Select the effect

In Home Assistant, set the light's effect to **HyperHDR AWA** (or leave it saved — effect choice is restored
across reboots).

While frames are arriving the LED output follows HyperHDR. Three seconds after the last frame the strip goes back
to whatever Home Assistant has configured, so the strip remains usable as a normal light.

## 5. Verify

HyperHDR's **Device info / statistics** request is answered by the Pico with lines like:

```
HyperHDR frames: 60 (FPS), receiv.: 60, good: 60, incompl.: 0, core0: 0, heap: 123456
RGBW => Gain: 255/255, red: 160, green: 160, blue: 160
```

`receiv.` is the number of frames seen in the last one second window, `good` the ones that passed the checksums
and `incompl.` the difference. A large `incompl.` count means the USB link is dropping data or the LED count does
not match between HyperHDR and ESPHome.
