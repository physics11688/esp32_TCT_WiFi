#include "TCT_WiFi.h"
#include "detail/Portal.h"
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <esp_wifi.h>
#include <esp_eap_client.h>
#include <esp_arduino_version.h>
#include <esp_idf_version.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <time.h>
#include <stdio.h>

#if ESP_ARDUINO_VERSION_MAJOR != 3 || ESP_IDF_VERSION < ESP_IDF_VERSION_VAL(5,5,1)
#error "TCT_WiFi 2 requires Arduino ESP32 Core 3.x with ESP-IDF 5.5.1 or newer (3.3.12 recommended)."
#endif
#if !CONFIG_ESP_WIFI_ENTERPRISE_SUPPORT
#error "This target must support WPA2 Enterprise."
#endif

using namespace tct_detail;
TCTWiFiClass TCTWiFi;
namespace {
constexpr uint32_t connectTimeout=30000, probeInterval=120000, postCooldown=900000;
constexpr uint32_t maxBackoff=300000;
constexpr uint32_t workerStack=12288; // ESP-IDF xTaskCreate stack size is bytes.
constexpr size_t maxBody=2048;
constexpr time_t minClock=1704067200; // sanity check only, not a trusted clock.
bool valid(const char* p,size_t limit) {
  return p && *p && strnlen(p,limit+1)<=limit;
}
bool pem(const char* p) { return p && strstr(p,"-----BEGIN CERTIFICATE-----"); }
bool linkReady() { return WiFi.status()==WL_CONNECTED && WiFi.localIP()!=IPAddress(0,0,0,0); }
bool clockReady() { return time(nullptr)>=minClock; }
void setupHTTP(HTTPClient& h) {
  h.setConnectTimeout(4000);
  h.setTimeout(4000);
  h.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
  h.setReuse(false);
  h.useHTTP10(true);
}
bool online(const char* ca) {
  if (!linkReady() || !clockReady()) return false;
  WiFiClientSecure tls;
  tls.setCACert(ca);
  tls.setHandshakeTimeout(5);
  HTTPClient h;
  setupHTTP(h);
  if (!h.begin(tls,probeURL)) return false;
  int code=h.GET();
  h.end();
  return code==204 && linkReady();
}
// The HTTP probe never carries credentials. Bound both body length and read duration.
bool discover(char (&magic)[maxMagic+1]) {
  magic[0]=0;
  WiFiClient c;
  HTTPClient h;
  setupHTTP(h);
  if (!h.begin(c,discoveryURL)) return false;
  const char* keys[]={"Location","Transfer-Encoding"};
  h.collectHeaders(keys,2);
  int code=h.GET();
  bool found=false;
  if (code>=300 && code<400) {
    String location=h.header("Location");
    found=parsePortal(location.c_str(),magic);
  } else if (code==200 && h.getSize()<=static_cast<int>(maxBody) && h.header("Transfer-Encoding").length()==0) {
    char body[maxBody+1];
    size_t n=0;
    int expected=h.getSize();
    auto* stream=h.getStreamPtr();
    uint32_t start=millis();
    bool complete=false;
    while (stream && !elapsed(millis(),start,4000)) {
      if (expected>=0 && n==static_cast<size_t>(expected)) { complete=true; break; }
      if (stream->available()) {
        if (n==maxBody) break;
        int b=stream->read();
        if (b>=0) body[n++]=static_cast<char>(b);
      } else if (!h.connected()) { complete=expected<0; break; }
      else delay(5);
    }
    body[n]=0;
    if (complete && strlen(body)==n) found=findPortal(body,magic);
  }
  h.end();
  return found;
}
bool prepare(const char* ca,const char* url) {
  WiFiClientSecure tls;
  tls.setCACert(ca);
  tls.setHandshakeTimeout(5);
  HTTPClient h;
  setupHTTP(h);
  if (!h.begin(tls,url)) return false;
  int code=h.GET();
  h.end();
  return code>=200 && code<300;
}
bool submit(const char* ca,const char* url,const char* magic,const TCTCredentials& creds) {
  char user[65*3], pass[65*3], redir[sizeof(discoveryURL)*3], payload[768];
  bool encoded=urlEncode(creds.username,user,sizeof(user)) &&
               urlEncode(creds.password,pass,sizeof(pass)) &&
               urlEncode(discoveryURL,redir,sizeof(redir));
  int n=encoded?snprintf(payload,sizeof(payload),"4Tredir=%s&magic=%s&username=%s&password=%s",redir,magic,user,pass):-1;
  bool ok=false;
  if (n>0 && static_cast<size_t>(n)<sizeof(payload)) {
    WiFiClientSecure tls;
    tls.setCACert(ca);
    tls.setHandshakeTimeout(5);
    HTTPClient h;
    setupHTTP(h);
    if (h.begin(tls,url)) {
      h.addHeader("Content-Type","application/x-www-form-urlencoded");
      int code=h.POST(reinterpret_cast<uint8_t*>(payload),static_cast<size_t>(n));
      // Never follow a redirect with credentials; verify connection separately.
      ok=code>=200 && code<400;
      h.end();
    }
  }
  wipe(user,sizeof(user)); wipe(pass,sizeof(pass)); wipe(payload,sizeof(payload));
  return ok;
}
}

void TCTCredentials::clear() { wipe(this,sizeof(*this)); }

bool TCTWiFiClass::begin(const char* username,const char* password,const TCTConfig& c) {
  bool expected=false;
  if (!running_.compare_exchange_strong(expected,true)) return false;
  if (!valid(username,64)||!valid(password,64)||!valid(c.ssid,32)||!valid(c.identity,64)||
      !pem(c.eapCA)||!pem(c.portalCA)||!pem(c.probeCA)||!valid(c.eapDomain,255)||
      (!c.dhcp && (c.ip==IPAddress(0,0,0,0)||c.gateway==IPAddress(0,0,0,0)))) {
    status_=TCTStatus::InvalidConfig; running_=false; return false;
  }
  config_=c;
  strcpy(ssid_,c.ssid); strcpy(identity_,c.identity);
  config_.ssid=ssid_; config_.identity=identity_;
  strcpy(creds_.username,username); strcpy(creds_.password,password);
  stop_=false;
  status_=TCTStatus::Connecting;
  if (xTaskCreate(task,"tct-wifi",workerStack,this,1,nullptr)!=pdPASS) {
    creds_.clear(); status_=TCTStatus::LowMemory; running_=false; return false;
  }
  return true;
}

void TCTWiFiClass::end() { if (running_) { stop_=true; status_=TCTStatus::Stopping; } }
bool TCTWiFiClass::connected() const { return status()==TCTStatus::Online && linkReady(); }
IPAddress TCTWiFiClass::localIP() const { return WiFi.localIP(); }

const char* TCTWiFiClass::statusText() const {
  switch(status()) {
    case TCTStatus::Idle:return "idle";
    case TCTStatus::Connecting:return "connecting";
    case TCTStatus::WaitingIP:return "waiting-ip";
    case TCTStatus::Checking:return "checking";
    case TCTStatus::Authenticating:return "authenticating";
    case TCTStatus::Online:return "online";
    case TCTStatus::Backoff:return "retry-wait";
    case TCTStatus::WaitingClock:return "waiting-clock";
    case TCTStatus::InvalidConfig:return "invalid-config";
    case TCTStatus::DriverError:return "driver-error";
    case TCTStatus::LowMemory:return "low-memory";
    case TCTStatus::Stopping:return "stopping";
  }
  return "unknown";
}

bool TCTWiFiClass::waitFor(uint32_t ms) {
  uint32_t start=millis();
  while (!stop_ && !elapsed(millis(),start,ms)) delay(50);
  return !stop_;
}

bool TCTWiFiClass::configureStation() {
  WiFi.persistent(false);
  if (!WiFi.mode(WIFI_STA)) return false;
  WiFi.setAutoReconnect(false);
  esp_wifi_disconnect();
  esp_wifi_sta_enterprise_disable();
  if (esp_wifi_set_storage(WIFI_STORAGE_RAM)!=ESP_OK) return false;
  if (config_.dhcp) {
    if (!WiFi.config(INADDR_NONE,INADDR_NONE,INADDR_NONE)) return false;
  } else if (!WiFi.config(config_.ip,config_.gateway,config_.subnet,config_.dns)) return false;
  // Check each API result rather than falling back to unvalidated authentication.
  if (esp_eap_client_set_ca_cert(reinterpret_cast<const uint8_t*>(config_.eapCA),strlen(config_.eapCA)+1)!=ESP_OK ||
      esp_eap_client_set_domain_name(config_.eapDomain)!=ESP_OK ||
      esp_eap_client_set_eap_methods(ESP_EAP_TYPE_PEAP)!=ESP_OK ||
      esp_eap_client_set_disable_time_check(false)!=ESP_OK ||
      esp_eap_client_set_identity(reinterpret_cast<const uint8_t*>(identity_),strlen(identity_))!=ESP_OK ||
      esp_eap_client_set_username(reinterpret_cast<const uint8_t*>(creds_.username),strlen(creds_.username))!=ESP_OK ||
      esp_eap_client_set_password(reinterpret_cast<const uint8_t*>(creds_.password),strlen(creds_.password))!=ESP_OK ||
      esp_wifi_sta_enterprise_enable()!=ESP_OK) return false;
  wifi_config_t sta={};
  memcpy(sta.sta.ssid,ssid_,strlen(ssid_));
  sta.sta.threshold.authmode=WIFI_AUTH_WPA2_ENTERPRISE;
  sta.sta.pmf_cfg.capable=true;
  return esp_wifi_set_config(WIFI_IF_STA,&sta)==ESP_OK;
}

void TCTWiFiClass::task(void* self) {
  auto* w=static_cast<TCTWiFiClass*>(self);
  w->worker();
  vTaskDelete(nullptr);
}
void TCTWiFiClass::worker() {
  bool configured=false;
  uint32_t backoff=15000;
  uint32_t nextLinkAttempt=0;
  bool linkAttempted=false;
  while (!stop_) {
    if (!clockReady()) {
      status_=TCTStatus::WaitingClock;
      if (configured) esp_wifi_disconnect();
      if (!waitFor(1000)) break;
      continue;
    }
    if (!configured) {
      if (!configureStation()) { status_=TCTStatus::DriverError; break; }
      configured=true;
    }
    if (!linkReady()) {
      if (linkAttempted && !elapsed(millis(),nextLinkAttempt,backoff)) {
        status_=TCTStatus::Backoff;
        if (!waitFor(500)) break;
        continue;
      }
      status_=TCTStatus::Connecting;
      esp_wifi_disconnect();
      linkAttempted=true;
      esp_err_t rc=esp_wifi_connect();
      uint32_t start=millis();
      while (!stop_ && rc==ESP_OK && !linkReady() && !elapsed(millis(),start,connectTimeout)) {
        if (WiFi.status()==WL_CONNECTED) status_=TCTStatus::WaitingIP;
        delay(100);
      }
      if (stop_) break;
      if (!linkReady()) {
        esp_wifi_disconnect();
        nextLinkAttempt=millis();
        backoff=backoff<maxBackoff/2?backoff*2:maxBackoff;
        continue;
      }
      backoff=15000;
      linkAttempted=false;
    }
    status_=TCTStatus::Checking;
    bool ok=online(config_.probeCA);
    if (!ok && !stop_ && linkReady() && (!posted_ || elapsed(millis(),lastPost_,postCooldown))) {
      char magic[maxMagic+1];
      if (discover(magic) && !stop_ && linkReady()) {
        char url[sizeof(portalPrefix)+maxMagic+1];
        snprintf(url,sizeof(url),"%s%s",portalPrefix,magic);
        status_=TCTStatus::Authenticating;
        if (prepare(config_.portalCA,url) && !stop_ && linkReady() && clockReady()) {
          // Stamp the cooldown BEFORE the attempt; failed or ambiguous POSTs are not immediately repeated.
          lastPost_=millis(); posted_=true;
          submit(config_.portalCA,url,magic,creds_);
          for(int i=0;i<3 && !stop_ && linkReady();++i) {
            if (online(config_.probeCA)) { ok=true; posted_=false; break; }
            if (!waitFor(1000)) break;
          }
        }
        wipe(magic,sizeof(magic));
      }
    }
    if (stop_) break;
    if (ok && linkReady()) {
      status_=TCTStatus::Online;
      backoff=15000;
      uint32_t start=millis();
      while (!stop_ && linkReady() && clockReady() && !elapsed(millis(),start,probeInterval)) delay(250);
    } else {
      status_=TCTStatus::Backoff;
      waitFor(backoff);
      backoff=backoff<maxBackoff/2?backoff*2:maxBackoff;
    }
  }
  // Only the worker touches network configuration after begin().
  esp_wifi_disconnect();
  esp_wifi_sta_enterprise_disable();
  esp_eap_client_clear_identity();
  esp_eap_client_clear_username();
  esp_eap_client_clear_password();
  esp_eap_client_clear_ca_cert();
  esp_eap_client_set_domain_name(nullptr);
  WiFi.mode(WIFI_OFF);
  creds_.clear();
  if (status()!=TCTStatus::DriverError) status_=TCTStatus::Idle;
  running_=false;
}
