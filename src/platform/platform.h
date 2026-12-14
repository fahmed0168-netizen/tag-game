#pragma once
#include <cstdint>

namespace tag {

class Audio;

enum KeyId {
  KEY_W, KEY_A, KEY_S, KEY_D, KEY_SPACE, KEY_LSHIFT, KEY_LCTRL, KEY_LALT,
  KEY_E, KEY_F, KEY_M, KEY_P, KEY_ESC, KEY_TAB, KEY_V, KEY_1, KEY_2, KEY_3, KEY_4, KEY_B, KEY_N, KEY_F1, KEY_F2, KEY_F5, KEY_R, KEY_F12, KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT, KEY_ENTER,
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
  // menus need a cursor and a click; the match needs the mouse captured for looking
  float mouseX = 0.0f, mouseY = 0.0f;
  bool clicked = false;
  bool mouseDown = false;        // left button held this frame, for dragging a slider
  bool wheelUp = false, wheelDown = false;
  char text[32] = {};        // characters typed this frame, for the room code field
  int  textLen = 0;
  bool backspace = false;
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
  virtual void setMouseCapture(bool on) = 0;
  virtual void setFullscreen(bool on){ (void)on; }
  virtual bool isFullscreen() const { return false; }
  virtual const char* name() const = 0;
  // Test hook: push a real cursor move / left click into the platform event queue, so the menu is
  // driven through the same path a person's mouse takes.
  virtual void injectMouse(float x, float y, bool click){ (void)x; (void)y; (void)click; }
  // Whether this platform build can push synthetic cursor events at all. The menu mouse test
  // refuses to report anything when it cannot, instead of failing or passing for the wrong reason.
  virtual bool canInjectMouse() const { return false; }
  // Audio: the platform owns the device and pulls samples from the mixer. Returns false when no
  // device could be opened; the reason is logged by the backend.
  virtual bool startAudio(Audio& a){ (void)a; return false; }
  virtual void stopAudio(){}
  // kind: 0 move, 1 button down, 2 button up. Used by the menu drag test.
  virtual void injectMouseButton(float x, float y, int kind){ (void)x; (void)y; (void)kind; }
};

Platform* createPlatform();

} // namespace tag
