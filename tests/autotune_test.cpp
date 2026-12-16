// SPDX-License-Identifier: MIT - AI1 Emu contributors, 2026.
// AI1 AutoTune host tests: knob whitelist, test plans, choosing per mode, frame timing,
// the in-game monitor's hysteresis, profiles (journal, staleness, other devices), runs,
// launches, relaunch requests and hardware text parsing. Uses a temporary data folder only.
#include "autotune.h"
#include "app_version.h"
#include "hw_info.h"
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace fs = std::filesystem;
using namespace autotune;

static std::string readAll(const std::string& p) {
 std::ifstream f(fs::u8path(p), std::ios::binary);
 return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}
static void put(const std::string& p, const std::string& text) {
 fs::create_directories(fs::u8path(p).parent_path());
 std::ofstream f(fs::u8path(p), std::ios::binary | std::ios::trunc);
 f << text;
}
static Result measured(const Config& c, double speed, double low, double ms, int hitches = 0, double seconds = 10) {
 Result r;
 r.config = c;
 r.status = 1;
 r.seconds = seconds;
 r.frames = int(seconds * 60);
 r.speed = speed;
 r.avgFps = speed * 0.6;
 r.lowFps = low;
 r.frameMs = ms;
 r.hitches = hitches;
 return r;
}
static const char* resKey = "mupen64plus-43screensize";
static Config res(const char* v) { return Config{{resKey, v}}; }

static std::vector<Knob> n64Knobs() {
 std::map<std::string, std::vector<std::string>> declared{{resKey, {"320x240", "640x480", "960x720", "1280x960", "1600x1200"}}};
 return availableKnobs(Platform::N64, declared, false);
}

static void testKnobs() {
 auto knobs = n64Knobs();
 assert(knobs.size() == 1 && knobs[0].key == resKey);
 assert(knobs[0].values.size() == 4); // 1600x1200 is declared by the core but is not on the list
 assert(knobs[0].quality && !knobs[0].frontend);
 // A core that does not declare the option offers nothing to tune.
 assert(availableKnobs(Platform::N64, {}, true).empty());
 assert(availableKnobs(Platform::PS1, {}, false).empty());
 // Only one listed value declared: nothing to choose between.
 assert(availableKnobs(Platform::PSP, {{"ppsspp_internal_resolution", {"480x272", "1440x816"}}}, false).empty());
 // Rewind is only tested when the player has it on.
 assert(availableKnobs(Platform::GBA, {}, false).empty());
 auto gba = availableKnobs(Platform::GBA, {}, true);
 assert(gba.size() == 1 && gba[0].key == rewindKey && gba[0].frontend);
 assert(availableKnobs(Platform::N64, {{resKey, {"320x240", "640x480"}}}, true).size() == 1); // no rewind on N64
 // The whitelist for values read from files.
 assert(allowedOverride(Platform::N64, resKey, "640x480"));
 assert(!allowedOverride(Platform::N64, resKey, "1600x1200"));
 assert(!allowedOverride(Platform::N64, "mupen64plus-cpucore", "dynamic_recompiler"));
 assert(!allowedOverride(Platform::N64, rewindKey, "off"));
 assert(allowedOverride(Platform::GBA, rewindKey, "off") && !allowedOverride(Platform::GBA, rewindKey, "maybe"));
 // 3DS (Azahar core): render scale 1x to 3x only (larger would not fit the frame buffer); other options never.
 assert(allowedOverride(Platform::N3DS, "citra_resolution_factor", "1") && allowedOverride(Platform::N3DS, "citra_resolution_factor", "3"));
 assert(!allowedOverride(Platform::N3DS, "citra_resolution_factor", "4") && !allowedOverride(Platform::N3DS, "citra_cpu_scale", "100"));
 assert(allowedOverride(Platform::DS, "melonds_threaded_renderer", "disabled"));
 assert(!allowedOverride(Platform::DS, "melonds_jit_enable", "enabled"));
 // Clock settings are never AutoTune knobs on any console.
 for (int p = 0; p < 40; ++p)
  for (auto& k : knobsFor(Platform(p))) assert(k.key.find("clock") == std::string::npos && k.key.find("overclock") == std::string::npos);
 assert(describe(res("960x720"), knobs).find("960") != std::string::npos);
 assert(describe({}, knobs) == "Current settings");
 assert(qualityRank(res("320x240"), knobs) == 0 && qualityRank(res("1280x960"), knobs) == 3);
 std::puts("knobs ok");
}

static void testEncoding() {
 Result r = measured(res("640x480"), 99.5, 58.2, 6.25, 2);
 r.note = "a|b\nc";
 r.warmupSpikes = 3;
 r.worstHitchMs = 120.5;
 r.ramMb = 512.3;
 Result back = decodeResult(encodeResult(r));
 assert(back.status == 1 && back.frames == r.frames && std::fabs(back.speed - 99.5) < 1e-6 && std::fabs(back.lowFps - 58.2) < 1e-6);
 assert(std::fabs(back.frameMs - 6.25) < 1e-6 && back.hitches == 2 && back.warmupSpikes == 3 && std::fabs(back.ramMb - 512.3) < 1e-6);
 assert(back.note == "a b c"); // separators never break the line
 assert(back.config == r.config);
 Config c{{"a", "1"}, {"b", "x y"}};
 assert(decodeConfig(encodeConfig(c)) == c);
 assert(decodeConfig("=bad;ok=1").size() == 1);
 // Unmeasured numbers stay "unknown" (-1), never zero or invented.
 Result empty = decodeResult(encodeResult(Result()));
 assert(empty.status == 0 && empty.avgFps < 0 && empty.speed < 0 && empty.frameMs < 0 && empty.ramMb < 0);
 std::puts("encoding ok");
}

static void testChoose() {
 auto knobs = n64Knobs();
 assert(stable(measured(res("640x480"), 99.0, 58, 5), 60, 100));
 assert(!stable(measured(res("640x480"), 97.0, 58, 5), 60, 100));
 assert(stable(measured(res("640x480"), 97.0, 58, 5), 60, 95));
 assert(!stable(measured(res("640x480"), 100, 50, 5), 60, 100));       // 1% low under 90% of 60
 assert(!stable(measured(res("640x480"), 100, 58, 5, 2, 10), 60, 100)); // 12 hitches a minute
 assert(stable(measured(res("640x480"), 100, 58, 5, 1, 10), 60, 100));  // 6 a minute
 Result failed;
 failed.status = 2;
 assert(!stable(failed, 60, 100));

 std::vector<Result> results{
  measured(res("640x480"), 100, 59, 6.0),
  measured(res("320x240"), 100, 59.5, 4.0),
  measured(res("960x720"), 100, 58, 11.0),  // within 75% of 16.7 ms
  measured(res("1280x960"), 99, 56, 15.0),  // keeps up with little to spare
 };
 bool kept = false;
 assert(choose(results, knobs, 60, Balanced, {}, &kept) == 2 && kept);
 assert(choose(results, knobs, 60, MaxQuality, {}) == 3);
 assert(choose(results, knobs, 60, MaxPerformance, {}) == 1);
 assert(choose(results, knobs, 60, BatterySaver, {}) == 1);
 CustomPrefs prefs;
 prefs.minQuality = 1;
 assert(choose(results, knobs, 60, Custom, prefs) == 3);
 // Max quality falls back to the sharpest that keeps up.
 results[3].speed = 80;
 assert(choose(results, knobs, 60, MaxQuality, {}) == 2);
 // Custom: only 1280x960 allowed and it is too slow, so the fastest allowed one is offered, not kept up.
 prefs.minQuality = 3;
 assert(choose(results, knobs, 60, Custom, prefs, &kept) == 3 && !kept);
 // Custom 95%: a little slower still counts.
 results[3].speed = 96;
 results[3].lowFps = 55;
 prefs.minSpeed = 95;
 assert(choose(results, knobs, 60, Custom, prefs, &kept) == 3 && kept);
 // Nothing keeps up: the fastest measured, and the caller is told.
 std::vector<Result> slow{measured(res("640x480"), 70, 40, 20), measured(res("320x240"), 85, 50, 17), failed};
 assert(choose(slow, knobs, 60, Balanced, {}, &kept) == 1 && !kept);
 // Nothing measured at all.
 assert(choose({failed}, knobs, 60, Balanced, {}, &kept) == -1 && !kept);
 // Rewind (cost): battery saver turns it off, balanced keeps it when it fits.
 std::vector<Knob> rewind = availableKnobs(Platform::SNES, {}, true);
 std::vector<Result> rw{measured({{rewindKey, "on"}}, 100, 59, 3.0), measured({{rewindKey, "off"}}, 100, 59, 2.0)};
 assert(choose(rw, rewind, 60, Balanced, {}) == 0);
 assert(choose(rw, rewind, 60, BatterySaver, {}) == 1);
 CustomPrefs keepRewind;
 keepRewind.allowRewindOff = false;
 rw[0].speed = 90;
 assert(choose(rw, rewind, 60, Custom, keepRewind, &kept) == 0 && !kept);
 std::puts("choose ok");
}

static void testPlan() {
 auto knobs = n64Knobs();
 auto plan = planPasses(res("640x480"), knobs);
 assert(plan.size() == 4);
 assert(plan[0] == res("640x480"));                       // what is in use now comes first
 assert(plan[1] == res("320x240") && plan[2] == res("960x720") && plan[3] == res("1280x960"));
 // Two knobs: each one alone, plus everything at its lightest.
 std::vector<Knob> two = knobs;
 two.push_back(availableKnobs(Platform::GBA, {}, true)[0]);
 Config cur{{resKey, "960x720"}, {rewindKey, "on"}};
 auto plan2 = planPasses(cur, two);
 assert(plan2[0] == cur);
 bool lightest = false;
 for (auto& c : plan2) if (c == Config{{resKey, "320x240"}, {rewindKey, "off"}}) lightest = true;
 assert(lightest && plan2.size() == 6);
 for (size_t i = 2; i < plan2.size(); ++i) assert(qualityRank(plan2[i - 1], two) <= qualityRank(plan2[i], two));
 // Skipping what cannot work.
 std::vector<Result> done{measured(res("640x480"), 80, 40, 20)};
 assert(hopeless(res("960x720"), done, knobs) && hopeless(res("640x480"), done, knobs));
 assert(!hopeless(res("320x240"), done, knobs));
 done[0].speed = 95; // slow but not far too slow
 assert(!hopeless(res("960x720"), done, knobs));
 Result crashed;
 crashed.status = 2;
 crashed.config = res("960x720");
 assert(hopeless(res("1280x960"), {crashed}, knobs) && !hopeless(res("640x480"), {crashed}, knobs));
 std::puts("plan ok");
}

static void testMeter() {
 Meter m;
 m.start(0, 60, 1, 2);
 assert(m.running() && m.warming() && !m.done());
 double t = 0;
 int n = 0;
 while (!m.done() && n < 1000) {
  double gap = 1.0 / 60;
  if (n == 20) gap = 0.2;   // a first shader compile during warm-up
  if (n == 120) gap = 0.1;  // one hitch while measuring
  t += gap;
  m.frame(t, 5.0);
  ++n;
 }
 assert(m.done() && !m.warming());
 assert(std::fabs(m.progress() - 1) < 1e-9);
 Result r = m.result(123);
 assert(r.status == 1 && r.ramMb == 123);
 assert(r.hitches == 1 && r.worstHitchMs > 95 && r.worstHitchMs < 105);
 assert(r.warmupSpikes == 1);
 assert(std::fabs(r.frameMs - 5.0) < 1e-6 && std::fabs(r.p99FrameMs - 5.0) < 1e-6);
 assert(r.seconds > 1.9 && r.seconds < 2.2);
 assert(r.speed > 90 && r.speed < 100);       // the hitch cost a little speed
 assert(r.lowFps > 59 && r.lowFps < 61);      // the hitch is not part of the 1% low
 assert(r.minFps > 59 && r.minFps < 61);
 // Too few frames: a failed test, not numbers.
 Meter few;
 few.start(0, 60, 0, 0.1);
 for (int i = 1; i <= 10; ++i) few.frame(i / 60.0, 5);
 Result f = few.result(-1);
 assert(f.status == 2 && f.avgFps < 0 && f.speed < 0);
 // No emulator timing given (-1): frame time stays unknown.
 Meter blind;
 blind.start(0, 60, 0, 1);
 for (int i = 1; i <= 80; ++i) blind.frame(i / 60.0, -1);
 assert(blind.result(-1).frameMs < 0);
 // Live numbers update during the test.
 assert(blind.liveFps() > 55 && blind.liveFps() < 65);
 std::puts("meter ok");
}

static void testMonitor() {
 Monitor m;
 for (int i = 0; i < 9; ++i) m.second(80, true);
 assert(!m.struggling() && !m.takeAlarm());
 for (int i = 0; i < 5; ++i) m.second(80, false); // paused / fast-forward: not counted
 assert(!m.struggling());
 m.second(80, true);
 assert(m.struggling() && m.takeAlarm() && !m.takeAlarm()); // once per alarm
 for (int i = 0; i < 20; ++i) m.second(80, true);
 assert(!m.takeAlarm()); // still slow: no repeat
 for (int i = 0; i < 29; ++i) m.second(100, true);
 for (int i = 0; i < 12; ++i) m.second(80, true);
 assert(!m.takeAlarm()); // 29 good seconds are not enough to speak again
 for (int i = 0; i < 30; ++i) m.second(100, true);
 assert(!m.struggling());
 for (int i = 0; i < 10; ++i) m.second(80, true);
 assert(m.takeAlarm());
 // Short dips never trigger it.
 Monitor dips;
 for (int i = 0; i < 100; ++i) dips.second(i % 3 == 0 ? 80 : 100, true);
 assert(!dips.takeAlarm() && dips.slowSeconds() <= 4);
 std::puts("monitor ok");
}

static std::string makeRoot() {
 auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
 fs::path dir = fs::temp_directory_path() / ("ai1-autotune-test-" + std::to_string(stamp));
 fs::create_directories(dir);
 return dir.generic_u8string() + "/";
}

static void testProfiles(const std::string& root) {
 Device d = thisDevice(root);
 assert(d.id.size() == 16 && d.id.find_first_not_of("0123456789abcdef") == std::string::npos);
 assert(thisDevice(root).id == d.id); // stays the same
 std::string game = root + "roms/n64/Some Game.z64";
 assert(gameKeyFor(game) == "n64/some game.z64");
 assert(!loadProfile(root, game).valid);

 Profile p;
 p.device = d.id;
 p.deviceName = d.name;
 p.game = game;
 p.app = AI1EMU_VERSION;
 p.core = "Mupen64Plus-Next 2.6";
 p.fingerprint = "fp1";
 p.mode = MaxQuality;
 p.settings = res("960x720");
 p.settings["mupen64plus-cpucore"] = "pure_interpreter"; // not on the list: never applied
 p.before = measured(res("640x480"), 100, 59, 6);
 p.after = measured(res("960x720"), 100, 58, 11);
 p.results = {p.before, p.after};
 assert(saveProfile(root, p));
 assert(!fs::exists(root + "autotune/journal.txt"));
 Profile back = loadProfile(root, game);
 assert(back.valid && back.mode == MaxQuality && back.settings.at(resKey) == "960x720" && back.results.size() == 2);
 assert(std::fabs(back.after.frameMs - 11) < 1e-6);
 assert(staleReasons(back, "Mupen64Plus-Next 2.6", "fp1").empty());
 assert(staleReasons(back, "Mupen64Plus-Next 2.7", "fp1").size() == 1);
 assert(staleReasons(back, "Mupen64Plus-Next 2.6", "fp2").size() == 1);
 Profile old = back;
 old.app = "0.0.1";
 assert(staleReasons(old, "Mupen64Plus-Next 2.6", "fp1").size() == 1);

 // A launch applies only whitelisted settings.
 Launch l = prepareLaunch(root, game, Platform::N64, "play");
 assert(!l.bench && !l.finishing && l.overrides.size() == 1 && l.overrides.at(resKey) == "960x720");

 // Replacing it keeps the old one as .bak.
 p.settings = res("1280x960");
 assert(saveProfile(root, p));
 std::string path = profilePath(root, d.id, game);
 assert(fs::exists(path + ".bak") && readAll(path + ".bak").find("960x720") != std::string::npos);

 // The app stopped half way through writing: the journal puts the last profile back.
 put(path, "garbage");
 put(root + "autotune/journal.txt", "restore\t" + path + "\n");
 Launch healed = prepareLaunch(root, game, Platform::N64, "play");
 assert(!healed.notes.empty());
 assert(readAll(path).find("960x720") != std::string::npos);
 assert(!fs::exists(root + "autotune/journal.txt"));
 // A journal pointing outside the profiles folder is ignored.
 put(root + "keep.txt", "mine");
 put(root + "autotune/journal.txt", "remove\t" + root + "keep.txt\n");
 assert(!recoverJournal(root) && readAll(root + "keep.txt") == "mine");

 // Another device's profile (arrived by Wi-Fi sync) is counted but never applied here.
 Profile other = p;
 other.device = "0123456789abcdef";
 other.settings = res("320x240");
 assert(saveProfile(root, other));
 assert(otherDeviceProfiles(root) == 1);
 assert(loadProfile(root, game).settings.at(resKey) == "960x720");
 // Even a file in this device's folder that names another device is not used.
 put(path, readAll(profilePath(root, other.device, game)));
 assert(!loadProfile(root, game).valid);

 assert(saveProfile(root, p));
 assert(resetProfile(root, game) && !loadProfile(root, game).valid && fs::exists(path + ".bak"));
 assert(!resetProfile(root, game));

 assert(monitorSetting(root) == 1);
 setMonitorSetting(root, 2);
 assert(monitorSetting(root) == 2);
 setMonitorSetting(root, 9);
 assert(monitorSetting(root) == 2);
 setMonitorSetting(root, 0);
 assert(monitorSetting(root) == 0);
 std::puts("profiles ok");
}

static void testRuns(const std::string& root) {
 std::string game = root + "roms/n64/Run Game.z64";
 auto knobs = knobsFor(Platform::N64);
 Run run;
 run.game = game;
 run.platform = int(Platform::N64);
 run.core = "Mupen64Plus-Next 2.6";
 run.targetFps = 59.94;
 run.current = res("640x480");
 run.plan = planPasses(run.current, knobs);
 run.results.resize(run.plan.size());
 assert(saveRun(root, run));
 Run back;
 assert(loadRun(root, back) && back.game == game && back.plan == run.plan && back.results.size() == run.plan.size());
 assert(std::fabs(back.targetFps - 59.94) < 1e-6 && back.results[2].config == run.plan[2]);

 // First test.
 Launch a = prepareLaunch(root, game, Platform::N64, "autotune");
 assert(a.bench && a.pass == 0 && a.overrides.at(resKey) == "640x480");
 loadRun(root, back);
 assert(back.inPass);
 // The game closed during that test: it is marked failed and the next test starts.
 Launch b = prepareLaunch(root, game, Platform::N64, "autotune");
 assert(b.bench && b.pass == 1 && b.overrides.at(resKey) == "320x240");
 assert(b.run.results[0].status == 2 && !b.run.results[0].note.empty());
 // 320x240 measured far too slow: every sharper setting is skipped and the run ends.
 b.run.results[1] = measured(res("320x240"), 60, 30, 25);
 b.run.inPass = false;
 b.run.next = 2;
 saveRun(root, b.run);
 Launch c = prepareLaunch(root, game, Platform::N64, "autotune");
 assert(!c.bench && c.finishing && c.run.status == "done");
 assert(c.run.results[2].status == 3 && c.run.results[3].status == 3);
 // The results launch.
 Launch done = prepareLaunch(root, game, Platform::N64, "autotune-done");
 assert(done.finishing && !done.bench && done.run.status == "done");
 // A normal launch tidies a finished run away.
 Launch play = prepareLaunch(root, game, Platform::N64, "play");
 assert(!play.bench && play.notes.empty() && !loadRun(root, back));

 // A run that never came back: the player is told nothing changed.
 run.status = "running";
 saveRun(root, run);
 put(scratchDir(root) + "start.state", "state");
 Launch interrupted = prepareLaunch(root, game, Platform::N64, "resume");
 assert(!interrupted.bench && interrupted.notes.size() == 1 && !loadRun(root, back));
 assert(!fs::exists(startStatePath(root)));
 // "autotune" for another game never benchmarks.
 saveRun(root, run);
 Launch wrong = prepareLaunch(root, root + "roms/n64/Other.z64", Platform::N64, "autotune");
 assert(!wrong.bench && wrong.finishing && !wrong.notes.empty());
 clearRun(root);

 // Relaunch requests (PC and Android).
 std::string mode;
 assert(!takeRelaunch(root, game, mode));
 assert(requestRelaunch(root, game, "autotune") && takeRelaunch(root, game, mode) && mode == "autotune");
 assert(!takeRelaunch(root, game, mode)); // taken once
 requestRelaunch(root, game, "autotune-done");
 assert(!takeRelaunch(root, root + "roms/n64/Other.z64", mode)); // another game: dropped
 assert(!takeRelaunch(root, game, mode));
 requestRelaunch(root, game, "format-sd");
 assert(!takeRelaunch(root, game, mode)); // only AutoTune's own modes
 put(root + "autotune/relaunch.txt", "autotune\t1000\t" + game + "\n");
 assert(!takeRelaunch(root, game, mode)); // too old

 // Test saves: an empty scratch folder, with DS saves copied in (the originals untouched).
 put(root + "saves/nds/Game.files/game.sav", "real save");
 put(scratchDir(root) + "saves/leftover.sav", "old");
 std::string dir = prepareScratchSaves(root, root + "saves/nds/Game.files");
 assert(readAll(dir + "/game.sav") == "real save" && !fs::exists(dir + "/leftover.sav"));
 put(dir + "/game.sav", "changed during a test");
 assert(readAll(root + "saves/nds/Game.files/game.sav") == "real save");
 assert(fs::is_directory(prepareScratchSaves(root, "")) && !fs::exists(dir + "/game.sav"));
 std::puts("runs ok");
}

static void testHardware() {
 std::string meminfo = "MemTotal:       16303216 kB\nMemFree:         1234567 kB\nMemAvailable:    8000000 kB\n";
 assert(hwparse::meminfoKb(meminfo, "MemTotal") == 16303216 && hwparse::meminfoKb(meminfo, "MemAvailable") == 8000000);
 assert(hwparse::meminfoKb(meminfo, "SwapTotal") == -1 && hwparse::meminfoKb("", "MemTotal") == -1);
 assert(hwparse::cpuinfoModel("processor\t: 0\nmodel name\t: AMD Ryzen 5   5600X 6-Core Processor  \n") == "AMD Ryzen 5 5600X 6-Core Processor");
 assert(hwparse::cpuinfoModel("processor : 0\nHardware : Qualcomm Technologies, Inc SM6115\n") == "Qualcomm Technologies, Inc SM6115");
 assert(hwparse::cpuinfoModel("processor : 0\nBogoMIPS : 38.40\n").empty());
 assert(hwparse::osReleaseName("NAME=\"Ubuntu\"\nPRETTY_NAME=\"Ubuntu 24.04.1 LTS\"\n") == "Ubuntu 24.04.1 LTS");
 assert(hwparse::osReleaseName("ID=arch\n").empty());
 assert(hwparse::tidy("  Intel(R)  Core(TM)\ti7 ") == "Intel(R) Core(TM) i7");
 HardwareInfo a, b;
 a.deviceClass = b.deviceClass = "windows-x86_64";
 a.cpu = b.cpu = "CPU";
 a.cpuThreads = b.cpuThreads = 12;
 a.gpu = b.gpu = "GPU";
 a.totalRamMb = 16300;
 b.totalRamMb = 16200; // a little memory reserved by a driver: same machine
 assert(a.fingerprint() == b.fingerprint());
 b.totalRamMb = 32600;
 assert(a.fingerprint() != b.fingerprint());
 // Nothing readable stays "unknown": never guessed.
 HardwareInfo none;
 for (auto& [label, value] : none.lines()) assert(!value.empty());
 assert(none.fingerprint().find("unknown") != std::string::npos);
 // The real detector runs on this machine (no GPU probe window in tests) and fills what it can.
 HardwareInfo here = detectHardware(false);
 assert(here.deviceClass != "" && here.cpu != "" && here.gpu != "");
 std::printf("hardware ok (%s)\n", here.deviceClass.c_str());
}

int main() {
 testKnobs();
 testEncoding();
 testChoose();
 testPlan();
 testMeter();
 testMonitor();
 std::string root = makeRoot();
 testProfiles(root);
 testRuns(root);
 testHardware();
 std::error_code ec;
 fs::remove_all(fs::u8path(root), ec);
 std::puts("All AutoTune tests passed.");
 return 0;
}
