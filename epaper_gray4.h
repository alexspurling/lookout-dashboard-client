#pragma once

#include <Arduino.h>
#include <SPI.h>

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
