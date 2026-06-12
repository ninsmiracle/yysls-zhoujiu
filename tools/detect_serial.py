#!/usr/bin/env python3
"""Detect likely Arduino/ESP32 serial ports on macOS."""

from __future__ import annotations

import argparse
import glob
import select
import sys
import time
from pathlib import Path


PREFERRED_PATTERNS = (
    "/dev/cu.usbmodem*",
    "/dev/cu.usbserial*",
    "/dev/cu.SLAB_USBtoUART*",
    "/dev/cu.wchusbserial*",
)

FALLBACK_PATTERNS = (
    "/dev/cu.*",
    "/dev/tty.usbmodem*",
    "/dev/tty.usbserial*",
)


def unique_ports(patterns: tuple[str, ...]) -> list[str]:
    ports: list[str] = []
    seen: set[str] = set()

    for pattern in patterns:
        for port in sorted(glob.glob(pattern)):
            if port not in seen:
                seen.add(port)
                ports.append(port)

    return ports


def likely_ports() -> list[str]:
    preferred = unique_ports(PREFERRED_PATTERNS)
    if preferred:
        return preferred
    return unique_ports(FALLBACK_PATTERNS)


def monitor(port: str, baud: int) -> int:
    try:
        import serial
    except ImportError:
        print("pyserial is required for --monitor. Install it with: python3 -m pip install pyserial", file=sys.stderr)
        return 2

    print(f"Opening {port} at {baud} baud. Press Ctrl-C to exit.", file=sys.stderr)
    print("Type f, m, a, b, 1, 2, c, s, h or commands like 'flap 50 3'. Press Enter to send.", file=sys.stderr)
    with serial.Serial(port, baudrate=baud, timeout=0) as ser:
        try:
            while True:
                readable, _, _ = select.select([ser, sys.stdin], [], [], 0.05)

                if sys.stdin in readable:
                    command = sys.stdin.readline()
                    if command == "":
                        return 0
                    ser.write(command.encode())
                    ser.flush()

                data = ser.readline()
                if data:
                    print(data.decode(errors="replace"), end="")
                else:
                    time.sleep(0.05)
        except KeyboardInterrupt:
            print("\nClosed.", file=sys.stderr)
            return 0


def main() -> int:
    parser = argparse.ArgumentParser(description="Detect likely Arduino/ESP32 serial ports.")
    parser.add_argument("--first", action="store_true", help="print only the first likely port")
    parser.add_argument("--monitor", action="store_true", help="open the first detected port and print serial output")
    parser.add_argument("--port", help="serial port to monitor, for example /dev/cu.usbmodem101")
    parser.add_argument("--baud", type=int, default=115200, help="serial baud rate for --monitor")
    args = parser.parse_args()

    ports = likely_ports()

    if args.monitor:
        port = args.port or (ports[0] if ports else "")
        if not port:
            print("No serial port found. Plug in the board and try again.", file=sys.stderr)
            return 1
        return monitor(port, args.baud)

    if args.first:
        if not ports:
            return 1
        print(ports[0])
        return 0

    if not ports:
        print("No likely serial ports found.")
        print("Tip: plug in the ESP32-S3, then run this script again.")
        return 1

    print("Likely serial ports:")
    for port in ports:
        marker = " (preferred)" if any(Path(port).match(Path(pattern).name) for pattern in PREFERRED_PATTERNS) else ""
        print(f"  {port}{marker}")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
