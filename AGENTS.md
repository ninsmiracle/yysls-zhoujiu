# WoodBird: future-agent runbook

This repository controls a XIAO ESP32-S3 mechanical bird. Read this file before changing firmware, flashing, or diagnosing Wi-Fi.

## Hardware facts that must not be guessed

- Board FQBN: `esp32:esp32:XIAO_ESP32S3`.
- Servo signals: `D3` / GPIO4 and `D9` / GPIO8. D0/D4/D5 are reserved for the I2S amplifier.
- Use 50 Hz, 14-bit LEDC PWM. Keep pulse widths within 1000--2000 us and leave PWM released until an explicit motion command.
- Before any physical flash or motor test, require confirmation that independent battery/servo power is off. USB-only programming is the baseline.
- Never print, log, commit, or repeat Wi-Fi passwords. Do not copy them from screenshots.

## Minimal correct operation chain

1. Inspect the current worktree and preserve unrelated user edits.
2. Compile first:

   ```bash
   ./flash_esp32_s3.sh --compile-only
   ```

3. After the user confirms external power is off, flash the detected current port:

   ```bash
   ./flash_esp32_s3.sh --port /dev/cu.usbmodemNNN --upload-speed 115200
   ```

   A successful `Hash of data verified` means only that flash was written. It does not prove Wi-Fi, HTTP, or servo behavior.

4. Read firmware state using the repository helper, not a default pyserial open:

   ```bash
   uv run python tools/bird_control.py --port /dev/cu.usbmodemNNN status
   ```

   The helper sets `dtr=True` and `rts=False` before opening USB-Serial/JTAG. Other DTR/RTS combinations can reset this XIAO into its ROM downloader.

5. For first-time provisioning, the **phone** joins `WoodBird-Setup-xxxxxx` and opens `http://192.168.4.1`. The page scans Wi-Fi, saves credentials, and reports the actual DHCP LAN IP. Keep Codex's computer on its current Wi-Fi; do not automatically join the setup AP from the computer.

6. The success criterion is: phone sees the AP -> provisioning page reports a LAN IP -> phone reconnects to the same LAN -> `http://<reported-ip>` loads the control page. Test a safe servo action separately only after mechanical clearance and power checks.

## Networking rules

- The setup AP address is always `192.168.4.1`; the LAN address is DHCP-assigned and must be read from the provisioning page or `status` output each time.
- `wood-bird.local` is mDNS/Bonjour, not ordinary DNS. It is optional only; do not make it the primary link or use its failure as proof that provisioning failed.
- `WL_CONNECTED`, `softAP()` success, a hash-verified flash, a visible SSID, and a loaded browser page are distinct checks. Do not collapse them into one claim.
- macOS command-line Wi-Fi scans can disagree with the system Wi-Fi UI. Do not declare the AP absent until it has been checked from a phone near the board.
- Use serial recovery commands only when the serial link is available: `status`, `wifi ap`, `wifi connect`, and `wifi reset`. `wifi reset` deletes saved Wi-Fi credentials.

## Download-mode recovery

- USB connection alone does **not** put the S3 in download mode. Boot mode is sampled at reset.
- A log containing `boot:0x0 (DOWNLOAD)` means the application is not running. Do not debug Wi-Fi yet.
- Do not use esptool `--after no-reset` unless intentionally keeping the chip in the downloader. After flashing, allow a normal reset/power-cycle with `B/BOOT` released, then query `status` with the helper above.
- Never run a full flash erase merely to retry provisioning; it clears stored credentials. An erase requires explicit user authorization.

## Current mobile flow

`WoodBird-Setup-xxxxxx` -> `http://192.168.4.1` -> select 2.4 GHz Wi-Fi -> page shows DHCP IP -> `http://<DHCP-IP>` for wing control.
