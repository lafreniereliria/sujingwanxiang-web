#include <Arduino.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <WiFi.h>
#include <WiFiProv.h>
#include <esp_websocket_client.h>
#include <esp_wifi.h>
#include <mbedtls/base64.h>
#include <atomic>
#include "radio.h"

// The LCD loop never waits for DNS, TLS or a socket write. Only complete,
// authenticated messages reach it. USB remains available for local pairing.
namespace Radio {
namespace {
struct Profile {
  char cert[1024], token[65], host[64], ip[16];
};
Profile profile{};
struct Message { uint32_t generation; size_t len; char text[4097]; };
struct Reply { uint32_t generation; char text[1280]; };
QueueHandle_t inbox, outbox;
std::atomic<uint32_t> generation{0}, lastFrame{0};
std::atomic<bool> connected{false};
std::atomic<unsigned> disconnectReason{0};
bool viaWifi = false, provision = false, configured = false;
uint32_t rebootAt = 0, activeGeneration = 0;
char code[13] = {};
Message* partial = nullptr;  // written only by the WebSocket event task
std::atomic<bool> scanning{false}, changing{false};
std::atomic<uint32_t> wiredHint{0}, peer{0}, attempts{0};
ScanResult localResult = nullptr;
uint32_t scanId, scanNext, changeStart;
int scanIndex;
bool resumeJoin;

void onEvent(void*, esp_event_base_t, int32_t id, void* arg) {
  if (id == WEBSOCKET_EVENT_CONNECTED) {
    ++generation;
    lastFrame = millis();
    connected = true;
  } else if (id == WEBSOCKET_EVENT_DISCONNECTED || id == WEBSOCKET_EVENT_CLOSED) {
    connected = false;
  } else if (id == WEBSOCKET_EVENT_DATA) {
    auto* e = static_cast<esp_websocket_event_data_t*>(arg);
    if (e->op_code != 1 || e->payload_len <= 0 || e->payload_len > 4096 ||
        e->data_len <= 0 || e->payload_offset < 0 ||
        e->data_len > e->payload_len - e->payload_offset) return;
    if (!e->payload_offset) {
      free(partial);
      partial = static_cast<Message*>(ps_malloc(sizeof(Message)));
      if (partial) {
        partial->generation = generation;
        partial->len = 0;
      }
    }
    if (!partial || partial->len != size_t(e->payload_offset)) return;
    memcpy(partial->text + partial->len, e->data_ptr, e->data_len);
    partial->len += e->data_len;
    if (partial->len == size_t(e->payload_len)) {
      partial->text[partial->len] = 0;
      if (xQueueSend(inbox, &partial, 0) != pdTRUE) free(partial);
      else lastFrame = millis();
      partial = nullptr;
    }
  }
}

void network(void*) {
  WiFi.onEvent([](arduino_event_id_t, arduino_event_info_t info) {
    if(!scanning && !changing) disconnectReason=info.wifi_sta_disconnected.reason;
  },ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin();
  WiFi.setSleep(false);  // audio packets are 32 ms; avoid DTIM buffering
  bool mdns = false, clockStarted = false, trySaved = true;
  uint32_t lastTry = millis();
  for (;;) {
    if (changing) { delay(200); continue; }
    if (!WiFi.isConnected()) {
      if (!scanning && millis() - lastTry > 15000) {
        lastTry = millis();
        WiFi.reconnect();
      }
      delay(500);
      continue;
    }
    if (!clockStarted) {
      configTime(0, 0, "pool.ntp.org", "time.apple.com");
      clockStarted = true;
    }
    if (!mdns) mdns = MDNS.begin("agentpet-35b");
    // Bonjour can return a VPN/virtual interface. Prefer a recent address
    // received on the physical wire, then a saved address or Bonjour.
    IPAddress addr, saved;
    const bool haveSaved = saved.fromString(profile.ip);
    const uint32_t hint = wiredHint.load();
    if (hint && attempts % 3 == 0) addr = hint;
    else if (trySaved && haveSaved) addr = saved;
    else if (mdns && profile.host[0]) addr = MDNS.queryHost(profile.host, 1200);
    if (!hint || attempts % 3 != 0) trySaved = !trySaved;
    const uint32_t mask = WiFi.subnetMask();
    if (hint && ((uint32_t(addr) ^ uint32_t(WiFi.localIP())) & mask) != 0 &&
        ((hint ^ uint32_t(WiFi.localIP())) & mask) == 0) addr = hint;
    if (!uint32_t(addr) && haveSaved) addr = saved;
    if (!uint32_t(addr)) {
      delay(3000);
      continue;
    }
    peer = uint32_t(addr);
    ++attempts;
    String url = "wss://" + addr.toString() + ":8766/pet";
    String headers = String("Authorization: Bearer ") + profile.token + "\r\n";
    esp_websocket_client_config_t cfg{};
    cfg.uri = url.c_str();
    cfg.cert_pem = profile.cert;
    // The sole trust anchor is this Mac's self-signed leaf, paired over USB.
    // Its LAN address is dynamic. Never enable the global CA store.
    cfg.skip_cert_common_name_check = true;
    cfg.headers = headers.c_str();
    cfg.buffer_size = 4096;
    cfg.task_stack = 8192;
    cfg.disable_auto_reconnect = true;
    auto client = esp_websocket_client_init(&cfg);
    if (!client) { delay(3000); continue; }
    esp_websocket_register_events(client, WEBSOCKET_EVENT_ANY, onEvent, nullptr);
    uint32_t started = millis();
    if (esp_websocket_client_start(client) == ESP_OK) {
      while (!connected && WiFi.isConnected() && millis() - started < 6500) delay(30);
      if (connected && uint32_t(addr) == hint && addr != saved) {
        // Persist DHCP changes only after validating the pinned server.
        Preferences prefs;
        strlcpy(profile.ip, addr.toString().c_str(), sizeof(profile.ip));
        if (prefs.begin("pet-link", false)) prefs.putBytes("profile", &profile, sizeof(profile));
        prefs.end();
      }
      while (connected && WiFi.isConnected() && millis() - lastFrame < 6500) {
        Reply r;
        if (xQueueReceive(outbox, &r, pdMS_TO_TICKS(100)) == pdTRUE && r.generation == generation) {
          const int len = strlen(r.text);
          if (esp_websocket_client_send_text(client, r.text, len, pdMS_TO_TICKS(250)) != len) break;
        }
      }
      esp_websocket_client_stop(client);
    }
    esp_websocket_client_destroy(client);
    connected = false;
    free(partial);
    partial = nullptr;
    delay(1500);
  }
}

void reboot() { rebootAt = millis() + 500; }

void finishScan(bool ok) {
  WiFi.scanDelete();
  if (resumeJoin) {
    WiFi.setAutoReconnect(true);
    WiFi.reconnect();
  }
  scanning = false;
  if (localResult) {
    auto callback = localResult;
    localResult = nullptr;
    callback(nullptr, 0, true, ok);
    return;
  }
  reply("{\"evt\":\"wifi_scan\",\"id\":%u,\"done\":true,\"ok\":%s}\n", scanId, ok ? "true" : "false");
}

void pollScan() {
  if (!scanning || int32_t(millis() - scanNext) < 0) return;
  scanNext = millis() + 20;
  const int n = WiFi.scanComplete();
  if (n == WIFI_SCAN_RUNNING) return;
  if (n < 0 || scanIndex >= n || scanIndex >= 80) return finishScan(n >= 0);
  // One small message at a time, not a giant list on the UI thread.
  const int i = scanIndex++;
  const String ssid = WiFi.SSID(i);
  if (!ssid.length() || ssid.length() > 32) return;
  if (localResult) {
    const auto mode = WiFi.encryptionType(i);
    if (mode == WIFI_AUTH_WPA2_PSK || mode == WIFI_AUTH_WPA_WPA2_PSK ||
        mode == WIFI_AUTH_WPA3_PSK || mode == WIFI_AUTH_WPA2_WPA3_PSK)
      localResult(ssid.c_str(), WiFi.RSSI(i), false, true);
    return;
  }
  unsigned char encoded[48]{};
  size_t used;
  if (mbedtls_base64_encode(encoded, sizeof(encoded), &used,
                            reinterpret_cast<const unsigned char*>(ssid.c_str()), ssid.length())) return;
  const bool current = WiFi.isConnected() && WiFi.SSID() == ssid;
  reply("{\"evt\":\"wifi_scan\",\"id\":%u,\"name\":\"%s\",\"rssi\":%d,\"auth\":%d,\"current\":%s}\n",
        scanId, reinterpret_cast<const char*>(encoded), int(WiFi.RSSI(i)), int(WiFi.encryptionType(i)),
        current ? "true" : "false");
}

void pollChange() {
  if (!changing || rebootAt) return;
  if (WiFi.isConnected() && millis() - changeStart > 1000) {
    // A wireless password change is tried in RAM. Only commit after DHCP;
    // otherwise a reboot recovers the previously working Wi-Fi profile.
    wifi_config_t cfg{};
    if (esp_wifi_get_config(WIFI_IF_STA, &cfg) == ESP_OK &&
        esp_wifi_set_storage(WIFI_STORAGE_FLASH) == ESP_OK) esp_wifi_set_config(WIFI_IF_STA, &cfg);
    memset(&cfg, 0, sizeof(cfg));
    reboot();
  } else if (millis() - changeStart > 18000) reboot();
}
}  // namespace

void begin() {
  Preferences prefs;
  if (!prefs.begin("pet-link", false)) return;
  configured = prefs.getBytesLength("profile") == sizeof(profile) &&
               prefs.getBytes("profile", &profile, sizeof(profile)) == sizeof(profile);
  provision = configured && prefs.getBool("ble", false);
  if (provision) prefs.remove("ble");
  prefs.end();
  if (!configured) return;
  if (provision) {
    snprintf(code, sizeof(code), "%08X%04X", esp_random(), esp_random() & 0xffff);
    WiFiProv.beginProvision(WIFI_PROV_SCHEME_BLE, WIFI_PROV_SCHEME_HANDLER_FREE_BTDM,
                            WIFI_PROV_SECURITY_1, code, "PROV_AgentPet", nullptr, nullptr, true);
    return;
  }
  inbox = xQueueCreate(6, sizeof(Message*));
  outbox = xQueueCreate(6, sizeof(Reply));
  if (inbox && outbox) xTaskCreatePinnedToCore(network, "pet-link", 6144, nullptr, 2, nullptr, 0);
}

void scan(uint32_t id) {
  if (!id || scanning || changing || provision || rebootAt) {
    reply("{\"evt\":\"wifi_scan\",\"id\":%u,\"done\":true,\"ok\":false}\n", id);
    return;
  }
  scanning = true;
  scanId = id;
  scanNext = millis() + 50;
  scanIndex = 0;
  resumeJoin = configured && !WiFi.isConnected();
  if (resumeJoin) {
    WiFi.setAutoReconnect(false);
    WiFi.disconnect(false, false);
  }
  if (WiFi.scanNetworks(true, false, false, 200) != WIFI_SCAN_RUNNING) finishScan(false);
}

bool busy() { return scanning || changing || provision || rebootAt; }

void macHint(const char* address) {
  IPAddress addr;
  if (!viaWifi && address && addr.fromString(address)) wiredHint = uint32_t(addr);
}

const char* route() {
  if (connected) return "online";
  if (!configured) return "offline";
  if (!WiFi.isConnected()) {
    if(!scanning && !changing && !provision) {
      unsigned reason=disconnectReason.load();
      if(reason==WIFI_REASON_NO_AP_FOUND) return "no_ap";
      if(reason==WIFI_REASON_AUTH_FAIL || reason==WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT ||
         reason==WIFI_REASON_HANDSHAKE_TIMEOUT) return "auth";
    }
    return "joining";
  }
  disconnectReason=0;
  const uint32_t target = peer.load();
  if (!target) return "discover";
  if (wiredHint && target != wiredHint) return "alternate";
  if ((target ^ uint32_t(WiFi.localIP())) & uint32_t(WiFi.subnetMask())) return "subnet";
  return attempts > 1 ? "unreachable" : "connecting";
}

bool scanLocal(ScanResult callback) {
  if (busy() || !callback) return false;
  localResult = callback;
  scan(UINT32_MAX);
  return true;
}

bool joinLocal(const char* ssid, const char* pass) {
  if (!configured || busy() || !*ssid || strlen(ssid) > 32 ||
      strlen(pass) < 8 || strlen(pass) > 63) return false;
  changing = true;
  changeStart = millis();
  WiFi.setAutoReconnect(false);
  if (esp_wifi_set_storage(WIFI_STORAGE_RAM) != ESP_OK) {
    changing = false;
    WiFi.setAutoReconnect(true);
    return false;
  }
  WiFi.disconnect(false, false);
  WiFi.begin(ssid, pass);
  return true;
}

void configure(JsonDocument& doc) {
  const char* ssid = doc["ssid"] | "";
  const char* pass = doc["password"] | "";
  if (rebootAt || scanning || changing || provision || !*ssid || strlen(ssid) > 32 ||
      strlen(pass) < 8 || strlen(pass) > 63) return;
  if (viaWifi) {
    // WSS may change the network, never the host identity or trust anchor.
    if (doc["cmd"] == "wifi_change") joinLocal(ssid, pass);
    return;
  }
  if (doc["cmd"] != "wifi_setup") return;
  const char* cert = doc["cert"] | "";
  const char* token = doc["token"] | "";
  if (strlen(token) != 64 || strspn(token, "0123456789abcdef") != 64 ||
      strncmp(cert, "-----BEGIN CERTIFICATE-----", 27) || strlen(cert) >= sizeof(profile.cert)) return;
  Profile next{};
  strlcpy(next.cert, cert, sizeof(next.cert));
  strlcpy(next.token, token, sizeof(next.token));
  strlcpy(next.host, doc["host"] | "", sizeof(next.host));
  strlcpy(next.ip, doc["ip"] | "", sizeof(next.ip));
  Preferences prefs;
  bool ok = prefs.begin("pet-link", false) && prefs.putBytes("profile", &next, sizeof(next)) == sizeof(next);
  prefs.end();
  if (ok) {
    WiFi.persistent(true);
    WiFi.mode(WIFI_STA);
    ok = WiFi.begin(ssid, pass) != WL_CONNECT_FAILED;
  }
  Serial.printf("{\"evt\":\"wifi_saved\",\"ok\":%s}\n", ok ? "true" : "false");
  if (ok) reboot();
}

void poll(void (*handle)(char*, size_t)) {
  if (rebootAt && int32_t(millis() - rebootAt) >= 0) ESP.restart();
  pollScan();
  pollChange();
  if (provision) {
    if (!rebootAt && (WiFi.isConnected() || millis() > 180000)) reboot();
    return;
  }
  // Physical BOOT button, after boot only. Long press deliberately replaces Wi-Fi.
  static uint32_t held = 0;
  if (configured && !rebootAt && millis() > 4000 && digitalRead(0) == LOW) {
    if (!held) held = millis();
  } else if (held) {
    // Reboot only on release: BOOT held through reset selects the ROM loader.
    if (!rebootAt && millis() - held > 6000 && millis() - held < 15000) {
      Preferences prefs;
      if (prefs.begin("pet-link", false) && prefs.putBool("ble", true)) reboot();
      prefs.end();
    }
    held = 0;
  }
  Message* msg;
  if (!inbox || xQueueReceive(inbox, &msg, 0) != pdTRUE) return;
  if (connected && msg->generation == generation) {
    activeGeneration = msg->generation;
    viaWifi = true;
    handle(msg->text, msg->len);
    viaWifi = false;
  }
  free(msg);
}

bool wireless() { return viaWifi; }
bool paired() { return configured; }
int signal() { return configured && WiFi.isConnected() ? WiFi.RSSI() : 0; }
const char* pairingCode() { return code; }
const char* status() {
  if (!configured) return "unpaired";
  if (provision) return "ble";
  if (connected) return "wss";
  return WiFi.isConnected() ? "lan" : "joining";
}

void reply(const char* fmt, ...) {
  Reply r{};
  va_list args;
  va_start(args, fmt);
  int n = vsnprintf(r.text, sizeof(r.text), fmt, args);
  va_end(args);
  if (n < 1 || n >= int(sizeof(r.text))) return;
  if (viaWifi || (connected && activeGeneration == generation && millis() - lastFrame < 3000)) {
    r.generation = activeGeneration;
    xQueueSend(outbox, &r, 0);
  } else Serial.print(r.text);
}
}  // namespace Radio
