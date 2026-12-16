// SPDX-License-Identifier: MIT - AI1 Emu contributors, 2026.
// AI1 AutoTune: per-game, per-device emulator settings, chosen from real measurements.
//
// How a run works (in-game menu > AutoTune > Run AutoTune):
//  1. The game's place is kept as a starting point (autotune/scratch/start.state) and the game
//     closes normally (its own save is written as usual).
//  2. The runner starts again once per configuration ("autotune" launch). Each test loads the
//     starting point, plays with no input for a warm-up (shaders compile, caches fill; not
//     measured), then measures. Nothing is saved: battery saves, play time, save slots and
//     "last played" are left alone, and the emulator's save folder is a scratch copy.
//  3. The last launch ("autotune-done") returns to the starting point with the results shown.
//     Settings change only when the player chooses "Use recommended settings".
// Only core options listed in knobsFor() can be changed, only to listed values, and only when the
// running core itself declares that option and value. Clocks are never changed.
//
// Files (all under <data root>autotune/):
//   device.txt                          this device's AutoTune id and name (not the Wi-Fi secret)
//   hardware-gpu.txt                    last GPU name read here (fills the fingerprint at launch)
//   settings.txt                        the in-game monitor choice (Off / Suggest / Adjust)
//   profiles/<device id>/<console>/<game file>.profile   this device's profiles (+ .bak backup)
//   journal.txt                         present only while a profile is being replaced
//   run.txt, scratch/                   an AutoTune run in progress
//   relaunch.txt                        PC and Android: the library starts the game again with this mode
// Profiles from other devices arrive under profiles/<their id>/ by Wi-Fi sync; they are a backup
// and never applied here.
#pragma once
#include "hw_info.h"
#include "platform_library.h"
#include <map>
#include <string>
#include <vector>

namespace autotune {
using Config = std::map<std::string, std::string>;
constexpr const char* rewindKey = "ai1.rewind"; // AI1 Emu's own rewind snapshots (on / off)

struct Knob {
 std::string key, label;
 std::vector<std::string> values; // first = lightest (lowest picture level, or fastest)
 std::vector<std::string> names;  // shown to the player, same order
 bool quality = false;            // a higher value is a sharper picture (internal resolution)
 bool frontend = false;           // AI1 Emu's own setting (changes live) rather than the core's
};
// Every knob AutoTune may ever use for this console.
std::vector<Knob> knobsFor(Platform p);
// The knobs this running core really offers: core options it declared (key and values) and,
// when rewindOn, AI1 Emu's rewind (only tested when the player has rewind switched on).
std::vector<Knob> availableKnobs(Platform p, const std::map<std::string, std::vector<std::string>>& declared, bool rewindOn);
// True when key=value may be passed to this console's core (whitelist; used for files read from disk).
bool allowedOverride(Platform p, const std::string& key, const std::string& value);
std::string valueName(const Knob& k, const std::string& value);
// "960×720 · Rewind off" (only the knobs listed).
std::string describe(const Config& c, const std::vector<Knob>& knobs);
int qualityRank(const Config& c, const std::vector<Knob>& knobs);
int costRank(const Config& c, const std::vector<Knob>& knobs); // features that cost time (rewind on)

enum Mode { MaxPerformance = 0, Balanced, MaxQuality, BatterySaver, Custom, ModeCount };
const char* modeName(int mode);  // "Max performance" ...
const char* modeShort(int mode); // "Speed", "Balanced", ...
const char* modeHint(int mode);
struct CustomPrefs {
 int minQuality = 0;        // lowest picture level allowed (index into the quality knob's values)
 bool allowRewindOff = true;
 int minSpeed = 100;        // 100 or 95: the game speed that counts as "keeps up"
};

// One measured (or failed / skipped) configuration.
struct Result {
 Config config;
 int status = 0;         // 0 not run, 1 measured, 2 failed (closed, crashed or could not load), 3 skipped
 int frames = 0;         // frames in the measured window
 double seconds = 0;     // length of the measured window
 double avgFps = -1, lowFps = -1, minFps = -1; // frames shown per second; 1% low; slowest frame, hitches excluded
 double speed = -1;      // emulated frames / time / the game's own rate, in %
 double frameMs = -1, p99FrameMs = -1; // time inside the emulator per frame (mean, 99th percentile)
 double ramMb = -1;      // this process's memory at the end of the test
 int hitches = 0;        // one-off long frames in the measured window (>= 3x the usual frame and >= 33 ms longer)
 double worstHitchMs = 0;
 int warmupSpikes = 0;   // long frames during warm-up (first shader compiles; not part of the results)
 std::string note;
};
std::string encodeConfig(const Config& c);  // "key=value;key=value"
Config decodeConfig(const std::string& s);
std::string encodeResult(const Result& r);
Result decodeResult(const std::string& s);

// Keeps up: at least minSpeed % speed, 1% low no worse than 90% of the game's rate, at most
// 6 one-off hitches a minute. targetFps: the game's own frame rate.
bool stable(const Result& r, double targetFps, double minSpeed);
// The recommended result for this mode, or -1 when nothing usable was measured. When nothing
// keeps up, the fastest measured configuration is returned and keptUp is false.
int choose(const std::vector<Result>& results, const std::vector<Knob>& knobs, double targetFps, int mode, const CustomPrefs& prefs, bool* keptUp = nullptr);
// Configurations to test, in order: the one in use now, then every other value of each knob
// (lightest first), then everything at its lightest when there is more than one knob.
std::vector<Config> planPasses(const Config& current, const std::vector<Knob>& knobs);
// True when a measured lighter-or-equal configuration was already far too slow (< 90% speed) or
// failed: this one would be no better, so it is skipped.
bool hopeless(const Config& candidate, const std::vector<Result>& done, const std::vector<Knob>& knobs);

// Frame timing for one test: warm-up first (not counted), then the measured window.
class Meter {
public:
 void start(double now, double coreFps, double warmupSeconds, double measureSeconds);
 // Once per emulated frame: now (seconds), time inside the emulator for that frame.
 void frame(double now, double emuMs);
 bool running() const { return started; }
 bool warming() const { return started && measureStart < 0; }
 bool done() const { return finished; }
 double progress() const; // 0..1 over warm-up and measuring
 double liveFps() const { return shownFps; }
 double liveSpeed() const { return liveSpeedPct; }
 Result result(double ramMb) const;
private:
 bool started = false, finished = false;
 double fps = 60, warm = 3, measure = 10, t0 = 0, measureStart = -1, last = -1;
 std::vector<float> gaps, emu, warmGaps;
 double winStart = -1, shownFps = 0, liveSpeedPct = 0;
 int winFrames = 0;
};

// Speed watch while playing, with hysteresis: struggling after 10 slow seconds (< 95% speed)
// within the last 12; ready to speak again only after 30 good seconds in a row.
class Monitor {
public:
 // One second of play. counted: false while paused, fast-forwarding, rewinding or loading.
 void second(double speedPct, bool counted);
 bool struggling() const { return alarm; }
 // True once per alarm: the caller shows a suggestion or makes a live change.
 bool takeAlarm();
 int slowSeconds() const;
private:
 std::vector<bool> window; // last 12 counted seconds, true = slow
 int goodRun = 0;
 bool alarm = false, armed = true, pending = false;
};

// ------------------------------------------------------------------ device, profiles, runs
struct Device { std::string id, name; };
Device thisDevice(const std::string& root);
// Hardware read now, with the GPU name remembered from the last time it could be read here.
HardwareInfo deviceHardware(const std::string& root, bool probeGpu, const char* glRenderer = nullptr, const char* glVersion = nullptr);

struct Profile {
 bool valid = false;
 std::string device, deviceName, deviceClass, hardware, fingerprint, app, core, game;
 int mode = Balanced;
 CustomPrefs prefs;
 long long when = 0;
 Config settings;              // what is applied at launch
 Result before, after;         // the configuration in use when the run started, and the chosen one
 std::vector<Result> results;  // every test of the run that made this profile
};
std::string gameKeyFor(const std::string& game); // "<console slug>/<file name>", lower case
std::string profilePath(const std::string& root, const std::string& deviceId, const std::string& game);
Profile loadProfile(const std::string& root, const std::string& game); // this device's
// Writes it: the old file is copied to .bak and journal.txt names it until the new one is safely in place.
bool saveProfile(const std::string& root, const Profile& p);
bool resetProfile(const std::string& root, const std::string& game); // the profile goes to .bak
// Puts a profile back from .bak when the app stopped while replacing it. True when it did.
bool recoverJournal(const std::string& root);
// Why a profile no longer matches (empty: current). core: "<name> <version>".
std::vector<std::string> staleReasons(const Profile& p, const std::string& core, const std::string& fingerprint);
// Profiles other devices made (synced backups): how many are on this device.
int otherDeviceProfiles(const std::string& root);

int monitorSetting(const std::string& root); // 0 off, 1 suggest (default), 2 adjust safe settings live
void setMonitorSetting(const std::string& root, int value);

struct Run {
 std::string game, status = "running", core; // status: running, done, cancelled
 int platform = -1, next = 0;
 bool inPass = false;
 long long started = 0;
 double targetFps = 60;
 Config current;                // in use when the run started
 std::vector<Config> plan;
 std::vector<Result> results;   // same size as plan
};
std::string scratchDir(const std::string& root);      // <root>autotune/scratch/
std::string startStatePath(const std::string& root);
bool loadRun(const std::string& root, Run& run);
bool saveRun(const std::string& root, const Run& run);
void clearRun(const std::string& root); // run.txt and the scratch folder

// What a runner does at launch for this mode ("play", "resume", "autotune", "autotune-done").
struct Launch {
 bool bench = false;      // this launch is one test: saves are off
 bool finishing = false;  // back from a run: load the starting point and show the results
 int pass = -1;
 Config overrides;        // core options and frontend knobs to use (whitelisted)
 Run run;
 Profile profile;
 std::vector<std::string> notes; // messages for the player (an interrupted run...)
};
Launch prepareLaunch(const std::string& root, const std::string& game, Platform p, const std::string& mode);
// The runner wants to be started again (mode token). PC and Android: the library reads it after
// the runner closes. Switch: the runner chainloads itself instead.
bool requestRelaunch(const std::string& root, const std::string& game, const std::string& mode);
// Library side: the pending mode for this game (and removes it). False when none or out of date.
bool takeRelaunch(const std::string& root, const std::string& game, std::string& mode);
// Empties and returns the scratch save folder for a test; DS saves (<prefix>.files) are copied in.
std::string prepareScratchSaves(const std::string& root, const std::string& copyFrom);
} // namespace autotune
