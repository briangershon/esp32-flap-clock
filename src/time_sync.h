#pragma once

// Loads the saved clock state. Call after M5.begin(), which sets system time from the RTC.
void beginTimeSync();
void updateTimeSync();
// True while the time is being set.
bool timeSyncNeedsWifi();
bool timeIsValid();
// Explains why there is no time yet, or returns an empty string.
const char* timeSyncStatus();
