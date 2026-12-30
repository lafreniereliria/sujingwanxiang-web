#pragma once
#include <lvgl.h>

namespace Widgets {
extern const lv_font_t smallFont, titleFont, priceFont, bodyFont, weatherFont, balanceFont, clockFont;
extern const lv_font_t timerFont, timeFont;
inline lv_color_t hex(uint32_t c) { return lv_color_hex(c); }
bool updateLabel(lv_obj_t* label, const char* value);
void updateBackground(lv_obj_t* obj, uint32_t color);
void textColor(lv_obj_t* obj, uint32_t color);
void setHidden(lv_obj_t* obj, bool hidden);
void gradient(lv_obj_t* obj, uint32_t start, uint32_t end);
lv_obj_t* box(lv_obj_t* parent, int x, int y, int w, int h, int radius);
lv_obj_t* caption(lv_obj_t* parent, const char* text, int x, int y,
                  const lv_font_t* font = &smallFont, lv_align_t align = LV_ALIGN_TOP_LEFT);
lv_obj_t* track(lv_obj_t* parent, int x, int y, int w, uint32_t color);
void progress(lv_obj_t* bar, int pct);
void fitLine(lv_obj_t* label, const char* text, int width);
}
