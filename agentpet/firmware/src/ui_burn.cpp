#include "ui_manager.h"
#include "ui_widgets.h"
#include <cmath>
#include <cstdio>

using namespace Widgets;

void PetUiManager::buildBurn() {
  auto& b = burn_;
  b.overlay = box(root_, 0, 0, 320, 480, 0);
  updateBackground(b.overlay, 0x0f1218);
  lv_obj_set_style_bg_opa(b.overlay, 88, 0);
  lv_obj_add_flag(b.overlay, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(b.overlay, [](lv_event_t* ev) {
    auto& ui = *static_cast<PetUiManager*>(lv_event_get_user_data(ev));
    ui.burn_.active = false;
    setHidden(ui.burn_.overlay, true);
  }, LV_EVENT_CLICKED, this);
  setHidden(b.overlay, true);
  // Clip the two halves as one note. No full-screen transform buffer or
  // multiline text in a fixed-height LVGL label.
  b.note = box(b.overlay, 36, 156, 248, 116, 10);
  updateBackground(b.note, 0x1134b8);
  auto* paper = box(b.note, 2, 2, 244, 112, 8);
  updateBackground(paper, 0xf6f4ec);
  auto* ink = box(paper, 126, 0, 118, 112, 8);
  gradient(ink, 0x1134b8, 0x1948e6);
  b.corner = caption(paper, "", 10, 7, &titleFont);
  textColor(b.corner, 0x1134b8);
  textColor(caption(paper, "Agent", 34, 39, &lv_font_montserrat_28), 0x1134b8);
  textColor(caption(ink, "Plan", 3, 39, &lv_font_montserrat_28), 0xf6f4ec);
  b.edge = box(b.note, 0, 112, 248, 4, 2);
  updateBackground(b.edge, 0xffad35);
  auto* tag = box(b.overlay, 52, 282, 216, 34, 17);
  updateBackground(tag, 0xd64a17);
  b.amount = caption(tag, "", 0, 0, &titleFont, LV_ALIGN_CENTER);
  textColor(b.amount, 0xffffff);
}

void PetUiManager::showBurnToast(float amount) {
  if (!std::isfinite(amount) || amount < 1 || event_ || modal() || scrolling()) return;
  bool busy = page_idx_ > 1;
  for(auto* input=lv_indev_get_next(nullptr); input; input=lv_indev_get_next(input))
    if(lv_indev_get_state(input)==LV_INDEV_STATE_PRESSED) busy=true;
  char buf[64];
  snprintf(buf, sizeof(buf), "$%.2f", amount);
  fitLine(burn_.corner, buf, 110);
  snprintf(buf, sizeof(buf), "额度消耗  -$%.2f", amount);
  if(busy) {tip(buf);return;}
  fitLine(burn_.amount, buf, 200);
  burn_.start = lv_tick_get();
  burn_.last = burn_.start - 60;
  burn_.active = true;
  setHidden(burn_.overlay, false);
  animateBurn(burn_.start);
}

void PetUiManager::animateBurn(uint32_t now) {
  auto& b = burn_;
  if (!b.active) return;
  const uint32_t t = now - b.start;
  if(int32_t(t)<0) return; // The loop may have sampled time before the event.
  if (t >= 1850 || scrolling() || modal() || event_) {
    b.active = false;
    setHidden(b.overlay, true);
    return;
  }
  if (now - b.last < 50) return;
  b.last = now;
  const int rise = t < 330 ? 34 * (330 - int(t)) * (330 - int(t)) / (330 * 330)
                 : t < 1020 ? -4 * int(t - 330) / 690
                 : -4 - 38 * int(t - 1020) / 830;
  const int cut = t < 1020 ? 0 : t < 1517 ? 44 * int(t - 1020) / 497 :
                  44 + 72 * int(t - 1517) / 333;
  lv_obj_set_y(b.note, 156 + rise);
  lv_obj_set_height(b.note, 116 - cut);
  setHidden(b.edge, !cut);
  if (cut) lv_obj_set_y(b.edge, 112 - cut);
  const int opacity = t < 200 ? t * 88 / 200 : t < 1500 ? 88 : (1850 - t) * 88 / 350;
  if (lv_obj_get_style_bg_opa(b.overlay, 0) != opacity) lv_obj_set_style_bg_opa(b.overlay, opacity, 0);
}
