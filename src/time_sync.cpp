#include "time_sync.h"

#include <M5Unified.h>
#include <Preferences.h>
#include <WiFi.h>
#include <esp_sntp.h>
#include <time.h>

#if __has_include("wifi_config.local.h")
#include "wifi_config.local.h"
#else
constexpr char wifiSsid[] = "";
constexpr char wifiPassword[] = "";
#endif

namespace {
// POSIX time zone for US Pacific time, including daylight saving.
constexpr char timeZone[] = "PST8PDT,M3.2.0,M11.1.0";
constexpr char timeServer[] = "pool.ntp.org";
constexpr time_t syncInterval = 24 * 60 * 60;
constexpr unsigned long attemptTimeout = 30 * 1000UL;
constexpr unsigned long retryWithoutTime = 30 * 1000UL;
constexpr unsigned long retryWithTime = 15 * 60 * 1000UL;

enum class Phase { idle, connecting, waitingForTime };

Preferences preferences;
Phase phase = Phase::idle;
bool valid = false;
bool attempted = false;
time_t lastSync = 0;
unsigned long attemptStartedAt = 0;
unsigned long attemptEndedAt = 0;
volatile bool timeReceived = false;

void onTimeReceived(timeval*) {
    timeReceived = true;
}

bool syncIsDue() {
    if (!wifiSsid[0]) {
        return false;
    }
    if (attempted && millis() - attemptEndedAt < (valid ? retryWithTime : retryWithoutTime)) {
        return false;
    }
    const time_t now = time(nullptr);
    return !valid || now < lastSync || now - lastSync >= syncInterval;
}

void endAttempt() {
    sntp_stop();
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);
    phase = Phase::idle;
    attempted = true;
    attemptEndedAt = millis();
    Serial.println("Wi-Fi off");
}

void saveTime() {
    lastSync = time(nullptr);
    valid = true;
    tm utc;
    gmtime_r(&lastSync, &utc);
    const bool stored = M5.Rtc.setDateTime(&utc);
    if (!stored) {
        Serial.println("Could not store the time in the RTC");
    }
    preferences.putBool("rtc-set", stored);
    preferences.putLong64("last-sync", lastSync);
    Serial.printf("Time set: %04d-%02d-%02d %02d:%02d:%02d UTC\n", utc.tm_year + 1900,
                  utc.tm_mon + 1, utc.tm_mday, utc.tm_hour, utc.tm_min, utc.tm_sec);
}
}

void beginTimeSync() {
    setenv("TZ", timeZone, 1);
    tzset();
    if (!preferences.begin("clock-time")) {
        Serial.println("Could not open time preferences");
    }
    lastSync = preferences.getLong64("last-sync", 0);
    valid = preferences.getBool("rtc-set", false) && M5.Rtc.isEnabled() &&
            !M5.Rtc.getVoltLow() && time(nullptr) >= lastSync;
    Serial.printf("RTC time %s\n", valid ? "loaded" : "not set");
    sntp_set_time_sync_notification_cb(onTimeReceived);
    WiFi.persistent(false);
}

void updateTimeSync() {
    if (phase == Phase::idle) {
        if (syncIsDue()) {
            Serial.println("Connecting to Wi-Fi to set the time");
            attemptStartedAt = millis();
            phase = Phase::connecting;
            WiFi.mode(WIFI_STA);
            WiFi.begin(wifiSsid, wifiPassword);
        }
        return;
    }
    if (phase == Phase::connecting && WiFi.isConnected()) {
        timeReceived = false;
        phase = Phase::waitingForTime;
        configTzTime(timeZone, timeServer);
    }
    if (phase == Phase::waitingForTime && timeReceived) {
        saveTime();
        endAttempt();
    } else if (millis() - attemptStartedAt >= attemptTimeout) {
        Serial.println(phase == Phase::connecting ? "Wi-Fi connection timed out" : "Time server timed out");
        endAttempt();
    }
}

bool timeIsValid() {
    return valid;
}

const char* timeSyncStatus() {
    if (valid) {
        return "";
    }
    if (!wifiSsid[0]) {
        return "Wi-Fi not configured";
    }
    switch (phase) {
        case Phase::connecting: return "Connecting to Wi-Fi";
        case Phase::waitingForTime: return "Setting time";
        default: return attempted ? "Could not set time, retrying" : "Connecting to Wi-Fi";
    }
}
