// SPDX-License-Identifier: MIT
//
// WeatherMascots - e-paper weather station with humorous cloud/sun mascots
// Target : Waveshare ESP32-S3-ePaper-1.54G (200x200, black/white/yellow/red)
//
// Weather data by Open-Meteo.com (CC BY 4.0) - https://open-meteo.com/
//
// Copy config.example.h to config.h and edit it BEFORE compiling.
// The Waveshare display driver is NOT included: see README.md.

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <Adafruit_GFX.h>
#include <Fonts/FreeSansBold9pt7b.h>
#include <Fonts/FreeSansBold12pt7b.h>
#include <Fonts/FreeSans9pt7b.h>
#include <time.h>
#include "esp_sleep.h"
#include "esp_random.h"
#include "driver/rtc_io.h"
#include "driver/gpio.h"

#include "config.h"          // your personal settings (not versioned)
#include "DEV_Config.h"      // Waveshare driver (see README.md)
#include "EPD_1in54g.h"

// ---- Board pins (Waveshare ESP32-S3-ePaper-1.54G) ----
#define PIN_EPD_PWR  6       // panel power, LOW = on
#define PIN_BAT      17      // battery latch, must stay HIGH
#define PIN_BTN_BOOT 0
#define PIN_BTN_PWR  18

#define COL_K 0   // black
#define COL_W 1   // white
#define COL_Y 2   // yellow
#define COL_R 3   // red

class Canvas4 : public Adafruit_GFX {
 public:
  uint8_t* buf;
  Canvas4(int16_t w, int16_t h, uint8_t* b) : Adafruit_GFX(w, h), buf(b) {}
  void drawPixel(int16_t x, int16_t y, uint16_t c) override {
    if (x < 0 || y < 0 || x >= _width || y >= _height) return;
    int idx = y * (_width / 4) + (x >> 2);
    int sh = 6 - 2 * (x & 3);
    buf[idx] = (buf[idx] & ~(3 << sh)) | ((c & 3) << sh);
  }
};

static uint8_t fb[200 * 200 / 4];
Canvas4 cv(200, 200, fb);

// ---- Waveshare driver wrappers (adapt here if the function names differ) ----
void epdBegin()          { DEV_Module_Init(); EPD_1IN54G_Init(); }
void epdShow(uint8_t* b) { EPD_1IN54G_Display(b); }
void epdSleep()          { EPD_1IN54G_Sleep(); DEV_Module_Exit(); }

// ---- Weather data (48 h : today + tomorrow) ----
struct Wx {
  float temp[48], wind[48], precip[48];
  int prob[48], code[48];
  String date;      // "dd/mm" of the window start
} wx;
bool meteoOk = false;
int  winStart = DEFAULT_START;     // first hour of the 2-hour window

RTC_DATA_ATTR int lastPick[7] = { -1, -1, -1, -1, -1, -1, -1 };   // survives deep sleep

// ---------- Wi-Fi / time ----------
bool wifiConnect() {
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);     // hidden SSIDs work too
  Serial.print("Wi-Fi");
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 30000) { delay(500); Serial.print('.'); }
  bool ok = WiFi.status() == WL_CONNECTED;
  Serial.println(ok ? " connected" : " FAILED");
  return ok;
}

bool syncTime() {
  configTzTime(TZ_INFO, "pool.ntp.org", "time.google.com");
  struct tm t;
  for (int i = 0; i < 20; i++) {
    if (getLocalTime(&t, 500) && t.tm_year + 1900 >= 2024) {
      Serial.printf("Time: %02d:%02d %02d/%02d/%d\n", t.tm_hour, t.tm_min, t.tm_mday, t.tm_mon + 1, t.tm_year + 1900);
      return true;
    }
  }
  Serial.println("NTP failed");
  return false;
}

uint64_t secondsToWake(bool timeOk) {
  if (!timeOk) return 86400ULL;
  time_t now = time(nullptr);
  struct tm tg;
  localtime_r(&now, &tg);
  tg.tm_hour = WAKE_HOUR; tg.tm_min = WAKE_MIN; tg.tm_sec = 0; tg.tm_isdst = -1;
  time_t target = mktime(&tg);
  if (target <= now + 60) { tg.tm_mday += 1; tg.tm_isdst = -1; target = mktime(&tg); }
  return (uint64_t)(target - now);
}

// ---------- Weather ----------
// Window [a, a+2[ with a = winStart.
// Open-Meteo probabilities and precipitation cover the PRECEDING hour:
//   window -> entries a+1 and a+2.
// Temperature, wind, weather code are instantaneous values taken at a+1.
String meteoUrl() {
  return String("https://api.open-meteo.com/v1/forecast?latitude=") + String((double)LATITUDE, 4) +
         "&longitude=" + String((double)LONGITUDE, 4) +
         "&hourly=temperature_2m,precipitation_probability,precipitation,weather_code,wind_speed_10m"
         "&timezone=auto&forecast_days=2";
}

bool fetchWeather() {
  String body;
  {
    WiFiClientSecure c; c.setInsecure();     // public data, no secret transmitted
    HTTPClient h; h.setTimeout(15000);
    if (!h.begin(c, meteoUrl())) return false;
    int code = h.GET();
    Serial.printf("Open-Meteo HTTP %d\n", code);
    if (code != 200) { h.end(); return false; }
    body = h.getString();
    h.end();
  }
  JsonDocument doc;
  if (deserializeJson(doc, body)) { Serial.println("Weather JSON error"); return false; }
  JsonObject hr = doc["hourly"];
  JsonArray aT = hr["temperature_2m"], aP = hr["precipitation_probability"], aR = hr["precipitation"];
  JsonArray aC = hr["weather_code"], aW = hr["wind_speed_10m"];
  if (aT.size() < 30 || aP.size() < 30 || aR.size() < 30 || aC.size() < 30 || aW.size() < 30) {
    Serial.println("Weather: incomplete data"); return false;
  }
  for (int i = 0; i < 48; i++) {
    bool in = i < (int)aT.size();
    wx.temp[i]   = in ? (aT[i] | 0.0f) : 0.0f;
    wx.wind[i]   = in ? (aW[i] | 0.0f) : 0.0f;
    wx.precip[i] = in ? (aR[i] | 0.0f) : 0.0f;
    wx.prob[i]   = in ? (aP[i] | 0)    : 0;
    wx.code[i]   = in ? (aC[i] | 0)    : 0;
  }
  String t0 = String((const char*)(hr["time"][winStart] | ""));
  wx.date = (t0.length() >= 10) ? t0.substring(8, 10) + "/" + t0.substring(5, 7) : "--/--";
  int m = winStart + 1;
  Serial.printf("Weather %s window %d-%dh | %.1fC wind %.0fkm/h code %d | prob %d/%d%% rain %.1fmm\n",
                wx.date.c_str(), winStart % 24, (winStart + 2) % 24, wx.temp[m], wx.wind[m], wx.code[m],
                wx.prob[m], wx.prob[m + 1], wx.precip[m] + wx.precip[m + 1]);
  return true;
}

int codeLevel(int c) {
  if (c == 51 || c == 53 || c == 55 || c == 56 || c == 57) return 1;                 // drizzle
  if ((c >= 61 && c <= 67) || (c >= 80 && c <= 82) || c >= 95) return 2;             // rain / thunderstorm
  if ((c >= 71 && c <= 77) || c == 85 || c == 86) return 3;                          // snow
  return 0;
}

int windowLevel() {                        // 0 dry, 1 drizzle, 2 rain, 3 snow
  int lc = 0;
  for (int h = winStart; h <= winStart + 2; h++) lc = max(lc, codeLevel(wx.code[h]));
  float sum = wx.precip[winStart + 1] + wx.precip[winStart + 2];
  int lp = (sum >= 1.0f) ? 2 : (sum >= 0.1f) ? 1 : 0;
  int lvl = max(lc, lp);
  if (max(wx.prob[winStart + 1], wx.prob[winStart + 2]) < DRY_LOW) lvl = 0;
  return lvl;
}
const char* LVL_NAME[4] = { "SEC", "BRUINE", "PLUIE", "NEIGE" };   // title words, edit to translate

String hoursLabel() { return String(winStart % 24) + "H-" + String((winStart + 2) % 24) + "H"; }

// ---------- Scaled drawing primitives (origin = mascot centre) ----------
static float SC = 1.0f;
static int OX = 100, OY = 80;
static inline int sx(int v) { return OX + (int)lroundf(v * SC); }
static inline int sy(int v) { return OY + (int)lroundf(v * SC); }
static inline int sr(int r) { int v = (int)lroundf(r * SC); return v < 1 ? 1 : v; }
void gC(int x, int y, int r, uint16_t c)  { cv.fillCircle(sx(x), sy(y), sr(r), c); }
void gCO(int x, int y, int r, uint16_t c) { cv.drawCircle(sx(x), sy(y), sr(r), c); }
void gRect(int x, int y, int w, int h, uint16_t c) { cv.fillRect(sx(x), sy(y), sr(w), sr(h), c); }
void gRR(int x, int y, int w, int h, int r, uint16_t c) { cv.fillRoundRect(sx(x), sy(y), sr(w), sr(h), sr(r), c); }
void gT(int a, int b, int c2, int d, int e, int f, uint16_t col)  { cv.fillTriangle(sx(a), sy(b), sx(c2), sy(d), sx(e), sy(f), col); }
void gTO(int a, int b, int c2, int d, int e, int f, uint16_t col) { cv.drawTriangle(sx(a), sy(b), sx(c2), sy(d), sx(e), sy(f), col); }
void gL(int x1, int y1, int x2, int y2, uint16_t c) { cv.drawLine(sx(x1), sy(y1), sx(x2), sy(y2), c); }
void gLT(int x1, int y1, int x2, int y2, uint16_t c) {            // thick line (3 px)
  for (int d = -1; d <= 1; d++) cv.drawLine(sx(x1), sy(y1) + d, sx(x2), sy(y2) + d, c);
}
void cloudShape(int g, uint16_t col, int dy) {
  gC(-30, 10 + dy, 24 + g, col); gC(0, -8 + dy, 32 + g, col); gC(30, 10 + dy, 24 + g, col);
  gRR(-30 - g, 4 + dy - g, 60 + 2 * g, 30 + 2 * g, 12, col);
}
void cloud(int dy = 0) { cloudShape(3, COL_K, dy); cloudShape(0, COL_W, dy); }
void dropAt(int x, int y) {
  gC(x, y + 4, 5, COL_Y); gT(x, y - 8, x - 5, y + 2, x + 5, y + 2, COL_Y);
  gCO(x, y + 4, 5, COL_K); gL(x, y - 8, x - 5, y + 2, COL_K); gL(x, y - 8, x + 5, y + 2, COL_K);
}
void cheeks(int dy = 0) { gC(-32, 14 + dy, 6, COL_R); gC(32, 14 + dy, 6, COL_R); }
void eyesRound(int dy = 0, int r = 7) {
  gC(-16, -2 + dy, r, COL_K); gC(16, -2 + dy, r, COL_K); gC(-14, -5 + dy, 2, COL_W); gC(18, -5 + dy, 2, COL_W);
}
void bolt(int x, int y) {
  gT(x + 10, y, x - 8, y + 24, x + 5, y + 24, COL_Y); gT(x - 3, y + 18, x + 18, y + 18, x - 10, y + 48, COL_Y);
  gTO(x + 10, y, x - 8, y + 24, x + 5, y + 24, COL_K); gTO(x - 3, y + 18, x + 18, y + 18, x - 10, y + 48, COL_K);
}
void zig(int dy = 0) {
  gLT(-12, 16 + dy, -6, 12 + dy, COL_K); gLT(-6, 12 + dy, 0, 16 + dy, COL_K);
  gLT(0, 16 + dy, 6, 12 + dy, COL_K);    gLT(6, 12 + dy, 12, 16 + dy, COL_K);
}
void flake(int x, int y) {
  gL(x - 5, y, x + 5, y, COL_K); gL(x, y - 5, x, y + 5, COL_K);
  gL(x - 4, y - 4, x + 4, y + 4, COL_K); gL(x - 4, y + 4, x + 4, y - 4, COL_K);
}
void umbrella() {
  const int cyr = -14, rad = 48;
  int px[7], py[7];
  for (int i = 0; i < 7; i++) {
    float a = (180 + i * 30) * DEG_TO_RAD;
    px[i] = (int)(rad * cosf(a)); py[i] = (int)(cyr + rad * sinf(a));
  }
  for (int i = 0; i < 6; i++) gT(0, cyr, px[i], py[i], px[i + 1], py[i + 1], (i % 2 == 0) ? COL_R : COL_Y);
  for (int i = 0; i < 6; i++) { gL(px[i], py[i], px[i + 1], py[i + 1], COL_K); gL(0, cyr, px[i], py[i], COL_K); }
  gL(0, cyr, px[6], py[6], COL_K);
  gLT(px[0], cyr, px[6], cyr, COL_K);
  gLT(0, cyr, 0, 22, COL_K); gC(0, -64, 3, COL_K);
}

// ---------- Mascots : group g, variant v ----------
// g: 0 rain(4) 1 drizzle(2) 2 sun(3) 3 sunny spells(2) 4 overcast(2) 5 fog(2) 6 snow(1)
const int NVAR[7] = { 4, 2, 3, 2, 2, 2, 1 };
// Measured at scale 1 : width, y min, y max (used to centre and enlarge each mascot)
const int16_t EXT[7][4][3] = {
  { {115, -43, 82}, {115, -43, 80}, {127, -67, 64}, {115, -63, 76} },
  { {115, -43, 72}, {137, -43, 78}, {0, 0, 0}, {0, 0, 0} },
  { {125, -63, 64}, {125, -63, 64}, {125, -63, 64}, {0, 0, 0} },
  { {115, -49, 38}, {115, -64, 74}, {0, 0, 0}, {0, 0, 0} },
  { {115, -43, 38}, {123, -55, 38}, {0, 0, 0}, {0, 0, 0} },
  { {115, -43, 74}, {115, -43, 74}, {0, 0, 0}, {0, 0, 0} },
  { {127, -60, 70}, {0, 0, 0}, {0, 0, 0}, {0, 0, 0} }
};

void drawVariant(int g, int v) {
  switch (g) {
    case 0:   // RAIN
      if (v == 0) {                                   // grumpy
        cloud(); eyesRound(); gLT(-28, -17, -8, -10, COL_K); gLT(28, -17, 8, -10, COL_K); cheeks();
        gC(0, 16, 9, COL_K); gRect(-12, 6, 24, 10, COL_W); gC(0, 21, 3, COL_R);
        bolt(0, 32);
        dropAt(-40, 46); dropAt(40, 46); dropAt(-50, 68); dropAt(50, 68); dropAt(-28, 72); dropAt(28, 72);
      } else if (v == 1) {                            // happy
        cloud();
        gLT(-23, 3, -16, -5, COL_K); gLT(-16, -5, -9, 3, COL_K); gLT(9, 3, 16, -5, COL_K); gLT(16, -5, 23, 3, COL_K);
        cheeks(); gC(0, 16, 10, COL_K); gRect(-13, 5, 26, 11, COL_W); gC(0, 22, 4, COL_R);
        dropAt(-42, 50); dropAt(42, 50); dropAt(-26, 70); dropAt(26, 70); dropAt(0, 62);
      } else if (v == 2) {                            // umbrella
        umbrella(); cloud(26);
        cheeks(26); gC(0, 38, 10, COL_K); gRect(-12, 26, 24, 12, COL_W);
        gC(-16, 24, 6, COL_K); gC(16, 24, 6, COL_K); gC(-15, 22, 2, COL_W); gC(17, 22, 2, COL_W);
        dropAt(-58, 2); dropAt(58, 2); dropAt(-52, 44); dropAt(52, 44);
      } else {                                        // dizzy
        cloud();
        gLT(-22, -8, -10, 4, COL_K); gLT(-22, 4, -10, -8, COL_K); gLT(10, -8, 22, 4, COL_K); gLT(10, 4, 22, -8, COL_K);
        cheeks(); zig();
        const int sxs[3] = { -22, 0, 22 }, sys[3] = { -52, -58, -52 };
        for (int i = 0; i < 3; i++) { gC(sxs[i], sys[i], 5, COL_K); gC(sxs[i], sys[i], 3, COL_Y); }
        dropAt(-30, 56); dropAt(30, 56); dropAt(0, 66);
      }
      break;
    case 1:   // DRIZZLE
      if (v == 0) {                                   // sad
        cloud(); gC(-16, -2, 6, COL_K); gC(16, -2, 6, COL_K); gC(-15, -4, 2, COL_W); gC(17, -4, 2, COL_W);
        gLT(-28, -9, -8, -16, COL_K); gLT(28, -9, 8, -16, COL_K); cheeks();
        gC(0, 26, 8, COL_K); gRect(-10, 26, 20, 10, COL_W);
        dropAt(-30, 54); dropAt(0, 62); dropAt(30, 54);
      } else {                                        // shivering
        cloud(); gC(-16, -2, 5, COL_K); gC(16, -2, 5, COL_K); gC(-15, -4, 1, COL_W); gC(17, -4, 1, COL_W);
        cheeks(-4); zig(-6);
        gRR(-42, 26, 84, 16, 7, COL_K); gRR(-40, 28, 80, 12, 6, COL_R);
        gRR(14, 38, 18, 28, 4, COL_K);  gRR(16, 40, 14, 24, 3, COL_R);
        const int xs[2] = { -66, 60 };
        for (int i = 0; i < 2; i++) { gLT(xs[i], -4, xs[i] + 4, -12, COL_K); gLT(xs[i] + 6, -4, xs[i] + 10, -12, COL_K); }
        dropAt(-34, 58); dropAt(-8, 68); dropAt(44, 64);
      }
      break;
    case 2:   // SUN
      for (int a = 0; a < 12; a++) {
        float t = a * 30 * DEG_TO_RAD; uint16_t col = (a % 2) ? COL_R : COL_K;
        gLT((int)(cosf(t) * 44), (int)(sinf(t) * 44), (int)(cosf(t) * 62), (int)(sinf(t) * 62), col);
      }
      gC(0, 0, 40, COL_K); gC(0, 0, 37, COL_Y);
      if (v == 0) {                                   // smiling
        gC(0, 10, 12, COL_K); gRect(-14, -4, 28, 14, COL_Y);
        gC(-12, -8, 5, COL_K); gC(12, -8, 5, COL_K); gC(-11, -10, 1, COL_W); gC(13, -10, 1, COL_W);
        gC(-24, 6, 5, COL_R); gC(24, 6, 5, COL_R);
      } else if (v == 1) {                            // sunglasses
        gC(0, 12, 13, COL_K); gRect(-15, -2, 30, 14, COL_Y);
        gRR(-27, -16, 22, 14, 5, COL_K); gRR(5, -16, 22, 14, 5, COL_K); gLT(-6, -10, 6, -10, COL_K);
        gL(-23, -12, -18, -12, COL_W); gL(9, -12, 14, -12, COL_W);
        gC(-28, 10, 4, COL_R); gC(28, 10, 4, COL_R);
      } else {                                        // wink
        gC(0, 10, 12, COL_K); gRect(-14, -4, 28, 14, COL_Y); gC(8, 19, 4, COL_R);
        gC(-12, -8, 5, COL_K); gC(-11, -10, 1, COL_W);
        gLT(6, -6, 12, -12, COL_K); gLT(12, -12, 18, -6, COL_K);
        gC(-24, 6, 5, COL_R); gC(24, 6, 5, COL_R);
      }
      break;
    case 3:   // SUNNY SPELLS
      if (v == 0) {                                   // cloud + sun behind
        gC(36, -32, 17, COL_K); gC(36, -32, 14, COL_Y); cloud();
        gC(0, 12, 10, COL_K); gRect(-12, 0, 24, 12, COL_W);
        gC(-16, -2, 6, COL_K); gC(16, -2, 6, COL_K); gC(-15, -4, 2, COL_W); gC(17, -4, 2, COL_W); cheeks();
      } else {                                        // shy sun
        for (int i = 0; i < 7; i++) {
          float t = (200 + i * 23.3f) * DEG_TO_RAD; uint16_t col = (i % 2) ? COL_R : COL_K;
          gLT((int)(cosf(t) * 40), (int)(-8 + sinf(t) * 40), (int)(cosf(t) * 56), (int)(-8 + sinf(t) * 56), col);
        }
        gC(0, -8, 34, COL_K); gC(0, -8, 31, COL_Y);
        gC(-11, -16, 4, COL_K); gC(11, -16, 4, COL_K); gC(-10, -18, 1, COL_W); gC(12, -18, 1, COL_W);
        gC(-20, -6, 4, COL_R); gC(20, -6, 4, COL_R);
        cloud(36);
      }
      break;
    case 4:   // OVERCAST
      cloud();
      if (v == 0) {                                   // content
        gC(0, 12, 10, COL_K); gRect(-12, 0, 24, 12, COL_W);
        gC(-16, -2, 6, COL_K); gC(16, -2, 6, COL_K); gC(-15, -4, 2, COL_W); gC(17, -4, 2, COL_W); cheeks();
      } else {                                        // bored
        gC(-16, -2, 6, COL_K); gRect(-24, -10, 16, 8, COL_W); gLT(-24, -2, -8, -2, COL_K);
        gC(16, -2, 6, COL_K);  gRect(8, -10, 16, 8, COL_W);   gLT(8, -2, 24, -2, COL_K);
        cheeks(); gLT(-8, 16, 8, 16, COL_K);
        gC(40, -32, 3, COL_K); gC(49, -40, 4, COL_K); gC(60, -50, 5, COL_K);
      }
      break;
    case 5:   // FOG
      cloud();
      if (v == 0) {                                   // sleepy
        gLT(-22, -2, -10, -2, COL_K); gLT(10, -2, 22, -2, COL_K); cheeks(); gLT(-5, 16, 5, 16, COL_K);
      } else {                                        // ghost
        gC(-16, -2, 8, COL_K); gC(16, -2, 8, COL_K); gC(-14, -4, 3, COL_W); gC(18, -4, 3, COL_W);
        cheeks(); gC(0, 18, 6, COL_K); gC(0, 18, 3, COL_W);
      }
      gLT(-44, 48, 44, 48, COL_K); gLT(-34, 60, 50, 60, COL_K); gLT(-44, 72, 36, 72, COL_K);
      break;
    default:  // SNOW : snowman
      gC(0, 36, 31, COL_K); gC(0, 36, 28, COL_W); gC(0, -8, 23, COL_K); gC(0, -8, 20, COL_W);
      gRect(-18, -33, 36, 6, COL_K); gRect(-11, -60, 22, 27, COL_K); gRect(-11, -40, 22, 5, COL_R);
      gC(-8, -10, 3, COL_K); gC(8, -10, 3, COL_K);
      gT(0, -4, 22, 0, 0, 4, COL_Y); gTO(0, -4, 22, 0, 0, 4, COL_K);
      gC(-16, 0, 4, COL_R); gC(16, 0, 4, COL_R);
      gC(-10, 6, 1, COL_K); gC(-5, 9, 1, COL_K); gC(0, 10, 1, COL_K); gC(5, 9, 1, COL_K); gC(10, 6, 1, COL_K);
      gRR(-24, 12, 48, 10, 5, COL_K); gRR(-22, 14, 44, 6, 3, COL_R);
      gRR(10, 18, 12, 26, 3, COL_K);  gRR(12, 20, 8, 22, 2, COL_R);
      gLT(-28, 30, -54, 16, COL_K); gLT(28, 30, 54, 16, COL_K); gC(0, 34, 3, COL_K); gC(0, 46, 3, COL_K);
      flake(-58, -30); flake(58, -24); flake(-52, 64); flake(56, 60);
      break;
  }
}

// Centre and enlarge the mascot in the left area (x 0..126, y 26..162)
void placeCreature(int g, int v) {
  const int ZH = 134, ZCY = 94, ZW = 122, ZCX = 63;
  int xs = EXT[g][v][0], y0 = EXT[g][v][1], y1 = EXT[g][v][2];
  float s = min((float)ZH / (y1 - y0), (float)ZW / xs);
  if (s > 1.2f) s = 1.2f;
  OX = ZCX; OY = ZCY - (int)lroundf((y0 + y1) / 2.0f * s); SC = s;
  drawVariant(g, v);
}

int pickVariant(int g) {
  int n = NVAR[g];
  if (n <= 1) { lastPick[g] = 0; return 0; }
  int v = (int)(esp_random() % n);
  if (v == lastPick[g]) v = (v + 1 + (int)(esp_random() % (n - 1))) % n;   // never twice in a row
  lastPick[g] = v;
  return v;
}

int groupFor(int lvl, int c8) {
  if (lvl >= 3) return 6;
  if (lvl == 2) return 0;
  if (lvl == 1) return 1;
  if (c8 == 0 || c8 == 1) return 2;
  if (c8 == 2) return 3;
  if (c8 == 45 || c8 == 48) return 5;
  return 4;
}

// ---------- Banner, data, bar ----------
void banner(const String& s, uint16_t bg, uint16_t fg) {
  cv.fillRect(0, 0, 200, 24, bg);
  cv.setTextColor(fg);
  const GFXfont* fs[3] = { &FreeSansBold9pt7b, &FreeSans9pt7b, nullptr };
  for (int i = 0; i < 3; i++) {
    cv.setFont(fs[i]); cv.setTextSize(1);
    int16_t x1, y1; uint16_t w, h;
    cv.getTextBounds(s, 0, 0, &x1, &y1, &w, &h);
    if (w <= 194 || i == 2) {
      cv.setCursor((200 - (int)w) / 2 - x1, fs[i] ? 17 : 8);
      cv.print(s);
      break;
    }
  }
  cv.setFont();
}

void drawTitle(int lvl) {
  String s = hoursLabel() + " " + LVL_NAME[lvl] + " " + wx.date;
  if (lvl == 0)      banner(s, COL_Y, COL_K);
  else if (lvl == 1) banner(s, COL_K, COL_Y);
  else               banner(s, COL_R, COL_W);
}

// Bold value, small unit below (no pill)
void dataBlock(int top, int lvl, const String& num, const char* unit) {
  const int cx = 164;
  cv.setFont(&FreeSansBold12pt7b); cv.setTextColor(COL_K); cv.setTextSize(1);
  int16_t x1, y1; uint16_t w, h;
  cv.getTextBounds(num, 0, 0, &x1, &y1, &w, &h);
  cv.setCursor(cx - (int)w / 2 - x1, top + 20); cv.print(num);

  uint16_t col = (ALERT_RED_TEXT && lvl == 2) ? COL_R : COL_K;
  int uw = (int)strlen(unit) * 6;
  cv.setFont(); cv.setTextSize(1); cv.setTextColor(col);
  cv.setCursor(cx - uw / 2, top + 27); cv.print(unit);
}

void drawData() {
  int m = winStart + 1;
  int t = (int)lroundf(wx.temp[m]), w = (int)lroundf(wx.wind[m]);
  int p = max(wx.prob[m], wx.prob[m + 1]);
  int tl = (t >= 30 || t <= 0) ? 2 : (t >= 25 || t <= 5) ? 1 : 0;
  int wl = (w >= 40) ? 2 : (w >= 25) ? 1 : 0;
  int pl = (p >= RAIN_THR) ? 2 : (p >= DRY_LOW) ? 1 : 0;
  for (int y = 30; y < 161; y += 3) cv.drawPixel(127, y, COL_K);       // dotted separator
  dataBlock(28,  tl, String(t), "\370C");                              // \370 = degree sign (CP437)
  dataBlock(73,  wl, String(w), "KM/H");
  dataBlock(118, pl, String(p), "%");
}

void drawBar() {
  cv.fillRect(0, 164, 200, 36, COL_W);
  cv.drawFastHLine(0, 164, 200, COL_K);
  cv.drawFastHLine(0, 165, 200, COL_K);
  int first = -1, last = -1;
  for (int h = 8; h <= 19; h++) {
    int x = 10 + (h - 8) * 15, p = wx.prob[h + 1];       // cell [h, h+1[ = entry h+1
    uint16_t col = (p >= RAIN_THR) ? COL_R : (p >= DRY_LOW) ? COL_Y : COL_W;
    cv.fillRect(x, 170, 16, 16, COL_K);
    cv.fillRect(x + 1, 171, 14, 14, col);
    if (p >= RAIN_THR) { if (first < 0) first = h; last = h; }
  }
  String s = (first < 0) ? "JOURNEE SECHE" : "PLUIE " + String(first) + "H-" + String(last + 1) + "H";
  cv.setFont(); cv.setTextSize(1);
  cv.setTextColor(COL_K);
  cv.setCursor(10, 190);  cv.print("8H");
  cv.setCursor(172, 190); cv.print("20H");
  int x = (200 - (int)s.length() * 6) / 2;
  cv.setTextColor(first < 0 ? COL_K : COL_R);
  cv.setCursor(x, 190);     cv.print(s);
  cv.setCursor(x + 1, 190); cv.print(s);
}

// ---------- Deep sleep ----------
bool btnDown() { return digitalRead(PIN_BTN_BOOT) == LOW || digitalRead(PIN_BTN_PWR) == LOW; }

void goToSleep(uint64_t secs) {
  uint32_t t0 = millis();
  while (btnDown() && millis() - t0 < 5000) delay(50);

  digitalWrite(PIN_EPD_PWR, HIGH); gpio_hold_en((gpio_num_t)PIN_EPD_PWR);   // panel powered off
  digitalWrite(PIN_BAT, HIGH);     gpio_hold_en((gpio_num_t)PIN_BAT);       // board stays powered
  gpio_deep_sleep_hold_en();

  rtc_gpio_pullup_en(GPIO_NUM_0);  rtc_gpio_pulldown_dis(GPIO_NUM_0);
  rtc_gpio_pullup_en(GPIO_NUM_18); rtc_gpio_pulldown_dis(GPIO_NUM_18);
  esp_sleep_enable_ext1_wakeup_io((1ULL << 0) | (1ULL << 18), ESP_EXT1_WAKEUP_ANY_LOW);
  esp_sleep_enable_timer_wakeup(secs * 1000000ULL);
  Serial.printf("Deep sleep for %llu s (%.1f h)\n", secs, secs / 3600.0);
  Serial.flush();
  esp_deep_sleep_start();
}

void setup() {
  Serial.begin(115200);
  esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
  gpio_hold_dis((gpio_num_t)PIN_BAT);
  gpio_hold_dis((gpio_num_t)PIN_EPD_PWR);
  gpio_deep_sleep_hold_dis();
  rtc_gpio_deinit(GPIO_NUM_0);
  rtc_gpio_deinit(GPIO_NUM_18);

  pinMode(PIN_BAT, OUTPUT);     digitalWrite(PIN_BAT, HIGH);
  pinMode(PIN_EPD_PWR, OUTPUT); digitalWrite(PIN_EPD_PWR, LOW);
  pinMode(PIN_BTN_BOOT, INPUT_PULLUP);
  pinMode(PIN_BTN_PWR, INPUT_PULLUP);
  cv.cp437(true);                                             // for the degree sign
  if (cause == ESP_SLEEP_WAKEUP_UNDEFINED) delay(4000);       // time to open the serial monitor
  Serial.printf("Wake-up: cause=%d\n", (int)cause);
  delay(50);

  bool wifi = wifiConnect();
  bool timeOk = wifi && syncTime();

  // Window: DEFAULT_START at the scheduled wake-up; otherwise (button, power-on) the next 2 hours
  winStart = DEFAULT_START;
  if (cause != ESP_SLEEP_WAKEUP_TIMER && timeOk) {
    time_t now = time(nullptr);
    struct tm t;
    localtime_r(&now, &t);
    winStart = t.tm_hour + 1;
  }
  Serial.printf("Window: %dH-%dH\n", winStart % 24, (winStart + 2) % 24);

  meteoOk = wifi && fetchWeather();

  int lvl = meteoOk ? windowLevel() : 0;
  int g = meteoOk ? groupFor(lvl, wx.code[winStart + 1]) : 2;
  int v = meteoOk ? pickVariant(g) : 0;
  Serial.printf("Mascot: group %d, variant %d (level %d)\n", g, v, lvl);
  if (wifi) WiFi.mode(WIFI_OFF);

  cv.fillScreen(COL_W);
  if (!meteoOk) {
    banner("METEO INDISPO", COL_R, COL_W);
    placeCreature(2, 0);
  } else {
    drawTitle(lvl);
    placeCreature(g, v);
    drawData();
    drawBar();
  }

  epdBegin();
  epdShow(fb);
  epdSleep();
  Serial.println("Display updated");

#if !DEBUG_NO_SLEEP
  goToSleep(secondsToWake(timeOk));
#endif
}

void loop() { delay(1000); }
