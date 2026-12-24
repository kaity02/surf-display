// Surf Display firmware for the ELEGOO ESP32 2.8" touch display.
//
//   - First boot: the display creates its own Wi-Fi network and shows how to
//     join it; you pick your home Wi-Fi on a page it serves to your phone.
//   - After that it pulls waves, weather and tides every few minutes and
//     draws them (see ui.cpp for the drawing, model.cpp for the surf maths).
//   - http://surfdisplay.local shows a live copy of the screen and accepts
//     new software over Wi-Fi (password in secrets.ini).
//
// Touch: tap = next page, hold 1.5 s = turn the picture upside down.
// BOOT button on the back held 5 s = forget the Wi-Fi network.
#include <Arduino.h>
#include <ArduinoJson.h>
#include <ESPmDNS.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <Update.h>
#include <WebServer.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <WiFiManager.h>

#include <new>

#include "board.h"
#include "config.h"
#include "model.h"
#include "parse.h"
#include "ui.h"

#ifndef OTA_USER
#define OTA_USER "surf"
#endif
#ifndef OTA_PASSWORD
#error "secrets.ini must define [ota] password (used for updates over Wi-Fi)"
#endif

#define FW_VERSION "1.0"

static const uint32_t FRAME_MS = 40;            // ocean animation, 25 frames a second at most
static const uint32_t RETRY_MS = 60000;         // after a failed forecast download
static const uint32_t LONG_PRESS_MS = 1500;
static const uint32_t WIFI_RESET_HOLD_MS = 5000;
static const time_t CLOCK_VALID = 1700000000;   // anything earlier means "clock not set"

// ------------------------------------------------------------------ state
static LGFX lcd;
static lgfx::LGFX_Sprite band;
static WiFiManager wm;
static WebServer server(80);
static Preferences prefs;

static SurfData data;        // what is on the screen
static SurfData incoming;    // being filled in by the download task

enum Mode : uint8_t { MODE_MESSAGE, MODE_SETUP, MODE_RUN };
static Mode mode = MODE_MESSAGE;
static Page page = PAGE_NOW;
static bool panelsDirty = true;
static uint8_t rotation = 1;
static bool servicesUp = false;
static bool everConnected = false;
static bool hadSavedWifi = false;

static char msgTitle[28], msgLine1[44], msgLine2[44];
static char setupPass[12];             // password of the setup network, shown on the screen

static uint32_t dataMillis = 0;        // millis() when `data` arrived
static uint32_t lastTouchMs = 0;
static uint32_t lastFrameMs = 0;
static time_t lastMinute = 0;
static uint8_t brightness = 0;

// frame statistics
static uint32_t statFrames = 0, statWindowStart = 0, statPaintUs = 0;
static float fps = 0, paintMs = 0;

// self-test results
static uint16_t probeRead[3];
static bool probeOk = false;

// ------------------------------------------------------------------ time
static time_t nowEpoch() {
  time_t t = time(nullptr);
  if (t > CLOCK_VALID) return t;
  // No network time yet: run on from the timestamp in the last forecast.
  if (data.apiNow) return data.apiNow + (time_t)((millis() - dataMillis) / 1000);
  return 0;
}

static uint32_t animMs() { return millis() % 1800000UL; }

// ------------------------------------------------------------------ painting
static void paintMessage() { uiPaintMessage(band, lcd, msgTitle, msgLine1, msgLine2); }

static void showMessage(const char* title, const char* l1, const char* l2 = "") {
  strlcpy(msgTitle, title, sizeof(msgTitle));
  strlcpy(msgLine1, l1, sizeof(msgLine1));
  strlcpy(msgLine2, l2, sizeof(msgLine2));
  mode = MODE_MESSAGE;
  paintMessage();
}

// Repaints the whole screen, whatever it is showing.
static void paintEverything() {
  if (mode == MODE_SETUP) {
    uiPaintSetup(band, lcd, SETUP_AP_NAME, setupPass);
  } else if (mode == MODE_MESSAGE) {
    paintMessage();
  } else {
    time_t now = nowEpoch();
    if (page == PAGE_NOW) {
      uiPaintScene(band, lcd, data, now, animMs());
      uiPaintRows(band, lcd, PAGE_NOW, BAND_H, SCREEN_H, data, now);
    } else {
      uiPaintRows(band, lcd, page, 0, SCREEN_H, data, now);
    }
    panelsDirty = false;
  }
}

static void setPage(Page p) {
  page = p;
  panelsDirty = true;
  lastTouchMs = millis();
}

static void nextPage() { setPage((Page)((page + 1) % PAGE_COUNT)); }

static void applyRotation() {
  lcd.setRotation(rotation);
  paintEverything();
}

static void flipRotation() {
  rotation = rotation == 1 ? 3 : 1;
  prefs.putUChar("rot", rotation);
  applyRotation();
}

static void applyBrightness(time_t now) {
  uint8_t want = DAY_BRIGHTNESS;
  if (now > CLOCK_VALID) {
    int h = localTm(now, data.utcOffset).hour;
    bool night = NIGHT_DIM_START > NIGHT_DIM_END ? (h >= NIGHT_DIM_START || h < NIGHT_DIM_END)
                                                 : (h >= NIGHT_DIM_START && h < NIGHT_DIM_END);
    if (night) want = NIGHT_BRIGHTNESS;
  }
  if (want != brightness) {
    brightness = want;
    lcd.setBrightness(brightness);
  }
}

// ------------------------------------------------------------------ forecast download
// Runs in its own task so the ocean keeps moving while the network is busy.
enum : uint8_t { FETCH_IDLE, FETCH_RUNNING, FETCH_DONE };
static volatile uint8_t fetchState = FETCH_IDLE;
static TaskHandle_t fetchTaskHandle = nullptr;
static uint32_t nextFetchMs = 0;
static bool fetchSoon = true;

struct FetchLog {
  int marine = 0, weather = 0, tides = 0;   // HTTP status; negative = could not connect / bad reply
  uint32_t tookMs = 0, count = 0, failures = 0;
};
static FetchLog fetchLog;

static int httpGet(WiFiClient& client, bool https, const char* host, const char* path, String& body) {
  HTTPClient http;
  http.setConnectTimeout(8000);
  http.setTimeout(12000);
  http.setReuse(false);
  http.setUserAgent("SurfDisplay/" FW_VERSION);
  if (!http.begin(client, host, https ? 443 : 80, path, https)) return -100;
  int code = http.GET();
  if (code == HTTP_CODE_OK) body = http.getString();
  http.end();
  return code;
}

static void fetchTask(void*) {
  static char path[640];
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    uint32_t t0 = millis();
    new (&incoming) SurfData();
    fetchLog.marine = fetchLog.weather = fetchLog.tides = 0;
    String body;
    {
      WiFiClient c;
      marinePath(path, sizeof(path), SPOT_LAT, SPOT_LON);
      fetchLog.marine = httpGet(c, false, MARINE_HOST, path, body);
      if (fetchLog.marine == 200 && !parseMarine(body.c_str(), incoming)) fetchLog.marine = -200;
      body = String();
    }
    if (incoming.haveMarine) {
      WiFiClient c;
      weatherPath(path, sizeof(path), SPOT_LAT, SPOT_LON);
      fetchLog.weather = httpGet(c, false, WEATHER_HOST, path, body);
      if (fetchLog.weather == 200 && !parseWeather(body.c_str(), incoming)) fetchLog.weather = -200;
      body = String();
    }
    if (incoming.ready()) {
      // NOAA only answers over HTTPS. The certificate is not checked: these
      // are public tide tables, and a pinned certificate would expire and
      // silently stop the tides from updating.
      WiFiClientSecure c;
      c.setInsecure();
      time_t now = time(nullptr);
      if (now < CLOCK_VALID) now = incoming.apiNow;
      tidesPath(path, sizeof(path), NOAA_TIDE_STATION, now);
      fetchLog.tides = httpGet(c, true, TIDES_HOST, path, body);
      if (fetchLog.tides == 200 && !parseTides(body.c_str(), incoming)) fetchLog.tides = -200;
      body = String();
    }
    fetchLog.tookMs = millis() - t0;
    fetchState = FETCH_DONE;
  }
}

static void adoptFetch() {
  fetchLog.count++;
  if (incoming.ready()) {
    if (!incoming.haveTides && data.haveTides) {   // keep the tide table we already had
      memcpy(incoming.tides, data.tides, sizeof(data.tides));
      incoming.nTides = data.nTides;
      incoming.haveTides = true;
    }
    data = incoming;
    dataMillis = millis();
    time_t now = nowEpoch();
    data.fetchedAt = now;
    deriveAll(data, now, BEACH_FACING_DEG);
    nextFetchMs = millis() + (uint32_t)REFRESH_MINUTES * 60000UL;
    if (mode != MODE_RUN) {
      mode = MODE_RUN;
      page = PAGE_NOW;
      lastTouchMs = millis();
    }
    panelsDirty = true;
    applyBrightness(now);
    Serial.printf("[data] ok in %u ms: surf %.1f-%.1f ft, score %u, wind %.0f mph, tides %d\n",
                  (unsigned)fetchLog.tookMs, data.now.surfLo, data.now.surfHi, data.now.score,
                  data.now.windSpd, data.nTides);
  } else {
    fetchLog.failures++;
    nextFetchMs = millis() + RETRY_MS;
    Serial.printf("[data] failed: marine %d weather %d tides %d\n", fetchLog.marine, fetchLog.weather,
                  fetchLog.tides);
    if (mode == MODE_MESSAGE && !data.ready())
      showMessage("No forecast yet", "Could not reach the forecast service", "Trying again in a minute");
  }
  fetchSoon = false;
  fetchState = FETCH_IDLE;
}

// ------------------------------------------------------------------ web page, screenshots, updates
static const char PAGE_HTML[] PROGMEM = R"HTML(<!doctype html><html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>Surf Display</title>
<style>body{background:#06131e;color:#e8f1f5;font:16px system-ui,sans-serif;margin:0;padding:24px;text-align:center}
img{width:min(640px,100%);image-rendering:pixelated;border-radius:12px;border:1px solid #1d3345}
button,a.b{background:#12283a;color:#e8f1f5;border:1px solid #2a4a62;border-radius:8px;padding:10px 16px;font:inherit;
text-decoration:none;display:inline-block;margin:6px;cursor:pointer}pre{color:#8fb0c4;text-align:left;display:inline-block;
font-size:13px}</style></head><body><h2>Surf Display</h2><img id="s" src="/screen.bmp" alt="what the display shows">
<p><button onclick="go('/next')">Next page</button><button onclick="go('/refresh')">Refresh forecast</button>
<a class="b" href="/update">Update software</a></p><pre id="st"></pre><script>
function shot(){document.getElementById('s').src='/screen.bmp?t='+Date.now()}
function stat(){fetch('/status').then(r=>r.json()).then(j=>{document.getElementById('st').textContent=JSON.stringify(j,null,1)})}
function go(u){fetch(u).then(()=>setTimeout(()=>{shot();stat()},600))}
stat();setInterval(shot,15000);</script></body></html>)HTML";

static const char UPDATE_HTML[] PROGMEM = R"HTML(<!doctype html><html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>Update Surf Display</title>
<style>body{background:#06131e;color:#e8f1f5;font:16px system-ui,sans-serif;padding:24px;text-align:center}
input{margin:12px}</style></head><body><h2>Update software</h2>
<form method="POST" action="/update" enctype="multipart/form-data">
<input type="file" name="firmware" accept=".bin"><br><input type="submit" value="Upload and restart"></form>
<p><a href="/" style="color:#2fe0c5">Back</a></p></body></html>)HTML";

static uint8_t rowBuf[SCREEN_W * 3 * 4];   // four screen rows of 24-bit colour

static void sendBmpHeader() {
  uint8_t h[54];
  memset(h, 0, sizeof(h));
  uint32_t pixels = (uint32_t)SCREEN_W * SCREEN_H * 3, total = 54 + pixels;
  int32_t w = SCREEN_W, negH = -SCREEN_H;   // negative height = rows run top to bottom
  h[0] = 'B';
  h[1] = 'M';
  memcpy(h + 2, &total, 4);
  h[10] = 54;
  h[14] = 40;
  memcpy(h + 18, &w, 4);
  memcpy(h + 22, &negH, 4);
  h[26] = 1;
  h[28] = 24;
  memcpy(h + 34, &pixels, 4);
  server.setContentLength(total);
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "image/bmp", "");
  server.sendContent((const char*)h, sizeof(h));
}

// Called by the drawing code with each strip just before it goes to the LCD.
static void screenshotHook(lgfx::LGFX_Sprite& b, int, int rows) {
  for (int r = 0; r < rows;) {
    int n = rows - r < 4 ? rows - r : 4;
    uint8_t* o = rowBuf;
    for (int j = 0; j < n; j++) {
      for (int x = 0; x < SCREEN_W; x++) {
        uint16_t c = b.readPixel(x, r + j);
        *o++ = (uint8_t)((c & 31) * 255 / 31);
        *o++ = (uint8_t)(((c >> 5) & 63) * 255 / 63);
        *o++ = (uint8_t)(((c >> 11) & 31) * 255 / 31);
      }
    }
    server.sendContent((const char*)rowBuf, (size_t)n * SCREEN_W * 3);
    r += n;
  }
}

// What the software drew. ?page=0..2 switches page first.
static void handleScreen() {
  if (server.hasArg("page") && mode == MODE_RUN) setPage((Page)(server.arg("page").toInt() % PAGE_COUNT));
  sendBmpHeader();
  uiBandHook = screenshotHook;
  paintEverything();
  uiBandHook = nullptr;
}

// What the LCD itself is holding, read back out of the panel. Slow; for checking the wiring.
static void handlePanel() {
  sendBmpHeader();
  for (int y = 0; y < SCREEN_H; y += 4) {
    lcd.readRectRGB(0, y, SCREEN_W, 4, rowBuf);
    for (int i = 0; i < SCREEN_W * 4; i++) {   // the panel gives red first, the file wants blue first
      uint8_t t = rowBuf[i * 3];
      rowBuf[i * 3] = rowBuf[i * 3 + 2];
      rowBuf[i * 3 + 2] = t;
    }
    server.sendContent((const char*)rowBuf, sizeof(rowBuf));
  }
}

static void handleStatus() {
  JsonDocument doc;
  time_t now = nowEpoch();
  doc["version"] = FW_VERSION;
  doc["built"] = __DATE__ " " __TIME__;
  doc["uptime_s"] = millis() / 1000;
  doc["mode"] = mode == MODE_RUN ? "run" : mode == MODE_SETUP ? "setup" : "message";
  doc["page"] = (int)page;
  doc["rotation"] = rotation;
  doc["brightness"] = brightness;
  doc["fps"] = serialized(String(fps, 1));
  doc["paint_ms"] = serialized(String(paintMs, 1));
  doc["heap_free"] = ESP.getFreeHeap();
  doc["heap_min"] = ESP.getMinFreeHeap();
  doc["heap_block"] = ESP.getMaxAllocHeap();
  doc["stack_left_loop"] = uxTaskGetStackHighWaterMark(nullptr);
  doc["stack_left_fetch"] = uxTaskGetStackHighWaterMark(fetchTaskHandle);
  doc["demo"] = data.demo;
  doc["rssi"] = WiFi.RSSI();
  doc["ip"] = WiFi.localIP().toString();
  doc["clock_set"] = time(nullptr) > CLOCK_VALID;
  doc["now"] = (uint32_t)now;
  JsonObject p = doc["panel"].to<JsonObject>();
  p["driver"] = lcd.altPanel ? "ST7789" : "ILI9341";
  p["id04"] = String(lcd.idRddid, HEX);
  p["idD3"] = String(lcd.idChip, HEX);
  p["pixel_test"] = probeOk;
  JsonObject f = doc["fetch"].to<JsonObject>();
  f["marine"] = fetchLog.marine;
  f["weather"] = fetchLog.weather;
  f["tides"] = fetchLog.tides;
  f["took_ms"] = fetchLog.tookMs;
  f["count"] = fetchLog.count;
  f["failures"] = fetchLog.failures;
  f["age_s"] = data.ready() ? (millis() - dataMillis) / 1000 : 0;
  if (data.ready()) {
    JsonObject s = doc["surf"].to<JsonObject>();
    char range[12];
    fmtSurfRange(range, sizeof(range), data.now.surfLo, data.now.surfHi);
    s["range_ft"] = range;
    s["score"] = data.now.score;
    s["rating"] = ratingName(ratingOf(data.now.score, data.now.surfHi));
    s["swell_ft"] = serialized(String(data.now.swellHt, 1));
    s["period_s"] = serialized(String(data.now.swellPer, 0));
    s["wind_mph"] = serialized(String(data.now.windSpd, 0));
    s["wind"] = windName(data.now.wind);
    s["tide_ft"] = serialized(String(data.now.tide, 1));
    if (!isnan(data.waterTemp)) s["water_f"] = serialized(String(data.waterTemp, 0));
    s["air_f"] = serialized(String(data.now.airTemp, 0));
    s["hours"] = data.nHours;
    s["tides"] = data.nTides;
  }
  String out;
  serializeJson(doc, out);
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", out);
}

// ---- software update over Wi-Fi
static bool otaAuthed = false, otaOk = false;
static uint32_t otaBytes = 0, otaShown = 0;

static void handleUpdateUpload() {
  HTTPUpload& up = server.upload();
  if (up.status == UPLOAD_FILE_START) {
    otaOk = false;
    otaAuthed = server.authenticate(OTA_USER, OTA_PASSWORD);
    if (!otaAuthed) return;
    otaBytes = otaShown = 0;
    Serial.println("[update] receiving");
    showMessage("Updating", "Receiving new software", "Keep it plugged in");
    if (!Update.begin(UPDATE_SIZE_UNKNOWN)) Serial.printf("[update] begin failed: %s\n", Update.errorString());
  } else if (!otaAuthed) {
    return;
  } else if (up.status == UPLOAD_FILE_WRITE) {
    if (Update.write(up.buf, up.currentSize) != up.currentSize)
      Serial.printf("[update] write failed: %s\n", Update.errorString());
    otaBytes += up.currentSize;
    if (otaBytes - otaShown >= 150000) {
      otaShown = otaBytes;
      char l[44];
      snprintf(l, sizeof(l), "%u KB received", (unsigned)(otaBytes / 1024));
      showMessage("Updating", l, "Keep it plugged in");
    }
  } else if (up.status == UPLOAD_FILE_END) {
    // end(true) checks the image's own checksum before it is ever booted.
    otaOk = Update.end(true);
    Serial.printf("[update] %u bytes, %s\n", (unsigned)otaBytes, otaOk ? "ok" : Update.errorString());
  } else if (up.status == UPLOAD_FILE_ABORTED) {
    Update.abort();
    Serial.println("[update] aborted");
  }
}

static void resumeAfterMessage() {
  if (data.ready()) {
    mode = MODE_RUN;
    panelsDirty = true;
    paintEverything();
  }
}

static void handleUpdateDone() {
  if (!otaAuthed) return server.requestAuthentication();
  otaAuthed = false;
  if (otaOk) {
    server.send(200, "text/plain", "Update OK. The display is restarting.\n");
    showMessage("Updated", "Restarting...");
    delay(600);
    ESP.restart();
    return;
  }
  String why = String("Update failed: ") + Update.errorString() + "\nThe display is still running the previous version.\n";
  server.send(500, "text/plain", why);
  showMessage("Update failed", Update.errorString(), "Still running the old version");
  delay(2500);
  resumeAfterMessage();
}

static void startServices() {
  servicesUp = true;
  WiFi.setSleep(false);   // snappier web page and uploads; it runs from USB power anyway
  configTime(0, 0, "pool.ntp.org", "time.google.com");
  if (MDNS.begin(HOSTNAME)) MDNS.addService("http", "tcp", 80);

  server.on("/", HTTP_GET, []() { server.send_P(200, "text/html", PAGE_HTML); });
  server.on("/status", HTTP_GET, handleStatus);
  server.on("/screen.bmp", HTTP_GET, handleScreen);
  server.on("/panel.bmp", HTTP_GET, handlePanel);
  server.on("/next", HTTP_GET, []() {
    if (mode == MODE_RUN) nextPage();
    server.send(200, "text/plain", "ok\n");
  });
  server.on("/refresh", HTTP_GET, []() {
    fetchSoon = true;
    server.send(200, "text/plain", "ok\n");
  });
  server.on("/update", HTTP_GET, []() {
    if (!server.authenticate(OTA_USER, OTA_PASSWORD)) return server.requestAuthentication();
    server.send_P(200, "text/html", UPDATE_HTML);
  });
  server.on("/update", HTTP_POST, handleUpdateDone, handleUpdateUpload);
  server.onNotFound([]() { server.send(404, "text/plain", "not found\n"); });
  server.begin();
  Serial.printf("[wifi] connected, http://%s.local or http://%s\n", HOSTNAME, WiFi.localIP().toString().c_str());
}

// ------------------------------------------------------------------ touch, button, serial
static void pollTouch(uint32_t ms) {
  static uint32_t lastPoll = 0, downAt = 0, upSince = 0;
  static uint8_t hits = 0, misses = 0;
  static bool down = false, longDone = false, armed = false;
  if (ms - lastPoll < 20) return;
  lastPoll = ms;

  int32_t x, y;
  bool touching = lcd.getTouch(&x, &y) > 0;
  if (touching) {
    misses = 0;
    if (hits < 3) hits++;
  } else {
    hits = 0;
    if (misses < 3) misses++;
  }

  if (!down) {
    // A touch panel that reports "pressed" from the moment of power-up is
    // faulty or miswired; ignore it until it has been seen released.
    if (!touching) {
      if (!upSince) upSince = ms;
      if (ms - upSince > 300) armed = true;
    } else {
      upSince = 0;
    }
    if (armed && hits >= 2) {
      down = true;
      longDone = false;
      downAt = ms;
    }
    return;
  }

  if (!longDone && ms - downAt >= LONG_PRESS_MS) {
    longDone = true;
    flipRotation();
    lastTouchMs = ms;
  }
  if (misses >= 2) {   // finger lifted
    down = false;
    upSince = ms;
    if (!longDone && mode == MODE_RUN) nextPage();
  }
}

static void forgetWifi() {
  showMessage("Wi-Fi forgotten", "Restarting for setup...");
  wm.resetSettings();
  delay(1200);
  ESP.restart();
}

static void pollButton(uint32_t ms) {
  static uint32_t downAt = 0;
  if (digitalRead(PIN_BOOT) == LOW) {
    if (!downAt) downAt = ms ? ms : 1;
    else if (ms - downAt >= WIFI_RESET_HOLD_MS) forgetWifi();
  } else {
    downAt = 0;
  }
}

// Made-up conditions for trying the screen out with no network (serial key d).
static void loadDemo() {
  if (fetchState != FETCH_IDLE) return;
  new (&incoming) SurfData();
  SurfData& d = incoming;
  d.demo = true;
  d.haveMarine = d.haveWeather = d.haveTides = true;
  d.hour0 = 1797580800;                       // midnight on 18 Dec 2026, Pacific time
  d.apiNow = d.hour0 + 9 * 3600 + 30 * 60;
  time_t t = time(nullptr);
  if (t > CLOCK_VALID) {
    d.hour0 = ((t + d.utcOffset) / 86400) * 86400 - d.utcOffset;
    d.apiNow = t;
  }
  d.nHours = N_HOURS;
  for (int i = 0; i < N_HOURS; i++) {
    Hour& h = d.hours[i];
    int hod = i % 24;
    float sun = sinf((hod - 6) * 3.14159f / 12.0f);
    if (sun < 0) sun = 0;
    h.swellHt = 3.2f + 0.8f * sinf(i * 0.09f);
    h.swellPer = 14;
    h.swellDir = 265;
    h.waveHt = h.swellHt + 0.3f;
    h.wavePer = 13;
    h.waveDir = 262;
    h.windSpd = hod < 10 ? 5 : 5 + 8 * sun;
    h.windGust = h.windSpd * 1.4f;
    h.windDir = hod < 10 ? 60 : 255;
    h.airTemp = 56 + 9 * sun;
    h.uv = 4 * sun;
    h.wcode = 1;
    h.cloud = 15;
    h.isDay = hod >= 7 && hod < 17;
  }
  d.nDays = N_DAYS;
  for (int k = 0; k < N_DAYS; k++) {
    d.days[k].sunrise = d.hour0 + k * 86400 + 6 * 3600 + 53 * 60;
    d.days[k].sunset = d.hour0 + k * 86400 + 16 * 3600 + 47 * 60;
    d.days[k].uvMax = 3;
    d.days[k].tMax = 65;
    d.days[k].tMin = 52;
  }
  d.nTides = 14;
  for (int k = 0; k < 14; k++) {
    d.tides[k].t = d.hour0 - 3 * 3600 + k * (6 * 3600 + 12 * 60);
    d.tides[k].high = (k % 2) == 0;
    d.tides[k].ft = d.tides[k].high ? 5.2f : 0.6f;
  }
  d.waterTemp = 61;
  d.swell2Ht = 1.1f;
  d.swell2Per = 9;
  d.swell2Dir = 290;
  d.now = d.hours[9];
  data = d;
  dataMillis = millis();
  deriveAll(data, nowEpoch(), BEACH_FACING_DEG);
  mode = MODE_RUN;
  page = PAGE_NOW;
  panelsDirty = true;
  lastTouchMs = millis();
  Serial.println("[demo] showing made-up conditions");
}

static void printInfo() {
  Serial.printf("\n[info] Surf Display %s (%s %s)\n", FW_VERSION, __DATE__, __TIME__);
  Serial.printf("[info] panel %s id04=%08x idD3=%08x pixel test %s (%04x %04x %04x)\n",
                lcd.altPanel ? "ST7789" : "ILI9341", (unsigned)lcd.idRddid, (unsigned)lcd.idChip,
                probeOk ? "PASS" : "FAIL", probeRead[0], probeRead[1], probeRead[2]);
  Serial.printf("[info] mode %d page %d rotation %d fps %.1f paint %.1f ms\n", mode, page, rotation, fps, paintMs);
  Serial.printf("[info] heap free %u min %u largest %u, stack left: loop %u fetch %u\n",
                (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMinFreeHeap(), (unsigned)ESP.getMaxAllocHeap(),
                (unsigned)uxTaskGetStackHighWaterMark(nullptr),
                fetchTaskHandle ? (unsigned)uxTaskGetStackHighWaterMark(fetchTaskHandle) : 0);
  Serial.printf("[info] wifi %s ip %s rssi %d saved %d portal %d\n",
                WiFi.status() == WL_CONNECTED ? "up" : "down", WiFi.localIP().toString().c_str(), WiFi.RSSI(),
                (int)hadSavedWifi, (int)wm.getConfigPortalActive());
  Serial.printf("[info] fetch marine %d weather %d tides %d, %u ms, %u runs, %u failed\n", fetchLog.marine,
                fetchLog.weather, fetchLog.tides, (unsigned)fetchLog.tookMs, (unsigned)fetchLog.count,
                (unsigned)fetchLog.failures);
  if (data.ready())
    Serial.printf("[info] surf %.1f-%.1f ft score %u wind %.0f mph %s tide %.1f ft water %.0f F\n",
                  data.now.surfLo, data.now.surfHi, data.now.score, data.now.windSpd, windName(data.now.wind),
                  data.now.tide, data.waterTemp);
  Serial.println("[info] keys: i info, p next page, f refresh, r rotate, d demo data");
}

static void pollSerial() {
  while (Serial.available()) {
    int c = Serial.read();
    if (c == 'i') printInfo();
    else if (c == 'p' && mode == MODE_RUN) nextPage();
    else if (c == 'f') fetchSoon = true;
    else if (c == 'r') flipRotation();
    else if (c == 'd') loadDemo();
  }
}

// ------------------------------------------------------------------ setup
// Writes three coloured dots and reads them back out of the LCD, which only
// works if the display is wired the way board.h says.
static void panelSelfTest() {
  static const uint32_t probe[3] = {0xFF0000u, 0x00FF00u, 0x0000FFu};
  static const uint16_t expect[3] = {0xF800, 0x07E0, 0x001F};
  probeOk = true;
  for (int i = 0; i < 3; i++) {
    lcd.drawPixel(4 + i, 4, probe[i]);
    probeRead[i] = lcd.readPixel(4 + i, 4);
    // compare only the top bits of each colour; read-back is not bit exact
    if ((probeRead[i] & 0xE71C) != (expect[i] & 0xE71C)) probeOk = false;
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_LED_R, OUTPUT);
  pinMode(PIN_LED_G, OUTPUT);
  pinMode(PIN_LED_B, OUTPUT);
  digitalWrite(PIN_LED_R, HIGH);   // LED off
  digitalWrite(PIN_LED_G, HIGH);
  digitalWrite(PIN_LED_B, HIGH);
  pinMode(26, OUTPUT);             // speaker pin, held quiet
  digitalWrite(26, LOW);
  pinMode(PIN_BOOT, INPUT_PULLUP);

  prefs.begin("surf", false);
  rotation = prefs.getUChar("rot", 1) == 3 ? 3 : 1;

  bool lcdOk = lcd.begin();
  lcd.setRotation(rotation);
  lcd.fillScreen(0x000000u);
  panelSelfTest();
  brightness = DAY_BRIGHTNESS;
  lcd.setBrightness(brightness);

  band.setColorDepth(16);
  bool bandOk = band.createSprite(SCREEN_W, BAND_H) != nullptr;
  Serial.printf("\n[boot] Surf Display %s, lcd %s, buffer %s\n", FW_VERSION, lcdOk ? "ok" : "FAILED",
                bandOk ? "ok" : "FAILED");
  printInfo();
  if (!bandOk) {
    lcd.setTextColor(0xFFFFFFu);
    lcd.drawString("Out of memory for the screen buffer", 10, 10);
    for (;;) delay(1000);
  }

  showMessage("Surf Display", SPOT_REGION, "Starting up...");

  xTaskCreatePinnedToCore(fetchTask, "fetch", 16384, nullptr, 1, &fetchTaskHandle, 0);

  WiFi.mode(WIFI_STA);

  // The setup network gets its own random password, made once and kept, so
  // your home Wi-Fi password is never typed over an open network.
  String pw = prefs.getString("setuppw", "");
  if (pw.length() != 8) {
    static const char letters[] = "abcdefghjknpqrstuvxyz23456789";   // no look-alikes, no extra-wide letters
    char b[9];
    for (int i = 0; i < 8; i++) b[i] = letters[esp_random() % (sizeof(letters) - 1)];
    b[8] = 0;
    pw = b;
    prefs.putString("setuppw", pw);
  }
  strlcpy(setupPass, pw.c_str(), sizeof(setupPass));

  wm.setDebugOutput(false);
  wm.setConfigPortalBlocking(false);
  wm.setHostname(HOSTNAME);
  wm.setTitle("Surf Display");
  wm.setDarkMode(true);
  wm.setShowInfoUpdate(false);
  wm.setConnectTimeout(20);
  static std::vector<const char*> setupMenu = {"wifi"};
  wm.setMenu(setupMenu);
  // The setup page comes with its own software-upload and erase routes that
  // ask for no password. Claim those addresses first so they do nothing;
  // updates only go through /update on the home network, with the password.
  wm.setWebServerCallback([]() {
    auto deny = []() { wm.server->send(403, "text/plain", "Not available during setup.\n"); };
    wm.server->on("/update", deny);
    wm.server->on("/u", deny);
    wm.server->on("/erase", deny);
    wm.server->on("/info", deny);
  });
  wm.setAPCallback([](WiFiManager*) {
    mode = MODE_SETUP;
    uiPaintSetup(band, lcd, SETUP_AP_NAME, setupPass);
    Serial.println("[wifi] setup network is up: " SETUP_AP_NAME);
  });
  hadSavedWifi = wm.getWiFiIsSaved();
  if (hadSavedWifi) {
    // The network may just be down for a moment: give setup three minutes,
    // then restart and try the saved network again.
    wm.setConfigPortalTimeout(180);
    showMessage("Surf Display", "Joining your Wi-Fi...");
  }
  wm.autoConnect(SETUP_AP_NAME, setupPass);
}

// ------------------------------------------------------------------ loop
void loop() {
  uint32_t ms = millis();
  wm.process();
  pollSerial();
  pollButton(ms);
  pollTouch(ms);

  bool online = WiFi.status() == WL_CONNECTED && !wm.getConfigPortalActive();
  if (online) {
    if (!servicesUp) startServices();
    if (!everConnected) {
      everConnected = true;
      if (!data.ready()) showMessage("Connected", "Checking the surf...", "http://" HOSTNAME ".local");
    }
    server.handleClient();
  } else if (mode == MODE_SETUP && !wm.getConfigPortalActive() && WiFi.status() != WL_CONNECTED) {
    ESP.restart();   // setup closed or timed out without a connection: start over
  }

  // forecast downloads
  if (fetchState == FETCH_DONE) adoptFetch();
  if (online && fetchState == FETCH_IDLE && (fetchSoon || (int32_t)(ms - nextFetchMs) >= 0)) {
    fetchState = FETCH_RUNNING;
    fetchSoon = false;
    xTaskNotifyGive(fetchTaskHandle);
  }

  if (mode != MODE_RUN) {
    delay(5);
    return;
  }

  // once a minute: move the tide and the score along, redraw the numbers
  time_t now = nowEpoch();
  if (now / 60 != lastMinute) {
    lastMinute = now / 60;
    deriveAll(data, now, BEACH_FACING_DEG);
    applyBrightness(now);
    panelsDirty = true;
  }

  // millis() is read afresh here: lastTouchMs may be newer than `ms`, and the
  // unsigned difference would then wrap round to a huge number.
  if (PAGE_TIMEOUT_SECONDS > 0 && page != PAGE_NOW && millis() - lastTouchMs > (uint32_t)PAGE_TIMEOUT_SECONDS * 1000UL)
    setPage(PAGE_NOW);

  if (page == PAGE_NOW) {
    if (ms - lastFrameMs >= FRAME_MS) {
      lastFrameMs = ms;
      uint32_t t0 = micros();
      uiPaintScene(band, lcd, data, now, animMs());
      statPaintUs += micros() - t0;
      statFrames++;
    }
    if (panelsDirty) {
      uiPaintRows(band, lcd, PAGE_NOW, BAND_H, SCREEN_H, data, now);
      panelsDirty = false;
    }
  } else if (panelsDirty) {
    uiPaintRows(band, lcd, page, 0, SCREEN_H, data, now);
    panelsDirty = false;
  }

  if (ms - statWindowStart >= 2000) {
    fps = statFrames * 1000.0f / (ms - statWindowStart);
    paintMs = statFrames ? statPaintUs / 1000.0f / statFrames : 0;
    statFrames = 0;
    statPaintUs = 0;
    statWindowStart = ms;
  }
  delay(1);
}
