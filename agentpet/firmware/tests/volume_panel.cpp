// Host LVGL 9.2 test. Link with src/ui_manager.cpp and LVGL built with include/lv_conf.h.
#include "ui_manager.h"
#include <cassert>
#include <cstdio>

static uint16_t pixels[320 * 480];
static lv_indev_data_t pointer{};
static lv_indev_t* touch;
static int plays, lastPlayed, saves;
static bool allowSave;

static void input(int x, int y, bool down) {
  pointer.point = {x, y};
  pointer.state = down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
  lv_tick_inc(25);
  lv_indev_read(touch);
  lv_refr_now(nullptr);
}

static void tap(int x, int y) {
  input(x, y, true);
  input(x, y, false);
}

int main() {
  assert(AudioLevel::gain(0) == 0);
  assert(AudioLevel::normalize(20)==20 && AudioLevel::normalize(255)==77);
  for (int i=1;i<=100;i++) assert(AudioLevel::gain(i)>AudioLevel::gain(i-1));
  assert(AudioLevel::fromLegacy(0)==0 && AudioLevel::fromLegacy(30)==23);
  assert(AudioLevel::fromLegacy(100)==77 && AudioLevel::fromLegacy(108)==83);
  assert(AudioLevel::fromLegacy(130)==100);
  assert(AudioLevel::gain(77)==0.70794578f);
  assert(AudioLevel::gain(83)==0.70794578f*1.08f);
  assert(AudioLevel::gain(100)>.920f && AudioLevel::gain(100)<.921f);
  assert(AudioLevel::gain(AudioLevel::noticeMax)==0.70794578f*(.42f*.42f));
  lv_init();
  // Match the 3.5B LVGL pool, including the diagnostics and notification UI.
  alignas(16) static uint8_t extra[96 * 1024];
  assert(lv_mem_add_pool(extra,sizeof(extra)));
  auto* disp = lv_display_create(320, 480);
  lv_display_set_buffers(disp, pixels, nullptr, sizeof(pixels), LV_DISPLAY_RENDER_MODE_DIRECT);
  lv_display_set_flush_cb(disp, [](lv_display_t* d, const lv_area_t*, uint8_t*) { lv_display_flush_ready(d); });
  touch = lv_indev_create();
  lv_indev_set_type(touch, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(touch, [](lv_indev_t*, lv_indev_data_t* data) { *data = pointer; });
  PetUiManager ui;
  ui.init(50, [](uint8_t level) { ++plays; lastPlayed = level; return true; },
          [](uint8_t) { ++saves; return allowSave; });
  PetState live;
  live.link_live = true;
  ui.applyState(live);
  lv_refr_now(disp);
  tap(270, 18);
  assert(ui.volumeOpen() && ui.volume() == 50);
  tap(264, 280);
  tap(264, 280);
  ui.applyState(live);
  assert(!plays && !saves);
  tap(160, 280);
  assert(lastPlayed == 60 && plays == 1);
  tap(160, 280);
  assert(plays == 1);
  ui.setPlaying(false);
  tap(88, 410);
  assert(!ui.volumeOpen() && ui.volume() == 50 && !saves);
  tap(270, 18);
  tap(56, 280);
  tap(160, 280);
  assert(lastPlayed == 45);
  ui.setPlaying(false);
  input(76, 204, true);
  input(148, 204, true);
  input(148, 204, false);
  assert(plays == 2 && ui.currentPage() == 0);
  tap(160, 280);
  assert(lastPlayed >= 44 && lastPlayed <= 46);
  ui.setPlaying(false);
  tap(232, 410);
  assert(saves == 1 && ui.volumeOpen() && ui.volume() == 50);
  allowSave = true;
  tap(232, 410);
  assert(saves == 2 && !ui.volumeOpen() && ui.volume() == lastPlayed);
  tap(270, 18);
  for (int i = 0; i < 21; ++i) tap(56, 280);
  assert(ui.playbackVolume() == 0);
  assert(ui.playbackVolume() == 0);
  tap(160, 280);
  assert(plays == 3);
  tap(232, 410);
  assert(ui.volume() == 0);
  tap(270, 18);
  tap(252, 52);
  assert(ui.playbackVolume() == AudioLevel::normal);
  for (int i = 0; i < 21; ++i) tap(264, 280);
  assert(ui.playbackVolume() == 100);
  tap(232, 410);
  assert(ui.volume() == 100 && !ui.volumeOpen());
  puts("PASS: touch, steps, drag, preview, busy, cancel, save/retry, mute, 0-100 scale, legacy migration and all 101 gains");
}
