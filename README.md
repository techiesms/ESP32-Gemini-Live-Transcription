# ESP32 Gemini Live Transcription

Real-time speech-to-text on an **ESP32-S3** with an **INMP441** I2S microphone, using Google's **Gemini 3.5 Transcribe Live API**.

Words are typed on the serial terminal **while you speak**, like the mic button on a phone keyboard. Earlier words are corrected on the fly (e.g. `ESP 32` → `ESP32.`), and when you pause, the line is finished and a new one starts.

It works in **85+ languages**, and you can switch language mid-sentence: English, Hindi, Gujarati, Hinglish and more, with no settings to change.

![Wiring diagram](images/wiring_diagram.png)

---

## ✨ Features

- ⚡ **Real-time.** Text appears while you're still talking, not after you stop.
- ✏️ **Live corrections.** The line is refined as you speak, then finalised when you pause.
- 🌍 **85+ languages** with automatic detection, including mid-sentence switching.
- 🔘 **Start / stop** with the board's **BOOT** button (or the **Enter** key in the terminal).
- 🔌 **One open WebSocket** to Gemini, with automatic reconnection.
- 🧩 **Simple hardware:** just an ESP32-S3 and a ~$2 I2S mic.

---

## 🧠 How it works

Most speech-to-text setups work like a **voice note**: record the whole sentence → upload it over HTTP → wait → get the text. You always wait until you stop speaking.

Gemini Live works like a **phone call**:

```
 INMP441 mic ──I2S──► ESP32-S3 ──── WebSocket (always open) ────► Gemini 3.5 Transcribe Live
                        │   every 100 ms: 1,600 samples, 16 kHz,       │
                        │   16-bit PCM, base64 in JSON                 │
                        │                                              │
                        ◄──── interim text (≈2×/s, keeps improving) ───┤
                        ◄──── final text (when you pause) ─────────────┘
                        │
                        ▼
                 Serial terminal: only the changed characters are re-typed
```

1. On boot the ESP32 joins Wi-Fi and opens **one secure WebSocket** to the Gemini Live API.
2. It sends a **setup** message choosing the model `gemini-3.5-transcribe-live`.
3. While listening, it reads **100 ms of audio** from the mic, converts it to 16-bit PCM, base64-encodes it and streams it (about 10 messages per second).
4. Gemini sends back:
   - `interimInputTranscription`: the current line so far, updated about twice a second.
   - `inputTranscription`: the final, corrected line after you pause.
5. The sketch compares the new line with what is already on screen and only erases and re-types the part that changed, using backspaces.
6. Pressing **stop** sends `audioStreamEnd`, so Gemini finishes the half-spoken sentence right away.

---

## 🛠️ Hardware

| Part | Notes |
|---|---|
| ESP32-S3 dev board | Tested on an ESP32-S3-N16R8 DevKitC-1 style board (16 MB flash, 8 MB PSRAM) |
| INMP441 I2S MEMS microphone | Any common INMP441 breakout |
| Jumper wires | 6 wires |
| USB cable | Micro-USB (use the **UART** port for flashing/monitoring) |

### Wiring

| INMP441 | ESP32-S3 |
|---|---|
| VDD | 3V3 |
| GND | GND |
| L/R | GND *(selects the left channel)* |
| SD | GPIO 4 |
| SCK | GPIO 5 |
| WS | GPIO 6 |

> ⚠️ Power the INMP441 from **3.3 V only**, not 5 V.
> Different INMP441 modules place the pins differently, so always follow the labels printed on your module.

---

## 💻 Software (tested versions)

| Tool / library | Version | Link |
|---|---|---|
| Arduino IDE | 2.3.7 | https://www.arduino.cc/en/software |
| arduino-cli *(optional)* | 1.1.0 | https://arduino.github.io/arduino-cli/ |
| ESP32 boards package by Espressif | **3.3.11** (needs 3.x for `ESP_I2S.h`) | https://github.com/espressif/arduino-esp32 |
| WebSockets by Markus Sattler | 2.7.2 | https://github.com/Links2004/arduinoWebSockets |
| ArduinoJson by Benoit Blanchon | 7.4.3 (must be v7.x) | https://github.com/bblanchon/ArduinoJson |

`WiFi.h`, `ESP_I2S.h` and `mbedtls/base64.h` come with the ESP32 boards package; don't install them separately.

---

## 🚀 Getting started

### 1. Install the ESP32 boards package
In Arduino IDE go to **File → Preferences → Additional boards manager URLs** and add:
```
https://espressif.github.io/arduino-esp32/package_esp32_index.json
```
Then **Tools → Board → Boards Manager**, search **esp32** and install **3.3.11**.

### 2. Install the libraries
**Sketch → Include Library → Manage Libraries**, then install:
- **WebSockets** (pick the one by *Markus Sattler*)
- **ArduinoJson** (v7.x)

### 3. Get a free Gemini API key
1. Open **https://aistudio.google.com/apikey**
2. Sign in and click **Create API key**
3. Copy the key

### 4. Add your settings
Open `esp32_gemini_dictation.ino` and fill in:
```cpp
const char* WIFI_SSID  = "SSID";          // your Wi-Fi name (2.4 GHz)
const char* WIFI_PASS  = "PASS";          // your Wi-Fi password
const char* GEMINI_KEY = "GeminiAPIKey";  // your Gemini API key
```

### 5. Upload
- **Board:** Tools → Board → esp32 → **ESP32S3 Dev Module** (leave the other options at their defaults)
- **Port:** select your board's port and click **Upload**

Or with arduino-cli:
```bash
arduino-cli compile --fqbn esp32:esp32:esp32s3 -u -p <PORT> esp32_gemini_dictation
```

---

## ▶️ Usage

1. Open a serial monitor at **115200 baud**.
2. Wait for `Ready - press BOOT (or Enter) to start listening.`
3. Press **BOOT** (or **Enter**) and start speaking. The text appears as you talk.
4. Press **BOOT** (or **Enter**) again to stop.

```
[mic ON]  listening... (press BOOT to stop)
Hello, this is a live speech to text demo on the ESP32.
अभी मैं हिंदी में बात कर रहा हूं।
હું આની જોડે ગુજરાતીમાં પણ વાત કરી શકું છું.
[mic OFF] stopped. (press BOOT to start)
```

### Which serial monitor?
The live corrections use **backspace characters**, and the **Arduino IDE Serial Monitor does not support backspace**: you would see blank gaps instead of corrections.

- **Best:** use a real terminal:
  ```bash
  arduino-cli monitor -p <PORT> -c baudrate=115200
  ```
- **Arduino IDE only:** set `USE_BACKSPACE = false` in the sketch. Each sentence is then printed once, after you pause.

> Only one program can use the serial port at a time. Close the Arduino IDE Serial Monitor before opening another monitor or uploading.

---

## ⚙️ Settings in the sketch

| Setting | Default | What it does |
|---|---|---|
| `MODEL` | `gemini-3.5-transcribe-live` | Transcription-only Live model |
| `USE_BACKSPACE` | `true` | `true` = live typing with corrections; `false` = print finished lines only |
| `MIC_SHIFT` | `14` | Mic volume; smaller = louder (try 11–12 if quiet) |
| `MIC_SCK / MIC_WS / MIC_SD` | `5 / 6 / 4` | Mic pins |
| `BUTTON_PIN` | `0` | BOOT button, used for start/stop |

---

## 💸 Cost & free tier

- Audio is only sent **while listening**. When stopped, nothing is streamed and no tokens are used.
- The free tier has **per-minute and per-day limits**. They don't reset monthly. You can see your current limits on the **Rate Limits** page in Google AI Studio.
- Limits and pricing change over time, so check AI Studio for the latest.

---

## 🩺 Troubleshooting

| Problem | Fix |
|---|---|
| Blank gaps instead of corrections | Use a terminal monitor, or set `USE_BACKSPACE = false` |
| `Serial port busy` | Close the Arduino IDE Serial Monitor (or any other monitor) first |
| Stuck at `Connecting to Wi-Fi…` | Check SSID/password; the ESP32 only supports **2.4 GHz** Wi-Fi |
| Connects but no text appears | Check the mic wiring and that L/R goes to GND; try `MIC_SHIFT = 12` |
| `Disconnected. Reconnecting...` now and then | Normal: Live sessions have time limits, and the sketch reconnects automatically |
| Connection times out on slow Wi-Fi | Build with a longer timeout: `--build-property "compiler.cpp.extra_flags=-DWEBSOCKETS_TCP_TIMEOUT=15000"` |
| Text sometimes switches script (e.g. Roman → Devanagari) | Normal: Gemini corrects the line once it's sure of the language |

---

## 💡 Project ideas

- 🏠 **Voice-controlled switchboard:** "light on", "pankha band karo", in any language
- 🌐 **Live translation display:** speak in one language, show text in another
- 🗣️ **Two-way translator:** add a speaker and buttons for each direction
- 🧓 **Assistance device:** send an alert to family when someone says "help"
- 📋 **Hands-free logger:** speak readings straight into a spreadsheet

---

## 🔒 Security

Never commit your real **API key** or **Wi-Fi password**. Replace them with placeholders before pushing to GitHub, and if a key is ever exposed, delete it in AI Studio and create a new one.

---

## 📺 Made by techiesms

If this project helped you, ⭐ star the repo and subscribe to the channel for more electronics, IoT and AI projects.

**Explore · Learn · Share**
