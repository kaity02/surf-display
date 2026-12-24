// Surf Display settings. Change these, rebuild, and upload.
#pragma once

// ---------------------------------------------------------------- your spot
#define SPOT_NAME          "Redondo"             // big script title on the main screen
#define SPOT_REGION        "Redondo Beach, CA"
#define SPOT_LAT           33.8400f              // a point just off the beach
#define SPOT_LON           -118.4000f
// Compass bearing you face when you stand on the sand looking straight out
// to sea. Decides what counts as offshore / onshore wind and which swell
// directions reach the beach. Redondo looks west-south-west.
#define BEACH_FACING_DEG   250
// NOAA tide prediction station (tidesandcurrents.noaa.gov).
// 9410738 = King Harbor, Santa Monica Bay, under a mile from the pier.
#define NOAA_TIDE_STATION  "9410738"

// ---------------------------------------------------------------- behaviour
#define REFRESH_MINUTES    15      // how often to pull fresh conditions
#define DAY_BRIGHTNESS     255     // 0-255
#define NIGHT_BRIGHTNESS   70      // 0-255, used 10 PM to 5 AM
#define NIGHT_DIM_START    22      // hour, 24h clock
#define NIGHT_DIM_END      5
#define PAGE_TIMEOUT_SECONDS 60    // go back to the main screen after this long (0 = stay put)

// ---------------------------------------------------------------- network names
#define SETUP_AP_NAME      "SurfDisplay-Setup"   // Wi-Fi network the display creates for first-time setup
#define HOSTNAME           "surfdisplay"         // reachable as surfdisplay.local for Wi-Fi updates
