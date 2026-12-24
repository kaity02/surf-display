// Turns the forecast services' JSON replies into SurfData.
#pragma once
#include "model.h"

// Open-Meteo marine forecast (waves, swell, water temperature).
bool parseMarine(const char* json, SurfData& d);
// Open-Meteo weather forecast (wind, air, sun). Call after parseMarine.
bool parseWeather(const char* json, SurfData& d);
// NOAA high / low tide predictions, requested in GMT.
bool parseTides(const char* json, SurfData& d);

// Query strings (everything after the host name) for each service.
// Buffers of 640 bytes are plenty.
void marinePath(char* out, size_t n, float lat, float lon);
void weatherPath(char* out, size_t n, float lat, float lon);
void tidesPath(char* out, size_t n, const char* station, time_t now);

#define MARINE_HOST  "marine-api.open-meteo.com"
#define WEATHER_HOST "api.open-meteo.com"
#define TIDES_HOST   "api.tidesandcurrents.noaa.gov"
