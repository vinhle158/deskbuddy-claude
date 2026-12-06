# DeskBuddy Claude — Vibe Coding ESP32 Desk Monitor

> **[Tiếng Việt (Vietnamese)](README.vi.md)** | **English**

A clean E-Ink-inspired desk monitor featuring the **Claude Code Buddy** wearing pixel *"Deal With It"* sunglasses, typing on an angled 65% mechanical keyboard on **1× ESP32 + 1× 2.5" ST7789 LCD (240×320)** — no external buttons, speaker, or Bluetooth remote required.

## Features

- **4 Live Pages** (auto-cycles every 10s, or short-press onboard `BOOT` button):
  1. **Page 1 (`1:PC`)**: Real-time CPU %, RAM % (`GB used / total`), and Disk % usage.
  2. **Page 2 (`2:NET`)**: Live Download & Upload speed (`KB/s` / `Mbps`) with sparkline bars.
  3. **Page 3 (`3:VN`)**: Latest Vietnam Gold (SJC / 9999) & Fuel (RON95, E5, Diesel) prices.
  4. **Page 4 (`4:AGY`)**: Live **Antigravity** session Input Tokens (`CTX` window), Output Tokens (`LAST` step), and per-step output sparkline.
- **Built-in Wi-Fi Onboarding (Captive Portal)**: No hardcoded Wi-Fi passwords in code! Connect to `DeskBuddy-Setup` and configure Wi-Fi + PC Bridge IP at `http://192.168.4.1`.
- **Dynamic Vibe Coding Animation**: Typing speed scales automatically with CPU and network activity.
- **Browser Preview**: Open [`preview/claude_vibe_preview.html`](preview/claude_vibe_preview.html) to preview the exact `320×240` pixel layout before flashing.

---

## 🤖 1-Prompt Setup for AI Agents (Claude Code / Antigravity / Cursor)

If you use an AI coding agent, clone/open this repository and paste this **single prompt**:

```text
Set up DeskBuddy Claude on my connected ESP32 + ST7789 240x320 LCD using this repository:
1. Detect my connected ESP32 serial port and chip type (e.g., ESP32-C3 / ESP32 / ESP32-S3).
2. Ask me only for my ST7789 SPI GPIO pins (SCK, MOSI, CS, DC, RST, BL) if they differ from the defaults in firmware/deskbuddy/deskbuddy.ino.
3. Install Python dependencies (bridge/requirements.txt) and start bridge/pc_stats_server.py in the background, then print my PC's LAN IP.
4. Ensure LovyanGFX and ArduinoJson are installed, compile firmware/deskbuddy/deskbuddy.ino for my board, and flash it to the detected COM/tty port.
5. Verify clean serial boot and remind me to connect to the "DeskBuddy-Setup" Wi-Fi (http://192.168.4.1) to finish onboarding.
```

---

## 🛠️ Hardware & Wiring

You only need **1 ESP32** (tested on **ESP32-C3**) and **1 ST7789 240×320 SPI LCD**:

| ST7789 Pin | Default ESP32-C3 GPIO | Notes |
| :--- | :--- | :--- |
| `SCK` / `SCL` | `GPIO 2` | SPI Clock |
| `MOSI` / `SDA` | `GPIO 3` | SPI Data |
| `DC` | `GPIO 4` | Data / Command |
| `RST` | `GPIO 5` | Reset |
| `CS` | `GPIO 7` | Chip Select |
| `BL` / `BLK` | `3.3V` (or `-1` in code) | Set `PIN_BL` in `deskbuddy.ino` if wired to a GPIO |
| `VCC` / `GND` | `3.3V` / `GND` | Power |

*(You can change any pin at the top of [`firmware/deskbuddy/deskbuddy.ino`](firmware/deskbuddy/deskbuddy.ino).)*

---

## 📦 Manual Installation & Onboarding

### Step 1: Run the PC Bridge & Controller
Option A (Windows GUI — Recommended): Double-click **`dist/DeskBuddy.exe`** (includes the Bridge Server, live telemetry, and remote page control).

Option B (Python CLI, Windows / macOS / Linux):

```bash
cd bridge
pip install -r requirements.txt
python deskbuddy_gui.py   # GUI Controller + Bridge
# or: python pc_stats_server.py
```

Note the **Bridge IP** printed in the terminal (for example `192.168.1.100`). Make sure port `8765` is allowed through your local firewall on your LAN.

### Step 2: Flash the Firmware
1. Install **Arduino IDE** (or `arduino-cli`) with the **esp32** board package.
2. Install libraries: **`LovyanGFX`** and **`ArduinoJson`**.
3. Open [`firmware/deskbuddy/deskbuddy.ino`](firmware/deskbuddy/deskbuddy.ino), verify your LCD pins at the top, and upload to your ESP32 (for ESP32-C3 with native USB, enable `USB CDC On Boot`).

### Step 3: Wi-Fi Onboarding (First Boot)
1. On first boot (or anytime you **hold the `BOOT` / `IO9` button for 3 seconds**), the screen displays the **Setup** instructions and creates a Wi-Fi hotspot named **`DeskBuddy-Setup`**.
2. Connect your phone or PC to **`DeskBuddy-Setup`** (password: `12345678`).
3. Open **`http://192.168.4.1`** in your browser.
4. Enter your **Wi-Fi SSID**, **Wi-Fi Password**, and your **PC Bridge IP**, then click **Save & Reboot**.
5. DeskBuddy will reboot, connect to your Wi-Fi, and start Vibe Coding!
