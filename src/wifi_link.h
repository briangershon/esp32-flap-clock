#pragma once

bool wifiConfigured();
bool wifiConnected();
// Turns Wi-Fi on or off and reconnects when the connection is lost.
void updateWifi(bool wanted);
