#include "wifi_scanner.h"
#include "wifi_credentials.h"

bool WifiScanner::tryConnect(const WiFiCredential& cred, unsigned long timeoutMs)
{
  Serial.printf("[WiFi] Connecting to %s", cred.ssid);
  WiFi.begin(cred.ssid, cred.password);

  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < timeoutMs) {
    delay(250);
    Serial.print(".");
  }
  Serial.println();

  if (WiFi.status() == WL_CONNECTED) {
    Serial.print("[WiFi] Connected, IP: ");
    Serial.println(WiFi.localIP());
    return true;
  }

  Serial.println("[WiFi] Connection failed");
  WiFi.disconnect();
  return false;
}

int WifiScanner::connect(const WiFiCredential* credentials, size_t count, unsigned long timeoutMs, int preferred)
{
  if (!credentials || count == 0) return -1;

  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  delay(100);

  if (preferred >= 0 && preferred < int(count)) {
    if (tryConnect(credentials[preferred], timeoutMs)) return preferred;
  }

  unsigned long scanStart = millis();
  int found = WiFi.scanNetworks();
  unsigned long scanMs = millis() - scanStart;

  if (found <= 0) {
    Serial.printf("[WiFi] Scan failed or no networks found (%d) in %lu ms\n", found, scanMs);
  } else {
    Serial.printf("[WiFi] Scan took %lu ms, found %d networks:\n", scanMs, found);
    for (int i = 0; i < found; i++) {
      Serial.printf("  %2d: %s (%d dBm)%s\n", i + 1, WiFi.SSID(i).c_str(), WiFi.RSSI(i),
                    WiFi.encryptionType(i) == WIFI_AUTH_OPEN ? " [open]" : "");
    }
  }

  // Try configured networks seen in the scan first (in credentials order),
  // then any remaining configured networks.
  int candidates[count];
  int candidateCount = 0;
  bool seen[count] = {};
  for (int i = 0; i < found; i++) {
    for (int c = 0; c < int(count); c++) {
      if (!seen[c] && WiFi.SSID(i) == credentials[c].ssid) {
        seen[c] = true;
        break;
      }
    }
  }
  for (int c = 0; c < int(count); c++) {
    if (seen[c]) candidates[candidateCount++] = c;
  }
  for (int c = 0; c < int(count); c++) {
    if (!seen[c]) candidates[candidateCount++] = c;
  }
  WiFi.scanDelete();

  for (int i = 0; i < candidateCount; i++) {
    if (candidates[i] == preferred) continue;
    if (tryConnect(credentials[candidates[i]], timeoutMs)) return candidates[i];
  }

  Serial.println("[WiFi] Failed to connect to any configured network");
  return -1;
}
