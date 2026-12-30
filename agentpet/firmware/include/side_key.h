#pragma once
#include <stdint.h>

// Wrap-safe, debounced recognition. Never commit a single while a second
// press is still being classified. A hold cancels the preceding tap.
struct SideKey {
  enum Action { None, Single, Double, Hold };
  bool raw=false, down=false, held=false, pending=false;
  uint32_t edge=0, start=0, released=0;
  Action sample(uint32_t now, bool pressed) {
    if(raw!=pressed) {raw=pressed;edge=now;}
    if(pending && !down && (!raw || edge-released>260) && now-released>260) {
      pending=false;return Single;
    }
    if(raw!=down && now-edge>=17) {
      down=raw;
      if(down) {start=edge;held=false;}
      else if(!held && edge-start>=35) {
        if(edge-start>=1000) {pending=false;held=true;return Hold;}
        if(pending) {pending=false;return Double;}
        released=edge;pending=true;
      }
    }
    if(down && raw && !held && now-start>=1000) {
      pending=false;held=true;return Hold;
    }
    return None;
  }
};
