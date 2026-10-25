# AWA protocol as implemented

This is the wire format produced by HyperHDR and accepted by HyperSerialPico, implemented in
`components/hyperhdr_awa/awa_receiver.cpp`.

## Frame

| Offset | Size | Content |
|---|---|---|
| 0 | 3 | Header: `A` `w`/`W` `a`/`A` |
| 3 | 1 | LED count high byte (`count - 1` high) |
| 4 | 1 | LED count low byte |
| 5 | 1 | Checksum: `byte3 ^ byte4 ^ 0x55` |
| 6 | *n* | Payload |
| 6 + *n* | 1 | Fletcher-1 |
| 7 + *n* | 1 | Fletcher-2 |
| 8 + *n* | 1 | Extended Fletcher |

Header variants (second and third byte):

| Header | Name | Payload per LED | Trailer |
|---|---|---|---|
| `Ada` | Adalight | 3 (RGB) | Fletcher only |
| `Awa` | AWA v1 | 3 (RGB) | Fletcher only |
| `AwA` | AWA v2 | 3 (RGB) | 4 calibration bytes, then Fletcher |
| `AWa` | AWA v3 | 4 (RGBW) | Fletcher only |

The ESPHome implementation drops the 4th byte of AWA v3 frames when the strip has no white channel.

## Checksums

Let `b` be every payload byte (and, for v2, every calibration byte), in order, with a running index `i` that
starts at 0 for each frame:

```
fletcher1 = (fletcher1 + b) % 255
fletcher2 = (fletcher2 + fletcher1) % 255
fletcher_ext = (fletcher_ext + (b ^ i)) % 255
i++
```

`fletcher_ext` has a quirk: when the computed value is `0x41` (the ASCII `A`), it is transmitted as `0xAA`
instead — otherwise a payload byte could be mistaken for a header. The receiver maps `0x41` to `0xAA` before
comparing, exactly like HyperSerialPico.

## Command packets

Instead of the checksum byte after the LED count, HyperHDR can send a command, identified by the LED count
`0x2AA2` (count bytes `0x2A 0xA2`):

| Bytes | Meaning | Reply |
|---|---|---|
| `A w a 2A A2 15` | information request | statistics line, calibration line (RGBW only), banner |
| `A w a 2A A2 35` | statistics request | statistics line, calibration line (RGBW only) |

The banner is byte-identical to HyperSerialPico:

```
\r\nWelcome!\r\nAwa driver 11.\r\n
```

The statistics line keeps the original format so HyperHDR's device info keeps working:

```
HyperHDR frames: %u (FPS), receiv.: %u, good: %u, incompl.: %u, core0: %i, heap: %u
```

`core0` is always `0` here (there is no second core task in this port) and `heap` is the free heap of the RP2.

## RGB to RGBW conversion

For AWA v1/v2 frames on a strip with a white channel, the white channel is derived from the calibrated RGB
components, matching HyperSerialPico's `rgb2rgbw()`:

```
r' = 64 * v / 255            (rounded, saturated at 255)
white      = min(r'(R), g'(G), b'(B))
R_out      = R - r'(white)
G_out      = G - g'(white)
B_out      = B - b'(white)
W_out      = gain * white / 255
```

with the calibration defaulting to `gain 255, red 160, green 160, blue 160`. AWA v2 frames carry new
calibration values which are applied **after** the frame that delivered them has been rendered, so a calibration
change takes effect on the next frame — same as HyperSerialPico.
