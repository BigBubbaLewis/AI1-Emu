// SPDX-License-Identifier: MIT - AI1 Emu contributors, 2026.
#include "ui_sound.h"
#include <SDL.h>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <filesystem>
#include <mutex>
#include <random>
#include <thread>
#include <vector>

// MP3 decoding: minimp3 (public domain, CC0; vendor/genesis-plus-gx/core/sound/minimp3/,
// with its LICENSE.txt), kept in its own namespace so it never meets the copy inside a core.
// Without SIMD, so no intrinsics headers end up inside the namespace; music is cheap to decode.
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
// minimp3 declares its functions extern "C", so the namespace does not keep them apart from
// the Genesis core's own copy: give ours different names.
#define mp3dec_init ai1_mp3dec_init
#define mp3dec_decode_frame ai1_mp3dec_decode_frame
#define mp3dec_f32_to_s16 ai1_mp3dec_f32_to_s16
namespace mp3 {
#define MINIMP3_IMPLEMENTATION
#define MINIMP3_NO_SIMD
#include "../vendor/genesis-plus-gx/core/sound/minimp3/minimp3.h"
}

namespace uisound {
namespace {
constexpr int rate = 48000;
constexpr size_t ringSize = size_t(rate) * 2 * 2; // two seconds of stereo music
std::mutex lock;
std::condition_variable wake;
SDL_AudioDeviceID device = 0;
bool effectsOn = false, musicOn = false, paused = false;
float effectGain = .5f, musicGain = .3f;
std::vector<float> effect; // the sound playing now (mono)
size_t effectPos = 0;
// Music: a worker thread decodes the playlist into this ring (stereo, interleaved, 48 kHz);
// the audio callback plays from it.
std::vector<float> ring(ringSize);
size_t ringRead = 0, ringCount = 0;
std::vector<std::string> playlist;
std::thread worker;
bool workerStop = false;
std::string musicPath, problem;
// Music in games (mixInto): louder levels than the library's, as it sits under game sound.
bool inGame = false;
float inGameGain = .55f;
double mixPhase = 0; // position between the ring's first two frames
int skipRequest = 0; // +1 next song, -1 previous song (the worker acts on it)
std::string playRequest; // a song chosen on the Music tab (the worker acts on it)
bool userPaused = false; // paused on the Music tab
std::string nowPlayingName;

float gainFor(int volume, bool forMusic) {
 static const float fx[3] = {.25f, .5f, .8f}, mu[3] = {.12f, .25f, .45f};
 const int v = volume < 0 ? 0 : volume > 2 ? 2 : volume;
 return forMusic ? mu[v] : fx[v];
}

// A soft sine "blip" with a quick fade in and out, optionally gliding in pitch.
std::vector<float> blip(float from, float to, float seconds, float level) {
 int n = int(rate * seconds);
 std::vector<float> out(static_cast<size_t>(n));
 float phase = 0;
 for (int i = 0; i < n; ++i) {
  float t = float(i) / float(n);
  float freq = from + (to - from) * t;
  phase += 2.f * 3.14159265f * freq / rate;
  float env = std::min(1.f, t * 25.f) * std::pow(1.f - t, 2.2f);
  out[size_t(i)] = std::sin(phase) * env * level;
 }
 return out;
}

float limit(float v) { return v < -1.f ? -1.f : v > 1.f ? 1.f : v; }

void callback(void*, Uint8* stream, int bytes) {
 float* out = reinterpret_cast<float*>(stream);
 int frames = bytes / int(sizeof(float) * 2);
 bool took = false;
 {
  std::lock_guard<std::mutex> l(lock);
  for (int i = 0; i < frames; ++i) {
   float left = 0, right = 0;
   if (!paused && !userPaused && musicOn && ringCount >= 2) {
    left = ring[ringRead] * musicGain; right = ring[ringRead + 1] * musicGain;
    ringRead = (ringRead + 2) % ringSize; ringCount -= 2; took = true;
   }
   if (!paused && effectPos < effect.size()) { float e = effect[effectPos++] * effectGain; left += e; right += e; }
   out[i * 2] = limit(left);
   out[i * 2 + 1] = limit(right);
  }
 }
 if (took) wake.notify_all();
}

bool readFile(const std::string& path, std::vector<uint8_t>& out, size_t max) {
 SDL_RWops* f = SDL_RWFromFile(path.c_str(), "rb");
 if (!f) return false;
 Sint64 size = SDL_RWsize(f);
 bool ok = size > 0 && size_t(size) <= max;
 if (ok) { out.resize(size_t(size)); ok = SDL_RWread(f, out.data(), 1, out.size()) == out.size(); }
 SDL_RWclose(f);
 return ok;
}

// Linear resampling of stereo float to 48 kHz, carried across chunks.
struct Resampler {
 double step = 1, pos = 0;
 std::vector<float> buf; // the last sample of the previous chunk, then the new one
 void run(const float* in, size_t frames, std::vector<float>& out) {
  if (!frames) return;
  buf.insert(buf.end(), in, in + frames * 2);
  size_t n = buf.size() / 2;
  while (pos + 1 < double(n)) {
   size_t i = size_t(pos);
   float f = float(pos - double(i));
   out.push_back(buf[i * 2] * (1 - f) + buf[i * 2 + 2] * f);
   out.push_back(buf[i * 2 + 1] * (1 - f) + buf[i * 2 + 3] * f);
   pos += step;
  }
  pos -= double(n - 1);
  buf.erase(buf.begin(), buf.end() - 2);
 }
};

// One track, read a piece at a time as 48 kHz stereo float. MP3 is decoded frame by frame
// from the file in memory (a few MB); WAV is converted whole by SDL.
struct Track {
 std::vector<uint8_t> data;
 size_t offset = 0;
 bool isMp3 = false;
 mp3::mp3dec_t dec{};
 Resampler resample;
 std::vector<float> wav;
 size_t wavPos = 0;

 bool open(const std::string& path) {
  std::string ext = path.size() > 4 ? path.substr(path.size() - 4) : "";
  for (auto& c : ext) c = char(std::tolower(static_cast<unsigned char>(c)));
  if (ext == ".mp3") {
   isMp3 = true;
   if (!readFile(path, data, 64u * 1024 * 1024)) return false;
   // Skip an ID3v2 tag (it can hold a picture that would confuse the frame search).
   if (data.size() > 10 && data[0] == 'I' && data[1] == 'D' && data[2] == '3')
    offset = 10 + ((size_t(data[6] & 0x7f) << 21) | (size_t(data[7] & 0x7f) << 14) | (size_t(data[8] & 0x7f) << 7) | size_t(data[9] & 0x7f));
   mp3::mp3dec_init(&dec);
   return offset < data.size();
  }
  if (ext != ".wav") return false;
  SDL_AudioSpec spec;
  Uint8* raw = nullptr;
  Uint32 length = 0;
  if (!SDL_LoadWAV(path.c_str(), &spec, &raw, &length)) return false;
  SDL_AudioCVT cvt;
  bool ok = SDL_BuildAudioCVT(&cvt, spec.format, spec.channels, spec.freq, AUDIO_F32SYS, 2, rate) >= 0;
  if (ok) {
   std::vector<Uint8> buffer(size_t(length) * size_t(std::max(1, cvt.len_mult)));
   std::copy(raw, raw + length, buffer.begin());
   cvt.buf = buffer.data();
   cvt.len = int(length);
   ok = SDL_ConvertAudio(&cvt) == 0;
   if (ok) {
    const float* f = reinterpret_cast<const float*>(buffer.data());
    wav.assign(f, f + cvt.len_cvt / int(sizeof(float)));
    if (wav.size() % 2) wav.pop_back();
   }
  }
  SDL_FreeWAV(raw);
  return ok && wav.size() >= 2;
 }

 // Appends some music to out; false at the end of the track.
 bool read(std::vector<float>& out) {
  if (!isMp3) {
   size_t n = std::min<size_t>(8192, wav.size() - wavPos);
   out.insert(out.end(), wav.begin() + long(wavPos), wav.begin() + long(wavPos + n));
   wavPos += n;
   return n > 0;
  }
  mp3::mp3d_sample_t pcm[MINIMP3_MAX_SAMPLES_PER_FRAME];
  std::vector<float> frames;
  for (int tries = 0; tries < 8 && out.empty(); ++tries) {
   if (offset >= data.size()) return false;
   mp3::mp3dec_frame_info_t info{};
   int samples = mp3::mp3dec_decode_frame(&dec, data.data() + offset, int(std::min<size_t>(data.size() - offset, 1u << 30)), pcm, &info);
   if (info.frame_bytes <= 0) return false; // nothing more that is MP3
   offset += size_t(info.frame_bytes);
   if (samples <= 0 || info.hz <= 0 || info.channels <= 0) continue;
   resample.step = double(info.hz) / rate;
   frames.resize(size_t(samples) * 2);
   for (int i = 0; i < samples; ++i) {
    float l = pcm[i * info.channels] / 32768.f;
    float r = info.channels > 1 ? pcm[i * info.channels + 1] / 32768.f : l;
    frames[size_t(i) * 2] = l; frames[size_t(i) * 2 + 1] = r;
   }
   resample.run(frames.data(), size_t(samples), out);
  }
  return true;
 }
};

// Plays the playlist in a shuffled order, over and over, until told to stop.
void decodeLoop(std::vector<std::string> list) {
 std::mt19937 random(unsigned(std::chrono::steady_clock::now().time_since_epoch().count()));
 std::vector<std::string> order;
 size_t next = 0;
 int failedInARow = 0;
 std::vector<float> chunk;
 std::vector<std::string> history; // songs played, oldest first, for Back
 std::string backTo;
 for (;;) {
  std::string chosen;
  {
   std::lock_guard<std::mutex> l(lock);
   if (workerStop) return;
   chosen.swap(playRequest);
  }
  if (chosen.empty()) chosen.swap(backTo);
  if (next >= order.size() || (!chosen.empty() && order.empty())) {
   std::string last = order.empty() ? "" : order.back();
   order = list;
   std::shuffle(order.begin(), order.end(), random);
   if (order.size() > 1 && order.front() == last) std::swap(order.front(), order.back()); // no song twice in a row
   next = 0;
  }
  if (!chosen.empty()) { // play it now; the shuffled order carries on after it
   auto at = std::find(order.begin(), order.end(), chosen);
   if (at != order.end()) next = size_t(at - order.begin());
  }
  Track track;
  const std::string& path = order[next++];
  if (!track.open(path)) {
   if (++failedInARow >= int(list.size())) {
    std::lock_guard<std::mutex> l(lock);
    problem = "None of the music files could be played (use .mp3 or .wav files)";
    return;
   }
   continue;
  }
  {
   std::lock_guard<std::mutex> l(lock);
   nowPlayingName = std::filesystem::u8path(path).stem().u8string();
  }
  history.push_back(path);
  if (history.size() > 100) history.erase(history.begin());
  bool any = false, skipped = false;
  while (!skipped) {
   chunk.clear();
   if (!track.read(chunk)) break;
   any = any || !chunk.empty();
   size_t done = 0;
   while (done < chunk.size()) {
    std::unique_lock<std::mutex> l(lock);
    wake.wait(l, [] { return workerStop || skipRequest != 0 || !playRequest.empty() || ringCount + 2 <= ringSize; });
    if (workerStop) return;
    if (!playRequest.empty()) { ringRead = ringCount = 0; skipped = true; break; } // the loop's top plays it
    if (skipRequest) {
     // Next or previous song: drop what is buffered so the change is heard at once.
     // Back: the song before this one (or this one again, from the start, when it was the first).
     if (skipRequest < 0) {
      if (history.size() >= 2) history.pop_back();
      backTo = history.back();
      history.pop_back(); // it goes back on when it plays
     }
     skipRequest = 0;
     ringRead = ringCount = 0;
     skipped = true;
     break;
    }
    while (done < chunk.size() && ringCount + 2 <= ringSize) {
     size_t at = (ringRead + ringCount) % ringSize;
     ring[at] = chunk[done]; ring[at + 1] = chunk[done + 1];
     ringCount += 2; done += 2;
    }
   }
  }
  if (skipped) { failedInARow = 0; continue; }
  failedInARow = any ? 0 : failedInARow + 1;
  if (failedInARow >= int(list.size())) {
   std::lock_guard<std::mutex> l(lock);
   problem = "None of the music files could be played (use .mp3 or .wav files)";
   return;
  }
 }
}

void stopWorker() {
 if (!worker.joinable()) return;
 { std::lock_guard<std::mutex> l(lock); workerStop = true; }
 wake.notify_all();
 worker.join();
 std::lock_guard<std::mutex> l(lock);
 workerStop = false; ringRead = ringCount = 0; skipRequest = 0; playRequest.clear();
}

void startWorker() {
 if (worker.joinable() || playlist.empty()) return;
 worker = std::thread(decodeLoop, playlist);
}

// The music folder's .mp3 and .wav files, by name; else the single file.
std::vector<std::string> findMusic(const std::string& musicFile) {
 namespace fs = std::filesystem;
 std::vector<std::string> found;
 std::error_code ec;
 fs::path folder = fs::u8path(musicFile).parent_path() / "music";
 for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
  std::string ext = it->path().extension().u8string();
  for (auto& c : ext) c = char(std::tolower(static_cast<unsigned char>(c)));
  if ((ext == ".mp3" || ext == ".wav") && it->is_regular_file(ec)) found.push_back(it->path().u8string());
 }
 std::sort(found.begin(), found.end());
 if (found.empty() && fs::is_regular_file(fs::u8path(musicFile), ec)) found.push_back(musicFile);
 return found;
}

void openDevice() {
 if (device) return;
 if (!SDL_WasInit(SDL_INIT_AUDIO) && SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) return;
 SDL_AudioSpec want{}, have{};
 want.freq = rate; want.format = AUDIO_F32SYS; want.channels = 2; want.samples = 1024; want.callback = callback;
 device = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
 if (device) SDL_PauseAudioDevice(device, paused ? 1 : 0);
}
void closeDevice() { if (device) { SDL_CloseAudioDevice(device); device = 0; } }
bool musicReady() { return musicOn && !playlist.empty(); }
// Backstop for a program that ends without shutdown(): a std::thread still running when the
// program exits ends it with an error, so the worker is stopped here. Defined after everything
// stopWorker uses, so it is destroyed before them.
struct StopAtExit { ~StopAtExit() { stopWorker(); } } stopAtExit;
} // namespace

void rescanMusic() { std::lock_guard<std::mutex> l(lock); musicPath.clear(); }

void configure(bool effects, int effectVolume, bool musicWanted, int musicVolume, const std::string& musicFile) {
 bool reload = musicWanted && (musicFile != musicPath || playlist.empty());
 if (reload || !musicWanted) stopWorker();
 std::vector<std::string> found;
 if (reload) found = findMusic(musicFile);
 {
  std::lock_guard<std::mutex> l(lock);
  effectsOn = effects; effectGain = gainFor(effectVolume, false);
  musicOn = musicWanted; musicGain = gainFor(musicVolume, true);
  if (reload) {
   playlist = found;
   musicPath = found.empty() ? std::string() : musicFile;
   problem = found.empty() ? "Put .mp3 or .wav files in the themes/music folder" : "";
  }
  if (!musicWanted) problem.clear();
 }
 if (musicReady() && !paused) startWorker();
 if (effectsOn || musicReady()) openDevice(); else closeDevice();
}

void play(Effect e) {
 if (!device || !effectsOn || paused) return;
 std::vector<float> s;
 switch (e) {
 case Move: s = blip(1250.f, 1250.f, .035f, .35f); break;
 case Select: s = blip(880.f, 1320.f, .08f, .5f); break;
 case Back: s = blip(990.f, 660.f, .08f, .45f); break;
 case Toggle: s = blip(1100.f, 1100.f, .05f, .45f); break;
 }
 std::lock_guard<std::mutex> l(lock);
 effect = std::move(s);
 effectPos = 0;
}

void suspend(bool p) {
 { std::lock_guard<std::mutex> l(lock); if (p == paused) return; paused = p; effect.clear(); }
 // On Switch the game opens its own audio device in this process, so let go of ours, and
 // stop decoding (a new song starts when the library comes back).
 if (p) { closeDevice(); stopWorker(); }
 else {
  if (musicReady()) startWorker();
  if (effectsOn || musicReady()) openDevice();
 }
}

void shutdown() {
 closeDevice();
 stopWorker();
 std::lock_guard<std::mutex> l(lock);
 playlist.clear(); musicPath.clear();
}

std::string musicProblem() { std::lock_guard<std::mutex> l(lock); return problem; }

bool startInGame(int musicVolume, const std::string& musicFile) {
 stopWorker();
 std::vector<std::string> found = findMusic(musicFile);
 {
  std::lock_guard<std::mutex> l(lock);
  static const float levels[3] = {.3f, .55f, .85f};
  inGameGain = levels[musicVolume < 0 ? 0 : musicVolume > 2 ? 2 : musicVolume];
  playlist = found;
  musicPath = found.empty() ? std::string() : musicFile;
  problem = found.empty() ? "Put .mp3 or .wav files in the themes/music folder" : "";
  inGame = !found.empty();
  mixPhase = 0;
 }
 if (!found.empty()) startWorker();
 return !found.empty();
}

void stopInGame() {
 stopWorker();
 std::lock_guard<std::mutex> l(lock);
 inGame = false; playlist.clear(); musicPath.clear(); nowPlayingName.clear();
}

void skipSong(int direction) {
 {
  std::lock_guard<std::mutex> l(lock);
  if (!worker.joinable() || playlist.empty()) return;
  skipRequest = direction < 0 ? -1 : 1;
 }
 wake.notify_all();
}

std::string nowPlaying() { std::lock_guard<std::mutex> l(lock); return worker.joinable() ? nowPlayingName : std::string(); }

void setMusicPaused(bool pause) { std::lock_guard<std::mutex> l(lock); userPaused = pause; }
bool musicPaused() { std::lock_guard<std::mutex> l(lock); return userPaused; }

std::vector<std::string> songNames(const std::string& musicFile) {
 std::vector<std::string> names;
 for (const auto& path : findMusic(musicFile)) names.push_back(std::filesystem::u8path(path).stem().u8string());
 return names;
}

void playSong(const std::string& musicFile, size_t index) {
 std::vector<std::string> found = findMusic(musicFile);
 if (index >= found.size()) return;
 {
  std::lock_guard<std::mutex> l(lock);
  if (!worker.joinable()) return;
  playRequest = found[index];
  userPaused = false;
 }
 wake.notify_all();
}

void mixInto(int16_t* stereo, size_t frames, unsigned outRate, float gain) {
 if (!stereo || !frames || outRate < 8000 || gain <= 0) return;
 bool took = false;
 {
  std::lock_guard<std::mutex> l(lock);
  if (!inGame) return;
  const double step = double(rate) / double(outRate); // ring frames per game frame
  const float scale = 32767.f * gain * inGameGain;
  for (size_t i = 0; i < frames && ringCount >= 4 && !userPaused; ++i) {
   size_t a = ringRead, b = (ringRead + 2) % ringSize;
   float f = float(mixPhase);
   float left = ring[a] * (1 - f) + ring[b] * f, right = ring[a + 1] * (1 - f) + ring[b + 1] * f;
   int l16 = int(stereo[i * 2]) + int(left * scale), r16 = int(stereo[i * 2 + 1]) + int(right * scale);
   stereo[i * 2] = int16_t(l16 < -32768 ? -32768 : l16 > 32767 ? 32767 : l16);
   stereo[i * 2 + 1] = int16_t(r16 < -32768 ? -32768 : r16 > 32767 ? 32767 : r16);
   mixPhase += step;
   while (mixPhase >= 1 && ringCount >= 4) { ringRead = (ringRead + 2) % ringSize; ringCount -= 2; mixPhase -= 1; took = true; }
  }
 }
 if (took) wake.notify_all();
}
} // namespace uisound
