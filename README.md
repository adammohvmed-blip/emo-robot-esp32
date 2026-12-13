<div align="center">

# 🤖 EMO Robot — ESP32-C3 + Web Dashboard

**A tiny expressive desk robot with an OLED face, 10 moods, sound, a touch button and a browser dashboard to control it over WiFi.**

![ESP32-C3](https://img.shields.io/badge/ESP32--C3-Arduino-00979D?logo=arduino&logoColor=white)
![Dashboard](https://img.shields.io/badge/Dashboard-Vanilla%20JS-F7DF1E?logo=javascript&logoColor=black)
![License](https://img.shields.io/badge/license-CC%20BY--NC--ND%204.0-lightgrey)

<img src="docs/images/dashboard.png" alt="EMO dashboard" width="900">

</div>

> Built solo by **Ak҉r0nyx** ([@adammohvmed-blip](https://github.com/adammohvmed-blip)).

## ✨ Features

- **OLED face** (128×64 SSD1306) with blinking, idle animations and 10 moods: happy, excited, sad, surprised, sleepy, angry, love, curious, proud, scared.
- **Sound** effects for every mood, notification and page change (buzzer/DAC pin).
- **Touch button:** tap = next page, hold = random mood.
- **Pages on the OLED:** eyes, clock (NTP), weather (Open-Meteo), session stats, WiFi info.
- **Scrolling messages** and **notifications** sent from the dashboard.
- **WiFi setup portal** (WiFiManager) — no credentials in the code.
- **WebSocket control** on port `81`, plus JSON commands over Serial.
- **Dashboard** with a live OLED-face simulator, mood/page buttons, volume, raw JSON command box and a log.

### Moods

<img src="docs/images/moods.png" alt="EMO moods" width="800">

## 🗂️ Repository Structure

```text
.
├── firmware/emo_robot_v10_fixed/emo_robot_v10_fixed.ino   # ESP32-C3 sketch
├── dashboard/index.html                                   # Single-file web dashboard
├── tools/                                                 # Helper scripts (install libraries, build & upload)
├── docs/images/                                           # Screenshots
├── licenses/                                              # Other license texts (not active)
├── LICENSE                                                # Active license: CC BY-NC-ND 4.0
└── README.md
```

## 🔌 Hardware

| Part | Notes |
|------|-------|
| ESP32-C3 SuperMini | Any ESP32-C3 board should work |
| SSD1306 OLED 128×64 (I²C, address `0x3C`) | |
| Piezo buzzer | |
| Touch / button module | Reads `HIGH` when pressed |

| Signal | GPIO |
|--------|------|
| I²C SDA | 9 |
| I²C SCL | 8 |
| Buzzer (`PIN_DAC`) | 6 |
| Touch input | 3 |

## 🚀 Setup

**1. Libraries** (Arduino Library Manager):
`Adafruit GFX Library`, `Adafruit SSD1306`, `ArduinoJson` (v7), `WiFiManager` (tzapu), `WebSockets` (Markus Sattler).

**2. Board:** install the *esp32* board package in Arduino IDE, select your ESP32-C3 board.

**Shortcut with [arduino-cli](https://arduino.github.io/arduino-cli/)** — the scripts in [`tools/`](tools/) install the ESP32 core and all libraries for you, and build/upload the sketch:

```bash
./tools/install-libraries.sh            # Windows: tools\install-libraries.bat
./tools/build-and-upload.sh COM5        # your serial port
```

**3. Adjust to your location** at the top of the sketch:

```cpp
#define WX_LAT "30.0444"       // latitude for the weather page
#define WX_LON "31.2357"       // longitude
#define TZ_OFFSET_SEC 10800    // timezone offset in seconds (UTC+3 = 10800, UTC+2 = 7200)
```

**4. Upload**, then on first boot connect your phone to the WiFi network **`EMO_ROBOT_SETUP`** and pick your home WiFi. The robot shows its IP address on the OLED (and on the WIFI page).

**5. Dashboard:** open `dashboard/index.html` **from your computer** (double-click it), type the robot's IP and press **CONNECT**. It connects to `ws://<ip>:81`.

> ℹ️ Open the dashboard as a local file, not from an `https://` page (e.g. GitHub Pages): browsers block `ws://` connections from secure pages.

## 📡 Commands

The dashboard talks to the robot with small JSON messages (you can also type them in the *Raw command* box or send them over Serial):

| Command | Example |
|---------|---------|
| Ping | `{"t":"ping"}` |
| Mood | `{"t":"mood","v":"happy"}` (add `"pin":true` to keep it) |
| Page | `{"t":"page","v":1}` — 0 eyes · 1 clock · 2 weather · 3 stats · 4 WiFi |
| Scroll message | `{"t":"msg","text":"Hello!"}` |
| Notification | `{"t":"notify","text":"Hi","icon":"info"}` (`info`, `alarm`, `event`) |
| Volume | `{"t":"volume","v":7}` (0–10, saved to EEPROM) |
| Sleep / wake | `{"t":"sleep"}` · `{"t":"wake"}` |

## ⚠️ Known limitations

The dashboard UI is a bit ahead of the firmware in this version:

- The dashboard's **Music, Alarm, Countdown, Snake and Brightness** controls send commands the firmware does not handle yet, so they have no effect.
- The dashboard's page buttons list 8 pages, while the firmware has 5 (see the table above) — so only the first three (**EYES, CLOCK, WEATHER**) line up; the others map to a different page or are ignored.
- The **Weather**, **F1 Standings** and **F1 Live** cards in the dashboard load data from the internet (Open-Meteo, Jolpica, f1dash.net) in your browser, so they need internet access. The dashboard's weather location is set separately inside `dashboard/index.html` (`WX_LAT` / `WX_LON`).
- The WiFi page mentions OTA updates, but OTA is not enabled in this sketch — upload over USB.

## 📄 License

© 2026 **Ak҉r0nyx**. Licensed under **[CC BY-NC-ND 4.0](https://creativecommons.org/licenses/by-nc-nd/4.0/)** (see [`LICENSE`](LICENSE)).

- ✅ You may **share** the unmodified project, with credit to Ak҉r0nyx and a link to this repository.
- ❌ You may **not** sell it or use it commercially.
- ❌ You may **not** distribute modified versions.
- ❌ You may **not** present it as your own work.

For permission outside these terms, open an issue or contact [@adammohvmed-blip](https://github.com/adammohvmed-blip).

> The [`licenses/`](licenses/) folder holds other license texts (MIT, BSD-3-Clause, Apache-2.0, GPL-3.0, MPL-2.0, All-Rights-Reserved) for reference only. **They are not active** — the root `LICENSE` is the one that applies.

---

<div align="center">Made by <b>Ak҉r0nyx</b></div>
