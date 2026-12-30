#include <Arduino.h>
#include <Update.h>
#include <mbedtls/base64.h>
#include <mbedtls/sha256.h>
#include "board_i2c.h"
#include "board_pins_35b.h"
#include "pet_ota.h"
#include "radio.h"
#include "speaker.h"

// No listening OTA socket: only the paired Mac can send updates over WSS.
namespace PetOTA {
namespace {
uint32_t total, received, last, reboot;
mbedtls_sha256_context sha;
char expected[65];

void abortTransfer() {
  if (!total) return;
  Update.abort();
  mbedtls_sha256_free(&sha);
  total = 0;
}
void fail() {
  abortTransfer();
  Radio::reply("{\"evt\":\"ota\",\"next\":-1}\n");
}
}

bool busy() { return total || reboot; }

void poll() {
  if (reboot && millis() - reboot >= 800) ESP.restart();
  if (total && millis() - last >= 10000) abortTransfer();
}

void handle(JsonDocument& doc) {
  if (!Radio::wireless() || reboot) return;
  if (doc["cmd"] == "ota_start") {
    abortTransfer();
    uint8_t power;
    uint32_t size = doc["size"] | 0U;
    const char* hash = doc["sha256"] | "";
    if (Speaker::playing() || !readReg8(I2C_ADDR_AXP2101, 0, power) || !(power & 0x20) ||
        size < 65536 || size > 0x640000 || strlen(hash) != 64 ||
        !Update.begin(size, U_FLASH)) return fail();
    total = size;
    received = 0;
    strlcpy(expected, hash, sizeof(expected));
    mbedtls_sha256_init(&sha);
    if (mbedtls_sha256_starts_ret(&sha, 0)) return fail();
  } else {
    if (!total || (doc["offset"] | UINT32_MAX) != received) return fail();
    static uint8_t block[2304];
    size_t len;
    const char* b64 = doc["data"] | "";
    if (mbedtls_base64_decode(block, sizeof(block), &len, (const uint8_t*)b64, strlen(b64)) ||
        !len || received + len > total || mbedtls_sha256_update_ret(&sha, block, len) ||
        Update.write(block, len) != len) return fail();
    received += len;
    if (received == total) {
      uint8_t digest[32];
      char hex[65];
      if (mbedtls_sha256_finish_ret(&sha, digest)) return fail();
      for (int i = 0; i < 32; ++i) snprintf(hex + 2*i, 3, "%02x", digest[i]);
      if (strcmp(expected, hex) || !Update.end()) return fail();
      mbedtls_sha256_free(&sha);
      total = 0;
      reboot = millis();
    }
  }
  last = millis();
  Radio::reply("{\"evt\":\"ota\",\"next\":%u}\n", received);
}
}
