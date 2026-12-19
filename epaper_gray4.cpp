// 4-level grayscale rendering for reTerminal E1001 (GDEY075T7, UC8179).
// Based on Seeed_GxEPD2/examples/GxEPD2_reTerminal_E1001_Gray4
// https://wiki.seeedstudio.com/reterminal_e10xx_with_arduino/
//
// Gray levels: 0=Black, 1=DarkGray, 2=LightGray, 3=White
// The UC8179 gets two bit-planes (DTM1 0x10 = low bit, DTM2 0x13 = high bit)
// driven with custom VCOM/WW/KW/WK/KK LUTs.

#include "epaper_gray4.h"

// ===== Pin mapping (E1001) =====
#define EPD_SCK_PIN   7
#define EPD_MOSI_PIN  9
#define EPD_CS_PIN    10
#define EPD_DC_PIN    11
#define EPD_RES_PIN   12
#define EPD_BUSY_PIN  13

static SPIClass hspi(HSPI);
static SPISettings spiSet(2000000, MSBFIRST, SPI_MODE0);

// UC8179 gray LUT tables (verbatim from Seeed_GFX UC8179_Defines.h)
// Each LUT is 7 phases x 6 bytes = 42 bytes.
static const uint8_t LUT_VCOM_GRAY[] = {
  0x00,0x00,0x06,0x08,0x07,0x01,
  0x00,0x06,0x0A,0x0B,0x0A,0x01,
  0x00,0x03,0x03,0x00,0x00,0x03,
  0x00,0x05,0x09,0x06,0x06,0x01,
  0x00,0x02,0x02,0x0A,0x0A,0x01,
  0x00,0x0A,0x11,0x06,0x07,0x01,
  0x00,0x02,0x01,0x02,0x01,0x01,
};

static const uint8_t LUT_WW_GRAY[] = {
  0x15,0x00,0x06,0x08,0x07,0x01,
  0x54,0x06,0x0A,0x0B,0x0A,0x01,
  0x90,0x03,0x03,0x00,0x00,0x03,
  0x2A,0x05,0x09,0x06,0x06,0x01,
  0xAA,0x02,0x02,0x0A,0x0A,0x01,
  0x00,0x0A,0x11,0x06,0x07,0x01,
  0x28,0x02,0x01,0x02,0x01,0x01,
};

static const uint8_t LUT_KW_GRAY[] = {
  0x2A,0x00,0x06,0x08,0x07,0x01,
  0x59,0x06,0x0A,0x0B,0x0A,0x01,
  0x90,0x03,0x03,0x00,0x00,0x03,
  0x5A,0x05,0x09,0x06,0x06,0x01,
  0xA8,0x02,0x02,0x0A,0x0A,0x01,
  0x45,0x0A,0x11,0x06,0x07,0x01,
  0xA8,0x02,0x01,0x02,0x01,0x01,
};

static const uint8_t LUT_WK_GRAY[] = {
  0x16,0x00,0x06,0x08,0x07,0x01,
  0xA0,0x06,0x0A,0x0B,0x0A,0x01,
  0x90,0x03,0x03,0x00,0x00,0x03,
  0x99,0x05,0x09,0x06,0x06,0x01,
  0xA0,0x02,0x02,0x0A,0x0A,0x01,
  0x40,0x0A,0x11,0x06,0x07,0x01,
  0x20,0x02,0x01,0x02,0x01,0x01,
};

static const uint8_t LUT_KK_GRAY[] = {
  0x26,0x00,0x06,0x08,0x07,0x01,
  0x6A,0x06,0x0A,0x0B,0x0A,0x01,
  0x90,0x03,0x03,0x00,0x00,0x03,
  0x65,0x05,0x09,0x06,0x06,0x01,
  0x50,0x02,0x02,0x0A,0x0A,0x01,
  0x10,0x0A,0x11,0x06,0x07,0x01,
  0x10,0x02,0x01,0x02,0x01,0x01,
};

static const uint8_t CMD_USER_GRAY[] = {
  0x17, 0x3F, 0x3F, 0x07, 0x06, 0x12,
};

// ============================================================
// UC8179 SPI helpers
// ============================================================
void EPaperGray4::checkBusy()
{
  delay(10);
  while (!digitalRead(EPD_BUSY_PIN)) delay(10);
}

void EPaperGray4::writeCommand(uint8_t cmd)
{
  hspi.beginTransaction(spiSet);
  digitalWrite(EPD_DC_PIN, LOW);
  digitalWrite(EPD_CS_PIN, LOW);
  hspi.transfer(cmd);
  digitalWrite(EPD_CS_PIN, HIGH);
  digitalWrite(EPD_DC_PIN, HIGH);
  hspi.endTransaction();
}

void EPaperGray4::writeData(uint8_t data)
{
  hspi.beginTransaction(spiSet);
  digitalWrite(EPD_CS_PIN, LOW);
  hspi.transfer(data);
  digitalWrite(EPD_CS_PIN, HIGH);
  hspi.endTransaction();
}

void EPaperGray4::writeLUT(uint8_t cmd, const uint8_t* lut, uint16_t len)
{
  writeCommand(cmd);
  for (uint16_t i = 0; i < len; i++) writeData(lut[i]);
}

// ============================================================
// Public API
// ============================================================
bool EPaperGray4::begin()
{
  pinMode(EPD_CS_PIN, OUTPUT);  digitalWrite(EPD_CS_PIN, HIGH);
  pinMode(EPD_DC_PIN, OUTPUT);  digitalWrite(EPD_DC_PIN, HIGH);
  pinMode(EPD_RES_PIN, OUTPUT); digitalWrite(EPD_RES_PIN, HIGH);
  pinMode(EPD_BUSY_PIN, INPUT);

  hspi.begin(EPD_SCK_PIN, -1, EPD_MOSI_PIN, -1);

  _buf = (uint8_t*)malloc(BUFFER_SIZE);
  if (!_buf) return false;
  memset(_buf, 0xFF, BUFFER_SIZE); // white

  initGrayMode();
  return true;
}

void EPaperGray4::setPixel(uint16_t x, uint16_t y, uint8_t gray)
{
  if (!_buf || x >= WIDTH || y >= HEIGHT) return;
  uint32_t idx = uint32_t(y) * (WIDTH / 4) + x / 4;
  uint8_t shift = (3 - (x & 3)) * 2;
  _buf[idx] = (_buf[idx] & ~(0x03 << shift)) | ((gray & 0x03) << shift);
}

void EPaperGray4::fill(uint8_t gray)
{
  if (!_buf) return;
  uint8_t g = gray & 0x03;
  memset(_buf, (g << 6) | (g << 4) | (g << 2) | g, BUFFER_SIZE);
}

void EPaperGray4::render()
{
  if (!_buf) return;
  uploadFrame();
  refresh();
}

void EPaperGray4::renderPartialRect(uint16_t x, uint16_t y, uint16_t w, uint16_t h)
{
  if (!_buf) return;
  if (x >= WIDTH || y >= HEIGHT || w == 0 || h == 0) return;

  // Align the partial window to byte boundaries and clip to the panel.
  uint16_t x0 = x & ~0x0007;
  uint16_t xe = (x + w - 1) | 0x0007;
  uint16_t ye = y + h - 1;
  if (xe >= WIDTH) xe = WIDTH - 1;
  if (ye >= HEIGHT) ye = HEIGHT - 1;

  // Partial mode window setup (UC8179). Keep the CDI value from
  // initGrayMode (0x10 0x07); 0xA9 flips the drive polarity.
  writeCommand(0x91); // partial in
  writeCommand(0x90); // partial window
  writeData(x0 >> 8); writeData(x0 & 0xFF);
  writeData(xe >> 8); writeData(xe & 0xFF);
  writeData(y >> 8);  writeData(y & 0xFF);
  writeData(ye >> 8); writeData(ye & 0xFF);
  writeData(0x01);

  // Upload the two gray bit-planes for the window from the framebuffer.
  const uint32_t bytesPerRow = WIDTH / 4;
  for (uint8_t plane = 0; plane < 2; plane++) {
    writeCommand(plane == 0 ? 0x10 : 0x13);
    hspi.beginTransaction(spiSet);
    digitalWrite(EPD_CS_PIN, LOW);
    for (uint16_t row = y; row <= ye; row++) {
      const uint8_t* rp = _buf + uint32_t(row) * bytesPerRow;
      for (uint16_t col8 = x0 / 8; col8 <= xe / 8; col8++) {
        uint8_t out = 0;
        for (uint8_t bit = 0; bit < 8; bit++) {
          uint16_t px = col8 * 8 + bit;
          uint32_t idx = px / 4;
          uint8_t shift = (3 - (px & 3)) * 2;
          uint8_t gray = 3 - ((rp[idx] >> shift) & 0x03); // INVERT
          if (gray & (1 << plane)) out |= (0x80 >> bit);
        }
        hspi.transfer(out);
      }
    }
    digitalWrite(EPD_CS_PIN, HIGH);
    hspi.endTransaction();
  }

  writeCommand(0x12); // display refresh
  delay(100);
  checkBusy();
  writeCommand(0x92); // partial out
}

void EPaperGray4::sleep()
{
  writeCommand(0x02); // Power OFF
  checkBusy();
  writeCommand(0x07); // Deep sleep
  writeData(0xA5);
}

// ============================================================
// UC8179 gray mode initialization
// ============================================================
void EPaperGray4::initGrayMode()
{
  // Hardware reset
  digitalWrite(EPD_RES_PIN, LOW); delay(10);
  digitalWrite(EPD_RES_PIN, HIGH); delay(10);
  checkBusy();

  // Power setting (0x01)
  writeCommand(0x01);
  writeData(0x07);
  writeData(CMD_USER_GRAY[0]);
  writeData(CMD_USER_GRAY[1]);
  writeData(CMD_USER_GRAY[2]);
  writeData(CMD_USER_GRAY[3]);

  // PLL (0x30)
  writeCommand(0x30);
  writeData(CMD_USER_GRAY[4]);

  // VCOM DC (0x82)
  writeCommand(0x82);
  writeData(CMD_USER_GRAY[5]);

  // Booster (0x06)
  writeCommand(0x06);
  writeData(0x27);
  writeData(0x27);
  writeData(0x28);
  writeData(0x17);

  // Power ON (0x04)
  writeCommand(0x04);
  delay(100);
  checkBusy();

  // Panel Setting (0x00)
  writeCommand(0x00);
  writeData(0x3F);

  // Power saving (0xE3)
  writeCommand(0xE3);
  writeData(0x88);

  // VCOM and Data interval (0x50)
  writeCommand(0x50);
  writeData(0x10);
  writeData(0x07);

  // PLL setting (0x52)
  writeCommand(0x52);
  writeData(0x00);

  // Resolution (0x61)
  writeCommand(0x61);
  writeData(WIDTH >> 8);
  writeData(WIDTH & 0xFF);
  writeData(HEIGHT >> 8);
  writeData(HEIGHT & 0xFF);

  // Write LUTs for gray mode. CRITICAL ordering — UC8179:
  //   0x20 = LUTC  (VCOM)   <- must be present
  //   0x21 = LUTWW (W -> W)
  //   0x22 = LUTKW (K -> W)
  //   0x23 = LUTWK (W -> K)
  //   0x24 = LUTKK (K -> K)
  writeLUT(0x20, LUT_VCOM_GRAY, sizeof(LUT_VCOM_GRAY));
  checkBusy();
  writeLUT(0x21, LUT_WW_GRAY,   sizeof(LUT_WW_GRAY));
  checkBusy();
  writeLUT(0x22, LUT_KW_GRAY,   sizeof(LUT_KW_GRAY));
  checkBusy();
  writeLUT(0x23, LUT_WK_GRAY,   sizeof(LUT_WK_GRAY));
  writeLUT(0x24, LUT_KK_GRAY,   sizeof(LUT_KK_GRAY));
}

// ============================================================
// Upload 2bpp framebuffer to UC8179 as two bit-planes.
//
// Bit-plane truth table for the GDEY075T7 panel (E1001).
// We INVERT the framebuffer gray value before encoding, because on this
// panel the polarity of the gray waveform is opposite to what the raw
// Seeed_GFX truth table assumes:
//   FB gray 0 (Black) -> encode as 3 -> DTM1=1 DTM2=1 (LUTWW = full drive to K)
//   FB gray 1 (Dark)  -> encode as 2 -> DTM1=0 DTM2=1 (LUTKW)
//   FB gray 2 (Light) -> encode as 1 -> DTM1=1 DTM2=0 (LUTWK)
//   FB gray 3 (White) -> encode as 0 -> DTM1=0 DTM2=0 (LUTKK)
// ============================================================
void EPaperGray4::uploadFrame()
{
  const uint32_t bytesPerRow = WIDTH / 4; // 200 bytes (2bpp, 4 pixels/byte)

  // ---- Bit plane -> DTM1 (command 0x10) ----
  writeCommand(0x10);
  hspi.beginTransaction(spiSet);
  digitalWrite(EPD_CS_PIN, LOW);
  for (uint16_t row = 0; row < HEIGHT; row++) {
    const uint8_t* rp = _buf + uint32_t(row) * bytesPerRow;
    for (uint16_t col8 = 0; col8 < WIDTH / 8; col8++) {
      uint8_t out = 0;
      for (uint8_t bit = 0; bit < 8; bit++) {
        uint16_t px = col8 * 8 + bit;
        uint32_t idx = px / 4;
        uint8_t shift = (3 - (px & 3)) * 2;
        uint8_t gray = 3 - ((rp[idx] >> shift) & 0x03);  // INVERT
        if (gray & 0x01) out |= (0x80 >> bit);
      }
      hspi.transfer(out);
    }
  }
  digitalWrite(EPD_CS_PIN, HIGH);
  hspi.endTransaction();

  // ---- Bit plane -> DTM2 (command 0x13) ----
  writeCommand(0x13);
  hspi.beginTransaction(spiSet);
  digitalWrite(EPD_CS_PIN, LOW);
  for (uint16_t row = 0; row < HEIGHT; row++) {
    const uint8_t* rp = _buf + uint32_t(row) * bytesPerRow;
    for (uint16_t col8 = 0; col8 < WIDTH / 8; col8++) {
      uint8_t out = 0;
      for (uint8_t bit = 0; bit < 8; bit++) {
        uint16_t px = col8 * 8 + bit;
        uint32_t idx = px / 4;
        uint8_t shift = (3 - (px & 3)) * 2;
        uint8_t gray = 3 - ((rp[idx] >> shift) & 0x03);  // INVERT
        if (gray & 0x02) out |= (0x80 >> bit);
      }
      hspi.transfer(out);
    }
  }
  digitalWrite(EPD_CS_PIN, HIGH);
  hspi.endTransaction();
}

void EPaperGray4::refresh()
{
  writeCommand(0x12); // Display Refresh
  delay(100);
  checkBusy();
}
