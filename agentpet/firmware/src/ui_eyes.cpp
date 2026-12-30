#include "ui_manager.h"
#include "ui_widgets.h"

namespace {
using EyeMotion::unit;
inline int smaller(int a,int b){return a<b?a:b;}
inline int positive(int x){return x>0?x:0;}

// Antialias the one-pixel band at a rounded rectangle's edge. Squared
// distances avoid a square root for every pixel. Coverage runs from 0 to 64.
inline int coverage(int x,int y,int w,int h,int radius) {
  if(w<=0 || h<=0) return 0;
  const int r=smaller(radius,smaller(w,h));
  const int dx=positive(x-w+r),dy=positive(y-h+r);
  const int d2=dx*dx+dy*dy;
  const int outer=r+unit/2,inner=positive(r-unit/2);
  if(d2>=outer*outer) return 0;
  if(d2<=inner*inner) return 64;
  return (outer*outer-d2)*64/(outer*outer-inner*inner);
}
}

void PetUiManager::buildEyes(){
  eye_image_.header.magic=LV_IMAGE_HEADER_MAGIC;
  eye_image_.header.cf=LV_COLOR_FORMAT_RGB565;
  eye_image_.header.w=eye_w;
  eye_image_.header.h=eye_h;
  eye_image_.header.stride=eye_w*2;
  eye_image_.data_size=sizeof(eye_pixels_);
  eye_image_.data=reinterpret_cast<const uint8_t*>(eye_pixels_);
  // Both images reference the same live RGB565 stamp. No frame allocations.
  for(int i=0;i<2;++i){
    auto* eye=eyes_[i]=lv_image_create(face_);
    lv_obj_clear_flag(eye,LV_OBJ_FLAG_CLICKABLE);
    lv_image_set_src(eye,&eye_image_);
    lv_obj_set_pos(eye,127+66*i-eye_w/2,66-eye_h/2);
  }
}

void PetUiManager::styleEyes(int height,int border,bool happy,bool asleep,uint32_t color) {
  eye_height_=height;
  eye_border_=border;
  eye_smile_=happy;
  eye_asleep_=asleep;
  const auto bg=Widgets::hex(dark_?0x0F1218:0xFAF5EC);
  const auto fg=Widgets::hex(color);
  for(int i=0;i<=64;i++)
    shades_[i]=lv_color_to_u16(lv_color_mix(fg,bg,(255*i+32)/64));
  paintEyes(EyeMotion::pose(last_motion_,mood_==PetMood::CODING,eye_asleep_));
}

void PetUiManager::paintEyes(const EyeMotion::Pose& p) {
  using namespace EyeMotion;
  const bool still=eye_smile_ || eye_asleep_ || (music_ && music_motion_);
  const float close=still?0.f:blink_?1.f:p.shut;
  const int cy=still?0:p.offset;
  const int halfH=nearest((eye_height_-(eye_height_-5)*close)*unit/2);
  const int halfW=17*unit;
  const int radius=(eye_border_==3?9:17)*unit;
  const int stroke=eye_border_*unit;
  const int dx=eye_border_?p.x:-4*unit+p.x;
  const int dy=nearest(((eye_border_?-unit:-7*unit)+p.y)*(1-close));
  const int spotH=nearest(5*unit*(1-close));
  for(int row=0;row<eye_h;row++){
    int y=(row-eye_h/2)*unit+unit/2-cy;
    const int ay=abs(y);
    auto* pixels=eye_pixels_+row*eye_w;
    if(ay>halfH+unit/2){
      for(int col=0;col<eye_w;col++) pixels[col]=shades_[0];
      continue;
    }
    for(int col=0;col<eye_w;col++){
      const int x=(col-eye_w/2)*unit+unit/2;
      const int ax=abs(x);
      int c;
      if(eye_smile_){
        // Arched smile with rounded tips.
        int curve=(x*x)/(26*unit)-5*unit;
        c=coverage(ax,abs(y-curve),16*unit,3*unit,3*unit);
      }else{
        c=coverage(ax,ay,halfW,halfH,radius);
        if(stroke) c-=coverage(ax,ay,halfW-stroke,halfH-stroke,radius-stroke);
        if(!eye_asleep_ && spotH>0 && abs(y-dy)<spotH+unit/2){
          int spot=coverage(abs(x-dx),abs(y-dy),5*unit,spotH,spotH);
          if(spotH<unit) spot=spot*spotH/unit;
          c=stroke ? (c>spot?c:spot) : positive(c-spot);
        }
      }
      pixels[col]=shades_[smaller(64,positive(c))];
    }
  }
  for(auto* eye:eyes_) lv_obj_invalidate(eye);
}
