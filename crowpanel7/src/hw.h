#pragma once
// CrowPanel Advance 7" V1.3+: RGB panel, GT911 touch, and an STC8 helper MCU
// that owns the backlight and buzzer. Pins from Elecrow's factory source.
#include <Arduino.h>
#include <Wire.h>
#include <driver/i2c.h>
#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include <lgfx/v1/platforms/esp32s3/Panel_RGB.hpp>
#include <lgfx/v1/platforms/esp32s3/Bus_RGB.hpp>

class Panel : public lgfx::LGFX_Device {
    lgfx::Bus_RGB     bus;
    lgfx::Panel_RGB   panel;
    lgfx::Touch_GT911 touch;
public:
    Panel() {
        { auto c = panel.config();
          c.memory_width = c.panel_width = 800;
          c.memory_height = c.panel_height = 480;
          panel.config(c); }
        { auto c = panel.config_detail(); c.use_psram = 1; panel.config_detail(c); }
        { auto c = bus.config();
          c.panel = &panel;
          const int pins[16] = {21, 47, 48, 45, 38,  9, 10, 11, 12, 13, 14,  7, 17, 18, 3, 46};
          for (int i = 0; i < 16; i++) c.pin_data[i] = pins[i];
          c.pin_henable = 42; c.pin_vsync = 41; c.pin_hsync = 40; c.pin_pclk = 39;
          c.freq_write = 12000000;   // 240 MHz / 20: an exact divider, so the clock has no jitter
          c.hsync_polarity = 0; c.hsync_front_porch = 8; c.hsync_pulse_width = 4; c.hsync_back_porch = 8;
          c.vsync_polarity = 0; c.vsync_front_porch = 8; c.vsync_pulse_width = 4; c.vsync_back_porch = 8;
          c.pclk_idle_high = 1;
          bus.config(c); panel.setBus(&bus); }
        { auto c = touch.config();
          c.x_min = 0; c.x_max = 799; c.y_min = 0; c.y_max = 479;
          c.pin_int = -1; c.pin_rst = -1; c.i2c_port = I2C_NUM_0; c.i2c_addr = 0x5D;
          c.pin_sda = 15; c.pin_scl = 16; c.freq = 400000;
          touch.config(c); panel.setTouch(&touch); }
        setPanel(&panel);
    }
};

inline void stc(uint8_t cmd) {   // 0 (brightest) .. 245 (off), 246 buzzer on, 247 off
    lgfx::i2c::transactionWrite(I2C_NUM_0, 0x30, &cmd, 1, 400000);
}

inline void hwBegin(Panel& lcd) {
    pinMode(1, OUTPUT); digitalWrite(1, LOW); delay(120); pinMode(1, INPUT);   // wake the GT911
    delay(100);
    lcd.init();
    stc(247);
}
