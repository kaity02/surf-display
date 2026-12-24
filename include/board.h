// Hardware wiring for the ELEGOO ESP32 2.8" touch display
// (ILI9341 240x320 LCD + XPT2046 resistive touch). It uses the same pinout
// as the "Cheap Yellow Display", ESP32-2432S028R.
#pragma once
#include <LovyanGFX.hpp>

#define PIN_LED_R   4     // RGB LED on the back, on when LOW
#define PIN_LED_G   16
#define PIN_LED_B   17
#define PIN_BOOT    0     // BOOT button on the back

class LGFX : public lgfx::LGFX_Device {
  lgfx::Panel_ILI9341 _panel;
  lgfx::Panel_ST7789 _panelAlt;   // some batches of this board ship with this chip instead
  lgfx::Bus_SPI _bus;
  lgfx::Light_PWM _light;
  lgfx::Touch_XPT2046 _touch;

 public:
  LGFX() {
    {
      auto cfg = _bus.config();
      cfg.spi_host = HSPI_HOST;
      cfg.spi_mode = 0;
      cfg.freq_write = 40000000;
      cfg.freq_read = 16000000;
      cfg.spi_3wire = false;
      cfg.use_lock = true;
      cfg.pin_sclk = 14;
      cfg.pin_mosi = 13;
      cfg.pin_miso = 12;
      cfg.pin_dc = 2;
      _bus.config(cfg);
      _panel.setBus(&_bus);
      _panelAlt.setBus(&_bus);
    }
    {
      auto cfg = _panel.config();
      cfg.pin_cs = 15;
      cfg.pin_rst = -1;
      cfg.pin_busy = -1;
      cfg.panel_width = 240;
      cfg.panel_height = 320;
      cfg.offset_rotation = 2;
      cfg.readable = true;
      cfg.invert = false;       // set true if colours look like a photo negative
      cfg.rgb_order = false;    // set true if red and blue are swapped
      cfg.dlen_16bit = false;
      cfg.bus_shared = false;
      _panel.config(cfg);
    }
    {
      auto cfg = _panelAlt.config();
      cfg.pin_cs = 15;
      cfg.pin_rst = -1;
      cfg.pin_busy = -1;
      cfg.panel_width = 240;
      cfg.panel_height = 320;
      cfg.readable = true;
      cfg.bus_shared = false;
      _panelAlt.config(cfg);
    }
    {
      auto cfg = _light.config();
      cfg.pin_bl = 21;
      cfg.invert = false;
      cfg.freq = 12000;
      cfg.pwm_channel = 7;
      _light.config(cfg);
      _panel.setLight(&_light);
      _panelAlt.setLight(&_light);
    }
    {
      // The touch chip sits on its own pins, driven by software SPI.
      auto cfg = _touch.config();
      cfg.x_min = 300;
      cfg.x_max = 3900;
      cfg.y_min = 3700;
      cfg.y_max = 200;
      cfg.pin_int = -1;
      cfg.bus_shared = false;
      cfg.spi_host = -1;
      cfg.pin_sclk = 25;
      cfg.pin_mosi = 32;
      cfg.pin_miso = 39;
      cfg.pin_cs = 33;
      _touch.config(cfg);
      _panel.setTouch(&_touch);
      _panelAlt.setTouch(&_touch);
    }
    setPanel(&_panel);
  }

  uint32_t idRddid = 0;     // reply to "read display ID" (0x04)
  uint32_t idChip = 0;      // reply to "read ID4" (0xD3); an ILI9341 answers 00 93 41
  bool altPanel = false;

  // Starts the display, picking the driver chip by asking the panel what it is.
  bool begin() {
    bool ok = init();
    idRddid = _panel.readCommand(0x04, 0, 4);
    idChip = _panel.readCommand(0xD3, 0, 4);
    if ((idRddid & 0xFF) == 0x85) {
      altPanel = true;
      setPanel(&_panelAlt);
      ok = init();
    }
    return ok;
  }
};
