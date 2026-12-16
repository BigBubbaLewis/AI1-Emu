// SPDX-License-Identifier: MIT - AI1 Emu contributors, 2026.
#include "autotune.h"
#include "app_version.h"
#include "safe_file.h"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <sstream>

namespace fs = std::filesystem;

namespace autotune {
namespace {
std::string readText(const std::string& path) {
 std::ifstream f(fs::u8path(path), std::ios::binary);
 return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}
bool writeText(const std::string& path, const std::string& text) { return safeWriteFile(path, text.data(), text.size()); }
// Read and rewrite rather than std::filesystem::copy_file: overwriting with copy_file is not
// reliable on every toolchain AI1 Emu is built with (it failed in the MinGW host build).
bool copyText(const std::string& from, const std::string& to) {
 std::error_code ec;
 if (!fs::is_regular_file(fs::u8path(from), ec)) return false;
 return writeText(to, readText(from));
}
std::vector<std::string> splitOn(const std::string& s, char sep) {
 std::vector<std::string> out;
 std::string piece;
 std::istringstream in(s);
 while (std::getline(in, piece, sep)) out.push_back(piece);
 if (!s.empty() && s.back() == sep) out.push_back("");
 return out;
}
// key=value lines; later lines win, except keys collected by the caller.
std::vector<std::pair<std::string, std::string>> lines(const std::string& text) {
 std::vector<std::pair<std::string, std::string>> out;
 std::istringstream in(text);
 std::string line;
 while (std::getline(in, line)) {
  if (!line.empty() && line.back() == '\r') line.pop_back();
  auto eq = line.find('=');
  if (eq == std::string::npos || eq == 0) continue;
  out.push_back({line.substr(0, eq), line.substr(eq + 1)});
 }
 return out;
}
std::string clean(std::string s) {
 for (char& c : s) if (c == '\n' || c == '\r' || c == '|' || c == '\t') c = ' ';
 return s;
}
std::string lower(std::string s) { for (char& c : s) c = char(std::tolower((unsigned char)c)); return s; }
int indexOf(const Knob& k, const std::string& value) {
 for (size_t i = 0; i < k.values.size(); ++i) if (k.values[i] == value) return int(i);
 return -1;
}
std::string num(double v, int decimals = 2) {
 char b[48];
 std::snprintf(b, sizeof b, "%.*f", decimals, v);
 return b;
}
double toNum(const std::string& s, double fallback = -1) {
 if (s.empty()) return fallback;
 char* end = nullptr;
 double v = std::strtod(s.c_str(), &end);
 return end && end != s.c_str() ? v : fallback;
}
std::string base(const std::string& root) { return root + "autotune/"; }
} // namespace

// ------------------------------------------------------------------ knobs
std::vector<Knob> knobsFor(Platform p) {
 std::vector<Knob> out;
 switch (p) {
 case Platform::N64:
  // GLideN64 render size. 1280x960 is the largest picture the N64 runner's frame buffer holds.
  out.push_back({"mupen64plus-43screensize", "Internal resolution", {"320x240", "640x480", "960x720", "1280x960"}, {"320\xC3\x97" "240 (native)", "640\xC3\x97" "480", "960\xC3\x97" "720", "1280\xC3\x97" "960"}, true, false});
  break;
 case Platform::PSP:
  // PPSSPP render size; larger sizes do not fit the runner's 1280x960 frame buffer.
  out.push_back({"ppsspp_internal_resolution", "Internal resolution", {"480x272", "960x544"}, {"480\xC3\x97" "272 (native)", "960\xC3\x97" "544 (2\xC3\x97)"}, true, false});
  break;
 case Platform::PS1:
  // Only present in PCSX ReARMed builds with the NEON GPU (the core declares it or not).
  out.push_back({"pcsx_rearmed_neon_enhancement_enable", "Enhanced resolution", {"disabled", "enabled"}, {"Off (native)", "2\xC3\x97 (3D games)"}, true, false});
  break;
 case Platform::N3DS:
  // Azahar's render scale (Android core). In the large-screen layout the frame stays 1920x960 up
  // to 3x, so these fit the runner's frame buffer.
  out.push_back({"citra_resolution_factor", "Internal resolution", {"1", "2", "3"}, {"400\xC3\x97" "240 (native)", "800\xC3\x97" "480 (2\xC3\x97)", "1200\xC3\x97" "720 (3\xC3\x97)"}, true, false});
  break;
 case Platform::DS:
  out.push_back({"melonds_threaded_renderer", "3D rendering", {"enabled", "disabled"}, {"Two cores", "One core"}, false, false});
  break;
 default: break;
 }
 switch (p) {
 case Platform::GBA: case Platform::GB: case Platform::GBC: case Platform::NES: case Platform::SNES:
 case Platform::Genesis: case Platform::MasterSystem: case Platform::GameGear:
  out.push_back({rewindKey, "Rewind snapshots", {"off", "on"}, {"Rewind off", "Rewind on"}, false, true});
  break;
 default: break;
 }
 return out;
}

std::vector<Knob> availableKnobs(Platform p, const std::map<std::string, std::vector<std::string>>& declared, bool rewindOn) {
 std::vector<Knob> out;
 for (auto k : knobsFor(p)) {
  if (k.frontend) { if (k.key == rewindKey && rewindOn) out.push_back(k); continue; }
  auto it = declared.find(k.key);
  if (it == declared.end()) continue;
  Knob kept = k;
  kept.values.clear();
  kept.names.clear();
  for (size_t i = 0; i < k.values.size(); ++i)
   if (std::find(it->second.begin(), it->second.end(), k.values[i]) != it->second.end()) { kept.values.push_back(k.values[i]); kept.names.push_back(k.names[i]); }
  if (kept.values.size() >= 2) out.push_back(kept);
 }
 return out;
}

bool allowedOverride(Platform p, const std::string& key, const std::string& value) {
 for (auto& k : knobsFor(p)) if (k.key == key) return indexOf(k, value) >= 0;
 return false;
}

std::string valueName(const Knob& k, const std::string& value) {
 int i = indexOf(k, value);
 return i >= 0 && size_t(i) < k.names.size() ? k.names[size_t(i)] : value;
}

std::string describe(const Config& c, const std::vector<Knob>& knobs) {
 std::string out;
 for (auto& k : knobs) {
  auto it = c.find(k.key);
  if (it == c.end()) continue;
  if (!out.empty()) out += " \xC2\xB7 ";
  out += k.frontend ? valueName(k, it->second) : (k.quality ? valueName(k, it->second) : k.label + ": " + valueName(k, it->second));
 }
 return out.empty() ? "Current settings" : out;
}

int qualityRank(const Config& c, const std::vector<Knob>& knobs) {
 int rank = 0;
 for (auto& k : knobs) {
  if (!k.quality) continue;
  auto it = c.find(k.key);
  if (it != c.end()) rank += std::max(0, indexOf(k, it->second));
 }
 return rank;
}

int costRank(const Config& c, const std::vector<Knob>& knobs) {
 int cost = 0;
 for (auto& k : knobs) {
  if (!k.frontend) continue;
  auto it = c.find(k.key);
  if (it != c.end() && it->second == "on") ++cost;
 }
 return cost;
}

const char* modeName(int mode) {
 static const char* names[ModeCount] = {"Max performance", "Balanced", "Max quality", "Battery saver", "Custom"};
 return mode >= 0 && mode < ModeCount ? names[mode] : "Balanced";
}
const char* modeShort(int mode) {
 static const char* names[ModeCount] = {"Speed", "Balanced", "Quality", "Battery", "Custom"};
 return mode >= 0 && mode < ModeCount ? names[mode] : "Balanced";
}
const char* modeHint(int mode) {
 switch (mode) {
 case MaxPerformance: return "Most spare time per frame, so the game stays smooth in busy scenes.";
 case MaxQuality: return "The sharpest picture that still keeps full speed.";
 case BatterySaver: return "The least work per frame that keeps full speed: less heat, longer play.";
 case Custom: return "Your own rules: lowest picture level, rewind and the speed to keep.";
 default: return "The sharpest picture that keeps full speed with time to spare.";
 }
}

// ------------------------------------------------------------------ encoding
std::string encodeConfig(const Config& c) {
 std::string out;
 for (auto& [k, v] : c) {
  if (!out.empty()) out += ';';
  out += clean(k) + "=" + clean(v);
 }
 return out;
}
Config decodeConfig(const std::string& s) {
 Config c;
 for (auto& piece : splitOn(s, ';')) {
  auto eq = piece.find('=');
  if (eq == std::string::npos || eq == 0) continue;
  c[piece.substr(0, eq)] = piece.substr(eq + 1);
 }
 return c;
}
std::string encodeResult(const Result& r) {
 return "s=" + std::to_string(r.status) + "|f=" + std::to_string(r.frames) + "|sec=" + num(r.seconds) + "|fps=" + num(r.avgFps) + "|low=" + num(r.lowFps) +
        "|min=" + num(r.minFps) + "|spd=" + num(r.speed) + "|ms=" + num(r.frameMs, 3) + "|p99=" + num(r.p99FrameMs, 3) + "|ram=" + num(r.ramMb, 1) +
        "|hit=" + std::to_string(r.hitches) + "|worst=" + num(r.worstHitchMs, 1) + "|warm=" + std::to_string(r.warmupSpikes) + "|note=" + clean(r.note) +
        "|cfg=" + encodeConfig(r.config);
}
Result decodeResult(const std::string& s) {
 Result r;
 for (auto& piece : splitOn(s, '|')) {
  auto eq = piece.find('=');
  if (eq == std::string::npos) continue;
  std::string k = piece.substr(0, eq), v = piece.substr(eq + 1);
  if (k == "s") r.status = int(toNum(v, 0));
  else if (k == "f") r.frames = int(toNum(v, 0));
  else if (k == "sec") r.seconds = toNum(v, 0);
  else if (k == "fps") r.avgFps = toNum(v);
  else if (k == "low") r.lowFps = toNum(v);
  else if (k == "min") r.minFps = toNum(v);
  else if (k == "spd") r.speed = toNum(v);
  else if (k == "ms") r.frameMs = toNum(v);
  else if (k == "p99") r.p99FrameMs = toNum(v);
  else if (k == "ram") r.ramMb = toNum(v);
  else if (k == "hit") r.hitches = int(toNum(v, 0));
  else if (k == "worst") r.worstHitchMs = toNum(v, 0);
  else if (k == "warm") r.warmupSpikes = int(toNum(v, 0));
  else if (k == "note") r.note = v;
  else if (k == "cfg") r.config = decodeConfig(v);
 }
 return r;
}

// ------------------------------------------------------------------ choosing
bool stable(const Result& r, double targetFps, double minSpeed) {
 if (r.status != 1 || r.seconds <= 0) return false;
 // "100%" allows the small drift between the game's rate and the screen's (59.94 vs 60 Hz).
 double need = minSpeed >= 100 ? 98.5 : minSpeed;
 double perMinute = r.hitches * 60.0 / r.seconds;
 return r.speed >= need && r.lowFps >= targetFps * 0.9 && perMinute <= 6.0;
}

int choose(const std::vector<Result>& results, const std::vector<Knob>& knobs, double targetFps, int mode, const CustomPrefs& prefs, bool* keptUp) {
 if (keptUp) *keptUp = false;
 const Knob* quality = nullptr;
 for (auto& k : knobs) if (k.quality) quality = &k;
 double budget = 1000.0 / (targetFps > 1 ? targetFps : 60);
 auto allowed = [&](const Result& r) {
  if (mode != Custom) return true;
  if (quality) {
   auto it = r.config.find(quality->key);
   if (it != r.config.end() && indexOf(*quality, it->second) < prefs.minQuality) return false;
  }
  auto rw = r.config.find(rewindKey);
  if (!prefs.allowRewindOff && rw != r.config.end() && rw->second == "off") return false;
  return true;
 };
 double minSpeed = mode == Custom ? prefs.minSpeed : 100;
 std::vector<int> ok;
 for (size_t i = 0; i < results.size(); ++i) if (allowed(results[i]) && stable(results[i], targetFps, minSpeed)) ok.push_back(int(i));
 if (ok.empty()) {
  // Nothing keeps up: the fastest measured configuration (highest speed, then least work).
  int best = -1;
  for (size_t i = 0; i < results.size(); ++i) {
   const Result& r = results[i];
   if (r.status != 1 || !allowed(r)) continue;
   if (best < 0 || r.speed > results[size_t(best)].speed + 0.5 || (std::fabs(r.speed - results[size_t(best)].speed) <= 0.5 && r.frameMs < results[size_t(best)].frameMs)) best = int(i);
  }
  return best;
 }
 if (keptUp) *keptUp = true;
 auto q = [&](int i) { return qualityRank(results[size_t(i)].config, knobs); };
 auto cost = [&](int i) { return costRank(results[size_t(i)].config, knobs); };
 auto ms = [&](int i) { return results[size_t(i)].frameMs; };
 int best = ok.front();
 auto better = [&](int a, int b) -> bool { // is a better than b for this mode
  switch (mode) {
  case MaxPerformance:
   if (std::fabs(ms(a) - ms(b)) > 0.05 * budget) return ms(a) < ms(b);
   if (results[size_t(a)].lowFps != results[size_t(b)].lowFps) return results[size_t(a)].lowFps > results[size_t(b)].lowFps;
   return q(a) > q(b);
  case BatterySaver:
   if (q(a) != q(b)) return q(a) < q(b);
   if (cost(a) != cost(b)) return cost(a) < cost(b);
   return ms(a) < ms(b);
  case Balanced: {
   bool roomA = ms(a) <= 0.75 * budget, roomB = ms(b) <= 0.75 * budget;
   if (roomA != roomB) return roomA;
   if (q(a) != q(b)) return q(a) > q(b);
   if (cost(a) != cost(b)) return cost(a) > cost(b); // keep rewind on when it fits
   return ms(a) < ms(b);
  }
  default: // MaxQuality, Custom
   if (q(a) != q(b)) return q(a) > q(b);
   if (cost(a) != cost(b)) return cost(a) > cost(b);
   return ms(a) < ms(b);
  }
 };
 for (int i : ok) if (i != best && better(i, best)) best = i;
 return best;
}

std::vector<Config> planPasses(const Config& current, const std::vector<Knob>& knobs) {
 std::vector<Config> plan{current};
 auto add = [&](const Config& c) { if (std::find(plan.begin(), plan.end(), c) == plan.end()) plan.push_back(c); };
 for (auto& k : knobs) {
  for (auto& v : k.values) {
   Config c = current;
   c[k.key] = v;
   add(c);
  }
 }
 if (knobs.size() > 1) {
  Config light = current;
  for (auto& k : knobs) light[k.key] = k.values.front();
  add(light);
 }
 // Lightest picture first after the current one, so hopeless() can skip what cannot work.
 std::stable_sort(plan.begin() + 1, plan.end(), [&](const Config& a, const Config& b) {
  int qa = qualityRank(a, knobs), qb = qualityRank(b, knobs);
  return qa != qb ? qa < qb : costRank(a, knobs) < costRank(b, knobs);
 });
 return plan;
}

bool hopeless(const Config& candidate, const std::vector<Result>& done, const std::vector<Knob>& knobs) {
 for (auto& r : done) {
  if (!(r.status == 2 || (r.status == 1 && r.speed < 90))) continue;
  bool lighterOrEqual = true;
  for (auto& k : knobs) {
   auto a = r.config.find(k.key), b = candidate.find(k.key);
   if (a == r.config.end() || b == candidate.end()) { lighterOrEqual = lighterOrEqual && (a == r.config.end()) == (b == candidate.end()); continue; }
   if (k.quality || k.frontend) lighterOrEqual = lighterOrEqual && indexOf(k, a->second) <= indexOf(k, b->second);
   else lighterOrEqual = lighterOrEqual && a->second == b->second;
  }
  if (lighterOrEqual) return true;
 }
 return false;
}

// ------------------------------------------------------------------ measuring
void Meter::start(double now, double coreFps, double warmupSeconds, double measureSeconds) {
 *this = Meter();
 started = true;
 fps = coreFps > 1 ? coreFps : 60;
 warm = warmupSeconds;
 measure = measureSeconds;
 t0 = now;
}

void Meter::frame(double now, double emuMs) {
 if (!started || finished) return;
 if (last >= 0) {
  float gap = float((now - last) * 1000);
  if (measureStart < 0) warmGaps.push_back(gap);
  else { gaps.push_back(gap); if (emuMs >= 0) emu.push_back(float(emuMs)); }
 }
 last = now;
 if (winStart < 0) { winStart = now; winFrames = 0; }
 else if (++winFrames, now - winStart >= .5) { shownFps = winFrames / (now - winStart); liveSpeedPct = shownFps / fps * 100; winStart = now; winFrames = 0; }
 if (measureStart < 0) { if (now - t0 >= warm) measureStart = now; }
 else if (now - measureStart >= measure) finished = true;
}

double Meter::progress() const {
 if (!started) return 0;
 if (finished) return 1;
 double total = warm + measure;
 double t = measureStart < 0 ? (last >= 0 ? last - t0 : 0) : warm + (last - measureStart);
 return std::clamp(t / total, 0.0, 1.0);
}

Result Meter::result(double ramMb) const {
 Result r;
 r.ramMb = ramMb;
 if (gaps.size() < 30) { r.status = 2; r.note = "Too few frames to measure"; return r; }
 r.status = 1;
 r.frames = int(gaps.size());
 double total = 0;
 for (float g : gaps) total += g;
 r.seconds = total / 1000.0;
 std::vector<float> sorted = gaps;
 std::sort(sorted.begin(), sorted.end());
 double median = sorted[sorted.size() / 2];
 auto isHitch = [&](float g) { return g >= 3 * median && g >= median + 33; };
 std::vector<float> normal;
 for (float g : gaps) {
  if (isHitch(g)) { ++r.hitches; r.worstHitchMs = std::max(r.worstHitchMs, double(g)); }
  else normal.push_back(g);
 }
 for (float g : warmGaps) if (isHitch(g)) ++r.warmupSpikes;
 r.avgFps = r.frames / r.seconds;
 r.speed = r.avgFps / fps * 100;
 if (!normal.empty()) {
  std::sort(normal.begin(), normal.end(), std::greater<float>());
  size_t n = std::max<size_t>(1, normal.size() / 100);
  double slow = 0;
  for (size_t i = 0; i < n; ++i) slow += normal[i];
  r.lowFps = 1000.0 / (slow / double(n));
  r.minFps = 1000.0 / normal.front();
 }
 std::vector<float> e = emu;
 std::sort(e.begin(), e.end());
 double sum = 0;
 for (float v : e) sum += v;
 r.frameMs = e.empty() ? -1 : sum / e.size();
 r.p99FrameMs = e.empty() ? -1 : e[std::min(e.size() - 1, size_t(.99 * (e.size() - 1) + .5))];
 return r;
}

// ------------------------------------------------------------------ monitor
void Monitor::second(double speedPct, bool counted) {
 if (!counted) return;
 bool slow = speedPct < 95;
 window.push_back(slow);
 if (window.size() > 12) window.erase(window.begin());
 goodRun = slow ? 0 : goodRun + 1;
 if (!armed && goodRun >= 30) { armed = true; alarm = false; }
 if (armed && slowSeconds() >= 10) { alarm = true; armed = false; pending = true; }
}
bool Monitor::takeAlarm() { bool p = pending; pending = false; return p; }
int Monitor::slowSeconds() const { return int(std::count(window.begin(), window.end(), true)); }

// ------------------------------------------------------------------ device
Device thisDevice(const std::string& root) {
 Device d;
 std::string path = base(root) + "device.txt";
 for (auto& [k, v] : lines(readText(path))) {
  if (k == "id") d.id = v;
  if (k == "name") d.name = v;
 }
 bool hex = d.id.size() == 16 && std::all_of(d.id.begin(), d.id.end(), [](char c) { return std::isxdigit((unsigned char)c) && !std::isupper((unsigned char)c); });
 if (!hex) {
  std::random_device rd;
  std::mt19937_64 gen((uint64_t(rd()) << 32) ^ rd() ^ uint64_t(std::chrono::steady_clock::now().time_since_epoch().count()));
  char b[17];
  std::snprintf(b, sizeof b, "%016llx", (unsigned long long)gen());
  d.id = b;
#if defined(__SWITCH__)
  d.name = "Switch";
#elif defined(__ANDROID__)
  d.name = "Android";
#else
  const char* host = std::getenv("COMPUTERNAME");
  if (!host) host = std::getenv("HOSTNAME");
  d.name = host && *host ? host : "PC";
#endif
  writeText(path, "id=" + d.id + "\nname=" + clean(d.name) + "\n");
 }
 return d;
}

HardwareInfo deviceHardware(const std::string& root, bool probeGpu, const char* glRenderer, const char* glVersion) {
 HardwareInfo h = detectHardware(probeGpu, glRenderer, glVersion);
 std::string cache = base(root) + "hardware-gpu.txt";
 std::string known = readText(cache);
 while (!known.empty() && (known.back() == '\n' || known.back() == '\r')) known.pop_back();
 if (h.gpu != "unknown") { if (known != h.gpu) writeText(cache, h.gpu + "\n"); }
 else if (!known.empty()) h.gpu = known;
 return h;
}

// ------------------------------------------------------------------ profiles
std::string gameKeyFor(const std::string& game) {
 std::string name = fs::u8path(game).filename().u8string();
 return lower(std::string(platformInfo(detectPlatform(game)).slug) + "/" + name);
}
std::string profilePath(const std::string& root, const std::string& deviceId, const std::string& game) {
 return base(root) + "profiles/" + deviceId + "/" + gameKeyFor(game) + ".profile";
}

namespace {
Profile parseProfile(const std::string& text) {
 Profile p;
 auto kv = lines(text);
 if (text.compare(0, 22, "ai1-autotune-profile 1") != 0) return p;
 p.valid = true;
 for (auto& [k, v] : kv) {
  if (k == "device") p.device = v;
  else if (k == "deviceName") p.deviceName = v;
  else if (k == "deviceClass") p.deviceClass = v;
  else if (k == "hardware") p.hardware = v;
  else if (k == "fingerprint") p.fingerprint = v;
  else if (k == "app") p.app = v;
  else if (k == "core") p.core = v;
  else if (k == "game") p.game = v;
  else if (k == "mode") p.mode = std::clamp(int(toNum(v, Balanced)), 0, ModeCount - 1);
  else if (k == "when") p.when = (long long)toNum(v, 0);
  else if (k == "custom.minQuality") p.prefs.minQuality = std::max(0, int(toNum(v, 0)));
  else if (k == "custom.allowRewindOff") p.prefs.allowRewindOff = v == "1";
  else if (k == "custom.minSpeed") p.prefs.minSpeed = int(toNum(v, 100)) >= 100 ? 100 : 95;
  else if (k.compare(0, 4, "set.") == 0 && k.size() > 4) p.settings[k.substr(4)] = v;
  else if (k == "before") p.before = decodeResult(v);
  else if (k == "after") p.after = decodeResult(v);
  else if (k == "result") p.results.push_back(decodeResult(v));
 }
 return p;
}
std::string profileText(const Profile& p) {
 std::ostringstream o;
 o << "ai1-autotune-profile 1\n";
 o << "device=" << clean(p.device) << "\ndeviceName=" << clean(p.deviceName) << "\ndeviceClass=" << clean(p.deviceClass) << "\nhardware=" << clean(p.hardware)
   << "\nfingerprint=" << clean(p.fingerprint) << "\napp=" << clean(p.app) << "\ncore=" << clean(p.core) << "\ngame=" << clean(p.game) << "\nmode=" << p.mode
   << "\nwhen=" << p.when << "\ncustom.minQuality=" << p.prefs.minQuality << "\ncustom.allowRewindOff=" << (p.prefs.allowRewindOff ? 1 : 0)
   << "\ncustom.minSpeed=" << p.prefs.minSpeed << "\n";
 for (auto& [k, v] : p.settings) o << "set." << clean(k) << "=" << clean(v) << "\n";
 o << "before=" << encodeResult(p.before) << "\nafter=" << encodeResult(p.after) << "\n";
 for (auto& r : p.results) o << "result=" << encodeResult(r) << "\n";
 return o.str();
}
} // namespace

Profile loadProfile(const std::string& root, const std::string& game) {
 Profile p = parseProfile(readText(profilePath(root, thisDevice(root).id, game)));
 // Only this device's own file is read, but check what it says too.
 if (p.valid && p.device != thisDevice(root).id) p.valid = false;
 return p;
}

bool saveProfile(const std::string& root, const Profile& p) {
 std::string path = profilePath(root, p.device, p.game.empty() ? std::string() : p.game);
 if (p.game.empty()) return false;
 std::error_code ec;
 fs::create_directories(fs::u8path(path).parent_path(), ec);
 bool had = fs::exists(fs::u8path(path), ec);
 if (had && !copyText(path, path + ".bak")) return false; // keep the old one first
 if (!writeText(base(root) + "journal.txt", std::string(had ? "restore\t" : "remove\t") + path + "\n")) return false;
 bool ok = writeText(path, profileText(p));
 if (ok) { fs::remove(fs::u8path(base(root) + "journal.txt"), ec); fs::remove(fs::u8path(base(root) + "journal.txt.previous"), ec); }
 else recoverJournal(root);
 return ok;
}

bool resetProfile(const std::string& root, const std::string& game) {
 std::string path = profilePath(root, thisDevice(root).id, game);
 std::error_code ec;
 if (!fs::exists(fs::u8path(path), ec)) return false;
 if (!copyText(path, path + ".bak")) return false;
 if (ec) return false;
 fs::remove(fs::u8path(path), ec);
 fs::remove(fs::u8path(path + ".previous"), ec);
 return !ec;
}

bool recoverJournal(const std::string& root) {
 std::string journal = base(root) + "journal.txt";
 std::string text = readText(journal);
 std::error_code ec;
 if (text.empty()) return false;
 auto tab = text.find('\t');
 std::string action = text.substr(0, tab), path = tab == std::string::npos ? "" : text.substr(tab + 1);
 while (!path.empty() && (path.back() == '\n' || path.back() == '\r')) path.pop_back();
 // Only files inside this device's profiles folder are touched.
 bool inside = path.compare(0, (base(root) + "profiles/").size(), base(root) + "profiles/") == 0 && path.find("..") == std::string::npos;
 if (inside && action == "restore") copyText(path + ".bak", path);
 else if (inside && action == "remove") fs::remove(fs::u8path(path), ec);
 fs::remove(fs::u8path(journal), ec);
 fs::remove(fs::u8path(journal + ".previous"), ec);
 return inside;
}

std::vector<std::string> staleReasons(const Profile& p, const std::string& core, const std::string& fingerprint) {
 std::vector<std::string> out;
 if (!p.valid) return out;
 if (!core.empty() && p.core != core) out.push_back("Made with " + (p.core.empty() ? std::string("another emulator version") : p.core) + "; this is " + core);
 if (p.app != AI1EMU_VERSION) out.push_back("Made with AI1 Emu " + (p.app.empty() ? std::string("(unknown)") : p.app));
 if (!fingerprint.empty() && p.fingerprint != fingerprint) out.push_back("Made on different hardware");
 return out;
}

int otherDeviceProfiles(const std::string& root) {
 std::string own = thisDevice(root).id;
 int n = 0;
 std::error_code ec;
 fs::path dir = fs::u8path(base(root) + "profiles");
 if (!fs::is_directory(dir, ec)) return 0;
 for (fs::recursive_directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
  if (!it->is_regular_file(ec) || it->path().extension() != ".profile") continue;
  auto rel = fs::relative(it->path(), dir, ec).generic_u8string();
  if (rel.compare(0, own.size() + 1, own + "/") != 0) ++n;
 }
 return n;
}

int monitorSetting(const std::string& root) {
 for (auto& [k, v] : lines(readText(base(root) + "settings.txt"))) if (k == "monitor") return std::clamp(int(toNum(v, 1)), 0, 2);
 return 1;
}
void setMonitorSetting(const std::string& root, int value) { writeText(base(root) + "settings.txt", "monitor=" + std::to_string(std::clamp(value, 0, 2)) + "\n"); }

// ------------------------------------------------------------------ runs
std::string scratchDir(const std::string& root) { return base(root) + "scratch/"; }
std::string startStatePath(const std::string& root) { return scratchDir(root) + "start.state"; }

bool loadRun(const std::string& root, Run& run) {
 std::string text = readText(base(root) + "run.txt");
 if (text.compare(0, 18, "ai1-autotune-run 1") != 0) return false;
 run = Run();
 std::map<int, Config> plan;
 std::map<int, Result> results;
 for (auto& [k, v] : lines(text)) {
  if (k == "game") run.game = v;
  else if (k == "status") run.status = v;
  else if (k == "core") run.core = v;
  else if (k == "platform") run.platform = int(toNum(v, -1));
  else if (k == "next") run.next = std::max(0, int(toNum(v, 0)));
  else if (k == "inpass") run.inPass = v == "1";
  else if (k == "started") run.started = (long long)toNum(v, 0);
  else if (k == "fps") run.targetFps = toNum(v, 60);
  else if (k == "current") run.current = decodeConfig(v);
  else if (k.compare(0, 5, "plan.") == 0) { int i = int(toNum(k.substr(5), -1)); if (i >= 0 && i < 64) plan[i] = decodeConfig(v); }
  else if (k.compare(0, 7, "result.") == 0) { int i = int(toNum(k.substr(7), -1)); if (i >= 0 && i < 64) results[i] = decodeResult(v); }
 }
 for (auto& [i, c] : plan) { (void)i; run.plan.push_back(c); }
 run.results.resize(run.plan.size());
 for (auto& [i, r] : results) if (size_t(i) < run.results.size()) run.results[size_t(i)] = r;
 for (size_t i = 0; i < run.plan.size(); ++i) run.results[i].config = run.plan[i];
 return !run.game.empty() && !run.plan.empty();
}

bool saveRun(const std::string& root, const Run& run) {
 std::ostringstream o;
 o << "ai1-autotune-run 1\ngame=" << clean(run.game) << "\nstatus=" << clean(run.status) << "\ncore=" << clean(run.core) << "\nplatform=" << run.platform
   << "\nnext=" << run.next << "\ninpass=" << (run.inPass ? 1 : 0) << "\nstarted=" << run.started << "\nfps=" << num(run.targetFps, 4)
   << "\ncurrent=" << encodeConfig(run.current) << "\n";
 for (size_t i = 0; i < run.plan.size(); ++i) {
  char k[24];
  std::snprintf(k, sizeof k, "%02zu", i);
  o << "plan." << k << "=" << encodeConfig(run.plan[i]) << "\n";
  if (i < run.results.size() && run.results[i].status) o << "result." << k << "=" << encodeResult(run.results[i]) << "\n";
 }
 return writeText(base(root) + "run.txt", o.str());
}

void clearRun(const std::string& root) {
 std::error_code ec;
 fs::remove(fs::u8path(base(root) + "run.txt"), ec);
 fs::remove(fs::u8path(base(root) + "run.txt.previous"), ec);
 fs::remove_all(fs::u8path(scratchDir(root)), ec);
}

std::string prepareScratchSaves(const std::string& root, const std::string& copyFrom) {
 std::string dir = scratchDir(root) + "saves";
 std::error_code ec;
 fs::remove_all(fs::u8path(dir), ec);
 fs::create_directories(fs::u8path(dir), ec);
 if (copyFrom.empty() || !fs::is_directory(fs::u8path(copyFrom), ec)) return dir;
 // File by file (std::filesystem::copy is not reliable on every toolchain used here). The
 // originals are only read.
 fs::path from = fs::u8path(copyFrom);
 fs::recursive_directory_iterator it(from, fs::directory_options::skip_permission_denied, ec), end;
 for (int n = 0; !ec && it != end && n < 4000; it.increment(ec), ++n) {
  std::error_code e;
  fs::path rel = fs::relative(it->path(), from, e);
  if (e || rel.empty()) continue;
  fs::path target = fs::u8path(dir) / rel;
  if (it->is_directory(e)) { fs::create_directories(target, e); continue; }
  if (!it->is_regular_file(e)) continue;
  fs::create_directories(target.parent_path(), e);
  std::string data = readText(it->path().u8string());
  std::ofstream out(target, std::ios::binary | std::ios::trunc);
  out.write(data.data(), std::streamsize(data.size()));
 }
 return dir;
}

bool requestRelaunch(const std::string& root, const std::string& game, const std::string& mode) {
 return writeText(base(root) + "relaunch.txt", mode + "\t" + std::to_string((long long)std::time(nullptr)) + "\t" + game + "\n");
}

bool takeRelaunch(const std::string& root, const std::string& game, std::string& mode) {
 std::string path = base(root) + "relaunch.txt", text = readText(path);
 std::error_code ec;
 if (text.empty()) return false;
 fs::remove(fs::u8path(path), ec);
 fs::remove(fs::u8path(path + ".previous"), ec);
 while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) text.pop_back();
 auto a = text.find('\t'), b = a == std::string::npos ? a : text.find('\t', a + 1);
 if (b == std::string::npos) return false;
 std::string m = text.substr(0, a), g = text.substr(b + 1);
 long long when = (long long)toNum(text.substr(a + 1, b - a - 1), 0);
 if (g != game || std::llabs((long long)std::time(nullptr) - when) > 600) return false;
 if (m != "autotune" && m != "autotune-done" && m != "resume") return false;
 mode = m;
 return true;
}

Launch prepareLaunch(const std::string& root, const std::string& game, Platform p, const std::string& mode) {
 Launch l;
 if (recoverJournal(root)) l.notes.push_back("AutoTune put back this game's last settings after an interrupted change.");
 l.profile = loadProfile(root, game);
 auto applyProfile = [&] {
  if (!l.profile.valid) return;
  for (auto& [k, v] : l.profile.settings) if (allowedOverride(p, k, v)) l.overrides[k] = v;
 };
 bool haveRun = loadRun(root, l.run) && l.run.game == game;
 if (mode == "autotune" && haveRun && l.run.status == "running") {
  if (l.run.inPass && size_t(l.run.next) < l.run.results.size()) {
   // The last test of this configuration never finished: the game closed or crashed.
   Result& r = l.run.results[size_t(l.run.next)];
   r.status = 2;
   r.note = "The game closed during this test";
   ++l.run.next;
  }
  while (size_t(l.run.next) < l.run.plan.size() && hopeless(l.run.plan[size_t(l.run.next)], l.run.results, knobsFor(p))) {
   Result& r = l.run.results[size_t(l.run.next)];
   r.status = 3;
   r.note = "Skipped: a lighter setting was already too slow";
   ++l.run.next;
  }
  if (size_t(l.run.next) < l.run.plan.size()) {
   l.bench = true;
   l.pass = l.run.next;
   for (auto& [k, v] : l.run.plan[size_t(l.run.next)]) if (allowedOverride(p, k, v)) l.overrides[k] = v;
   l.run.inPass = true;
   saveRun(root, l.run);
   return l;
  }
  l.run.status = "done";
  l.run.inPass = false;
  saveRun(root, l.run);
  l.finishing = true;
  applyProfile();
  return l;
 }
 if (mode == "autotune-done" || mode == "autotune") {
  l.finishing = true;
  if (!haveRun) l.notes.push_back("The AutoTune results could not be found.");
  applyProfile();
  return l;
 }
 if (haveRun || loadRun(root, l.run)) {
  // A run that never came back (closed from the system menu, crashed): nothing was changed.
  if (l.run.status == "running" && l.run.game == game) l.notes.push_back("AutoTune was interrupted, so this game's settings were not changed.");
  clearRun(root);
  l.run = Run();
 }
 applyProfile();
 return l;
}
} // namespace autotune
