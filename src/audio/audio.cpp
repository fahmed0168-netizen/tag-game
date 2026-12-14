#include "audio.h"
#include "../core/log.h"
#include <cstdio>
#include <cstring>
#include <cmath>
#include <cstdlib>

namespace tag {

namespace {

// A plain 16-bit PCM WAV reader. The recordings were converted to mono 44.1 kHz 16-bit for this,
// so nothing else has to be handled here.
bool readWav(const std::string& path, SoundClip& out){
  FILE* f = fopen(path.c_str(), "rb");
  if(!f) return false;
  char id[4]; uint32_t sz = 0;
  if(fread(id, 1, 4, f) != 4 || memcmp(id, "RIFF", 4) != 0){ fclose(f); return false; }
  if(fread(&sz, 4, 1, f) != 1){ fclose(f); return false; }
  if(fread(id, 1, 4, f) != 4 || memcmp(id, "WAVE", 4) != 0){ fclose(f); return false; }
  int channels = 0, rate = 0, bits = 0;
  std::vector<int16_t> pcm;
  while(true){
    char cid[4]; uint32_t csz = 0;
    if(fread(cid, 1, 4, f) != 4) break;
    if(fread(&csz, 4, 1, f) != 1) break;
    if(memcmp(cid, "fmt ", 4) == 0){
      uint16_t fmt = 0, ch = 0; uint32_t sr = 0; uint32_t br = 0; uint16_t ba = 0, bps = 0;
      if(fread(&fmt, 2, 1, f) != 1 || fread(&ch, 2, 1, f) != 1 || fread(&sr, 4, 1, f) != 1 ||
         fread(&br, 4, 1, f) != 1 || fread(&ba, 2, 1, f) != 1 || fread(&bps, 2, 1, f) != 1){ break; }
      channels = ch; rate = (int)sr; bits = bps;
      if(csz > 16) fseek(f, (long)(csz - 16), SEEK_CUR);
    } else if(memcmp(cid, "data", 4) == 0){
      if(bits != 16 || channels < 1){ fseek(f, (long)csz, SEEK_CUR); continue; }
      size_t frames = csz / (size_t)(channels * 2);
      std::vector<int16_t> raw(frames * (size_t)channels);
      if(fread(raw.data(), 2, raw.size(), f) != raw.size()){ break; }
      pcm.resize(frames);
      for(size_t i = 0; i < frames; ++i){          // downmix to mono
        int acc = 0;
        for(int c = 0; c < channels; ++c) acc += raw[i*(size_t)channels + (size_t)c];
        pcm[i] = (int16_t)(acc / channels);
      }
    } else {
      fseek(f, (long)csz, SEEK_CUR);
    }
  }
  fclose(f);
  if(pcm.empty()) return false;
  out.pcm = std::move(pcm);
  out.rate = rate ? rate : 44100;
  out.file = path;
  out.loaded = true;
  return true;
}

std::string join(const std::string& d, const char* n){ return d + "/" + n; }

} // namespace

const SoundClip* Audio::clip(Sfx s) const {
  size_t i = (size_t)s;
  if(i >= clips_.size() || !clips_[i].loaded) return nullptr;
  return &clips_[i];
}

const SoundClip* Audio::ambience(int index) const {
  if(index < 0 || index >= (int)ambience_.size() || !ambience_[(size_t)index].loaded) return nullptr;
  return &ambience_[(size_t)index];
}

int Audio::loadedCount() const {
  int n = 0;
  for(const auto& c : clips_) if(c.loaded) ++n;
  for(const auto& c : ambience_) if(c.loaded) ++n;
  return n;
}

int Audio::activeVoices() const {
  int n = 0;
  for(const auto& v : voices_) if(v.active) ++n;
  return n;
}

bool Audio::init(const char* dir){
  dir_ = dir ? dir : "assets/audio/wav";
  const char* names[(int)Sfx::Count] = {
    "ui-button-1.wav",   // menu click
    "ui-on.wav",         // confirm / on
    "ui-off.wav",        // back / off
    "ui-complete.wav",   // completion
    "footsteps-grass.wav",
    "sfx-jump.wav",
    "sfx-land.wav",
    "sfx-tag.wav",
    "sfx-tagged.wav",
    "sfx-frozen.wav",
    "sfx-countdown.wav",
    "sfx-round-start.wav",
    "sfx-round-end.wav"
  };
  clips_.assign((size_t)Sfx::Count, SoundClip());
  int loaded = 0;
  for(int i = 0; i < (int)Sfx::Count; ++i){
    SoundClip c;
    if(readWav(join(dir_, names[i]), c)){
      c.segments = (i == (int)Sfx::Footstep) ? 12 : 1;   // the footsteps file is a bank of 12 steps
      clips_[(size_t)i] = c;
      ++loaded;
      logLine("[audio] loaded %s: %d frames at %d Hz, %d segment(s)", names[i], (int)c.pcm.size(), c.rate, c.segments);
    } else {
      logLine("[audio] MISSING %s (no sound for this event; nothing is synthesised)", names[i]);
    }
  }
  const char* amb[5] = { "amb-forest.wav", "amb-industrial-faded.wav", "amb-rooftops-trimmed.wav",
                         "amb-cavern.wav", "menu-loop-trimmed.wav" };
  ambience_.assign(5, SoundClip());
  for(int i = 0; i < 5; ++i){
    SoundClip c;
    if(readWav(join(dir_, amb[i]), c)){
      ambience_[(size_t)i] = c;
      ++loaded;
      logLine("[audio] loaded bed %s: %.2f s", amb[i], (double)c.pcm.size() / (double)c.rate);
    } else {
      logLine("[audio] MISSING bed %s", amb[i]);
    }
  }
  logLine("[audio] %d clip(s) loaded from %s", loaded, dir_.c_str());
  return loaded > 0;
}

void Audio::shutdown(){
  stopLoops();
  clips_.clear();
  ambience_.clear();
}

void Audio::startVoice(const SoundClip* c, float gain, bool loop, int seg){
  if(!c || !c->loaded) return;
  int n = c->segments > 0 ? c->segments : 1;
  int s = seg;
  if(s < 0) s = (int)((rand() / (float)RAND_MAX) * (float)n);
  if(s >= n) s = n - 1;
  int per = (int)c->pcm.size() / n;
  for(auto& v : voices_){
    if(!v.active){
      v.clip = c; v.pos = 0; v.gain = gain; v.loop = loop; v.active = true;
      v.start = per * s; v.end = (s == n - 1) ? (int)c->pcm.size() : per * (s + 1);
      return;
    }
  }
  // no free voice: steal the quietest one
  int best = 0;
  for(int i = 1; i < 16; ++i) if(voices_[i].gain < voices_[best].gain) best = i;
  Voice& v = voices_[best];
  v.clip = c; v.pos = 0; v.gain = gain; v.loop = loop; v.active = true;
  v.start = per * s; v.end = (s == n - 1) ? (int)c->pcm.size() : per * (s + 1);
}

void Audio::play(Sfx s, float gain){
  const SoundClip* c = clip(s);
  if(!c){ return; }
  startVoice(c, gain, false);
}

void Audio::playAmbience(int index){
  stopLoops();
  const SoundClip* c = ambience(index);
  if(!c) return;
  startVoice(c, 0.35f, true, 0);
}

void Audio::stopLoops(){
  for(auto& v : voices_) if(v.loop) v.active = false;
}

void Audio::mix(int16_t* out, int frames){
  for(int i = 0; i < frames; ++i) out[i] = 0;
  for(auto& v : voices_){
    if(!v.active || !v.clip) continue;
    const std::vector<int16_t>& p = v.clip->pcm;
    for(int i = 0; i < frames; ++i){
      int idx = v.start + v.pos;
      if(idx >= v.end){
        if(v.loop){ v.pos = 0; idx = v.start; }
        else { v.active = false; break; }
      }
      int s = out[i] + (int)(p[(size_t)idx] * v.gain);
      if(s > 32767) s = 32767;
      if(s < -32768) s = -32768;
      out[i] = (int16_t)s;
      ++v.pos;
    }
  }
  framesMixed_ += frames;
}

} // namespace tag
