#pragma once

bool wifiConfigured();
bool wifiConnected();
// Keeps Wi-Fi on and reconnects when the connection is lost.
void updateWifi();
