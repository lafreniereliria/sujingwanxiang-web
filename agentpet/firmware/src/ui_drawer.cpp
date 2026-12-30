#include "ui_manager.h"
#include "ui_widgets.h"
#include "page_swipe.h"

using namespace Widgets;

void PetUiManager::buildDrawer() {
  // Leave the status bar and its speaker accessible above the clipped sheet.
  drawer_clip_=box(root_,0,36,320,drawerHeight,0);
  lv_obj_set_style_bg_opa(drawer_clip_,LV_OPA_TRANSP,0);
  drawer_=box(drawer_clip_,0,0,320,drawerHeight,0);
  lv_obj_add_flag(drawer_,LV_OBJ_FLAG_CLICKABLE);
  buildSettings(drawer_);
  auto* close=box(drawer_,131,433,58,4,2);
  updateBackground(close,0x879294);
  lv_obj_set_ext_click_area(close,7);
  lv_obj_add_flag(close,LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(close,[](lv_event_t* e) {
    static_cast<PetUiManager*>(lv_event_get_user_data(e))->showDrawer(false,true);
  },LV_EVENT_SHORT_CLICKED,this);
  // Shield the page underneath while the sheet is between positions.
  drawer_guard_=box(drawer_clip_,0,0,320,drawerHeight,0);
  lv_obj_set_style_bg_opa(drawer_guard_,LV_OPA_TRANSP,0);
  lv_obj_add_flag(drawer_guard_,LV_OBJ_FLAG_CLICKABLE);
  positionDrawer(-drawerHeight);
}

void PetUiManager::positionDrawer(int y) {
  if (y < -drawerHeight) y=-drawerHeight;
  if (y > 0) y=0;
  if (drawer_y_!=y) {
    drawer_y_=y;
    lv_obj_set_y(drawer_,y);
  }
  setHidden(drawer_clip_, y==-drawerHeight);
  setHidden(drawer_guard_, y==0);
}

void PetUiManager::drawerStep(void* owner,int32_t y) {
  static_cast<PetUiManager*>(owner)->positionDrawer(y);
}

void PetUiManager::settleDrawer(bool animate) {
  pulling_=false;
  const int end=page_idx_==kSettings ? 0 : -drawerHeight;
  lv_anim_delete(this,drawerStep);
  if(!animate || music_ || drawer_y_==end) {
    positionDrawer(end);
    return;
  }
  // A quick flick may have no intermediate display tick. Start with the
  // shield already visible so the next contact never lands under the sheet.
  if(end==0 && drawer_y_==-drawerHeight) positionDrawer(1-drawerHeight);
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a,this);
  lv_anim_set_values(&a,drawer_y_,end);
  lv_anim_set_duration(&a,145);
  lv_anim_set_path_cb(&a,lv_anim_path_ease_out);
  lv_anim_set_exec_cb(&a,drawerStep);
  lv_anim_start(&a);
}

void PetUiManager::showDrawer(bool show,bool animate) {
  if(show && page_idx_!=kSettings) {
    origin_=page_idx_;
    if(animate) ++pulls_;
    setPage(kSettings);
  } else if(!show && page_idx_==kSettings) {
    setPage(origin_);
  }
  settleDrawer(animate);
}

// The final displacement always comes from the release event. Short swipes
// batched into a single UI pass therefore work without an intermediate tick.
void PetUiManager::trackDrawer() {
  if(!pull_input_) return;
  if(lv_indev_get_state(pull_input_)!=LV_INDEV_STATE_PRESSED || modal() || burnVisible()) {
    pull_input_=nullptr;
    if(pulling_) settleDrawer(false);
    return;
  }
  lv_point_t pt;
  lv_indev_get_point(pull_input_,&pt);
  const int dx=pt.x-swipe_start_.x, dy=pt.y-swipe_start_.y;
  const bool open=page_idx_==kSettings;
  const int distance=open ? -dy : dy;
  if(!pulling_ && !lv_indev_get_scroll_obj(pull_input_) &&
     distance>=16 && distance>LV_ABS(dx)) {
    lv_anim_delete(this,drawerStep);
    pulling_=true;
  }
  if(pulling_) positionDrawer((open ? 0 : -drawerHeight)+dy);
}

void PetUiManager::onPointer(lv_event_t* e) {
  auto& ui=*static_cast<PetUiManager*>(lv_event_get_user_data(e));
  auto* in=lv_indev_active();
  const auto code=lv_event_get_code(e);
  if(code==LV_EVENT_PRESSED) {
    if(ui.pulling_ || lv_anim_get(&ui,drawerStep)) ui.settleDrawer(false);
    ui.consume_click_=ui.open_after_scroll_=false;
    lv_indev_get_point(in,&ui.swipe_start_);
    const auto* target=lv_event_get_param(e);
    const bool slider=target==ui.settings_.brightness || target==ui.settings_.gain;
    const bool eligible=ui.page_idx_==kSettings || ui.swipe_start_.y<=60;
    ui.pull_input_=eligible && !slider && !ui.modal() && !ui.burnVisible() ? in : nullptr;
    return;
  }
  if(code!=LV_EVENT_RELEASED) {
    if(ui.consume_click_) lv_indev_stop_processing(in);
    return;
  }
  if(!in || ui.pull_input_!=in) return;
  ui.pull_input_=nullptr;
  lv_point_t pt;
  lv_indev_get_point(in,&pt);
  const int dx=pt.x-ui.swipe_start_.x, dy=pt.y-ui.swipe_start_.y;
  const bool open=ui.page_idx_==kSettings;
  if((open ? -dy : dy)>=PageSwipe::distance && LV_ABS(dy)>LV_ABS(dx) &&
      !ui.modal() && !ui.burnVisible()) {
    ui.consume_click_=true;
    if(!open && lv_indev_get_scroll_obj(in)==ui.tileview_) ui.open_after_scroll_=true;
    else ui.showDrawer(!open,true);
  } else if(ui.pulling_) {
    ui.consume_click_=true;
    ui.settleDrawer(true);
  }
}
