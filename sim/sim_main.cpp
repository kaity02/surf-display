// Desktop preview. Runs the real parsing, scoring and drawing code against
// forecast JSON saved from the live services, and writes each screen to a
// BMP file. Lets the design be checked without flashing the board.
//
//   sim urls                      print the three forecast URLs
//   sim render <dataDir> <outDir> render every screen
#include <LovyanGFX.hpp>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "../src/model.h"
#include "../src/parse.h"
#include "../src/ui.h"
#include "config.h"

static std::string slurp(const std::string& path) {
  std::ifstream f(path);
  std::stringstream ss;
  ss << f.rdbuf();
  return ss.str();
}

static void saveBmp(lgfx::LGFX_Sprite& s, const std::string& path, int scale) {
  int w = s.width() * scale, h = s.height() * scale;
  int rowBytes = (w * 3 + 3) & ~3;
  std::vector<uint8_t> px((size_t)rowBytes * h, 0);
  for (int y = 0; y < h; y++) {
    for (int x = 0; x < w; x++) {
      uint16_t c = s.readPixel(x / scale, y / scale);
      uint8_t r = (uint8_t)(((c >> 11) & 31) * 255 / 31);
      uint8_t g = (uint8_t)(((c >> 5) & 63) * 255 / 63);
      uint8_t b = (uint8_t)((c & 31) * 255 / 31);
      uint8_t* o = &px[(size_t)(h - 1 - y) * rowBytes + x * 3];
      o[0] = b;
      o[1] = g;
      o[2] = r;
    }
  }
  uint32_t size = 54 + (uint32_t)px.size();
  uint8_t hdr[54] = {'B', 'M'};
  auto put32 = [&](int at, uint32_t v) { memcpy(hdr + at, &v, 4); };
  put32(2, size);
  put32(10, 54);
  put32(14, 40);
  put32(18, (uint32_t)w);
  put32(22, (uint32_t)h);
  hdr[26] = 1;
  hdr[28] = 24;
  put32(34, (uint32_t)px.size());
  FILE* f = fopen(path.c_str(), "wb");
  if (!f) {
    fprintf(stderr, "cannot write %s\n", path.c_str());
    return;
  }
  fwrite(hdr, 1, 54, f);
  fwrite(px.data(), 1, px.size(), f);
  fclose(f);
}

static lgfx::LGFX_Sprite screen, band;
static std::string outDir;

static void shot(const char* name, Page page, SurfData& d, time_t now, uint32_t ms) {
  d.fetchedAt = now;
  deriveAll(d, now, BEACH_FACING_DEG);
  screen.fillScreen((uint32_t)0xFF00FFu);     // anything left magenta was never painted
  if (page == PAGE_NOW) {
    uiPaintScene(band, screen, d, now, ms);
    uiPaintRows(band, screen, page, BAND_H, SCREEN_H, d, now);
  } else {
    uiPaintRows(band, screen, page, 0, SCREEN_H, d, now);
  }
  saveBmp(screen, outDir + "/" + name + ".bmp", 2);
  char clock[16];
  fmtClock(clock, sizeof clock, now, d.utcOffset);
  char range[16];
  fmtSurfRange(range, sizeof range, d.now.surfLo, d.now.surfHi);
  printf("%-14s %8s  surf %s ft  score %d %s  wind %.0f %s  tide %.1f\n", name, clock, range, d.now.score,
         ratingName(ratingOf(d.now.score, d.now.surfHi)), d.now.windSpd, windName(d.now.wind), d.now.tide);
}

int main(int argc, char** argv) {
  if (argc >= 2 && !strcmp(argv[1], "urls")) {
    char path[640];
    marinePath(path, sizeof path, SPOT_LAT, SPOT_LON);
    printf("http://%s%s\n", MARINE_HOST, path);
    weatherPath(path, sizeof path, SPOT_LAT, SPOT_LON);
    printf("http://%s%s\n", WEATHER_HOST, path);
    tidesPath(path, sizeof path, NOAA_TIDE_STATION, time(nullptr));
    printf("https://%s%s\n", TIDES_HOST, path);
    return 0;
  }
  if (argc < 4 || strcmp(argv[1], "render")) {
    fprintf(stderr, "usage: sim urls | sim render <dataDir> <outDir>\n");
    return 2;
  }
  std::string dataDir = argv[2];
  outDir = argv[3];

  static SurfData d;
  bool m = parseMarine(slurp(dataDir + "/marine.json").c_str(), d);
  bool w = parseWeather(slurp(dataDir + "/weather.json").c_str(), d);
  bool t = parseTides(slurp(dataDir + "/tides.json").c_str(), d);
  printf("parsed: marine=%d weather=%d tides=%d  hours=%d days=%d tides=%d  utcOffset=%d\n", m, w, t, d.nHours,
         d.nDays, d.nTides, (int)d.utcOffset);
  if (!m || !w) return 1;

  screen.setColorDepth(16);
  screen.createSprite(SCREEN_W, SCREEN_H);
  band.setColorDepth(16);
  band.createSprite(SCREEN_W, BAND_H);

  const time_t live = d.apiNow;
  const Day& today = d.days[0];
  const time_t noon = d.hour0 + 12 * 3600 + 1800;

  // the three pages as they would look right now
  shot("1_now_live", PAGE_NOW, d, live, 4200);
  shot("2_forecast", PAGE_FORECAST, d, live, 0);
  shot("3_tide", PAGE_TIDE, d, live, 0);

  // the scene through the day
  shot("4_dawn", PAGE_NOW, d, today.sunrise - 12 * 60, 1000);
  shot("5_morning", PAGE_NOW, d, today.sunrise + 100 * 60, 2600);
  shot("6_midday", PAGE_NOW, d, noon, 7300);
  shot("7_sunset", PAGE_NOW, d, today.sunset - 9 * 60, 5100);
  shot("8_dusk", PAGE_NOW, d, today.sunset + 16 * 60, 9100);
  shot("9_forecast_am", PAGE_FORECAST, d, today.sunrise + 100 * 60, 0);
  shot("10_tide_noon", PAGE_TIDE, d, noon, 0);

  // other conditions: a solid offshore day, and a stormy onshore one
  SurfData big = d;
  big.now.waveHt = 4.6f;
  big.now.wavePer = 15;
  big.now.waveDir = 265;
  big.now.swellHt = 4.2f;
  big.now.swellPer = 15;
  big.now.windSpd = 11;
  big.now.windGust = 18;
  big.now.windDir = 65;
  big.now.cloud = 20;
  big.now.wcode = 1;
  shot("11_offshore", PAGE_NOW, big, today.sunrise + 150 * 60, 3300);

  SurfData storm = d;
  storm.now.waveHt = 6.5f;
  storm.now.wavePer = 8;
  storm.now.windSpd = 22;
  storm.now.windGust = 31;
  storm.now.windDir = 250;
  storm.now.cloud = 100;
  storm.now.wcode = 63;
  storm.waterTemp = 57;
  shot("12_storm", PAGE_NOW, storm, noon + 2 * 3600, 6400);

  SurfData flat = d;
  flat.now.waveHt = 0.5f;
  flat.now.wavePer = 7;
  flat.now.swellHt = 0.4f;
  flat.now.swellPer = 7;
  flat.now.windSpd = 2;
  flat.now.cloud = 45;
  flat.now.wcode = 2;
  flat.swell2Ht = 0;
  shot("13_flat", PAGE_NOW, flat, noon - 2 * 3600, 800);

  SurfData empty;
  screen.fillScreen((uint32_t)0xFF00FFu);
  uiPaintSetup(band, screen, SETUP_AP_NAME, "k7mw3qxp");
  saveBmp(screen, outDir + "/14_setup.bmp", 2);
  screen.fillScreen((uint32_t)0xFF00FFu);
  uiPaintMessage(band, screen, "Connected", "Fetching the forecast...", "Redondo Beach, CA");
  saveBmp(screen, outDir + "/15_message.bmp", 2);
  return 0;
}
