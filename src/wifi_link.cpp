#include "wifi_link.h"

#include <WiFi.h>

#if __has_include("wifi_config.local.h")
#include "wifi_config.local.h"
#else
constexpr char wifiSsid[] = "";
constexpr char wifiPassword[] = "";
#endif

namespace {
constexpr unsigned long reconnectInterval = 30 * 1000UL;
bool running = false;
unsigned long lastAttempt = 0;  // Or when it was last connected.
}

bool wifiConfigured() {
    return wifiSsid[0] != '\0';
}

bool wifiConnected() {
    return running && WiFi.isConnected();
}

void updateWifi(bool wanted) {
    if (!wifiConfigured()) {
        return;
    }
    if (!wanted) {
        if (running) {
            running = false;
            WiFi.disconnect(true);
            WiFi.mode(WIFI_OFF);
            Serial.println("Wi-Fi off");
        }
        return;
    }
    const unsigned long now = millis();
    if (wifiConnected()) {
        lastAttempt = now;
        return;
    }
    if (running && now - lastAttempt < reconnectInterval) {
        return;
    }
    Serial.println("Connecting to Wi-Fi");
    if (running) {
        WiFi.disconnect();
    } else {
        WiFi.persistent(false);
        WiFi.mode(WIFI_STA);
    }
    WiFi.begin(wifiSsid, wifiPassword);
    running = true;
    lastAttempt = now;
}
