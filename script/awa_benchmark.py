#!/usr/bin/env python3
"""Benchmark a pico-hyperhome receiver (or any HyperSerialPico-compatible device) from the host.

Sends AWA frames at a fixed rate and reports how long each frame takes to be accepted by the device.
Use it to tell whether a low frame rate in HyperHDR comes from the device or from HyperHDR itself.

    python script/awa_benchmark.py --port COM5 --leds 300 --fps 60 --seconds 10
    python script/awa_benchmark.py --port /dev/ttyACM0 --leds 256 --rgbw

Requires pyserial (pip install pyserial).

Reading the result:
  * write times around (leds * 24 bits / 800 kHz) + a few ms and an achieved fps close to --fps
    -> the device keeps up; look at the HyperHDR side (port settings, logging, USB contention).
  * write times close to one second and an achieved fps near 1
    -> the device is not consuming its USB receive buffer; HyperHDR would report
       "LED0: FPS = 1.00" with thousands of dropped frames.
"""

import argparse
import time

import serial

WRITE_TIMEOUT_S = 1.0


class FrameBuilder:
    """Builds one AWA frame, mirroring the checksums HyperHDR uses."""

    def __init__(self, leds: int, rgbw: bool) -> None:
        self.leds = leds
        self.rgbw = rgbw
        self._fletcher1 = 0
        self._fletcher2 = 0
        self._fletcher_ext = 0
        self._position = 0
        self._payload = bytearray()

    def _push(self, value: int) -> None:
        self._payload.append(value)
        self._fletcher1 = (self._fletcher1 + value) % 255
        self._fletcher2 = (self._fletcher2 + self._fletcher1) % 255
        self._fletcher_ext = (self._fletcher_ext + (value ^ self._position)) % 255
        self._position = (self._position + 1) & 0xFF

    def build(self, offset: int) -> bytes:
        self._payload.clear()
        self._fletcher1 = self._fletcher2 = self._fletcher_ext = 0
        self._position = 0

        for index in range(self.leds):
            hue = (index * 256 // max(self.leds, 1) + offset) & 0xFF
            red, green, blue = _hue_to_rgb(hue)
            self._push(red)
            self._push(green)
            self._push(blue)
            if self.rgbw:
                self._push(min(red, green, blue))

        count = self.leds - 1
        high, low = count >> 8, count & 0xFF
        header = b"AWa" if self.rgbw else b"Awa"
        frame = bytearray(header)
        frame += bytes((high, low, high ^ low ^ 0x55))
        frame += self._payload
        frame.append(self._fletcher1)
        frame.append(self._fletcher2)
        frame.append(0xAA if self._fletcher_ext == 0x41 else self._fletcher_ext)
        return bytes(frame)


def _hue_to_rgb(hue: int) -> tuple[int, int, int]:
    """Cheap rainbow: three triangular waves 120 degrees apart."""
    def wave(shift: int) -> int:
        value = (hue + shift) & 0xFF
        return value if value < 128 else 255 - value

    return wave(0) * 2, wave(85) * 2, wave(170) * 2


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--port", required=True, help="serial port of the device, e.g. COM5 or /dev/ttyACM0")
    parser.add_argument("--leds", type=int, default=300, help="LED count, must match the firmware (default: 300)")
    parser.add_argument("--fps", type=float, default=60.0, help="target frame rate (default: 60)")
    parser.add_argument("--seconds", type=float, default=10.0, help="how long to stream (default: 10)")
    parser.add_argument("--rgbw", action="store_true", help="send 4 bytes per LED (AWA v3)")
    parser.add_argument(
        "--stats",
        action="store_true",
        help="ask the device for its own frame counters after streaming (needs send_statistics: true)",
    )
    parser.add_argument("--baud", type=int, default=2_000_000, help="ignored by USB CDC, kept for UART bridges")
    args = parser.parse_args()

    builder = FrameBuilder(args.leds, args.rgbw)
    period = 1.0 / args.fps
    deadline = time.monotonic() + args.seconds

    writes: list[float] = []
    sent = 0
    offset = 0

    with serial.Serial(args.port, args.baud, timeout=0.5, write_timeout=WRITE_TIMEOUT_S) as port:
        port.reset_input_buffer()
        next_frame = time.monotonic()
        try:
            while time.monotonic() < deadline:
                frame = builder.build(offset)
                offset = (offset + 3) & 0xFF

                started = time.monotonic()
                port.write(frame)
                while port.out_waiting:
                    if time.monotonic() - started > WRITE_TIMEOUT_S:
                        raise TimeoutError("device stopped accepting data")
                    time.sleep(0.0005)
                writes.append(time.monotonic() - started)
                sent += 1

                next_frame += period
                remaining = next_frame - time.monotonic()
                if remaining > 0:
                    time.sleep(remaining)
                else:
                    next_frame = time.monotonic()
        except (serial.SerialTimeoutException, TimeoutError):
            print("write timed out - the device is not reading its USB receive buffer")

    elapsed = args.seconds
    average = sum(writes) / len(writes) if writes else 0.0
    print(f"frames sent : {sent}")
    print(f"achieved fps: {sent / elapsed:.2f} (target {args.fps:.2f})")
    print(f"write time  : min {min(writes) * 1000:.1f} ms, avg {average * 1000:.1f} ms, max {max(writes) * 1000:.1f} ms")
    print(f"payload     : {len(builder.build(0))} bytes per frame")

    if args.stats:
        request_stats(args.port, args.baud, args.rgbw)

    return 0


def request_stats(port_name: str, baud: int, rgbw: bool) -> None:
    """Send the AWA information request and print whatever the device answers.

    The reply is the device's own view of the last one second window, so it proves whether frames were
    actually parsed rather than just accepted by the USB stack.
    """
    header = b"AWa" if rgbw else b"Awa"
    with serial.Serial(port_name, baud, timeout=0.2, write_timeout=WRITE_TIMEOUT_S) as port:
        port.reset_input_buffer()
        port.write(header + bytes((0x2A, 0xA2, 0x15)))
        deadline = time.monotonic() + 1.5
        reply = bytearray()
        while time.monotonic() < deadline:
            chunk = port.read(256)
            if chunk:
                reply += chunk

    print("device stats:")
    text = reply.decode(errors="replace").strip()
    for line in text.splitlines():
        if line.strip():
            print(f"  {line.strip()}")
    if not text:
        print("  (no reply - send_statistics disabled, or the firmware is not running this component)")


if __name__ == "__main__":
    raise SystemExit(main())
