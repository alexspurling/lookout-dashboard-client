#include <WiFi.h>
#include <HTTPClient.h>

#include "epaper_gray4.h"
#include "wifi_credentials.h"

static const char* DASHBOARD_URL = "http://192.168.1.90:8010/dashboard";
static const uint32_t IMAGE_BYTES = uint32_t(EPaperGray4::WIDTH) * EPaperGray4::HEIGHT / 2;

EPaperGray4 display;

bool connectWiFi() {
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  Serial.print("[WiFi] Connecting");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.print("\n[WiFi] Connected, IP: ");
  Serial.println(WiFi.localIP());
  return true;
}

// Fetches the 800x480 4bpp gray image (two pixels per byte, high nibble
// first) and loads it into the display framebuffer.
bool fetchAndLoadImage() {
  HTTPClient http;
  if (!http.begin(DASHBOARD_URL)) {
    Serial.println("[HTTP] begin failed");
    return false;
  }
  http.addHeader("Accept", "application/octet-stream");

  int code = http.GET();
  if (code != HTTP_CODE_OK) {
    Serial.printf("[HTTP] GET failed: %d\n", code);
    http.end();
    return false;
  }

  int size = http.getSize();
  if (size >= 0 && uint32_t(size) != IMAGE_BYTES) {
    Serial.printf("[HTTP] Unexpected content length: %d (expected %u)\n", size, IMAGE_BYTES);
    http.end();
    return false;
  }

  WiFiClient* stream = http.getStreamPtr();
  uint8_t chunk[1024];
  uint32_t bytesRead = 0;
  uint32_t pixel = 0;
  unsigned long lastData = millis();

  while (bytesRead < IMAGE_BYTES) {
    int avail = stream->available();
    if (avail > 0) {
      size_t want = min(size_t(avail), sizeof(chunk));
      want = min(want, size_t(IMAGE_BYTES - bytesRead));
      int n = stream->readBytes(chunk, want);
      for (int i = 0; i < n; i++) {
        uint8_t b = chunk[i];
        display.setPixel(pixel % EPaperGray4::WIDTH, pixel / EPaperGray4::WIDTH, b >> 4);
        pixel++;
        display.setPixel(pixel % EPaperGray4::WIDTH, pixel / EPaperGray4::WIDTH, b & 0x0F);
        pixel++;
      }
      bytesRead += n;
      lastData = millis();
    } else {
      if (!stream->connected() || millis() - lastData > 5000) break;
      delay(1);
    }
  }
  http.end();

  if (bytesRead != IMAGE_BYTES) {
    Serial.printf("[HTTP] Short read: %u/%u bytes\n", bytesRead, IMAGE_BYTES);
    return false;
  }
  Serial.printf("[HTTP] Loaded %u bytes\n", bytesRead);
  return true;
}

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println("[E1001 Gray4] Starting...");

  if (!display.begin()) {
    Serial.println("[E1001 Gray4] FATAL: display init failed");
    while (true) delay(1000);
  }

  connectWiFi();

  Serial.println("[E1001 Gray4] Fetching image...");
  if (fetchAndLoadImage()) {
    Serial.println("[E1001 Gray4] Rendering...");
    display.render();
    display.sleep();
    Serial.println("[E1001 Gray4] Done.");
  } else {
    Serial.println("[E1001 Gray4] Failed to fetch image");
  }
}

void loop() {
  static uint32_t loops = 0;
  loops++;
  Serial.printf("Loop %lu\n", loops);
  delay(1000);
}
