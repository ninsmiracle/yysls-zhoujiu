# ESP32-S3 MG90S Servo Test

Small Arduino sketch and local helper scripts for testing one or two MG90S micro servos from an ESP32-S3.

## Wiring

MG90S is a 3-wire servo, not a two-terminal DC motor.

- Servo 1 orange/yellow signal wire: ESP32-S3 GPIO 13
- Servo 2 orange/yellow signal wire: ESP32-S3 GPIO 14
- Servo red power wires: 5V external supply or board 5V/VBUS
- Servo brown/black ground wires: ESP32 GND
- If using an external 5V supply, connect the supply GND to ESP32 GND

Do not connect the servo power wires to GPIO 13 or GPIO 14. Those pins are signal only.

## Python Environment

This project uses `uv` for Python dependencies.

```bash
uv sync
```

Detect the current serial port:

```bash
uv run python tools/detect_serial.py
```

Open the serial monitor:

```bash
uv run python tools/detect_serial.py --monitor --baud 115200
```

Serial commands:

- `f`: big smooth wing flap
- `m`: small smooth wing flap, 50% amplitude
- `a`: three big smooth flaps
- `b`: three small smooth flaps
- `1`: test GPIO 13 servo only
- `2`: test GPIO 14 servo only
- `c`: center
- `s`: stop sending servo pulses
- `flap 50 3`: run 3 flaps at 50% amplitude
- `cfg 1150 1850 420 520 120`: update motion config without reflashing

Python control examples:

```bash
uv run python tools/bird_control.py small
uv run python tools/bird_control.py flap --scale 35 --count 5
uv run python tools/bird_control.py config --up-us 1200 --down-us 1800 --move-ms 500 --return-ms 620 --hold-ms 80
```

## Flash

```bash
./flash_esp32_s3.sh
```

Flash and open the Arduino serial monitor:

```bash
./flash_esp32_s3.sh --monitor
```

## Web Controller

Start a local web controller:

```bash
uv run python tools/bird_web.py
```

Then open:

```text
http://127.0.0.1:8765
```
