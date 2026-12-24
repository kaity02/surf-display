#include "parse.h"

#include <ArduinoJson.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void marinePath(char* out, size_t n, float lat, float lon) {
  snprintf(out, n,
           "/v1/marine?latitude=%.4f&longitude=%.4f"
           "&current=wave_height,wave_direction,wave_period,swell_wave_height,swell_wave_direction,"
           "swell_wave_period,secondary_swell_wave_height,secondary_swell_wave_period,"
           "secondary_swell_wave_direction,sea_surface_temperature"
           "&hourly=wave_height,wave_direction,wave_period,swell_wave_height,swell_wave_direction,"
           "swell_wave_period"
           "&timezone=auto&forecast_days=3&length_unit=imperial&temperature_unit=fahrenheit"
           "&timeformat=unixtime",
           lat, lon);
}

void weatherPath(char* out, size_t n, float lat, float lon) {
  snprintf(out, n,
           "/v1/forecast?latitude=%.4f&longitude=%.4f"
           "&current=temperature_2m,weather_code,wind_speed_10m,wind_direction_10m,wind_gusts_10m,"
           "cloud_cover,is_day,uv_index"
           "&hourly=temperature_2m,weather_code,wind_speed_10m,wind_direction_10m,wind_gusts_10m,"
           "cloud_cover,precipitation_probability,uv_index,is_day"
           "&daily=sunrise,sunset,uv_index_max,temperature_2m_max,temperature_2m_min"
           "&temperature_unit=fahrenheit&wind_speed_unit=mph&timezone=auto&forecast_days=3"
           "&timeformat=unixtime",
           lat, lon);
}

void tidesPath(char* out, size_t n, const char* station, time_t now) {
  // Start a day back so we always know the tide turn before "now".
  time_t from = now - 86400;
  struct tm tmv;
  gmtime_r(&from, &tmv);
  snprintf(out, n,
           "/api/prod/datagetter?product=predictions&application=surfdisplay"
           "&begin_date=%04d%02d%02d&range=120&datum=MLLW&station=%s"
           "&time_zone=gmt&units=english&interval=hilo&format=json",
           tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday, station);
}

// Each hourly sample carries its own timestamp. Slot it by that rather than
// by position, so the two forecasts stay lined up even if one of them rolls
// over to a new day before the other.
static int slotFor(const SurfData& d, JsonArrayConst times, size_t i) {
  long t = times[i] | 0L;
  if (t < (long)d.hour0) return -1;
  long idx = (t - (long)d.hour0) / 3600;
  return idx < N_HOURS ? (int)idx : -1;
}

bool parseMarine(const char* json, SurfData& d) {
  JsonDocument doc;
  if (deserializeJson(doc, json)) return false;
  JsonObjectConst cur = doc["current"];
  JsonObjectConst hr = doc["hourly"];
  JsonArrayConst times = hr["time"];
  if (cur.isNull() || times.isNull() || times.size() == 0) return false;

  d.utcOffset = doc["utc_offset_seconds"] | d.utcOffset;
  d.apiNow = (time_t)(cur["time"] | 0L);
  d.hour0 = (time_t)(times[0] | 0L);

  d.now.waveHt = cur["wave_height"] | 0.0f;
  d.now.wavePer = cur["wave_period"] | 0.0f;
  d.now.waveDir = cur["wave_direction"] | 0;
  d.now.swellHt = cur["swell_wave_height"] | 0.0f;
  d.now.swellPer = cur["swell_wave_period"] | 0.0f;
  d.now.swellDir = cur["swell_wave_direction"] | 0;
  d.swell2Ht = cur["secondary_swell_wave_height"] | 0.0f;
  d.swell2Per = cur["secondary_swell_wave_period"] | 0.0f;
  d.swell2Dir = cur["secondary_swell_wave_direction"] | 0;
  d.waterTemp = cur["sea_surface_temperature"] | NAN;

  JsonArrayConst wh = hr["wave_height"], wd = hr["wave_direction"], wp = hr["wave_period"];
  JsonArrayConst sh = hr["swell_wave_height"], sd = hr["swell_wave_direction"], sp = hr["swell_wave_period"];
  int count = 0;
  for (size_t i = 0; i < times.size(); i++) {
    int k = slotFor(d, times, i);
    if (k < 0) continue;
    Hour& h = d.hours[k];
    h.waveHt = wh[i] | 0.0f;
    h.waveDir = wd[i] | 0;
    h.wavePer = wp[i] | 0.0f;
    h.swellHt = sh[i] | 0.0f;
    h.swellDir = sd[i] | 0;
    h.swellPer = sp[i] | 0.0f;
    if (k + 1 > count) count = k + 1;
  }
  d.nHours = count;
  d.haveMarine = count > 0;
  return d.haveMarine;
}

bool parseWeather(const char* json, SurfData& d) {
  JsonDocument doc;
  if (deserializeJson(doc, json)) return false;
  JsonObjectConst cur = doc["current"];
  JsonObjectConst hr = doc["hourly"];
  JsonObjectConst dy = doc["daily"];
  JsonArrayConst times = hr["time"];
  if (cur.isNull() || times.isNull() || times.size() == 0) return false;

  if (d.hour0 == 0) {   // marine forecast missing: take the time base from here
    d.utcOffset = doc["utc_offset_seconds"] | d.utcOffset;
    d.apiNow = (time_t)(cur["time"] | 0L);
    d.hour0 = (time_t)(times[0] | 0L);
  }

  d.now.airTemp = cur["temperature_2m"] | 0.0f;
  d.now.wcode = cur["weather_code"] | 0;
  d.now.windSpd = cur["wind_speed_10m"] | 0.0f;
  d.now.windDir = cur["wind_direction_10m"] | 0;
  d.now.windGust = cur["wind_gusts_10m"] | 0.0f;
  d.now.cloud = cur["cloud_cover"] | 0;
  d.now.isDay = (cur["is_day"] | 1) != 0;
  d.now.uv = cur["uv_index"] | 0.0f;

  JsonArrayConst tt = hr["temperature_2m"], wc = hr["weather_code"], ws = hr["wind_speed_10m"];
  JsonArrayConst wd = hr["wind_direction_10m"], wg = hr["wind_gusts_10m"], cc = hr["cloud_cover"];
  JsonArrayConst pp = hr["precipitation_probability"], uv = hr["uv_index"], isd = hr["is_day"];
  int count = 0;
  for (size_t i = 0; i < times.size(); i++) {
    int k = slotFor(d, times, i);
    if (k < 0) continue;
    Hour& h = d.hours[k];
    h.airTemp = tt[i] | 0.0f;
    h.wcode = wc[i] | 0;
    h.windSpd = ws[i] | 0.0f;
    h.windDir = wd[i] | 0;
    h.windGust = wg[i] | 0.0f;
    h.cloud = cc[i] | 0;
    h.rainProb = pp[i] | 0;
    h.uv = uv[i] | 0.0f;
    h.isDay = (isd[i] | 1) != 0;
    if (k + 1 > count) count = k + 1;
  }
  if (!d.haveMarine) d.nHours = count;

  JsonArrayConst sr = dy["sunrise"], ss = dy["sunset"], um = dy["uv_index_max"];
  JsonArrayConst tx = dy["temperature_2m_max"], tn = dy["temperature_2m_min"];
  d.nDays = 0;
  for (size_t i = 0; i < sr.size() && i < (size_t)N_DAYS; i++) {
    Day& day = d.days[i];
    day.sunrise = (time_t)(sr[i] | 0L);
    day.sunset = (time_t)(ss[i] | 0L);
    day.uvMax = um[i] | 0.0f;
    day.tMax = tx[i] | 0.0f;
    day.tMin = tn[i] | 0.0f;
    d.nDays++;
  }
  d.haveWeather = count > 0 && d.nDays > 0;
  return d.haveWeather;
}

// Days since 1970-01-01 for a civil date (Howard Hinnant's algorithm).
static long daysFromCivil(int y, int m, int dd) {
  y -= m <= 2;
  long era = (y >= 0 ? y : y - 399) / 400;
  unsigned yoe = (unsigned)(y - era * 400);
  unsigned doy = (153u * (unsigned)(m + (m > 2 ? -3 : 9)) + 2) / 5 + (unsigned)dd - 1;
  unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097L + (long)doe - 719468L;
}

bool parseTides(const char* json, SurfData& d) {
  JsonDocument doc;
  if (deserializeJson(doc, json)) return false;
  JsonArrayConst p = doc["predictions"];
  if (p.isNull() || p.size() < 2) return false;
  d.nTides = 0;
  for (JsonObjectConst e : p) {
    if (d.nTides >= MAX_TIDES) break;
    const char* ts = e["t"] | "";
    const char* vs = e["v"] | "";
    const char* ty = e["type"] | "";
    int y, mo, dd, hh, mi;
    if (sscanf(ts, "%d-%d-%d %d:%d", &y, &mo, &dd, &hh, &mi) != 5) continue;
    Tide& t = d.tides[d.nTides++];
    t.t = (time_t)(daysFromCivil(y, mo, dd) * 86400L + hh * 3600L + mi * 60L);
    t.ft = (float)atof(vs);
    t.high = ty[0] == 'H';
  }
  d.haveTides = d.nTides >= 2;
  return d.haveTides;
}
