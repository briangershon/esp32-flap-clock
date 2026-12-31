#pragma once

// Requests the weather about once an hour while Wi-Fi is connected, if allowed.
void updateWeather(bool allowed);
bool weatherIsLoading();
// Returns recent conditions, such as "RAIN 54F", or null.
const char* weatherText();
