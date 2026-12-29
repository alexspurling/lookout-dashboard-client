#include <WiFi.h>
#include <HTTPClient.h>
#include <WiFiManager.h>
#include <Adafruit_GFX.h>
#include <Fonts/FreeMonoBold12pt7b.h>
#include <Fonts/FreeMonoBold18pt7b.h>
#include <Fonts/FreeSansBold18pt7b.h>
#include <esp_sleep.h>
#include <time.h>
#include <sys/time.h>
#include <Preferences.h>
#include <Wire.h>
#include <SensirionI2cSht4x.h>
#include "epaper_gray4.h"
#include "gift_image.h"

// Supported locations, cycled by the left/right buttons
static const char* LOCATIONS[] = {"clapton", "palmersgreen", "berkhamsted"};
static const int LOCATION_COUNT = sizeof(LOCATIONS) / sizeof(LOCATIONS[0]);
static const char* DASHBOARD_SERVER = "https://lookout.bytepath.co.uk";
static const char* WEATHER_PATH = "/dashboard/weather";
static const char* TRANSPORT_PATH = "/dashboard";
static const char* PORTAL_AP_NAME = "DashboardClient";
// reTerminal E1001 buttons (all active low, RTC-capable GPIOs):
// GPIO3 = green/refresh button, GPIO4 = right white button, GPIO5 = left white button
static const int GREEN_BUTTON_PIN = 3;
static const int RIGHT_BUTTON_PIN = 4;
static const int LEFT_BUTTON_PIN = 5;
static const int BATTERY_ADC_PIN = 1;
static const int BATTERY_ENABLE_PIN = 21;
static const int I2C_SDA_PIN = 19;
static const int I2C_SCL_PIN = 20;
static const float BATTERY_LOW_VOLTAGE = 3.0f;
static const float BATTERY_HIGH_VOLTAGE = 4.1f;
static const uint16_t PARTIAL_BOX_WIDTH = 200;
static const uint16_t PARTIAL_BOX_HEIGHT = 60;
static const uint16_t PARTIAL_BOX_X = (EPaperGray4::WIDTH - PARTIAL_BOX_WIDTH) / 2;
static const uint16_t PARTIAL_BOX_Y = (EPaperGray4::HEIGHT - PARTIAL_BOX_HEIGHT) / 2;
static const uint32_t IMAGE_BYTES = uint32_t(EPaperGray4::WIDTH) * EPaperGray4::HEIGHT / 2;
static const uint64_t GIFT_HOLD_SECONDS = 24ULL * 60 * 60;
// The clock on my device seems to run slightly fast. This results in a drift of about 15 seconds per hour
// We sleep by this amount more to more accurately wake at the correct scheduled time.
static const double FAST_CLOCK_CORRECTION_FACTOR = 1.004350;

EPaperGray4 display;
WiFiManager wifiManager;
SensirionI2cSht4x sht4x;

struct SensorReadings {
  float battery_percent;
  float temperature_c;
  float humidity_pct;
  bool environment_valid;
};
SensorReadings readings = {0.0f, 0.0f, 0.0f, false};

// Persisted across deep sleep: transport mode stays active for 10 minutes
// after the last green button press; otherwise weather mode is used.
RTC_DATA_ATTR bool transport_mode = false;
RTC_DATA_ATTR time_t transport_deadline = 0;
RTC_DATA_ATTR bool gift_hold_wake = false;

// Any epoch after Nov 2023 means the clock has been set (unset time is 0 or 1970).
static const time_t MIN_VALID_EPOCH = 1700000000;

bool isValidTime(time_t epoch) {
  return epoch > MIN_VALID_EPOCH;
}

void drawCenteredText(Adafruit_GFX& g, const char* text, int16_t y, const GFXfont* font) {
  g.setFont(font);
  int16_t x1, y1;
  uint16_t w, h;
  g.getTextBounds(text, 0, 0, &x1, &y1, &w, &h);
  g.setCursor((EPaperGray4::WIDTH - w) / 2 - x1, y);
  g.print(text);
}

void showPortalMessage() {
  Serial.println("Showing WiFi portal message on display");
  display.fill(EPaperGray4::WHITE);

  EPaperTextCanvas canvas(display);
  canvas.setTextColor(0); // black
  canvas.setTextWrap(false);
  drawCenteredText(canvas, "Please connect to wifi network:", 190, &FreeMonoBold12pt7b);
  drawCenteredText(canvas, PORTAL_AP_NAME, 250, &FreeMonoBold18pt7b);

  unsigned long render_start = millis();
  display.render();
  Serial.printf("Portal message rendered in %lu ms\n", millis() - render_start);
  display.sleep();
}

void onPortalStart(WiFiManager* wm) {
  Serial.printf("WiFi config portal started: connect to '%s' and open http://192.168.4.1\n",
                wm->getConfigPortalSSID().c_str());
  showPortalMessage();
}

bool connectWiFi() {
  wifiManager.setDebugOutput(true);
  wifiManager.setConnectTimeout(15);
  wifiManager.setConfigPortalTimeout(180);
  wifiManager.setAPCallback(onPortalStart);

  Serial.println("Connecting to WiFi (starting config portal if no saved network)...");
  if (!wifiManager.autoConnect(PORTAL_AP_NAME)) {
    Serial.println("WiFi connection/portal timed out");
    return false;
  }

  Serial.print("Connected to WiFi, IP: ");
  Serial.println(WiFi.localIP());
  return true;
}

// Fetches the 800x480 4bpp gray image (two pixels per byte, high nibble
// first) and loads it into the display framebuffer.
int loadLocationIndex() {
  Preferences prefs;
  prefs.begin("dashboard", true);
  int index = prefs.getInt("location", 0);
  prefs.end();
  if (index < 0 || index >= LOCATION_COUNT) index = 0;
  return index;
}

void saveLocationIndex(int index) {
  Preferences prefs;
  prefs.begin("dashboard", false);
  prefs.putInt("location", index);
  prefs.end();
}

void disconnectWiFi() {
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  Serial.println("WiFi disconnected");
}

void initSensors() {
  pinMode(BATTERY_ENABLE_PIN, OUTPUT);
  digitalWrite(BATTERY_ENABLE_PIN, LOW);
  analogReadResolution(12);
  analogSetPinAttenuation(BATTERY_ADC_PIN, ADC_11db);
  Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN);
  sht4x.begin(Wire, 0x44);
}

void readSensors() {
  // Battery voltage via ADC with divider enable pin.
  digitalWrite(BATTERY_ENABLE_PIN, HIGH);
  delay(10);
  analogRead(BATTERY_ADC_PIN); // initialise ADC before analogReadMilliVolts
  int32_t adc = 0;
  for (int i = 0; i < 8; i++) {
    adc += analogReadMilliVolts(BATTERY_ADC_PIN);
  }
  digitalWrite(BATTERY_ENABLE_PIN, LOW);

  float voltage = (adc / 8.0f) * 2.0f / 1000.0f;
  float level = 100.0f * (voltage - BATTERY_LOW_VOLTAGE) /
                (BATTERY_HIGH_VOLTAGE - BATTERY_LOW_VOLTAGE);
  if (level < 0.0f) level = 0.0f;
  if (level > 100.0f) level = 100.0f;
  readings.battery_percent = level;

  float temp = 0.0f;
  float hum = 0.0f;
  int16_t error = sht4x.measureHighPrecision(temp, hum);
  if (error == 0) {
    readings.temperature_c = temp;
    readings.humidity_pct = hum;
    readings.environment_valid = true;
  } else {
    readings.environment_valid = false;
    Serial.printf("Reading SHT4x failed with error %d\n", error);
  }

  Serial.printf("Battery %.1f%% (%.2fV), temperature %.1fC, humidity %.1f%%\n",
                readings.battery_percent, voltage, readings.temperature_c, readings.humidity_pct);
}

// Parse the HTTP Date header (e.g. "Sat, 19 Dec 2026 21:32:37 GMT") and set
// the system clock from it.
bool updateTimeFromHttpDate(const String& dateHeader) {
  if (dateHeader.length() == 0) return false;
  const char* p = strchr(dateHeader.c_str(), ',');
  if (p) {
    p++;
    while (*p == ' ') p++;
  } else {
    p = dateHeader.c_str();
  }

  int day, year, hour, minute, second;
  char month[4] = {0};
  if (sscanf(p, "%d %3s %d %d:%d:%d", &day, month, &year, &hour, &minute, &second) != 6) {
    Serial.printf("Could not parse HTTP Date header: %s\n", dateHeader.c_str());
    return false;
  }

  static const char* MONTHS[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                 "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  int month_index = -1;
  for (int i = 0; i < 12; i++) {
    if (strncmp(month, MONTHS[i], 3) == 0) {
      month_index = i;
      break;
    }
  }
  if (month_index < 0) return false;

  struct tm tm = {};
  tm.tm_mday = day;
  tm.tm_mon = month_index;
  tm.tm_year = year - 1900;
  tm.tm_hour = hour;
  tm.tm_min = minute;
  tm.tm_sec = second;

  setenv("TZ", "UTC0", 1);
  tzset();
  time_t epoch = mktime(&tm);
  if (!isValidTime(epoch)) return false;

  struct timeval old_tv;
  gettimeofday(&old_tv, nullptr);
  bool had_valid_time = isValidTime(old_tv.tv_sec);
  long long new_ms = (long long)epoch * 1000LL;
  long long old_ms = (long long)old_tv.tv_sec * 1000LL + old_tv.tv_usec / 1000;
  long long drift_ms = had_valid_time ? (new_ms - old_ms) : 0;

  struct timeval tv;
  tv.tv_sec = epoch;
  tv.tv_usec = 0;
  settimeofday(&tv, nullptr);
  if (had_valid_time) {
    Serial.printf("Time set from HTTP Date: %s (epoch %lld, drift %+.3f s)\n",
                  dateHeader.c_str(), (long long)epoch, drift_ms / 1000.0);
  } else {
    Serial.printf("Time set from HTTP Date: %s (epoch %lld, no previous time)\n",
                  dateHeader.c_str(), (long long)epoch);
  }
  return true;
}

bool fetchAndLoadImage(const char* path, const char* location) {
  char url[192];
  int n = snprintf(url, sizeof(url), "%s%s?location=%s&battery=%.1f",
                   DASHBOARD_SERVER, path, location, readings.battery_percent);
  if (readings.environment_valid && n > 0 && n < (int)sizeof(url)) {
    snprintf(url + n, sizeof(url) - n, "&temp=%.1f&humidity=%.1f",
             readings.temperature_c, readings.humidity_pct);
  }
  Serial.printf("HTTP GET %s\n", url);
  unsigned long request_start = millis();

  HTTPClient http;
  if (!http.begin(url)) {
    Serial.println("Failed to start HTTP request");
    return false;
  }
  http.setInsecure(); // skip TLS certificate validation for faster requests
  static const char* header_keys[] = {"Date"};
  http.collectHeaders(header_keys, 1);
  http.addHeader("Accept", "application/octet-stream");

  int code = http.GET();
  unsigned long get_ms = millis() - request_start;
  if (code != HTTP_CODE_OK) {
    Serial.printf("HTTP GET failed: %d (%s) after %lu ms WiFi.status=%d IP=%s RSSI=%d\n",
                  code, HTTPClient::errorToString(code).c_str(), get_ms, WiFi.status(),
                  WiFi.localIP().toString().c_str(), WiFi.RSSI());
    http.end();
    return false;
  }
  Serial.printf("HTTP GET returned %d in %lu ms\n", code, get_ms);
  updateTimeFromHttpDate(http.header("Date"));

  int size = http.getSize();
  if (size >= 0 && uint32_t(size) != IMAGE_BYTES) {
    Serial.printf("Unexpected HTTP content length: %d (expected %u)\n", size, IMAGE_BYTES);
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
    Serial.printf("HTTP short read: %u/%u bytes in %lu ms\n", bytesRead, IMAGE_BYTES, total_ms);
    return false;
  }
  Serial.printf("HTTP loaded %u bytes in %lu ms\n", bytesRead, total_ms);
  return true;
}

void renderGiftImage() {
  Serial.println("Rendering gift image");
  for (uint32_t i = 0; i < IMAGE_BYTES; i++) {
    uint8_t b = pgm_read_byte(&GIFT_IMAGE[i]);
    uint32_t pixel = i * 2;
    display.setPixel(pixel % EPaperGray4::WIDTH, pixel / EPaperGray4::WIDTH, b >> 4);
    pixel++;
    display.setPixel(pixel % EPaperGray4::WIDTH, pixel / EPaperGray4::WIDTH, b & 0x0F);
  }
  display.render();
  display.sleep();
}

void deepSleepFor(uint64_t seconds) {
  if (seconds == 0) seconds = 1;
  Serial.printf("Deep sleeping for %llu s...\n",
                (unsigned long long)seconds);
  Serial.flush();
  pinMode(GREEN_BUTTON_PIN, INPUT_PULLUP);
  pinMode(RIGHT_BUTTON_PIN, INPUT_PULLUP);
  pinMode(LEFT_BUTTON_PIN, INPUT_PULLUP);
  esp_sleep_enable_timer_wakeup(seconds * 1000000ULL);
  uint64_t button_mask = (1ULL << GREEN_BUTTON_PIN) | (1ULL << RIGHT_BUTTON_PIN) | (1ULL << LEFT_BUTTON_PIN);
  esp_sleep_enable_ext1_wakeup(button_mask, ESP_EXT1_WAKEUP_ANY_LOW);
  esp_deep_sleep_start();
}

void sleepUntilNextHour() {
  if (!isValidTime(time(nullptr))) {
    Serial.println("No valid time from HTTP Date, sleeping 60s");
    deepSleepFor(60);
    return;
  }
  time_t now = time(nullptr);
  uint64_t remaining_seconds = 600ULL - (uint64_t)(now % 600);
  uint64_t seconds_to_sleep = (uint64_t)llround(remaining_seconds * FAST_CLOCK_CORRECTION_FACTOR);
  Serial.printf("Sleeping until next ten-minute mark: %llu s\n", (unsigned long long)seconds_to_sleep);
  deepSleepFor(seconds_to_sleep);
}

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println("Starting...");

  if (!display.begin()) {
    Serial.println("FATAL: display init failed");
    while (true) delay(1000);
  }

  esp_sleep_wakeup_cause_t wake_cause = esp_sleep_get_wakeup_cause();
  if (wake_cause == ESP_SLEEP_WAKEUP_UNDEFINED) {
    Serial.println("Power-on -> rendering gift image");
    renderGiftImage();
    transport_mode = false;
    transport_deadline = 0;
    gift_hold_wake = true;
    Serial.println("Gift image shown; holding for 24 hours");
    deepSleepFor(GIFT_HOLD_SECONDS);
  }

  initSensors();
  readSensors();

  uint64_t wake_pins = (wake_cause == ESP_SLEEP_WAKEUP_EXT1) ? esp_sleep_get_ext1_wakeup_status() : 0;
  bool green_wake = (wake_pins & (1ULL << GREEN_BUTTON_PIN)) != 0;
  bool left_wake = (wake_pins & (1ULL << LEFT_BUTTON_PIN)) != 0;
  bool right_wake = (wake_pins & (1ULL << RIGHT_BUTTON_PIN)) != 0;
  bool gift_wake = gift_hold_wake;
  if (gift_wake) {
    gift_hold_wake = false;
    Serial.println("Waking from gift image");
  }

  // Immediate visual feedback for button wakes, before WiFi.
  if (left_wake || right_wake || green_wake) {
    Serial.println("Button wake: rendering partial Loading... box before WiFi");
    EPaperTextCanvas canvas(display);
    canvas.setTextColor(0); // black
    canvas.setTextWrap(false);
    canvas.setFont(&FreeSansBold18pt7b);
    const char* msg = "Loading...";
    int16_t bx, by;
    uint16_t bw, bh;
    canvas.getTextBounds(msg, 0, 0, &bx, &by, &bw, &bh);
    int16_t tx = PARTIAL_BOX_X + (PARTIAL_BOX_WIDTH - bw) / 2 - bx;
    int16_t ty = PARTIAL_BOX_Y + (PARTIAL_BOX_HEIGHT - bh) / 2 - by;
    canvas.setCursor(tx, ty);
    canvas.print(msg);

    unsigned long partial_start = millis();
    display.renderPartialRect(PARTIAL_BOX_X, PARTIAL_BOX_Y,
                              PARTIAL_BOX_WIDTH, PARTIAL_BOX_HEIGHT);
    Serial.printf("Partial Loading... box rendered in %lu ms\n", millis() - partial_start);
  }

  if (!connectWiFi()) {
    Serial.println("WiFi not connected - skipping fetch");
    deepSleepFor(60);
  }
  Serial.printf("WiFi status=%d IP=%s RSSI=%d\n",
                WiFi.status(), WiFi.localIP().toString().c_str(), WiFi.RSSI());

  int location_index = loadLocationIndex();

  if (wake_cause != ESP_SLEEP_WAKEUP_EXT1 && wake_cause != ESP_SLEEP_WAKEUP_TIMER) {
    transport_mode = false;
    transport_deadline = 0;
    Serial.println("Fresh start -> weather mode");
  }

  if (left_wake || right_wake) {
    if (left_wake) {
      location_index = (location_index + LOCATION_COUNT - 1) % LOCATION_COUNT;
    } else {
      location_index = (location_index + 1) % LOCATION_COUNT;
    }
    saveLocationIndex(location_index);
    Serial.printf("Location changed by %s button to %s\n", left_wake ? "left" : "right", LOCATIONS[location_index]);
  } else {
    Serial.printf("Setting location to %s\n", LOCATIONS[location_index]);
  }

  bool entered_transport_mode = false;

  if (gift_wake) {
    transport_mode = false;
    transport_deadline = 0;
    Serial.println("First wake after gift image -> weather mode");
  } else if (green_wake) {
    if (transport_mode) {
      transport_mode = false;
      transport_deadline = 0;
      Serial.println("Green button pressed in transport mode -> weather mode");
    } else {
      transport_mode = true;
      entered_transport_mode = true;
      Serial.println("Green button pressed -> transport mode");
    }
  } else if (transport_mode) {
    time_t now_epoch = time(nullptr);
    if (isValidTime(now_epoch)) {
      if (now_epoch >= transport_deadline) {
        transport_mode = false;
        Serial.println("Transport mode expired -> weather mode");
      } else {
        Serial.printf("Transport mode active (%ld s remaining)\n",
                      (long)(transport_deadline - now_epoch));
      }
    }
  }

  if (!transport_mode) {
    Serial.println("Weather mode");
  }

  const char* dashboard_path = transport_mode ? TRANSPORT_PATH : WEATHER_PATH;
  Serial.printf("Wake cause %d, fetching %s for %s\n",
                (int)wake_cause, dashboard_path, LOCATIONS[location_index]);

  bool fetched = fetchAndLoadImage(dashboard_path, LOCATIONS[location_index]);
  if (entered_transport_mode) {
    transport_deadline = time(nullptr) + 600;
    Serial.printf("Green button pressed -> transport mode until epoch %lld\n",
                  (long long)transport_deadline);
  }
  if (fetched) {
    disconnectWiFi();
    Serial.println("Rendering display...");
    unsigned long render_start = millis();
    display.render();
    Serial.printf("Display rendered in %lu ms\n", millis() - render_start);
    display.sleep();
    Serial.println("Done.");
  } else {
    disconnectWiFi();
    Serial.println("Failed to fetch image");
  }

  if (transport_mode) {
    time_t now_epoch = time(nullptr);
    long remaining = (long)(transport_deadline - now_epoch);
    if (remaining > 0) {
      uint64_t sleep_seconds = remaining < 60 ? (uint64_t)remaining : 60ULL;
      deepSleepFor(sleep_seconds);
    } else {
      Serial.println("Transport deadline reached during render -> weather mode");
      sleepUntilNextHour();
    }
  } else {
    sleepUntilNextHour();
  }
}

void loop() {}
