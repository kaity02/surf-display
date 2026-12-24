// Surf data, and the maths that turns raw numbers into a surf call.
// Plain C++ with no hardware dependencies, so the same code runs on the
// ESP32 and in the desktop preview.
#pragma once
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

static const int N_HOURS = 72;    // three days, hourly
static const int N_DAYS = 3;
static const int MAX_TIDES = 20;

enum WindKind : uint8_t { W_GLASSY, W_OFFSHORE, W_CROSS_OFF, W_CROSS, W_CROSS_ON, W_ONSHORE };
enum Rating : uint8_t { R_FLAT, R_POOR, R_FAIR, R_GOOD, R_EPIC };

struct Hour {
  // from the marine forecast
  float waveHt = 0, wavePer = 0;      // combined sea state: ft, seconds
  int16_t waveDir = 0;                // degrees, direction it comes FROM
  float swellHt = 0, swellPer = 0;    // primary swell
  int16_t swellDir = 0;
  // from the weather forecast
  float windSpd = 0, windGust = 0;    // mph
  int16_t windDir = 0;                // degrees, direction it comes FROM
  float airTemp = 0, uv = 0;          // deg F
  uint8_t wcode = 0, cloud = 0, rainProb = 0;
  bool isDay = true;
  // worked out by deriveAll()
  float surfLo = 0, surfHi = 0;       // estimated breaking wave face, ft
  float tide = 0;                     // ft above MLLW
  uint8_t score = 0;                  // 0-100
  WindKind wind = W_GLASSY;
};

struct Day {
  time_t sunrise = 0, sunset = 0;
  float uvMax = 0, tMax = 0, tMin = 0;
};

struct Tide {
  time_t t = 0;
  float ft = 0;
  bool high = false;
};

struct Window {          // best stretch of daylight to surf
  bool valid = false;
  bool tomorrow = false;
  time_t start = 0, end = 0;
  uint8_t score = 0;
};

struct SurfData {
  bool haveMarine = false, haveWeather = false, haveTides = false;
  bool demo = false;
  time_t fetchedAt = 0;
  time_t apiNow = 0;             // "current" timestamp reported by the forecast
  int32_t utcOffset = -8 * 3600; // seconds east of UTC, from the forecast
  time_t hour0 = 0;              // UTC epoch of hours[0] (local midnight today)
  int nHours = 0;
  Hour hours[N_HOURS];
  Hour now;                      // current conditions
  float waterTemp = NAN;         // deg F
  float swell2Ht = 0, swell2Per = 0;
  int16_t swell2Dir = 0;
  Day days[N_DAYS];
  int nDays = 0;
  Tide tides[MAX_TIDES];
  int nTides = 0;
  Window best;

  bool ready() const { return haveMarine && haveWeather; }
};

// ---- derived values
// Call after parsing, and again every few minutes so tide and score keep up.
void deriveAll(SurfData& d, time_t now, int beachFacingDeg);

float breakerFt(float waveFt, float periodS, int dirFrom, int beachFacingDeg);
WindKind classifyWind(float mph, int dirFrom, int beachFacingDeg);
uint8_t scoreOf(float surfHi, float periodS, float windMph, WindKind wk, float tideFt, bool haveTide);
Rating ratingOf(uint8_t score, float surfHi);

float tideAt(const SurfData& d, time_t t);
bool tideRising(const SurfData& d, time_t t);
const Tide* nextTide(const SurfData& d, time_t t);

int hourIndex(const SurfData& d, time_t t);   // index into hours[], or -1
int dayIndex(const SurfData& d, time_t t);    // 0 = today, or -1
float moonPhase(time_t t);                    // 0 new, 0.5 full, 1 new again
float moonIllum(float phase);                 // 0..1
float twilightMinutes(float latDeg, time_t t); // length of civil twilight

// sunElevation: -1 (deep night) .. 0 (sunrise/sunset) .. 1 (high noon).
// frac is how far through the day (or the night) we are, 0..1.
float sunElevation(const SurfData& d, time_t now, float* frac);

// ---- words
const char* ratingName(Rating r);
const char* windName(WindKind k);
const char* surfaceWord(WindKind k, float mph);
const char* sizeWords(float surfHiFt);
const char* wetsuitFor(float waterF);
const char* compass(int deg);
const char* weatherWord(uint8_t wcode);
const char* moonName(float phase);

// ---- local time (the forecast tells us the UTC offset, so no TZ database)
struct LocalTm {
  int year, mon, mday, hour, min, wday, yday;
};
LocalTm localTm(time_t t, int32_t utcOffset);
void fmtClock(char* out, size_t n, time_t t, int32_t off);      // "6:42 PM"
void fmtClockTight(char* out, size_t n, time_t t, int32_t off); // "6:42p"
void fmtHourTight(char* out, size_t n, int hour24);             // "7a", "12p"
void fmtSurfRange(char* out, size_t n, float lo, float hi);     // "2-3"
const char* dayName(int wday);                                  // "THU"
const char* monthName(int mon);                                 // "Dec"
