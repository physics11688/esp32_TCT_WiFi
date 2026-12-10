#pragma once
#include <Arduino.h>
#include <WiFi.h>
#include <atomic>

enum class TCTStatus : uint8_t {
  Idle, Connecting, WaitingIP, Checking, Authenticating, Online,
  Backoff, WaitingClock, InvalidConfig, DriverError, LowMemory, Stopping
};

struct TCTConfig {
  const char* ssid = "TCT802.1X";
  const char* identity = "login";
  // All certificate and domain strings must remain valid until end() completes.
  const char* eapCA = nullptr;
  const char* eapDomain = nullptr;
  const char* portalCA = nullptr;
  const char* probeCA = nullptr;
  bool dhcp = true;
  IPAddress ip;
  IPAddress gateway = IPAddress(192,168,40,1);
  IPAddress subnet = IPAddress(255,255,248,0);
  IPAddress dns = IPAddress(192,168,6,1);
};

struct TCTCredentials {
  char username[65] = {};
  char password[65] = {};
  void clear();
};

class TCTWiFiClass {
 public:
  bool begin(const char* username, const char* password, const TCTConfig& config);
  bool begin(const TCTCredentials& c, const TCTConfig& config) {
    return begin(c.username, c.password, config);
  }
  // Background worker; update is retained as a convenient no-op.
  void update() {}
  void end();
  bool running() const { return running_.load(); }
  bool connected() const;
  TCTStatus status() const { return status_.load(); }
  const char* statusText() const;
  IPAddress localIP() const;
 private:
  static void task(void* self);
  void worker();
  bool configureStation();
  bool waitFor(uint32_t ms);
  std::atomic<bool> running_{false}, stop_{false};
  std::atomic<TCTStatus> status_{TCTStatus::Idle};
  TCTConfig config_;
  TCTCredentials creds_;
  char ssid_[33] = {}, identity_[65] = {};
  uint32_t lastPost_ = 0;
  bool posted_ = false;
};

extern TCTWiFiClass TCTWiFi;
