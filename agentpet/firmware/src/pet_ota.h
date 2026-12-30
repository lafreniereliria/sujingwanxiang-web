#pragma once
#include <ArduinoJson.h>

namespace PetOTA {
void handle(JsonDocument& doc);
void poll();
bool busy();
}
