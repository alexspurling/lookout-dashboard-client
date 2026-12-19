#pragma once

#include <Arduino.h>
#include <SPI.h>
#include <Adafruit_GFX.h>

// 4-level grayscale driver for the reTerminal E1001 (GDEY075T7, UC8179).
class EPaperGray4 {
public:
  static const uint16_t WIDTH = 800;
  static const uint16_t HEIGHT = 480;

  enum Gray : uint8_t {
    BLACK = 0,
    DARK_GRAY = 1,
    LIGHT_GRAY = 2,
    WHITE = 3,
  };

  // Sets up SPI and the UC8179 gray-mode LUTs. Returns false if the framebuffer
  // (2bpp, 96 KB) could not be allocated.
  bool begin();

  void setPixel(uint16_t x, uint16_t y, uint8_t gray);
  void fill(uint8_t gray);

  // Uploads the framebuffer as two bit-planes and refreshes the panel.
  void render();

  // Partial refresh of a rectangular area using the UC8179 partial window
  // feature, uploading the current framebuffer contents for that region.
  // Requires begin() to have been called; leaves the panel initialized for a
  // subsequent full render().
  void renderPartialRect(uint16_t x, uint16_t y, uint16_t w, uint16_t h);

  // Powers the panel off and enters deep sleep.
  void sleep();

private:
  static const uint32_t BUFFER_SIZE = WIDTH * HEIGHT / 4; // 2bpp

  uint8_t* _buf = nullptr;

  void checkBusy();
  void writeCommand(uint8_t cmd);
  void writeData(uint8_t data);
  void writeLUT(uint8_t cmd, const uint8_t* lut, uint16_t len);
  void initGrayMode();
  void uploadFrame();
  void refresh();
};

// Adafruit_GFX drawing surface backed by an EPaperGray4 framebuffer
// (color 0 = black, any nonzero color = white).
class EPaperTextCanvas : public Adafruit_GFX {
public:
  explicit EPaperTextCanvas(EPaperGray4& display)
      : Adafruit_GFX(EPaperGray4::WIDTH, EPaperGray4::HEIGHT), _display(display) {}

  void drawPixel(int16_t x, int16_t y, uint16_t color) override {
    if (x < 0 || x >= width() || y < 0 || y >= height()) return;
    _display.setPixel(x, y, color ? EPaperGray4::WHITE : EPaperGray4::BLACK);
  }

private:
  EPaperGray4& _display;
};
