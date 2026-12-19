#include <WiFi.h>
#include <HTTPClient.h>
#include <WiFiManager.h>
#include <Adafruit_GFX.h>
#include <Fonts/FreeMonoBold12pt7b.h>
#include <Fonts/FreeMonoBold18pt7b.h>
#include <esp_sleep.h>
#include "epaper_gray4.h"

// Supported locations: clapton, palmersgreen, berkhamsted
static const char* DASHBOARD_LOCATION = "clapton";
static const char* DASHBOARD_SERVER = "http://192.168.1.90:8010";
static const char* WEATHER_PATH = "/dashboard/weather";
static const char* TRANSPORT_PATH = "/dashboard";
static const char* PORTAL_AP_NAME = "DashboardClient";
// Green button on the reTerminal E1001 (active low, RTC-capable GPIO)
static const int GREEN_BUTTON_PIN = 3;
static const uint32_t IMAGE_BYTES = uint32_t(EPaperGray4::WIDTH) * EPaperGray4::HEIGHT / 2;

EPaperGray4 display;
WiFiManager wifiManager;

void drawCenteredText(Adafruit_GFX& g, const char* text, int16_t y, const GFXfont* font) {
  g.setFont(font);
  int16_t x1, y1;
  uint16_t w, h;
  g.getTextBounds(text, 0, 0, &x1, &y1, &w, &h);
  g.setCursor((EPaperGray4::WIDTH - w) / 2 - x1, y);
  g.print(text);
}

void showPortalMessage() {
  Serial.println("[E1001 Gray4] Showing WiFi portal message on display");
  display.fill(EPaperGray4::WHITE);

  EPaperTextCanvas canvas(display);
  canvas.setTextColor(0); // black
  canvas.setTextWrap(false);
  drawCenteredText(canvas, "Please connect to wifi network:", 190, &FreeMonoBold12pt7b);
  drawCenteredText(canvas, PORTAL_AP_NAME, 250, &FreeMonoBold18pt7b);

  unsigned long render_start = millis();
  display.render();
  Serial.printf("[E1001 Gray4] Portal message rendered in %lu ms\n", millis() - render_start);
  display.sleep();
}

void onPortalStart(WiFiManager* wm) {
  Serial.printf("[WiFi] Config portal started: connect to WiFi '%s' and open http://192.168.4.1\n",
                wm->getConfigPortalSSID().c_str());
  showPortalMessage();
}

bool connectWiFi() {
  wifiManager.setDebugOutput(true);
  wifiManager.setConnectTimeout(15);
  wifiManager.setConfigPortalTimeout(180);
  wifiManager.setAPCallback(onPortalStart);

  Serial.println("[WiFi] Connecting (config portal if no saved network)...");
  if (!wifiManager.autoConnect(PORTAL_AP_NAME)) {
    Serial.println("[WiFi] Connection/portal timed out");
    return false;
  }

  Serial.print("[WiFi] Connected, IP: ");
  Serial.println(WiFi.localIP());
  return true;
}

// Fetches the 800x480 4bpp gray image (two pixels per byte, high nibble
// first) and loads it into the display framebuffer.
bool fetchAndLoadImage(const char* path) {
  char url[160];
  snprintf(url, sizeof(url), "%s%s?location=%s", DASHBOARD_SERVER, path, DASHBOARD_LOCATION);
  Serial.printf("[HTTP] GET %s\n", url);
  unsigned long request_start = millis();

  HTTPClient http;
  if (!http.begin(url)) {
    Serial.println("[HTTP] begin failed");
    return false;
  }
  http.addHeader("Accept", "application/octet-stream");

  int code = http.GET();
  unsigned long get_ms = millis() - request_start;
  if (code != HTTP_CODE_OK) {
    Serial.printf("[HTTP] GET failed: %d (%s) after %lu ms WiFi.status=%d IP=%s RSSI=%d\n",
                  code, HTTPClient::errorToString(code).c_str(), get_ms, WiFi.status(),
                  WiFi.localIP().toString().c_str(), WiFi.RSSI());
    http.end();
    return false;
  }
  Serial.printf("[HTTP] GET response %d in %lu ms\n", code, get_ms);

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
  unsigned long total_ms = millis() - request_start;

  if (bytesRead != IMAGE_BYTES) {
    Serial.printf("[HTTP] Short read: %u/%u bytes in %lu ms\n", bytesRead, IMAGE_BYTES, total_ms);
    return false;
  }
  Serial.printf("[HTTP] Loaded %u bytes in %lu ms\n", bytesRead, total_ms);
  return true;
}

void enterDeepSleep() {
  Serial.println("[E1001 Gray4] Deep sleeping for 60s...");
  Serial.flush();
  pinMode(GREEN_BUTTON_PIN, INPUT_PULLUP);
  esp_sleep_enable_timer_wakeup(60ULL * 1000000ULL);
  esp_sleep_enable_ext0_wakeup((gpio_num_t)GREEN_BUTTON_PIN, 0);
  esp_deep_sleep_start();
}

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println("[E1001 Gray4] Starting...");

  if (!display.begin()) {
    Serial.println("[E1001 Gray4] FATAL: display init failed");
    while (true) delay(1000);
  }

  if (!connectWiFi()) {
    Serial.println("[WiFi] Not connected - skipping fetch");
    enterDeepSleep();
  }
  Serial.printf("[WiFi] status=%d IP=%s RSSI=%d\n",
                WiFi.status(), WiFi.localIP().toString().c_str(), WiFi.RSSI());

  // Green button wake -> transport dashboard; timer wake/boot -> weather dashboard
  esp_sleep_wakeup_cause_t wake_cause = esp_sleep_get_wakeup_cause();
  bool button_wake = (wake_cause == ESP_SLEEP_WAKEUP_EXT0);
  const char* dashboard_path = button_wake ? TRANSPORT_PATH : WEATHER_PATH;
  Serial.printf("[E1001 Gray4] Wake cause %d, fetching %s\n", (int)wake_cause, dashboard_path);

  if (fetchAndLoadImage(dashboard_path)) {
    Serial.println("[E1001 Gray4] Rendering...");
    unsigned long render_start = millis();
    display.render();
    Serial.printf("[E1001 Gray4] Rendered in %lu ms\n", millis() - render_start);
    display.sleep();
    Serial.println("[E1001 Gray4] Done.");
  } else {
    Serial.println("[E1001 Gray4] Failed to fetch image");
  }

  enterDeepSleep();
}

void loop() {}
