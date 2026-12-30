#pragma once
#include <ArduinoJson.h>

namespace Radio {
void begin();
void configure(JsonDocument& doc);
void scan(uint32_t id);
void macHint(const char* address);
const char* route();
using ScanResult = void (*)(const char* ssid, int rssi, bool done, bool ok);
bool scanLocal(ScanResult callback);
bool joinLocal(const char* ssid, const char* password);
bool busy();
void poll(void (*handle)(char*, size_t));
void reply(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
bool wireless();
bool paired();
int signal();
const char* status();
const char* pairingCode();
}
