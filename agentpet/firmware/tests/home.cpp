// Host LVGL framebuffer regression. Outputs RGB565 fixtures to .pio/ (no live data).
#include "ui_manager.h"
#include <src/misc/lv_text_private.h>
#include <cassert>
#include "side_key.h"
#include <cstdio>
#include <cstring>
#include <initializer_list>

static uint16_t frame[320 * 480], reference[320 * 480];
static unsigned frames;
static lv_indev_data_t pointer{};

static void touch(lv_indev_t* input, int x, int y, bool pressed) {
  pointer.point = {x, y};
  pointer.state = pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
  lv_tick_inc(20);
  lv_indev_read(input);
  lv_refr_now(nullptr);
}

static void save(const char* filename) {
  FILE* f = fopen(filename, "wb");
  assert(f && fwrite(frame, sizeof(frame), 1, f) == 1);
  fclose(f);
}

static void tap(lv_indev_t* input, int x, int y) {
  touch(input, x, y, true);
  touch(input, x, y, false);
}

static void swipe(lv_indev_t* input, int from, int to, int y) {
  for (int i = 0; i <= 8; ++i) touch(input, from + (to - from) * i / 8, y + i, true);
  touch(input, to, y + 8, false);
  for (int i = 0; i < 20; ++i) {
    lv_tick_inc(20);
    lv_timer_handler();
  }
}

static bool hasLabel(lv_obj_t* o, const char* text) {
  if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return false;
  if (lv_obj_check_type(o, &lv_label_class)) return !strcmp(text, lv_label_get_text(o));
  for (unsigned i = 0; i < lv_obj_get_child_count(o); ++i)
    if (hasLabel(lv_obj_get_child(o, i), text)) return true;
  return false;
}

static void bounds(lv_obj_t* obj) {
  if (lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN)) return;
  if (lv_obj_check_type(obj, &lv_label_class)) {
    lv_area_t inner, outer;
    lv_obj_get_coords(obj, &inner);
    lv_obj_get_coords(lv_obj_get_parent(obj), &outer);
    if (inner.x1 < outer.x1 || inner.x2 > outer.x2 || inner.y1 < outer.y1 || inner.y2 > outer.y2) {
      fprintf(stderr, "Label outside parent: %s\n", lv_label_get_text(obj));
      assert(false);
    }
    const char* s = lv_label_get_text(obj);
    auto* font = lv_obj_get_style_text_font(obj, 0);
    for (uint32_t pos = 0; s[pos];) {
      const uint32_t c = lv_text_encoded_next(s, &pos);
      if (c == '\n') continue;
      lv_font_glyph_dsc_t g{};
      if (!lv_font_get_glyph_dsc(font, &g, c, 0) || g.is_placeholder) {
        fprintf(stderr, "Missing U+%04x: %s\n", c, s);
        assert(false);
      }
    }
  }
  for (uint32_t i = 0; i < lv_obj_get_child_count(obj); ++i) bounds(lv_obj_get_child(obj, i));
}

static void verify(PetUiManager& ui, const PetState& st) {
  lv_refr_now(nullptr);
  bounds(lv_screen_active());
  memcpy(reference, frame, sizeof(frame));
  lv_obj_invalidate(lv_screen_active());
  lv_refr_now(nullptr);
  assert(!memcmp(reference, frame, sizeof(frame)));
  const auto before = frames;
  ui.applyState(st);
  lv_refr_now(nullptr);
  assert(frames == before);
}

int main() {
  lv_init();
  alignas(16) static uint8_t extra[96 * 1024];
  assert(lv_mem_add_pool(extra, sizeof(extra)));
  auto* display = lv_display_create(320, 480);
  lv_display_set_buffers(display, frame, nullptr, sizeof(frame), LV_DISPLAY_RENDER_MODE_DIRECT);
  lv_display_set_flush_cb(display, [](lv_display_t* d, const lv_area_t*, uint8_t*) {
    ++frames;
    lv_display_flush_ready(d);
  });
  auto* input = lv_indev_create();
  lv_indev_set_type(input, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(input, [](lv_indev_t*, lv_indev_data_t* data) { *data = pointer; });
  PetUiManager ui;
  ui.init();
  static int restarts = 0;
  ui.configureSettings({[](){return true;}, nullptr, [](){++restarts; return true;}}, 100, 7);
  PetState s;
  ui.applyState(s);
  verify(ui, s);
  assert(hasLabel(lv_screen_active(), LV_SYMBOL_WIFI));
  assert(!hasLabel(lv_screen_active(), LV_SYMBOL_USB));
  s.paired = s.link_live = true;
  s.rssi = -52;
  ui.applyState(s);
  verify(ui, s);
  assert(hasLabel(lv_screen_active(), LV_SYMBOL_USB));
  assert(!hasLabel(lv_screen_active(), "-52dBm"));
  s.wireless = true;
  ui.applyState(s);
  verify(ui, s);
  assert(hasLabel(lv_screen_active(), LV_SYMBOL_WIFI));
  assert(!hasLabel(lv_screen_active(), LV_SYMBOL_USB));
  assert(!hasLabel(lv_screen_active(), "-52dBm"));
  memcpy(reference, frame, sizeof(frame));
  s.rssi = -74;
  ui.applyState(s);
  lv_refr_now(nullptr);
  assert(!memcmp(reference, frame, sizeof(frame)));
  s.charging = true;
  s.battery = 100;
  ui.applyState(s);
  verify(ui, s);
  assert(hasLabel(lv_screen_active(), LV_SYMBOL_WIFI));
  assert(!hasLabel(lv_screen_active(), LV_SYMBOL_USB));
  assert(hasLabel(lv_screen_active(), "+100%"));
  s = PetState{};
  s.link_live = s.weather_ready = s.ap_ready = true;
  strcpy(s.time_str, "00:35");
  strcpy(s.date_str, "2026-12-28 Mon");
  strcpy(s.city, "示例城区");
  strcpy(s.weather_desc, "晴");
  s.temp_c = -6;
  s.ap_remaining = 867.60;
  s.ap_today = 17.26;
  s.ap_remaining_days = 3;
  s.mood = PetMood::SLEEPING;
  s.weekday = 0;
  strcpy(s.printer_state, "printing");
  s.printer_progress = 68;
  s.printer_eta_min = 24;
  s.ams_present = 15;
  const uint32_t colors[] = {0xF3ECE0, 0xBFA588, 0xDCE7EE, 0xF08C4B};
  memcpy(s.ams_rgb, colors, sizeof(colors));
  ui.applyState(s);
  verify(ui, s);
  save(".pio/home.rgb");
  assert(ui.currentPage() == 0);
  ui.showBurnToast(0.99f);
  assert(!ui.burnVisible());
  s.mood = PetMood::BURN;
  s.paired = true;
  s.rssi = -50;
  ui.applyState(s);
  ui.showBurnToast(5.06f);
  assert(ui.burnVisible() && hasLabel(lv_screen_active(), "额度消耗  -$5.06"));
  for (int i = 0; i < 20; ++i) {
    lv_tick_inc(100);
    ui.tick(lv_tick_get());
    lv_refr_now(nullptr);
    if (i == 5) save(".pio/usage.rgb");
    assert(ui.burnVisible() == (i < 18));
    if (i < 18) {
      memcpy(reference, frame, sizeof(frame));
      lv_obj_invalidate(lv_screen_active());
      lv_refr_now(nullptr);
      assert(!memcmp(reference, frame, sizeof(frame)));
    }
  }
  s.mood = PetMood::SLEEPING;
  ui.applyState(s);
  touch(input,149,10,true);touch(input,148,171,true);touch(input,148,171,false);
  lv_tick_inc(240);lv_timer_handler();lv_refr_now(nullptr);
  assert(ui.currentPage() == 7);
  ui.networkStatus("Test WiFi", "subnet", -50);
  verify(ui, s);
  assert(hasLabel(lv_screen_active(), "与 Mac 不同网段"));
  assert(hasLabel(lv_screen_active(), "Test WiFi"));
  save(".pio/settings.rgb");
  tap(input, 106, 170);
  assert(ui.volumeOpen());
  tap(input, 88, 410);
  assert(!ui.volumeOpen());
  tap(input, 125, 271);
  assert(ui.brightness() >= 10 && ui.brightness() < 100);
  tap(input, 112, 331);
  assert(ui.accessoryChoice() == 1);
  tap(input, 261, 332);
  assert(ui.accessoryChoice() == 7);
  tap(input, 102, 440);
  lv_refr_now(nullptr);
  assert(!restarts && hasLabel(lv_screen_active(), "确认重启"));
  tap(input, 86, 441);
  assert(!restarts && !hasLabel(lv_screen_active(), "确认重启"));
  tap(input, 125, 121);
  assert(ui.wifiOpen());
  ui.networkResult("Wi-Fi 测试", -50, false, true);
  ui.networkResult(nullptr, 0, true, true);
  verify(ui, s);
  assert(!hasLabel(lv_screen_active(), "-50 dBm"));
  tap(input, 83, 110);
  assert(hasLabel(lv_screen_active(), "连接网络"));
  lv_refr_now(nullptr);
  save(".pio/keyboard.rgb");
  tap(input, 260, 29);
  tap(input, 260, 29);
  assert(!ui.wifiOpen());
  touch(input,150,378,true);touch(input,149,99,true);touch(input,149,99,false);
  lv_tick_inc(240);lv_timer_handler();lv_refr_now(nullptr);
  assert(ui.currentPage() == 0);
  ui.setEyeBlink(true);
  verify(ui, s);
  ui.setEyeBlink(false);
  s.weekday = 1;
  strcpy(s.printer_state, "offline");
  ui.applyState(s);
  verify(ui, s);
  save(".pio/tuesday.rgb");
  s.task_count = 2;
  s.tasks[0] = {"Cursor", "桌宠固件", "waiting", "请确认本次构建"};
  s.tasks[1] = {"Codex", "AgentPet", "running", "检查显示效果"};
  s.ap_remaining = 12345.67;
  s.ap_today = 1234.56;
  auto* tileview = lv_obj_get_child(lv_screen_active(), 1);
  for (int dark = 0; dark < 2; ++dark) {
    ui.setDarkTheme(dark);
    for (int i = 0; i < 8; ++i) {
      s.weekday = i % 7;
      s.mood = static_cast<PetMood>(i);
      ui.applyState(s);
      verify(ui, s);
      if (i == 2 && dark) save(".pio/dark.rgb");
      ui.setEyeBlink(true);
      verify(ui, s);
      ui.setEyeBlink(false);
    }
    ui.setPlaying(true, true);
    verify(ui, s);
    ui.setPlaying(false);
    for (int i = 0; i < 7; ++i) {
      ui.gotoPage(i);
      verify(ui, s);
      assert(ui.currentPage() == i);
    }
    ui.gotoPage(0);
  }
  lv_refr_now(nullptr);
  assert(ui.currentPage() == 0);
  memcpy(reference, frame, sizeof(frame));
  for (int i = 0; i < 7; ++i) {
    touch(input, 53, 53, true);
    touch(input, 53, 53, false);
    ui.applyState(s);
    lv_refr_now(nullptr);
    assert((memcmp(reference, frame, sizeof(frame)) == 0) == (i == 6));
  }
  touch(input, 65, 413, true);
  touch(input, 65, 413, false);
  assert(ui.currentPage() == 3);
  ui.gotoPage(0);
  lv_refr_now(nullptr);
  for (int x = 260; x >= 40; x -= 22) touch(input, x, 256, true);
  touch(input, 40, 256, false);
  for (int i = 0; i < 20; ++i) {
    lv_tick_inc(20);
    lv_timer_handler();
  }
  assert(ui.currentPage() == 1);
  ui.setDarkTheme(false);
  ui.gotoPage(6);
  ui.gotoPage(0);
  s.mood = PetMood::SLEEPING;
  s.task_count = 0;
  s.ap_remaining = 867.60;
  s.ap_today = 17.26;
  for (int day = 0; day < 8; ++day) {
    s.weekday = day % 7;
    ui.applyState(s);
    ui.setPlaying(day == 7, day == 7);
    unsigned changes = 0;
    for (int step = 0; step < 32; ++step) {
      lv_tick_inc(150);
      ui.tick(lv_tick_get());
      lv_refr_now(nullptr);
      if (memcmp(reference, frame, sizeof(frame))) ++changes;
      verify(ui, s);
      if (day == 1) {
        char path[50];
        snprintf(path, sizeof(path), ".pio/breathe%02d.rgb", step);
        save(path);
      }
    }
    assert(changes >= 10);
  }
  ui.setPlaying(false);
  s.mood = PetMood::WAITING;
  s.task_count = 3;
  s.agents_running = 2; s.agents_waiting = 1; s.agents_done_today = 9;
  s.tasks[0].elapsed_s = 78;
  s.tasks[1].elapsed_s = 245;
  s.tasks[2] = {"Cursor", "shell-cad", "running", "Exporting case_v3.step", 42};
  strcpy(s.printer_state, "printing");
  strcpy(s.printer_file, "shell_v3_cream.3mf");
  s.printer_layer = 142; s.printer_total_layers = 210;
  s.nozzle_c = 220; s.bed_c = 60; s.chamber_c = 38;
  const char* names[] = {"象牙白", "拿铁棕", "透明PETG", "哑光橘"};
  for (int i = 0; i < 4; ++i) {
    strcpy(s.materials[i], names[i]);
    s.remain[i] = 85 - 14 * i;
  }
  strcpy(s.time_str, "09:58"); strcpy(s.weather_icon, "sun");
  s.temp_c = 12; s.has_range = true; s.min_c = 4; s.max_c = 14; s.humidity = 38;
  s.ap_quota = 2000.00; s.ap_used = 900.00; s.ap_remaining = 1100.00; s.ap_today = 30.00;
  s.ap_quota_rem_pct = 55.0; s.ap_period_pct = 18; s.ap_agent_count = 3;
  s.ap_agents[0] = {"Grok Build 示例", 630.00};
  s.ap_agents[1] = {"TRAE", 200.00};
  s.ap_agents[2] = {"Agent C", 70.00};
  strcpy(s.ap_sync, "09:58:12"); strcpy(s.ap_health, "ok");
  ui.applyState(s);
  for (int i = 1; i < 7; ++i) {
    ui.gotoPage(i);
    verify(ui, s);
    char path[50];
    snprintf(path, sizeof(path), ".pio/page%d.rgb", i + 1);
    save(path);
  }
  for (int y : {245, 90, 55}) {
    swipe(input, 255, 45, y);
    assert(ui.currentPage() == 0);
    ui.gotoPage(6);
    lv_refr_now(nullptr);
    swipe(input, 45, 255, y);
    assert(ui.currentPage() == 5);
    swipe(input, 255, 45, 237);
    assert(ui.currentPage() == 6);
  }
  // A long press locks the play field for tilt, even over a full swipe distance.
  touch(input, 250, 310, true);
  lv_tick_inc(450);
  touch(input, 250, 310, true);
  touch(input, 50, 310, true);
  touch(input, 50, 310, false);
  ui.tick(lv_tick_get());
  lv_refr_now(nullptr);
  assert(ui.currentPage() == 6 && !ui.scrolling());
  // The first sprite should still be at the top: neither swiping nor holding
  // may consume a drop. Only releasing a tap can move it to the bottom.
  auto* game = lv_tileview_get_tile_active(tileview);
  auto* stage = lv_obj_get_child(game, -1);
  auto* first = lv_obj_get_child_by_type(stage, 0, &lv_image_class);
  assert(first && lv_obj_get_y(first) < 100);
  touch(input, 150, 360, true);
  lv_tick_inc(60);
  ui.tick(lv_tick_get());
  lv_refr_now(nullptr);
  assert(lv_obj_get_y(first) < 100);
  touch(input, 152, 362, false);
  lv_tick_inc(60);
  ui.tick(lv_tick_get());
  lv_refr_now(nullptr);
  assert(lv_obj_get_y(first) > 190 && ui.currentPage() == 6);
  for (int t = 0; t < 3; ++t) {
    tap(input, 60 + 100 * t, 90);
    tap(input, 155, 145);
    ui.setTilt(.5, .85, true);
    for (int i = 0; i < 24; ++i) {
      lv_tick_inc(60);
      ui.tick(lv_tick_get());
      verify(ui, s);
    }
  }
  ui.gotoPage(5);
  lv_refr_now(nullptr);
  tap(input, 116, 172);
  lv_tick_inc(2000);
  ui.tick(lv_tick_get());
  assert(hasLabel(tileview, "24:58"));
  tap(input, 116, 172);
  lv_tick_inc(3000);
  ui.tick(lv_tick_get());
  assert(hasLabel(tileview, "24:58"));
  tap(input, 210, 172);
  assert(hasLabel(tileview, "25:00"));
  tap(input, 80, 299);
  tap(input, 226, 299);
  assert(hasLabel(tileview, "1 / 8 杯") && hasLabel(tileview, "1 次"));
  tap(input, 80, 355);
  assert(ui.takeMuteToggle() && !ui.takeMuteToggle());
  tap(input, 226, 355);
  assert(!ui.ledEnabled());
  tap(input, 226, 423);
  assert(ui.dark());
  // Keep a completed action above a press in progress, never approve anything.
  s=PetState{};
  strcpy(s.time_str,"14:20");
  strcpy(s.date_str,"2026-12-29 Tue");
  s.link_live=true;s.weekday=1;strcpy(s.bridge_version,PET_VERSION);s.paired=true;
  ui.setThemeMode(0);
  ui.applyState(s);
  assert(!ui.dark() && !ui.night() && !ui.waterCount());
  tap(input,116,172);
  lv_tick_inc(300000);
  ui.tick(lv_tick_get());
  const auto preApply=lv_tick_get();
  lv_tick_inc(2);
  ui.showBurnToast(2.45);
  ui.tick(preApply);
  assert(ui.noticeVisible() && !ui.burnVisible());
  touch(input,90,18,true);
  s.alert_id=89;
  strcpy(s.alert_tool,"Codex");
  strcpy(s.alert_kind,"waiting");
  ui.applyState(s);
  touch(input,90,18,false);
  assert(ui.activeAlert()==89 && !ui.takeAck());
  lv_tick_inc(1958);ui.tick(lv_tick_get());
  assert(ui.remaining()==1198000 && ui.timerRunning());
  verify(ui,s);
  save(".pio/notice.rgb");
  s.battery=100;s.charging=true;
  ui.applyState(s);lv_refr_now(nullptr);
  // All top-bar content under the notice is fully occluded.
  assert(!memcmp(frame,reference,320*36*sizeof(uint16_t)));
  s.battery=-1;s.charging=false;ui.applyState(s);lv_refr_now(nullptr);
  tap(input,90,18);
  assert(ui.currentPage()==2 && ui.takeAck()==89 && !ui.activeAlert());
  ui.applyState(s);
  assert(!ui.noticeVisible() && ui.takeAck()==89);
  s.alert_id=90;ui.applyState(s);
  ui.showBurnToast(3.5);
  assert(!ui.burnVisible() && ui.sideClick() && ui.takeAck()==90 && ui.currentPage()==2);
  s.alert_id=0; s.ap_ready=s.ap_stale=s.weather_ready=s.weather_stale=true;
  s.weather_age=s.ap_age=7200;
  strcpy(s.printer_state,"paused");strcpy(s.printer_reason,"check");
  s.task_count=1;strcpy(s.tasks[0].tool,"Codex");strcpy(s.tasks[0].state,"waiting");s.tasks[0].uncertain=true;
  ui.applyState(s);verify(ui,s);
  assert(hasLabel(tileview,"待核实") && hasLabel(tileview,"已暂停 · 原因待确认"));
  ui.gotoPage(0);
  lv_refr_now(nullptr);
  tap(input,145,95);assert(ui.pets()==1);
  touch(input,155,202,true);ui.showBurnToast(2.5);assert(!ui.burnVisible());
  touch(input,155,204,false);
  ui.gotoPage(0);lv_refr_now(nullptr);
  lv_tick_inc(3000);ui.tick(lv_tick_get());
  ui.showBurnToast(2.45);ui.tick(lv_tick_get()-2);lv_refr_now(nullptr);
  assert(ui.burnVisible());
  tap(input,155,208);
  assert(!ui.burnVisible() && ui.currentPage()==0);
  s.alert_id=92;s.alert_page=4;strcpy(s.alert_tool,"X2D");
  ui.applyState(s);lv_refr_now(nullptr);
  tap(input,100,18);assert(ui.currentPage()==3 && ui.takeAck()==92);
  s.alert_id=0;
  ui.gotoPage(5);
  lv_refr_now(nullptr);
  strcpy(s.time_str,"23:30");ui.applyState(s);
  assert(ui.night() && ui.dark() && ui.quiet());
  tap(input,80,299);assert(ui.waterCount()==1);
  s.link_live=false;strcpy(s.date_str,"2026-12-30");s.weekday=2;
  ui.applyState(s);assert(!ui.waterCount());
  tap(input,80,299);s.link_live=true;strcpy(s.date_str,"2026-12-30 Wed");ui.applyState(s);
  assert(ui.waterCount()==1);
  lv_tick_inc(1200000);ui.tick(lv_tick_get());
  assert(ui.takeFinish() && !ui.takeFinish() && !ui.timerRunning());
  strcpy(s.time_str,"07:30");ui.applyState(s);
  assert(!ui.dark() && !ui.night());
  ui.gotoPage(7);lv_refr_now(nullptr);
  tap(input,246,52);assert(ui.infoOpen());
  ui.diagnostics(1,13,174);lv_refr_now(nullptr);bounds(lv_screen_active());save(".pio/diag.rgb");
  tap(input,170,421);assert(ui.fullRefresh());
  tap(input,158,80);assert(!ui.infoOpen());
  // Exercise the real Settings hit targets via the LVGL input driver.
  s=PetState{};
  s.link_live=s.paired=true;s.weekday=1;
  strcpy(s.date_str,"2026-12-29 Tue");strcpy(s.time_str,"16:45");
  strcpy(s.bridge_version,PET_VERSION);
  ui.networkStatus("","no_ap",0);
  ui.applyState(s);ui.tick(lv_tick_get());lv_refr_now(nullptr);
  assert(ui.currentPage()==7 && ui.themeMode()==PetUiManager::Automatic && !ui.dark());
  const auto beforeTheme=ui.themeChanges();
  const auto savedChoice=ui.accessoryChoice();
  const uint16_t lightBg=frame[320*374+5];
  tap(input,261,391);
  assert(ui.dark() && ui.themeMode()==PetUiManager::Dark);
  assert(frame[320*374+5]!=lightBg);
  const auto selectedDark=frame[320*392+236];
  // A single physical contact can split into multiple press/release pairs.
  tap(input,259,392);tap(input,262,392);
  assert(ui.dark() && ui.themeChanges()==beforeTheme+1 && frame[320*392+236]==selectedDark);
  for(int j=0;j<10;++j) {
    lv_tick_inc(1000);ui.applyState(s);ui.tick(lv_tick_get());lv_refr_now(nullptr);
    assert(ui.dark() && ui.themeMode()==PetUiManager::Dark);
  }
  verify(ui,s);save(".pio/theme-dark.rgb");
  ui.gotoPage(0);
  lv_refr_now(nullptr);
  assert(ui.currentPage()==0 && ui.dark() && frame[320*374+5]!=lightBg);
  ui.gotoPage(7);
  lv_refr_now(nullptr);
  assert(ui.currentPage()==7 && ui.dark());
  for(int j=0;j<35;++j)touch(input,181,392,true);
  touch(input,181,392,false);
  assert(!ui.dark() && ui.themeMode()==PetUiManager::Light && ui.themeChanges()==beforeTheme+2);
  assert(frame[320*374+5]==lightBg && ui.accessoryChoice()==savedChoice);
  verify(ui,s);save(".pio/theme-light.rgb");
  strcpy(s.time_str,"23:50");s.link_live=false;
  ui.applyState(s);
  assert(!ui.dark() && ui.quiet());
  s.link_live=true;ui.applyState(s);lv_refr_now(nullptr);
  assert(!ui.dark());
  tap(input,103,391);assert(ui.themeMode()==PetUiManager::Automatic && ui.dark());
  strcpy(s.time_str,"07:00");ui.applyState(s);assert(!ui.dark() && ui.quiet());
  strcpy(s.time_str,"19:00");ui.applyState(s);assert(ui.dark() && !ui.night());
  ui.setThemeMode(PetUiManager::Light);ui.applyState(s);assert(!ui.dark());
  ui.setThemeMode(PetUiManager::Dark);strcpy(s.time_str,"12:00");ui.applyState(s);assert(ui.dark());
  puts("PASS: Settings manual modes, split tap, 700ms hold, pixels, 10 heartbeats, pages, offline, automatic boundaries");
  for(int gap: {100,200,210,260,350}) {
    SideKey key;
    int single=0,dbl=0;
    for(int t=0;t<1100;++t) {
      auto result=key.sample(t,t<80 || (t>=80+gap && t<160+gap));
      single+=result==SideKey::Single;dbl+=result==SideKey::Double;
    }
    assert(single==(gap>260?2:0) && dbl==(gap>260?0:1));
  }
  SideKey key;
  int holds=0;
  for(int t=0;t<1850;++t) {
    auto result=key.sample(t,t<5 || (t>=50 && t<130) || (t>=289 && t<296) || (t>=300 && t<1460));
    assert(result==SideKey::None || result==SideKey::Hold);
    holds+=result==SideKey::Hold;
  }
  assert(holds==1);
  puts("PASS: timeouts, touch races, per-event ack, night, stale, IMU UI, side debounce, diagnostics");
  s.weekday=1;strcpy(s.date_str,"2026-12-29");strcpy(s.time_str,"10:00");ui.applyState(s);
  ui.gotoPage(5);lv_refr_now(nullptr);
  tap(input,260,55);assert(ui.planOpen());verify(ui,s);
  tap(input,235,71);verify(ui,s);
  tap(input,136,127);assert(ui.tryingPlan());verify(ui,s);
  tap(input,165,381);verify(ui,s);tap(input,120,381);verify(ui,s);
  tap(input,252,24);tap(input,252,24);assert(!ui.modal());
  strcpy(s.time_str,"10:45");ui.applyState(s);verify(ui,s);
  puts("PASS: settings, preferences, trial, due-state bounds, glyphs and redraws with Wi-Fi panel allocated");
  lv_mem_monitor_t mem{};
  lv_mem_monitor(&mem);
  printf("LVGL free: %u, largest: %u\n", unsigned(mem.free_size), unsigned(mem.free_biggest_size));
  puts("PASS: bilingual glyphs, both themes, accessories, moods, all pages, no stale pixels or redundant refresh");
}
