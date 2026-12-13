/*
 * EMO Robot v10 (ESP32-C3) firmware
 * Copyright (c) 2026 Ak҉r0nyx (github.com/adammohvmed-blip)
 * Licensed under CC BY-NC-ND 4.0 — https://creativecommons.org/licenses/by-nc-nd/4.0/
 * Credit required. No commercial use. No distribution of modified versions.
 */

#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <ArduinoJson.h>
#include <WiFi.h>
#include <WiFiManager.h>
#include <HTTPClient.h>
#include <WebSocketsServer.h>
#include <WebServer.h>
#include <ArduinoOTA.h>
#include <Update.h>
#include <EEPROM.h>
#include <time.h>
#include <math.h>

#define OTA_PASSWORD "emo"
#define OTA_HOSTNAME "emo"

#define NTP1 "pool.ntp.org"
#define NTP2 "time.nist.gov"

#define WX_LAT "30.0444"
#define WX_LON "31.2357"
#define TZ_OFFSET_SEC 10800

#define I2C_SDA 9
#define I2C_SCL 8
#define PIN_DAC 6
#define TOUCH_PIN 3

#define SCREEN_W 128
#define SCREEN_H 64
#define OLED_ADDR 0x3C
Adafruit_SSD1306 display(SCREEN_W, SCREEN_H, &Wire, -1);

WebSocketsServer wsServer(81);
WebServer otaServer(80);
uint8_t wsClient = 255;

#define EEPROM_SIZE 512
#define EE_VOL 0
#define EE_BRIGHT 1

#define PAGE_EYES 0
#define PAGE_CLOCK 1
#define PAGE_WEATHER 2
#define PAGE_STATS 3
#define PAGE_WIFI 4
#define NUM_PAGES 5
int currentPage = PAGE_EYES;
bool pageUserSet = false;

enum Mood {
  MOOD_IDLE = 0, MOOD_HAPPY, MOOD_EXCITED, MOOD_SAD,
  MOOD_SURPRISED, MOOD_SLEEPY, MOOD_ANGRY, MOOD_LOVE,
  MOOD_CURIOUS, MOOD_PROUD, MOOD_SCARED
};
Mood currentMood = MOOD_IDLE;
bool moodActive = false;
bool moodPinned = false;
unsigned long moodEndMs = 0;

#define EYE_W 40
#define EYE_H 40
#define EYE_R 10
#define EYE_GAP 10
int lx, ly, rx, ry;
int lookDx = 0, lookDy = 0;

bool blinkActive = false;
int blinkH = EYE_H;
int blinkDir = -1;
unsigned long blinkMs = 0;
#define BLINK_STEP_MS 18
#define BLINK_IV_MS 4500

unsigned long nowMs = 0;
bool sleepMode = false;
uint8_t volume = 7;

struct BeepNote { int freq; int dur; };
BeepNote bq[16];
int bqLen = 0, bqIdx = 0;
unsigned long bqNextMs = 0;

char scrollBuf[64] = "";
bool scrollActive = false;
int scrollX = SCREEN_W;
unsigned long scrollMs = 0;
#define SCROLL_MS 28

char notifyBuf[32] = "";
char notifyIcon[8] = "";
bool notifyActive = false;
unsigned long notifyEndMs = 0;

struct TPState {
  bool active;
  bool holdFired;
  unsigned long pressMs;
  unsigned long lastMs;
};
TPState btn = { false, false, 0, 0 };

unsigned long lastIdleMs = 0;
unsigned long lastBlinkMs = 0;
unsigned long lastPageMs = 0;
#define IDLE_IV 15000
#define PAGE_IV 10000

unsigned long lastBurnMs = 0;
bool burnInvertOn = false;
unsigned long burnInvertMs = 0;
#define BURN_IV (3UL * 60 * 1000)

const char* const RAND_MSGS[] = {
  "BOX BOX BOX!", "Beep boop :)", "I love circuits", "Low on snacks",
  "Are we human?", "404: feelings", "Recharging...", "[happy noises]",
  "Vroom vroom!", "Debugging life", "*robot noises*", "Stay curious!",
  "I see you :)", "Calculating...", "Emoji loading", "Need coffee!"
};
#define NUM_RAND_MSGS 16
unsigned long lastRandMsgMs = 0;
#define RAND_MSG_IV (5UL * 60 * 1000)

int statMoods = 0, statMsgs = 0, statNotifs = 0;

struct Alarm { int h, m; bool armed; char label[20]; };
Alarm alarms[4];
int alarmCount = 0;

struct Event { char text[32]; bool active; };
Event events[4];
int eventCount = 0;

bool swRunning = false;
unsigned long swStartMs = 0;
unsigned long swElapsed = 0;
bool cdActive = false;
unsigned long cdEndMs = 0;

unsigned long lastTimeTick = 0;
unsigned long lastWxFetch = 0;
#define TIME_IV 1000
#define WX_IV (10UL * 60 * 1000)

struct TimeData {
  int h = 12, m = 0, s = 0;
  char day[4] = "---";
  bool valid = false;
} tdata;

struct WeatherData {
  float temp = 0, wind = 0;
  int code = 0;
  char desc[20] = "---";
  bool valid = false;
} wdata;

char sbuf[512];
int sbufLen = 0;

void wsSend(const char* msg);
void parseJSON(char* buf);
void resetEyes();
void drawBase();
void showEyes();
void applyMood(Mood m, bool snd = true, bool pin = false);
void startScroll(const char* txt);
void showNotify(const char* txt, const char* icon);
void showPage();
void setupOTA();
void fetchWeather();
void pageClock();
void pageWeather();
void pageStats();
void pageWifi();

void eepromLoad() {
  EEPROM.begin(EEPROM_SIZE);
  uint8_t v = EEPROM.read(EE_VOL);
  uint8_t b = EEPROM.read(EE_BRIGHT);
  volume = (v <= 10) ? v : 7;
  if (b >= 1 && b <= 4) display.dim(b <= 2);
}

void eepromSave() {
  EEPROM.write(EE_VOL, volume);
  EEPROM.commit();
}

void wsSend(const char* msg) {
  if (wsClient != 255) wsServer.sendTXT(wsClient, msg);
}

void wsEvent(uint8_t n, WStype_t t, uint8_t* p, size_t l) {
  if (t == WStype_CONNECTED) {
    wsClient = n;
    wsSend("{\"s\":\"ok\",\"v\":10}");
  }
  if (t == WStype_DISCONNECTED) {
    if (n == wsClient) wsClient = 255;
  }
  if (t == WStype_TEXT && l > 0 && l < 511) {
    char buf[512];
    memcpy(buf, p, l);
    buf[l] = '\0';
    parseJSON(buf);
  }
}

void qBeeps(BeepNote* n, int cnt) {
  if (volume == 0) return;
  bqLen = min(cnt, 16);
  bqIdx = 0;
  for (int i = 0; i < bqLen; i++) bq[i] = n[i];
  bqNextMs = 0;
}
void tickBeeps() {
  if (bqIdx >= bqLen || nowMs < bqNextMs) return;
  if (bq[bqIdx].freq > 0 && volume > 0) tone(PIN_DAC, bq[bqIdx].freq, bq[bqIdx].dur);
  bqNextMs = nowMs + bq[bqIdx].dur + 28;
  bqIdx++;
}

void sndBoot() { BeepNote n[] = { { 440, 70 }, { 554, 70 }, { 659, 70 }, { 880, 70 }, { 1108, 150 } }; qBeeps(n, 5); }
void sndWifiOk() { BeepNote n[] = { { 800, 60 }, { 1000, 60 }, { 1200, 60 }, { 1600, 150 } }; qBeeps(n, 4); }
void sndHappy() { BeepNote n[] = { { 1200, 65 }, { 1600, 65 }, { 2000, 100 } }; qBeeps(n, 3); }
void sndSad() { BeepNote n[] = { { 800, 150 }, { 600, 150 }, { 400, 250 } }; qBeeps(n, 3); }
void sndExcited() { BeepNote n[] = { { 1800, 50 }, { 2100, 50 }, { 2400, 50 }, { 2800, 100 } }; qBeeps(n, 4); }
void sndAngry() { BeepNote n[] = { { 250, 120 }, { 200, 120 }, { 160, 120 }, { 130, 200 } }; qBeeps(n, 4); }
void sndSleepy() { BeepNote n[] = { { 800, 100 }, { 600, 150 }, { 400, 200 }, { 300, 300 } }; qBeeps(n, 4); }
void sndSurprised() { BeepNote n[] = { { 600, 40 }, { 2600, 150 } }; qBeeps(n, 2); }
void sndLove() { BeepNote n[] = { { 1046, 80 }, { 1318, 80 }, { 1568, 80 }, { 1318, 80 }, { 1046, 180 } }; qBeeps(n, 5); }
void sndCurious() { BeepNote n[] = { { 800, 60 }, { 900, 60 }, { 1050, 60 }, { 1200, 150 } }; qBeeps(n, 4); }
void sndProud() { BeepNote n[] = { { 784, 80 }, { 988, 80 }, { 1175, 80 }, { 1568, 200 }, { 0, 60 }, { 1568, 100 } }; qBeeps(n, 6); }
void sndScared() { BeepNote n[] = { { 2800, 30 }, { 0, 20 }, { 2800, 30 }, { 0, 20 }, { 2800, 30 }, { 0, 20 }, { 2200, 80 }, { 1600, 150 } }; qBeeps(n, 8); }
void sndWake() { BeepNote n[] = { { 400, 80 }, { 600, 80 }, { 900, 80 }, { 1200, 120 } }; qBeeps(n, 4); }
void sndNotify() { BeepNote n[] = { { 1318, 80 }, { 1568, 80 }, { 1760, 80 }, { 2093, 150 } }; qBeeps(n, 4); }
void sndMsg() { BeepNote n[] = { { 880, 60 }, { 1100, 90 } }; qBeeps(n, 2); }
void sndAlarm() { BeepNote n[] = { { 1000, 100 }, { 0, 50 }, { 1000, 100 }, { 0, 50 }, { 1000, 100 }, { 0, 50 }, { 1500, 300 } }; qBeeps(n, 7); }
void sndPage() { BeepNote n[] = { { 1760, 35 }, { 2200, 55 } }; qBeeps(n, 2); }
void sndClick() { if (volume > 0) tone(PIN_DAC, 2800, 20); }

void resetEyes() {
  lx = SCREEN_W / 2 - EYE_W / 2 - EYE_GAP / 2; ly = SCREEN_H / 2;
  rx = SCREEN_W / 2 + EYE_W / 2 + EYE_GAP / 2; ry = SCREEN_H / 2;
  lookDx = 0; lookDy = 0;
}
void drawBase() {
  display.clearDisplay();
  display.fillRoundRect(lx - EYE_W / 2 + lookDx, ly - EYE_H / 2 + lookDy, EYE_W, EYE_H, EYE_R, SSD1306_WHITE);
  display.fillRoundRect(rx - EYE_W / 2 + lookDx, ry - EYE_H / 2 + lookDy, EYE_W, EYE_H, EYE_R, SSD1306_WHITE);
}
void showEyes() { drawBase(); display.display(); }

void eyeHappy() {
  drawBase(); int off = EYE_H / 2;
  display.fillTriangle(lx - EYE_W / 2 - 1, ly + off, lx + EYE_W / 2 + 1, ly + 5 + off, lx - EYE_W / 2 - 1, ly + EYE_H + off, SSD1306_BLACK);
  display.fillTriangle(rx + EYE_W / 2 + 1, ry + off, rx - EYE_W / 2 - 1, ry + 5 + off, rx + EYE_W / 2 + 1, ry + EYE_H + off, SSD1306_BLACK);
  display.display();
}
void eyeSad() {
  display.clearDisplay();
  display.fillRoundRect(lx - EYE_W / 2, ly - EYE_H / 2 + 8, EYE_W, EYE_H - 8, EYE_R, SSD1306_WHITE);
  display.fillRoundRect(rx - EYE_W / 2, ry - EYE_H / 2 + 8, EYE_W, EYE_H - 8, EYE_R, SSD1306_WHITE);
  display.fillTriangle(lx - EYE_W / 2, ly - EYE_H / 2 + 8, lx, ly - EYE_H / 2 + 8, lx - EYE_W / 2, ly - EYE_H / 2 + 20, SSD1306_BLACK);
  display.fillTriangle(rx + EYE_W / 2, ry - EYE_H / 2 + 8, rx, ry - EYE_H / 2 + 8, rx + EYE_W / 2, ry - EYE_H / 2 + 20, SSD1306_BLACK);
  display.display();
}
void eyeAngry() {
  drawBase();
  display.fillTriangle(lx - EYE_W / 2, ly - EYE_H / 2, lx + EYE_W / 2, ly - EYE_H / 2, lx - EYE_W / 2, ly - EYE_H / 2 + EYE_H / 3, SSD1306_BLACK);
  display.fillTriangle(rx + EYE_W / 2, ry - EYE_H / 2, rx - EYE_W / 2, ry - EYE_H / 2, rx + EYE_W / 2, ry - EYE_H / 2 + EYE_H / 3, SSD1306_BLACK);
  display.display();
}
void eyeSurprised() {
  display.clearDisplay();
  display.drawRoundRect(lx - EYE_W / 2 - 5, ly - EYE_H / 2 - 5, EYE_W + 10, EYE_H + 10, EYE_R, SSD1306_WHITE);
  display.fillRoundRect(lx - EYE_W / 2, ly - EYE_H / 2, EYE_W, EYE_H, EYE_R, SSD1306_WHITE);
  display.drawRoundRect(rx - EYE_W / 2 - 5, ry - EYE_H / 2 - 5, EYE_W + 10, EYE_H + 10, EYE_R, SSD1306_WHITE);
  display.fillRoundRect(rx - EYE_W / 2, ry - EYE_H / 2, EYE_W, EYE_H, EYE_R, SSD1306_WHITE);
  display.display();
}
void eyeSleepy() {
  display.clearDisplay();
  display.fillRoundRect(lx - EYE_W / 2, ly - EYE_H / 4, EYE_W, EYE_H / 2, EYE_R, SSD1306_WHITE);
  display.fillRoundRect(rx - EYE_W / 2, ry - EYE_H / 4, EYE_W, EYE_H / 2, EYE_R, SSD1306_WHITE);
  display.setTextSize(1); display.setTextColor(SSD1306_WHITE);
  display.setCursor(rx + EYE_W / 2 + 3, ry - 8); display.print("z");
  display.setCursor(rx + EYE_W / 2 + 9, ry - 18); display.print("Z");
  display.display();
}
void eyeExcited() {
  display.clearDisplay();
  display.fillTriangle(lx, ly - 19, lx - 8, ly, lx + 8, ly, SSD1306_WHITE);
  display.fillTriangle(lx, ly + 19, lx - 8, ly, lx + 8, ly, SSD1306_WHITE);
  display.fillTriangle(lx - 19, ly, lx, ly - 8, lx, ly + 8, SSD1306_WHITE);
  display.fillTriangle(lx + 19, ly, lx, ly - 8, lx, ly + 8, SSD1306_WHITE);
  display.fillTriangle(rx, ry - 19, rx - 8, ry, rx + 8, ry, SSD1306_WHITE);
  display.fillTriangle(rx, ry + 19, rx - 8, ry, rx + 8, ry, SSD1306_WHITE);
  display.fillTriangle(rx - 19, ry, rx, ry - 8, rx, ry + 8, SSD1306_WHITE);
  display.fillTriangle(rx + 19, ry, rx, ry - 8, rx, ry + 8, SSD1306_WHITE);
  display.display();
}
void eyeLove() {
  display.clearDisplay();
  display.fillCircle(lx - 6, ly - 8, 9, SSD1306_WHITE);
  display.fillCircle(lx + 6, ly - 8, 9, SSD1306_WHITE);
  display.fillTriangle(lx - 14, ly - 3, lx + 14, ly - 3, lx, ly + 13, SSD1306_WHITE);
  display.fillCircle(rx - 6, ry - 8, 9, SSD1306_WHITE);
  display.fillCircle(rx + 6, ry - 8, 9, SSD1306_WHITE);
  display.fillTriangle(rx - 14, ry - 3, rx + 14, ry - 3, rx, ry + 13, SSD1306_WHITE);
  display.display();
}
void eyeCurious() {
  drawBase();
  display.setTextColor(SSD1306_BLACK); display.setTextSize(2);
  display.setCursor(rx - 6, ry - 11); display.print("?");
  display.drawFastHLine(lx - EYE_W / 2, ly - EYE_H / 2 - 4, EYE_W / 2, SSD1306_WHITE);
  display.display();
}
void eyeProud() {
  drawBase();
  display.fillRect(lx - EYE_W / 2, ly - EYE_H / 2, EYE_W, EYE_H / 3, SSD1306_BLACK);
  display.fillRect(rx - EYE_W / 2, ry - EYE_H / 2, EYE_W, EYE_H / 3, SSD1306_BLACK);
  for (int i = 0; i < 3; i++) {
    display.drawFastHLine(lx - EYE_W / 2 + i, ly - EYE_H / 2 - 3 - i, EYE_W - i * 2, SSD1306_WHITE);
    display.drawFastHLine(rx - EYE_W / 2 + i, ry - EYE_H / 2 - 3 - i, EYE_W - i * 2, SSD1306_WHITE);
  }
  display.display();
}
void eyeScared() {
  display.clearDisplay();
  display.fillRoundRect(lx - EYE_W / 2 - 5, ly - EYE_H / 2 - 5, EYE_W + 10, EYE_H + 10, EYE_R, SSD1306_WHITE);
  display.fillRoundRect(rx - EYE_W / 2 - 5, ry - EYE_H / 2 - 5, EYE_W + 10, EYE_H + 10, EYE_R, SSD1306_WHITE);
  display.fillCircle(lx + 8, ly + 8, 6, SSD1306_BLACK);
  display.fillCircle(rx + 8, ry + 8, 6, SSD1306_BLACK);
  display.display();
}
void eyeWink() {
  display.clearDisplay();
  display.fillRoundRect(lx - EYE_W / 2, ly - EYE_H / 2, EYE_W, EYE_H, EYE_R, SSD1306_WHITE);
  display.drawFastHLine(rx - EYE_W / 2, ry, EYE_W, SSD1306_WHITE);
  display.display();
}
void eyeThinking() {
  display.clearDisplay();
  display.fillRoundRect(lx - EYE_W / 2, ly, EYE_W, EYE_H / 2, EYE_R, SSD1306_WHITE);
  display.fillRoundRect(rx - EYE_W / 2, ry - EYE_H / 2, EYE_W, EYE_H, EYE_R, SSD1306_WHITE);
  display.fillRect(rx - EYE_W / 2, ry - EYE_H / 2, EYE_W, EYE_H / 3, SSD1306_BLACK);
  display.fillCircle(rx + EYE_W / 2 + 4, ry - EYE_H / 2 + 2, 2, SSD1306_WHITE);
  display.fillCircle(rx + EYE_W / 2 + 10, ry - EYE_H / 2 - 4, 3, SSD1306_WHITE);
  display.fillCircle(rx + EYE_W / 2 + 18, ry - EYE_H / 2 - 10, 4, SSD1306_WHITE);
  display.display();
}

void eyeLook(int dx, int dy) {
  lookDx = dx; lookDy = dy; drawBase(); display.display(); delay(350); lookDx = 0; lookDy = 0;
}

void startBlink() {
  if (blinkActive || moodActive) return;
  blinkActive = true; blinkH = EYE_H; blinkDir = -1; blinkMs = nowMs;
}
void tickBlink() {
  if (!blinkActive) return;
  if (nowMs - blinkMs < BLINK_STEP_MS) return;
  blinkMs = nowMs;
  display.clearDisplay();
  display.fillRoundRect(lx - EYE_W / 2, ly - blinkH / 2, EYE_W, blinkH, EYE_R, SSD1306_WHITE);
  display.fillRoundRect(rx - EYE_W / 2, ry - blinkH / 2, EYE_W, blinkH, EYE_R, SSD1306_WHITE);
  display.display();
  blinkH += blinkDir * 8;
  if (blinkH <= 2) { blinkH = 2; blinkDir = 1; }
  if (blinkH >= EYE_H) { blinkActive = false; resetEyes(); showEyes(); }
}

Mood moodFromStr(const char* s) {
  if (!s) return MOOD_IDLE;
  if (strcmp(s, "happy") == 0) return MOOD_HAPPY;
  if (strcmp(s, "excited") == 0) return MOOD_EXCITED;
  if (strcmp(s, "sad") == 0) return MOOD_SAD;
  if (strcmp(s, "surprised") == 0) return MOOD_SURPRISED;
  if (strcmp(s, "sleepy") == 0) return MOOD_SLEEPY;
  if (strcmp(s, "angry") == 0) return MOOD_ANGRY;
  if (strcmp(s, "love") == 0) return MOOD_LOVE;
  if (strcmp(s, "curious") == 0) return MOOD_CURIOUS;
  if (strcmp(s, "proud") == 0) return MOOD_PROUD;
  if (strcmp(s, "scared") == 0) return MOOD_SCARED;
  return MOOD_IDLE;
}

void applyMood(Mood m, bool snd, bool pin) {
  currentMood = m;
  moodActive = (m != MOOD_IDLE);
  moodPinned = pin;
  blinkActive = false;
  resetEyes();
  unsigned long hold = 2500;

  switch (m) {
    case MOOD_HAPPY:     eyeHappy(); if (snd) sndHappy(); hold = 2500; break;
    case MOOD_EXCITED:   eyeExcited(); if (snd) sndExcited(); hold = 3000; break;
    case MOOD_SAD:       eyeSad(); if (snd) sndSad(); hold = 3000; break;
    case MOOD_SURPRISED: eyeSurprised(); if (snd) sndSurprised(); hold = 2000; break;
    case MOOD_SLEEPY:    eyeSleepy(); if (snd) sndSleepy(); hold = 5000; break;
    case MOOD_ANGRY:     eyeAngry(); if (snd) sndAngry(); hold = 2500; break;
    case MOOD_LOVE:      eyeLove(); if (snd) sndLove(); hold = 4000; break;
    case MOOD_CURIOUS:   eyeCurious(); if (snd) sndCurious(); hold = 3000; break;
    case MOOD_PROUD:     eyeProud(); if (snd) sndProud(); hold = 2500; break;
    case MOOD_SCARED:    eyeScared(); if (snd) sndScared(); hold = 2000; break;
    default: showEyes(); moodActive = false; currentMood = MOOD_IDLE; return;
  }
  
  statMoods++;
  moodEndMs = pin ? 0xFFFFFFFFUL : nowMs + hold;
  char buf[64];
  snprintf(buf, sizeof(buf), "{\"s\":\"mood\",\"m\":%d}", (int)m);
  wsSend(buf);
}

void tickMood() {
  if (!moodActive || moodPinned) return;
  if (nowMs >= moodEndMs) {
    moodActive = false;
    currentMood = MOOD_IDLE;
    resetEyes();
    showEyes();
    if (pageUserSet && currentPage != PAGE_EYES) showPage();
  }
}

void enterSleep() {
  if (sleepMode) return;
  sleepMode = true; sndSleepy(); applyMood(MOOD_SLEEPY, false, true); wsSend("{\"s\":\"sleep\"}");
}
void exitSleep() {
  if (!sleepMode) return;
  sleepMode = false; moodActive = false; moodPinned = false; currentMood = MOOD_IDLE;
  sndWake(); resetEyes(); showEyes(); wsSend("{\"s\":\"wake\"}");
}

void doIdle() {
  switch (random(0, 8)) {
    case 0: eyeLook(-8, 0); break;
    case 1: eyeLook(8, 0); break;
    case 2: eyeLook(0, -6); break;
    case 3: eyeLook(0, 6); break;
    case 4: eyeWink(); delay(500); resetEyes(); showEyes(); break;
    case 5: eyeThinking(); delay(1200); resetEyes(); showEyes(); break;
    case 6: startBlink(); break;
    case 7:
      if (nowMs - lastRandMsgMs > RAND_MSG_IV) {
        lastRandMsgMs = nowMs;
        startScroll(RAND_MSGS[random(0, NUM_RAND_MSGS)]);
      }
      break;
  }
}

void startScroll(const char* txt) {
  strncpy(scrollBuf, txt, 63); scrollBuf[63] = '\0';
  scrollX = SCREEN_W; scrollActive = true; scrollMs = nowMs;
  sndMsg(); statMsgs++;
}
void tickScroll() {
  if (!scrollActive) return;
  if (nowMs - scrollMs < SCROLL_MS) return;
  scrollMs = nowMs;
  display.clearDisplay();
  display.fillRoundRect(38, 2, 22, 16, 4, SSD1306_WHITE);
  display.fillRoundRect(68, 2, 22, 16, 4, SSD1306_WHITE);
  display.setTextSize(1); display.setTextColor(SSD1306_WHITE);
  display.setCursor(2, 22); display.print("> MSG:");
  display.setCursor(scrollX, 38); display.print(scrollBuf);
  display.display();
  scrollX -= 2;
  if (scrollX < -(int)(strlen(scrollBuf) * 6)) {
    scrollActive = false; resetEyes(); showEyes();
    if (pageUserSet && currentPage != PAGE_EYES) showPage();
  }
}

void showNotify(const char* txt, const char* icon) {
  strncpy(notifyBuf, txt, 31); notifyBuf[31] = '\0';
  strncpy(notifyIcon, icon, 7); notifyIcon[7] = '\0';
  notifyActive = true; notifyEndMs = nowMs + 4500;
  sndNotify(); statNotifs++;
  display.clearDisplay(); display.setTextColor(SSD1306_WHITE);
  display.drawRect(0, 0, SCREEN_W, SCREEN_H, SSD1306_WHITE);
  display.drawRect(2, 2, SCREEN_W - 4, SCREEN_H - 4, SSD1306_WHITE);
  display.setTextSize(1);
  if (strcmp(icon, "alarm") == 0) { display.setCursor(4, 5); display.print("!! ALARM !!"); }
  else if (strcmp(icon, "event") == 0) { display.setCursor(4, 5); display.print("[ EVENT ]"); }
  else { display.setCursor(4, 5); display.print("[ INFO ]"); }
  display.drawFastHLine(4, 15, SCREEN_W - 8, SSD1306_WHITE);
  int len = strlen(notifyBuf);
  if (len <= 16) { display.setCursor((SCREEN_W - len * 6) / 2, 26); display.print(notifyBuf); }
  else { display.setCursor(4, 22); display.print(notifyBuf); }
  display.display();
}
void tickNotify() {
  if (!notifyActive) return;
  if (nowMs >= notifyEndMs) {
    notifyActive = false; resetEyes(); showEyes();
    if (pageUserSet && currentPage != PAGE_EYES) showPage();
  }
}

void pageClock() {
  if (!tdata.valid) { resetEyes(); showEyes(); return; }
  display.clearDisplay();
  display.fillRoundRect(SCREEN_W / 2 - 29, 10, 24, 16, 4, SSD1306_WHITE);
  display.fillRoundRect(SCREEN_W / 2 + 5, 10, 24, 16, 4, SSD1306_WHITE);
  char buf[9]; snprintf(buf, sizeof(buf), "%02d:%02d", tdata.h, tdata.m);
  display.setTextSize(2); display.setTextColor(SSD1306_WHITE);
  display.setCursor((SCREEN_W - (int)strlen(buf) * 12) / 2, 30); display.print(buf);
  display.setTextSize(1); display.setCursor(2, SCREEN_H - 9); display.print(tdata.day);
  if (tdata.s % 2 == 0) display.fillCircle(SCREEN_W - 5, SCREEN_H - 4, 2, SSD1306_WHITE);
  display.display();
}

void pageWeather() {
  if (!wdata.valid) { resetEyes(); showEyes(); return; }
  display.clearDisplay(); display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1); display.setCursor(0, 0); display.print("WEATHER");
  char buf[24]; snprintf(buf, sizeof(buf), "%.1f C", wdata.temp);
  display.setTextSize(2); display.setCursor(0, 12); display.print(buf);
  display.setTextSize(1); display.setCursor(0, 36); display.print(wdata.desc);
  snprintf(buf, sizeof(buf), "Wind:%.0fkm/h", wdata.wind); display.setCursor(0, 48); display.print(buf);
  display.drawRect(68, 48, 56, 6, SSD1306_WHITE);
  display.fillRect(69, 49, constrain((int)(wdata.wind / 60.0f * 54), 0, 54), 4, SSD1306_WHITE);
  display.display();
}

void pageStats() {
  display.clearDisplay(); display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1); display.setCursor(0, 0); display.print("SESSION STATS");
  display.drawFastHLine(0, 9, SCREEN_W, SSD1306_WHITE);
  char buf[24];
  snprintf(buf, sizeof(buf), "MOODS:  %d", statMoods); display.setCursor(0, 12); display.print(buf);
  snprintf(buf, sizeof(buf), "MSGS:   %d", statMsgs);  display.setCursor(0, 23); display.print(buf);
  snprintf(buf, sizeof(buf), "NOTIFS: %d", statNotifs); display.setCursor(0, 34); display.print(buf);
  unsigned long up = nowMs / 1000;
  snprintf(buf, sizeof(buf), "UP: %luh %lum", up / 3600, (up % 3600) / 60); display.setCursor(0, 56); display.print(buf);
  display.display();
}

void pageWifi() {
  display.clearDisplay(); display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1); display.setCursor(0, 0); display.print("WIFI + OTA");
  display.drawFastHLine(0, 9, SCREEN_W, SSD1306_WHITE);
  if (WiFi.status() == WL_CONNECTED) {
    display.setCursor(0, 12); display.print(WiFi.localIP().toString().c_str());
    display.setCursor(0, 23); display.print("WS :81  HTTP :80");
    char rb[22]; snprintf(rb, sizeof(rb), "RSSI: %d dBm", WiFi.RSSI()); display.setCursor(0, 34); display.print(rb);
    display.setCursor(0, 45); display.print("OTA: http://IP/update");
    char cli[22]; snprintf(cli, sizeof(cli), "WS CLIENT: %s", wsClient == 255 ? "NONE" : "OK"); display.setCursor(0, 56); display.print(cli);
  } else {
    display.setCursor(0, 18); display.print("DISCONNECTED");
  }
  display.display();
}

void showPage() {
  if (notifyActive || scrollActive || moodActive) return;
  sndPage();
  switch (currentPage) {
    case PAGE_EYES: resetEyes(); showEyes(); break;
    case PAGE_CLOCK: pageClock(); break;
    case PAGE_WEATHER: pageWeather(); break;
    case PAGE_STATS: pageStats(); break;
    case PAGE_WIFI: pageWifi(); break;
    default: currentPage = 0; resetEyes(); showEyes(); break;
  }
}

void parseJSON(char* buf) {
  JsonDocument doc;
  if (deserializeJson(doc, buf) != DeserializationError::Ok) return;
  const char* t = doc["t"];
  if (!t) return;

  if (strcmp(t, "ping") == 0) { wsSend("{\"s\":\"pong\"}"); return; }
  if (strcmp(t, "mood") == 0) {
    const char* v = doc["v"]; bool pin = doc["pin"] | false;
    if (v) applyMood(moodFromStr(v), true, pin); return;
  }
  if (strcmp(t, "page") == 0) {
    int v = doc["v"] | 0;
    if (v >= 0 && v < NUM_PAGES) { currentPage = v; pageUserSet = true; showPage(); }
    return;
  }
  if (strcmp(t, "msg") == 0) {
    const char* txt = doc["text"]; if (txt) startScroll(txt); return;
  }
  if (strcmp(t, "notify") == 0) {
    const char* txt = doc["text"]; const char* ico = doc["icon"] | "info";
    if (txt) showNotify(txt, ico); return;
  }
  if (strcmp(t, "volume") == 0) {
    volume = (uint8_t)constrain((int)(doc["v"] | 7), 0, 10); eepromSave(); return;
  }
  if (strcmp(t, "sleep") == 0) { enterSleep(); return; }
  if (strcmp(t, "wake") == 0) { exitSleep(); return; }
}

void tickSerial() {
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\n' || c == '\r') {
      if (sbufLen > 0) { sbuf[sbufLen] = '\0'; parseJSON(sbuf); sbufLen = 0; }
    } else if (sbufLen < 511) { sbuf[sbufLen++] = c; }
  }
}

void updateTime() {
  time_t now = time(nullptr);
  if (now < 100000) return;
  struct tm* ti = localtime(&now);
  tdata.h = ti->tm_hour; tdata.m = ti->tm_min; tdata.s = ti->tm_sec;
  tdata.valid = true;
  const char* days[] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
  strlcpy(tdata.day, days[ti->tm_wday], 4);
  if (tdata.s == 0) {
    char msg[64];
    snprintf(msg, sizeof(msg), "{\"s\":\"time\",\"h\":%d,\"m\":%d,\"s\":%d,\"day\":\"%s\"}",
             tdata.h, tdata.m, tdata.s, tdata.day);
    wsSend(msg);
  }
}

void fetchWeather() {
  if (WiFi.status() != WL_CONNECTED) return;
  HTTPClient http;
  char url[180];
  snprintf(url, sizeof(url), "https://api.open-meteo.com/v1/forecast?latitude=%s&longitude=%s&current_weather=true&wind_speed_unit=kmh", WX_LAT, WX_LON);
  http.begin(url);
  http.setTimeout(8000);
  if (http.GET() == 200) {
    String body = http.getString();
    JsonDocument doc;
    if (deserializeJson(doc, body) == DeserializationError::Ok) {
      JsonObject cw = doc["current_weather"];
      wdata.temp = cw["temperature"] | 0.0f;
      wdata.wind = cw["windspeed"] | 0.0f;
      wdata.code = cw["weathercode"] | 0;
      wdata.valid = true;
      int c = wdata.code;
      if (c == 0) strlcpy(wdata.desc, "Clear sky", 20);
      else if (c <= 3) strlcpy(wdata.desc, "Cloudy", 20);
      else if (c <= 67) strlcpy(wdata.desc, "Rain", 20);
      else strlcpy(wdata.desc, "Unknown", 20);
      
      Mood wm = MOOD_IDLE;
      if (c == 0) wm = MOOD_HAPPY;
      else if (c <= 3) wm = MOOD_IDLE;
      else if (c <= 67) wm = MOOD_SAD;
      if (wm != MOOD_IDLE) applyMood(wm, false, false);
      
      char msg[100];
      snprintf(msg, sizeof(msg), "{\"s\":\"wx\",\"t\":%.1f,\"w\":%.1f,\"c\":%d,\"d\":\"%s\"}", wdata.temp, wdata.wind, wdata.code, wdata.desc);
      wsSend(msg);
    }
  }
  http.end();
}

void handleTouch() {
  bool touched = (digitalRead(TOUCH_PIN) == HIGH);
  unsigned long now = nowMs;

  if (touched && !btn.active) {
    if (now - btn.lastMs > 50) { 
      btn.active = true;
      btn.pressMs = now;
      btn.holdFired = false;
    }
  }

  if (btn.active && !btn.holdFired && (now - btn.pressMs) > 800) {
    btn.holdFired = true;
    sndClick();
    applyMood((Mood)random(1, 11), true, false);
  }

  if (!touched && btn.active) {
    if (!btn.holdFired) {
      sndClick();
      currentPage = (currentPage + 1) % NUM_PAGES;
      pageUserSet = true;
      showPage();
    }
    btn.active = false;
    btn.lastMs = now;
  }
}

void tickBurn() {
  if (!burnInvertOn && nowMs - lastBurnMs >= BURN_IV) {
    lastBurnMs = nowMs;
    if (!moodActive && !scrollActive && !notifyActive) {
      display.invertDisplay(true); burnInvertOn = true; burnInvertMs = nowMs;
    }
  }
  if (burnInvertOn && nowMs - burnInvertMs >= 120) {
    display.invertDisplay(false); burnInvertOn = false;
  }
}

void setup() {
  Serial.begin(115200);
  randomSeed(esp_random());

  pinMode(TOUCH_PIN, INPUT);

  Wire.begin(I2C_SDA, I2C_SCL);
  if (!display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDR)) {
    while (true); 
  }
  display.clearDisplay(); display.display();
  resetEyes();
  eepromLoad();

  sndBoot();
  display.clearDisplay(); display.setTextColor(SSD1306_WHITE); display.setTextSize(1);
  display.setCursor(16, 0); display.print("EMO ROBOT  LITE");
  display.drawFastHLine(0, 10, SCREEN_W, SSD1306_WHITE);
  display.setCursor(0, 14); display.print("ESP32-C3 SUPER MINI");
  display.setCursor(0, 34); display.print("Starting WiFi Setup...");
  display.display();
  delay(2000);

  WiFiManager wifiManager;
  if (!wifiManager.autoConnect("EMO_ROBOT_SETUP")) {
    delay(3000);
    ESP.restart();  
  }

  sndWifiOk();
  display.clearDisplay(); display.setCursor(0, 0); display.print("WiFi CONNECTED!");
  display.setCursor(0, 14); display.print(WiFi.localIP().toString().c_str());
  display.display();

  configTime(TZ_OFFSET_SEC, 0, NTP1, NTP2);
  delay(1500);
  updateTime();

  wsServer.begin();
  wsServer.onEvent(wsEvent);

  fetchWeather();

  delay(2000);
  resetEyes();
  showEyes();
  lastBlinkMs = lastIdleMs = lastPageMs = lastWxFetch = lastTimeTick = lastBurnMs = millis();
}

void loop() {
  nowMs = millis();

  wsServer.loop();             
  tickSerial();                
  tickBeeps();                 
  tickBlink();                 
  tickMood();                  
  handleTouch();               
  tickScroll();                
  tickNotify();                
  tickBurn();                  

  if (nowMs - lastTimeTick >= TIME_IV) {
    lastTimeTick = nowMs;
    updateTime();
    if (currentPage == PAGE_CLOCK && !moodActive && !scrollActive && !notifyActive)
      pageClock();
  }

  if (sleepMode) return;       

  if (!moodActive && nowMs - lastBlinkMs > BLINK_IV_MS) {
    lastBlinkMs = nowMs;
    if (currentMood == MOOD_IDLE) startBlink();
  }

  if (!moodActive && nowMs - lastIdleMs > IDLE_IV) {
    lastIdleMs = nowMs;
    doIdle();
  }

  if (!moodActive && !blinkActive && !scrollActive && !notifyActive) {
    if (nowMs - lastPageMs > PAGE_IV) {
      lastPageMs = nowMs;
      if (currentPage != PAGE_EYES) showPage();
    }
  }

  if (WiFi.status() == WL_CONNECTED && nowMs - lastWxFetch >= WX_IV) {
    lastWxFetch = nowMs;
    fetchWeather();
  }
}

// ╔══════════════════════════════════════════════╗
// ║                  Ak҉r0nyx                    ║
// ║        github.com/adammohvmed-blip           ║
// ╚══════════════════════════════════════════════╝
