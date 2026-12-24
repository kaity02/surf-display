#include "model.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const float PI_F = 3.14159265f;

static float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
static float lerpf(float a, float b, float t) { return a + (b - a) * clampf(t, 0, 1); }
static int angDiff(int a, int b) {
  int d = abs(a - b) % 360;
  return d > 180 ? 360 - d : d;
}

// ------------------------------------------------------------ surf maths

// How big the wave gets when it finally breaks. Open-ocean swell height
// undersells long-period swell, which stands up much taller on the sandbar.
// Komar & Gaughan (1972): Hb = 0.39 * g^(1/5) * (T * H^2)^(2/5), in metres.
float breakerFt(float waveFt, float periodS, int dirFrom, int beachFacingDeg) {
  if (waveFt <= 0.05f || periodS <= 1.0f) return 0;
  float h = waveFt * 0.3048f;
  float hb = 0.39f * powf(9.81f, 0.2f) * powf(periodS * h * h, 0.4f);
  // Swell that arrives at an angle to the beach loses size on the way in.
  float expo = cosf(angDiff(dirFrom, beachFacingDeg) * PI_F / 180.0f);
  return hb / 0.3048f * clampf(expo, 0.25f, 1.0f);
}

WindKind classifyWind(float mph, int dirFrom, int beachFacingDeg) {
  if (mph < 4.0f) return W_GLASSY;
  // 0 = blowing straight in from the sea, 180 = straight off the land
  int d = angDiff(dirFrom, beachFacingDeg);
  if (d <= 35) return W_ONSHORE;
  if (d <= 70) return W_CROSS_ON;
  if (d < 110) return W_CROSS;
  if (d < 145) return W_CROSS_OFF;
  return W_OFFSHORE;
}

// 0-100. Size 40 + swell period 20 + wind 30 + tide 10.
uint8_t scoreOf(float surfHi, float periodS, float windMph, WindKind wk, float tideFt, bool haveTide) {
  float size;
  if (surfHi < 1.0f) size = surfHi * 8.0f;
  else if (surfHi < 2.0f) size = lerpf(8, 20, surfHi - 1.0f);
  else if (surfHi < 4.0f) size = lerpf(20, 36, (surfHi - 2.0f) / 2.0f);
  else if (surfHi < 8.0f) size = lerpf(36, 40, (surfHi - 4.0f) / 4.0f);
  else size = 38;

  float per = clampf((periodS - 6.0f) / 9.0f, 0, 1) * 20.0f;   // 6 s wind slop .. 15 s groundswell

  float wind;
  switch (wk) {
    case W_GLASSY:    wind = 30; break;
    case W_OFFSHORE:  wind = 30 - fmaxf(0, windMph - 12) * 1.5f; break;
    case W_CROSS_OFF: wind = 25 - fmaxf(0, windMph - 8) * 1.5f; break;
    case W_CROSS:     wind = 19 - fmaxf(0, windMph - 5) * 1.5f; break;
    case W_CROSS_ON:  wind = 15 - fmaxf(0, windMph - 4) * 1.6f; break;
    default:          wind = 13 - fmaxf(0, windMph - 4) * 1.8f; break;
  }
  wind = clampf(wind, 0, 30);

  float tide = 7;   // neutral when we have no tide data
  if (haveTide) {
    if (tideFt < 1.0f) tide = 10 - (1.0f - tideFt) * 6.0f;        // draining out, closing out
    else if (tideFt > 4.0f) tide = 10 - (tideFt - 4.0f) * 4.0f;   // swamped, fat and slow
    else tide = 10;
    tide = clampf(tide, 0, 10);
  }

  float total = size + per + wind + tide;
  // No amount of swell rescues a blown-out day. The ceiling slides with the
  // wind score, so one extra mph never drops the rating a whole step.
  float cap = 100;
  if (wind <= 2) cap = 38;
  else if (wind < 13) cap = lerpf(38, 72, (wind - 2) / 11.0f);
  else if (wind < 19) cap = lerpf(72, 100, (wind - 13) / 6.0f);
  total = fminf(total, cap);
  // ...and small surf is never epic, however clean it is.
  if (surfHi < 1.0f) total = fminf(total, 15);
  else if (surfHi < 1.5f) total = fminf(total, 38);
  else if (surfHi < 2.5f) total = fminf(total, 59);
  else if (surfHi < 6.0f) total = fminf(total, 79);   // EPIC is kept for overhead days
  return (uint8_t)clampf(total + 0.5f, 0, 100);
}

Rating ratingOf(uint8_t score, float surfHi) {
  if (surfHi < 1.0f) return R_FLAT;
  if (score < 40) return R_POOR;
  if (score < 60) return R_FAIR;
  if (score < 80) return R_GOOD;
  return R_EPIC;
}

// ------------------------------------------------------------ tides

// The tide between a high and a low follows a half cosine closely enough.
float tideAt(const SurfData& d, time_t t) {
  if (d.nTides == 0) return 0;
  if (t <= d.tides[0].t) return d.tides[0].ft;
  for (int i = 0; i + 1 < d.nTides; i++) {
    const Tide& a = d.tides[i];
    const Tide& b = d.tides[i + 1];
    if (t < b.t) {
      float f = (float)(t - a.t) / (float)(b.t - a.t);
      return a.ft + (b.ft - a.ft) * (1.0f - cosf(PI_F * f)) * 0.5f;
    }
  }
  return d.tides[d.nTides - 1].ft;
}

const Tide* nextTide(const SurfData& d, time_t t) {
  for (int i = 0; i < d.nTides; i++)
    if (d.tides[i].t > t) return &d.tides[i];
  return nullptr;
}

bool tideRising(const SurfData& d, time_t t) {
  const Tide* n = nextTide(d, t);
  return n ? n->high : false;
}

// ------------------------------------------------------------ time and sky

int hourIndex(const SurfData& d, time_t t) {
  if (d.nHours == 0 || t < d.hour0) return -1;
  long i = (long)((t - d.hour0) / 3600);
  return i < d.nHours ? (int)i : -1;
}

int dayIndex(const SurfData& d, time_t t) {
  if (d.hour0 == 0) return -1;
  long a = (long)((t + d.utcOffset) / 86400);
  long b = (long)((d.hour0 + d.utcOffset) / 86400);
  return (int)(a - b);
}

float moonPhase(time_t t) {
  const double synodic = 2551442.877;       // seconds
  const double newMoon = 947182440.0;       // 2000-01-06 18:14 UTC
  double p = fmod(((double)t - newMoon) / synodic, 1.0);
  if (p < 0) p += 1.0;
  return (float)p;
}

float moonIllum(float phase) { return (1.0f - cosf(2.0f * PI_F * phase)) * 0.5f; }

// Minutes between "light enough to see the sets" (sun 6 degrees below the
// horizon) and sunrise. The same gap applies after sunset.
float twilightMinutes(float latDeg, time_t t) {
  struct tm tmv;
  gmtime_r(&t, &tmv);
  float decl = -23.44f * cosf(2.0f * PI_F * (tmv.tm_yday + 11) / 365.0f) * PI_F / 180.0f;
  float lat = latDeg * PI_F / 180.0f;
  float den = cosf(lat) * cosf(decl);
  float base = sinf(lat) * sinf(decl);
  float hSun = acosf(clampf((sinf(-0.833f * PI_F / 180.0f) - base) / den, -1, 1));
  float hCivil = acosf(clampf((sinf(-6.0f * PI_F / 180.0f) - base) / den, -1, 1));
  float mins = (hCivil - hSun) * 180.0f / PI_F * 4.0f;
  return clampf(mins, 15, 60);
}

float sunElevation(const SurfData& d, time_t now, float* frac) {
  time_t rise = 0, set = 0, prevSet = 0, nextRise = 0;
  int di = dayIndex(d, now);
  if (di >= 0 && di < d.nDays && d.days[di].sunrise > 0) {
    rise = d.days[di].sunrise;
    set = d.days[di].sunset;
    prevSet = di > 0 ? d.days[di - 1].sunset : set - 86400;
    nextRise = di + 1 < d.nDays ? d.days[di + 1].sunrise : rise + 86400;
  } else {
    // No forecast yet: assume a 6:30 to 18:00 day.
    time_t midnight = now - ((now + d.utcOffset) % 86400);
    rise = midnight + 6 * 3600 + 1800;
    set = midnight + 18 * 3600;
    prevSet = set - 86400;
    nextRise = rise + 86400;
  }
  float f, e;
  if (now >= rise && now <= set) {
    f = (float)(now - rise) / (float)(set - rise);
    e = sinf(PI_F * f);
  } else if (now < rise) {
    f = (float)(now - prevSet) / (float)(rise - prevSet);
    e = -sinf(PI_F * f);
  } else {
    f = (float)(now - set) / (float)(nextRise - set);
    e = -sinf(PI_F * f);
  }
  if (frac) *frac = clampf(f, 0, 1);
  return e;
}

// ------------------------------------------------------------ putting it together

static void deriveHour(const SurfData& d, Hour& h, time_t t, int facing) {
  h.tide = tideAt(d, t);
  h.wind = classifyWind(h.windSpd, h.windDir, facing);
  float hb = breakerFt(h.waveHt, h.wavePer, h.waveDir, facing);
  h.surfLo = hb * 0.6f;
  h.surfHi = hb * 0.9f;
  h.score = scoreOf(h.surfHi, h.wavePer, h.windSpd, h.wind, h.tide, d.nTides > 1);
}

static void findBestWindow(SurfData& d, time_t now) {
  d.best = Window();
  int today = dayIndex(d, now);
  for (int pass = 0; pass < 2 && !d.best.valid; pass++) {
    int di = today + pass;
    if (di < 0 || di >= d.nDays || d.days[di].sunrise == 0) continue;
    time_t from = d.days[di].sunrise - 30 * 60;   // first light
    time_t to = d.days[di].sunset + 20 * 60;      // last light
    int bestI = -1;
    float bestAvg = -1;
    for (int i = 0; i + 1 < d.nHours; i++) {
      time_t t0 = d.hour0 + (time_t)i * 3600;
      if (t0 + 3600 <= now) continue;             // already gone
      if (t0 < from || t0 + 7200 > to) continue;  // needs two hours of light
      float avg = (d.hours[i].score + d.hours[i + 1].score) * 0.5f;
      if (avg > bestAvg + 0.01f) {
        bestAvg = avg;
        bestI = i;
      }
    }
    if (bestI < 0) continue;
    int endI = bestI + 2;
    while (endI < d.nHours && endI - bestI < 4 &&
           d.hour0 + (time_t)(endI + 1) * 3600 <= to && d.hours[endI].score >= bestAvg - 5)
      endI++;
    d.best.valid = true;
    d.best.tomorrow = pass == 1;
    d.best.start = d.hour0 + (time_t)bestI * 3600;
    d.best.end = d.hour0 + (time_t)endI * 3600;
    d.best.score = (uint8_t)(bestAvg + 0.5f);
  }
}

void deriveAll(SurfData& d, time_t now, int beachFacingDeg) {
  for (int i = 0; i < d.nHours; i++)
    deriveHour(d, d.hours[i], d.hour0 + (time_t)i * 3600, beachFacingDeg);
  deriveHour(d, d.now, now, beachFacingDeg);
  findBestWindow(d, now);
}

// ------------------------------------------------------------ words

const char* ratingName(Rating r) {
  static const char* n[] = {"FLAT", "POOR", "FAIR", "GOOD", "EPIC"};
  return n[r];
}

const char* windName(WindKind k) {
  static const char* n[] = {"glassy", "offshore", "cross-off", "cross-shore", "cross-on", "onshore"};
  return n[k];
}

const char* surfaceWord(WindKind k, float mph) {
  switch (k) {
    case W_GLASSY: return "glassy";
    case W_OFFSHORE: return mph < 16 ? "clean" : (mph < 25 ? "groomed, windy" : "blown offshore");
    case W_CROSS_OFF: return mph < 12 ? "clean" : "textured";
    case W_CROSS: return mph < 8 ? "light texture" : (mph < 15 ? "bumpy" : "choppy");
    case W_CROSS_ON: return mph < 7 ? "light texture" : (mph < 13 ? "bumpy" : "choppy");
    default: return mph < 7 ? "light texture" : (mph < 12 ? "bumpy" : (mph < 18 ? "choppy" : "blown out"));
  }
}

const char* sizeWords(float hi) {
  if (hi < 1.0f) return "flat";
  if (hi < 2.0f) return "ankle to knee";
  if (hi < 3.0f) return "knee to waist";
  if (hi < 4.0f) return "waist to chest";
  if (hi < 5.0f) return "chest to head";
  if (hi < 6.5f) return "head high";
  if (hi < 9.0f) return "overhead";
  if (hi < 13.0f) return "well overhead";
  return "double overhead";
}

const char* wetsuitFor(float f) {
  if (isnan(f)) return "--";
  if (f >= 74) return "Trunks";
  if (f >= 68) return "Spring suit";
  if (f >= 62) return "3/2 full suit";
  if (f >= 56) return "4/3 full suit";
  if (f >= 50) return "4/3 + booties";
  return "5/4 hooded";
}

const char* compass(int deg) {
  static const char* n[] = {"N", "NNE", "NE", "ENE", "E", "ESE", "SE", "SSE",
                            "S", "SSW", "SW", "WSW", "W", "WNW", "NW", "NNW"};
  int i = (int)floorf(((deg % 360 + 360) % 360) / 22.5f + 0.5f) % 16;
  return n[i];
}

const char* weatherWord(uint8_t c) {
  if (c == 0) return "Clear";
  if (c == 1) return "Mostly clear";
  if (c == 2) return "Partly cloudy";
  if (c == 3) return "Overcast";
  if (c == 45 || c == 48) return "Fog";
  if (c >= 51 && c <= 57) return "Drizzle";
  if (c >= 61 && c <= 67) return "Rain";
  if (c >= 71 && c <= 77) return "Snow";
  if (c >= 80 && c <= 82) return "Showers";
  if (c == 85 || c == 86) return "Snow showers";
  if (c >= 95) return "Thunderstorm";
  return "Cloudy";
}

const char* moonName(float p) {
  if (p < 0.03f || p > 0.97f) return "New moon";
  if (p < 0.22f) return "Waxing crescent";
  if (p < 0.28f) return "First quarter";
  if (p < 0.47f) return "Waxing gibbous";
  if (p < 0.53f) return "Full moon";
  if (p < 0.72f) return "Waning gibbous";
  if (p < 0.78f) return "Last quarter";
  return "Waning crescent";
}

// ------------------------------------------------------------ local time

LocalTm localTm(time_t t, int32_t utcOffset) {
  time_t l = t + utcOffset;
  struct tm tmv;
  gmtime_r(&l, &tmv);
  LocalTm o;
  o.year = tmv.tm_year + 1900;
  o.mon = tmv.tm_mon;
  o.mday = tmv.tm_mday;
  o.hour = tmv.tm_hour;
  o.min = tmv.tm_min;
  o.wday = tmv.tm_wday;
  o.yday = tmv.tm_yday;
  return o;
}

void fmtClock(char* out, size_t n, time_t t, int32_t off) {
  LocalTm l = localTm(t, off);
  int h = l.hour % 12;
  if (h == 0) h = 12;
  snprintf(out, n, "%d:%02d %s", h, l.min, l.hour < 12 ? "AM" : "PM");
}

void fmtClockTight(char* out, size_t n, time_t t, int32_t off) {
  LocalTm l = localTm(t, off);
  int h = l.hour % 12;
  if (h == 0) h = 12;
  snprintf(out, n, "%d:%02d%c", h, l.min, l.hour < 12 ? 'a' : 'p');
}

void fmtHourTight(char* out, size_t n, int hour24) {
  int h = hour24 % 12;
  if (h == 0) h = 12;
  snprintf(out, n, "%d%c", h, (hour24 % 24) < 12 ? 'a' : 'p');
}

void fmtSurfRange(char* out, size_t n, float lo, float hi) {
  int a = (int)floorf(lo + 0.5f);
  int b = (int)floorf(hi + 0.5f);
  if (b <= a) b = a + 1;
  if (hi < 1.0f) {     // under a foot: call it what it is
    a = 0;
    b = 1;
  }
  snprintf(out, n, "%d-%d", a, b);
}

const char* dayName(int wday) {
  static const char* n[] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};
  return n[((wday % 7) + 7) % 7];
}

const char* monthName(int mon) {
  static const char* n[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                            "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  return n[((mon % 12) + 12) % 12];
}
