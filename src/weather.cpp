#include "weather.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <math.h>

#include "flap_display.h"
#include "wifi_link.h"

#if __has_include("weather_config.local.h")
#include "weather_config.local.h"
constexpr bool weatherConfigured = true;
#else
constexpr double weatherLatitude = 0;
constexpr double weatherLongitude = 0;
constexpr bool weatherConfigured = false;
#endif

namespace {
constexpr unsigned long refreshInterval = 60 * 60 * 1000UL;
constexpr unsigned long retryInterval = 5 * 60 * 1000UL;
constexpr unsigned long maxAge = 3 * 60 * 60 * 1000UL;
constexpr int timeoutSeconds = 10;
constexpr uint32_t taskStackSize = 12 * 1024;  // Encryption needs more than the default.

struct Report {
    char text[rowLength + 1];  // Empty if the request failed.
};

QueueHandle_t reports = nullptr;
Report latest{};
bool loading = false;
unsigned long receivedAt = 0;
unsigned long lastRequest = 0;
unsigned long waitBeforeRequest = 0;

const char* conditionName(int code, bool day) {  // WMO weather codes.
    if (code <= 1) {
        return day ? "SUN" : "CLR";
    }
    if (code <= 3) {
        return "CLDY";
    }
    if (code <= 48) {
        return "FOG";
    }
    if (code <= 57) {
        return "DRZL";
    }
    if (code <= 67 || (code >= 80 && code <= 82)) {
        return "RAIN";
    }
    return code >= 95 ? "STRM" : "SNOW";
}

Report requestWeather() {
    Report report{};
    char url[224];
    snprintf(url, sizeof(url),
             "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
             "&current=temperature_2m,weather_code,is_day&temperature_unit=fahrenheit",
             weatherLatitude, weatherLongitude);
    WiFiClientSecure client;
    // Encrypts the request without checking the server's certificate, which would need a root
    // certificate in the firmware that expires. The response only reaches the flaps.
    client.setInsecure();
    client.setHandshakeTimeout(timeoutSeconds);
    HTTPClient http;
    http.setConnectTimeout(timeoutSeconds * 1000);
    http.setTimeout(timeoutSeconds * 1000);
    if (!http.begin(client, url)) {
        return report;
    }
    const int status = http.GET();
    if (status == HTTP_CODE_OK) {
        JsonDocument document;
        const auto error = deserializeJson(document, http.getString());
        const JsonVariantConst temperature = document["current"]["temperature_2m"];
        const JsonVariantConst code = document["current"]["weather_code"];
        if (!error && temperature.is<float>() && code.is<int>() &&
            fabsf(temperature.as<float>()) < 200) {
            snprintf(report.text, sizeof(report.text), "%s %dF",
                     conditionName(code.as<int>(), document["current"]["is_day"].as<int>() != 0),
                     int(lroundf(temperature.as<float>())));
        } else {
            Serial.println("Could not read the weather response");
        }
    } else {
        Serial.printf("Weather request failed: %d\n", status);
    }
    http.end();
    return report;
}

void weatherTask(void*) {
    {
        const Report report = requestWeather();
        xQueueOverwrite(reports, &report);
    }
    vTaskDelete(nullptr);
}
}

void updateWeather(bool allowed) {
    if (!weatherConfigured) {
        return;
    }
    const unsigned long now = millis();
    Report report;
    if (loading && xQueueReceive(reports, &report, 0) == pdTRUE) {
        loading = false;
        if (report.text[0]) {
            latest = report;
            receivedAt = now;
            waitBeforeRequest = refreshInterval;
            Serial.printf("Weather: %s\n", latest.text);
        }
    }
    if (latest.text[0] && now - receivedAt >= maxAge) {
        latest.text[0] = '\0';
    }
    if (!allowed || loading || !wifiConnected() || now - lastRequest < waitBeforeRequest) {
        return;
    }
    if (!reports) {
        reports = xQueueCreate(1, sizeof(Report));
    }
    lastRequest = now;
    waitBeforeRequest = retryInterval;  // Until a request succeeds.
    // A separate task on the other core keeps the flaps moving during the request.
    loading = reports && xTaskCreatePinnedToCore(weatherTask, "weather", taskStackSize, nullptr, 1,
                                                 nullptr, 0) == pdPASS;
    if (!loading) {
        Serial.println("Could not start the weather request");
    }
}

bool weatherIsLoading() {
    return loading;
}

const char* weatherText() {
    return latest.text[0] ? latest.text : nullptr;
}
