#pragma once
#include <stdint.h>

// Identify a short back-and-forth motion relative to the orientation at rest.
// Sample count and the 1.8 s gesture guard never stop polling the sensor.
class ShakeGesture {
  struct Vector {
    float x,y,z;
    float dot(Vector v) const {return x*v.x+y*v.y+z*v.z;}
    float squared() const {return dot(*this);}
    Vector minus(Vector v) const {return {x-v.x,y-v.y,z-v.z};}
  };
  Vector rest_{},first_{};
  uint32_t last_=0,firstAt_=0,changed_=0;
  unsigned settled_=0;
  bool swinging_=false,guard_=false;
public:
  void reset(){
    settled_=0;
    swinging_=false;
  }
  bool feed(uint32_t now,float x,float y,float z){
    if(now-last_>130) reset();
    last_=now;
    if(guard_ && now-changed_>=1800) guard_=false;
    const Vector v{x,y,z};
    const float g2=v.squared();
    if(g2<.0025f || g2>10.f){reset();return false;}
    const bool level=g2>.60f && g2<1.58f;
    if(settled_<4){
      if(!level){reset();return false;}
      if(!settled_ || v.minus(rest_).squared()>.035f){rest_=v;settled_=1;}
      else ++settled_;
      return false;
    }
    const Vector d=v.minus(rest_);
    const float power=d.squared();
    if(swinging_ && now-firstAt_>360){reset();return false;}
    if(!swinging_ && power<.20f && level){
      rest_.x+=d.x*.18f;rest_.y+=d.y*.18f;rest_.z+=d.z*.18f;
      return false;
    }
    if(guard_) return false;
    if(!swinging_){
      if(power>.21f){first_=d;firstAt_=now;swinging_=true;}
    }else if(now-firstAt_>=30 && power>.13f && first_.dot(d)<-.10f){
      changed_=now;
      guard_=true;
      reset();
      return true;
    }
    return false;
  }
};
