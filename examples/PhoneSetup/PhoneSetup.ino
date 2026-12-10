#include <TCT_WiFi.h>
#include <TCT_Setup.h>
#include <esp_random.h>
#include <sys/time.h>
#include "trust.example.h"

// Clock is set using a trusted local host via USB serial before starting the AP.
// Send the current Unix time as decimal seconds followed by a newline.
bool setClockFromSerial() {
  Serial.println("Send current Unix time (seconds) followed by newline within 60 seconds.");
  char buf[16]={}; size_t n=0; uint32_t start=millis();
  while(millis()-start<60000) {
    if(Serial.available()) {
      int c=Serial.read();
      if(c=='\r') continue;
      if(c=='\n') {
        if(n<10||n>11) return false;
        unsigned long long epoch=strtoull(buf,nullptr,10);
        if(epoch<1704067200ULL||epoch>4102444800ULL) return false;
        timeval tv={static_cast<time_t>(epoch),0};
        return settimeofday(&tv,nullptr)==0;
      }
      if(c<'0'||c>'9'||n>=sizeof(buf)-1) return false;
      buf[n++]=static_cast<char>(c);
    }
    delay(10);
  }
  return false;
}
void setup() {
  Serial.begin(115200);
  delay(1000);
  if(!setClockFromSerial()) { Serial.println("Clock not set; setup stopped."); return; }
  // Generate a one-time AP key after enabling the Wi-Fi radio.
  if(!WiFi.mode(WIFI_AP)) return;
  char apKey[33];
  uint8_t rnd[16]; esp_fill_random(rnd,sizeof(rnd));
  for(unsigned i=0;i<sizeof(rnd);++i) snprintf(apKey+2*i,3,"%02x",rnd[i]);
  Serial.printf("Join TCT-Setup with password: %s\nOpen http://192.168.21.1/\n",apKey);
  TCTCredentials creds;
  bool ok=tctSetupAP(creds,"TCT-Setup",apKey);
  volatile char* p=apKey; for(unsigned i=0;i<sizeof(apKey);++i) p[i]=0;
  if(!ok) { Serial.println("Setup expired or failed."); return; }
  TCTConfig cfg;
  cfg.eapCA=TCT_EAP_CA; cfg.eapDomain=TCT_EAP_DOMAIN;
  cfg.portalCA=TCT_PORTAL_CA; cfg.probeCA=TCT_PROBE_CA;
  bool started=TCTWiFi.begin(creds,cfg);
  creds.clear();
  if(!started) Serial.println(TCTWiFi.statusText());
}
void loop() {
  static uint32_t last=0;
  if(millis()-last>=2000) { last=millis(); Serial.println(TCTWiFi.statusText()); }
  delay(10);
}
