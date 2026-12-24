#include "ui.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "config.h"

namespace F = lgfx::fonts;
using lgfx::textdatum_t;

typedef uint32_t Col;                 // 0xRRGGBB. Always pass colours as Col:
typedef const lgfx::IFont* Font;      // LovyanGFX reads a plain int as RGB565.

static const float PI_F = 3.14159265f;

// ------------------------------------------------------------ theme
static const Col BG = 0x06131Eu;      // deep navy
static const Col CARD = 0x0B2031u;
static const Col LINE = 0x163448u;
static const Col TXT = 0xF2F7FAu;
static const Col MID = 0xA9C1D1u;
static const Col MUTED = 0x6C8AA0u;
static const Col TEAL = 0x2FE0C5u;
static const Col SAND = 0xF6D8A0u;
static const Col WHITE = 0xFFFFFFu;

static Col ratingCol(Rating r) {
  static const Col c[] = {0x7F909Du, 0xFF8A5Bu, 0xFFC93Cu, 0x3EDC81u, 0xD58CFFu};
  return c[r];
}

static Col windCol(WindKind k) {
  static const Col c[] = {0x3EDC81u, 0x3EDC81u, 0xA6E05Au, 0xFFC93Cu, 0xFF9F45u, 0xFF6B5Eu};
  return c[k];
}

// ------------------------------------------------------------ small helpers
static float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
static int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

static Col mix(Col a, Col b, float t) {
  if (t <= 0) return a;
  if (t >= 1) return b;
  int k = (int)(t * 256.0f);
  int r = (int)(((a >> 16) & 255) * (256 - k) + ((b >> 16) & 255) * k) >> 8;
  int g = (int)(((a >> 8) & 255) * (256 - k) + ((b >> 8) & 255) * k) >> 8;
  int bl = (int)((a & 255) * (256 - k) + (b & 255) * k) >> 8;
  return ((Col)r << 16) | ((Col)g << 8) | (Col)bl;
}

static float hash01(uint32_t n) {
  n = (n ^ 61u) ^ (n >> 16);
  n *= 9u;
  n ^= n >> 4;
  n *= 0x27d4eb2du;
  n ^= n >> 15;
  return (float)(n & 0xFFFFu) / 65535.0f;
}

static float sinLut[256];
static bool lutReady = false;
static void initLut() {
  if (lutReady) return;
  for (int i = 0; i < 256; i++) sinLut[i] = sinf(i * 2.0f * PI_F / 256.0f);
  lutReady = true;
}
static inline float fsin(float rad) { return sinLut[(int)(rad * (256.0f / (2.0f * PI_F))) & 255]; }

// A pen draws on one band of the screen: oy shifts every y coordinate so the
// page code can think in full-screen coordinates.
struct Pen {
  lgfx::LovyanGFX& g;
  int oy;
  void rect(int x, int y, int w, int h, Col c) { g.fillRect(x, y + oy, w, h, c); }
  void rrect(int x, int y, int w, int h, int r, Col c) { g.fillSmoothRoundRect(x, y + oy, w, h, r, c); }
  void hline(int x, int y, int w, Col c) { g.drawFastHLine(x, y + oy, w, c); }
  void vline(int x, int y, int h, Col c) { g.drawFastVLine(x, y + oy, h, c); }
  void line(int x0, int y0, int x1, int y1, Col c) { g.drawLine(x0, y0 + oy, x1, y1 + oy, c); }
  void wline(int x0, int y0, int x1, int y1, float r, Col c) { g.drawWideLine(x0, y0 + oy, x1, y1 + oy, r, c); }
  void disc(int x, int y, int r, Col c) { g.fillSmoothCircle(x, y + oy, r, c); }
  void ring(int x, int y, int r, Col c) { g.drawCircle(x, y + oy, r, c); }
  void tri(int x0, int y0, int x1, int y1, int x2, int y2, Col c) {
    g.fillTriangle(x0, y0 + oy, x1, y1 + oy, x2, y2 + oy, c);
  }
  void px(int x, int y, Col c) { g.drawPixel(x, y + oy, c); }
  int text(const char* s, int x, int y, Font f, Col c, textdatum_t datum = textdatum_t::baseline_left) {
    g.setFont(f);
    g.setTextColor(c);
    g.setTextDatum(datum);
    return (int)g.drawString(s, x, y + oy);
  }
  int width(const char* s, Font f) { return (int)g.textWidth(s, f); }
};

// The built-in fonts have no degree sign, so draw one.
static int degSmall(Pen& p, int x, int yBase, Col c) {
  p.ring(x + 2, yBase - 6, 1, c);
  return 5;
}
static int degBig(Pen& p, int x, int yBase, Col c) {
  p.ring(x + 4, yBase - 14, 2, c);
  p.ring(x + 4, yBase - 14, 3, c);
  return 9;
}

// "1.6" big with "ft" small beside it. Returns the x where it ended.
static int bigSmall(Pen& p, int x, int yBase, const char* big, const char* small, Col c = TXT) {
  x += p.text(big, x, yBase, &F::FreeSansBold12pt7b, c);
  x += 2;
  x += p.text(small, x, yBase, &F::DejaVu9, MID);
  return x;
}

// Arrow pointing the way something is travelling. Up is north.
static void arrow(Pen& p, int cx, int cy, float r, float degToward, Col c) {
  float a = degToward * PI_F / 180.0f;
  float dx = sinf(a), dy = -cosf(a);
  float tx = cx + dx * r, ty = cy + dy * r;
  float bx = cx - dx * r * 0.1f, by = cy - dy * r * 0.1f;
  float nx = -dy * r * 0.62f, ny = dx * r * 0.62f;
  p.wline(lroundf(cx - dx * r), lroundf(cy - dy * r), lroundf(bx), lroundf(by), 1.0f, c);
  p.tri(lroundf(tx), lroundf(ty), lroundf(bx + nx), lroundf(by + ny), lroundf(bx - nx), lroundf(by - ny), c);
}

static void drawMoon(Pen& p, int cx, int cy, int r, float phase, Col lit, Col dark) {
  p.disc(cx, cy, r, dark);
  float c = cosf(2.0f * PI_F * phase);
  for (int dy = -r; dy <= r; dy++) {
    float w = sqrtf((float)(r * r - dy * dy));
    int x0, x1;
    if (phase < 0.5f) {        // waxing: lit from the right
      x0 = (int)lroundf(c * w);
      x1 = (int)lroundf(w);
    } else {                   // waning: lit from the left
      x0 = (int)lroundf(-w);
      x1 = (int)lroundf(-c * w);
    }
    if (x1 > x0) p.hline(cx + x0, cy + dy, x1 - x0, lit);
  }
}

// ------------------------------------------------------------ weather icons
static void cloudIcon(Pen& p, int cx, int cy, Col c) {
  p.disc(cx - 5, cy + 1, 4, c);
  p.disc(cx + 1, cy - 2, 6, c);
  p.disc(cx + 7, cy + 1, 4, c);
  p.rect(cx - 5, cy + 1, 13, 5, c);
}

static void sunIcon(Pen& p, int cx, int cy, int r, Col c) {
  p.disc(cx, cy, r, c);
  for (int i = 0; i < 8; i++) {
    float a = i * PI_F / 4.0f;
    p.line(cx + lroundf(cosf(a) * (r + 2)), cy + lroundf(sinf(a) * (r + 2)), cx + lroundf(cosf(a) * (r + 4)),
           cy + lroundf(sinf(a) * (r + 4)), c);
  }
}

static void crescentIcon(Pen& p, int cx, int cy, int r, Col c, Col bg) {
  p.disc(cx, cy, r, c);
  p.disc(cx + r / 2 + 1, cy - 2, r - 1, bg);
}

static void weatherIcon(Pen& p, int cx, int cy, uint8_t code, bool day, Col bg) {
  const Col SUN = 0xFFD45Au, CLOUD = 0xDCE6EEu, GREY = 0xAEBBC7u, RAIN = 0x5CC0FFu, MOON = 0xE4EAF5u;
  bool rain = (code >= 51 && code <= 67) || (code >= 80 && code <= 82);
  bool snow = (code >= 71 && code <= 77) || code == 85 || code == 86;
  bool storm = code >= 95;
  if (code <= 1) {
    if (day) sunIcon(p, cx, cy, 5, SUN);
    else crescentIcon(p, cx, cy, 7, MOON, bg);
    return;
  }
  if (code == 2) {
    if (day) sunIcon(p, cx - 4, cy - 4, 4, SUN);
    else crescentIcon(p, cx - 4, cy - 4, 5, MOON, bg);
    cloudIcon(p, cx + 1, cy + 2, CLOUD);
    return;
  }
  if (code == 45 || code == 48) {
    for (int i = 0; i < 3; i++) p.rect(cx - 8 + (i == 1 ? 3 : 0), cy - 5 + i * 5, 14, 2, CLOUD);
    return;
  }
  cloudIcon(p, cx, cy - 2, (rain || storm) ? GREY : CLOUD);
  if (storm) {
    p.tri(cx + 2, cy + 4, cx - 3, cy + 9, cx + 1, cy + 9, SUN);
    p.tri(cx, cy + 8, cx + 4, cy + 8, cx - 1, cy + 13, SUN);
  } else if (rain) {
    for (int i = 0; i < 3; i++) p.line(cx - 4 + i * 5, cy + 6, cx - 6 + i * 5, cy + 10, RAIN);
  } else if (snow) {
    for (int i = 0; i < 3; i++) p.rect(cx - 5 + i * 5, cy + 7 + (i & 1) * 2, 2, 2, WHITE);
  }
}

// ============================================================ the ocean scene

static const int SW = SCREEN_W;
static const int SH = BAND_H;
static const int HZ = 56;             // horizon row

struct Pal {
  Col skyTop, skyMid, skyLow, far, l1, l2, l3, crest, pier, cloud, sun;
};

// Sky and sea colours at five moments, keyed by sun elevation (see sunElevation).
static const float KEY_E[5] = {-0.24f, -0.10f, 0.0f, 0.10f, 0.30f};
static const Pal KEYS[5] = {
    /* night  */ {0x03081Au, 0x07122Eu, 0x0C2046u, 0x0E2247u, 0x0A1B3Cu, 0x07142Fu, 0x040D22u, 0x4F78B4u, 0x02050Bu, 0x16213Au, 0xE9EEF7u},
    /* dusk   */ {0x0F1640u, 0x3A2A6Bu, 0x8A4A78u, 0x6A4474u, 0x2E2C60u, 0x1D204Cu, 0x12163Au, 0xB48AC0u, 0x080814u, 0x4A3A66u, 0xFF8A5Cu},
    /* sunset */ {0x24347Cu, 0xB9577Fu, 0xFF9450u, 0xF08A56u, 0x7C4F7Au, 0x47396Fu, 0x27275Bu, 0xFFC38Fu, 0x140F1Eu, 0xFFB59Au, 0xFF7B3Au},
    /* golden */ {0x2F6FC4u, 0x8FB4DCu, 0xFFD39Au, 0xE3B588u, 0x4F86B4u, 0x2C689Eu, 0x1A4D84u, 0xFFE9C2u, 0x1C2430u, 0xFFE7CFu, 0xFFD27Au},
    /* day    */ {0x1670D2u, 0x56A8E8u, 0xB4E3F7u, 0x5DBBE3u, 0x27A0CFu, 0x1583BCu, 0x0B659Fu, 0xC9F2FFu, 0x22303Fu, 0xFFFFFFu, 0xFFF6CFu},
};

static Pal palAt(float e, float cloud) {
  int i = 0;
  while (i < 3 && e > KEY_E[i + 1]) i++;
  float t = clampf((e - KEY_E[i]) / (KEY_E[i + 1] - KEY_E[i]), 0, 1);
  const Pal& a = KEYS[i];
  const Pal& b = KEYS[i + 1];
  Pal p;
  p.skyTop = mix(a.skyTop, b.skyTop, t);
  p.skyMid = mix(a.skyMid, b.skyMid, t);
  p.skyLow = mix(a.skyLow, b.skyLow, t);
  p.far = mix(a.far, b.far, t);
  p.l1 = mix(a.l1, b.l1, t);
  p.l2 = mix(a.l2, b.l2, t);
  p.l3 = mix(a.l3, b.l3, t);
  p.crest = mix(a.crest, b.crest, t);
  p.pier = mix(a.pier, b.pier, t);
  p.cloud = mix(a.cloud, b.cloud, t);
  p.sun = mix(a.sun, b.sun, t);

  // Cloud cover washes the colour out of everything.
  float day = clampf((e + 0.1f) / 0.4f, 0, 1);
  Col greyTop = mix(0x0A0F18u, 0x6E7B8Au, day);
  Col greyLow = mix(0x121A26u, 0xC3CBD2u, day);
  Col greySea = mix(0x0A121Cu, 0x4A6272u, day);
  float k = cloud * 0.6f;
  p.skyTop = mix(p.skyTop, greyTop, k);
  p.skyMid = mix(p.skyMid, mix(greyTop, greyLow, 0.5f), k);
  p.skyLow = mix(p.skyLow, greyLow, k);
  p.far = mix(p.far, greyLow, k * 0.6f);
  p.l1 = mix(p.l1, greySea, k * 0.5f);
  p.l2 = mix(p.l2, greySea, k * 0.45f);
  p.l3 = mix(p.l3, greySea, k * 0.4f);
  return p;
}

static void cloudShape(lgfx::LovyanGFX& g, float x, float y, float s, Col c) {
  g.fillSmoothCircle(lroundf(x), lroundf(y), lroundf(6 * s), c);
  g.fillSmoothCircle(lroundf(x + 8 * s), lroundf(y - 4 * s), lroundf(8 * s), c);
  g.fillSmoothCircle(lroundf(x + 17 * s), lroundf(y - 1 * s), lroundf(6.5f * s), c);
  g.fillSmoothCircle(lroundf(x + 24 * s), lroundf(y + 1 * s), lroundf(5 * s), c);
  g.fillSmoothRoundRect(lroundf(x - 6 * s), lroundf(y), lroundf(36 * s), lroundf(6 * s + 1), lroundf(3 * s), c);
}

static void glow(lgfx::LovyanGFX& g, const Col* sky, int cx, int cy, int R, Col c, float strength) {
  for (int y = cy - R; y <= cy + R; y++) {
    if (y < 0 || y > HZ) continue;
    for (int x = cx - R; x <= cx + R; x++) {
      float dd = (float)((x - cx) * (x - cx) + (y - cy) * (y - cy));
      if (dd >= (float)(R * R)) continue;
      float a = 1.0f - sqrtf(dd) / R;
      g.drawPixel(x, y, mix(sky[y], c, a * a * strength));
    }
  }
}

static void drawSurfer(lgfx::LovyanGFX& g, int x, int y, float slope, Col body, Col board) {
  // slope: surface rise per pixel in front of the surfer (screen coordinates)
  int tip = (int)lroundf(slope * 7.0f);
  g.drawWideLine(x - 7, y - 1 - tip, x + 8, y - 1 + tip, 1.2f, board);
  g.drawWideLine(x - 3, y - 2, x - 1, y - 7, 0.8f, body);      // back leg
  g.drawWideLine(x + 3, y - 2, x, y - 7, 0.8f, body);          // front leg
  g.drawWideLine(x - 1, y - 7, x + 1, y - 12, 1.0f, body);     // torso, leaning in
  g.drawWideLine(x + 1, y - 11, x + 6, y - 9, 0.6f, body);     // lead arm
  g.drawWideLine(x + 1, y - 11, x - 4, y - 10, 0.6f, body);    // trailing arm
  g.fillSmoothCircle(x + 2, y - 14, 2, body);
}

static void drawScene(lgfx::LovyanGFX& g, const SurfData& d, time_t now, uint32_t ms) {
  initLut();
  const float t = ms * 0.001f;
  float frac = 0.5f;
  const float e = sunElevation(d, now, &frac);
  const float cloud = d.haveWeather ? d.now.cloud / 100.0f : 0.15f;
  const Pal pal = palAt(e, cloud);
  const bool ready = d.ready();
  const float surf = ready ? d.now.surfHi : 2.5f;
  const float period = (ready && d.now.wavePer > 1) ? d.now.wavePer : 10.0f;
  const float windSpd = d.haveWeather ? d.now.windSpd : 3.0f;
  const WindKind wk = d.haveWeather ? d.now.wind : W_GLASSY;
  const uint8_t wcode = d.haveWeather ? d.now.wcode : 0;
  const bool raining = (wcode >= 51 && wcode <= 67) || (wcode >= 80 && wcode <= 82) || wcode >= 95;

  // ---- sky
  static Col sky[HZ + 1];
  for (int y = 0; y <= HZ; y++) {
    float u = (float)y / HZ;
    sky[y] = u < 0.55f ? mix(pal.skyTop, pal.skyMid, u / 0.55f) : mix(pal.skyMid, pal.skyLow, (u - 0.55f) / 0.45f);
    g.drawFastHLine(0, y, SW, sky[y]);
  }

  // ---- stars
  float night = clampf((-e - 0.06f) / 0.2f, 0, 1) * (1.0f - cloud * 0.85f);
  if (night > 0.02f) {
    for (uint32_t i = 0; i < 46; i++) {
      int x = (int)(hash01(i * 7 + 1) * SW);
      int y = (int)(hash01(i * 13 + 5) * (HZ - 6));
      float tw = 0.55f + 0.45f * fsin(t * (0.8f + hash01(i * 3) * 2.2f) + i);
      float b = night * tw * (0.35f + 0.65f * hash01(i * 31 + 2));
      g.drawPixel(x, y, mix(sky[y], WHITE, b));
      if (hash01(i * 17 + 9) > 0.86f) {
        Col dim = mix(sky[y], WHITE, b * 0.45f);
        g.drawPixel(x + 1, y, dim);
        g.drawPixel(x - 1, y, dim);
        g.drawPixel(x, y + 1, dim);
        g.drawPixel(x, y - 1, dim);
      }
    }
  }

  // ---- sun or moon, on an arc from left horizon to right horizon
  const int bx = (int)lroundf(30 + frac * 226);
  const int by = (int)lroundf(HZ + 5 - sinf(PI_F * frac) * 43);
  const float phase = moonPhase(now);
  float lightStrength;      // how strongly it glitters on the water
  Col lightCol;
  if (e >= 0) {
    glow(g, sky, bx, by, 24, pal.sun, 0.75f);
    g.fillSmoothCircle(bx, by, 7, pal.sun);
    lightStrength = 0.85f;
    lightCol = mix(pal.sun, WHITE, 0.3f);
  } else {
    float lit = moonIllum(phase);
    glow(g, sky, bx, by, 18, 0xAFC6F0u, 0.35f * lit * night);
    Pen mp{g, 0};
    drawMoon(mp, bx, by, 7, phase, mix(sky[clampi(by, 0, HZ)], 0xF1F4FAu, 0.35f + 0.65f * night),
             mix(sky[clampi(by, 0, HZ)], 0x33415Eu, 0.6f * night));
    lightStrength = 0.55f * lit * night;
    lightCol = 0xC9DAF7u;
  }

  // ---- clouds drift with the wind
  int nClouds = clampi((int)(cloud * 5.0f + 0.5f), 0, 5);
  float drift = t * (1.5f + windSpd * 0.35f);
  for (int i = 0; i < nClouds; i++) {
    float x = fmodf(hash01(i * 11 + 3) * 400.0f + drift * (0.6f + 0.5f * hash01(i * 5 + 1)), 400.0f) - 50.0f;
    float y = 12.0f + hash01(i * 19 + 7) * 22.0f;
    float s = 0.8f + hash01(i * 23 + 11) * 0.55f;
    cloudShape(g, x, y, s, mix(sky[clampi((int)y, 0, HZ)], pal.cloud, 0.88f));
  }

  // ---- birds
  if (e > 0.08f && !raining) {
    Col bc = mix(pal.skyMid, 0x0B1622u, 0.7f);
    for (int b = 0; b < 2; b++) {
      int x = (int)(fmodf(300.0f - t * (9.0f + 3.0f * b) + b * 170.0f + 36000.0f, 360.0f)) - 20;
      int y = 18 + 9 * b + (int)lroundf(3.0f * fsin(t * 0.7f + b));
      int w = ((ms / 260 + b) & 1) ? -2 : 1;
      g.drawLine(x - 4, y + w, x, y, bc);
      g.drawLine(x, y, x + 4, y + w, bc);
    }
  }

  // ---- open water behind the wave lines
  for (int y = HZ + 1; y < SH; y++) {
    float u = clampf((float)(y - HZ - 1) / 14.0f, 0, 1);
    g.drawFastHLine(0, y, SW, mix(pal.far, pal.l1, u));
  }
  g.drawFastHLine(0, HZ + 1, SW, mix(pal.far, pal.skyLow, 0.45f));

  // ---- wave geometry from the real conditions
  const float A = clampf(2.5f + surf * 2.4f, 3.0f, 20.0f);        // surf height -> amplitude
  const float Lw = clampf(40.0f + period * 7.0f, 70.0f, 170.0f);  // period -> wavelength
  const float v = 10.0f + period * 1.4f;                          // and speed
  const bool onshoreish = wk == W_ONSHORE || wk == W_CROSS_ON || wk == W_CROSS;
  const float chop = wk == W_GLASSY ? 0.0f
                                    : (onshoreish ? clampf(windSpd * 0.10f, 0, 2.4f) : clampf(windSpd * 0.035f, 0, 0.9f));
  const float tideOff = d.haveTides ? clampf((2.5f - d.now.tide) * 1.3f, -4, 4) : 0;

  struct Layer {
    float base, amp, len, speed, phase, chop;
    Col col, crest;
  };
  const Layer layers[3] = {
      {HZ + 11 + tideOff * 0.5f, A * 0.32f, Lw * 0.55f, v * 0.40f, 1.3f, chop * 0.4f, pal.l1, mix(pal.l1, pal.crest, 0.35f)},
      {HZ + 22 + tideOff * 0.8f, A * 0.58f, Lw * 0.75f, v * 0.65f, 4.1f, chop * 0.7f, pal.l2, mix(pal.l2, pal.crest, 0.5f)},
      {HZ + 35 + tideOff, A, Lw, v, 0.0f, chop, pal.l3, mix(pal.l3, pal.crest, 0.8f)},
  };
  static int16_t ys[SW];      // front wave surface, kept for the surfer
  static uint8_t us[SW];      // front wave "how close to the crest", 0..255

  for (int li = 0; li < 3; li++) {
    const Layer& L = layers[li];
    const float k = 2.0f * PI_F / L.len;
    for (int x = 0; x < SW; x++) {
      float th = (x - L.speed * t) * k + L.phase;
      // Skewed sine: gentle back, steep face on the side the wave travels to.
      float u = 0.5f + 0.5f * fsin(th - 0.6f * fsin(th));
      float yf = L.base - L.amp * u * u + L.chop * fsin(th * 5.3f + t * 2.6f + li * 2.0f);
      int y = clampi((int)lroundf(yf), HZ + 2, SH - 1);
      g.drawFastVLine(x, y, SH - y, L.col);
      g.drawPixel(x, y, L.crest);
      if (li == 2) {
        ys[x] = (int16_t)y;
        us[x] = (uint8_t)(u * 255.0f);
      }
    }

    if (li == 1) {
      // ---- light glittering on the water, under the sun or moon
      if (lightStrength > 0.05f && by < HZ + 8) {
        for (int y = HZ + 3; y < SH; y += 2) {
          uint32_t seed = (uint32_t)y * 131u + ms / 170u;
          if (hash01(seed) < 0.3f) continue;
          float spread = 3.0f + (y - HZ) * 0.42f;
          int w = 2 + (int)(hash01(seed + 7) * spread);
          int x = bx + (int)((hash01(seed + 3) - 0.5f) * spread * 2.0f) - w / 2;
          g.drawFastHLine(x, y, w, mix(pal.l2, lightCol, lightStrength * (0.45f + 0.55f * hash01(seed + 11))));
        }
      }

      // ---- the pier, standing in the water in front of the far swells
      const int deck = HZ - 10;
      const Col pc = pal.pier;
      for (int x = 243; x < SW; x += 13) g.fillRect(x, deck + 3, 2, SH - deck, pc);
      for (int x = 243; x + 13 < SW; x += 26) {
        g.drawLine(x + 1, deck + 4, x + 13, deck + 16, pc);
        g.drawLine(x + 13, deck + 4, x + 1, deck + 16, pc);
      }
      g.fillRect(236, deck, SW - 236, 3, pc);
      g.drawFastHLine(236, deck - 4, SW - 236, pc);
      for (int x = 237; x < SW; x += 6) g.drawFastVLine(x, deck - 4, 4, pc);
      g.fillRect(288, deck - 7, 19, 7, pc);
      g.fillTriangle(285, deck - 7, 297, deck - 12, 310, deck - 7, pc);
      const int lamps[2] = {251, 271};
      for (int i = 0; i < 2; i++) {
        g.drawFastVLine(lamps[i], deck - 10, 10, pc);
        g.drawFastHLine(lamps[i] - 1, deck - 11, 3, pc);
      }
      if (e < 0.05f) {          // lights come on around sunset
        float on = clampf((0.05f - e) / 0.1f, 0, 1);
        const Col lamp = 0xFFD98Au;
        for (int i = 0; i < 2; i++) {
          int lx = lamps[i], ly = deck - 9;
          g.drawPixel(lx, ly, mix(pc, lamp, on));
          Col halo = mix(sky[clampi(ly, 0, HZ)], lamp, 0.45f * on);
          g.drawPixel(lx - 1, ly, halo);
          g.drawPixel(lx + 1, ly, halo);
          g.drawPixel(lx, ly + 1, halo);
        }
        g.fillRect(291, deck - 5, 3, 3, mix(pc, lamp, on));
        g.fillRect(300, deck - 5, 3, 3, mix(pc, lamp, on * 0.8f));
      }
    }
  }

  // ---- white water on the front wave
  const Col foam = mix(pal.l3, mix(pal.crest, WHITE, 0.6f), e > 0 ? 0.95f : 0.6f);
  if (A >= 5.5f) {
    for (int x = 0; x < SW; x++) {
      if (us[x] > 205) g.drawFastVLine(x, ys[x], 1 + (us[x] - 205) / 12, foam);
    }
  }
  // wind chop throws up scattered whitecaps
  if (chop > 1.2f) {
    for (uint32_t i = 0; i < 14; i++) {
      uint32_t seed = i * 97u + ms / 400u;
      int x = (int)(hash01(seed) * SW);
      int y = ys[clampi(x, 0, SW - 1)] + 3 + (int)(hash01(seed + 5) * 8);
      if (y < SH - 1) g.drawFastHLine(x, y, 2 + (int)(hash01(seed + 9) * 3), mix(pal.l3, foam, 0.6f));
    }
  }
  // offshore wind blows spray back off the crests
  if ((wk == W_OFFSHORE || wk == W_CROSS_OFF) && windSpd >= 7.0f && A >= 5.5f) {
    for (int x = 2; x < SW; x += 3) {
      if (us[x] < 225) continue;
      for (uint32_t j = 0; j < 3; j++) {
        float age = fmodf(t * 1.4f + hash01((uint32_t)x * 13u + j * 7u), 1.0f);
        int sx = x - (int)(age * (10.0f + windSpd * 0.5f));
        int sy = ys[x] - 1 - (int)(age * 7.0f);
        if (sx >= 0 && sy > HZ - 6) g.drawPixel(sx, sy, mix(sky[clampi(sy, 0, HZ)], foam, (1.0f - age) * 0.8f));
      }
    }
  }

  // ---- a surfer, when it's light out and worth paddling out
  if (ready && e > -0.02f && ratingOf(d.now.score, d.now.surfHi) >= R_FAIR) {
    const Layer& L = layers[2];
    // Follow one crest across the scene, riding just ahead of it on the face.
    const float crestTh = 1.5708f + 0.55f;     // where the skewed sine peaks
    float xc = fmodf(L.speed * t + (crestTh - L.phase) * L.len / (2.0f * PI_F), L.len);
    if (xc < 0) xc += L.len;
    int sx = 14 + (int)xc + (int)(L.len * 0.10f) + (int)lroundf(3.0f * fsin(t * 1.1f));
    if (sx > 12 && sx < 226) {
      float slope = (float)(ys[clampi(sx + 4, 0, SW - 1)] - ys[clampi(sx - 4, 0, SW - 1)]) / 8.0f;
      drawSurfer(g, sx, ys[sx], slope, mix(pal.pier, 0x05080Cu, 0.5f), mix(pal.l3, 0xFFE28Au, e > 0.05f ? 1.0f : 0.6f));
    }
  }

  // ---- rain
  if (raining) {
    Col rc = mix(pal.skyLow, WHITE, 0.45f);
    for (uint32_t i = 0; i < 46; i++) {
      int x = (int)(hash01(i * 5 + 2) * (SW + 20)) - 10;
      int y = (int)fmodf(hash01(i * 9 + 4) * SH + t * (150.0f + 60.0f * hash01(i)), (float)SH);
      g.drawLine(x, y, x - 2, y + 5, rc);
    }
  }

  // ---- words on the sky, edged in a dark tone so they stay readable when a
  // white cloud drifts behind them
  Col edge = mix(sky[20], 0x000000u, 0.55f);
  Pen p{g, 0};
  auto skyText = [&](const char* s, int x, int y, Font f, textdatum_t datum) {
    static const int8_t off[5][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}, {1, 1}};
    for (auto& o : off) p.text(s, x + o[0], y + o[1], f, edge, datum);
    p.text(s, x, y, f, WHITE, datum);
  };
  skyText(SPOT_NAME, 10, 4, &F::Yellowtail_32, textdatum_t::top_left);
  if (now > 1600000000) {
    char buf[24];
    fmtClock(buf, sizeof buf, now, d.utcOffset);
    skyText(buf, 312, 31, &F::FreeSansBold12pt7b, textdatum_t::baseline_right);
    LocalTm lt = localTm(now, d.utcOffset);
    snprintf(buf, sizeof buf, "%s %s %d", dayName(lt.wday), monthName(lt.mon), lt.mday);
    skyText(buf, 312, 11, &F::DejaVu9, textdatum_t::baseline_right);
  }
  if (d.demo) p.text("DEMO DATA", 160, 11, &F::DejaVu9, WHITE, textdatum_t::baseline_center);

  // page dots
  for (int i = 0; i < PAGE_COUNT; i++)
    g.fillSmoothCircle(9 + i * 8, SH - 7, 2, i == PAGE_NOW ? WHITE : mix(pal.l3, WHITE, 0.3f));
}

// ============================================================ NOW page, lower half

static bool isDaylight(const SurfData& d, time_t t);

static void drawNowPanels(Pen& p, const SurfData& d, time_t now) {
  const int Y = BAND_H;
  p.rect(0, Y, SCREEN_W, SCREEN_H - Y, BG);
  if (!d.ready()) {
    p.text("Waiting for the first forecast...", 160, Y + 68, &F::DejaVu12, MID, textdatum_t::middle_center);
    return;
  }
  char a[48], b[48];
  const Hour& n = d.now;
  const Rating r = ratingOf(n.score, n.surfHi);
  const int32_t off = d.utcOffset;

  // ---- the call: how big, how clean, is it worth it
  fmtSurfRange(a, sizeof a, n.surfLo, n.surfHi);
  int x = 8;
  x += p.text(a, x, Y + 40, &F::FreeSansBold24pt7b, TXT);
  p.text("FT", x + 5, Y + 40, &F::FreeSansBold9pt7b, MUTED);
  int dx = x + 36;
  snprintf(b, sizeof b, "%s", sizeWords(n.surfHi));
  b[0] = (char)toupper((unsigned char)b[0]);
  Font wf = p.width(b, &F::DejaVu12) <= 226 - dx ? &F::DejaVu12 : &F::DejaVu9;
  p.text(b, dx, Y + 19, wf, TXT);
  p.text(surfaceWord(n.wind, n.windSpd), dx, Y + 36, wf, windCol(n.wind));

  // The rating sits alone, centred in the strip; it only moves up to make
  // room for a warning when the numbers have not refreshed for a while.
  long stale = d.fetchedAt ? (long)(now - d.fetchedAt) / 60 : 0;
  const bool warn = stale > 45;
  const int py = warn ? Y + 6 : Y + 12;
  p.rrect(232, py, 80, 22, 11, ratingCol(r));
  p.text(ratingName(r), 272, py + 12, &F::FreeSansBold9pt7b, BG, textdatum_t::middle_center);
  if (warn) {
    snprintf(b, sizeof b, "data %ldm old", stale);
    p.text(b, 272, Y + 40, &F::DejaVu9, ratingCol(R_POOR), textdatum_t::baseline_center);
  }

  // ---- six tiles
  const int R1 = Y + 47, R2 = Y + 92;
  p.hline(0, Y + 46, SCREEN_W, LINE);
  p.hline(0, Y + 91, SCREEN_W, LINE);
  p.vline(106, Y + 47, 89, LINE);
  p.vline(213, Y + 47, 89, LINE);
  const int C1 = 8, C2 = 115, C3 = 222;

  // SWELL
  bool hasSwell = n.swellHt > 0.05f;
  float sHt = hasSwell ? n.swellHt : n.waveHt, sPer = hasSwell ? n.swellPer : n.wavePer;
  int sDir = hasSwell ? n.swellDir : n.waveDir;
  x = C1 + p.text("SWELL", C1, R1 + 11, &F::DejaVu9, MUTED);
  snprintf(a, sizeof a, "%s", compass(sDir));
  p.text(a, x + 6, R1 + 11, &F::DejaVu9, MID);
  arrow(p, 94, R1 + 8, 6, sDir + 180.0f, TEAL);
  snprintf(a, sizeof a, "%.1f", sHt);
  x = bigSmall(p, C1, R1 + 30, a, "ft");
  snprintf(a, sizeof a, "%.0f", sPer);
  bigSmall(p, x + 5, R1 + 30, a, "s");
  // second line: a second swell in the water if there is one, else the direction
  if (d.swell2Ht >= 0.7f) {
    snprintf(a, sizeof a, "+%.1fft %.0fs %s", d.swell2Ht, d.swell2Per, compass(d.swell2Dir));
    p.text(a, C1, R1 + 41, &F::DejaVu9, MID);
  } else {
    snprintf(a, sizeof a, "from %d", sDir);
    x = C1 + p.text(a, C1, R1 + 41, &F::DejaVu9, MID);
    degSmall(p, x, R1 + 41, MID);
  }

  // WIND
  p.text("WIND", C2, R1 + 11, &F::DejaVu9, MUTED);
  arrow(p, 201, R1 + 8, 6, n.windDir + 180.0f, windCol(n.wind));
  snprintf(a, sizeof a, "%.0f", n.windSpd);
  x = bigSmall(p, C2, R1 + 30, a, "mph");
  if (n.windGust >= n.windSpd + 6.0f) {
    snprintf(a, sizeof a, "gust %.0f", n.windGust);
    p.text(a, x + 5, R1 + 30, &F::DejaVu9, MUTED);
  }
  snprintf(a, sizeof a, "%s %s", windName(n.wind), compass(n.windDir));
  p.text(a, C2, R1 + 41, &F::DejaVu9, windCol(n.wind));

  // TIDE
  p.text("TIDE", C3, R1 + 11, &F::DejaVu9, MUTED);
  if (d.haveTides) {
    snprintf(a, sizeof a, "%.1f", n.tide);
    x = bigSmall(p, C3, R1 + 30, a, "ft");
    if (tideRising(d, now)) p.tri(x + 5, R1 + 29, x + 15, R1 + 29, x + 10, R1 + 20, TEAL);
    else p.tri(x + 5, R1 + 21, x + 15, R1 + 21, x + 10, R1 + 30, TEAL);
    const Tide* nt = nextTide(d, now);
    if (nt) {
      fmtClockTight(b, sizeof b, nt->t, off);
      snprintf(a, sizeof a, "%s %s %.1f", nt->high ? "High" : "Low", b, nt->ft);
      p.text(a, C3, R1 + 41, &F::DejaVu9, MID);
    }
  } else {
    p.text("--", C3, R1 + 30, &F::FreeSansBold12pt7b, MUTED);
  }

  // WATER
  p.text("WATER", C1, R2 + 11, &F::DejaVu9, MUTED);
  if (!isnan(d.waterTemp)) {
    snprintf(a, sizeof a, "%.0f", d.waterTemp);
    x = C1 + p.text(a, C1, R2 + 30, &F::FreeSansBold12pt7b, TXT);
    x += degBig(p, x, R2 + 30, TXT);
    p.text("F", x + 1, R2 + 30, &F::DejaVu9, MID);
  }
  p.text(wetsuitFor(d.waterTemp), C1, R2 + 41, &F::DejaVu9, SAND);

  // AIR
  p.text("AIR", C2, R2 + 11, &F::DejaVu9, MUTED);
  weatherIcon(p, 195, R2 + 17, n.wcode, isDaylight(d, now), BG);
  snprintf(a, sizeof a, "%.0f", n.airTemp);
  x = C2 + p.text(a, C2, R2 + 30, &F::FreeSansBold12pt7b, TXT);
  x += degBig(p, x, R2 + 30, TXT);
  p.text("F", x + 1, R2 + 30, &F::DejaVu9, MID);
  snprintf(a, sizeof a, "%s, UV %.0f", weatherWord(n.wcode), n.uv);
  if (p.width(a, &F::DejaVu9) > 94) snprintf(a, sizeof a, "%s", weatherWord(n.wcode));
  p.text(a, C2, R2 + 41, &F::DejaVu9, MID);

  // SUN: whichever comes next
  int di = dayIndex(d, now);
  float tw = twilightMinutes(SPOT_LAT, now);
  time_t ev = 0;
  bool rise = true;
  for (int i = di < 0 ? 0 : di; i < d.nDays && !ev; i++) {
    if (now < d.days[i].sunrise) ev = d.days[i].sunrise, rise = true;
    else if (now < d.days[i].sunset) ev = d.days[i].sunset, rise = false;
  }
  p.text(rise ? "SUNRISE" : "SUNSET", C3, R2 + 11, &F::DejaVu9, MUTED);
  if (ev) {
    LocalTm lt = localTm(ev, off);
    int h12 = lt.hour % 12 == 0 ? 12 : lt.hour % 12;
    snprintf(a, sizeof a, "%d:%02d", h12, lt.min);
    bigSmall(p, C3, R2 + 30, a, lt.hour < 12 ? "AM" : "PM");
    time_t light = rise ? ev - (time_t)(tw * 60) : ev + (time_t)(tw * 60);
    fmtClockTight(b, sizeof b, light, off);
    snprintf(a, sizeof a, "%s %s", rise ? "first light" : "last light", b);
    p.text(a, C3, R2 + 41, &F::DejaVu9, SAND);
  }
}

// ============================================================ shared page header

static void header(Pen& p, const char* title, int page, const char* note = SPOT_REGION, Col noteCol = MUTED) {
  p.rect(0, 0, SCREEN_W, 24, CARD);
  p.hline(0, 24, SCREEN_W, LINE);
  p.text(title, 8, 17, &F::FreeSansBold9pt7b, TXT);
  for (int i = 0; i < PAGE_COUNT; i++) p.disc(296 + i * 8, 12, 2, i == page ? TEAL : 0x2B4A60u);
  p.text(note, 284, 16, &F::DejaVu9, noteCol, textdatum_t::baseline_right);
}

// ============================================================ FORECAST page

static void drawForecast(Pen& p, const SurfData& d, time_t now) {
  p.rect(0, 0, SCREEN_W, SCREEN_H, BG);
  char a[48], b[16];
  header(p, "3-DAY FORECAST", PAGE_FORECAST, SPOT_NAME);   // the full place name crowds this long title
  if (!d.ready()) {
    p.text("Waiting for the first forecast...", 160, 130, &F::DejaVu12, MID, textdatum_t::middle_center);
    return;
  }
  const int32_t off = d.utcOffset;
  const int H0 = 5, H1 = 19;                 // chart shows 5 AM to 7 PM
  const int CH_TOP = 50, CH_BOT = 104;       // bar area
  float maxHi = 4.0f;
  for (int i = 0; i < d.nHours; i++)
    if (d.hours[i].surfHi > maxHi) maxHi = d.hours[i].surfHi;
  const int nowIdx = hourIndex(d, now);

  for (int day = 0; day < N_DAYS; day++) {
    const int x0 = day * 107;
    if (day > 0) p.vline(x0 - 1, 30, 204, LINE);
    if (day * 24 + H0 >= d.nHours) continue;

    // ---- day summary over the daylight hours
    float sumLo = 0, sumHi = 0, sumPer = 0, vx = 0, vy = 0;
    int cnt = 0, best = 0;
    for (int h = 6; h <= 18; h++) {
      int i = day * 24 + h;
      if (i >= d.nHours) break;
      const Hour& hr = d.hours[i];
      sumLo += hr.surfLo;
      sumHi += hr.surfHi;
      sumPer += hr.wavePer;
      vx += sinf(hr.waveDir * PI_F / 180.0f);
      vy += cosf(hr.waveDir * PI_F / 180.0f);
      if (hr.score > best) best = hr.score;
      cnt++;
    }
    if (cnt == 0) continue;
    float lo = sumLo / cnt, hi = sumHi / cnt;
    int dir = ((int)lroundf(atan2f(vx, vy) * 180.0f / PI_F) + 360) % 360;
    Rating rt = ratingOf((uint8_t)best, hi);

    // ---- title
    LocalTm lt = localTm(d.hour0 + (time_t)day * 86400 + 12 * 3600, off);
    snprintf(a, sizeof a, "%s %d", dayName(lt.wday), lt.mday);
    p.text(day == 0 ? "TODAY" : a, x0 + 8, 43, &F::FreeSansBold9pt7b, TXT);

    // ---- hourly bars: height is surf size, colour is quality
    time_t rise = day < d.nDays ? d.days[day].sunrise : 0, set = day < d.nDays ? d.days[day].sunset : 0;
    for (int h = H0; h <= H1; h++) {
      int i = day * 24 + h;
      if (i >= d.nHours) break;
      const Hour& hr = d.hours[i];
      time_t t = d.hour0 + (time_t)i * 3600;
      int bh = clampi((int)lroundf(hr.surfHi / maxHi * (CH_BOT - CH_TOP)), 2, CH_BOT - CH_TOP);
      Col col = ratingCol(ratingOf(hr.score, hr.surfHi));
      bool dark = rise && (t + 1800 < rise || t + 1800 > set);
      if (dark) col = mix(col, BG, 0.62f);
      else if (i < nowIdx) col = mix(col, BG, 0.45f);
      int bx = x0 + 8 + (h - H0) * 6;
      p.rect(bx, CH_BOT - bh, 5, bh, col);
      if (i == nowIdx) p.tri(bx - 1, CH_BOT - bh - 7, bx + 5, CH_BOT - bh - 7, bx + 2, CH_BOT - bh - 3, WHITE);
    }
    p.hline(x0 + 8, CH_BOT + 1, 90, LINE);
    p.text("6a", x0 + 8 + 1 * 6 + 2, CH_BOT + 12, &F::DejaVu9, MUTED, textdatum_t::baseline_center);
    p.text("12p", x0 + 8 + 7 * 6 + 2, CH_BOT + 12, &F::DejaVu9, MUTED, textdatum_t::baseline_center);
    p.text("6p", x0 + 8 + 13 * 6 + 2, CH_BOT + 12, &F::DejaVu9, MUTED, textdatum_t::baseline_center);

    // ---- size, with the day's rating beside it
    fmtSurfRange(a, sizeof a, lo, hi);
    int xe = bigSmall(p, x0 + 8, 141, a, "ft");
    if (xe <= x0 + 58) {
      p.rrect(x0 + 61, 127, 39, 15, 7, ratingCol(rt));
      p.text(ratingName(rt), x0 + 81, 135, &F::DejaVu9, BG, textdatum_t::middle_center);
    }
    snprintf(a, sizeof a, "%.0fs from %s", sumPer / cnt, compass(dir));
    p.text(a, x0 + 8, 155, &F::DejaVu9, MID);

    // ---- wind, morning and afternoon
    const int rowsAt[2] = {8, 14};
    const char* rowsName[2] = {"AM", "PM"};
    for (int k = 0; k < 2; k++) {
      int i = day * 24 + rowsAt[k];
      if (i >= d.nHours) break;
      const Hour& hr = d.hours[i];
      int y = 169 + k * 13;
      p.text(rowsName[k], x0 + 8, y, &F::DejaVu9, MUTED);
      snprintf(a, sizeof a, "%.0f %s", hr.windSpd, windName(hr.wind));
      p.text(a, x0 + 28, y, &F::DejaVu9, windCol(hr.wind));
    }

    // ---- the first two tide turns in daylight
    int shown = 0;
    for (int i = 0; i < d.nTides && shown < 2; i++) {
      const Tide& td = d.tides[i];
      LocalTm tl = localTm(td.t, off);
      if (dayIndex(d, td.t) != day || tl.hour < 5 || tl.hour >= 20) continue;
      fmtClockTight(b, sizeof b, td.t, off);
      snprintf(a, sizeof a, "%s %s", td.high ? "Hi" : "Lo", b);
      int x = x0 + 8 + p.text(a, x0 + 8, 196 + shown * 13, &F::DejaVu9, MID);
      snprintf(a, sizeof a, "%.1f", td.ft);
      p.text(a, x + 5, 196 + shown * 13, &F::DejaVu9, MUTED);
      shown++;
    }

    // ---- weather
    int wi = day * 24 + 12 < d.nHours ? day * 24 + 12 : d.nHours - 1;
    weatherIcon(p, x0 + 18, 226, d.hours[wi].wcode, true, BG);
    if (day < d.nDays) {
      snprintf(a, sizeof a, "%.0f", d.days[day].tMax);
      int x = x0 + 38;
      x += p.text(a, x, 231, &F::FreeSansBold9pt7b, TXT);
      x += degSmall(p, x, 228, TXT) + 4;
      snprintf(a, sizeof a, "%.0f", d.days[day].tMin);
      x += p.text(a, x, 231, &F::DejaVu9, MUTED);
      degSmall(p, x, 231, MUTED);
    }
  }
}

// ============================================================ TIDE & LIGHT page

static bool isDaylight(const SurfData& d, time_t t) {
  if (d.nDays == 0) return true;
  int di = dayIndex(d, t);
  time_t shift = 0;
  if (di < 0) {
    shift = (time_t)di * 86400;
    di = 0;
  } else if (di >= d.nDays) {
    shift = (time_t)(di - (d.nDays - 1)) * 86400;
    di = d.nDays - 1;
  }
  return t >= d.days[di].sunrise + shift && t <= d.days[di].sunset + shift;
}

static void lightRow(Pen& p, int x, int y, const char* label, time_t t, int32_t off) {
  char b[16];
  fmtClockTight(b, sizeof b, t, off);
  p.text(label, x + 8, y, &F::DejaVu9, MID);
  p.text(b, x + 92, y, &F::DejaVu9, TXT, textdatum_t::baseline_right);
}

static void drawTidePage(Pen& p, const SurfData& d, time_t now) {
  p.rect(0, 0, SCREEN_W, SCREEN_H, BG);
  header(p, "TIDE & LIGHT", PAGE_TIDE);
  if (!d.ready()) {
    p.text("Waiting for the first forecast...", 160, 130, &F::DejaVu12, MID, textdatum_t::middle_center);
    return;
  }
  const int32_t off = d.utcOffset;
  char a[48], b[16];

  // ---- headline
  if (d.haveTides) {
    snprintf(a, sizeof a, "%.1f", d.now.tide);
    int x = bigSmall(p, 10, 46, a, "ft");
    p.text(tideRising(d, now) ? "and rising" : "and falling", x + 6, 46, &F::DejaVu12, TEAL);
    const Tide* nt = nextTide(d, now);
    if (nt) {
      fmtClock(b, sizeof b, nt->t, off);
      snprintf(a, sizeof a, "%s %s, %.1f ft", nt->high ? "High" : "Low", b, nt->ft);
      p.text(a, 310, 46, &F::DejaVu9, MID, textdatum_t::baseline_right);
    }
  }

  // ---- 30 hour tide curve, starting 4 hours ago
  const int X0 = 10, X1 = 310, BT = 54, BB = 150;      // chart box
  const int YT = BT + 20, YB = BB - 20;                // where the curve lives
  const time_t t0 = now - 4 * 3600;
  const float secPerPx = 30.0f * 3600.0f / (X1 - X0);
  if (!d.haveTides) {
    p.rrect(X0, BT, X1 - X0, BB - BT, 6, CARD);
    p.text("No tide data yet", 160, (BT + BB) / 2, &F::DejaVu12, MUTED, textdatum_t::middle_center);
  } else {
    float lo = 99, hi = -99;
    for (int x = X0; x < X1; x += 4) {
      float v = tideAt(d, t0 + (time_t)((x - X0) * secPerPx));
      if (v < lo) lo = v;
      if (v > hi) hi = v;
    }
    if (hi - lo < 2.0f) {
      float m = (hi + lo) * 0.5f;
      lo = m - 1.0f;
      hi = m + 1.0f;
    }
    auto yOf = [&](float v) { return YB - (int)lroundf((v - lo) / (hi - lo) * (YB - YT)); };
    for (int x = X0; x < X1; x++) {
      time_t t = t0 + (time_t)((x - X0) * secPerPx);
      bool day = isDaylight(d, t);
      int y = yOf(tideAt(d, t));
      p.vline(x, BT, y - BT, day ? 0x123752u : 0x081A29u);
      p.vline(x, y, BB - y, day ? 0x1583AAu : 0x0C5273u);
      p.px(x, y, 0xA9F0FFu);
      p.px(x, y + 1, day ? 0x52CDEEu : 0x3596BCu);
    }
    // hours along the bottom; midnight is marked through the chart and named
    LocalTm l0 = localTm(t0, off);
    time_t firstHour = t0 + (3600 - (l0.min * 60 + (long)((t0 + off) % 60)));
    for (time_t t = firstHour; t < t0 + 30 * 3600; t += 3600) {
      LocalTm lt = localTm(t, off);
      if (lt.hour % 6 != 0) continue;
      int x = X0 + (int)((t - t0) / secPerPx);
      if (x < X0 + 8 || x > X1 - 8) continue;
      if (lt.hour == 0) {
        for (int y = BT + 2; y < BB; y += 4) p.vline(x, y, 2, 0x5F7F96u);
        p.text(dayName(lt.wday), x, BB + 11, &F::DejaVu9, MID, textdatum_t::baseline_center);
      } else {
        p.vline(x, BB - 3, 3, 0x5F7F96u);
        fmtHourTight(b, sizeof b, lt.hour);
        p.text(b, x, BB + 11, &F::DejaVu9, MUTED, textdatum_t::baseline_center);
      }
    }
    // now: a dotted line with a marker on top
    int xn = X0 + (int)((now - t0) / secPerPx);
    int yn = yOf(d.now.tide);
    for (int y = BT + 6; y < BB; y += 3) p.px(xn, y, 0xBFD3E0u);
    p.tri(xn - 4, BT, xn + 4, BT, xn, BT + 5, TEAL);
    // highs and lows
    for (int i = 0; i < d.nTides; i++) {
      const Tide& td = d.tides[i];
      if (td.t < t0 || td.t > t0 + 30 * 3600) continue;
      int x = X0 + (int)((td.t - t0) / secPerPx);
      int y = yOf(td.ft);
      p.disc(x, y, 2, WHITE);
      fmtClockTight(b, sizeof b, td.t, off);
      snprintf(a, sizeof a, "%.1f  %s", td.ft, b);
      int w = p.width(a, &F::DejaVu9);
      int lx = clampi(x - w / 2, X0 + 3, X1 - w - 3);
      p.text(a, lx, td.high ? y - 7 : y + 14, &F::DejaVu9, WHITE);
    }
    p.disc(xn, yn, 4, TEAL);
    p.disc(xn, yn, 2, WHITE);
  }

  // ---- three cards: morning, evening, moon
  const int CY = 170, CH = 66, CW = 100;
  const int CX[3] = {6, 110, 214};
  for (int i = 0; i < 3; i++) p.rrect(CX[i], CY, CW, CH, 6, CARD);
  int di = dayIndex(d, now);
  if (di < 0) di = 0;
  time_t twS = (time_t)(twilightMinutes(SPOT_LAT, now) * 60);

  if (di < d.nDays) {
    // morning: today's until the sun is up, then tomorrow's
    int dm = (now < d.days[di].sunrise || di + 1 >= d.nDays) ? di : di + 1;
    p.text(dm == di ? "THIS MORNING" : "TOMORROW AM", CX[0] + 8, CY + 15, &F::DejaVu9, SAND);
    lightRow(p, CX[0], CY + 31, "Light", d.days[dm].sunrise - twS, off);
    lightRow(p, CX[0], CY + 45, "Sunrise", d.days[dm].sunrise, off);
    snprintf(a, sizeof a, "UV max %.0f", d.days[dm].uvMax);
    p.text(a, CX[0] + 8, CY + 59, &F::DejaVu9, MUTED);

    // evening: today's until dark, then tomorrow's
    int de = (now < d.days[di].sunset + twS || di + 1 >= d.nDays) ? di : di + 1;
    p.text(de == di ? "THIS EVENING" : "TOMORROW PM", CX[1] + 8, CY + 15, &F::DejaVu9, SAND);
    lightRow(p, CX[1], CY + 31, "Sunset", d.days[de].sunset, off);
    lightRow(p, CX[1], CY + 45, "Dark", d.days[de].sunset + twS, off);
    long left = (long)(d.days[di].sunset + twS - now);
    if (de == di && now >= d.days[di].sunrise - twS && left > 0) {
      snprintf(a, sizeof a, "%ldh %02ldm left", left / 3600, (left % 3600) / 60);
      p.text(a, CX[1] + 8, CY + 59, &F::DejaVu9, TEAL);
    } else {
      long len = (long)(d.days[de].sunset - d.days[de].sunrise);
      snprintf(a, sizeof a, "%ldh %02ldm day", len / 3600, (len % 3600) / 60);
      p.text(a, CX[1] + 8, CY + 59, &F::DejaVu9, MUTED);
    }
  }

  float ph = moonPhase(now);
  p.text("MOON", CX[2] + 8, CY + 15, &F::DejaVu9, SAND);
  drawMoon(p, CX[2] + 21, CY + 40, 11, ph, 0xF1F4FAu, 0x24344Au);
  snprintf(a, sizeof a, "%s", moonName(ph));    // phase name on two lines
  char* sp = strchr(a, ' ');
  if (sp) *sp = 0;
  p.text(a, CX[2] + 39, CY + 33, &F::DejaVu9, TXT);
  if (sp) p.text(sp + 1, CX[2] + 39, CY + 45, &F::DejaVu9, TXT);
  snprintf(a, sizeof a, "%.0f%% lit", moonIllum(ph) * 100.0f);
  p.text(a, CX[2] + 39, CY + 59, &F::DejaVu9, MUTED);
}

// ============================================================ setup and status screens

static void drawSetup(Pen& p, const char* apName, const char* apPass) {
  p.rect(0, 0, SCREEN_W, SCREEN_H, BG);
  p.text("Surf Display", 12, 6, &F::Yellowtail_32, TEAL, textdatum_t::top_left);
  p.text("Wi-Fi setup", 310, 34, &F::DejaVu12, MUTED, textdatum_t::baseline_right);
  p.hline(12, 50, 296, LINE);

  const char* lines[3][2] = {
      {"On your phone, join", nullptr},
      {"A setup page opens.", "If not: 192.168.4.1"},
      {"Choose your Wi-Fi and", "enter its password"},
  };
  int y = 72;
  for (int i = 0; i < 3; i++) {
    char num[2] = {(char)('1' + i), 0};
    p.disc(21, y - 4, 9, TEAL);
    p.text(num, 21, y - 3, &F::FreeSansBold9pt7b, BG, textdatum_t::middle_center);
    p.text(lines[i][0], 38, y, &F::DejaVu12, TXT);
    if (i == 0) {
      p.text(apName, 38, y + 19, &F::FreeSansBold9pt7b, SAND);
      int w = p.text("password ", 38, y + 38, &F::DejaVu12, MUTED);
      p.text(apPass, 38 + w, y + 38, &F::FreeSansBold9pt7b, SAND);
      y += 68;
    } else {
      p.text(lines[i][1], 38, y + 16, &F::DejaVu12, TXT);
      y += 44;
    }
  }

  // QR code that joins the setup network when scanned with a phone camera
  char qr[96];
  snprintf(qr, sizeof qr, "WIFI:T:WPA;S:%s;P:%s;;", apName, apPass);
  p.rrect(208, 86, 104, 104, 6, WHITE);
  p.g.qrcode(qr, 214, 92 + p.oy, 92, 3);
  p.text("or scan to join", 260, 204, &F::DejaVu9, MUTED, textdatum_t::baseline_center);
}

static void drawMessage(Pen& p, const char* title, const char* l1, const char* l2) {
  p.rect(0, 0, SCREEN_W, SCREEN_H, BG);
  p.text("Surf Display", 160, 52, &F::Yellowtail_32, TEAL, textdatum_t::top_center);
  if (title) p.text(title, 160, 128, &F::FreeSansBold12pt7b, TXT, textdatum_t::baseline_center);
  if (l1) p.text(l1, 160, 154, &F::DejaVu12, MID, textdatum_t::baseline_center);
  if (l2) p.text(l2, 160, 174, &F::DejaVu12, MUTED, textdatum_t::baseline_center);
}

// ============================================================ painting through the band

void (*uiBandHook)(lgfx::LGFX_Sprite& band, int y, int rows) = nullptr;

template <typename Fn>
static void paintBands(lgfx::LGFX_Sprite& band, lgfx::LovyanGFX& out, int y0, int y1, Fn draw) {
  for (int y = y0; y < y1; y += BAND_H) {
    int rows = y1 - y < BAND_H ? y1 - y : BAND_H;
    Pen p{band, -y};
    draw(p);
    if (uiBandHook) uiBandHook(band, y, rows);
    out.setClipRect(0, y, SCREEN_W, rows);
    band.pushSprite(&out, 0, y);
    out.clearClipRect();
  }
}

void uiPaintScene(lgfx::LGFX_Sprite& band, lgfx::LovyanGFX& out, const SurfData& d, time_t now, uint32_t ms) {
  drawScene(band, d, now, ms);
  if (uiBandHook) uiBandHook(band, 0, BAND_H);
  band.pushSprite(&out, 0, 0);
}

void uiPaintRows(lgfx::LGFX_Sprite& band, lgfx::LovyanGFX& out, Page page, int y0, int y1, const SurfData& d,
                 time_t now) {
  paintBands(band, out, y0, y1, [&](Pen& p) {
    if (page == PAGE_NOW) drawNowPanels(p, d, now);
    else if (page == PAGE_FORECAST) drawForecast(p, d, now);
    else drawTidePage(p, d, now);
  });
}

void uiPaintSetup(lgfx::LGFX_Sprite& band, lgfx::LovyanGFX& out, const char* apName, const char* apPassword) {
  paintBands(band, out, 0, SCREEN_H, [&](Pen& p) { drawSetup(p, apName, apPassword); });
}

void uiPaintMessage(lgfx::LGFX_Sprite& band, lgfx::LovyanGFX& out, const char* title, const char* line1,
                    const char* line2) {
  paintBands(band, out, 0, SCREEN_H, [&](Pen& p) { drawMessage(p, title, line1, line2); });
}
