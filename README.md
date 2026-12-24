# Surf Display

A small touch-screen surf dashboard built on a cheap ESP32 display board. It sits on a desk,
pulls live waves, wind, weather and tides for one beach over Wi-Fi, turns them into a plain
surf call (how big, how clean, worth it or not), and draws an animated ocean that follows the
real time of day, swell size and wind.

It is set up for Redondo Beach, California. Pointing it at another beach is a few lines in one
file.

<table>
  <tr>
    <td><img src="docs/now.png" width="280" alt="Main page at sunset: 2-3 ft, rated FAIR"></td>
    <td><img src="docs/forecast.png" width="280" alt="3-day forecast page"></td>
    <td><img src="docs/tide.png" width="280" alt="Tide and light page"></td>
  </tr>
  <tr>
    <td align="center">Now</td>
    <td align="center">3-day forecast</td>
    <td align="center">Tide &amp; light</td>
  </tr>
  <tr>
    <td><img src="docs/epic.png" width="280" alt="Overhead and offshore, rated EPIC"></td>
    <td><img src="docs/storm.png" width="280" alt="Stormy and blown out, rated POOR"></td>
    <td><img src="docs/night.png" width="280" alt="Night scene with stars and a lit pier"></td>
  </tr>
  <tr>
    <td align="center">A big clean morning</td>
    <td align="center">A blown-out afternoon</td>
    <td align="center">At night</td>
  </tr>
</table>

The first five pictures were drawn by the desktop preview (see [Preview on your computer](#preview-on-your-computer)),
which uses the same drawing code as the display. The night picture was captured from a real
display over Wi-Fi.

## Contents

- [What it shows](#what-it-shows)
- [What you need](#what-you-need)
- [Set it up](#set-it-up)
- [Using the display](#using-the-display)
- [Making changes](#making-changes)
- [Things to know before you edit](#things-to-know-before-you-edit)
- [Checking on the display](#checking-on-the-display)
- [Troubleshooting](#troubleshooting)
- [How the surf call is worked out](#how-the-surf-call-is-worked-out)
- [Data sources and credits](#data-sources-and-credits)

## What it shows

| Page | What is on it |
| --- | --- |
| **Now** | Animated ocean, clock and date. Surf height in feet, a size in body terms ("waist to chest"), surface condition ("glassy", "blown out"), and a rating: FLAT, POOR, FAIR, GOOD or EPIC. Six tiles: swell, wind, tide, water temperature with a wetsuit suggestion, air and weather, next sunrise or sunset. |
| **3-day forecast** | For today and the next two days: an hour-by-hour bar chart coloured by rating, the day's surf range and rating, swell period and direction, morning and afternoon wind, high and low tides, weather and temperatures. |
| **Tide & light** | A 30-hour tide curve with highs and lows marked and daylight shaded, first light, sunrise, sunset, dark, and the moon phase. |

The ocean scene is driven by the data: wave size follows the surf height, wave spacing follows
the swell period, chop and whitecaps follow the wind, the sky follows the sun (dawn, day,
sunset, dusk, night with stars and a moon in its real phase), clouds follow cloud cover, and it
rains when it rains. A surfer appears when the rating is FAIR or better and it is light out.

## What you need

### Hardware

| Item | Notes |
| --- | --- |
| ELEGOO ESP32 2.8" touch display | 320x240 ILI9341 screen, XPT2046 resistive touch, 4 MB flash, USB-C. It has the same wiring as the widely sold "Cheap Yellow Display" (ESP32-2432S028R), so those boards should work too. |
| USB-C **data** cable | Some cables only charge. If the computer never sees the board, try another cable. |
| 2.4 GHz Wi-Fi with internet | The ESP32 cannot join 5 GHz-only networks. |

### Software to install

You install three things by hand. Everything else is fetched automatically.

| What | Why | How to get it |
| --- | --- | --- |
| **PlatformIO** | Compiles the code and uploads it to the board | Either install [VS Code](https://code.visualstudio.com) and add the "PlatformIO IDE" extension, or install the command-line tool with `pip install platformio` (needs Python 3; on a Mac, `brew install platformio` also works). The commands below work in both; in VS Code use the PlatformIO terminal. |
| **Git** | Downloads this repository and tracks your edits | [git-scm.com](https://git-scm.com), or skip it and use GitHub's "Download ZIP" button. |
| **CH340 USB driver** | Lets the computer talk to the board's USB chip | Already built into macOS 10.14 and later and into Linux. Windows 10 and 11 usually install it on their own; if no COM port shows up, install the CH341SER driver from the chip maker, WCH. |

Optional, only for the [desktop preview](#preview-on-your-computer):

| What | How to get it |
| --- | --- |
| A C++ compiler | macOS: `xcode-select --install`. Linux: `sudo apt install build-essential`. |
| SDL2 | macOS: `brew install sdl2`. Linux: `sudo apt install libsdl2-dev`. |

The preview is set up for macOS and Linux. On Windows, run it inside WSL.

### What PlatformIO downloads for you

Nothing to do here. This is what arrives the first time you build, a few hundred megabytes in
all, pinned to the versions this code was tested with (see `platformio.ini`).

| Package | Version | Used for |
| --- | --- | --- |
| Espressif 32 platform (Arduino core for ESP32 2.0.17, compiler, upload tool) | 6.13.0 | Everything that runs on the board |
| [LovyanGFX](https://github.com/lovyan03/LovyanGFX) | 1.3.1 | Drawing, fonts, the screen and touch drivers, QR code |
| [ArduinoJson](https://arduinojson.org) | 7.4.3 | Reading the forecast services' replies |
| [WiFiManager](https://github.com/tzapu/WiFiManager) | 2.0.17 | The Wi-Fi setup page the display serves to your phone |

The rest (Wi-Fi, web server, HTTPS, software update, saved settings) comes with the Arduino
core.

## Set it up

### 1. Get the code

```bash
git clone https://github.com/kaity02/surf-display.git
```

```bash
cd surf-display
```

### 2. Choose an update password

Updates over Wi-Fi are password-protected. The password is yours to pick and stays on your
computer; the file that holds it is left out of git on purpose.

```bash
cp secrets.example.ini secrets.ini
```

(On Windows: `copy secrets.example.ini secrets.ini`.) Open `secrets.ini` and replace
`change-me-to-something-long`.

### 3. Build

```bash
pio run -e cyd
```

The first build takes a few minutes while PlatformIO downloads the compiler and libraries.
Later builds take seconds.

### 4. Upload over USB

Plug the board in, then:

```bash
pio run -e cyd -t upload
```

It takes about 90 seconds. If it stalls at `Connecting....`, hold the BOOT button on the back
of the board until the upload starts.

### 5. Put the display on your Wi-Fi

The display shows a setup screen:

<img src="docs/setup.png" width="320" alt="Wi-Fi setup screen with network name, password and QR code">

1. On your phone, scan the QR code, or join the Wi-Fi network `SurfDisplay-Setup` with the
   password printed on the screen. (The password in the picture is an example; yours is random
   and unique to your board.)
2. A setup page opens. If it does not, browse to `192.168.4.1`.
3. Tap **Configure WiFi**, choose your network and type its password.

The display says "Connected" and switches to the dashboard within about 20 seconds.

### 6. From now on, upload over Wi-Fi

```bash
pio run -e wifi -t upload
```

About 20 seconds, no cable. The display checks the new software's checksum before switching to
it, and keeps the old version if the upload is cut off.

### If your display already runs this software

A display that was set up by someone else keeps working with no computer at all. Two things to
know:

- **To move it to your Wi-Fi**, hold the BOOT button on the back for 5 seconds. It forgets the
  old network and shows the setup screen.
- **Your first upload has to go over USB.** The display only accepts Wi-Fi updates that carry
  the password it was built with, and that password is not in this repository. Uploading once
  over USB (step 4) installs your own password from `secrets.ini`; Wi-Fi uploads work from then
  on. Alternatively, ask the previous owner for their `secrets.ini`.

## Using the display

| Do this | To get |
| --- | --- |
| Tap the screen | Next page: Now, 3-day forecast, Tide & light. Other pages go back to Now after a minute. |
| Hold a finger on the screen for 1.5 seconds | The picture turned upside down, for when the cable should come out the other side. It remembers. |
| Hold the BOOT button on the back for 5 seconds | Wi-Fi forgotten, back to the setup screen |
| Open `http://surfdisplay.local` on the same Wi-Fi | A live copy of the screen, status, and the software update page |

It refreshes every 15 minutes and dims itself between 10 PM and 5 AM.

## Making changes

### The loop

1. Edit a file.
2. Look at the result on your computer: `pio run -e sim && tools/preview.sh`
3. Send it to the display: `pio run -e wifi -t upload`

### Where things live

| File | What it holds | Edit it to |
| --- | --- | --- |
| `include/config.h` | The settings meant to be changed | Change beach, refresh rate, brightness, names |
| `src/model.h`, `src/model.cpp` | The data structures, the surf maths, and all the wording | Tune the rating, the surf-height estimate, wetsuit advice, the words used |
| `src/parse.h`, `src/parse.cpp` | The forecast requests and reading the replies | Ask the forecast for more values |
| `src/ui.h`, `src/ui.cpp` | Everything that is drawn | Change colours, layout, tiles, the ocean animation, add a page |
| `src/main.cpp` | Wi-Fi, downloads, the web page, updates, touch, timing | Change behaviour: gestures, timeouts, web endpoints |
| `include/board.h` | Which pins the screen and touch panel are on | Support a different board, or fix wrong colours |
| `sim/sim_main.cpp` | The desktop preview and its test scenarios | Add a scenario to preview |
| `tools/preview.sh` | Fetches live data and runs the preview | |
| `platformio.ini` | Build settings and library versions | Add a library |

### Settings

All in `include/config.h`.

| Setting | Default | Meaning |
| --- | --- | --- |
| `SPOT_NAME` | `"Redondo"` | The big script title on the main page. Keep it to about 10 letters. |
| `SPOT_REGION` | `"Redondo Beach, CA"` | Shown in page headers and at start-up |
| `SPOT_LAT`, `SPOT_LON` | `33.84`, `-118.40` | A point in the water just off the beach |
| `BEACH_FACING_DEG` | `250` | Compass bearing you face standing on the sand looking straight out to sea. Decides what counts as onshore and offshore wind and how much of a swell reaches the beach. |
| `NOAA_TIDE_STATION` | `"9410738"` | NOAA tide station ID |
| `REFRESH_MINUTES` | `15` | How often to fetch new data |
| `DAY_BRIGHTNESS`, `NIGHT_BRIGHTNESS` | `255`, `70` | Backlight, 0 to 255 |
| `NIGHT_DIM_START`, `NIGHT_DIM_END` | `22`, `5` | Hours (24-hour clock) between which the night brightness is used |
| `PAGE_TIMEOUT_SECONDS` | `60` | Seconds before returning to the main page. `0` stays put. |
| `SETUP_AP_NAME` | `"SurfDisplay-Setup"` | Name of the Wi-Fi network the display creates for setup |
| `HOSTNAME` | `"surfdisplay"` | The display answers at `http://<HOSTNAME>.local`. If you change it, change `host` in `secrets.ini` to match. |

### Moving it to another beach

1. Set `SPOT_NAME` and `SPOT_REGION`.
2. Set `SPOT_LAT` and `SPOT_LON` to a point in the sea just off the beach. A point on land can
   pick up the wrong forecast cell.
3. Set `BEACH_FACING_DEG`. Open a map, stand on the beach, and read the bearing straight out to
   sea: 270 faces due west, 180 due south.
4. Set `NOAA_TIDE_STATION`. Find the nearest station at
   [tidesandcurrents.noaa.gov](https://tidesandcurrents.noaa.gov/tide_predictions.html) and
   copy its 7-digit ID. NOAA covers United States coasts only. Elsewhere the tide tile shows
   `--`, the tide page says "No tide data yet", the rating leaves tide out, and everything else
   works.
5. The time zone needs no setting. It comes from the forecast for that position, daylight
   saving included.
6. The pier in the ocean scene is Redondo's. It is drawn in `drawScene()` in `src/ui.cpp`,
   under the comment that mentions the pier, if your beach should not have one.

### Common edits

| To change | Look at |
| --- | --- |
| Colours of the whole theme | The `theme` block at the top of `src/ui.cpp` (`BG`, `CARD`, `TXT`, `TEAL`, `SAND`...) |
| Rating colours, wind colours | `ratingCol()` and `windCol()` in `src/ui.cpp` |
| How strict the rating is | `scoreOf()` and `ratingOf()` in `src/model.cpp` |
| How surf height is estimated | `breakerFt()` and `deriveHour()` in `src/model.cpp` |
| What counts as onshore, cross-shore, offshore, glassy | `classifyWind()` in `src/model.cpp` |
| Wording: "waist to chest", "blown out", wetsuit advice, weather words | `sizeWords()`, `surfaceWord()`, `wetsuitFor()`, `weatherWord()` in `src/model.cpp` |
| The six tiles on the main page | `drawNowPanels()` in `src/ui.cpp` |
| The forecast page | `drawForecast()` in `src/ui.cpp` |
| The tide page | `drawTidePage()` in `src/ui.cpp` |
| The ocean animation: sky colours, waves, pier, surfer, clouds, rain | `drawScene()` and `palAt()` in `src/ui.cpp` |
| Frame rate of the animation | `FRAME_MS` in `src/main.cpp` |
| Tap and hold behaviour | `pollTouch()` in `src/main.cpp` |

**Showing a new value from the forecast** takes four small steps:

1. Add the variable's name to the request in `marinePath()` or `weatherPath()` in
   `src/parse.cpp`. The names are listed in the [Open-Meteo docs](https://open-meteo.com/en/docs).
2. Add a field for it to `Hour` or `SurfData` in `src/model.h`.
3. Read it in `parseMarine()` or `parseWeather()`, next to the existing ones.
4. Draw it in `src/ui.cpp`.

**Adding a page:** add a name to `enum Page` in `src/ui.h` (before `PAGE_COUNT`), write a
`drawYourPage(Pen& p, const SurfData& d, time_t now)` function in `src/ui.cpp`, and call it
from `uiPaintRows()`. The page dots and tap-to-advance pick it up by themselves.

### Preview on your computer

```bash
pio run -e sim && tools/preview.sh
```

This fetches the live forecast for your spot and writes 15 pictures to `preview/`: the three
pages as they would look right now, the main page at dawn, morning, midday, sunset and dusk,
made-up big, stormy and flat days, and the setup and message screens. It uses the very same
`model.cpp`, `parse.cpp` and `ui.cpp` as the display, so what you see is what the display will
draw. It is the quickest way to check an edit, and the safest: a mistake costs nothing.

To try a situation of your own, copy one of the scenario blocks in `sim/sim_main.cpp`.

## Things to know before you edit

**Colours must be typed as `Col`.** Write `const Col RED = 0xFF0000u;` and pass that. The
drawing library reads a plain `int` as a different colour format (16-bit), so an untyped
`0xFF0000` comes out as the wrong colour with no warning.

**The screen is drawn in strips.** The ESP32 has no room to hold a whole 320x240 picture in
memory, so each screen is drawn into one 320x104 strip that is pushed to the display a slice at
a time. Page code never notices: it draws through a `Pen`, in full-screen coordinates, and the
pen shifts everything into the current strip. Two consequences. Draw only with the `Pen`
(`p.text`, `p.rect`, `p.rrect`, `p.disc`, `p.hline`...), never straight to the display. And
your drawing function runs once per strip, so it must draw the same thing every time: no
counters or random numbers that change between calls.

**The ocean has a time budget.** `drawScene()` runs 25 times a second and takes about 28 ms on
the board, out of the 40 ms each frame has. Anything slow added there lowers the frame rate.
The lower part of the main page and the other two pages are redrawn only when something
changes (once a minute, or when new data arrives), so they can afford more.

**Fonts are plain ASCII.** No degree sign, no accents; `degSmall()` and `degBig()` draw the
degree sign by hand. The fonts in use are `DejaVu9`, `DejaVu12`, `FreeSansBold9pt7b`,
`FreeSansBold12pt7b`, `FreeSansBold24pt7b` and `Yellowtail_32`. Any font in LovyanGFX's
`lgfx::fonts` works, and each new one makes the software a little bigger.

**Space is tight.** A tile is about 100 pixels wide. `p.width(text, font)` tells you how wide
a piece of text will be before you draw it. Check long words in the preview.

**Keep `model.cpp`, `parse.cpp` and `ui.cpp` free of ESP32-only code.** They are also compiled
for your computer by the preview. `Serial`, `millis()`, `WiFi` and other Arduino things belong
in `main.cpp`.

**Everything is in feet, mph and Fahrenheit.** The forecast is requested in those units, and
the rating thresholds and words are written in feet. Going metric means changing the request
in `parse.cpp`, the labels in `ui.cpp` and the thresholds in `model.cpp`.

**Downloads happen in the background.** A separate task fetches the forecast into `incoming`;
the main loop copies it into `data` when it is complete. Drawing code only ever reads `data`.
Do not draw, or touch `data`, from the download task.

**Memory.** About 120 KB is free while running, dropping to about 65 KB for a few seconds
during the secure connection to NOAA. Avoid large buffers and anything that grows without
limit.

**Size.** The software is about 1.35 MB and the slot holds 1.9 MB. The flash is split into two
slots so that a Wi-Fi update can be received while the old version is still running.

**A Wi-Fi update needs the old version to be alive.** A corrupted upload is rejected and
harmless. But software that uploads fine and then crashes as it starts cannot receive the next
Wi-Fi update, and has to be replaced over USB. Preview first, and keep the cable.

**Time.** The clock comes from the internet (NTP) and the offset from UTC comes with the
forecast. Use `localTm()` and the `fmt...()` helpers in `model.cpp` rather than the C library's
local-time functions, which do not know the time zone here.

**The setup password and screen direction are stored on the board**, not in the code, and
survive updates.

## Checking on the display

With the display on your Wi-Fi, these addresses work from any browser on the same network:

| Address | Gives you |
| --- | --- |
| `http://surfdisplay.local/` | A page with a live copy of the screen and buttons for next page and refresh |
| `/status` | Everything it knows, as JSON: frame rate, memory, Wi-Fi signal, when it last fetched and whether each service answered, the current surf call |
| `/screen.bmp` | A screenshot. Add `?page=0`, `1` or `2` to switch page first. |
| `/panel.bmp` | The picture read back out of the LCD chip itself, for checking wiring |
| `/next`, `/refresh` | Next page; fetch the forecast now |
| `/update` | Software update by file upload. User name `surf`, password from `secrets.ini`. |

Over USB, `pio device monitor` shows its log (opening it restarts the display). Typing a key
there does this:

| Key | Does |
| --- | --- |
| `i` | Prints status |
| `p` | Next page |
| `f` | Fetches the forecast now |
| `r` | Turns the picture upside down |
| `d` | Loads made-up conditions, for trying the screen with no network |

## Troubleshooting

| Problem | Try |
| --- | --- |
| Build stops with `No section: 'ota'` | `secrets.ini` is missing. Copy `secrets.example.ini` to `secrets.ini`. |
| USB upload stalls at `Connecting....` | Hold the BOOT button on the back until it starts. |
| The computer shows no serial port | Use a different USB cable (many only charge), then check the CH340 driver. |
| USB upload fails partway | Plug straight into the computer, not through a hub. The speed is already set low for reliability. |
| Wi-Fi upload says `401` | The display was built with a different password than the one in your `secrets.ini`. Upload once over USB. |
| Wi-Fi upload cannot find `surfdisplay.local` | Put the display's IP address (your router lists it) as `host` in `secrets.ini`. |
| White background, or colours like a photo negative | Set `cfg.invert = true` in `include/board.h`. |
| Red and blue swapped (orange where turquoise should be) | Set `cfg.rgb_order = true` in `include/board.h`. |
| Picture is upside down | Hold a finger on the screen for 1.5 seconds. |
| "No forecast yet" | The Wi-Fi has no internet access right now. It retries every minute. |
| Stuck on "Joining your Wi-Fi", then the setup screen | The saved network was not found. It retries every 3 minutes; to choose another network, use the setup screen. |
| The rating seems too generous or too harsh for your beach | Adjust `scoreOf()` in `src/model.cpp`, and check `BEACH_FACING_DEG`. |

## How the surf call is worked out

**Surf height.** Forecasts give wave height in open water. A long-period swell stands up much
taller when it reaches a sandbar than a short-period one of the same open-water height, so the
display estimates the breaking wave from height and period together (Komar and Gaughan's
formula), reduces it when the swell arrives at an angle to the beach, and shows 60% to 90% of
that as the range of wave faces you would actually ride.

**Wind.** Compared with the way the beach faces: blowing from the land is offshore (clean),
from the sea is onshore (bumpy), and under 4 mph is glassy whatever the direction.

**Rating.** A score out of 100: up to 40 for size, 20 for swell period, 30 for wind and 10 for
tide. Then two ceilings: strong onshore wind caps the score however good the swell is, and
small surf caps it however clean it is. Under 40 is POOR, under 60 FAIR, under 80 GOOD, and 80
or more is EPIC, which also needs waves of 6 ft or more. Under 1 ft is FLAT.

**Tide.** NOAA publishes the times and heights of highs and lows; the height in between is
drawn as a smooth curve through them.

These are estimates from a forecast model, tuned for a typical beach break. They are a guide to
whether it is worth a look, not a safety report. Check the water yourself before paddling out.

## Data sources and credits

| Data | Source |
| --- | --- |
| Waves, swell, water temperature | [Open-Meteo](https://open-meteo.com) marine forecast |
| Wind, air temperature, weather, sun, UV | [Open-Meteo](https://open-meteo.com) weather forecast |
| Tides | [NOAA CO-OPS](https://tidesandcurrents.noaa.gov) tide predictions |

Neither needs an account or a key. Open-Meteo is free for non-commercial use and asks for
attribution; its data is licensed CC BY 4.0. The display sends it about 200 requests a day.

Built with [PlatformIO](https://platformio.org), the Arduino core for ESP32,
[LovyanGFX](https://github.com/lovyan03/LovyanGFX), [ArduinoJson](https://arduinojson.org) and
[WiFiManager](https://github.com/tzapu/WiFiManager).
