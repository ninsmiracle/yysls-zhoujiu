#!/usr/bin/env python3
"""Local web controller for the ESP32-S3 mechanical bird."""

from __future__ import annotations

import argparse
import json
import sys
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlparse

from detect_serial import likely_ports


ROOT_DIR = Path(__file__).resolve().parents[1]
WEB_DIR = ROOT_DIR / "web"
DEFAULT_BAUD = 115200


class BirdSerial:
    def __init__(self, port: str, baud: int) -> None:
        self.port = port
        self.baud = baud

    def send(self, command: str, read_seconds: float = 0.8) -> list[str]:
        try:
            import serial
        except ImportError as exc:
            raise RuntimeError("pyserial is required. Run: uv sync") from exc

        lines: list[str] = []
        with serial.Serial(self.port, baudrate=self.baud, timeout=0.1) as ser:
            time.sleep(0.15)
            ser.reset_input_buffer()
            ser.write((command.strip() + "\n").encode())
            ser.flush()

            deadline = time.monotonic() + read_seconds
            while time.monotonic() < deadline:
                data = ser.readline()
                if data:
                    lines.append(data.decode(errors="replace").strip())

        return lines


class BirdRequestHandler(BaseHTTPRequestHandler):
    bird: BirdSerial

    def log_message(self, format: str, *args: object) -> None:
        print(f"[web] {self.address_string()} - {format % args}", file=sys.stderr)

    def send_json(self, status: int, payload: dict) -> None:
        body = json.dumps(payload).encode()
        self.send_response(status)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def send_static(self, path: str) -> None:
        if path == "/":
            path = "/index.html"

        target = (WEB_DIR / path.lstrip("/")).resolve()
        if not str(target).startswith(str(WEB_DIR.resolve())) or not target.is_file():
            self.send_error(404)
            return

        content_type = "text/html; charset=utf-8"
        if target.suffix == ".css":
            content_type = "text/css; charset=utf-8"
        elif target.suffix == ".js":
            content_type = "application/javascript; charset=utf-8"

        body = target.read_bytes()
        self.send_response(200)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self) -> None:
        parsed = urlparse(self.path)

        if parsed.path == "/api/status":
            try:
                lines = self.bird.send("status")
                self.send_json(200, {"ok": True, "port": self.bird.port, "lines": lines})
            except RuntimeError as exc:
                self.send_json(500, {"ok": False, "error": str(exc)})
            return

        self.send_static(parsed.path)

    def do_POST(self) -> None:
        parsed = urlparse(self.path)
        if parsed.path != "/api/flap":
            self.send_error(404)
            return

        length = int(self.headers.get("Content-Length", "0"))
        raw_body = self.rfile.read(length).decode()
        data = parse_qs(raw_body)

        mode = data.get("mode", ["small"])[0]
        count = int(data.get("count", ["1"])[0])
        count = max(1, min(count, 20))
        scale = 100 if mode == "big" else 50
        command = f"flap {scale} {count}"

        try:
            lines = self.bird.send(command, read_seconds=max(0.8, min(4.0, count * 0.9)))
        except RuntimeError as exc:
            self.send_json(500, {"ok": False, "error": str(exc)})
            return

        self.send_json(200, {"ok": True, "command": command, "lines": lines})


def main() -> int:
    parser = argparse.ArgumentParser(description="Start a local web controller for the mechanical bird.")
    parser.add_argument("--host", default="127.0.0.1", help="HTTP host")
    parser.add_argument("--http-port", type=int, default=8765, help="HTTP port")
    parser.add_argument("--serial-port", help="serial port, for example /dev/cu.usbserial-110")
    parser.add_argument("--baud", type=int, default=DEFAULT_BAUD, help="serial baud rate")
    args = parser.parse_args()

    ports = likely_ports()
    serial_port = args.serial_port or (ports[0] if ports else "")
    if not serial_port:
        print("No serial port detected. Plug in the ESP32-S3 or pass --serial-port manually.", file=sys.stderr)
        return 1

    BirdRequestHandler.bird = BirdSerial(serial_port, args.baud)
    server = ThreadingHTTPServer((args.host, args.http_port), BirdRequestHandler)

    print(f"Bird web controller: http://{args.host}:{args.http_port}")
    print(f"Serial port: {serial_port} @ {args.baud}")
    print("Press Ctrl-C to stop.")

    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print("\nStopped.")
    finally:
        server.server_close()

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
