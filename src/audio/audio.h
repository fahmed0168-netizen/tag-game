#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace tag {

// The sounds this build actually has a real recording for. Anything not in this list has no
// sound, on purpose: there is no generated audio in this game, so a missing recording is a
// missing sound, not a synthesised stand-in.
enum class Sfx : int {
  UiClick = 0,
  UiOn,
  UiOff,
  UiComplete,
  Footstep,
  Jump,
  Land,
  Tag,
  Tagged,
  Frozen,
  Countdown,
  RoundStart,
  RoundEnd,
  Count
};

struct SoundClip {
  std::string file;
  std::vector<int16_t> pcm;      // mono, 44100 Hz, 16-bit
  int rate = 44100;
  int segments = 1;              // >1 when the file is a bank of one-shots (footsteps)
  bool loaded = false;
};

struct Voice {
  const SoundClip* clip = nullptr;
  int pos = 0;
  int start = 0, end = 0;        // the segment being played
  float gain = 1.0f;
  bool loop = false;
  bool active = false;
};

// A small software mixer. The platform backend owns the device and calls mix() from its audio
// callback or its buffer thread; nothing here touches an OS audio API.
class Audio {
public:
  bool init(const char* dir);         // loads every clip it can find, logs what it got
  void shutdown();

  void play(Sfx s, float gain = 1.0f);
  void playAmbience(int index);       // 0..3 = the four maps, 4 = menu loop, -1 = silence
  void stopLoops();
  void mix(int16_t* out, int frames); // mono 44100

  bool enabled() const { return !clips_.empty(); }
  int  loadedCount() const;
  long framesMixed() const { return framesMixed_; }
  int  activeVoices() const;
  const SoundClip* clip(Sfx s) const;
  const SoundClip* ambience(int index) const;
  const char* dir() const { return dir_.c_str(); }

private:
  std::vector<SoundClip> clips_;      // indexed by Sfx
  std::vector<SoundClip> ambience_;   // indexed by map, then the menu loop
  Voice voices_[16];
  std::string dir_;
  long framesMixed_ = 0;
  void startVoice(const SoundClip* c, float gain, bool loop, int seg = -1);
};

} // namespace tag
