#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <cstdio>
#include <cstring>
#include "platform.h"
#include "../audio/audio.h"
#include "../core/log.h"

namespace tag {

typedef HGLRC (WINAPI *PFN_wglCreateContextAttribsARB)(HDC, HGLRC, const int*);
typedef BOOL  (WINAPI *PFN_wglSwapIntervalEXT)(int);
#define WGL_CONTEXT_MAJOR_VERSION_ARB 0x2091
#define WGL_CONTEXT_MINOR_VERSION_ARB 0x2092
#define WGL_CONTEXT_PROFILE_MASK_ARB  0x9126
#define WGL_CONTEXT_CORE_PROFILE_BIT_ARB 0x00000001

static bool g_keys[KEY_COUNT];
static bool g_pressed[KEY_COUNT];
static int  g_w=1280, g_h=720;
static bool g_resized=false;
static bool g_focus=true;
static float g_mdx=0, g_mdy=0;
static bool  g_mouseCaptured=false;
static bool  g_clicked=false;
static bool  g_mouseDown=false;
static char  g_text[32]={};
static int   g_textLen=0;
static bool  g_backspace=false;
static POINT g_lastCursor{0,0};
static float g_mouseX=0.0f, g_mouseY=0.0f;     // client pixels, the space the UI is laid out in
static bool  g_haveMouseMsg=false;              // a mouse message arrived this frame
static bool  g_everMouseMsg=false;              // the cursor has been over this window at least once
static int   g_cursorHidden=0;
static HWND  g_hwnd=nullptr;
static bool  g_fullscreen=false;
static RECT  g_windowedRect{0,0,0,0};
static DWORD g_windowedStyle=0;

static void showCursorAgain(){
  while(g_cursorHidden > 0){ ShowCursor(TRUE); --g_cursorHidden; }
  while(g_cursorHidden < 0){ ShowCursor(FALSE); ++g_cursorHidden; }
}
static void hideCursorOnce(){
  if(g_cursorHidden <= 0){ ShowCursor(FALSE); g_cursorHidden = 1; }
}

static int mapKey(WPARAM vk){
  switch(vk){
    case 'W': return KEY_W; case 'A': return KEY_A; case 'S': return KEY_S; case 'D': return KEY_D;
    case VK_SPACE: return KEY_SPACE;
    case VK_SHIFT: case VK_LSHIFT: return KEY_LSHIFT;
    case VK_CONTROL: case VK_LCONTROL: return KEY_LCTRL;
    case VK_MENU: return KEY_LALT;
    case 'E': return KEY_E;
    case 'V': return KEY_V;
    case '1': return KEY_1;
    case '2': return KEY_2;
    case '3': return KEY_3;
    case '4': return KEY_4;
    case 'B': return KEY_B;
    case 'N': return KEY_N;
    case VK_ESCAPE: return KEY_ESC;
    case VK_TAB: return KEY_TAB;
    case VK_F1: return KEY_F1; case VK_F2: return KEY_F2; case VK_F5: return KEY_F5; case VK_F12: return KEY_F12;
    case 'R': return KEY_R;
    case VK_UP: return KEY_UP; case VK_DOWN: return KEY_DOWN; case VK_LEFT: return KEY_LEFT; case VK_RIGHT: return KEY_RIGHT;
    case 'F': return KEY_F; case 'M': return KEY_M; case 'P': return KEY_P;
    case VK_RETURN: return KEY_ENTER;
    default: return -1;
  }
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM w, LPARAM l){
  switch(msg){
    case WM_CLOSE: case WM_DESTROY: PostQuitMessage(0); return 0;
    case WM_SIZE:
      g_w = LOWORD(l); g_h = HIWORD(l); g_resized = true; return 0;
    case WM_SETFOCUS: g_focus = true; return 0;
    case WM_KILLFOCUS:
      // losing focus must hand the mouse back: a hidden cursor in a window that no longer has
      // focus is exactly how a game ends up unusable after an alt-tab
      g_focus = false;
      memset(g_keys, 0, sizeof(g_keys));
      if(g_mouseCaptured){ ReleaseCapture(); g_mouseCaptured = false; }
      showCursorAgain();
      return 0;
    case WM_ACTIVATE:
      if(LOWORD(w) == WA_INACTIVE){
        g_focus = false;
        memset(g_keys, 0, sizeof(g_keys));
        if(g_mouseCaptured){ ReleaseCapture(); g_mouseCaptured = false; }
        showCursorAgain();
      } else {
        g_focus = true;
      }
      return 0;
    case WM_ENTERSIZEMOVE: return 0;
    case WM_EXITSIZEMOVE: return 0;
    case WM_KEYDOWN: case WM_SYSKEYDOWN: {
      int k = mapKey(w);
      if(k>=0){ if(!g_keys[k]) g_pressed[k]=true; g_keys[k]=true; }
      if(w==VK_F4 && (l & (1<<29))) PostQuitMessage(0);
      return 0;
    }
    case WM_KEYUP: case WM_SYSKEYUP: {
      int k = mapKey(w);
      if(k>=0) g_keys[k]=false;
      return 0;
    }
    case WM_CHAR: {
      if(w == 8) g_backspace = true;
      else if(w >= 32 && w < 127 && g_textLen < 31) g_text[g_textLen++] = (char)w;
      return 0;
    }
    case WM_LBUTTONDOWN: {
      g_clicked = true; g_mouseDown = true;
      return 0;
    }
    case WM_LBUTTONUP: {
      g_mouseDown = false;
      return 0;
    }
    case WM_MOUSEMOVE: {
      // client pixels, always: this is the space the UI hit-tests in
      g_mouseX = (float)(short)LOWORD(l);
      g_mouseY = (float)(short)HIWORD(l);
      g_haveMouseMsg = true;
      g_everMouseMsg = true;
      if(g_focus && g_mouseCaptured){
        POINT p; GetCursorPos(&p);
        int cx = g_w/2, cy = g_h/2;
        POINT center; center.x=cx; center.y=cy; ClientToScreen(hwnd,&center);
        g_mdx += (float)(p.x - center.x);
        g_mdy += (float)(p.y - center.y);
        SetCursorPos(center.x, center.y);
      }
      return 0;
    }
    default: break;
  }
  return DefWindowProcW(hwnd,msg,w,l);
}

class Win32Platform : public Platform {
public:
  static const int kBufs = 4, kFrames = 1024;
  HWAVEOUT wo_ = nullptr;
  WAVEHDR hdr_[kBufs];
  short data_[kBufs][kFrames];
  HANDLE audioEvent_ = nullptr, thread_ = nullptr;
  volatile bool running_ = false;
  Audio* audio_ = nullptr;
  bool init(const char* title, int w, int h, bool fullscreen) override {
    SetProcessDPIAware();          // client pixels must match what the UI draws in
    HINSTANCE inst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc = {sizeof(wc)};
    wc.style = CS_OWNDC;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = L"TagGameWindow";
    RegisterClassExW(&wc);

    DWORD style = WS_OVERLAPPEDWINDOW | WS_CLIPSIBLINGS | WS_CLIPCHILDREN;
    RECT rc = {0,0,w,h};
    AdjustWindowRect(&rc, style, FALSE);
    hwnd_ = CreateWindowExW(0, L"TagGameWindow", L"TAG GAME", style,
                            CW_USEDEFAULT, CW_USEDEFAULT, rc.right-rc.left, rc.bottom-rc.top,
                            nullptr, nullptr, inst, nullptr);
    if(!hwnd_) return false;
    {
      DWORD st = (DWORD)GetWindowLongW(hwnd_, GWL_STYLE);
      logLine("[win32] window style 0x%08lx: caption %d, thick frame (resizable) %d, minimize box %d, system menu %d",
              (unsigned long)st, (st & WS_CAPTION) ? 1 : 0, (st & WS_THICKFRAME) ? 1 : 0,
              (st & WS_MINIMIZEBOX) ? 1 : 0, (st & WS_SYSMENU) ? 1 : 0);
    }
    hdc_ = GetDC(hwnd_);

    PIXELFORMATDESCRIPTOR pfd = {};
    pfd.nSize = sizeof(pfd); pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits = 32; pfd.cDepthBits = 24; pfd.cStencilBits = 8;
    pfd.iLayerType = PFD_MAIN_PLANE;
    int pf = ChoosePixelFormat(hdc_, &pfd);
    if(!pf) return false;
    SetPixelFormat(hdc_, pf, &pfd);

    HGLRC temp = wglCreateContext(hdc_);
    if(!temp) return false;
    wglMakeCurrent(hdc_, temp);
    PFN_wglCreateContextAttribsARB createAttribs =
      (PFN_wglCreateContextAttribsARB)wglGetProcAddress("wglCreateContextAttribsARB");
    if(createAttribs){
      const int attribs[] = {
        WGL_CONTEXT_MAJOR_VERSION_ARB, 3,
        WGL_CONTEXT_MINOR_VERSION_ARB, 3,
        WGL_CONTEXT_PROFILE_MASK_ARB, WGL_CONTEXT_CORE_PROFILE_BIT_ARB,
        0
      };
      HGLRC core = createAttribs(hdc_, nullptr, attribs);
      if(core){
        wglMakeCurrent(nullptr, nullptr);
        wglDeleteContext(temp);
        glrc_ = core;
        wglMakeCurrent(hdc_, glrc_);
      } else {
        glrc_ = temp;
      }
    } else {
      glrc_ = temp;
    }
    PFN_wglSwapIntervalEXT swapInterval = (PFN_wglSwapIntervalEXT)wglGetProcAddress("wglSwapIntervalEXT");
    if(swapInterval) swapInterval(0);   // no vsync: frame timing is driven by the fixed-step loop

    ShowWindow(hwnd_, SW_SHOW);
    SetForegroundWindow(hwnd_);
    g_hwnd = hwnd_;
    // The window starts as an ordinary window: visible cursor, no capture, movable and resizable.
    // Capture belongs to the match, and the game asks for it there.
    g_mouseCaptured = false;
    showCursorAgain();
    g_fullscreen = false;
    QueryPerformanceFrequency(&freq_);
    QueryPerformanceCounter(&start_);
    g_w = w; g_h = h;
    if(fullscreen) setFullscreen(true);
    return true;
  }

  void shutdown() override {
    showCursorAgain();
    if(glrc_){ wglMakeCurrent(nullptr,nullptr); wglDeleteContext(glrc_); glrc_=nullptr; }
    if(hdc_ && hwnd_){ ReleaseDC(hwnd_, hdc_); hdc_=nullptr; }
    if(hwnd_){ DestroyWindow(hwnd_); hwnd_=nullptr; }
  }

  bool pump(RawInput& in) override {
    memset(g_pressed, 0, sizeof(g_pressed));
    g_mdx = g_mdy = 0;
    g_clicked = false;
    g_textLen = 0; g_backspace = false;
    MSG msg;
    while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){
      if(msg.message == WM_QUIT) return false;
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
    in.mouseDX = g_mdx; in.mouseDY = g_mdy;
    in.clicked = g_clicked;
    in.mouseDown = g_mouseDown;
    in.textLen = g_textLen;
    for(int i=0;i<g_textLen;++i) in.text[i] = g_text[i];
    in.backspace = g_backspace;
    if(g_mouseCaptured){
      in.mouseX = (float)(g_w/2); in.mouseY = (float)(g_h/2);   // the cursor is parked in the middle
    } else {
      if(!g_everMouseMsg){                     // only seed from the OS until the first mouse message
        POINT p; GetCursorPos(&p); ScreenToClient(hwnd_, &p);
        g_mouseX = (float)p.x; g_mouseY = (float)p.y;
      }
      in.mouseX = g_mouseX; in.mouseY = g_mouseY;
    }
    g_haveMouseMsg = false;
    for(int i=0;i<KEY_COUNT;i++){ in.down[i]=g_keys[i]; in.pressed[i]=g_pressed[i]; }
    in.winW = g_w; in.winH = g_h;
    in.resized = g_resized; g_resized = false;
    in.focus = g_focus;
    return true;
  }

  void swap() override { SwapBuffers(hdc_); }

  double now() override {
    LARGE_INTEGER c; QueryPerformanceCounter(&c);
    return (double)(c.QuadPart - start_.QuadPart) / (double)freq_.QuadPart;
  }

  void* glProc(const char* name) override {
    void* p = (void*)wglGetProcAddress(name);
    if(!p || p==(void*)1 || p==(void*)2 || p==(void*)3 || p==(void*)-1){
      HMODULE mod = GetModuleHandleW(L"opengl32.dll");
      if(mod) p = (void*)GetProcAddress(mod, name);
    }
    return p;
  }

  void setTitle(const char* t) override {
    wchar_t wbuf[256];
    MultiByteToWideChar(CP_UTF8, 0, t, -1, wbuf, 256);
    SetWindowTextW(hwnd_, wbuf);
  }

  void sleepMs(int ms) override { Sleep(ms); }
  // The Win32 build can drive its own menu now: the same messages a real mouse produces, posted
  // with client coordinates, so --menutest exercises this path instead of only the SDL one.
  bool canInjectMouse() const override { return true; }
  void injectMouse(float x, float y, bool click) override {
    injectMouseButton(x, y, 0);
    if(click){ injectMouseButton(x, y, 1); injectMouseButton(x, y, 2); }
  }
  void injectMouseButton(float x, float y, int kind) override {
    if(!hwnd_) return;
    LPARAM lp = MAKELPARAM((int)x, (int)y);
    UINT msg = (kind == 1) ? WM_LBUTTONDOWN : (kind == 2) ? WM_LBUTTONUP : WM_MOUSEMOVE;
    PostMessageW(hwnd_, msg, (kind == 1) ? MK_LBUTTON : 0, lp);   // queued, so the game reads it in its own pump
  }

  void setMouseCapture(bool on) override {
    if(on && !g_focus) on = false;               // never grab the mouse from a background window
    if(on == g_mouseCaptured) return;
    if(on){
      SetCapture(hwnd_);
      hideCursorOnce();
      POINT c{(LONG)(g_w/2), (LONG)(g_h/2)};
      ClientToScreen(hwnd_, &c);
      SetCursorPos(c.x, c.y);
      g_mouseCaptured = true;
    } else {
      if(GetCapture() == hwnd_) ReleaseCapture();
      showCursorAgain();
      g_mouseCaptured = false;
    }
    logLine("[win32] mouse capture %s", on ? "on" : "off");
  }

  bool isFullscreen() const override { return g_fullscreen; }

  void setFullscreen(bool on) override {
    if(!hwnd_ || on == g_fullscreen) return;
    if(on){
      g_windowedStyle = (DWORD)GetWindowLongW(hwnd_, GWL_STYLE);
      GetWindowRect(hwnd_, &g_windowedRect);
      MONITORINFO mi = {sizeof(mi)};
      if(GetMonitorInfoW(MonitorFromWindow(hwnd_, MONITOR_DEFAULTTOPRIMARY), &mi)){
        SetWindowLongW(hwnd_, GWL_STYLE, WS_POPUP | WS_VISIBLE);
        SetWindowPos(hwnd_, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top,
                     mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top,
                     SWP_FRAMECHANGED | SWP_SHOWWINDOW);
      }
      g_fullscreen = true;
    } else {
      SetWindowLongW(hwnd_, GWL_STYLE, g_windowedStyle ? g_windowedStyle : (WS_OVERLAPPEDWINDOW | WS_VISIBLE));
      SetWindowPos(hwnd_, nullptr, g_windowedRect.left, g_windowedRect.top,
                   g_windowedRect.right - g_windowedRect.left, g_windowedRect.bottom - g_windowedRect.top,
                   SWP_FRAMECHANGED | SWP_SHOWWINDOW | SWP_NOZORDER);
      g_fullscreen = false;
    }
    GetClientRect(hwnd_, &g_windowedRect);        // reuse as a scratch rect
    g_w = g_windowedRect.right; g_h = g_windowedRect.bottom; g_resized = true;
    logLine("[win32] fullscreen %s, client %dx%d", g_fullscreen ? "on" : "off", g_w, g_h);
  }

  // ---- audio: waveOut, the simple Win32 path (winmm, no COM, no device enumeration) ----
  bool startAudio(Audio& a) override {
    WAVEFORMATEX wf; ZeroMemory(&wf, sizeof(wf));
    wf.wFormatTag = WAVE_FORMAT_PCM; wf.nChannels = 1; wf.nSamplesPerSec = 44100;
    wf.wBitsPerSample = 16; wf.nBlockAlign = 2; wf.nAvgBytesPerSec = 44100*2;
    audio_ = &a;
    audioEvent_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    MMRESULT r = waveOutOpen(&wo_, WAVE_MAPPER, &wf, (DWORD_PTR)audioEvent_, 0, CALLBACK_EVENT);
    logLine("[audio] waveOutOpen -> %u (%s), waveOutGetNumDevs = %u", (unsigned)r,
            r == MMSYSERR_NOERROR ? "success" : "FAILED", (unsigned)waveOutGetNumDevs());
    if(r != MMSYSERR_NOERROR){
      logLine("[audio] no waveOut device on this machine; the mixer still runs, nothing is played");
      CloseHandle(audioEvent_); audioEvent_ = nullptr; audio_ = nullptr;
      return false;
    }
    for(int i = 0; i < kBufs; ++i){
      ZeroMemory(&hdr_[i], sizeof(WAVEHDR));
      hdr_[i].lpData = (LPSTR)data_[i];
      hdr_[i].dwBufferLength = kFrames*2;
      MMRESULT p = waveOutPrepareHeader(wo_, &hdr_[i], sizeof(WAVEHDR));
      if(p != MMSYSERR_NOERROR) logLine("[audio] prepare buffer %d -> %u", i, (unsigned)p);
    }
    running_ = true;
    thread_ = CreateThread(nullptr, 0, &Win32Platform::audioThread, this, 0, nullptr);
    logLine("[audio] waveOut running with %d buffers of %d frames", kBufs, kFrames);
    return true;
  }
  void stopAudio() override {
    running_ = false;
    if(thread_){ WaitForSingleObject(thread_, 200); CloseHandle(thread_); thread_ = nullptr; }
    if(wo_){
      waveOutReset(wo_);
      for(int i = 0; i < kBufs; ++i) waveOutUnprepareHeader(wo_, &hdr_[i], sizeof(WAVEHDR));
      waveOutClose(wo_); wo_ = nullptr;
    }
    if(audioEvent_){ CloseHandle(audioEvent_); audioEvent_ = nullptr; }
    audio_ = nullptr;
  }
  static DWORD WINAPI audioThread(LPVOID self){ ((Win32Platform*)self)->audioLoop(); return 0; }
  void audioLoop(){
    int next = 0, submitted = 0;
    while(running_){
      WAVEHDR& h = hdr_[next];
      if(h.dwFlags & WHDR_DONE){
        if(submitted > 0) waveOutUnprepareHeader(wo_, &h, sizeof(WAVEHDR));
        audio_->mix(data_[next], kFrames);
        h.dwFlags = 0; h.dwBufferLength = kFrames*2; h.lpData = (LPSTR)data_[next];
        MMRESULT p = waveOutPrepareHeader(wo_, &h, sizeof(WAVEHDR));
        MMRESULT w = waveOutWrite(wo_, &h, sizeof(WAVEHDR));
        if(submitted < 4 || w != MMSYSERR_NOERROR)
          logLine("[audio] buffer %d: prepare %u, write %u, frames %ld total", next, (unsigned)p,
                  (unsigned)w, audio_->framesMixed());
        ++submitted;
        next = (next + 1) % kBufs;
      } else {
        WaitForSingleObject(audioEvent_, 20);
      }
    }
  }
  const char* name() const override { return "win32"; }

private:
  HWND hwnd_=nullptr; HDC hdc_=nullptr; HGLRC glrc_=nullptr;
  LARGE_INTEGER freq_{}, start_{};
};

Platform* createPlatform(){ return new Win32Platform(); }

} // namespace tag
#endif
