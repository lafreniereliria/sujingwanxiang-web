#include "ui_manager.h"
#include "ui_widgets.h"
#include "page_swipe.h"
#include <cstdio>
#include <cstring>
#include <initializer_list>

extern "C" {
LV_FONT_DECLARE(pet_sc_12)
LV_FONT_DECLARE(pet_sc_14)
LV_FONT_DECLARE(pet_sc_18)
LV_FONT_DECLARE(pet_sc_28)
LV_FONT_DECLARE(pet_sc_34)
LV_FONT_DECLARE(pet_sc_56)
}

struct Accessory {
  const char* name;
  int x, y;
  lv_image_dsc_t image;
};
#include "generated/accessories.inc"

namespace Widgets {

// 内置 Montserrat 是 4 bpp 灰度字形。仅调整解码后的覆盖率，不偏移或叠绘文字。
// 去掉最浅的边缘，提高笔画中心的实色比例，同时保留斜线和圆弧的抗锯齿。
static const void* crispBitmap(lv_font_glyph_dsc_t* glyph, lv_draw_buf_t* buf) {
  const void* bitmap = lv_font_get_bitmap_fmt_txt(glyph, buf);
  if (!bitmap || glyph->format != LV_FONT_GLYPH_FORMAT_A4) return bitmap;
  static constexpr uint8_t coverage[16] = {
      0, 0, 0, 16, 42, 76, 108, 140, 173, 202, 226, 243, 255, 255, 255, 255};
  for (uint16_t y = 0; y < glyph->box_h; ++y) {
    uint8_t* row = buf->data + y * buf->header.stride;
    for (uint16_t x = 0; x < glyph->box_w; ++x) row[x] = coverage[row[x] >> 4];
  }
  return bitmap;
}

static lv_font_t crispFont(lv_font_t base, const lv_font_t* fallback = nullptr) {
  base.get_glyph_bitmap = crispBitmap;
  base.fallback = fallback;
  return base;
}

const lv_font_t smallFont = crispFont(pet_sc_12);
const lv_font_t titleFont = crispFont(pet_sc_14, &smallFont);
const lv_font_t priceFont = crispFont(pet_sc_18, &titleFont);
const lv_font_t bodyFont = crispFont(lv_font_montserrat_16, &titleFont);
const lv_font_t weatherFont = crispFont(lv_font_montserrat_20, &titleFont);
const lv_font_t balanceFont = crispFont(pet_sc_28, &weatherFont);
const lv_font_t timerFont = crispFont(pet_sc_34);
const lv_font_t timeFont = crispFont(pet_sc_56);
const lv_font_t clockFont = crispFont(lv_font_montserrat_48);

bool updateLabel(lv_obj_t* label, const char* value) {
  if (strcmp(lv_label_get_text(label), value) == 0) return false;
  lv_label_set_text(label, value);
  return true;
}

void updateBackground(lv_obj_t* obj, uint32_t color) {
  if (!lv_color_eq(lv_obj_get_style_bg_color(obj, LV_PART_MAIN), hex(color))) {
    lv_obj_set_style_bg_color(obj, hex(color), 0);
  }
}

void textColor(lv_obj_t* obj, uint32_t color) {
  if (!lv_color_eq(lv_obj_get_style_text_color(obj, 0), hex(color)))
    lv_obj_set_style_text_color(obj, hex(color), 0);
}

lv_obj_t* box(lv_obj_t* parent, int x, int y, int w, int h, int radius) {
  auto* obj = lv_obj_create(parent);
  lv_obj_remove_style_all(obj);
  lv_obj_set_size(obj, w, h);
  lv_obj_set_pos(obj, x, y);
  lv_obj_set_style_radius(obj, radius, 0);
  lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
  lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_clear_flag(obj, LV_OBJ_FLAG_CLICKABLE);
  return obj;
}

void setHidden(lv_obj_t* obj, bool hidden) {
  if (lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN) == hidden) return;
  if (hidden) lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_clear_flag(obj, LV_OBJ_FLAG_HIDDEN);
}

lv_obj_t* caption(lv_obj_t* parent, const char* text, int x, int y,
                  const lv_font_t* font, lv_align_t align) {
  auto* label = lv_label_create(parent);
  lv_obj_set_style_text_font(label, font, 0);
  lv_label_set_text(label, text);
  lv_obj_align(label, align, x, y);
  return label;
}

void gradient(lv_obj_t* obj, uint32_t start, uint32_t end) {
  updateBackground(obj, start);
  if (!lv_color_eq(lv_obj_get_style_bg_grad_color(obj, 0), hex(end)))
    lv_obj_set_style_bg_grad_color(obj, hex(end), 0);
  if (lv_obj_get_style_bg_grad_dir(obj, 0) != LV_GRAD_DIR_HOR)
    lv_obj_set_style_bg_grad_dir(obj, LV_GRAD_DIR_HOR, 0);
}

}  // namespace Widgets
using namespace Widgets;

void PetUiManager::init(uint8_t volume, VolumeAction preview, VolumeAction save) {
  lv_style_init(&surface_style_);
  lv_style_init(&secondary_style_);
  volume_ = AudioLevel::normalize(volume);
  preview_ = preview;
  save_ = save;
  root_ = lv_screen_active();
  lv_obj_set_style_pad_all(root_, 0, 0);
  lv_obj_set_style_text_font(root_, &bodyFont, 0);
  lv_obj_set_style_bg_opa(root_, LV_OPA_COVER, 0);
  lv_obj_clear_flag(root_, LV_OBJ_FLAG_SCROLLABLE);

  buildTopBar();

  tileview_ = lv_tileview_create(root_);
  lv_obj_set_size(tileview_, 320, 444);
  lv_obj_align(tileview_, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_obj_set_style_bg_opa(tileview_, LV_OPA_TRANSP, 0);
  // 默认主题会给 tileview 单独设置屏幕字体，不能只修改 root。
  lv_obj_set_style_text_font(tileview_, &bodyFont, 0);
  lv_obj_set_scrollbar_mode(tileview_, LV_SCROLLBAR_MODE_OFF);
  // LVGL owns tracking while pressed. Do not run a second velocity-based
  // animation after release: the panel may still be drawing the previous drag.
  lv_obj_clear_flag(tileview_, LV_OBJ_FLAG_SCROLL_ELASTIC);
  lv_obj_clear_flag(tileview_, LV_OBJ_FLAG_SCROLL_MOMENTUM);
  lv_obj_set_scroll_snap_x(tileview_, LV_SCROLL_SNAP_NONE);
  for (auto* in=lv_indev_get_next(nullptr); in; in=lv_indev_get_next(in))
    if (lv_indev_get_type(in)==LV_INDEV_TYPE_POINTER)
      for (auto code : {LV_EVENT_PRESSED,LV_EVENT_RELEASED,LV_EVENT_SHORT_CLICKED,LV_EVENT_CLICKED})
        lv_indev_add_event_cb(in,onPointer,code,this);
  lv_obj_add_event_cb(tileview_, onTileEvent, LV_EVENT_SCROLL_THROW_BEGIN, this);
  lv_obj_add_event_cb(tileview_, onTileEvent,
                      lv_event_code_t(LV_EVENT_SCROLL_END | LV_EVENT_PREPROCESS), this);
  lv_obj_add_event_cb(tileview_, onTileEvent, LV_EVENT_VALUE_CHANGED, this);

  for (uint8_t i = 0; i < kPageCount; ++i) {
    tiles_[i] = lv_tileview_add_tile(tileview_, i, 0, LV_DIR_HOR);
    lv_obj_set_style_pad_all(tiles_[i], 0, 0);
    lv_obj_clear_flag(tiles_[i], LV_OBJ_FLAG_SCROLLABLE);
  }

  buildPage1Home(tiles_[0]);
  buildPage2AgentPlan(tiles_[1]);
  buildPage3Agents(tiles_[2]);
  buildPage4Printer(tiles_[3]);
  buildPage5Clock(tiles_[4]);
  buildPage6Pomodoro(tiles_[5]);
  buildPage7Toy(tiles_[6]);
  lv_tileview_set_tile_by_index(tileview_, 0, 0, LV_ANIM_OFF);

  for (auto& dot : dots_) dot = box(root_, 0, 464, 6, 6, 3);

  buildDrawer();
  buildBurn();
  buildInteraction();
  buildVolumePanel();
  applyThemeColors();
  refreshSettings(lv_tick_get());
}

static lv_obj_t* makeButton(lv_obj_t* parent, const char* text, int w, int h,
                            int x, int y, uint32_t color) {
  lv_obj_t* btn = lv_button_create(parent);
  lv_obj_set_size(btn, w, h);
  lv_obj_set_style_pad_all(btn, 0, 0);
  lv_obj_set_style_radius(btn, 12, 0);
  lv_obj_set_style_shadow_width(btn, 0, 0);
  lv_obj_set_style_bg_color(btn, hex(color), 0);
  lv_obj_set_style_text_color(btn, hex(0xFFFFFF), 0);
  lv_obj_align(btn, LV_ALIGN_TOP_MID, x, y);
  lv_obj_t* lbl = lv_label_create(btn);
  lv_label_set_text(lbl, text);
  lv_obj_center(lbl);
  return btn;
}

void PetUiManager::buildTopBar() {
  lv_obj_t* bar = lv_obj_create(root_);
  lv_obj_set_size(bar, 320, 36);
  lv_obj_align(bar, LV_ALIGN_TOP_MID, 0, 0);
  lv_obj_set_style_bg_opa(bar, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(bar, 0, 0);
  lv_obj_set_style_pad_ver(bar, 0, 0);
  lv_obj_set_style_pad_hor(bar, 14, 0);
  lv_obj_clear_flag(bar, LV_OBJ_FLAG_SCROLLABLE);

  top_time_lbl_ = caption(bar, "--:--", 0, 5, &titleFont, LV_ALIGN_LEFT_MID);
  top_bat_lbl_ = caption(bar, "", -67, 5, &smallFont, LV_ALIGN_RIGHT_MID);
  wifi_icon_ = caption(bar, LV_SYMBOL_WIFI, -118, 5, &lv_font_montserrat_16, LV_ALIGN_RIGHT_MID);
  usb_icon_ = caption(bar, LV_SYMBOL_USB, -141, 5, &lv_font_montserrat_14, LV_ALIGN_RIGHT_MID);
  volume_btn_ = makeButton(bar, "", 64, 32, 0, 0, 0);
  lv_obj_set_style_bg_opa(volume_btn_, LV_OPA_TRANSP, 0);
  lv_obj_set_style_text_font(volume_btn_, &lv_font_montserrat_14, 0);
  lv_obj_align(volume_btn_, LV_ALIGN_RIGHT_MID, 0, 2);
  lv_obj_align(lv_obj_get_child(volume_btn_, 0), LV_ALIGN_RIGHT_MID, 0, 3);
  lv_obj_set_ext_click_area(volume_btn_, 7);
}

void PetUiManager::buildVolumePanel() {
  // 独立于 tileview，拖动音量不会触发左右翻页。
  volume_overlay_ = lv_obj_create(root_);
  lv_obj_set_size(volume_overlay_, lv_pct(100), lv_pct(100));
  lv_obj_set_style_pad_all(volume_overlay_, 0, 0);
  lv_obj_set_style_border_width(volume_overlay_, 0, 0);
  lv_obj_set_style_radius(volume_overlay_, 0, 0);
  lv_obj_set_style_bg_color(volume_overlay_, hex(0x141B22), 0);
  lv_obj_set_style_text_color(volume_overlay_, hex(0xFAF5EC), 0);
  lv_obj_clear_flag(volume_overlay_, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(volume_overlay_, LV_OBJ_FLAG_HIDDEN);
  auto* title = lv_label_create(volume_overlay_);
  lv_obj_set_style_text_font(title, &weatherFont, 0);
  lv_label_set_text(title, "Speaker volume");
  lv_obj_align(title, LV_ALIGN_TOP_LEFT, 20, 40);
  mute_btn_ = makeButton(volume_overlay_, "Mute", 98, 42, 92, 31, 0x344453);

  volume_pct_ = lv_label_create(volume_overlay_);
  lv_obj_set_style_text_font(volume_pct_, &clockFont, 0);
  lv_obj_align(volume_pct_, LV_ALIGN_TOP_MID, 0, 94);
  slider_ = lv_slider_create(volume_overlay_);
  lv_slider_set_range(slider_, AudioLevel::low, AudioLevel::high);
  lv_slider_set_value(slider_, volume_, LV_ANIM_OFF);
  lv_obj_set_size(slider_, 240, 16);
  lv_obj_align(slider_, LV_ALIGN_TOP_MID, 0, 196);
  lv_obj_set_ext_click_area(slider_, 18);
  lv_obj_set_style_bg_color(slider_, hex(0x445363), LV_PART_MAIN);
  lv_obj_set_style_bg_color(slider_, hex(0x5ACBA7), LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(slider_, hex(0xFFFFFF), LV_PART_KNOB);
  lv_obj_set_style_pad_all(slider_, 9, LV_PART_KNOB);
  lv_obj_add_event_cb(slider_, onVolumeEvent, LV_EVENT_VALUE_CHANGED, this);

  quieter_ = makeButton(volume_overlay_, "-5", 64, 54, -104, 254, 0x344453);
  test_btn_ = makeButton(volume_overlay_, "Test", 116, 54, 0, 254, 0x186650);
  louder_ = makeButton(volume_overlay_, "+5", 64, 54, 104, 254, 0x344453);
  volume_hint_ = lv_label_create(volume_overlay_);
  lv_obj_set_style_text_color(volume_hint_, hex(0xCEDAE1), 0);
  lv_obj_align(volume_hint_, LV_ALIGN_TOP_MID, 0, 332);
  cancel_btn_ = makeButton(volume_overlay_, "Cancel", 128, 54, -72, 386, 0x344453);
  save_btn_ = makeButton(volume_overlay_, "Save", 128, 54, 72, 386, 0x186650);
  lv_obj_t* buttons[] = {volume_btn_, mute_btn_, quieter_, louder_, test_btn_, cancel_btn_, save_btn_};
  for (auto* btn : buttons) lv_obj_add_event_cb(btn, onVolumeEvent, LV_EVENT_CLICKED, this);
  updateVolumeText();
}

bool PetUiManager::volumeOpen() const {
  return volume_overlay_ && !lv_obj_has_flag(volume_overlay_, LV_OBJ_FLAG_HIDDEN);
}

uint8_t PetUiManager::playbackVolume() const {
  if (!volumeOpen()) return volume_;
  return draft_muted_ ? 0 : lv_slider_get_value(slider_);
}

void PetUiManager::updateVolumeText() {
  char buf[16];
  snprintf(buf, sizeof(buf), "%s %u%%", (volume_ && !muted_) ? LV_SYMBOL_VOLUME_MAX : LV_SYMBOL_MUTE, volume_);
  updateLabel(lv_obj_get_child(volume_btn_, 0), buf);
  const int level = playbackVolume();
  updateTestButton();
  snprintf(buf, sizeof(buf), "%d%%", level);
  updateLabel(volume_pct_, buf);
  updateLabel(lv_obj_get_child(mute_btn_, 0), !level ? "Unmute" : "Mute");
  updateLabel(volume_hint_, !level ? "Silent" : muted_ ? "Save to unmute" : "0% min   /   100% max");
}

void PetUiManager::setPlaying(bool playing, bool music) {
  if (music_ != music) {
    music_ = music;
    updateAccessory();
    audioMeter(nullptr);
    updateFace();
  }
  if (playing_ == playing) return;
  playing_ = playing;
  updateTestButton();
}

void PetUiManager::updateTestButton() {
  // Changing LV_STATE_DISABLED can reset the active pointer in LVGL.
  // Do not disturb the inline slider when its drag crosses zero.
  if (!volumeOpen()) return;
  const bool silent = muted_ || !playbackVolume();
  lv_obj_set_state(test_btn_, LV_STATE_DISABLED, playing_ || silent);
  updateLabel(lv_obj_get_child(test_btn_, 0), playing_ ? "Playing" : silent ? "Muted" : "Test");
}

void PetUiManager::onVolumeEvent(lv_event_t* event) {
  auto& ui = *static_cast<PetUiManager*>(lv_event_get_user_data(event));
  auto* target = lv_event_get_current_target(event);
  int level = lv_slider_get_value(ui.slider_);
  if (target == ui.volume_btn_) {
    ui.settings_.armed = false;
    ui.refreshSettings(lv_tick_get());
    ui.draft_muted_ = !ui.volume_ || ui.muted_;
    lv_slider_set_value(ui.slider_, ui.volume_, LV_ANIM_OFF);
    lv_obj_clear_flag(ui.volume_overlay_, LV_OBJ_FLAG_HIDDEN);
  } else if (target == ui.mute_btn_) {
    if (!level) {
      lv_slider_set_value(ui.slider_,ui.volume_ ? ui.volume_ : defaultVolume,LV_ANIM_OFF);
      ui.draft_muted_=false;
    } else ui.draft_muted_ = !ui.draft_muted_;
  } else if (target == ui.slider_) {
    ui.draft_muted_ = false;
  } else if (target == ui.quieter_ || target == ui.louder_) {
    ui.draft_muted_ = false;
    lv_slider_set_value(ui.slider_, level + (target == ui.louder_ ? 5 : -5), LV_ANIM_OFF);
  } else if (target == ui.test_btn_) {
    if (!level || ui.draft_muted_ || ui.muted_) return;
    if (!ui.preview_ || !ui.preview_(level)) {
      updateLabel(ui.volume_hint_, "Check mute or speaker");
      return;
    }
    ui.setPlaying(true);
  } else if (target == ui.save_btn_ || target == ui.cancel_btn_) {
    level = ui.playbackVolume();
    if (target == ui.save_btn_ && level != ui.volume_ && !(ui.muted_ && !level && lv_slider_get_value(ui.slider_)>0)) {
      if (!ui.save_ || !ui.save_(level)) {
        updateLabel(ui.volume_hint_, "Save failed. Retry.");
        return;
      }
      ui.volume_ = level;
    }
    // Side-key mute is temporary. Cancel preserves it. An explicit, nonzero
    // Save must release it, even when the stored slider level is unchanged.
    if (target == ui.save_btn_ && level && ui.muted_) ui.mute_toggle_ = true;
    lv_obj_add_flag(ui.volume_overlay_, LV_OBJ_FLAG_HIDDEN);
    ui.refreshSettings(lv_tick_get());
  }
  ui.updateVolumeText();
}

void PetUiManager::buildPage1Home(lv_obj_t* p) {
  // Tile origin is 36px below the top edge. Keep the 292px content column.
  lv_obj_set_style_pad_all(p, 0, 0);
  face_ = box(p, 0, 0, 320, 136, 0);
  lv_obj_add_flag(face_,LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(face_, [](lv_event_t* ev) {
      static_cast<PetUiManager*>(lv_event_get_user_data(ev))->pet();
  },LV_EVENT_SHORT_CLICKED,this);
  lv_obj_set_style_bg_opa(face_, LV_OPA_TRANSP, 0);
  buildEyes();
  for (int i = 0; i < 2; ++i) {
    cheeks_[i] = box(face_, 107 + 90 * i, 92, 15, 8, 5);
  }
  mouth_ = lv_arc_create(face_);
  lv_obj_remove_style_all(mouth_);
  lv_obj_clear_flag(mouth_, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_arc_width(mouth_, 3, LV_PART_MAIN);
  lv_obj_set_style_arc_rounded(mouth_, true, LV_PART_MAIN);
  lv_obj_set_style_arc_opa(mouth_, LV_OPA_TRANSP, LV_PART_INDICATOR);
  accessory_ = lv_image_create(face_);
  lv_obj_add_flag(accessory_, LV_OBJ_FLAG_HIDDEN);
  sparkle_ = box(face_, 0, 0, 4, 4, 2);
  setHidden(sparkle_, true);
  zzz_ = caption(p, "z", 228, 58, &titleFont);
  setHidden(zzz_, true);
  day_lbl_ = caption(p, "等待同步", 14, 9);
  mood_lbl_ = caption(p, "", -14, 9, &smallFont, LV_ALIGN_TOP_RIGHT);
  for (auto* pill : {day_lbl_, mood_lbl_}) {
    lv_obj_set_style_pad_hor(pill, 9, 0);
    lv_obj_set_style_pad_ver(pill, 3, 0);
    lv_obj_set_style_radius(pill, 11, 0);
    lv_obj_set_style_bg_opa(pill, LV_OPA_COVER, 0);
  }
  lv_obj_set_ext_click_area(day_lbl_, 6);

  home_ap_card_ = box(p, 14, 142, 292, 52, 13);
  lv_obj_set_style_border_color(home_ap_card_, hex(0x85714E), 0);
  lv_obj_set_style_border_width(home_ap_card_, 1, 0);
  textColor(home_ap_card_, 0xFFFFFF);
  gradient(box(home_ap_card_, 12, 18, 20, 15, 3), 0xF5D276, 0xC99430);
  textColor(caption(home_ap_card_, "AgentPlan 余量", 40, 6), 0xDFE4ED);
  home_ap_rem_ = caption(home_ap_card_, "--", 40, 23, &priceFont);
  home_ap_today_ = caption(home_ap_card_, "", -12, 9, &smallFont, LV_ALIGN_TOP_RIGHT);
  home_ap_days_ = caption(home_ap_card_, "", -12, 26, &smallFont, LV_ALIGN_TOP_RIGHT);
  textColor(home_ap_days_, 0xDFE4ED);

  for (int i = 0; i < 2; ++i) {
    auto* task = task_cards_[i] = box(p, 14, 202 + i * 63, 292, 56, 13);
    task_titles_[i] = caption(task, "", 12, 9, &titleFont);
    task_subtitles_[i] = caption(task, "", 12, 30);
    for (auto* line : {task_titles_[i], task_subtitles_[i]}) {
      lv_obj_set_size(line, 266, 18);
      lv_label_set_long_mode(line, LV_LABEL_LONG_CLIP);
    }
  }
  lv_obj_add_flag(task_cards_[1], LV_OBJ_FLAG_HIDDEN);
  printer_card_ = box(p, 14, 352, 292, 68, 13);
  caption(printer_card_, "BAMBU X2D", 12, 9, &titleFont);
  home_x2d_lbl_ = caption(printer_card_, "", -12, 9, &titleFont, LV_ALIGN_TOP_RIGHT);
  home_x2d_bar_ = lv_bar_create(printer_card_);
  lv_obj_set_size(home_x2d_bar_, 266, 7);
  lv_obj_set_pos(home_x2d_bar_, 12, 31);
  lv_bar_set_range(home_x2d_bar_, 0, 100);
  lv_obj_set_style_bg_opa(home_x2d_bar_, LV_OPA_COVER, 0);
  ams_lbl_ = caption(printer_card_, "AMS 2 Pro", 12, 45);
  for (int i = 0; i < 4; ++i) {
    auto* dot = swatches_[i] = box(printer_card_, 205 + 20 * i, 45, 13, 13, 7);
    lv_obj_set_style_border_width(dot, 1, 0);
    lv_obj_set_style_border_color(dot, hex(0x988F84), 0);
  }
  for (auto* item : {day_lbl_, home_ap_card_, task_cards_[0], task_cards_[1], printer_card_}) {
    lv_obj_add_flag(item, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(item, onHomeClick, LV_EVENT_CLICKED, this);
  }
}

void PetUiManager::onHomeClick(lv_event_t* e) {
  auto& ui = *static_cast<PetUiManager*>(lv_event_get_user_data(e));
  auto* item = lv_event_get_current_target(e);
  if (item == ui.day_lbl_) {
    if ((ui.music_ && ui.music_motion_) || ui.accessory_idx_ >= 7) return;
    if (ui.accessory_choice_ == 7) {
      ui.accessory_idx_ = (ui.accessory_idx_ + 1) % 7;
      ui.updateAccessory();
    } else ui.setAccessory((ui.accessory_idx_ + 1) % 7);
  } else {
    ui.gotoPage(item == ui.home_ap_card_ ? 1 : item == ui.printer_card_ ? 3 : 2);
  }
}

void PetUiManager::setAccessory(uint8_t choice) {
  if (choice > 7) choice = 7;
  if (choice != accessory_choice_) ++accessory_changes_;
  accessory_choice_ = choice;
  accessory_idx_ = accessory_choice_ == 7 ? weekday_ : accessory_choice_;
  updateAccessory();
}

void PetUiManager::updateAccessory() {
  if (settings_.style) {
    const char* name = accessory_idx_ < 7 ? accessories[accessory_idx_].name : "等待同步";
    updateLabel(settings_.style, name);
    textColor(settings_.style, accessory_choice_ == 7 ? (dark_ ? 0x62d6aa : 0x157459)
                                                      : (dark_ ? 0xf4b862 : 0x96500d));
  }
  const bool headphones = music_ && music_motion_;
  const int index = headphones ? 7 : accessory_idx_;
  setHidden(sparkle_, true);
  if (!headphones && index >= 7) {
    lv_obj_add_flag(accessory_, LV_OBJ_FLAG_HIDDEN);
    updateLabel(day_lbl_, "等待同步");
    return;
  }
  const auto& art = accessories[index];
  updateLabel(day_lbl_, art.name);
  lv_image_set_src(accessory_, &art.image);
  lv_obj_set_pos(accessory_, 72 + art.x, (index == 0 || headphones ? 12 : 20) + art.y);
  lv_obj_clear_flag(accessory_, LV_OBJ_FLAG_HIDDEN);
}

void PetUiManager::animateFace(uint32_t now) {
  using namespace EyeMotion;
  const bool headphones = music_ && music_motion_;
  const bool sleeping = mood_ == PetMood::SLEEPING && !headphones;
  const int index = headphones ? 7 : accessory_idx_;
  const uint32_t interval = sleeping ? 150 : headphones ? 48 : full_refresh_ ? 48 : 32;
  const uint32_t dt=now-last_motion_;
  if(dt<interval || burnVisible()) return;
  // Lock to a fixed cadence. Skip missed deadlines after a swipe or a modal.
  last_motion_=now-dt%interval;
  const auto p=pose(last_motion_,mood_==PetMood::CODING,sleeping);
  const int bob=headphones ? 3-int(energy_)/31 : p.bob;
  const uint32_t period=headphones?1400:sleeping?4200:3200;
  const int sway=nearest(3*wave(last_motion_+period/4,period));
  lv_obj_set_pos(face_,headphones?sway:0,bob);
  if(!sleeping && !eye_smile_ && !headphones){
    paintEyes(p);
    ++eye_frame_;
    // Don't hand a new pose to LVGL halfway through its next 16 ms period.
    if(auto* timer=lv_display_get_refr_timer(nullptr)) lv_timer_ready(timer);
  }
  const int t = last_motion_ % 3600;
  setHidden(zzz_, !sleeping || t >= 3000);
  if (sleeping && t < 3000) {
    updateLabel(zzz_, t < 1000 ? "z" : t < 2000 ? "zz" : "Zzz");
    lv_obj_set_pos(zzz_, 229 + t / 230, 66 - t / 115);
  }
  if (index >= 7 && !headphones) return;
  const auto& art = accessories[index];
  int x = 72 + art.x, y = (index == 0 || headphones ? 12 : 20) + art.y;
  const bool glasses = index == 1 || index == 4;
  if (glasses) {
    // Reflection travels across one lens at a time; keep it inside the glass.
    const int sweep = t % 1800;
    setHidden(sparkle_, sweep >= 950);
    if (sweep < 950) {
      const int lens = index == 1 ? 48 : 35;
      lv_obj_set_pos(sparkle_, 121 + (t / 1800) * lens + sweep / 34, y + (index == 1 ? 9 : 12));
      updateBackground(sparkle_, 0xFFFFFF);
    }
  } else if (index == 0) {
    y += sway;
    setHidden(sparkle_, t % 1800 >= 1300);
    lv_obj_set_pos(sparkle_, x + 22 + sway, y + 4 - (t % 1800) / 90);
    updateBackground(sparkle_, 0xC59B6D);
  } else {
    x += index == 5 ? 2 * sway : sway;
    y += index == 7 ? bob : -1;
    setHidden(sparkle_, index != 6 || t % 1800 > 540);
    if (index == 6) {
      lv_obj_set_pos(sparkle_, x + 25, y + 11);
      updateBackground(sparkle_, 0xFFF4D1);
    }
  }
  lv_obj_set_pos(accessory_, x, y);
}

void PetUiManager::applyThemeColors() {
  const uint32_t bg = dark_ ? 0x0F1218 : 0xFAF5EC;
  const uint32_t fg = dark_ ? 0xF3F6FA : 0x2E2620;
  const uint32_t card = dark_ ? 0x1A202B : 0xEFE7DA;
  const uint32_t muted = dark_ ? 0xB4BFCE : 0x695C52;
  const uint32_t green = dark_ ? 0x4CE0B3 : 0x228365;
  updateBackground(root_, bg);
  updateBackground(drawer_, bg);
  for (auto* obj : {root_, tileview_, top_time_lbl_, volume_btn_}) textColor(obj, fg);
  lv_style_set_bg_color(&surface_style_, hex(card));
  lv_style_set_text_color(&secondary_style_, hex(muted));
  lv_obj_report_style_change(&surface_style_);
  lv_obj_report_style_change(&secondary_style_);
  updateBackground(plan_.receipt, dark_ ? 0x171C26 : 0xFFFDF8);
  for (int i = 0; i < 3; ++i) {
    if (toy_.theme != i) {
      updateBackground(toy_.tabs[i], card);
      textColor(toy_.tabs[i], fg);
    }
  }
  textColor(zzz_, dark_ ? 0x88ADCB : 0x847970);
  updateControls(lv_tick_get());
  for (auto* obj : {task_cards_[0], task_cards_[1], printer_card_}) {
    updateBackground(obj, card);
    lv_obj_set_style_border_width(obj, 1, 0);
    lv_obj_set_style_border_color(obj, hex(dark_ ? 0x2B303A : 0xE4DCCF), 0);
  }
  for (auto* obj : {day_lbl_, mood_lbl_}) updateBackground(obj, card);
  for (auto* obj : {day_lbl_, ams_lbl_, top_bat_lbl_, task_subtitles_[0], task_subtitles_[1]})
    textColor(obj, muted);
  textColor(home_x2d_lbl_, green);
  updateBackground(home_x2d_bar_, dark_ ? 0x353D49 : 0xDAD3C9);
  lv_obj_set_style_bg_color(home_x2d_bar_, hex(dark_ ? green : 0x2D9C78), LV_PART_INDICATOR);
  for (auto* obj : cheeks_) updateBackground(obj, dark_ ? 0x7A4847 : 0xF5BAB0);
  updateFace();
  updateAccessory();
  updateDots();
}

void PetUiManager::updateDots() {
  int x = 160 - kPageCount * 6 - 3;
  for (uint8_t i = 0; i < kPageCount; ++i) {
    const bool active = (page_idx_==kSettings ? origin_ : page_idx_) == i;
    lv_obj_set_x(dots_[i], x);
    lv_obj_set_width(dots_[i], active ? 18 : 6);
    updateBackground(dots_[i], active ? (dark_ ? 0xF3F6FA : 0x2E2620)
                                      : (dark_ ? 0x465061 : 0xD5CCC0));
    x += active ? 24 : 12;
  }
}

void PetUiManager::setDarkTheme(bool dark) {
  setThemeMode(dark ? Dark : Light);
}

void PetUiManager::setEyeBlink(bool closed) {
  blink_ = closed;
  if (mood_ != PetMood::SLEEPING && mood_ != PetMood::DONE && !(music_ && music_motion_)) updateFace();
}

void PetUiManager::updateFace() {
  const bool headphones = music_ && music_motion_;
  const bool sleep = mood_ == PetMood::SLEEPING && !headphones;
  const bool error = mood_ == PetMood::ERROR;
  const bool surprised = mood_ == PetMood::WAITING || mood_ == PetMood::BURN;
  const bool happy = mood_ == PetMood::DONE || ((headphones || happy_pet_) && !error && !surprised && !sleep);
  const bool outline = error || mood_ == PetMood::CODING;
  const uint32_t ink = dark_ ? 0x7BE0FF : 0x2E2620;
  uint32_t color = ink;
  const char* label = "待机摸鱼中";
  switch (mood_) {
    case PetMood::CODING: color = 0x458CDB; label = "Agent 编码中"; break;
    case PetMood::WAITING: color = 0xE8912D; label = "等待审批"; break;
    case PetMood::DONE: color = 0x2D9C78; label = "任务已完成!"; break;
    case PetMood::ERROR: color = 0xDA4A43; label = "发现异常"; break;
    case PetMood::PRINTING: label = "X2D 打印中"; break;
    case PetMood::SLEEPING: label = "Zzz 夜间休眠"; break;
    case PetMood::BURN: color = 0xFF6B2B; label = "钱包在燃烧!"; break;
    default: break;
  }
  if (headphones && happy) { color = 0xEF813F; label = "正在播放"; }
  if (happy_pet_ && happy && !headphones) {color=0xE88350;label="好开心!";}
  if (!sleep) setHidden(zzz_, true);
  updateLabel(mood_lbl_, label);
  textColor(mood_lbl_, error ? (dark_ ? 0xFF9187 : 0xAB2C23)
                       : surprised ? (dark_ ? 0xFFBA61 : 0x955211)
                       : (dark_ ? 0xB4BFCE : 0x695C52));
  const int h = sleep ? 6 : happy ? 20 : error ? 34 : outline ? 28 : 40;
  styleEyes(h, error?5:outline?3:0, happy, sleep,
            sleep ? (dark_ ? 0x5CA1B8 : 0x756E68) : color);
  for(auto* cheek:cheeks_) lv_obj_set_y(cheek,73+h/2);
  const int diameter = surprised ? 12 : 18;
  lv_obj_set_size(mouth_, diameter, diameter);
  lv_obj_align(mouth_, LV_ALIGN_TOP_MID, 0, (surprised ? 71 : error ? 73 : 63) + h / 2);
  lv_obj_set_style_arc_color(mouth_, hex(error || surprised ? color : (dark_ ? 0xF3F6FA : ink)), 0);
  lv_arc_set_bg_angles(mouth_, surprised ? 0 : error ? 208 : 28,
                        surprised ? 360 : error ? 332 : 152);
}

bool PetUiManager::scrolling() const {
  return pulling_ || lv_obj_is_scrolling(tileview_) || lv_anim_get(tileview_, nullptr) != nullptr;
}

void PetUiManager::finishSwipe(int dx, int dy) {
  uint8_t target=page_idx_;
  if (PageSwipe::horizontal(dx,dy) && !modal()) {
    target=(page_idx_+(dx<0 ? 1 : kPageCount-1))%kPageCount;
  }
  if (target!=page_idx_) {
    ++swipe_count_;
    last_swipe_=dx;
  }
  lv_tileview_set_tile_by_index(tileview_,target,0,LV_ANIM_OFF);
}

void PetUiManager::onTileEvent(lv_event_t* event) {
  auto* ui = static_cast<PetUiManager*>(lv_event_get_user_data(event));
  if (lv_event_get_code(event)==LV_EVENT_SCROLL_THROW_BEGIN) {
    // Finish synchronously, even when another complete swipe is waiting in
    // the same sensor queue. LVGL has already released the pressed child.
    auto* in=static_cast<lv_indev_t*>(lv_event_get_param(event));
    lv_point_t pt;
    lv_indev_get_point(in,&pt);
    lv_indev_reset(in,ui->tileview_);
    if (ui->open_after_scroll_) {
      ui->open_after_scroll_=false;
      ui->finishSwipe(0,0);
      ui->showDrawer(true,true);
    } else ui->finishSwipe(pt.x-ui->swipe_start_.x,pt.y-ui->swipe_start_.y);
    return;
  }
  if (lv_event_get_code(event)==LV_EVENT_SCROLL_END) {
    // Disabled children and a cancelled press skip SCROLL_THROW_BEGIN.
    // Never strand the screen between columns. Programmatic ends pass null.
    if (lv_event_get_param(event)) {
      lv_tileview_set_tile_by_index(ui->tileview_,ui->page_idx_,0,LV_ANIM_OFF);
    }
    return;
  }
  lv_obj_t* active = lv_tileview_get_tile_active(ui->tileview_);
  for (uint8_t i = 0; i < kPageCount; ++i) {
    if (active != ui->tiles_[i]) continue;
    ui->setPage(i);
    break;
  }
}

void PetUiManager::setPage(uint8_t i) {
  if (page_idx_==i) return;
  ++page_changes_;
  page_at_=lv_tick_get();
  page_idx_=i;
  if(i==kToy){
    toy_.entered=toy_.last=toy_.drawn=lv_tick_get();
    toy_.remainder=0;
    toy_.tilting=false;
    toy_.drag_until=0;
  }
  settings_.armed=false;
  refreshSettings(lv_tick_get());
  updateWorkday();
  updateDots();
}

void PetUiManager::nextPage() {
  if (page_idx_==kSettings) showDrawer(false,true);
  else gotoPage((page_idx_+1)%kPageCount);
}

void PetUiManager::gotoPage(uint8_t idx) {
  if (modal() || scrolling() || idx>kSettings) return;
  if (idx==kSettings) { showDrawer(true,false); return; }
  if (page_idx_==kSettings) showDrawer(false,false);
  lv_tileview_set_tile_by_index(tileview_,idx,0,LV_ANIM_OFF);
}

void PetUiManager::applyState(const PetState& st) {
  clockMode(st);
  refreshNotice(st);
  char buf[256];
  if (st.pairing_code[0]) snprintf(buf, sizeof(buf), "BLE %s", st.pairing_code);
  else if (st.weather_stale && st.weather_ready) snprintf(buf,sizeof(buf),"%s   缓存 %.0f°C", st.time_str,st.temp_c);
  else if (st.weather_ready) snprintf(buf, sizeof(buf), "%s   %.0f°C %s", st.time_str, st.temp_c, st.weather_desc);
  else snprintf(buf, sizeof(buf), "%s   --°C", st.time_str);
  fitLine(top_time_lbl_, buf, st.pairing_code[0] ? 210 : 130);
  const bool synced = st.link_live && st.wireless;
  setHidden(wifi_icon_, st.pairing_code[0]);
  setHidden(usb_icon_, st.pairing_code[0] || !st.link_live || synced);
  textColor(usb_icon_, 0x488AC6);
  textColor(wifi_icon_, synced ? (dark_ ? 0x62D6AA : 0x16805F) :
                        st.rssi ? 0xD28B27 : st.paired ? 0xD85B51 : 0x949996);
  const bool showBattery = st.battery >= 0 && !st.pairing_code[0];
  const int wifiX = showBattery ? -118 : -70;
  lv_obj_set_x(wifi_icon_, wifiX);
  lv_obj_set_x(usb_icon_, wifiX - 23);
  if (showBattery) snprintf(buf, sizeof(buf), "%s%d%%", st.charging ? "+" : "", st.battery);
  updateLabel(top_bat_lbl_, showBattery ? buf : "");
  if (weekday_ != st.weekday) {
    weekday_ = st.weekday;
    setAccessory(accessory_choice_);
  }
  if (mood_ != st.mood) {
    mood_ = st.mood;
    updateFace();
  }

  // 迷你额度黑卡条 & 专页卡面颜色
  struct Tier { const char* key; const char* name; uint32_t start, end; };
  static const Tier tiers[] = {{"black", "黑卡", 0x313640, 0x21242C}, {"gold", "金卡", 0x865E1F, 0x55390C},
                               {"silver", "银卡", 0x596576, 0x303A47}, {"blue", "蓝卡", 0x2356C7, 0x1E3A8A}};
  const Tier* tier = &tiers[0];
  for (const auto& t : tiers) if (!strcmp(st.ap_tier, t.key)) tier = &t;
  for (auto* card : {home_ap_card_, plan_.card}) gradient(card, tier->start, tier->end);
  snprintf(buf, sizeof(buf), "$%.2f", st.ap_remaining);
  updateLabel(home_ap_rem_, st.ap_ready ? buf : "--");
  snprintf(buf, sizeof(buf), "今日  -$%.2f", st.ap_today);
  if (st.ap_stale && st.ap_ready) snprintf(buf,sizeof(buf),"缓存 %d 分前", (st.ap_age + 59)/60);
  updateLabel(home_ap_today_, st.ap_ready ? buf : st.link_live ? "同步中" : "已断开");
  snprintf(buf, sizeof(buf), "剩 %d 天 · %s", st.ap_remaining_days, tier->name);
  updateLabel(home_ap_days_, st.ap_ready ? buf : "");

  // Agent 任务摘要
  const bool second = st.task_count > 1;
  setHidden(task_cards_[1], !second);
  for (int i = 0; i < (second ? 2 : 1); ++i) {
    if (!st.task_count) {
      updateLabel(task_titles_[i], st.link_live ? "全部 Agent 空闲" : "等待 Mac 连接");
      updateLabel(task_subtitles_[i], st.link_live ? "等待 Agent Hook 事件" : "请检查 WiFi / USB 和 Bridge");
      continue;
    }
    const auto& task = st.tasks[i];
    const char* state = task.uncertain ? "待核实" : !strcmp(task.state, "waiting") ? "等待审批" :
                        !strcmp(task.state, "done") ? "已完成" :
                        !strcmp(task.state, "error") ? "报错" : "运行中";
    snprintf(buf, sizeof(buf), "%s · %s   %s", task.tool, state, task.project);
    fitLine(task_titles_[i], buf, 266);
    fitLine(task_subtitles_[i], task.summary, 266);
  }

  // 拓竹 X2D
  const bool offline = !st.link_live || strcmp(st.printer_state, "offline") == 0;
  const bool idle = strcmp(st.printer_state, "idle") == 0;
  const int progress = offline || idle ? 0 : st.printer_progress;
  if (lv_bar_get_value(home_x2d_bar_) != progress)
    lv_bar_set_value(home_x2d_bar_, progress, LV_ANIM_OFF);
  snprintf(buf, sizeof(buf), "%d%% · 剩 %dm", progress, st.printer_eta_min);
  if (st.printer_eta_min<0) snprintf(buf,sizeof(buf),"%d%% · 时间待定",progress);
  updateLabel(home_x2d_lbl_, offline ? "离线" : idle ? "空闲" :
              !strcmp(st.printer_state, "finished") ? "已完成" :
              !strcmp(st.printer_state,"unknown") ? "待确认" :
              !strcmp(st.printer_state,"preparing") ? "准备中" :
              !strcmp(st.printer_state, "paused") ? (!strcmp(st.printer_reason,"runout")?"缺料暂停":
                !strcmp(st.printer_reason,"fault")?"异常暂停":!strcmp(st.printer_reason,"user")?"手动暂停":"已暂停") :
              !strcmp(st.printer_state, "error") ? "打印异常" : buf);
  for (int i = 0; i < 4; ++i) {
    const bool present = !offline && (st.ams_present & (1U << i));
    for (auto* dot : {swatches_[i], printer_.dots[i]}) {
      if (present) updateBackground(dot, st.ams_rgb[i]);
      const lv_opa_t opacity = present ? LV_OPA_COVER : LV_OPA_TRANSP;
      if (lv_obj_get_style_bg_opa(dot, 0) != opacity)
        lv_obj_set_style_bg_opa(dot, opacity, 0);
    }
  }

  updatePages(st);
  updateDay(st);
  refreshSettings(lv_tick_get());
}
