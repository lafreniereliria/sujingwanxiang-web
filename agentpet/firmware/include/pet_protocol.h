#pragma once
#include <stdint.h>

#define PET_VERSION "3.6.22"
enum class PetMood : uint8_t {
  IDLE = 0,
  CODING,
  WAITING,
  DONE,
  ERROR,
  PRINTING,
  SLEEPING,
  BURN,
};

struct AgentTaskItem {
  char tool[16];
  char project[28];
  char state[12];
  char summary[48];
  uint32_t elapsed_s;
  bool uncertain;
};

struct AgentUsageItem {
  char name[28];
  float amount;
};

struct PetState {
  char time_str[8] = "--:--";
  char date_str[36] = "--";
  uint8_t weekday = 7;  // Mon = 0, not synced = 7
  PetMood mood = PetMood::IDLE;
  char mood_label[32] = "READY";
  uint32_t alert_id = 0;
  char alert_tool[16] = "";
  char alert_kind[10] = "";
  uint8_t alert_page = 3;
  char bridge_version[12] = "";
  bool ap_stale = false, weather_stale = false;
  int ap_age = -1, weather_age = -1;
  char printer_reason[12] = "";

  // 顶部光弧
  char led_mode[12] = "solid";
  uint32_t led_color = 0xFFF2D6;
  uint8_t led_brightness = 80;

  // 天气
  bool weather_ready = false;
  char city[24] = "Beijing";
  float temp_c = 0.0f;
  char weather_desc[16] = "Clear";
  char weather_icon[8] = "";
  int min_c = 0, max_c = 0, humidity = -1;
  bool has_range = false;

  // AgentPlan 额度卡包
  bool ap_ready = false;
  char ap_tier[10] = "black";
  float ap_raw_quota = 6500.0f;
  float ap_remaining = 0.0f;
  float ap_today = 0.0f;
  float ap_used = 0.0f;
  float ap_quota = 0.0f;
  float ap_quota_rem_pct = 0.0f;
  float ap_period_pct = 0.0f;
  int ap_booster = 0, ap_gap = 0;
  char ap_sync[9] = "";
  char ap_holder[24] = "Token Sponsor";
  int ap_remaining_days = 0;
  char ap_health[10] = "syncing";
  uint8_t ap_agent_count = 0;
  AgentUsageItem ap_agents[3] = {};
  float last_burn_usd = 0.0f;
  uint64_t last_burn_ts = 0;

  // Cursor / Codex 任务
  int agents_running = 0;
  int agents_waiting = 0;
  int agents_done_today = 0;
  uint8_t task_count = 0;
  AgentTaskItem tasks[3] = {};

  // 拓竹 X2D 打印机
  char printer_state[16] = "offline";
  char printer_file[36] = "-";
  int printer_progress = 0;
  int printer_layer = 0;
  int printer_total_layers = 0;
  int printer_eta_min = 0;
  int nozzle_c = -1;
  int bed_c = -1;
  int chamber_c = -1;
  uint32_t ams_rgb[4] = {};
  uint8_t ams_present = 0;
  char materials[4][16] = {};
  int remain[4] = {-1, -1, -1, -1};

  // 本地硬件态
  bool dark_theme = false;
  bool muted = false;
  bool link_live = false;
  bool wireless = false;
  bool paired = false;
  int8_t rssi = 0;
  int8_t battery = -1;
  bool charging = false;
  char pairing_code[13] = {};
};
