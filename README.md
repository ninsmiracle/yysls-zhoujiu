# XIAO ESP32-S3 Mechanical Bird

The firmware drives the two MG90S wing servos and hosts its own mobile control page. It is prepared for the accompanying I2S amplifier wiring, but voice input/output is intentionally out of scope for this hardware-validation step.

## Current wiring

| XIAO ESP32-S3 pin | Connection | Firmware use |
| --- | --- | --- |
| `D0` | Amplifier `DIN` | Reserved for I2S data |
| `D4` | Amplifier `LRC` | Reserved for I2S word-select |
| `D5` | Amplifier `BCLK` | Reserved for I2S clock |
| `D3` (GPIO4) | MG90S #1 signal | Servo PWM #1 |
| `D9` (GPIO8) | MG90S #2 signal | Servo PWM #2 |
| `UUSB` | Amplifier `VIN` | Amplifier power |
| `GND` | Amplifier `GND`, servo supply ground | Shared ground |

The two servo **signal** wires are independent: do not join `D3` and `D9`. Their power wires must not connect to either GPIO. The servos require a supply that can sustain their stall/current peaks; a bare 3.7 V Li-ion cell is below the usual MG90S 4.8--6 V operating range, so validate the servo power rail and shared ground before attempting motion.

## Mobile Wi-Fi control

The S3 itself serves the phone page; a computer is not needed after the initial flash.

Future coding agents: read [AGENTS.md](AGENTS.md) before flashing or troubleshooting. It records the minimal safe flash/provisioning chain and the USB/download-mode pitfalls specific to this board.

1. On first boot, or when the saved Wi-Fi cannot be reached within 20 seconds, it creates a temporary open AP named `WoodBird-Setup-xxxxxx`.
2. Connect a phone to that AP. If the captive page does not open automatically, browse to `http://192.168.4.1`.
3. The page scans nearby 2.4 GHz Wi-Fi networks. Select one to fill the SSID automatically, enter its password, and use **显示刚输入的密码** to verify the entry before saving. Credentials are saved only in the S3's NVS and are never returned by the page or printed to serial.
4. Keep the phone on the setup AP while the device attempts the join. The page reports either a failure or the assigned LAN IP. On success the setup AP remains available for two minutes so the page can be read, then closes automatically.
5. Reconnect the phone to the same Wi-Fi and open the reported IP. `http://wood-bird.local` remains a convenience hostname; if it is not resolved by the phone/router, use the reported IP or locate the device in the router's DHCP client list by hostname `wood-bird`.

The control page provides 25%, 50%, and 100% flaps, independent D3/D9 pulse sliders, center, and a stop button. The provisioning AP is open only while the device is unconfigured or cannot reach saved Wi-Fi; the normal control page has no authentication, so use it only on a trusted LAN.

To deliberately reset saved Wi-Fi, connect USB serial and send:

```text
wifi reset
```

## Safe first run

1. With external servo power **off**, verify `D3 -> servo #1 signal`, `D9 -> servo #2 signal`, and a shared ground. Ensure the wings have clearance.
2. Compile first; do not upload yet:

   ```bash
   ./flash_esp32_s3.sh --compile-only
   ```

3. Upload only after the wiring check, then open the serial monitor:

   ```bash
   ./flash_esp32_s3.sh --monitor
   ```

4. On boot, the firmware emits no PWM and does not move either wing. With power applied and clearance confirmed, send `test` for a 10% dual-wing flap.

The default motion range is intentionally narrow (`1400--1600 us`). Adjust it gradually only after `test` is safe. `s` immediately stops PWM and releases both signal pins.

## Serial commands

- `test`: 10% dual-servo flap; use this first
- `f` / `m`: configured flap at 100% / 50% amplitude
- `a` / `b`: three configured flaps at 100% / 50% amplitude
- `c`: center both servos at 1500 us
- `s`: stop PWM and release both servo signal pins
- `pulse 1500` or `pulse 1450 1550`: calibrate matching or independent logical pulse widths, limited to 1000--2000 us
- `flap 25 3`: run three flaps at 25% amplitude
- `cfg 1400 1600 360 420 80`: update `up`, `down`, downstroke duration, return duration, and endpoint hold
- `rev2 0` / `rev2 1`: set whether the `D9` servo is electrically reversed (default `1`, suitable for a usual mirror-mounted wing pair)
- `wifi reset`: delete saved Wi-Fi and start the temporary provisioning AP
- `status`: display configuration and PWM state

## Python environment

This project uses `uv` for its local serial-control tools.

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

Python control examples:

```bash
uv run python tools/bird_control.py test
uv run python tools/bird_control.py small
uv run python tools/bird_control.py flap --scale 25 --count 3
```

## Flash

The default board profile is the XIAO ESP32-S3 (`esp32:esp32:XIAO_ESP32S3`).

```bash
./flash_esp32_s3.sh
./flash_esp32_s3.sh --monitor
```

## Web controller

Start a local controller after the safe serial tests have passed:

```bash
uv run python tools/bird_web.py
```

Then open <http://127.0.0.1:8765>.
