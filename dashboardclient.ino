#include "epaper_gray4.h"
#include "dashboard_server.h"

EPaperGray4 display;

// DASHBOARD_SERVER is 800x480, 4bpp gray (two pixels per byte, first pixel in
// the high nibble), levels 0=black, 1=dark gray, 2=light gray, 3=white.
void loadImage() {
  const uint32_t pixels = uint32_t(EPaperGray4::WIDTH) * EPaperGray4::HEIGHT;
  for (uint32_t p = 0; p < pixels; p++) {
    uint8_t byte = pgm_read_byte(&DASHBOARD_SERVER[p >> 1]);
    uint8_t level = (p & 1) ? (byte & 0x0F) : (byte >> 4);
    display.setPixel(p % EPaperGray4::WIDTH, p / EPaperGray4::WIDTH, level);
  }
}

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println("[E1001 Gray4] Starting...");

  if (!display.begin()) {
    Serial.println("[E1001 Gray4] FATAL: display init failed");
    while (true) delay(1000);
  }

  Serial.println("[E1001 Gray4] Loading image...");
  loadImage();

  Serial.println("[E1001 Gray4] Rendering...");
  display.render();
  display.sleep();

  Serial.println("[E1001 Gray4] Done.");
}

void loop() {}
