#pragma once

#include <Arduino.h>
#include <WiFi.h>

struct WiFiCredential;

class WifiScanner {
public:
  // Scans for nearby networks (printing them with the scan duration) and then
  // connects to the first available configured network, trying networks seen
  // in the scan first in credentials order, then the remaining ones.
  bool connect(const WiFiCredential* credentials, size_t count, unsigned long timeoutMs = 15000);

private:
  bool tryConnect(const WiFiCredential& cred, unsigned long timeoutMs);
};
