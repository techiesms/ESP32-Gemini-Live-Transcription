/*
  =====================================================================
   LIVE DICTATION  —  ESP32-S3 + INMP441  (like a phone keyboard mic)
  =====================================================================
   Speak, and the words are typed on the Serial Monitor WHILE you talk.
   Earlier words get corrected on the fly (e.g. "ESP 32" -> "ESP32."),
   and when you pause the line is finished and a new one starts.
   No AI replies — it only types what you say.
   Press the BOOT button (or Enter in the terminal) to start / stop listening.

   How: Gemini Live with the transcription model "gemini-3.5-transcribe-live".
        It sends the whole current line ~2x per second
        (serverContent.interimInputTranscription), then the final line
        (serverContent.inputTranscription) when you pause.
        We only print what changed, using backspaces to fix corrections.

   Viewing: use a real terminal so the backspaces work, e.g.
        arduino-cli monitor -p <port> -c baudrate=115200
     (Arduino IDE's Serial Monitor ignores backspace; set
      USE_BACKSPACE = false to print each finished line only.)

   Hardware : ESP32-S3 + INMP441 I2S mic
   Wiring   : INMP441  VDD -> 3.3V   GND -> GND   L/R -> GND
                         SCK -> GPIO 4  WS -> GPIO 5  SD -> GPIO 6
  ---------------------------------------------------------------------
   TESTED WITH (these exact versions)
  ---------------------------------------------------------------------
   Arduino IDE        : 2.3.7   https://www.arduino.cc/en/software
                        (also built with arduino-cli 1.1.0)

   ESP32 boards package: "esp32" by Espressif Systems, version 3.3.11
        Install: File > Preferences > Additional boards manager URLs, add
          https://espressif.github.io/arduino-esp32/package_esp32_index.json
        then Tools > Board > Boards Manager > search "esp32" > install 3.3.11
        Source : https://github.com/espressif/arduino-esp32
        Needs 3.x or newer (uses ESP_I2S.h, which 2.x does not have).

   Board settings      : Tools > Board > esp32 > "ESP32S3 Dev Module"
                         (all other Tools options left at their defaults)

   Libraries to install (Sketch > Include Library > Manage Libraries):
     1. WebSockets  by Markus Sattler   version 2.7.2
          https://github.com/Links2004/arduinoWebSockets
          (search "WebSockets" — pick the one by Markus Sattler)
     2. ArduinoJson by Benoit Blanchon  version 7.4.3  (must be v7.x)
          https://github.com/bblanchon/ArduinoJson   https://arduinojson.org

   Already included in the ESP32 boards package (do NOT install separately):
     WiFi.h, ESP_I2S.h, mbedtls/base64.h

   Optional: on a slow / weak Wi-Fi network the WebSockets library's
   default 5 s connect timeout can be too short. This demo was flashed
   with a 15 s timeout using arduino-cli:
     arduino-cli compile --fqbn esp32:esp32:esp32s3 \
       --build-property "compiler.cpp.extra_flags=-DWEBSOCKETS_TCP_TIMEOUT=15000" ...
   (On a good network the Arduino IDE default works fine.)
  =====================================================================
*/

#include <WiFi.h>
#include <WebSocketsClient.h>
#include <ArduinoJson.h>
#include <ESP_I2S.h>
#include "mbedtls/base64.h"

// ---------------- 1. YOUR SETTINGS ----------------
const char* WIFI_SSID  = "SSID";
const char* WIFI_PASS  = "PASS";
const char* GEMINI_KEY = "GeminiAPIKey";

const char* MODEL = "gemini-3.5-transcribe-live";   // transcription-only Live model

// true  = live typing with corrections (needs a terminal that honours backspace)
// false = only print each finished sentence (works in Arduino IDE Serial Monitor)
const bool USE_BACKSPACE = true;

// ---------------- 2. MIC ----------------
#define MIC_SCK 4
#define MIC_WS  5
#define MIC_SD  6

const int SAMPLE_RATE = 16000;
const int CHUNK       = SAMPLE_RATE / 10;   // 100 ms = 1600 samples
const int MIC_SHIFT   = 14;                 // smaller = louder (try 11-12 if quiet)

// ---------------- 3. OBJECTS & BUFFERS ----------------
I2SClass mic;
WebSocketsClient ws;
bool geminiReady = false;
bool listening   = false;   // starts OFF, like tapping the mic on a phone keyboard

uint32_t stoppedAt = 0;     // when we pressed stop (0 = not stopping)

#define BUTTON_PIN 0       // BOOT button on most ESP32-S3 boards

int32_t rawSamples[CHUNK];
int16_t pcmSamples[CHUNK];
char    base64Audio[4400];
char    jsonMsg[4500];

String shown = "";   // what is currently typed on the line we're building

// ---------------- 4. TYPING ON THE SERIAL LINE ----------------
// Number of characters on screen in a UTF-8 string (skip continuation bytes),
// so Hindi/other scripts erase the right number of cells.
int screenChars(const String& s, int from) {
  int n = 0;
  for (int i = from; i < (int)s.length(); i++)
    if (((uint8_t)s[i] & 0xC0) != 0x80) n++;
  return n;
}

// Turn the line on screen from `shown` into `text`, printing only the difference.
void typeLine(const String& text) {
  int p = 0;                                     // length of common start
  int maxP = min(shown.length(), text.length());
  while (p < maxP && shown[p] == text[p]) p++;
  while (p > 0 && ((uint8_t)text[p] & 0xC0) == 0x80) p--;   // stay on a char boundary

  for (int i = screenChars(shown, p); i > 0; i--) Serial.print("\b \b");   // erase changed tail
  Serial.print(text.substring(p));                                         // type new tail
  shown = text;
}

// ---------------- 5. GEMINI ----------------
void sendSetup() {
  JsonDocument doc;
  doc["setup"]["model"] = String("models/") + MODEL;
  doc["setup"]["inputAudioTranscription"].to<JsonObject>();
  String out;
  serializeJson(doc, out);
  ws.sendTXT(out);
}

void sendMicAudio() {
  mic.readBytes((char*)rawSamples, sizeof(rawSamples));
  for (int i = 0; i < CHUNK; i++) {
    int32_t s = rawSamples[i] >> MIC_SHIFT;
    pcmSamples[i] = constrain(s, -32768, 32767);
  }
  size_t len = 0;
  mbedtls_base64_encode((uint8_t*)base64Audio, sizeof(base64Audio), &len,
                        (uint8_t*)pcmSamples, sizeof(pcmSamples));
  base64Audio[len] = 0;
  snprintf(jsonMsg, sizeof(jsonMsg),
           "{\"realtimeInput\":{\"audio\":{\"data\":\"%s\",\"mimeType\":\"audio/pcm;rate=16000\"}}}",
           base64Audio);
  ws.sendTXT(jsonMsg);
}

void handleGeminiMessage(uint8_t* payload, size_t length) {
  JsonDocument filter;
  filter["setupComplete"] = true;
  filter["serverContent"]["interimInputTranscription"]["text"] = true;
  filter["serverContent"]["inputTranscription"]["text"] = true;

  JsonDocument msg;
  if (deserializeJson(msg, (const char*)payload, length,
                      DeserializationOption::Filter(filter))) return;

  if (!msg["setupComplete"].isNull()) {
    geminiReady = true;
    Serial.println(listening ? "Ready - listening.\n"
                             : "Ready - press BOOT (or Enter) to start listening.\n");
    return;
  }

  // Live, still-changing line while you talk
  const char* interim = msg["serverContent"]["interimInputTranscription"]["text"];
  if (interim && USE_BACKSPACE) typeLine(interim);

  // Final line after you pause
  const char* done = msg["serverContent"]["inputTranscription"]["text"];
  if (done) {
    if (USE_BACKSPACE) typeLine(done);
    else Serial.print(done);
    Serial.println();
    shown = "";
    if (stoppedAt) printMicOff();
  }
}

void onWebSocketEvent(WStype_t type, uint8_t* payload, size_t length) {
  switch (type) {
    case WStype_CONNECTED:
      Serial.println("Connected to Gemini.");
      sendSetup();
      break;
    case WStype_DISCONNECTED:
      if (shown.length()) { Serial.println(); shown = ""; }
      Serial.println("Disconnected. Reconnecting...");
      geminiReady = false;
      break;
    case WStype_TEXT:
    case WStype_BIN:
      handleGeminiMessage(payload, length);
      break;
    default:
      break;
  }
}

// ---------------- 6. START / STOP ----------------
// Press the BOOT button (or Enter in the serial terminal) to toggle listening.
void startListening() {
  if (stoppedAt) printMicOff();
  listening = true;
  Serial.println("[mic ON]  listening... (press BOOT to stop)");
}

void stopListening() {
  listening = false;
  // Tell Gemini the audio has ended: it finishes the half-spoken line right away.
  // The "mic OFF" note is printed once that final line arrives (or after 1.5 s).
  if (geminiReady) ws.sendTXT("{\"realtimeInput\":{\"audioStreamEnd\":true}}");
  stoppedAt = millis();
}

void printMicOff() {
  if (shown.length()) { Serial.println(); shown = ""; }
  Serial.println("[mic OFF] stopped. (press BOOT to start)");
  stoppedAt = 0;
}

void checkToggle() {
  static bool lastLevel = HIGH;
  static uint32_t lastChange = 0;
  bool pressed = false;

  bool level = digitalRead(BUTTON_PIN);
  if (level != lastLevel && millis() - lastChange > 50) {    // 50 ms debounce
    lastChange = millis();
    lastLevel = level;
    if (level == LOW) pressed = true;                        // button pulls to GND
  }
  while (Serial.available()) {                               // Enter key also toggles
    char c = Serial.read(); if (c == '\n' || c == '\r') pressed = true;
  }

  if (pressed) listening ? stopListening() : startListening();
}

// ---------------- 7. SETUP / LOOP ----------------
void setup() {
  Serial.begin(115200);
  delay(1000);
  pinMode(BUTTON_PIN, INPUT_PULLUP);

  mic.setPins(MIC_SCK, MIC_WS, -1, MIC_SD);
  if (!mic.begin(I2S_MODE_STD, SAMPLE_RATE, I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_MONO)) {
    Serial.println("Mic init failed! Check wiring.");
    while (true) delay(1000);
  }

  Serial.print("Connecting to Wi-Fi");
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  while (WiFi.status() != WL_CONNECTED) { delay(300); Serial.print("."); }
  Serial.println(" connected!");
  WiFi.setSleep(false);

  String path = "/ws/google.ai.generativelanguage.v1beta.GenerativeService.BidiGenerateContent?key=";
  path += GEMINI_KEY;
  ws.beginSSL("generativelanguage.googleapis.com", 443, path.c_str());
  ws.onEvent(onWebSocketEvent);
  ws.setReconnectInterval(3000);
}

void loop() {
  ws.loop();
  checkToggle();
  if (stoppedAt && millis() - stoppedAt > 1500) printMicOff();   // nothing was said
  if (geminiReady && listening) sendMicAudio();
  else delay(5);
}
