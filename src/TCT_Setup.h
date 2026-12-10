#pragma once
#include "TCT_WiFi.h"

// Optional setup-only provisioning. Run before TCTWiFi.begin(), not during application control.
// Uses a temporary WPA2-protected AP, not HTTPS. Use only in a trusted physical environment.
// Supply a different random password (16+ characters) per device/session; never share it.
bool tctSetupAP(TCTCredentials& out, const char* apSSID, const char* apPassword,
                uint32_t timeoutMs=120000);
