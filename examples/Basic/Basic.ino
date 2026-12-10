#include <TCT_WiFi.h>
#include <sys/time.h>
#if __has_include("secrets.h")
#include "secrets.h"
#else
#include "secrets.example.h"
#endif

void setup() {
  Serial.begin(115200);
  // Set the clock from a trusted RTC / trusted host before starting TLS.
  // A missing clock is detected and reported without sending credentials.
  TCTConfig cfg;
  cfg.eapCA = TCT_EAP_CA;
  cfg.eapDomain = TCT_EAP_DOMAIN;
  cfg.portalCA = TCT_PORTAL_CA;
  cfg.probeCA = TCT_PROBE_CA;
  // DHCP default. For a school-approved static address:
  // cfg.dhcp = false;
  // cfg.ip = IPAddress(192,168,43,50);
  if (!TCTWiFi.begin(TCT_USER, TCT_PASSWORD, cfg)) {
    Serial.println(TCTWiFi.statusText());
  }
}
void loop() {
  static uint32_t last = 0;
  if (millis() - last >= 2000) {
    last = millis();
    Serial.println(TCTWiFi.statusText());
    if (TCTWiFi.connected()) Serial.println(TCTWiFi.localIP());
    Serial.printf("Free heap: %u bytes\n", ESP.getFreeHeap());
  }
  // Sensor/control code can keep running while authentication is in progress.
  delay(10);
}
