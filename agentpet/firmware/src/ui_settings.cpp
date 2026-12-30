#include "ui_manager.h"
#include "ui_widgets.h"
#include <cstdio>
#include <cstring>
#include <initializer_list>

using namespace Widgets;

namespace {
void bind(lv_obj_t* obj, lv_event_cb_t callback, PetUiManager* ui) {
  lv_obj_add_flag(obj, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(obj, callback, LV_EVENT_CLICKED, ui);
}

lv_obj_t* button(lv_obj_t* parent, int x, int y, int w, const char* label, uint32_t color) {
  auto* b = box(parent, x, y, w, 40, 12);
  updateBackground(b, color);
  textColor(b, 0xffffff);
  caption(b, label, 0, 0, &titleFont, LV_ALIGN_CENTER);
  return b;
}
}

void PetUiManager::configureSettings(Hardware actions, uint8_t brightness, uint8_t accessory) {
  hardware_ = actions;
  brightness_ = brightness >= 10 && brightness <= 100 ? brightness : 100;
  lv_slider_set_value(settings_.brightness, brightness_, LV_ANIM_OFF);
  setAccessory(accessory);
  refreshSettings(lv_tick_get());
}

void PetUiManager::buildSettings(lv_obj_t* page) {
  auto& s = settings_;
  auto* status=heading(page, "系统设置", "设备状态  " PET_VERSION "  >");
  lv_obj_add_flag(status,LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_ext_click_area(status,8);
  lv_obj_add_event_cb(status,onInfo,LV_EVENT_SHORT_CLICKED,this);
  s.network = surface(page, 14, 39, 172, 76);
  caption(s.network, "无线网络", 13, 7, &titleFont);
  secondary(s.network, "切换  >", -12, 9, LV_ALIGN_TOP_RIGHT);
  s.name = secondary(s.network, "点此选择 Wi-Fi", 13, 30);
  s.link = caption(s.network, "未配对", 13, 51);
  lamp_.entry = surface(page, 194, 39, 112, 76);
  caption(lamp_.entry, "灯光", 12, 7, &titleFont);
  secondary(lamp_.entry, ">", -12, 9, LV_ALIGN_TOP_RIGHT);
  lamp_.summary = secondary(lamp_.entry, "", 12, 30);
  const uint32_t strip[]={0xF8A75D,0xEF8190,0x947BDB,0x479FE4,0x47BBAB};
  for(unsigned i=0;i<LedFx::count;++i) updateBackground(box(lamp_.entry,12+18*i,56,16,6,3),strip[i]);
  bind(lamp_.entry,onSetting,this);

  s.volume = surface(page, 14, 124, 292, 50);
  caption(s.volume, "扬声器音量", 13, 3, &titleFont);
  s.level = secondary(s.volume, "", -13, 5, LV_ALIGN_TOP_RIGHT);
  s.gain = lv_slider_create(s.volume);
  lv_obj_set_size(s.gain, 249, 8);
  lv_obj_set_pos(s.gain, 21, 31);
  lv_slider_set_range(s.gain, AudioLevel::low, AudioLevel::high);
  lv_obj_set_style_bg_color(s.gain, hex(0x239986), LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(s.gain, hex(0x188865), LV_PART_KNOB);
  lv_obj_set_style_pad_all(s.gain, 5, LV_PART_KNOB);
  lv_obj_set_ext_click_area(s.gain, 10);
  for (auto code : {LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_VALUE_CHANGED,
                    LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST, LV_EVENT_INDEV_RESET})
    lv_obj_add_event_cb(s.gain, onSetting, code, this);

  auto* light = surface(page, 14, 183, 292, 76);
  caption(light, "屏幕亮度", 13, 10, &titleFont);
  s.percent = caption(light, "", -13, 10, &titleFont, LV_ALIGN_TOP_RIGHT);
  s.brightness = lv_slider_create(light);
  lv_obj_set_size(s.brightness, 249, 10);
  lv_obj_set_pos(s.brightness, 21, 48);
  lv_slider_set_range(s.brightness, 10, 100);
  lv_slider_set_value(s.brightness, brightness_, LV_ANIM_OFF);
  lv_obj_set_style_bg_color(s.brightness, hex(0xe29838), LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(s.brightness, hex(0xd48327), LV_PART_KNOB);
  lv_obj_set_ext_click_area(s.brightness, 14);
  lv_obj_add_event_cb(s.brightness, onSetting, LV_EVENT_VALUE_CHANGED, this);

  s.accessory = surface(page, 14, 268, 191, 57);
  caption(s.accessory, "桌宠配饰", 13, 8, &titleFont);
  s.style = caption(s.accessory, "等待同步", 13, 33);
  secondary(s.accessory, "下一款  >", -12, 10, LV_ALIGN_TOP_RIGHT);
  s.automatic = surface(page, 213, 268, 93, 57);
  caption(s.automatic, "按星期切换", 0, -10, &smallFont, LV_ALIGN_CENTER);
  s.auto_text = caption(s.automatic, "", 10, 10, &smallFont, LV_ALIGN_LEFT_MID);
  s.auto_track = box(s.automatic, 54, 30, 30, 16, 8);
  s.auto_knob = box(s.auto_track, 2, 2, 12, 12, 6);
  updateBackground(s.auto_knob, 0xffffff);

  // A click selects a specific mode. Repeated releases cannot invert it.
  auto* palette=surface(page,14,334,292,44);
  caption(palette,"主题",13,0,&titleFont,LV_ALIGN_LEFT_MID);
  const char* modes[]={"自动","浅色","深色"};
  for(int i=0; i<3; ++i) {
    auto* option=s.theme[i]=box(palette,54+78*i,3,76,38,10);
    caption(option,modes[i],0,0,&smallFont,LV_ALIGN_CENTER);
    bind(option,onSetting,this);
  }
  s.restart = button(page, 14, 385, 292, "重启桌宠", 0x9d5040);
  s.confirm = button(page, 164, 385, 142, "确认重启", 0xb73f35);
  setHidden(s.confirm, true);
  for (auto* b : {s.network, s.volume, s.accessory, s.automatic, s.restart, s.confirm})
    bind(b, onSetting, this);
  lv_obj_add_event_cb(s.confirm, onSetting, LV_EVENT_PRESSED, this);
}

void PetUiManager::refreshSettings(uint32_t now) {
  auto& s = settings_;
  if (!s.volume) return;
  updateLightEntry();
  char buf[48];
  snprintf(buf, sizeof(buf), "%s%u%%  >", muted_ ? "静音 · " : "", volume_);
  updateLabel(s.level, volume_ ? buf : "静音 · 0%  >");
  const int gain = volume_;
  if (!s.gain_active && lv_slider_get_value(s.gain) != gain)
    lv_slider_set_value(s.gain, gain, LV_ANIM_OFF);
  snprintf(buf, sizeof(buf), "%u%%", brightness_);
  updateLabel(s.percent, buf);
  const bool automatic=accessory_choice_==7;
  updateLabel(s.auto_text, automatic ? "已开启" : "已关闭");
  updateBackground(s.auto_track, automatic ? 0x188865 : 0x747f8d);
  lv_obj_set_x(s.auto_knob, automatic ? 16 : 2);
  textColor(s.auto_text,automatic ?
            (dark_ ? 0x62d6aa : 0x157459) : (dark_ ? 0xeaeaea : 0x655947));
  for(int i=0; i<3; ++i) {
    const bool current=theme_mode_==i;
    updateBackground(s.theme[i],current ? (dark_ ? 0x75dfbf : 0x126c57)
                                       : (dark_ ? 0x262f3c : 0xfaf5ec));
    textColor(lv_obj_get_child(s.theme[i],0),current ? (dark_ ? 0x092a25 : 0xffffff)
                                                     : (dark_ ? 0xe3eaf4 : 0x413931));
  }
  if (s.armed && now - s.confirm_at >= 5000) s.armed = false;
  if (s.armed) updateBackground(s.confirm, now - s.confirm_at < 500 ? 0x856960 : 0xb73f35);
  if (s.armed == lv_obj_has_flag(s.confirm, LV_OBJ_FLAG_HIDDEN)) {
    setHidden(s.confirm, !s.armed);
    lv_obj_set_width(s.restart, s.armed ? 142 : 292);
    updateLabel(lv_obj_get_child(s.restart, 0), s.armed ? "取消" : "重启桌宠");
  }
}

void PetUiManager::networkStatus(const char* name, const char* route, int rssi) {
  const bool live = !strcmp(route, "online");
  const char* text = live ? "正在无线同步" : !strcmp(route, "subnet") ? "与 Mac 不同网段" :
                     !strcmp(route, "unreachable") ? "Mac 连接超时" :
                     !strcmp(route,"no_ap") ? "未找到已存网络" :
                     !strcmp(route,"auth") ? "认证未成功" :
                     !strcmp(route,"joining") ? "正在入网" :
                     rssi ? "已入网 · 等待 Mac" : "未配对";
  updateLabel(settings_.link, text);
  textColor(settings_.link, live ? 0x24976f : 0xd08926);
  fitLine(settings_.name, rssi && name && *name ? name : "点此选择 Wi-Fi", 146);
}

void PetUiManager::onSetting(lv_event_t* e) {
  auto& ui = *static_cast<PetUiManager*>(lv_event_get_user_data(e));
  auto& s = ui.settings_;
  auto* item = lv_event_get_current_target(e);
  if (item == s.gain) {
    // Preview the live playback gain only. No sound or flash write on drag.
    const auto code = lv_event_get_code(e);
    auto* input = lv_indev_active();
    if (code == LV_EVENT_PRESSED && input && !s.gain_active) {
      s.armed = false;
      s.gain_active = true;
      s.gain_original = ui.volume_;
      lv_indev_get_point(input, &s.gain_press);
    }
    if (!s.gain_active) {
      // LVGL can send a final value on release after a cancelled drag.
      if (code == LV_EVENT_VALUE_CHANGED) ui.refreshSettings(lv_tick_get());
      return;
    }
    lv_point_t point = s.gain_press;
    if (input) lv_indev_get_point(input, &point);
    lv_area_t track;
    lv_obj_get_coords(s.gain, &track);
    const int dx = LV_ABS(point.x - s.gain_press.x);
    const int dy = LV_ABS(point.y - s.gain_press.y);
    if (!input || code == LV_EVENT_PRESS_LOST || code == LV_EVENT_INDEV_RESET ||
        point.x < track.x1 - 14 || point.x > track.x2 + 14 ||
        point.y < track.y1 - 14 || point.y > track.y2 + 14 || (dy >= 18 && dy > dx)) {
      s.gain_active = false;
      ui.volume_ = s.gain_original;
    } else {
      if (code == LV_EVENT_PRESSING) return;
      if (code == LV_EVENT_PRESSED) {
        const int w = lv_area_get_width(&track);
        const int span = AudioLevel::high - AudioLevel::low;
        const int value = AudioLevel::low + ((point.x - track.x1) * span + w / 2) / w;
        lv_slider_set_value(s.gain, value, LV_ANIM_OFF);
      }
      ui.volume_ = lv_slider_get_value(s.gain);
      if (code == LV_EVENT_RELEASED) {
        s.gain_active = false;
        if (ui.volume_ != s.gain_original && (!ui.save_ || !ui.save_(ui.volume_))) {
          ui.volume_ = s.gain_original;
          ui.tip("音量保存失败");
        }
      }
    }
    ui.updateVolumeText();
    ui.refreshSettings(lv_tick_get());
    return;
  }
  if (item == s.confirm) {
    const uint32_t elapsed = lv_tick_elaps(s.confirm_at);
    if (lv_event_get_code(e) == LV_EVENT_PRESSED) {
      s.confirm_ready = s.armed && elapsed >= 500 && elapsed < 5000;
      return;
    }
    if (!s.armed || !s.confirm_ready || elapsed >= 5000) {
      ui.refreshSettings(lv_tick_get());
      return;
    }
    s.confirm_ready = false;
    if (ui.hardware_.restart && ui.hardware_.restart()) return;
    updateLabel(lv_obj_get_child(s.confirm, 0), "设备忙");
    return;
  }
  s.armed = item == s.restart && !s.armed;
  if (s.armed) {
    s.confirm_ready = false;
    s.confirm_at = lv_tick_get();
    updateLabel(lv_obj_get_child(s.confirm, 0), "确认重启");
  }
  if (item == s.volume) lv_obj_send_event(ui.volume_btn_, LV_EVENT_CLICKED, nullptr);
  if (item == s.brightness) ui.brightness_ = lv_slider_get_value(s.brightness);
  if (item == s.accessory) ui.setAccessory(ui.accessory_idx_ < 7 ? (ui.accessory_idx_ + 1) % 7 : 0);
  if (item == s.automatic) {
    // Freeze what is actually displayed, including a home preview. If the
    // clock has never synced, start with the first style instead.
    const uint8_t visible = ui.accessory_idx_ < 7 ? ui.accessory_idx_ : 0;
    ui.setAccessory(ui.accessory_choice_ == 7 ? visible : 7);
  }
  for (uint8_t i=0; i<3; ++i) {
    if (item==s.theme[i]) ui.setThemeMode(i);
  }
  if (item == ui.lamp_.entry) ui.openLights();
  if (item == s.network) {
    if (!ui.wifi_.panel) ui.buildWifiPanel();
    setHidden(ui.wifi_.panel, false);
    ui.listNetworks(!ui.wifi_.scanning);
  }
  ui.refreshSettings(lv_tick_get());
}

bool PetUiManager::wifiOpen() const {
  return wifi_.panel && !lv_obj_has_flag(wifi_.panel, LV_OBJ_FLAG_HIDDEN);
}

void PetUiManager::buildWifiPanel() {
  auto& w = wifi_;
  w.panel = box(root_, 0, 0, 320, 480, 0);
  lv_obj_add_flag(w.panel, LV_OBJ_FLAG_CLICKABLE);
  updateBackground(w.panel, 0x141b22);
  textColor(w.panel, 0xfff9ef);
  w.title = caption(w.panel, "选择 Wi-Fi", 16, 20, &titleFont);
  w.back = button(w.panel, 230, 10, 76, "返回", 0x374657);
  w.info = caption(w.panel, "", 16, 61);
  for (unsigned i = 0; i < kNetworkRows; ++i) {
    auto* row = w.rows[i] = box(w.panel, 14, 90 + i * 54, 292, 48, 12);
    updateBackground(row, 0x233341);
    caption(row, "", 12, 0, &smallFont, LV_ALIGN_LEFT_MID);
    for (int j = 0; j < 4; ++j) {
      const int height = 5 + 4 * j;
      box(row, 254 + j * 7, 32 - height, 4, height, 1);
    }
    bind(row, onNetwork, this);
  }
  w.prev = button(w.panel, 14, 425, 80, "上一页", 0x374657);
  w.scan = button(w.panel, 103, 425, 114, "重新扫描", 0x187657);
  w.next = button(w.panel, 226, 425, 80, "下一页", 0x374657);
  w.password = lv_textarea_create(w.panel);
  lv_textarea_set_one_line(w.password, true);
  lv_textarea_set_password_mode(w.password, true);
  lv_textarea_set_password_show_time(w.password, 0);
  lv_textarea_set_max_length(w.password, 63);
  lv_obj_set_size(w.password, 292, 48);
  lv_obj_set_pos(w.password, 14, 98);
  w.connect = button(w.panel, 14, 166, 292, "连接网络", 0x187657);
  w.keyboard = lv_keyboard_create(w.panel);
  lv_obj_set_size(w.keyboard, 320, 250);
  lv_obj_align(w.keyboard, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_keyboard_set_textarea(w.keyboard, w.password);
  // Checkmark and the one-line Return key both send READY to the text area.
  // Listen there only, otherwise checkmark submits twice.
  lv_obj_add_event_cb(w.password, onNetwork, LV_EVENT_READY, this);
  lv_obj_add_event_cb(w.keyboard, onNetwork, LV_EVENT_CANCEL, this);
  for (auto* obj : {w.back, w.prev, w.next, w.scan, w.connect}) bind(obj, onNetwork, this);
}

void PetUiManager::listNetworks(bool scan) {
  auto& w = wifi_;
  w.entering = false;
  lv_textarea_set_text(w.password, "");
  for (auto* obj : {w.password, w.connect, w.keyboard}) setHidden(obj, true);
  updateLabel(w.title, "选择 Wi-Fi");
  if (scan) {
    w.count = w.first = 0;
    w.scanning = true;
    updateLabel(w.info, "正在扫描附近的 2.4 GHz 网络...");
    if (!hardware_.scan || !hardware_.scan()) {
      w.scanning = false;
      updateLabel(w.info, "设备忙，请停止音乐或等待升级完成");
    }
  } else if (w.count && !w.scanning) {
    char buf[64];
    snprintf(buf, sizeof(buf), "个人网络  ·  第 %u / %u 页", 1 + w.first / kNetworkRows,
             (w.count + kNetworkRows - 1) / kNetworkRows);
    updateLabel(w.info, buf);
  }
  setHidden(w.scan, w.scanning);
  setHidden(w.prev, !w.first);
  setHidden(w.next, w.first + kNetworkRows >= w.count || w.scanning);
  for (unsigned i = 0; i < kNetworkRows; ++i) {
    const unsigned n = w.first + i;
    auto* row = w.rows[i];
    setHidden(row, n >= w.count || w.scanning);
    if (n >= w.count || w.scanning) continue;
    fitLine(lv_obj_get_child(row, 0), w.names[n], 230);
    const int rssi = w.signals[n];
    const int bars = rssi >= -55 ? 4 : rssi >= -67 ? 3 : rssi >= -78 ? 2 : 1;
    for (int j = 0; j < 4; ++j)
      updateBackground(lv_obj_get_child(row, 1 + j), j < bars ? 0x7cdab4 : 0x51616b);
  }
}

void PetUiManager::networkResult(const char* name, int rssi, bool done, bool ok) {
  auto& w = wifi_;
  if (!w.scanning) return;
  if (done) {
    w.scanning = false;
    if (!ok || !w.count) updateLabel(w.info, ok ? "未发现可用网络" : "扫描失败，请重试");
    listNetworks(false);
    return;
  }
  if (!name || !*name || w.count >= 30 || strlen(name) > 32 || strpbrk(name, "\n\r\t")) return;
  for (unsigned i = 0; i < w.count; ++i) if (!strcmp(w.names[i], name)) return;
  strcpy(w.names[w.count], name);
  w.signals[w.count++] = rssi;
}

void PetUiManager::editPassword(unsigned index) {
  auto& w = wifi_;
  w.selected = index;
  w.entering = true;
  for (auto* row : w.rows) setHidden(row, true);
  for (auto* obj : {w.prev, w.scan, w.next}) setHidden(obj, true);
  for (auto* obj : {w.password, w.connect, w.keyboard}) setHidden(obj, false);
  fitLine(w.title, w.names[index], 202);
  updateLabel(w.info, "输入密码 · 连接成功后自动重启");
  lv_keyboard_set_mode(w.keyboard, LV_KEYBOARD_MODE_TEXT_LOWER);
}

void PetUiManager::onNetwork(lv_event_t* e) {
  auto& ui = *static_cast<PetUiManager*>(lv_event_get_user_data(e));
  auto& w = ui.wifi_;
  auto* item = lv_event_get_current_target(e);
  if (w.joining) return;
  if (item == w.back || lv_event_get_code(e) == LV_EVENT_CANCEL) {
    if (w.entering) ui.listNetworks(false);
    else setHidden(w.panel, true);
  } else if (w.entering && (item == w.connect || item == w.password)) {
    const char* password = lv_textarea_get_text(w.password);
    if (strlen(password) < 8 || strlen(password) > 63) {
      updateLabel(w.info, "密码长度需为 8 至 63 字节");
      return;
    }
    w.joining = ui.hardware_.join && ui.hardware_.join(w.names[w.selected], password);
    lv_textarea_set_text(w.password, "");
    if (w.joining) {
      for (auto* obj : {w.password, w.connect, w.keyboard, w.back}) setHidden(obj, true);
      updateLabel(w.info, "正在连接，失败将恢复旧网络并重启");
    } else updateLabel(w.info, "请先用 USB 配对，并停止播放音乐");
  } else if (item == w.scan) ui.listNetworks(true);
  else if (item == w.prev || item == w.next) {
    if (item == w.next && w.first + kNetworkRows < w.count) w.first += kNetworkRows;
    else if (item == w.prev && w.first >= kNetworkRows) w.first -= kNetworkRows;
    ui.listNetworks(false);
  } else {
    for (unsigned i = 0; i < kNetworkRows; ++i)
      if (item == w.rows[i] && w.first + i < w.count) ui.editPassword(w.first + i);
  }
}
