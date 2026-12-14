#pragma once
#include <string>
#include <vector>
#include "../core/math.h"

namespace tag {

// A menu is a list of real actions. An item that cannot work in this build is disabled and
// says why in its note, so nothing on screen is a button that quietly does nothing.
struct MenuItem {
  std::string label;
  std::string note;      // shown greyed on the right when the item is unavailable
  bool enabled = true;
  int action = 0;
  // A slider item draws a track and a handle you can drag. The handle writes straight into the
  // float it points at, and the menu records that a value changed so the owner can save it.
  bool slider = false;
  float* value = nullptr;
  float lo = 0.0f, hi = 1.0f;
  const char* fmt = "%.4f";
};

// The slider track, in the same coordinates the renderer uses: [x0 + 300*s, x0 + 440*s].
inline float sliderTrackX0(float x0, float s){ return x0 + 300.0f*s; }
inline float sliderTrackW(float s){ return 140.0f*s; }
inline float sliderValueAt(float mx, float x0, float s, float lo, float hi){
  float t = (mx - sliderTrackX0(x0, s)) / sliderTrackW(s);
  if(t < 0.0f) t = 0.0f; if(t > 1.0f) t = 1.0f;
  return lo + (hi - lo) * t;
}
inline float sliderHandleX(float v, float x0, float s, float lo, float hi){
  float t = (hi > lo) ? (v - lo) / (hi - lo) : 0.0f;
  if(t < 0.0f) t = 0.0f; if(t > 1.0f) t = 1.0f;
  return sliderTrackX0(x0, s) + sliderTrackW(s) * t;
}

struct Menu {
  std::string title;
  std::string subtitle;
  std::vector<MenuItem> items;
  int selected = 0;
  float itemH = 34.0f;

  void move(int delta){
    if(items.empty()) return;
    for(int i=0;i<(int)items.size();++i){
      selected = (selected + delta + (int)items.size()) % (int)items.size();
      if(items[(size_t)selected].enabled) break;
    }
  }
  int activate() const {
    if(items.empty() || selected < 0 || selected >= (int)items.size()) return 0;
    const MenuItem& it = items[(size_t)selected];
    return it.enabled ? it.action : 0;
  }
  int hitTest(float mx, float my, float x0, float y0) const {
    for(size_t i=0;i<items.size();++i){
      float y = y0 + (float)i * itemH;
      if(mx >= x0 && mx <= x0 + 460.0f && my >= y && my <= y + itemH - 6.0f) return (int)i;
    }
    return -1;
  }
};

} // namespace tag
