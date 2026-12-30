/**
 * AgentPet 3.5 · Warm Cream 主固件入口
 * 硬件: 微雪 ESP32-S3-Touch-LCD-3.5B (QSPI AXS15231B + TCA9554 + WS2812B + 侧键)
 * 通信: Wi-Fi WSS + USB-C CDC 备用；统一 JSON 帧。
 */
#include <Arduino.h>
#include <ArduinoJson.h>
#include <Arduino_GFX_Library.h>
#include <FastLED.h>
#include <driver/rmt.h>
#include "led_arc.h"
#include <Preferences.h>
#include <WiFi.h>
#include <Wire.h>
#include <lvgl.h>

#include "board_pins_35b.h"
#include "board_i2c.h"
#include "sensor_bus.h"
#include "pet_protocol.h"
#include "pet_ota.h"
#include "radio.h"
#include "speaker.h"
#include "ui_manager.h"

#include "side_key.h"
#include "touch_filter.h"
#include "imu_gesture.h"
#include "toy_gravity.h"
// Fixed origin and stride on the AXS15231B. Transfer only the required leading rows.
Arduino_DataBus* bus = new Arduino_ESP32QSPI(
    LCD_QSPI_CS, LCD_QSPI_CLK, LCD_QSPI_D0, LCD_QSPI_D1, LCD_QSPI_D2, LCD_QSPI_D3);
Arduino_AXS15231B* panel = new Arduino_AXS15231B(bus, -1 /* RST via TCA9554 */, 0, false, LCD_WIDTH, LCD_HEIGHT);

CRGB leds[NUM_LEDS];

namespace LedArc {
constexpr auto channel=RMT_CHANNEL_0;
constexpr int blocks=(words+SOC_RMT_MEM_WORDS_PER_CHANNEL-1)/SOC_RMT_MEM_WORDS_PER_CHANNEL;
static_assert(blocks<=SOC_RMT_TX_CANDIDATES_PER_GROUP,"LEDs exceed available S3 TX RAM");
static bool ready=false;
static uint32_t frames=0,errors=0;
static rmt_item32_t frame[words];
static void begin(){
  rmt_config_t config=RMT_DEFAULT_CONFIG_TX(static_cast<gpio_num_t>(PIN_WS2812B),channel);
  config.clk_div=2;
  config.mem_block_num=blocks;
  ready=rmt_config(&config)==ESP_OK;
  if(!ready) ++errors;
}
// Five RGB pixels take 150 us. No ISR/refill or blocking wait in the UI task.
static bool submit(){
  if(!ready || !SensorBus::stripPowered(millis())) return false;
  encode(frame,leds);
  if(rmt_fill_tx_items(channel,frame,words,0)!=ESP_OK || rmt_tx_start(channel,true)!=ESP_OK){
    ++errors;
    return false;
  }
  ++frames;
  return true;
}
} // namespace LedArc

static bool resetLcdViaTca9554() {
  uint8_t cfg, out;
  if (!readReg8(I2C_ADDR_TCA9554, 0x03, cfg) || !readReg8(I2C_ADDR_TCA9554, 0x01, out))
    return false;
  const uint8_t mask = static_cast<uint8_t>(1U << TCA_PIN_LCD_RST);
  const uint8_t outputs = mask | (1U << TCA_PIN_PA_CTRL);
  // 上电先关功放，再拉低 LCD 复位；其他扩展 IO 保持原值。
  out &= ~outputs;
  if (!writeReg8(I2C_ADDR_TCA9554, 0x01, out) ||
      !writeReg8(I2C_ADDR_TCA9554, 0x03, cfg & ~outputs)) return false;
  delay(20);
  if (!writeReg8(I2C_ADDR_TCA9554, 0x01, out | mask)) return false;
  delay(150);
  return true;
}
PetState g_state;
PetUiManager g_ui;
static uint8_t backlight = 100, accessory = 7;
static uint8_t themeMode=0, actualLight=100;
static bool fullRefresh=false;
static uint32_t lastInteraction=0, lastRows=480, totalRows=0, totalFlushMs=0, tones=0;
static TouchFilter touch;
static uint32_t renderedPageChanges=0,pageDrawMs=0;
static uint32_t buttons=0, probeUntil=0;
static bool probeFull=false;
static bool settingsDirty = false;
static uint32_t settingsChanged = 0;

// One atomic, versioned local record. Never write on each clock tick.
static void persistPlan() {
  const auto& plan = g_ui.workday();
  if (!plan.dirty() || PetOTA::busy()) return;
  Preferences prefs;
  bool ok = prefs.begin("agentpet",false);
  if (ok) {
    const auto& record=plan.record();
    Workday::Record check;
    ok = prefs.putBytes("workday",&record,sizeof record)==sizeof record &&
         prefs.getBytes("workday",&check,sizeof check)==sizeof check &&
         memcmp(&check,&record,sizeof record)==0;
    prefs.end();
  }
  g_ui.planSaved(ok);
}

// One NVS value per explicit Save or quick toggle. Never write from the slider.
static bool saveLights(uint32_t value) {
  Preferences prefs;
  if(!value || PetOTA::busy() || !prefs.begin("agentpet",false)) return false;
  const bool ok=prefs.putUInt("lights",value)==sizeof value &&
                prefs.getUInt("lights",0)==value;
  prefs.end();
  return ok;
}

static void persistSettings() {
  persistPlan();
  if (!settingsDirty) return;
  Preferences prefs;
  if (!prefs.begin("agentpet", false)) return;
  settingsDirty = !(prefs.putUChar("brightness", backlight) && prefs.putUChar("accessory", accessory)
                    && prefs.putUChar("themeMode",themeMode) && prefs.putBool("fullRefresh",fullRefresh));
  prefs.end();
}

// Record only timing. Keep the largest phase and worst eye gap across
// heartbeats so back-to-back USB receipts cannot hide a stall.
namespace UiTiming {
enum Phase {Yield=1,SerialRx,Json,Clock,State,Reply,Network,Settings,Power,
            Apply,Keys,Audio,Tilt,Ui,Led,Lvgl,Touch,Display,Flash,WifiState};
static uint32_t started=0,peak=0,worst=0,over100=0,phase=0;
static Phase current=Yield;
static void enter(Phase next){
  const uint32_t end=millis();
  const uint32_t span=end-started;
  if(started && span>peak){phase=unsigned(current);peak=span;}
  started=end;
  current=next;
}
}
static void pollSettings(uint32_t now) {
  static uint32_t networkAt = 0, lastSave = 0;
  UiTiming::enter(UiTiming::Flash);
  if(g_ui.workday().dirty() && now-lastSave>=1000 && !PetOTA::busy() && !Speaker::streaming()) {
    lastSave=now;
    persistPlan();
  }
  if (g_ui.brightness() != backlight || g_ui.accessoryChoice() != accessory ||
      g_ui.themeMode()!=themeMode || g_ui.fullRefresh()!=fullRefresh) {
    backlight = g_ui.brightness();
    accessory = g_ui.accessoryChoice();
    themeMode=g_ui.themeMode();
    fullRefresh=g_ui.fullRefresh();
    settingsChanged = now;
    settingsDirty = true;
  }
  // Night mode still silences notifications. Backlight is always user-set.
  const uint8_t level=backlight;
  if(level!=actualLight) {
    ledcWrite(0,(level*255+50)/100);
    actualLight=level;
  }
  if (settingsDirty && now - settingsChanged > 900 && !PetOTA::busy()) {
    settingsChanged = now;
    persistSettings();
  }
  UiTiming::enter(UiTiming::WifiState);
  if (now - networkAt >= 1000) {
    networkAt = now;
    const int signal = Radio::signal();
    g_ui.networkStatus(signal ? WiFi.SSID().c_str() : "", Radio::route(), signal);
  }
}

static bool canConfigure() {
  return !PetOTA::busy() && !Speaker::playing() && !Radio::busy();
}

static bool scanNetworks() {
  if (!canConfigure()) return false;
  return Radio::scanLocal([](const char* ssid, int rssi, bool done, bool ok) {
    g_ui.networkResult(ssid, rssi, done, ok);
  });
}

static bool connectNetwork(const char* name, const char* password) {
  if (!canConfigure()) return false;
  persistSettings();
  return Radio::joinLocal(name, password);
}

static bool restartDevice() {
  if (!canConfigure()) return false;
  persistSettings();
  ESP.restart();
  return true;
}

static uint8_t loadVolume() {
  Preferences prefs;
  if (!prefs.begin("agentpet", true)) return PetUiManager::defaultVolume;
  const uint8_t level = prefs.isKey("volumePct")
      ? AudioLevel::normalize(prefs.getUChar("volumePct",PetUiManager::defaultVolume))
      : AudioLevel::fromLegacy(prefs.getUChar("volume",100));
  prefs.end();
  return level;
}

static bool saveVolume(uint8_t level) {
  Preferences prefs;
  if (level != AudioLevel::normalize(level) || !prefs.begin("agentpet", false)) return false;
  const bool ok = prefs.putUChar("volumePct", level) == 1 && prefs.getUChar("volumePct", 255) == level;
  prefs.end();
  return ok;
}

static bool previewVolume(uint8_t level) {
  if (g_state.muted || Speaker::playing()) return false;
  Speaker::test(false, level);
  return Speaker::playing();
}

static uint16_t* lv_buf_1 = nullptr;
static bool ui_ready = false;
static bool ui_pending = false;
static uint32_t flush_ms = 0;
static uint32_t flush_count = 0;
// Count eye frames only after the synchronous LCD transfer finishes.
// Exclude intentional pauses (other pages, dialogs, swipes and still poses).
static uint32_t eyeFrameSent=0, eyeAt=0, eyeCount=0, eyeMax=0, eyeSlow=0;
static uint32_t toyFrameSent=0, toyVisible=0, toySentAt=0;

// Gestures run on the UI thread. Only the sensor worker touches the IMU.
static bool imu_valid=false,sensorReady=false;
static uint32_t shakeChanges=0;
static void pollTilt(uint32_t now) {
  using namespace SensorBus;
  if(!sensorReady) return;
  static ShakeGesture shake;
  static uint32_t lastValid=0;
  const bool home=g_ui.currentPage()==0 && !g_ui.night() && !Speaker::streaming();
  const Mode mode=g_ui.modal() || g_ui.scrolling()?Off:home?Home:g_ui.currentPage()==6?Toy:Off;
  const Mode old=requested.load();
  if(old!=mode){
    if(old==Toy) g_ui.setTilt(0,0,false);
    requested.store(mode);
    shake.reset();
    imu_valid=false;
  }
  if(mode==Off) return;
  Tilt t{};
  if(xQueueReceive(tilts,&t,0)!=pdTRUE){
    if(imu_valid && millis()-lastValid>130){
      imu_valid=false;
      shake.reset();
      if(mode==Toy) g_ui.setTilt(0,0,false);
    }
    return;
  }
  now=millis();
  if(!t.valid || t.mode!=mode || now-t.at>100){
    shake.reset();
    // Let a missed packet pass without switching to downward touch gravity.
    // Use the last valid timestamp, never extend the grace with stale data.
    if(mode==Toy && imu_valid && now-lastValid<=130) return;
    if(mode==Toy && imu_valid) g_ui.setTilt(0,0,false);
    imu_valid=false;
    return;
  }
  imu_valid=true;
  lastValid=t.at;
  const float x=t.axes[0]/16384.f, y=t.axes[1]/16384.f, z=t.axes[2]/16384.f;
  if(mode==Toy) {
    const auto g=Gravity::fromSensor(x,y);
    g_ui.setTilt(g.x,g.y,true);
  }
  else if(now-lastInteraction<450) shake.reset();
  else if(shake.feed(t.at,x,y,z)){
    const auto before=g_ui.accessoryIndex();
    g_ui.pet(true);
    if(g_ui.accessoryIndex()!=before) ++shakeChanges;
  }
}

static void lv_touch_read_cb(lv_indev_t* indev, lv_indev_data_t* data) {
  using namespace SensorBus;
  UiTiming::enter(UiTiming::Touch);
  static uint32_t last=0;
  static bool waitLift=false;
  Packet p;
  bool available=sensorReady && xQueueReceive(touches,&p,0)==pdTRUE;
  const uint32_t now=millis();
  // Replay a contiguous burst in sensor time, including the first point and
  // the real lift. A lone stale report after a stalled bus is still rejected.
  const unsigned pending=available ? uxQueueMessagesWaiting(touches) : 0;
  const uint32_t age=available ? now-p.at : 0;
  if(available && age<=240 && age<=80+pending*10){
    int16_t x=0,y=0;
    auto sample=p.ok?touch.decode(p.raw,x,y,LCD_WIDTH,LCD_HEIGHT):TouchFilter::Invalid;
    if(touch.busy() && p.at-last>=100) {waitLift=true;sample=TouchFilter::Invalid;}
    if(waitLift && sample==TouchFilter::Up) waitLift=false;
    if(waitLift && sample==TouchFilter::Down) sample=TouchFilter::Invalid;
    if(sample==TouchFilter::Down) lastInteraction=now;
    if(sample!=TouchFilter::Invalid) last=p.at;
    touch.read(indev,data,p.at,sample,x,y,false,g_ui.keyboardOpen());
  }else if(touch.busy() && now-last>=100){
    waitLift=true;
    touch.read(indev,data,now,TouchFilter::Invalid,0,0,false,g_ui.keyboardOpen());
  }else touch.report(data);
  data->continue_reading=available && uxQueueMessagesWaiting(touches)>0;
  UiTiming::enter(UiTiming::Lvgl);
}

static void lv_flush_cb(lv_display_t* disp, const lv_area_t* area, uint8_t*) {
  UiTiming::enter(UiTiming::Display);
  static int rows=0;
  rows=max(rows,int(area->y2)+1);
  if (lv_display_flush_is_last(disp)) {
    const uint32_t start=millis();
    if(probeUntil && int32_t(probeUntil-start)<=0) probeUntil=0;
    const bool full=probeUntil?probeFull:g_ui.fullRefresh();
    // The lower edge of the toy field lies at row 419. Keep the fixed
    // RAMWR origin even when sending the slightly longer game prefix.
    const bool inGame=g_ui.currentPage()==6 && !g_ui.modal() && !g_ui.scrolling();
    if (!flush_count || full || rows>(inGame?448:360) || rows<=0 || g_ui.scrolling()) rows=LCD_HEIGHT;
    else rows=(rows+3)&~3;
    // Maintain a full window, RAMWR restarts at (0,0). A DIRECT buffer
    // contains the unchanged pixels between all invalidated rectangles.
    panel->startWrite();
    panel->writeAddrWindow(0,0,LCD_WIDTH,LCD_HEIGHT);
    bus->writePixels(lv_buf_1,LCD_WIDTH*rows);
    panel->endWrite();
    flush_ms=millis()-start;
    lastRows=rows;totalRows+=rows;totalFlushMs+=flush_ms;
    ++flush_count;
    if(renderedPageChanges!=g_ui.pageChanges()){
      renderedPageChanges=g_ui.pageChanges();
      pageDrawMs=lv_tick_elaps(g_ui.pageAt());
    }
    const uint32_t toyFrame=g_ui.toyView().frame;
    if(inGame && toyFrame!=toyFrameSent){
      ++toyVisible;
      toySentAt=millis();
    }
    toyFrameSent=toyFrame;
    if(!g_ui.eyesActive()) eyeAt=0;
    else if(eyeFrameSent!=g_ui.eyeFrame()){
      const uint32_t end=millis();
      if(eyeAt){
        const uint32_t gap=end-eyeAt;
        if(gap>eyeMax) eyeMax=gap;
        if(gap>60) ++eyeSlow;
        if(gap>UiTiming::worst) UiTiming::worst=gap;
        if(gap>100) ++UiTiming::over100;
      }
      eyeAt=end;
      ++eyeCount;
    }
    eyeFrameSent=g_ui.eyeFrame();
    rows=0;
  }
  lv_display_flush_ready(disp);
  UiTiming::enter(UiTiming::Lvgl);
}

static uint32_t parseHexColor(const char* hexStr) {
  if (!hexStr || hexStr[0] != '#') return 0xFFF2D6;
  return static_cast<uint32_t>(strtoul(hexStr + 1, nullptr, 16));
}

static PetMood parseMood(const char* m) {
  if (!m) return PetMood::IDLE;
  if (strcmp(m, "error") == 0) return PetMood::ERROR;
  if (strcmp(m, "waiting") == 0) return PetMood::WAITING;
  if (strcmp(m, "burn") == 0) return PetMood::BURN;
  if (strcmp(m, "done") == 0) return PetMood::DONE;
  if (strcmp(m, "coding") == 0) return PetMood::CODING;
  if (strcmp(m, "printing") == 0) return PetMood::PRINTING;
  if (strcmp(m, "sleeping") == 0) return PetMood::SLEEPING;
  return PetMood::IDLE;
}

static void copyDisplayText(char* dst, size_t dstSize, const char* src, const char* fallback) {
  if (!dst || dstSize == 0) return;
  size_t out = 0;
  if (src) {
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(src); *p && out + 1 < dstSize; ++p) {
      if (*p >= 0x20 && *p <= 0x7E) {
        dst[out++] = static_cast<char>(*p);
      } else if (*p >= 0xE4 && *p <= 0xE9 && (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80) {
        if (out + 3 >= dstSize) break;
        memcpy(dst + out, p, 3);
        out += 3;
        p += 2;
      }
    }
  }
  while (out > 0 && dst[out - 1] == ' ') out--;
  dst[out] = '\0';
  if (out == 0 && fallback) {
    strlcpy(dst, fallback, dstSize);
  }
}

static void copyAsciiSafe(char* dst, size_t dstSize, const char* src, const char* fallback) {
  strlcpy(dst, src && *src ? src : fallback, dstSize);
  for (char* p = dst; *p; ++p) {
    if (*p < 0x20 || *p > 0x7E) *p = '?';
  }
}

static uint32_t g_last_rx_ms = 0;
static uint32_t max_gap_ms = 0;
static uint32_t wait_count = 0;

static void pollPower() {
  uint8_t status, charge, percent;
  const bool valid = readReg8(I2C_ADDR_AXP2101, 0x00, status) && (status & 8) &&
                     readReg8(I2C_ADDR_AXP2101, 0x01, charge) &&
                     readReg8(I2C_ADDR_AXP2101, 0xA4, percent) && percent <= 100;
  g_state.battery = valid ? percent : -1;
  g_state.charging = valid && (charge >> 5) == 1;
}

static bool pendingBurn=false;
static uint8_t pendingTone=0;
static bool seenAlert(uint32_t id) {
  static uint32_t recent[16]{};
  static uint8_t slot=0;
  for(uint32_t old: recent) if(old==id) return true;
  recent[slot++%16]=id;
  return false;
}
static void playNotice(uint8_t sound) {
  if(!sound || g_ui.quiet() || g_state.muted || g_ui.modal() ||
     PetOTA::busy() || Speaker::playing() || Radio::busy()) return;
  if(Speaker::notify(sound,g_ui.volume())) ++tones;
}
static void localLight() {
  strlcpy(g_state.led_mode,"solid",sizeof(g_state.led_mode));
  g_state.led_color=0xFFF2D6;
  g_state.led_brightness=32;
}

static void handleJsonFrame(char* line, size_t length) {
  UiTiming::enter(UiTiming::Json);
  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, line, length);
  if (!err && (doc["cmd"] == "ota_start" || doc["cmd"] == "ota_chunk")) {
    PetOTA::handle(doc);
    return;
  }
  if (PetOTA::busy() && !doc["cmd"].isNull()) return;
  // USB diagnostics never change stored values, acknowledge events or synthesize touches.
  if(!err && !Radio::wireless() && doc["cmd"]=="ui_preview") {
    if(doc["workday"].is<bool>()) g_ui.previewPlan(doc["workday"].as<bool>());
    if(doc["trial_next"]|false) g_ui.advancePreview();
    else if(doc["trial_action"].is<const char*>()) g_ui.advancePreview(doc["trial_action"].as<const char*>());
    int page=doc["page"]|0;
    if(page>=1 && page<=8) g_ui.gotoPage(page-1);
    if(doc["full"].is<bool>()) {
      probeFull=doc["full"].as<bool>();
      probeUntil=millis()+120000;
    }
    if(doc["restore"]|false) probeUntil=0;
    return;
  }
  if(!err && !Radio::wireless() && doc["cmd"]=="inspect") {
    const auto* example=g_ui.previewDay();
    Serial.printf("{\"evt\":\"inspect\",\"fw\":\"" PET_VERSION "\",\"manual\":%u,\"water_min\":%u,\"stand_min\":%u,\"trial\":%d,\"example_state\":%d,\"example_due\":%u,\"example_w\":%u,\"example_s\":%u,\"next_water\":%u,\"next_stand\":%u,\"plan_state\":%u,\"plan_due\":%d,\"plan_saved\":%u,\"plan_open\":%u,\"up\":%u,\"heap\":%u,"
      "\"min_heap\":%u,\"stack\":%u,\"link\":%d,\"page\":%d,\"alert\":%u,\"led\":\"%s\","
      "\"night\":%d,\"theme\":%d,\"dim\":%d,\"pwm\":%d,\"tones\":%u,\"notice\":%d,"
      "\"ap_stale\":%d,\"weather_stale\":%d,\"reason\":\"%s\",\"touches\":%u,\"buttons\":%u,"
      "\"pets\":%u,\"blocks\":%u,\"rows\":%u,\"rows_sent\":%u,\"ms_sent\":%u,\"flushes\":%u}\n",
      unsigned(g_ui.workday().plan().manual),unsigned(g_ui.workday().plan().interval[0]),unsigned(g_ui.workday().plan().interval[1]),
      g_ui.trialTime(),example?int(example->phase()):-1,
      example?unsigned(example->due(0) | (example->due(1)<<1)):0U,
      example?unsigned(example->count(0)):0U,example?unsigned(example->count(1)):0U,
      unsigned(g_ui.workday().next(0)),unsigned(g_ui.workday().next(1)),
      unsigned(g_ui.workday().phase()),g_ui.workday().dueKind(),unsigned(!g_ui.workday().dirty()),unsigned(g_ui.planOpen()),
      millis(),ESP.getFreeHeap(),ESP.getMinFreeHeap(),unsigned(uxTaskGetStackHighWaterMark(nullptr)),
      g_state.link_live,g_ui.currentPage()+1,g_ui.activeAlert(),g_state.led_mode,
      g_ui.night(),g_ui.dark(),0,actualLight,tones,g_ui.noticeVisible(),g_state.ap_stale,
      g_state.weather_stale,g_state.printer_reason,touch.raw,buttons,g_ui.pets(),Speaker::blocks(),
      lastRows,totalRows,totalFlushMs,flush_count);
    return;
  }
  if (!err && doc["cmd"] == "wifi_scan") {
    Radio::scan(doc["id"] | 0U);
    return;
  }
  if (!err && (doc["cmd"] == "wifi_setup" || doc["cmd"] == "wifi_change")) {
    Radio::configure(doc);
    memset(line, 0, length);
    return;
  }
  if (!err && doc["cmd"] == "pcm_poll") {
    Speaker::musicStatus(doc["id"] | 0U);
    return;
  }
  if (!err && doc["cmd"] == "pcm") {
    Speaker::musicPacket(doc["id"] | 0U, doc["seq"] | UINT32_MAX,
                         doc["data"].as<const char*>(), doc["last"] | false);
    return;
  }
  if (!err && doc["cmd"] == "pcm_stop") {
    Speaker::stopMusic(doc["id"] | 0U);
    return;
  }
  if (!err && doc["cmd"] == "speaker_test") {
    Speaker::test(g_state.muted, g_ui.volume());
    return;  // 独立诊断命令不覆盖天气、额度或刷新 USB 心跳。
  }
  if (err || !doc["time_str"].is<const char*>() || !doc["mood"].is<const char*>()) {
    Radio::reply("{\"evt\":\"rx_err\",\"len\":%u,\"err\":\"%s\"}\n",
                  static_cast<unsigned>(length), err ? err.c_str() : "InvalidFrame");
    return;
  }

  const uint32_t now = millis();
  const uint32_t gap_ms = g_last_rx_ms ? now - g_last_rx_ms : 0;
  Radio::macHint(doc["mac_ip"] | "");
  if (gap_ms > max_gap_ms) max_gap_ms = gap_ms;
  g_last_rx_ms = now;
  g_state.link_live = true;
  g_state.wireless = Radio::wireless();
  g_state.rssi = Radio::signal();
  UiTiming::enter(UiTiming::Clock);
  const time_t ts = doc["ts"] | 0UL;
  if (ts > 1700000000 && labs(ts - time(nullptr)) > 2) {
    timeval tv{ts, 0};
    settimeofday(&tv, nullptr);
  }

  UiTiming::enter(UiTiming::State);
  copyAsciiSafe(g_state.time_str, sizeof(g_state.time_str), doc["time_str"], "--:--");
  copyAsciiSafe(g_state.date_str, sizeof(g_state.date_str), doc["date_str"], "--");
  g_state.weekday = doc["weekday"] | 7;
  g_state.mood = parseMood(doc["mood"]);
  copyAsciiSafe(g_state.mood_label, sizeof(g_state.mood_label), doc["mood_label"] | "IDLE", "IDLE");

  copyAsciiSafe(g_state.led_mode, sizeof(g_state.led_mode), doc["led"]["mode"] | "solid", "solid");
  g_state.led_color = parseHexColor(doc["led"]["color"] | "#FFF2D6");
  g_state.led_brightness = doc["led"]["brightness"] | 80;

  copyAsciiSafe(g_state.bridge_version,sizeof g_state.bridge_version,doc["bridge"],"");
  g_state.alert_id=doc["alert"]["event"]|0U;
  g_state.alert_page=doc["alert"]["page"]|3;
  copyAsciiSafe(g_state.alert_tool,sizeof g_state.alert_tool,doc["alert"]["tool"],"Agent");
  copyAsciiSafe(g_state.alert_kind,sizeof g_state.alert_kind,doc["alert"]["kind"],"");
  if(!g_state.alert_id) pendingTone=0;
  else if(!seenAlert(g_state.alert_id)) {
    const char* sound=doc["sound"]|"none";
    pendingTone=(doc["alert"]["age"]|99)>=5?0:!strcmp(sound,"attention")?1:
                !strcmp(sound,"error")?2:!strcmp(sound,"done")?3:0;
  }
  g_state.weather_stale=doc["weather"]["stale"]|false;
  g_state.weather_age=doc["weather"]["age_s"]|-1;
  g_state.weather_ready = g_state.weather_stale || (doc["weather"]["live"] | doc["weather"]["temp_c"].is<float>());
  copyDisplayText(g_state.city, sizeof(g_state.city), doc["weather"]["city"], "Local");
  g_state.temp_c = doc["weather"]["temp_c"] | 0.0f;
  copyDisplayText(g_state.weather_desc, sizeof(g_state.weather_desc), doc["weather"]["desc"], "--");
  copyAsciiSafe(g_state.weather_icon, sizeof(g_state.weather_icon), doc["weather"]["icon"], "");
  g_state.has_range = doc["weather"]["min_c"].is<float>() && doc["weather"]["max_c"].is<float>();
  g_state.min_c = lroundf(doc["weather"]["min_c"] | 0.0f);
  g_state.max_c = lroundf(doc["weather"]["max_c"] | 0.0f);
  g_state.humidity = doc["weather"]["humidity"] | -1;

  // AgentPlan 额度卡包
  JsonObject ap = doc["agent_plan"];
  g_state.ap_stale=ap["stale"]|false;
  g_state.ap_age=ap["age_s"]|-1;
  g_state.ap_ready = g_state.ap_stale || (ap["live"] | ap["remaining_amount"].is<float>());
  if (!ap.isNull()) {
    copyAsciiSafe(g_state.ap_tier, sizeof(g_state.ap_tier), ap["tier"] | "black", "black");
    g_state.ap_raw_quota = ap["raw_quota"] | 6500.0f;
    g_state.ap_remaining = ap["remaining_amount"] | 0.0f;
    g_state.ap_today = ap["today_amount"] | 0.0f;
    g_state.ap_used = ap["used_amount"] | 0.0f;
    g_state.ap_quota = ap["quota_amount"] | 0.0f;
    g_state.ap_quota_rem_pct = ap["quota_rem_pct"] | 0.0f;
    g_state.ap_period_pct = ap["period_rem_pct"] | 0.0f;
    g_state.ap_booster = ap["booster_remaining"] | 0;
    g_state.ap_gap = ap["projected_gap"] | 0;
    copyAsciiSafe(g_state.ap_sync, sizeof(g_state.ap_sync), ap["updated_at"], "");
    copyDisplayText(g_state.ap_holder, sizeof(g_state.ap_holder), ap["holder"], "Token Sponsor");
    g_state.ap_remaining_days = ap["remaining_days"] | 0;
    copyAsciiSafe(g_state.ap_health, sizeof(g_state.ap_health), ap["health"] | "ok", "ok");

    JsonArray ag = ap["agents"];
    g_state.ap_agent_count = min<uint8_t>(3, ag.size());
    for (uint8_t i = 0; i < g_state.ap_agent_count; ++i) {
      copyDisplayText(g_state.ap_agents[i].name, sizeof(g_state.ap_agents[i].name), ag[i]["name"], "-");
      g_state.ap_agents[i].amount = ag[i]["amount"] | 0.0f;
    }

    uint64_t bts = ap["burn_event"]["ts"] | 0ULL;
    if (bts > g_state.last_burn_ts) {
      g_state.last_burn_ts = bts;
      g_state.last_burn_usd = ap["burn_event"]["amount"] | 0.0f;
      pendingBurn=g_state.ap_ready && !g_state.ap_stale && g_state.mood==PetMood::BURN && !g_state.alert_id;
    }
  }

  // Cursor / Codex 任务
  g_state.agents_running = doc["agents"]["running"] | 0;
  g_state.agents_waiting = doc["agents"]["waiting"] | 0;
  g_state.agents_done_today = doc["agents"]["done_today"] | 0;
  JsonArray items = doc["agents"]["items"];
  g_state.task_count = min<uint8_t>(3, items.size());
  for (uint8_t i = 0; i < g_state.task_count; ++i) {
    copyAsciiSafe(g_state.tasks[i].tool, sizeof(g_state.tasks[i].tool), items[i]["tool"] | "Agent", "Agent");
    copyDisplayText(g_state.tasks[i].project, sizeof(g_state.tasks[i].project), items[i]["project"], "ws");
    copyAsciiSafe(g_state.tasks[i].state, sizeof(g_state.tasks[i].state), items[i]["state"] | "running", "running");
    copyDisplayText(g_state.tasks[i].summary, sizeof(g_state.tasks[i].summary), items[i]["summary"], "Active");
    g_state.tasks[i].uncertain=items[i]["uncertain"]|false;
    g_state.tasks[i].elapsed_s = items[i]["elapsed_s"] | 0U;
  }

  // 拓竹 X2D
  copyAsciiSafe(g_state.printer_reason,sizeof g_state.printer_reason,doc["printer"]["reason"],"");
  copyAsciiSafe(g_state.printer_state, sizeof(g_state.printer_state), doc["printer"]["state"] | "idle", "idle");
  copyDisplayText(g_state.printer_file, sizeof(g_state.printer_file), doc["printer"]["file"], "-");
  g_state.ams_present = 0;
  for (int i = 0; i < 4; ++i) {
    copyDisplayText(g_state.materials[i], sizeof(g_state.materials[i]), doc["printer"]["materials"][i], "");
    g_state.remain[i] = doc["printer"]["remain"][i] | -1;
    const char* color = doc["printer"]["ams"][i] | "";
    if (*color != '#' || strlen(color) != 7 || strspn(color + 1, "0123456789abcdefABCDEF") != 6) continue;
    g_state.ams_rgb[i] = parseHexColor(color);
    g_state.ams_present |= 1U << i;
  }
  g_state.printer_progress = doc["printer"]["progress"] | 0;
  g_state.printer_layer = doc["printer"]["layer"] | 0;
  g_state.printer_total_layers = doc["printer"]["total_layers"] | 0;
  g_state.printer_eta_min = doc["printer"]["eta_min"] | 0;
  g_state.nozzle_c = doc["printer"]["nozzle_c"] | -1;
  g_state.bed_c = doc["printer"]["bed_c"] | -1;
  g_state.chamber_c = doc["printer"]["chamber_c"] | -1;

  ui_pending = true;
  UiTiming::enter(UiTiming::Reply);
  // Only the game screen on USB reports its on-screen force and centroid.
  char toyReport[112]={};
  if(!g_state.wireless && g_ui.currentPage()==6){
    const auto v=g_ui.toyView();
    snprintf(toyReport,sizeof(toyReport),"\"toy\":[%d,%d,%d,%d],\"roll\":[%u,%u,%u,%u,%d],",
             v.fx,v.fy,v.cx,v.cy,toyVisible,toySentAt,v.turns,v.drops,g_ui.toyTheme());
  }
  const auto& audio = Speaker::diagnostics();
  Radio::reply("{\"evt\":\"rx_ok\",\"fw\":\"" PET_VERSION "\",\"pcm_slots\":32,\"theme\":%u,\"dark\":%u,\"theme_saved\":%u,\"theme_changes\":%u,\"touches\":%u,"
                "\"presses\":%u,\"releases\":%u,\"ff\":%u,\"bad\":%u,\"multi\":%u,\"held\":%u,\"style\":%u,\"choice\":%u,\"style_changes\":%u,\"style_saved\":%u,\"plan_open\":%u,\"plan_saved\":%u,\"rows\":%u,\"rows_sent\":%u,\"ms_sent\":%u,\"tones\":%u,\"uptime\":%u,\"time\":\"%s\",\"temp\":%.1f,\"ap\":%.2f,"
                "\"gap_ms\":%u,\"max_gap_ms\":%u,\"waits\":%u,\"page\":%u,"
                "\"changes\":%u,\"snap_ms\":%u,\"swipe\":[%u,%d],\"flush_ms\":%u,\"flushes\":%u,\"eye\":[%u,%u,%u],\"arc\":[%u,%u],\"strip\":[%u,%u,%u],\"mic_gain\":%u,\"led\":[%u,%u,%u,%u,%u,%u,%u],\"lag\":[%u,%u,%u,%u],\"bus\":[%u,%u,%u,%u,%u,%u],\"tilt\":[%u,%u,%u,0],"
                "\"motion\":[%u,%u,%u,%u,%u],\"shake\":%u,%s"
                "\"via\":\"%s\",\"wifi\":\"%s\",\"route\":\"%s\",\"rssi\":%d,\"battery\":%d,\"charging\":%s,"
                "\"audio\":[\"%s\",%u,%u,%d,%u,%u],"
                "\"light\":%u,\"pwm\":%u,\"night\":%u,\"pulls\":%u,\"burn\":%u,\"imu\":%u,\"volume\":%u,\"volume_open\":%s,\"music\":%s,\"muted\":%s}\n",
                unsigned(g_ui.themeMode()),unsigned(g_ui.dark()),
                unsigned(!settingsDirty && themeMode==g_ui.themeMode()),g_ui.themeChanges(),touch.raw,
                touch.accepted,touch.releases,touch.idleFF,touch.invalid,touch.multi,unsigned(touch.busy()),
                unsigned(g_ui.accessoryIndex()),unsigned(g_ui.accessoryChoice()),
                g_ui.accessoryChanges(),unsigned(!settingsDirty && accessory==g_ui.accessoryChoice()),
                unsigned(g_ui.planOpen()),unsigned(!g_ui.workday().dirty()),
                lastRows,totalRows,totalFlushMs,tones,now,g_state.time_str, g_state.temp_c, g_state.ap_remaining, gap_ms, max_gap_ms,
                wait_count, g_ui.currentPage() + 1, g_ui.pageChanges(), pageDrawMs, g_ui.swipeCount(), g_ui.lastSwipe(),
                flush_ms, flush_count, eyeCount, eyeMax, eyeSlow, LedArc::frames, LedArc::errors, unsigned(NUM_LEDS), unsigned(Speaker::meterSource()), unsigned(g_ui.activeLights(millis()).mode), unsigned(Speaker::meterGainDB()),
                unsigned(SensorBus::stripPowered(millis())),unsigned(g_ui.ledEnabled()),
                unsigned(g_ui.savedLights().mode),unsigned(g_ui.savedLights().color),
                unsigned(g_ui.savedLights().speed),unsigned(g_ui.savedLights().brightness),
                unsigned(g_ui.lightTest(millis())),
                UiTiming::phase,UiTiming::peak,UiTiming::worst,UiTiming::over100,
                unsigned(sensorReady),SensorBus::peak.load(),SensorBus::faults.load(),SensorBus::dropped.load(),
                SensorBus::restarts.load(),SensorBus::lastError.load(),
                SensorBus::tiltReads.load(),SensorBus::tiltFaults.load(),SensorBus::tiltPeak.load(),
                SensorBus::rejected.load(),SensorBus::resyncs.load(),SensorBus::sampleGap.load(),
                SensorBus::crossings.load(),SensorBus::badRegister.load(),shakeChanges,toyReport,
                g_state.wireless ? "wifi" : "usb", Radio::status(), Radio::route(),
                g_state.rssi, g_state.battery, g_state.charging ? "true" : "false",
                audio.result, audio.frames, unsigned(audio.paOff), audio.driverError, audio.dmaFree, audio.attempts,
                actualLight, unsigned(ledcRead(0)), unsigned(g_ui.night()), g_ui.settingsPulls(), g_ui.burnVisible() ? 1U : 0U, imu_valid ? 2U : SensorBus::present.load() ? 1U : 0U,
                g_ui.playbackVolume(), g_ui.volumeOpen() ? "true" : "false",
                Speaker::streaming() ? "true" : "false", g_state.muted ? "true" : "false");
  eyeMax=0;
}

static void pollSerial() {
  static char line[4096];
  static size_t used = 0;
  // After a redraw, drain up to three already queued music packets. Stop
  // at the first line boundary after 6 ms, keeping touch and I2S responsive.
  const uint32_t started=micros();
  int packets=Speaker::streaming()?3:1;
  int budget = Serial.available();
  while (budget-- > 0) {
    const int c = Serial.read();
    if (c < 0) break;
    if (c == '\n') {
      if (used == sizeof(line)) Serial.println("{\"evt\":\"rx_err\",\"err\":\"TooLong\"}");
      else if (used) handleJsonFrame(line, used);
      used = 0;
      if(--packets==0 || !Speaker::streaming() || micros()-started>=6000) break;
      continue;
    }
    if (used < sizeof(line)) line[used++] = static_cast<char>(c);
  }
}

// Keep automatic task/notification/music behavior in its own mode. A heartbeat
// can update the bridge state, but never overwrites local mode or palette.
static void automaticLights(CRGB (&out)[NUM_LEDS]) {
  if(Speaker::streaming() && g_ui.motionEnabled() && !g_state.muted &&
     !g_ui.activeAlert() && !g_ui.quiet()) {
    const auto* bins=Speaker::spectrum();
    for(int i=0;i<NUM_LEDS;++i)
      out[i]=CHSV(128-i*108/NUM_LEDS,188,bins[i*12/NUM_LEDS]/2);
    return;
  }
  uint8_t scale=g_state.led_brightness;
  if(!strcmp(g_state.led_mode,"off")) scale=0;
  else if(!strcmp(g_state.led_mode,"breathe")) scale=beatsin8(22,35,scale);
  else if(!strcmp(g_state.led_mode,"pulse")) scale=beatsin8(55,50,scale);
  else if(!strcmp(g_state.led_mode,"flame")) scale=beatsin8(120,120,255);
  CRGB c(g_state.led_color);
  c.nscale8(scale);
  fill_solid(out,NUM_LEDS,c);
}

static void updateLedArc() {
  static_assert(NUM_LEDS==LedFx::count,"Lighting panel and strip must match");
  static bool sent=false;
  static uint32_t last=0;
  const uint32_t now=millis();
  const bool powered=SensorBus::stripPowered(now);
  g_ui.lightPower(powered);
  Speaker::pollMeter(!PetOTA::busy() && g_ui.meterRequested(now),g_ui.activeLights(now).speed);
  g_ui.meterState(Speaker::meterSource(),Speaker::meterLevel(),Speaker::meterBand());
  if(!powered){sent=false;return;} // Even a zero-color packet has high pulses.
  if(now-last<33) return;
  last=now;
  CRGB next[NUM_LEDS];
  fill_solid(next,NUM_LEDS,CRGB::Black);
  if(g_ui.allowLights(now)) {
    const auto& cfg=g_ui.activeLights(now);
    if(cfg.mode==LedFx::Auto && !g_ui.lightTest(now)) automaticLights(next);
    else for(unsigned i=0;i<NUM_LEDS;++i){
      next[i]=CRGB(cfg.mode==LedFx::Mic ?
        MeterLights::pixel(Speaker::meterLevel(),Speaker::meterBand(),i):
        LedFx::pixel(cfg,g_ui.lightElapsed(now),i));
    }
    const unsigned cap=LedFx::limit(cfg.brightness);
    for(auto& c:next){
      c.r=(c.r*cap+127)/255;
      c.g=(c.g*cap+127)/255;
      c.b=(c.b*cap+127)/255;
    }
  }
  LedArc::budget(next);
  bool changed=!sent;
  for(int i=0;i<NUM_LEDS;++i){
    if(next[i]!=leds[i]) changed=true;
    leds[i]=next[i];
  }
  if(changed) sent=LedArc::submit();
}

static void pollSideButton() {
  static SideKey side;
  static PetUiManager::SideTarget target{};
  const bool pressed=digitalRead(PIN_SIDE_BTN)==LOW;
  uint32_t now=millis();
  if(pressed) lastInteraction=now;
  const bool wasDown=side.down;
  const auto action=side.sample(now,pressed);
  if(!wasDown && side.down) {
    target=g_ui.sideTarget();
  }
  if(touch.busy()) target.blocked=true;
  switch(action) {
    case SideKey::Single: ++buttons;if(target.matches(g_ui.sideTarget())) g_ui.sideClick();break;
    case SideKey::Double: ++buttons;g_state.muted=!g_state.muted;ui_pending=true;break;
    case SideKey::Hold: ++buttons;if(target.matches(g_ui.sideTarget())) g_ui.sideHold();break;
    default: break;
  }
}

void setup() {
  Serial.setRxBufferSize(14336);  // 3 x 2.8 KiB PCM + 4 KiB state + short probes
  Serial.setTxBufferSize(1024);
  Serial.setTxTimeoutMs(10);
  Serial.begin(115200);
  delay(800);  // 等待 USB CDC 枚举完成便于串口查看开机日志
  Serial.println("\n=== AgentPet 3.5B Booting ===");
  Serial.printf("[AgentPet] PSRAM: %u bytes, Free Heap: %u bytes\n", ESP.getPsramSize(), ESP.getFreeHeap());

  uint32_t lightConfig=0;
  pinMode(PIN_SIDE_BTN, INPUT_PULLUP);
  pinMode(0, INPUT_PULLUP);
  Preferences prefs;
  if (prefs.begin("agentpet", true)) {
    lightConfig=prefs.getUInt("lights",0);
    backlight = prefs.getUChar("brightness", 100);
    accessory = prefs.getUChar("accessory", 7);
    Workday::Record day;
    Workday::Previous previous;
    const size_t size=prefs.getBytesLength("workday");
    if(size==sizeof day && prefs.getBytes("workday",&day,sizeof day)==sizeof day) g_ui.restoreDay(day);
    else if(size==sizeof previous && prefs.getBytes("workday",&previous,sizeof previous)==sizeof previous)
      g_ui.upgradeDay(previous);
    themeMode = prefs.getUChar("themeMode",0);
    fullRefresh = prefs.getBool("fullRefresh",false);
    prefs.end();
  }
  if (backlight < 10 || backlight > 100) backlight = 100;
  ledcSetup(0, 12000, 8);
  ledcAttachPin(LCD_BL_PIN, 0);
  actualLight=backlight;
  ledcWrite(0, (backlight * 255 + 50) / 100);

  // 通过 TCA9554 I2C 扩展芯片复位 AXS15231B 屏幕
  if(!SensorBus::startBus()) SensorBus::recover();
  if (resetLcdViaTca9554()) {
    Serial.println("[AgentPet] TCA9554 OK, LCD/Touch reset pulsed.");
  } else {
    Serial.println("[AgentPet] WARN: TCA9554 not responding at 0x20");
  }

  if (!panel->begin()) {
    Serial.println("[AgentPet] ERROR: panel init failed!");
    return;
  }

  // 初始化 WS2812B 顶部柔光灯带
  LedArc::begin();

  // 初始化 LVGL 9 (使用 8MB PSRAM 整屏缓冲)
  lv_init();
  // Same 224 KiB LVGL budget, with 80 KiB shifted out of internal SRAM.
  static_assert(LV_MEM_SIZE == 48 * 1024U, "Unexpected S3 LVGL SRAM pool");
  constexpr size_t extraBytes = LV_MEM_POOL_EXPAND_SIZE;
  static_assert(LV_MEM_SIZE + extraBytes == 224 * 1024U, "Unexpected LVGL budget");
  void* extra = ps_malloc(extraBytes);
  if (!extra || !lv_mem_add_pool(extra, extraBytes)) {
    Serial.println("[AgentPet] ERROR: LVGL PSRAM pool unavailable");
    return;
  }
  lv_tick_set_cb([]() -> uint32_t { return millis(); });

  lv_display_t* disp = lv_display_create(LCD_WIDTH, LCD_HEIGHT);
  const size_t buf_bytes = LCD_WIDTH * LCD_HEIGHT * sizeof(uint16_t);
  lv_buf_1 = static_cast<uint16_t*>(ps_malloc(buf_bytes));
  if (!lv_buf_1) {
    Serial.println("[AgentPet] ERROR: ps_malloc failed!");
    return;
  }
  lv_display_set_buffers(disp, lv_buf_1, nullptr, buf_bytes, LV_DISPLAY_RENDER_MODE_DIRECT);
  lv_display_set_flush_cb(disp, lv_flush_cb);

  // 注册 AXS15231B 电容触控输入设备
  lv_indev_t* indev = lv_indev_create();
  lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(indev, lv_touch_read_cb);
  touch.attach(indev);

  g_ui.init(loadVolume(), previewVolume, saveVolume);
  g_ui.configureLights(lightConfig, saveLights);
  g_ui.setThemeMode(themeMode);
  g_ui.setFullRefresh(fullRefresh);
  g_ui.configureSettings({scanNetworks, connectNetwork, restartDevice}, backlight, accessory);
  pollPower();
  sensorReady=SensorBus::begin();
  if(!sensorReady) Serial.println("[AgentPet] Sensor task could not start");
  Radio::begin();
  g_state.paired = Radio::paired();
  strlcpy(g_state.pairing_code, Radio::pairingCode(), sizeof(g_state.pairing_code));
  g_ui.applyState(g_state);
  ui_ready = true;
  Serial.println("[AgentPet] UI ready! Swipe horizontally to switch pages.");
}

void loop() {
  if (!ui_ready) {
    delay(100);
    return;
  }
  UiTiming::enter(UiTiming::SerialRx);
  pollSerial();
  UiTiming::enter(UiTiming::Network);
  Radio::poll(handleJsonFrame);
  PetOTA::poll();

  // 超过 6 秒未收到 Mac Bridge 心跳时更新顶部状态
  const uint32_t now = millis();
  UiTiming::enter(UiTiming::Settings);
  pollSettings(now);
  if (g_state.link_live && (now - g_last_rx_ms) > 6000) {
    g_state.link_live = false;
    g_state.task_count = g_state.agents_running = g_state.agents_waiting = 0;
    g_state.mood = PetMood::IDLE;
    localLight();
    pendingTone=0;
    pendingBurn=false;
    g_state.alert_id=0;
    g_state.weather_ready=g_state.ap_ready=g_state.weather_stale=g_state.ap_stale=false;
    g_state.weather_age=g_state.ap_age=-1;
    strlcpy(g_state.printer_state,"offline",sizeof g_state.printer_state);
    g_state.printer_reason[0]=0;
    g_state.ams_present=0;
    g_state.bridge_version[0]=0;
    ++wait_count;
    ui_pending = true;
  }
  UiTiming::enter(UiTiming::Power);
  SensorBus::Battery battery;
  if(sensorReady && xQueueReceive(SensorBus::power,&battery,0)==pdTRUE){
    g_state.battery=battery.level;
    g_state.charging=battery.charging;
  }
  static uint32_t lastPower = 0;
  if (now - lastPower >= 5000) {
    lastPower = now;
    if (!g_state.link_live) {
      g_state.rssi = Radio::signal();
      const time_t local = time(nullptr) + 8 * 3600;
      if (local > 1700000000) {
        struct tm dt;
        gmtime_r(&local, &dt);
        strftime(g_state.time_str, sizeof(g_state.time_str), "%H:%M", &dt);
        strftime(g_state.date_str, sizeof(g_state.date_str), "%Y-%m-%d", &dt);
        g_state.weekday = (dt.tm_wday + 6) % 7;
        g_state.mood = (dt.tm_hour < 7 || (dt.tm_hour == 7 && dt.tm_min < 30) ||
                        (dt.tm_hour == 23 && dt.tm_min >= 30)) ? PetMood::SLEEPING : PetMood::IDLE;
      }
      ui_pending = true;
    }
  }

  UiTiming::enter(UiTiming::Apply);
  const bool scrolling = g_ui.scrolling();
  if (ui_pending && (!scrolling || !g_state.link_live)) {
    g_ui.applyState(g_state);
    if (pendingBurn && g_state.mood==PetMood::BURN) g_ui.showBurnToast(g_state.last_burn_usd);
    pendingBurn=false;
    if(g_ui.activeAlert()) playNotice(pendingTone);
    pendingTone=0;
    ui_pending = false;
  }

  UiTiming::enter(UiTiming::Keys);
  pollSideButton();
  if (g_ui.takeMuteToggle()) {
    g_state.muted = !g_state.muted;
    ui_pending = true;
  }
  UiTiming::enter(UiTiming::Audio);
  Speaker::poll(g_state.muted, g_ui.playbackVolume());
  g_ui.setPlaying(Speaker::playing(), Speaker::streaming());
  UiTiming::enter(UiTiming::Tilt);
  pollTilt(now);
  if(Speaker::streaming()) g_ui.audioMeter(Speaker::spectrum());
  // UI events can set timestamps during applyState or a key/IMU action.
  // Read the tick afterwards to avoid unsigned underflow on that same iteration.
  UiTiming::enter(UiTiming::Ui);
  g_ui.tick(lv_tick_get());
  if(uint32_t ack=g_ui.takeAck()) {
    localLight();
    Radio::reply("{\"evt\":\"ack\",\"id\":%u}\n",ack);
  }
  const bool finished=g_ui.takeFinish(), health=g_ui.takeHealthTone();
  if(!g_ui.activeAlert() && (finished || health)) playNotice(4);
  if(g_ui.infoOpen()) g_ui.diagnostics(g_last_rx_ms?(now-g_last_rx_ms)/1000:UINT32_MAX,flush_ms,lastRows);
  UiTiming::enter(UiTiming::Led);
  updateLedArc();
  UiTiming::enter(UiTiming::Lvgl);
  const uint32_t next = lv_timer_handler();
  UiTiming::enter(UiTiming::Yield);
  delay(Speaker::streaming() ? 1 : (next < 1 ? 1 : (next > 4 ? 4 : next)));
}
