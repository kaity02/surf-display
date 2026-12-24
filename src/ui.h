// Everything that gets drawn. Uses only LovyanGFX drawing calls, so the same
// code paints the real screen and the desktop preview.
//
// The ESP32 has no room for a full 320x240 frame buffer, so every screen is
// painted through one 320x104 off-screen strip ("band") that is pushed to
// the display a slice at a time. That keeps updates flicker-free.
#pragma once
#include <LovyanGFX.hpp>

#include "model.h"

static const int SCREEN_W = 320;
static const int SCREEN_H = 240;
static const int BAND_H = 104;      // height of the strip, and of the ocean scene

enum Page : uint8_t { PAGE_NOW, PAGE_FORECAST, PAGE_TIDE, PAGE_COUNT };

// When set, called with each band right after it is drawn (rows y..y+rows of
// the screen). Used to stream a screenshot while repainting.
extern void (*uiBandHook)(lgfx::LGFX_Sprite& band, int y, int rows);

// The animated ocean at the top of the NOW page. ms drives the animation.
void uiPaintScene(lgfx::LGFX_Sprite& band, lgfx::LovyanGFX& out, const SurfData& d, time_t now, uint32_t ms);

// Rows y0..y1 of a page. For PAGE_NOW only rows 104..240 exist here; the
// scene above them comes from uiPaintScene.
void uiPaintRows(lgfx::LGFX_Sprite& band, lgfx::LovyanGFX& out, Page page, int y0, int y1,
                 const SurfData& d, time_t now);

// First-time Wi-Fi setup instructions, with a QR code for joining apName.
void uiPaintSetup(lgfx::LGFX_Sprite& band, lgfx::LovyanGFX& out, const char* apName, const char* apPassword);

// A plain status screen: title plus up to two lines.
void uiPaintMessage(lgfx::LGFX_Sprite& band, lgfx::LovyanGFX& out, const char* title, const char* line1,
                    const char* line2);
