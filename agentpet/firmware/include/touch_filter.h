#pragma once
#include <lvgl.h>
#include <stdint.h>
#include "page_swipe.h"

// Single-pointer input for the 3.5B. Press immediately so drags stay responsive.
// An I2C read failure is not a finger lift. Only a stable up may commit a click.
class TouchFilter {
 public:
  enum Sample : uint8_t { Up, Down, Invalid, Multi };
  uint32_t raw = 0, accepted = 0, idleFF = 0, invalid = 0, multi = 0, releases = 0;

  // An idle AXS15231B can return 0xff, not just a zero contact count.
  // A complete no-touch report must be distinguished from a failed I2C read.
  Sample decode(const uint8_t (&frame)[14], int16_t& x, int16_t& y, int width, int height) {
    const uint8_t count = frame[1];
    if (frame[0] == 0xff) { ++idleFF; return Up; }
    if (count == 0 || count > 2) return Up;
    if (count == 2) return Multi;
    const int tx = (frame[2] & 15) * 256 + frame[3];
    const int ty = (frame[4] & 15) * 256 + frame[5];
    if (tx >= width || ty >= height) return Invalid;
    x = tx;
    y = ty;
    return Down;
  }

  bool busy() const { return active_; }

  void attach(lv_indev_t* input) {
    // At the edge of a tile or during a vertical drag LVGL may have no scroll
    // object. Suppress only click events. Sliders, swipes and toy gestures
    // still receive PRESSING / RELEASED, including the last valid coordinates.
    auto check = [](lv_event_t* e) {
      auto& touch = *static_cast<TouchFilter*>(lv_event_get_user_data(e));
      if (touch.moved_) lv_indev_stop_processing(lv_indev_active());
    };
    lv_indev_add_event_cb(input, check, LV_EVENT_SHORT_CLICKED, this);
    lv_indev_add_event_cb(input, check, LV_EVENT_CLICKED, this);
    lv_timer_set_period(lv_indev_get_read_timer(input), 10);
  }

  void read(lv_indev_t* input, lv_indev_data_t* data, uint32_t now,
            Sample sample, int16_t x, int16_t y, bool wakeOnly, bool keyboard) {
    if (sample == Invalid) ++invalid;
    if (sample == Multi) ++multi;
    if (sample == Down && !rawDown_) ++raw;
    rawDown_ = sample == Down;
    bool replayOrigin = false;
    if (sample == Down) {
      if (!active_) {
        typing_ = keyboard && y >= 230;
        const int radius = typing_ && lastTyping_ ? 12 : 36;
        const bool echo = recent_ && now - last_ < (typing_ && lastTyping_ ? 65U : 200U)
                          && near(x, y, lastX_, lastY_, radius);
        // A wake contact or a duplicate button press stays rejected until lift.
        // A second stroke can start at the end of the first. Keep a bounced
        // tap silent. Only a reversal can restart near the previous end:
        // a brief gap within one continuing stroke must not turn two pages.
        retryDrag_ = echo && !wakeOnly && !keyboard && lastDirection_!=0;
        suppressed_ = wakeOnly || echo;
        active_ = true;
        moved_ = false;
        startX_ = x;
        startY_ = y;
        if (!suppressed_) ++accepted;
      }
      if (retryDrag_ && direction(x-startX_,y-startY_,22)==-lastDirection_) {
        suppressed_ = retryDrag_ = false;
        replayOrigin = true;
        ++accepted;
      }
      lastX_ = x;
      lastY_ = y;
      moved_ |= !near(x, y, startX_, startY_, 18);
      last_ = now;
      sawUp_ = false;
    } else if (sample == Multi || (sample == Invalid && active_ && now - last_ >= 100)) {
      if (active_ && !suppressed_) lv_indev_wait_release(input);
      // Multiple fingers stay blocked until lift. On a sustained bus failure
      // drop the contact without a click, then allow recovery after quiet.
      retryDrag_ = false;
      lastDirection_ = 0;
      active_ = sample == Multi;
      suppressed_ = true;
      sawUp_ = false;
      if (active_) last_ = now;
      else { recent_ = true; lastTyping_ = false; }
    } else if (sample == Up && active_) {
      if (sawUp_ && now - last_ >= (typing_ ? 18U : 35U)) {
        if (!suppressed_) ++releases;
        active_ = false;
        recent_ = true;
        lastTyping_ = typing_;
        if (!suppressed_) {
          lastDirection_ = typing_ ? 0 : direction(lastX_-startX_,lastY_-startY_,PageSwipe::distance);
        } else if (!retryDrag_) lastDirection_ = 0;
        retryDrag_ = false;
      }
      sawUp_ = true;
    }
    if (recent_ && now - last_ >= 200) recent_ = false;
    report(data);
    // The next scan (including the first debounced Up) reports the current
    // position, even when the second swipe only supplied two distinct points.
    if (replayOrigin) { data->point.x = startX_; data->point.y = startY_; }
  }

  // An empty queue between sensor polls is neither a lift nor an I2C error.
  void report(lv_indev_data_t* data) const {
    data->point.x = lastX_;
    data->point.y = lastY_;
    data->state = active_ && !suppressed_ ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
  }
 private:
  bool retryDrag_ = false;
  int8_t lastDirection_ = 0;
  static int8_t direction(int dx,int dy,int limit) {
    if(PageSwipe::horizontal(dx,dy,limit)) return dx<0 ? -1 : 1;
    if(PageSwipe::horizontal(dy,dx,limit)) return dy<0 ? -2 : 2;
    return 0;
  }
  static bool near(int x, int y, int a, int b, int r) {
    return x >= a - r && x <= a + r && y >= b - r && y <= b + r;
  }
  bool rawDown_ = false, active_ = false, suppressed_ = false, moved_ = false;
  bool sawUp_ = false, recent_ = false, typing_ = false, lastTyping_ = false;
  int16_t startX_ = 0, startY_ = 0, lastX_ = 0, lastY_ = 0;
  uint32_t last_ = 0;
};
