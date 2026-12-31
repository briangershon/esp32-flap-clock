#include "messages.h"

#include <ESPmDNS.h>
#include <WebServer.h>
#include <WiFi.h>

#include "flap_display.h"
#include "wifi_link.h"

namespace {
constexpr char hostName[] = "flapclock";
constexpr long defaultSeconds = 60;
constexpr long maxSeconds = 3600;

WebServer server(80);
bool configured = false;
bool listening = false;
char message[rowLength + 1] = "";
uint32_t id = 0;
unsigned long receivedAt = 0;
unsigned long duration = 0;

void reject(const char* reason) {
    server.send(400, "text/plain", String(reason) + "\n");
}

void receiveMessage() {
    String text = server.arg("text");
    text.trim();
    text.toUpperCase();
    if (text.isEmpty()) {
        reject("Send the message in the form field text");
        return;
    }
    if (text.length() > rowLength) {
        reject("The message can have up to 10 characters");
        return;
    }
    for (const char letter : text) {
        if (!(letter >= 'A' && letter <= 'Z') && !(letter >= '0' && letter <= '9') &&
            letter != ' ' && letter != '-') {
            reject("Use only letters A-Z, digits, spaces and hyphens");
            return;
        }
    }
    long seconds = defaultSeconds;
    if (server.hasArg("seconds")) {
        const String value = server.arg("seconds");
        char* end;
        seconds = strtol(value.c_str(), &end, 10);
        if (value.isEmpty() || *end || seconds < 1 || seconds > maxSeconds) {
            reject("seconds must be a whole number from 1 to 3600");
            return;
        }
    }
    strlcpy(message, text.c_str(), sizeof(message));
    ++id;
    receivedAt = millis();
    duration = seconds * 1000UL;
    server.send(200, "text/plain", "OK\n");
}

void clearMessage() {
    message[0] = '\0';
    server.send(200, "text/plain", "OK\n");
}
}

void updateMessages() {
    if (message[0] && millis() - receivedAt >= duration) {
        message[0] = '\0';
    }
    const bool connected = wifiConnected();
    if (connected && !listening) {
        if (!configured) {
            server.on("/message", HTTP_POST, receiveMessage);
            server.on("/message", HTTP_DELETE, clearMessage);
            configured = true;
        }
        server.begin();
        if (MDNS.begin(hostName)) {
            MDNS.addService("http", "tcp", 80);
        } else {
            Serial.println("Could not start mDNS");
        }
        Serial.printf("Messages: http://%s.local/message or http://%s/message\n", hostName,
                      WiFi.localIP().toString().c_str());
    } else if (!connected && listening) {
        MDNS.end();
        server.stop();
    }
    listening = connected;
    if (listening) {
        server.handleClient();
    }
}

const char* currentMessage() {
    return message[0] ? message : nullptr;
}

uint32_t messageId() {
    return id;
}
