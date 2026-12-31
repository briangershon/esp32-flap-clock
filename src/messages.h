#pragma once

#include <stdint.h>

// Receives messages over HTTP while Wi-Fi is connected, and removes them when they expire.
void updateMessages();
// Returns the text to show, or null.
const char* currentMessage();
// Changes with every message received.
uint32_t messageId();
