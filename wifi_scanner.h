#pragma once

#include <Arduino.h>
#include <WiFi.h>

struct WiFiCredential;

class WifiScanner {
public:
  // Returns the index of the connected credential, or -1 on failure.
  // If preferred >= 0, that credential is tried first without scanning.
  // Otherwise (or if it fails) nearby networks are scanned and printed with
  // the scan duration, then configured networks seen in the scan are tried
  // first in credentials order, followed by the remaining ones.
  int connect(const WiFiCredential* credentials, size_t count, unsigned long timeoutMs = 15000, int preferred = -1);

private:
  bool tryConnect(const WiFiCredential& cred, unsigned long timeoutMs);
};
