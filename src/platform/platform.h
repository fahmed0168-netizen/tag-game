#pragma once
#include <cstdint>

namespace tag {

enum KeyId {
  KEY_W, KEY_A, KEY_S, KEY_D, KEY_SPACE, KEY_LSHIFT, KEY_LCTRL, KEY_LALT,
  KEY_E, KEY_ESC, KEY_TAB, KEY_V, KEY_1, KEY_2, KEY_3, KEY_4, KEY_B, KEY_N, KEY_F1, KEY_F2, KEY_F5, KEY_R, KEY_F12, KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT,
  KEY_COUNT
};

struct RawInput {
  bool quit = false;
  float mouseDX = 0.0f, mouseDY = 0.0f;
  bool down[KEY_COUNT] = {};
  bool pressed[KEY_COUNT] = {};
  int winW = 1280, winH = 720;
  bool resized = false;
  bool focus = true;
};

class Platform {
public:
  virtual ~Platform() {}
  virtual bool init(const char* title, int w, int h, bool fullscreen) = 0;
  virtual void shutdown() = 0;
  virtual bool pump(RawInput& in) = 0;      // returns false when the window should close
  virtual void swap() = 0;
  virtual double now() = 0;                 // seconds
  virtual void* glProc(const char* name) = 0;
  virtual void setTitle(const char* title) = 0;
  virtual void sleepMs(int ms) = 0;
  virtual const char* name() const = 0;
};

Platform* createPlatform();

} // namespace tag
