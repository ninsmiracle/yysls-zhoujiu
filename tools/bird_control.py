#!/usr/bin/env python3
"""Send motion commands to the ESP32-S3 mechanical bird over USB serial."""

from __future__ import annotations

import argparse
import sys
import time

from detect_serial import likely_ports


DEFAULT_BAUD = 115200


def open_serial_without_reset(port: str, baud: int, timeout: float):
    """Open USB-Serial/JTAG without asserting RTS/DTR boot/reset controls."""
    import serial

    ser = serial.Serial(port=None, baudrate=baud, timeout=timeout, rtscts=False, dsrdtr=False)
    # On this XIAO ESP32-S3 USB-Serial/JTAG port, False/False resets the MCU.
    # Keep the non-reset idle combination configured before opening the port.
    ser.dtr = True
    ser.rts = False
    ser.port = port
    ser.open()
    return ser


def send_command(port: str, baud: int, command: str, read_seconds: float) -> int:
    try:
        import serial
    except ImportError:
        print("pyserial is required. Run: uv sync", file=sys.stderr)
        return 2

    with open_serial_without_reset(port, baud, timeout=0.1) as ser:
        time.sleep(0.2)
        ser.reset_input_buffer()
        ser.write((command.strip() + "\n").encode())
        ser.flush()

        deadline = time.monotonic() + read_seconds
        while time.monotonic() < deadline:
            data = ser.readline()
            if data:
                print(data.decode(errors="replace"), end="")

    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description="Control the ESP32-S3 mechanical bird.")
    parser.add_argument("--port", help="serial port, for example /dev/cu.usbserial-110")
    parser.add_argument("--baud", type=int, default=DEFAULT_BAUD, help="serial baud rate")
    parser.add_argument("--read-seconds", type=float, default=1.5, help="seconds to print serial responses")

    subparsers = parser.add_subparsers(dest="action", required=True)

    subparsers.add_parser("test", help="run the safe 10%% dual-servo test flap")
    subparsers.add_parser("big", help="run one configured dual-servo flap")
    subparsers.add_parser("small", help="run one half-amplitude dual-servo flap")
    subparsers.add_parser("big3", help="run three configured dual-servo flaps")
    subparsers.add_parser("small3", help="run three half-amplitude dual-servo flaps")
    subparsers.add_parser("center", help="center both servos")
    subparsers.add_parser("stop", help="stop servo pulses")
    subparsers.add_parser("status", help="print current firmware motion config")

    flap_parser = subparsers.add_parser("flap", help="run custom smooth flaps")
    flap_parser.add_argument("--scale", type=int, default=50, help="amplitude percent, 50 is half size")
    flap_parser.add_argument("--count", type=int, default=1, help="number of flaps")

    config_parser = subparsers.add_parser("config", help="set firmware motion parameters")
    config_parser.add_argument("--up-us", type=int, required=True, help="wing-up pulse width")
    config_parser.add_argument("--down-us", type=int, required=True, help="wing-down pulse width")
    config_parser.add_argument("--move-ms", type=int, default=420, help="downstroke duration")
    config_parser.add_argument("--return-ms", type=int, default=520, help="upstroke/center return duration")
    config_parser.add_argument("--hold-ms", type=int, default=80, help="hold time at wing endpoints")

    pulse_parser = subparsers.add_parser("pulse", help="set one or two servo pulse widths for calibration")
    pulse_parser.add_argument("servo1_us", type=int, help="D3 servo logical pulse width in microseconds")
    pulse_parser.add_argument("servo2_us", type=int, nargs="?", help="optional D9 servo logical pulse width")

    args = parser.parse_args()
    ports = likely_ports()
    port = args.port or (ports[0] if ports else "")
    if not port:
        print("No serial port detected. Plug in the ESP32-S3 or pass --port manually.", file=sys.stderr)
        return 1

    commands = {
        "test": "test",
        "big": "f",
        "small": "m",
        "big3": "a",
        "small3": "b",
        "center": "c",
        "stop": "s",
        "status": "status",
    }

    if args.action == "flap":
        command = f"flap {args.scale} {args.count}"
    elif args.action == "config":
        command = f"cfg {args.up_us} {args.down_us} {args.move_ms} {args.return_ms} {args.hold_ms}"
    elif args.action == "pulse":
        command = f"pulse {args.servo1_us}"
        if args.servo2_us is not None:
            command += f" {args.servo2_us}"
    else:
        command = commands[args.action]

    print(f"Sending to {port}: {command}", file=sys.stderr)
    return send_command(port, args.baud, command, args.read_seconds)


if __name__ == "__main__":
    raise SystemExit(main())
