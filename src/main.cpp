#include <M5Unified.h>
#include <Preferences.h>
#include <esp_sleep.h>
#include <time.h>

#include "click_sound.h"
#include "flap_display.h"
#include "messages.h"
#include "time_sync.h"
#include "weather.h"
#include "wifi_link.h"

namespace {
constexpr int footerHeight = 10; // Eight-pixel font with one pixel of padding above and below.
constexpr int textInset = 4;
constexpr int toneChannel = 0;
constexpr unsigned long powerPollInterval = 500;
constexpr unsigned long batteryRefreshInterval = 5000;
constexpr unsigned long batterySleepInterval = 10 * 60 * 1000UL;
constexpr unsigned long touchDebounceInterval = 60;
constexpr unsigned long touchHoldInterval = 800;
constexpr int quietStartHour = 22; // Local time. Quiet hours are dim and silent, with no hourly show.
constexpr int quietEndHour = 7;
constexpr int weatherStartSecond = 30; // The weather shows for part of each minute.
constexpr int weatherEndSecond = 40;
constexpr int maxClicksPerUpdate = 2; // More would cut off clicks that are still playing.
FlapDisplay flapDisplay;
Preferences clockPreferences;
String batteryLabel;
const char* displayedStatus = "";
time_t displayedMinute = -1;
ClockFace displayedFace{};
uint32_t displayedMessage = 0;
unsigned long lastPowerPoll = 0;
unsigned long lastBatteryRead = 0;
unsigned long batteryStartedAt = 0;
unsigned long touchStartedAt = 0;
uint8_t normalBrightness = 0;
uint8_t currentBrightness = 0;
bool batteryMode = false;
bool ignoreWakeTouch = false;
bool touchActive = false;
bool touchHandled = false;
bool displayReady = false;
bool muted = false;

bool isQuiet() {
    if (!timeIsValid()) {
        return false;
    }
    const time_t now = time(nullptr);
    tm local;
    localtime_r(&now, &local);
    return local.tm_hour >= quietStartHour || local.tm_hour < quietEndHour;
}

bool soundAllowed() {
    return !muted && !isQuiet();
}

void updateBrightness() {
    const uint8_t level = isQuiet() ? normalBrightness / 6
                                    : batteryMode ? normalBrightness / 2 : normalBrightness;
    if (level != currentBrightness) {
        currentBrightness = level;
        M5.Display.setBrightness(level);
    }
}

void drawFooter() {
    auto& display = M5.Display;
    const int top = display.height() - footerHeight;
    const int centerY = top + footerHeight / 2;
    String label = muted ? "Muted" : "";
    if (displayedStatus[0]) {
        label += muted ? " - " : "";
        label += displayedStatus;
    }
    display.startWrite();
    display.fillRect(0, top, display.width(), footerHeight, TFT_BLACK);
    display.setTextColor(TFT_LIGHTGREY);
    display.setFont(&fonts::Font0);
    display.setTextSize(1);
    display.setTextDatum(textdatum_t::middle_left);
    display.drawString(label, textInset, centerY);
    display.setTextDatum(textdatum_t::middle_right);
    display.drawString(batteryLabel, display.width() - textInset, centerY);
    display.endWrite();
}

String readBatteryLabel() {
    // A checked gauge read preserves a genuine 0% when an I2C failure would also return zero.
    constexpr uint8_t batteryLevelRegister = 0xA4;
    uint8_t level;
    if (!M5.Power.Axp2101.readRegister(batteryLevelRegister, &level, 1) || level > 100) {
        return "Battery --";
    }
    return String(int(level)) + '%';
}

bool refreshPowerStatus() {
    const unsigned long now = millis();
    lastPowerPoll = now;

    constexpr uint8_t batteryPresentMask = 1u << 3;
    constexpr uint8_t vbusPresentMask = 1u << 5;
    uint8_t status;
    if (M5.Power.getType() != m5::Power_Class::pmic_axp2101 ||
        !M5.Power.Axp2101.readPmuStatus1(&status)) {
        return false;
    }

    const bool batteryPresent = (status & batteryPresentMask) != 0;
    const bool onBattery = batteryPresent && (status & vbusPresentMask) == 0;
    const bool modeChanged = onBattery != batteryMode;
    if (modeChanged) {
        batteryMode = onBattery;
        if (batteryMode) {
            batteryStartedAt = now;
        }
    }

    String label;
    if (batteryMode) {
        if (!modeChanged && now - lastBatteryRead < batteryRefreshInterval) {
            return true;
        }
        lastBatteryRead = now;
        label = readBatteryLabel();
    } else if (!batteryPresent) {
        label = "No battery";
    }

    if (label != batteryLabel) {
        batteryLabel = label;
        drawFooter();
    }
    return true;
}

void playPowerDownSound() {
    constexpr unsigned long playbackTimeout = 500;
    constexpr unsigned long audioDrainTime = 100;
    if (!soundAllowed() || !M5.Speaker.tone(850, 90, toneChannel)) {
        return;
    }
    M5.Speaker.tone(425, 140, toneChannel, false);

    const unsigned long startedAt = millis();
    while (M5.Speaker.isPlaying(toneChannel) && millis() - startedAt < playbackTimeout) {
        delay(5);
    }
    // The final samples can still be in the I2S buffers after the toneChannel clears.
    delay(audioDrainTime);
}

void toggleMute() {
    muted = !muted;
    if (muted) {
        M5.Speaker.stop();
    } else if (soundAllowed()) {
        playClick();
    }
    if (!clockPreferences.putBool("muted", muted)) {
        Serial.println("Could not save the mute setting");
    }
    drawFooter();
}

bool screenIsTouched() {
    const auto count = M5.Touch.getCount();
    for (size_t index = 0; index < count; ++index) {
        if (M5.Touch.getDetail(index).isPressed()) {
            return true;
        }
    }
    return false;
}

ClockFace clockFace(time_t now) {
    tm local;
    localtime_r(&now, &local);
    const int hour = local.tm_hour % 12 ? local.tm_hour % 12 : 12;
    char text[32];
    strftime(text, sizeof(text), "%a %b %e", &local);

    ClockFace face{};
    face.time[0] = hour >= 10 ? '1' : ' ';
    face.time[1] = '0' + hour % 10;
    face.time[2] = '0' + local.tm_min / 10;
    face.time[3] = '0' + local.tm_min % 10;
    for (size_t index = 0; index < rowLength; ++index) {
        face.row[index] = toupper(text[index]);
    }
    face.pm = local.tm_hour >= 12;
    return face;
}

void centerInRow(ClockFace& face, const char* text) {
    const size_t length = min(strlen(text), rowLength);
    memset(face.row, ' ', rowLength);
    memcpy(face.row + (rowLength - length) / 2, text, length);
}

void startShow() {
    if (displayReady && timeIsValid() && !flapDisplay.showing()) {
        flapDisplay.playShow(clockFace(time(nullptr)), true);
    }
}

void updateTouch() {
    const bool pressed = screenIsTouched();
    const unsigned long now = millis();
    if (ignoreWakeTouch) {
        if (pressed) {
            touchStartedAt = now;
        } else if (now - touchStartedAt >= touchDebounceInterval) {
            ignoreWakeTouch = false;
        }
        return;
    }
    if (pressed && !touchActive) {
        touchStartedAt = now;
        touchHandled = false;
    }
    if (pressed && !touchHandled && now - touchStartedAt >= touchHoldInterval) {
        touchHandled = true;
        startShow();
    } else if (!pressed && touchActive && !touchHandled &&
               now - touchStartedAt >= touchDebounceInterval) {
        toggleMute();
    }
    touchActive = pressed;
}

void updateClock() {
    const char* status = timeSyncStatus();
    if (strcmp(status, displayedStatus) != 0) {
        displayedStatus = status;
        drawFooter();
    }
    if (!displayReady) {
        return;
    }
    if (timeIsValid()) {
        const time_t now = time(nullptr);
        const bool newMinute = now / 60 != displayedMinute;
        const bool firstFace = displayedMinute == -1;
        displayedMinute = now / 60;
        ClockFace face = clockFace(now);
        const bool onTheHour = face.time[2] == '0' && face.time[3] == '0';
        if (newMinute && (firstFace || onTheHour) && !isQuiet() && !flapDisplay.showing()) {
            flapDisplay.playShow(face);
            displayedFace = face;
        } else {
            bool messageArrived = false;
            if (!flapDisplay.showing()) {  // Shows can only spin to a date.
                const int second = now % 60;
                if (const char* message = currentMessage()) {
                    centerInRow(face, message);
                    messageArrived = messageId() != displayedMessage;
                    displayedMessage = messageId();
                } else if (weatherText() && second >= weatherStartSecond && second < weatherEndSecond) {
                    centerInRow(face, weatherText());
                }
            }
            if (memcmp(&face, &displayedFace, sizeof(face)) != 0) {
                flapDisplay.show(face, messageArrived);
                displayedFace = face;
            }
        }
    }
    for (int clicks = min(flapDisplay.update(), maxClicksPerUpdate); clicks > 0; --clicks) {
        if (soundAllowed()) {
            playClick();
        }
    }
}
}

void setup() {
    M5.begin(M5.config());
    Serial.begin(115200);
    const auto wakeCause = esp_sleep_get_wakeup_cause();
    ignoreWakeTouch = wakeCause == ESP_SLEEP_WAKEUP_EXT0 || wakeCause == ESP_SLEEP_WAKEUP_EXT1;
    if (clockPreferences.begin("clock")) {
        muted = clockPreferences.getBool("muted", false);
    } else {
        Serial.println("Could not open clock preferences");
    }
    normalBrightness = M5.Display.getBrightness();
    currentBrightness = normalBrightness;
    M5.Display.setRotation(0); // Native 320 x 240 landscape orientation.
    M5.Display.fillScreen(TFT_BLACK);
    refreshPowerStatus();
    beginTimeSync(); // Quiet hours depend on the time.
    updateBrightness();

    // Clicks are short, so they need a higher volume than the tones.
    M5.Speaker.setVolume(96);
    M5.Speaker.setChannelVolume(toneChannel, 128);
    beginClickSound();
    if (soundAllowed()) {
        M5.Speaker.tone(1000, 120, toneChannel);
    }
    displayReady = flapDisplay.begin();
    if (!displayReady) {
        Serial.println("Not enough memory for the flaps");
    }
    displayedStatus = timeSyncStatus();
    drawFooter();
    touchStartedAt = millis();
}

void loop() {
    M5.update();
    if (millis() - lastPowerPoll >= powerPollInterval) {
        if (refreshPowerStatus() && batteryMode &&
            lastPowerPoll - batteryStartedAt >= batterySleepInterval && !screenIsTouched()) {
            playPowerDownSound();
            M5.update();
            if (refreshPowerStatus() && batteryMode && !screenIsTouched()) {
                Serial.println("Entering battery deep sleep");
                M5.Power.deepSleep(M5.Power.sleep_no_timer, true);
                // If sleep entry fails, the next power poll retries.
            }
        }
    }
    updateTouch();
    updateTimeSync();
    // On battery, Wi-Fi runs only to set the time. A weather request finishes before it turns off.
    updateWifi(!batteryMode || timeSyncNeedsWifi() || weatherIsLoading());
    updateMessages();
    updateWeather(!batteryMode);
    updateBrightness();
    updateClock();
    delay(5);
}
