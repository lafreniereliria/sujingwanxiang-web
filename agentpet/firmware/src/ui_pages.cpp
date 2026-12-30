#include "ui_manager.h"
#include "ui_widgets.h"
#include "generated/weather_icons.inc"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cctype>
#include <initializer_list>

using namespace Widgets;

static constexpr uint32_t green = 0x269C78, orange = 0xE68B23, blue = 0x408FD9;

// Trim at UTF-8 boundaries. LV_LABEL_LONG_DOT mutates the label's text, so it
// would cause a redraw on every heartbeat, even for an unchanged task.
void Widgets::fitLine(lv_obj_t* label, const char* value, int width) {
  auto* font = lv_obj_get_style_text_font(label, 0);
  size_t n = strlen(value);
  if (lv_text_get_width(value, n, font, 0) <= width) {
    updateLabel(label, value);
    return;
  }
  char buf[128];
  if (n > sizeof(buf) - 4) n = sizeof(buf) - 4;
  const int limit = width - lv_text_get_width("...", 3, font, 0);
  while (n && ((value[n] & 0xc0) == 0x80 || lv_text_get_width(value, n, font, 0) > limit)) --n;
  memcpy(buf, value, n);
  memcpy(buf + n, "...", 4);
  updateLabel(label, buf);
}

lv_obj_t* Widgets::track(lv_obj_t* p, int x, int y, int w, uint32_t color) {
  auto* bar = lv_bar_create(p);
  lv_obj_set_size(bar, w, 6);
  lv_obj_set_pos(bar, x, y);
  updateBackground(bar, 0x888888);
  lv_obj_set_style_bg_opa(bar, 50, 0);
  lv_obj_set_style_bg_color(bar, hex(color), LV_PART_INDICATOR);
  return bar;
}

void Widgets::progress(lv_obj_t* bar, int pct) {
  pct = pct < 0 ? 0 : pct > 100 ? 100 : pct;
  if (lv_bar_get_value(bar) != pct) lv_bar_set_value(bar, pct, LV_ANIM_OFF);
}

lv_obj_t* PetUiManager::surface(lv_obj_t* p, int x, int y, int w, int h, int r) {
  auto* obj = box(p, x, y, w, h, r);
  lv_obj_add_style(obj, &surface_style_, 0);
  return obj;
}

lv_obj_t* PetUiManager::secondary(lv_obj_t* p, const char* text, int x, int y, lv_align_t align) {
  auto* obj = caption(p, text, x, y, &smallFont, align);
  lv_obj_add_style(obj, &secondary_style_, 0);
  return obj;
}

lv_obj_t* PetUiManager::heading(lv_obj_t* page, const char* title, const char* status) {
  caption(page, title, 14, 10, &titleFont);
  return secondary(page, status, -14, 11, LV_ALIGN_TOP_RIGHT);
}

static lv_obj_t* ring(lv_obj_t* p, int x, int y, int d, int thick, uint32_t color) {
  auto* arc = lv_arc_create(p);
  lv_obj_remove_style_all(arc);
  lv_obj_clear_flag(arc, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_size(arc, d, d);
  lv_obj_set_pos(arc, x, y);
  lv_arc_set_rotation(arc, 270);
  lv_arc_set_bg_angles(arc, 0, 360);
  lv_arc_set_range(arc, 0, 100);
  for (auto part : {LV_PART_MAIN, LV_PART_INDICATOR}) {
    lv_obj_set_style_arc_width(arc, thick, part);
    lv_obj_set_style_arc_rounded(arc, true, part);
  }
  lv_obj_set_style_arc_color(arc, hex(0x888888), 0);
  lv_obj_set_style_arc_opa(arc, 50, 0);
  lv_obj_set_style_arc_color(arc, hex(color), LV_PART_INDICATOR);
  lv_arc_set_value(arc, 0);
  return arc;
}

static void setRing(lv_obj_t* arc, int pct) {
  if (lv_arc_get_value(arc) != pct) lv_arc_set_value(arc, pct);
}

void PetUiManager::buildPage2AgentPlan(lv_obj_t* page) {
  auto& a = plan_;
  auto* card = a.card = box(page, 14, 6, 292, 150, 18);
  lv_obj_set_style_border_color(card, hex(0x877144), 0);
  lv_obj_set_style_border_width(card, 1, 0);
  textColor(card, 0xFFFFFF);
  caption(card, "AgentPlan", 15, 13, &bodyFont);
  a.tier = caption(card, "", -14, 11, &smallFont, LV_ALIGN_TOP_RIGHT);
  lv_obj_set_style_pad_hor(a.tier, 8, 0);
  lv_obj_set_style_pad_ver(a.tier, 3, 0);
  lv_obj_set_style_radius(a.tier, 12, 0);
  updateBackground(a.tier, 0xFFFFFF);
  lv_obj_set_style_bg_opa(a.tier, 40, 0);
  textColor(caption(card, "REMAINING BALANCE", 15, 46), 0xCDD2DC);
  a.balance = caption(card, "--", 14, 64, &balanceFont);
  auto* chip = box(card, 242, 63, 32, 24, 5);
  gradient(chip, 0xF8DC88, 0xC99129);
  auto* inset = box(chip, 7, 5, 18, 14, 3);
  lv_obj_set_style_bg_opa(inset, 0, 0);
  lv_obj_set_style_border_width(inset, 1, 0);
  lv_obj_set_style_border_color(inset, hex(0x90651A), 0);
  updateBackground(box(card, 15, 109, 260, 1, 0), 0x676B74);
  a.holder = caption(card, "", 15, 120);
  a.period = caption(card, "", -15, 120, &smallFont, LV_ALIGN_TOP_RIGHT);

  auto* receipt = a.receipt = box(page, 14, 166, 292, 254, 15);
  a.outer = ring(receipt, 12, 26, 66, 7, green);
  a.inner = ring(receipt, 22, 36, 46, 2, 0x8D8984);
  a.percent = caption(a.inner, "", 0, 0, &smallFont, LV_ALIGN_CENTER);
  const char* metrics[] = {"今日花费", "本月已用", "本期基础额", "月末预测"};
  for (int i = 0; i < 4; ++i) {
    const int x = 89 + 98 * (i % 2), y = 15 + 47 * (i / 2);
    secondary(receipt, metrics[i], x, y);
    a.metrics[i] = caption(receipt, "", x, y + 18, &titleFont);
  }
  textColor(a.metrics[0], orange);
  auto* divider = box(receipt, 13, 111, 266, 1, 0);
  updateBackground(divider, 0x888888);
  lv_obj_set_style_bg_opa(divider, 80, 0);
  caption(receipt, "本月工具消耗明细", 13, 125, &titleFont);
  a.sync = secondary(receipt, "", -13, 126, LV_ALIGN_TOP_RIGHT);
  a.empty = secondary(receipt, "", 0, 65, LV_ALIGN_CENTER);
  const uint32_t colors[] = {blue, green, orange};
  for (int i = 0; i < 3; ++i) {
    int y = 157 + 30 * i;
    a.tools[i] = {caption(receipt, "", 13, y), track(receipt, 125, y + 5, 75, colors[i]),
                  caption(receipt, "", -13, y, &smallFont, LV_ALIGN_TOP_RIGHT)};
  }
}

void PetUiManager::buildPage3Agents(lv_obj_t* p) {
  board_.sync = heading(p, "AGENT 任务看板", "");
  const char* stats[] = {"运行中", "待审批", "今日完成"};
  for (int i = 0; i < 3; ++i) {
    auto* stat = surface(p, 14 + 100 * i, 40, 92, 65);
    board_.stats[i] = caption(stat, "", 0, 9, &weatherFont, LV_ALIGN_TOP_MID);
    secondary(stat, stats[i], 0, 39, LV_ALIGN_TOP_MID);
    auto& row = board_.rows[i];
    row.card = surface(p, 14, 117 + 76 * i, 292, 67);
    row.dot = box(row.card, 12, 17, 8, 8, 4);
    row.title = caption(row.card, "", 27, 12, &titleFont);
    row.summary = secondary(row.card, "", 12, 38);
    row.badge = caption(row.card, "", -12, 10, &smallFont, LV_ALIGN_TOP_RIGHT);
    lv_obj_set_style_radius(row.badge, 7, 0);
    lv_obj_set_style_pad_hor(row.badge, 8, 0);
    lv_obj_set_style_pad_ver(row.badge, 3, 0);
    lv_obj_set_style_bg_opa(row.badge, LV_OPA_COVER, 0);
    textColor(row.badge, 0xFFFFFF);
    row.elapsed = secondary(row.card, "", -12, 38, LV_ALIGN_TOP_RIGHT);
  }
  textColor(board_.stats[0], green);
  textColor(board_.stats[1], orange);
  board_.empty = surface(p, 14, 117, 292, 67);
  caption(board_.empty, "全部 Agent 空闲", 12, 12, &titleFont);
  secondary(board_.empty, "等待 Cursor / Codex Hook 事件", 12, 38);
  secondary(p, "单击侧键切页 · 双击一键静音", 0, 396, LV_ALIGN_TOP_MID);
}

void PetUiManager::buildPage4Printer(lv_obj_t* p) {
  auto& x = printer_;
  x.state = heading(p, "拓竹 X2D 监控", "");
  auto* hero = surface(p, 14, 40, 292, 114, 16);
  x.arc = ring(hero, 14, 14, 86, 9, green);
  x.pct = caption(x.arc, "", 0, 0, &priceFont, LV_ALIGN_CENTER);
  x.file = caption(hero, "", 115, 24, &titleFont);
  x.layers = secondary(hero, "", 115, 49);
  x.eta = caption(hero, "", 115, 71, &titleFont);
  textColor(x.eta, green);
  const char* temps[] = {"主喷嘴", "热床", "腔温"};
  for (int i = 0; i < 3; ++i) {
    auto* c = surface(p, 14 + i * 100, 164, 92, 64, 12);
    x.temps[i] = caption(c, "", 0, 9, &priceFont, LV_ALIGN_TOP_MID);
    secondary(c, temps[i], 0, 37, LV_ALIGN_TOP_MID);
  }
  auto* ams = surface(p, 14, 245, 292, 175);
  caption(ams, "AMS 2 Pro 实装槽位", 12, 13, &titleFont);
  for (int i = 0; i < 4; ++i) {
    int y = 45 + 31 * i;
    x.dots[i] = box(ams, 13, y + 1, 13, 13, 7);
    lv_obj_set_style_border_width(x.dots[i], 1, 0);
    lv_obj_set_style_border_color(x.dots[i], hex(0x988F84), 0);
    x.slots[i] = {caption(ams, "", 33, y), track(ams, 125, y + 5, 105, green),
                  caption(ams, "", -13, y, &smallFont, LV_ALIGN_TOP_RIGHT)};
  }
}

void PetUiManager::buildPage5Clock(lv_obj_t* p) {
  clock_.time = caption(p, "", 0, 77, &timeFont, LV_ALIGN_TOP_MID);
  clock_.date = secondary(p, "", 0, 145, LV_ALIGN_TOP_MID);
  lv_obj_set_style_text_font(clock_.date, &titleFont, 0);
  auto* c = surface(p, 14, 193, 292, 102, 16);
  clock_.weather = caption(c, "", 16, 15, &balanceFont);
  clock_.detail = secondary(c, "", 16, 67);
  clock_.icon = lv_image_create(c);
  lv_obj_align(clock_.icon, LV_ALIGN_TOP_RIGHT, -14, 10);
  clock_.hint = secondary(p, "", 0, 321, LV_ALIGN_TOP_MID);
}

void PetUiManager::updatePages(const PetState& s) {
  char buf[128];
  auto& a = plan_;
  const bool live = s.ap_ready;
  char tier[10] = {};
  for (int i = 0; s.ap_tier[i] && i < 9; ++i) tier[i] = toupper(s.ap_tier[i]);
  snprintf(buf, sizeof(buf), "%s · $%.0f", tier, s.ap_raw_quota);
  updateLabel(a.tier, live ? buf : "等待同步");
  updateLabel(a.balance, lv_label_get_text(home_ap_rem_));
  fitLine(a.holder, live ? s.ap_holder : "", 103);
  snprintf(buf, sizeof(buf), "本期剩 %d 天 · 加量包 $%d", s.ap_remaining_days, s.ap_booster);
  fitLine(a.period, live ? buf : "", 154);
  const bool danger = !strcmp(s.ap_health, "danger"), warn = !strcmp(s.ap_health, "warn");
  const uint32_t color = danger ? 0xDC5454 : warn ? orange : green;
  if (!lv_color_eq(lv_obj_get_style_arc_color(a.outer, LV_PART_INDICATOR), hex(color)))
    lv_obj_set_style_arc_color(a.outer, hex(color), LV_PART_INDICATOR);
  const int pct = live ? lroundf(s.ap_quota_rem_pct) : 0;
  setRing(a.outer, pct);
  setRing(a.inner, live ? lroundf(s.ap_period_pct) : 0);
  snprintf(buf, sizeof(buf), "%d%%", pct);
  updateLabel(a.percent, live ? buf : "--");
  const float amounts[] = {s.ap_today, s.ap_used, s.ap_quota};
  for (int i = 0; i < 3; ++i) {
    snprintf(buf, sizeof(buf), "$%.2f", amounts[i]);
    fitLine(a.metrics[i], live ? buf : "--", 91);
  }
  snprintf(buf, sizeof(buf), "%s $%d", danger ? "缺口" : "微缺", s.ap_gap);
  fitLine(a.metrics[3], !live ? "--" : danger || warn ? buf : "预计够用", 91);
  textColor(a.metrics[3], color);
  snprintf(buf, sizeof(buf), "同步 %s", s.ap_sync);
  if (s.ap_stale) snprintf(buf,sizeof(buf),"缓存 %d 分前",(s.ap_age+59)/60);
  updateLabel(a.sync, !s.link_live ? "已断开" : live ? buf : "同步中");
  const int count = live ? s.ap_agent_count : 0;
  updateLabel(a.empty, count ? "" : live ? "暂无分工具消耗记录" : "等待额度同步");
  const float peak = count ? fmaxf(1, s.ap_agents[0].amount) : 1;
  for (int i = 0; i < 3; ++i) {
    auto& row = a.tools[i];
    setHidden(row.bar, i >= count);
    fitLine(row.name, i < count ? s.ap_agents[i].name : "", 106);
    snprintf(buf, sizeof(buf), "$%.2f", s.ap_agents[i].amount);
    fitLine(row.amount, i < count ? buf : "", 74);
    if (i < count) progress(row.bar, fmaxf(6, 100 * s.ap_agents[i].amount / peak));
  }

  updateLabel(board_.sync, s.link_live ? "Mac 实时同步" : "Mac 已断开");
  const int stats[] = {s.agents_running, s.agents_waiting, s.agents_done_today};
  setHidden(board_.empty, s.task_count != 0);
  updateLabel(lv_obj_get_child(board_.empty, 0), s.link_live ? "全部 Agent 空闲" : "等待 Mac 连接");
  updateLabel(lv_obj_get_child(board_.empty, 1), s.link_live ? "等待 Cursor / Codex Hook 事件" : "请检查 WiFi / USB 和 Bridge");
  for (int i = 0; i < 3; ++i) {
    snprintf(buf, sizeof(buf), "%d", stats[i]);
    updateLabel(board_.stats[i], s.link_live ? buf : "--");
    auto& row = board_.rows[i];
    setHidden(row.card, i >= s.task_count);
    if (i >= s.task_count) continue;
    const auto& task = s.tasks[i];
    const bool waiting = !strcmp(task.state, "waiting"), error = !strcmp(task.state, "error");
    const auto accent = waiting ? 0xC77416 : error ? 0xD64A42 : 0x258868;
    updateBackground(row.dot, accent);
    updateBackground(row.badge, accent);
    updateLabel(row.badge, task.uncertain ? "待核实" : waiting ? "WAIT" : error ? "ERR" : !strcmp(task.state, "done") ? "DONE" : "RUN");
    snprintf(buf, sizeof(buf), "%s · %s", task.tool, task.project);
    fitLine(row.title, buf, 190);
    fitLine(row.summary, task.summary, 197);
    snprintf(buf, sizeof(buf), "%02u:%02u", unsigned(task.elapsed_s / 60), unsigned(task.elapsed_s % 60));
    updateLabel(row.elapsed, buf);
  }

  auto& x = printer_;
  const bool offline = !strcmp(s.printer_state, "offline") || !s.link_live;
  const bool idle = !strcmp(s.printer_state, "idle");
  const bool error = !strcmp(s.printer_state, "error");
  const bool finished = !strcmp(s.printer_state, "finished");
  const int completion = offline || idle ? 0 : s.printer_progress;
  const char* pause = !strcmp(s.printer_reason,"user") ? "手动暂停" :
                      !strcmp(s.printer_reason,"runout") ? "已暂停 · 缺料" :
                      !strcmp(s.printer_reason,"fault") ? "已暂停 · 设备异常" :
                      !strcmp(s.printer_reason,"gcode") ? "按程序暂停" : "已暂停 · 原因待确认";
  updateLabel(x.state, offline ? "离线" : idle ? "在线 · 空闲" : finished ? "已完成" :
              error ? "打印异常" : !strcmp(s.printer_state, "paused") ? pause :
              !strcmp(s.printer_state,"unknown") ? "在线 · 待确认" :
              !strcmp(s.printer_state,"preparing") ? "准备中" : "在线 · 打印中");
  textColor(x.state, offline ? 0x908779 : error ? 0xD64A42 : !strcmp(s.printer_state,"paused") ? orange : green);
  setRing(x.arc, completion);
  snprintf(buf, sizeof(buf), "%d%%", completion);
  updateLabel(x.pct, offline ? "--" : buf);
  fitLine(x.file, offline ? "打印机离线" : idle ? "暂无打印任务" : s.printer_file, 164);
  snprintf(buf, sizeof(buf), "层数: %d / %d", s.printer_layer, s.printer_total_layers);
  updateLabel(x.layers, offline || idle ? "层数: -- / --" : buf);
  snprintf(buf, sizeof(buf), "预计剩余 %d 分钟", s.printer_eta_min);
  updateLabel(x.eta, offline ? "等待连接" : idle ? "" : finished ? "打印完成" : s.printer_eta_min < 0 ? "时间待定" : buf);
  const int temps[] = {s.nozzle_c, s.bed_c, s.chamber_c};
  for (int i = 0; i < 3; ++i) {
    snprintf(buf, sizeof(buf), "%d°C", temps[i]);
    updateLabel(x.temps[i], offline || temps[i] < 0 ? "--°C" : buf);
  }
  for (int i = 0; i < 4; ++i) {
    auto& slot = x.slots[i];
    snprintf(buf, sizeof(buf), "A%d  %s", i + 1, offline || !*s.materials[i] ? "--" : s.materials[i]);
    fitLine(slot.name, buf, 86);
    const int left = offline || s.remain[i] > 100 ? -1 : s.remain[i];
    snprintf(buf, sizeof(buf), "%d%%", left);
    updateLabel(slot.amount, left < 0 ? "--" : buf);
    progress(slot.bar, left);
    // A white or transparent spool needs a darker track fill against cream.
    uint32_t rgb = s.ams_present & (1 << i) ? s.ams_rgb[i] : green;
    if ((rgb >> 16) > 205 && ((rgb >> 8) & 255) > 205 && (rgb & 255) > 205)
      rgb = (rgb & 0xFEFEFE) / 2 + 0x313131;
    auto fill = hex(rgb);
    if (!lv_color_eq(lv_obj_get_style_bg_color(slot.bar, LV_PART_INDICATOR), fill))
      lv_obj_set_style_bg_color(slot.bar, fill, LV_PART_INDICATOR);
  }

  updateLabel(clock_.time, s.time_str);
  const char* days[] = {"一", "二", "三", "四", "五", "六", "日"};
  int year, month, day;
  if (s.weekday < 7 && sscanf(s.date_str, "%d-%d-%d", &year, &month, &day) == 3)
    snprintf(buf, sizeof(buf), "%d年%d月%d日 · 星期%s", year, month, day, days[s.weekday]);
  else snprintf(buf, sizeof(buf), "%s", s.date_str);
  updateLabel(clock_.date, buf);
  snprintf(buf, sizeof(buf), "%.0f°C  %s", s.temp_c, s.weather_desc);
  fitLine(clock_.weather, s.weather_ready ? buf : "--°C", 214);
  char range[40] = "", humidity[32] = "";
  if (s.has_range) snprintf(range, sizeof(range), " · %d°C ~ %d°C", s.min_c, s.max_c);
  if (s.humidity >= 0) snprintf(humidity, sizeof(humidity), " · 湿度 %d%%", s.humidity);
  snprintf(buf, sizeof(buf), "%s%s%s", s.city, range, humidity);
  fitLine(clock_.detail, s.weather_ready ? buf : "等待天气同步", 260);
  const char* icons[] = {"sun", "cloud", "fog", "rain", "snow", "storm"};
  int icon = 0;
  while (icon < 6 && strcmp(icons[icon], s.weather_icon)) ++icon;
  setHidden(clock_.icon, !s.weather_ready || icon == 6);
  if (icon < 6 && lv_image_get_src(clock_.icon) != &weather_icons[icon])
    lv_image_set_src(clock_.icon, &weather_icons[icon]);
  snprintf(buf,sizeof(buf),"缓存 · %d 分钟前",(s.weather_age+59)/60);
  updateLabel(clock_.hint, !s.link_live ? "等待 Mac 连接" : s.weather_stale ? buf : s.mood == PetMood::SLEEPING ?
              "夜深了，早点休息" : icon == 3 || icon == 5 ? "出门记得带伞" : "记得起来喝口水");
}
