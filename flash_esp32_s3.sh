#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SKETCH_DIR="$ROOT_DIR/esp32_s3_motor_nudge"
DEFAULT_FQBN="esp32:esp32:XIAO_ESP32S3"
BAUD_RATE="115200"
UPLOAD_SPEED="115200"

PORT=""
FQBN="$DEFAULT_FQBN"
DO_COMPILE=1
DO_UPLOAD=1
DO_MONITOR=0
ARDUINO_CLI_BIN="${ARDUINO_CLI:-}"

usage() {
  cat <<'EOF'
Usage:
  ./flash_esp32_s3.sh [options]

Options:
  --port <path>        Serial port, for example /dev/cu.usbserial-110
  --fqbn <fqbn>        Board FQBN, default esp32:esp32:XIAO_ESP32S3
  --cli <path>         arduino-cli binary path
  --upload-speed <n>   Upload baud rate, default 115200
  --compile-only       Only compile the sketch
  --upload-only        Only upload the previously compiled sketch
  --monitor            Open serial monitor after upload
  -h, --help           Show this help

Environment:
  ARDUINO_CLI          Optional arduino-cli binary path
EOF
}

while [[ $# -gt 0 ]]; do
  case "$1" in
    --port)
      PORT="${2:-}"
      shift 2
      ;;
    --fqbn)
      FQBN="${2:-}"
      shift 2
      ;;
    --cli)
      ARDUINO_CLI_BIN="${2:-}"
      shift 2
      ;;
    --upload-speed)
      UPLOAD_SPEED="${2:-}"
      shift 2
      ;;
    --compile-only)
      DO_COMPILE=1
      DO_UPLOAD=0
      shift
      ;;
    --upload-only)
      DO_COMPILE=0
      DO_UPLOAD=1
      shift
      ;;
    --monitor)
      DO_MONITOR=1
      shift
      ;;
    -h|--help)
      usage
      exit 0
      ;;
    *)
      echo "Unknown argument: $1" >&2
      usage >&2
      exit 2
      ;;
  esac
done

resolve_arduino_cli() {
  local bundled_cli="/Applications/Arduino IDE.app/Contents/Resources/app/lib/backend/resources/arduino-cli"

  if [[ -n "$ARDUINO_CLI_BIN" && -x "$ARDUINO_CLI_BIN" ]]; then
    printf '%s\n' "$ARDUINO_CLI_BIN"
    return 0
  fi

  if command -v arduino-cli >/dev/null 2>&1; then
    command -v arduino-cli
    return 0
  fi

  if [[ -x "$bundled_cli" ]]; then
    printf '%s\n' "$bundled_cli"
    return 0
  fi

  return 1
}

ARDUINO_CLI_BIN="$(resolve_arduino_cli)" || {
  echo "arduino-cli not found." >&2
  echo "Install Arduino CLI or pass it with --cli /path/to/arduino-cli." >&2
  exit 1
}

if [[ ! -d "$SKETCH_DIR" ]]; then
  echo "Sketch directory not found: $SKETCH_DIR" >&2
  exit 1
fi

if [[ -z "$PORT" && "$DO_UPLOAD" -eq 1 ]]; then
  PORT="$("$ROOT_DIR/tools/detect_serial.py" --first)" || {
    echo "No serial port detected. Plug in the ESP32-S3 or pass --port manually." >&2
    exit 1
  }
fi

echo "Using arduino-cli: $ARDUINO_CLI_BIN"
echo "Using FQBN:        $FQBN"
if [[ "$DO_UPLOAD" -eq 1 ]]; then
  echo "Using port:        $PORT"
  echo "Upload speed:      $UPLOAD_SPEED"
fi
echo

if [[ "$DO_COMPILE" -eq 1 ]]; then
  "$ARDUINO_CLI_BIN" compile --fqbn "$FQBN" "$SKETCH_DIR"
fi

if [[ "$DO_UPLOAD" -eq 1 ]]; then
  "$ARDUINO_CLI_BIN" upload \
    -p "$PORT" \
    --fqbn "$FQBN" \
    --upload-property "upload.speed=$UPLOAD_SPEED" \
    "$SKETCH_DIR"
fi

if [[ "$DO_MONITOR" -eq 1 ]]; then
  "$ARDUINO_CLI_BIN" monitor -p "$PORT" -c "baudrate=$BAUD_RATE"
fi
