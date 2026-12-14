#if !defined(_WIN32)
#include <SDL.h>
#include <cstring>
#include "../core/log.h"
#include "platform.h"
#include "../audio/audio.h"

namespace tag {

class SdlPlatform : public Platform {
public:
  bool buttonDown_ = false;
  SDL_AudioDeviceID dev_ = 0;
  bool captured_ = false;
  bool fullscreen_ = false;
  bool init(const char* title, int w, int h, bool fullscreen) override {
    if(SDL_Init(SDL_INIT_VIDEO|SDL_INIT_TIMER) != 0) return false;
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    Uint32 flags = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | (fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
    win_ = SDL_CreateWindow(title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, w, h, flags);
    if(!win_) return false;
    ctx_ = SDL_GL_CreateContext(win_);
    if(!ctx_) return false;
    SDL_GL_SetSwapInterval(0);
    SDL_SetRelativeMouseMode(SDL_TRUE);
    SDL_StartTextInput();
    w_=w; h_=h;
    return true;
  }
  void shutdown() override {
    if(ctx_){ SDL_GL_DeleteContext(ctx_); ctx_=nullptr; }
    if(win_){ SDL_DestroyWindow(win_); win_=nullptr; }
    SDL_Quit();
  }
  bool pump(RawInput& in) override {
    memset(in.pressed, 0, sizeof(in.pressed));
    in.mouseDX = in.mouseDY = 0;
    in.resized = false;
    in.clicked = false; in.wheelUp = false; in.wheelDown = false; in.mouseDown = buttonDown_;
    in.textLen = 0; in.backspace = false;
    SDL_Event e;
    while(SDL_PollEvent(&e)){
      switch(e.type){
        case SDL_QUIT: return false;
        case SDL_MOUSEMOTION: in.mouseDX += (float)e.motion.xrel; in.mouseDY += (float)e.motion.yrel; in.mouseX = (float)e.motion.x; in.mouseY = (float)e.motion.y; break;
        case SDL_MOUSEBUTTONDOWN:
          if(e.button.button == SDL_BUTTON_LEFT){ in.clicked = true; buttonDown_ = true; in.mouseX = (float)e.button.x; in.mouseY = (float)e.button.y; }
          break;
        case SDL_MOUSEWHEEL:
          if(e.wheel.y > 0) in.wheelUp = true; else if(e.wheel.y < 0) in.wheelDown = true;
          break;
        case SDL_WINDOWEVENT:
          if(e.window.event == SDL_WINDOWEVENT_SIZE_CHANGED || e.window.event == SDL_WINDOWEVENT_RESIZED){
            w_ = e.window.data1; h_ = e.window.data2; in.resized = true;
          }
          break;
        case SDL_TEXTINPUT:
          for(const char* c = e.text.text; *c && in.textLen < 31; ++c) in.text[in.textLen++] = *c;
          break;
        case SDL_KEYDOWN:
          if(e.key.keysym.scancode == SDL_SCANCODE_BACKSPACE) in.backspace = true;
          if(!e.key.repeat){
            int k = mapKey(e.key.keysym.scancode);
            if(k>=0) in.pressed[k]=true;
            if(e.key.keysym.scancode == SDL_SCANCODE_ESCAPE) in.pressed[KEY_ESC]=true;
          }
          break;
        default: break;
      }
    }
    { int mx=0,my=0; SDL_GetMouseState(&mx,&my); if(!in.clicked){ in.mouseX=(float)mx; in.mouseY=(float)my; } }
    const Uint8* ks = SDL_GetKeyboardState(nullptr);
    for(int i=0;i<KEY_COUNT;i++) in.down[i] = false;
    auto set=[&](int kid, SDL_Scancode sc){ in.down[kid] = ks[sc] != 0; };
    set(KEY_F, SDL_SCANCODE_F); set(KEY_M, SDL_SCANCODE_M); set(KEY_P, SDL_SCANCODE_P);
    set(KEY_W, SDL_SCANCODE_W); set(KEY_A, SDL_SCANCODE_A); set(KEY_S, SDL_SCANCODE_S); set(KEY_D, SDL_SCANCODE_D);
    set(KEY_SPACE, SDL_SCANCODE_SPACE); set(KEY_LSHIFT, SDL_SCANCODE_LSHIFT); set(KEY_LCTRL, SDL_SCANCODE_LCTRL);
    set(KEY_LALT, SDL_SCANCODE_LALT); set(KEY_E, SDL_SCANCODE_E); set(KEY_V, SDL_SCANCODE_V); set(KEY_B, SDL_SCANCODE_B); set(KEY_N, SDL_SCANCODE_N); set(KEY_1, SDL_SCANCODE_1); set(KEY_2, SDL_SCANCODE_2); set(KEY_3, SDL_SCANCODE_3); set(KEY_4, SDL_SCANCODE_4); set(KEY_ESC, SDL_SCANCODE_ESCAPE);
    set(KEY_TAB, SDL_SCANCODE_TAB); set(KEY_R, SDL_SCANCODE_R);
    set(KEY_UP, SDL_SCANCODE_UP); set(KEY_DOWN, SDL_SCANCODE_DOWN);
    set(KEY_LEFT, SDL_SCANCODE_LEFT); set(KEY_RIGHT, SDL_SCANCODE_RIGHT);
    set(KEY_ENTER, SDL_SCANCODE_RETURN);
    set(KEY_F1, SDL_SCANCODE_F1); set(KEY_F2, SDL_SCANCODE_F2); set(KEY_F5, SDL_SCANCODE_F5); set(KEY_F12, SDL_SCANCODE_F12);
    in.winW = w_; in.winH = h_;
    return true;
  }
  void swap() override { SDL_GL_SwapWindow(win_); }
  double now() override { return (double)SDL_GetTicks64() / 1000.0; }
  void* glProc(const char* name) override { return (void*)SDL_GL_GetProcAddress(name); }
  void setTitle(const char* t) override { SDL_SetWindowTitle(win_, t); }
  void sleepMs(int ms) override { SDL_Delay(ms); }
  void setMouseCapture(bool on) override {
    if(on == captured_) return;
    captured_ = on;
    SDL_SetRelativeMouseMode(on ? SDL_TRUE : SDL_FALSE);
    SDL_ShowCursor(on ? SDL_DISABLE : SDL_ENABLE);
  }
  bool isFullscreen() const override { return fullscreen_; }
  void setFullscreen(bool on) override {
    if(!win_ || on == fullscreen_) return;
    if(SDL_SetWindowFullscreen(win_, on ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0) != 0){
      logLine("[sdl] fullscreen switch failed: %s", SDL_GetError());
      return;
    }
    fullscreen_ = on;
    logLine("[sdl] fullscreen %s", on ? "on" : "off");
  }
  const char* name() const override { return "sdl2"; }
  void injectMouse(float x, float y, bool click) override;
  bool startAudio(Audio& a) override {
    if(SDL_InitSubSystem(SDL_INIT_AUDIO) != 0){ logLine("[audio] SDL audio init failed: %s", SDL_GetError()); return false; }
    SDL_AudioSpec want, got; SDL_zero(want);
    want.freq = 44100; want.format = AUDIO_S16SYS; want.channels = 1; want.samples = 1024;
    want.callback = &SdlPlatform::audioCb; want.userdata = &a;
    dev_ = SDL_OpenAudioDevice(NULL, 0, &want, &got, 0);
    if(!dev_){
      logLine("[audio] SDL could not open an audio device: %s (driver %s)", SDL_GetError(),
              SDL_GetCurrentAudioDriver() ? SDL_GetCurrentAudioDriver() : "?");
      return false;
    }
    logLine("[audio] SDL audio device open: driver %s, %d Hz, %d ch, %d frame buffers",
            SDL_GetCurrentAudioDriver() ? SDL_GetCurrentAudioDriver() : "?", got.freq, got.channels, got.samples);
    SDL_PauseAudioDevice(dev_, 0);
    return true;
  }
  void stopAudio() override {
    if(dev_){ SDL_PauseAudioDevice(dev_, 1); SDL_CloseAudioDevice(dev_); dev_ = 0; }
  }
  static void audioCb(void* user, Uint8* stream, int len){
    Audio* a = (Audio*)user;
    int frames = len / 2;
    int16_t tmp[2048];
    while(frames > 0){
      int n = frames > 2048 ? 2048 : frames;
      a->mix(tmp, n);
      memcpy(stream, tmp, (size_t)n * 2);
      stream += n * 2; frames -= n;
    }
  }
  void injectMouseButton(float x, float y, int kind) override;
  bool canInjectMouse() const override { return true; }

private:
  static int mapKey(SDL_Scancode sc){
    switch(sc){
      case SDL_SCANCODE_W: return KEY_W;
      case SDL_SCANCODE_A: return KEY_A;
      case SDL_SCANCODE_S: return KEY_S;
      case SDL_SCANCODE_D: return KEY_D;
      case SDL_SCANCODE_SPACE: return KEY_SPACE;
      case SDL_SCANCODE_LSHIFT: return KEY_LSHIFT;
      case SDL_SCANCODE_LCTRL: return KEY_LCTRL;
      case SDL_SCANCODE_LALT: return KEY_LALT;
      case SDL_SCANCODE_E: return KEY_E;
      case SDL_SCANCODE_F: return KEY_F;
      case SDL_SCANCODE_M: return KEY_M;
      case SDL_SCANCODE_P: return KEY_P;
      case SDL_SCANCODE_V: return KEY_V;
      case SDL_SCANCODE_ESCAPE: return KEY_ESC;
      case SDL_SCANCODE_RETURN: return KEY_ENTER;
      case SDL_SCANCODE_TAB: return KEY_TAB;
      case SDL_SCANCODE_F1: return KEY_F1;
      case SDL_SCANCODE_F2: return KEY_F2;
      case SDL_SCANCODE_F5: return KEY_F5;
      case SDL_SCANCODE_F12: return KEY_F12;
      case SDL_SCANCODE_R: return KEY_R;
      default: return -1;
    }
  }
  SDL_Window* win_=nullptr; SDL_GLContext ctx_=nullptr;
  int w_=1280,h_=720;
};

void SdlPlatform::injectMouseButton(float x, float y, int kind){
  if(!win_) return;
  SDL_WarpMouseInWindow(win_, (int)x, (int)y);
  SDL_Event e; SDL_zero(e);
  if(kind == 0){ e.type = SDL_MOUSEMOTION; e.motion.x = (int)x; e.motion.y = (int)y; }
  else {
    e.type = (kind == 1) ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
    e.button.button = SDL_BUTTON_LEFT; e.button.x = (int)x; e.button.y = (int)y; e.button.clicks = 1;
  }
  SDL_PushEvent(&e);
}

void SdlPlatform::injectMouse(float x, float y, bool click){
  if(!win_) return;
  SDL_WarpMouseInWindow(win_, (int)x, (int)y);
  SDL_Event e;
  SDL_zero(e);
  e.type = SDL_MOUSEMOTION; e.motion.x = (int)x; e.motion.y = (int)y;
  e.motion.xrel = 0; e.motion.yrel = 0; e.motion.state = 0;
  SDL_PushEvent(&e);
  if(click){
    SDL_Event d; SDL_zero(d);
    d.type = SDL_MOUSEBUTTONDOWN; d.button.button = SDL_BUTTON_LEFT;
    d.button.x = (int)x; d.button.y = (int)y; d.button.clicks = 1;
    SDL_PushEvent(&d);
    SDL_Event u; SDL_zero(u);
    u.type = SDL_MOUSEBUTTONUP; u.button.button = SDL_BUTTON_LEFT;
    u.button.x = (int)x; u.button.y = (int)y; u.button.clicks = 1;
    SDL_PushEvent(&u);
  }
}

Platform* createPlatform(){ return new SdlPlatform(); }

} // namespace tag
#endif
