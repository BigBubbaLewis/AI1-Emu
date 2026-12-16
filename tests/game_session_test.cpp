// v0.5 in-game session: slots, quick save, overwrite confirmation, undo, rewind,
// fast forward, cheats, per-game settings, play history and the menu drawing.
#define SDL_MAIN_HANDLED
#include "game_session.h"
#include "app_data.h"
#include "ui_kit.h"
#include <SDL.h>
#include <cassert>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <iostream>
#include <map>
namespace fs = std::filesystem;
int main() {
 SDL_SetMainReady();
 SDL_setenv("SDL_VIDEODRIVER", "dummy", 1);
 assert(SDL_Init(SDL_INIT_VIDEO) == 0);
 std::string root = "build/session-" + std::to_string(std::chrono::high_resolution_clock::now().time_since_epoch().count()) + "/";
 fs::create_directories(root + "roms/gba");
 std::string game = root + "roms/gba/Legend of Zelda, The - The Minish Cap (USA).gba";
 std::string prefix = gameSavePrefix(root, game);
 fs::create_directories(fs::path(prefix).parent_path());
 auto surface = SDL_CreateRGBSurfaceWithFormat(0, 1280, 720, 32, SDL_PIXELFORMAT_ARGB8888);
 auto renderer = SDL_CreateSoftwareRenderer(surface);
 assert(renderer);

 // Pure helpers
 assert(ui::prettyTitle("Legend of Zelda, The - The Minish Cap (USA)") == "The Legend of Zelda - The Minish Cap");
 assert(ui::prettyTitle("Metroid Fusion (USA)") == "Metroid Fusion");
 assert(formatPlaytime(0) == "Not played yet" && formatPlaytime(3600 * 14 + 60 * 20) == "14 hrs 20 min" && formatPlaytime(59 * 60, true) == "59 min");
 {
  std::vector<Cheat> c = {{"Infinite money", "82025BC4 423F", true}, {"Walk through walls", "509197D3+0FA1B5E8", false}};
  assert(saveCheats(root + "cheats/test.cht", c));
  auto back = loadCheats(root + "cheats/test.cht");
  assert(back.size() == 2 && back[0].enabled && !back[1].enabled && back[1].code == "509197D3+0FA1B5E8" && back[0].description == "Infinite money");
 }

 {
  std::vector<unsigned char> state(4096, 1);
  int resets = 0, cheatCalls = 0;
  CoreHooks hooks;
  hooks.serializeSize = [&] { return state.size(); };
  hooks.serialize = [&](void* d, size_t n) { std::memcpy(d, state.data(), n); return true; };
  hooks.unserialize = [&](const void* d, size_t n) { if (n != state.size()) return false; std::memcpy(state.data(), d, n); return true; };
  hooks.reset = [&] { ++resets; };
  hooks.cheatReset = [&] {};
  hooks.cheatSet = [&](unsigned, bool, const char*) { ++cheatCalls; };
  int boostCalls = 0;
  bool boostOn = false;
  SessionOptions options;
  options.setBoost = [&](bool on) { ++boostCalls; boostOn = on; };
  GameSession s(renderer, root, game, Platform::GBA, prefix, "", hooks, options);
  assert(boostCalls == 0); // performance boost is off by default
  std::vector<Uint32> pixels(240 * 160, 0xFF336699u);
  s.captureFrame(pixels.data(), 240, 160, 240 * 4, 1);

  // Quick save with ZR writes slot 1 (the v0.4 ".state" file) and its picture.
  assert(s.update(pad::ZR, pad::ZR));
  assert(fs::exists(prefix + ".state") && fs::exists(prefix + ".state.bmp"));
  state.assign(state.size(), 2);
  assert(s.update(pad::ZL, pad::ZL) && state[0] == 1); // quick load

  // Menu: + and - together open it; the game does not advance while it is open.
  assert(s.update(pad::Plus | pad::Minus, pad::Plus | pad::Minus) && s.menuOpen() && s.framesThisLoop() == 0);
  s.update(0, pad::Down); s.update(0, pad::A);               // Save state page, slot 1 focused
  s.update(0, pad::A);                                        // slot 1 is used: asks first
  state.assign(state.size(), 3);
  s.update(0, pad::A);                                        // confirm replace
  s.drawMenu(nullptr);
  s.update(0, pad::B); s.update(0, pad::Down); s.update(0, pad::A); // Load state page
  state.assign(state.size(), 9);
  s.update(0, pad::Right); s.update(0, pad::A);               // load slot 1 -> closes the menu
  assert(!s.menuOpen() && state[0] == 3);
  s.update(pad::Plus | pad::Minus, pad::Plus | pad::Minus);   // reopen, undo the load with X
  s.update(0, pad::Down); s.update(0, pad::Down); s.update(0, pad::A); s.update(0, pad::X);
  assert(state[0] == 9);
  s.update(0, pad::B); s.update(0, pad::B);
  assert(!s.menuOpen());

  // Fast forward: hold R3 (default 2x).
  assert(s.update(pad::RStick, pad::RStick) && s.fastForward() && s.framesThisLoop() == 2 && s.audioScale() == 0.f);
  s.update(0, 0);
  assert(!s.fastForward() && s.framesThisLoop() == 1);

  // Rewind: snapshots every 4 frames; holding L3 steps back through them.
  for (int i = 0; i < 40; ++i) { state[0] = (unsigned char)(100 + i); s.afterFrame(); }
  assert(s.update(pad::LStick, pad::LStick) && s.rewinding() && state[0] < 140);
  unsigned char first = state[0];
  s.update(pad::LStick, 0);
  assert(state[0] < first);
  s.update(0, 0);
  assert(!s.rewinding());

  // Restart asks first, then resets.
  s.update(pad::Plus | pad::Minus, pad::Plus | pad::Minus);
  for (int i = 0; i < 12; ++i) s.update(0, pad::Down);       // Restart (after AutoTune, Screenshot and Shortcut)
  s.update(0, pad::A); s.update(0, pad::A);
  assert(resets == 1 && !s.menuOpen());

  // Per-game settings: Speed page, "This game", then change the speed.
  s.update(pad::Plus | pad::Minus, pad::Plus | pad::Minus);
  for (int i = 0; i < 5; ++i) s.update(0, pad::Down);
  s.update(0, pad::A); s.update(0, pad::Left);                 // apply to: This game
  s.update(0, pad::Down); s.update(0, pad::Right);              // 2x -> 3x
  s.update(0, pad::B); s.update(0, pad::B);                     // close: saves
  assert(hasGameOverrides(prefix) && loadGameplay(root, prefix).ffSpeed == 2 && loadSettings(root).gameplay.ffSpeed == 1);

  // Performance boost: Speed page, last row, switches the CPU clock right away.
  s.update(pad::Plus | pad::Minus, pad::Plus | pad::Minus);
  for (int i = 0; i < 5; ++i) s.update(0, pad::Down);
  s.update(0, pad::A);
  for (int i = 0; i < 6; ++i) s.update(0, pad::Down);
  s.update(0, pad::A);
  assert(boostOn && boostCalls == 1);
  s.update(0, pad::A);
  assert(!boostOn && boostCalls == 2);
  s.update(0, pad::B); s.update(0, pad::B);

  // Online lookup fails gracefully in a host preview; menu and save operations stay responsive.
  s.update(pad::Plus | pad::Minus,pad::Plus | pad::Minus);
  for(int i=0;i<6;++i)s.update(0,pad::Down); // Cheats
  s.update(0,pad::A);s.update(0,pad::Down);s.update(0,pad::Down);s.update(0,pad::A);
  for(int i=0;i<20;++i){s.update(0,0);SDL_Delay(1);}
  assert(s.menuOpen());s.drawMenu(nullptr);s.update(0,pad::B);s.update(0,pad::B);assert(!s.menuOpen());

  // Quit saves the automatic slot and records play time.
  s.update(pad::Plus | pad::Minus, pad::Plus | pad::Minus);
  s.update(0, pad::Up);
  s.drawMenu(nullptr);
  bool keepGoing = s.update(0, pad::A);                         // "Save and quit"
  assert(!keepGoing);
  s.finish(true);
  assert(fs::exists(slotStatePath(prefix, 0)) && slotTime(prefix, 0) > 0 && usedSlots(prefix) == 2);
  assert(loadHistory(root).count(game) == 1);
  (void)cheatCalls;
 }

 { // Button remapping: the stored layout, the bits the game sees, and the Controls page.
  GameplaySettings g;
  assert(!buttonsRemapped(g) && remapButtons(g, 0xFFFFull) == 0xFFFFull);
  assignButton(g, 0, 3); // the game's A comes from Y, so its Y takes the old A
  assert(g.buttons[0] == 3 && g.buttons[3] == 0 && buttonsRemapped(g));
  const uint64_t hidA = 1ull << 0, hidY = 1ull << 3, hidUp = 1ull << 13;
  assert(remapButtons(g, hidY | hidUp) == (hidA | hidUp)); // the D-pad passes through
  assert(remapButtons(g, hidA) == hidY);

  CoreHooks hooks;
  std::vector<unsigned char> state(64, 0);
  hooks.serializeSize = [&] { return state.size(); };
  hooks.serialize = [&](void* d, size_t n) { std::memcpy(d, state.data(), n); return true; };
  hooks.unserialize = [&](const void* d, size_t n) { std::memcpy(state.data(), d, n); return true; };
  hooks.reset = [] {};
  hooks.cheatReset = [] {};
  hooks.cheatSet = [](unsigned, bool, const char*) {};
  SessionOptions options; // GBA: A, B, L, R, Select, Start and the D-pad
  options.gameButtons = {{8, "A"}, {0, "B"}, {10, "L"}, {11, "R"}, {2, "Select"}, {3, "Start"}, {4, "Up"}, {5, "Down"}, {6, "Left"}, {7, "Right"}};
  const std::string prefix2 = root + "saves/gba/Remap Test";
  GameSession s(renderer, root, root + "roms/gba/Remap Test.gba", Platform::GBA, prefix2, "", hooks, options);
  assert(s.openMenuOn("controls"));
  s.update(0, pad::A);              // into the list: the first button is the game's A
  s.drawMenu(nullptr);
  s.update(0, pad::A);              // change it...
  s.drawMenu(nullptr);
  s.update(pad::Y, pad::Y);         // ...to Y
  assert(s.gameplay().buttons[0] == 3 && s.gameplay().buttons[3] == 0);
  s.update(0, pad::A);              // listen again, then cancel with the D-pad
  s.update(0, pad::Down);
  assert(s.gameplay().buttons[0] == 3);
  s.drawMenu(nullptr);
  s.update(pad::Plus | pad::Minus, pad::Plus | pad::Minus); // close: settings are saved
  assert(!s.menuOpen() && loadSettings(root).gameplay.buttons[0] == 3);
  // Back in the menu: four rows down from A (beside the D-pad) reaches "Settings apply to"
  s.update(pad::Plus | pad::Minus, pad::Plus | pad::Minus);
  assert(s.openMenuOn("controls"));
  s.update(0, pad::A);
  for (int i = 0; i < 4; ++i) s.update(0, pad::Down);
  s.update(0, pad::Right);          // "Reset"
  s.update(0, pad::A);
  assert(!buttonsRemapped(s.gameplay()));
  s.drawMenu(nullptr);
  s.update(pad::Plus | pad::Minus, pad::Plus | pad::Minus);
  assert(!buttonsRemapped(loadSettings(root).gameplay));
  s.finish(false);
 }

 { // Restore save: earlier saves of this game, newest first, before the import folder.
  const std::string prefix3 = gameSavePrefix(root, root + "roms/gba/Backup Test.gba");
  auto write = [](const std::string& path, const std::string& data, int ageSeconds) {
   fs::create_directories(fs::u8path(path).parent_path());
   { std::ofstream(fs::u8path(path), std::ios::binary) << data; }
   fs::last_write_time(fs::u8path(path), fs::file_time_type::clock::now() - std::chrono::seconds(ageSeconds));
  };
  write(prefix3 + ".sav", "save now", 10);
  write(prefix3 + ".backups/2026-12-01_100000.sav", "save from last week", 7 * 86400);
  write(prefix3 + ".backups/2026-12-15_090000.sav", "save now", 3600); // the same as now
  write(root + "saves/wifi-backups/2026-12-14_120000/gba_backup test.gba/save.sav", "replaced by wi-fi", 86400);
  std::string restored;
  CoreHooks hooks;
  std::vector<unsigned char> state(64, 0);
  hooks.serializeSize = [&] { return state.size(); };
  hooks.serialize = [&](void* d, size_t n) { std::memcpy(d, state.data(), n); return true; };
  hooks.unserialize = [&](const void* d, size_t n) { std::memcpy(state.data(), d, n); return true; };
  hooks.reset = [] {};
  hooks.cheatReset = [] {};
  hooks.cheatSet = [](unsigned, bool, const char*) {};
  hooks.importSave = [&](const std::string& file) { std::ifstream in(fs::u8path(file), std::ios::binary); restored.assign(std::istreambuf_iterator<char>(in), {}); };
  GameSession s(renderer, root, root + "roms/gba/Backup Test.gba", Platform::GBA, prefix3, "", hooks, SessionOptions{});
  assert(s.openMenuOn("restore save"));
  s.drawMenu(nullptr);
  s.update(0, pad::A);              // into the list: newest first, the copy that matches the save now
  s.update(0, pad::A);
  assert(restored.empty());          // the same as now: nothing to restore
  s.update(0, pad::Down);            // the save Wi-Fi sync replaced
  s.update(0, pad::A);
  s.drawMenu(nullptr);
  s.update(0, pad::A);              // "Restore" in the dialog
  assert(restored == "replaced by wi-fi");
  s.update(0, pad::Down);            // last week's copy
  s.update(0, pad::A);
  s.update(0, pad::A);
  assert(restored == "save from last week");
  s.update(pad::Plus | pad::Minus, pad::Plus | pad::Minus);
  s.finish(false);
 }

 { // AI1 AutoTune through the menu: start a run, one measured test, one cancelled, the results
   // back at the starting point, then use and reset. Tests never write saves or play time.
  std::string tgame = root + "roms/gba/Tune Test.gba";
  std::string tprefix = gameSavePrefix(root, tgame);
  fs::create_directories(fs::path(tprefix).parent_path());
  std::vector<unsigned char> state(1024, 7);
  CoreHooks hooks;
  hooks.serializeSize = [&] { return state.size(); };
  hooks.serialize = [&](void* d, size_t n) { std::memcpy(d, state.data(), n); return true; };
  hooks.unserialize = [&](const void* d, size_t n) { if (n != state.size()) return false; std::memcpy(state.data(), d, n); return true; };
  hooks.reset = [] {};
  auto options = [&](const std::string& mode) {
   SessionOptions o;
   o.autotune = true;
   o.launch = autotune::prepareLaunch(root, tgame, Platform::GBA, mode);
   o.coreId = "test core 1";
   o.coreFps = 60;
   o.warmupSeconds = 0.5;
   return o;
  };
  // Every file outside autotune/ with its size and time: tests must leave them all alone.
  auto snapshot = [&] {
   std::map<std::string, std::pair<uintmax_t, long long>> m;
   for (auto& e : fs::recursive_directory_iterator(root)) {
    std::string p = e.path().generic_string();
    if (!e.is_regular_file() || p.find("/autotune/") != std::string::npos) continue;
    m[p] = {e.file_size(), (long long)e.last_write_time().time_since_epoch().count()};
   }
   return m;
  };
  autotune::Run run;
  {
   GameSession s(renderer, root, tgame, Platform::GBA, tprefix, "", hooks, options("play"));
   s.update(pad::Plus | pad::Minus, pad::Plus | pad::Minus);
   for (int i = 0; i < 9; ++i) s.update(0, pad::Down);      // AutoTune
   s.update(0, pad::A);                                       // into the page (Mode)
   s.drawMenu(nullptr);
   s.update(0, pad::Down);                                    // Run AutoTune
   s.update(0, pad::A);                                       // asks first
   s.drawMenu(nullptr);
   state.assign(state.size(), 42);                            // the place every test starts from
   bool keepGoing = s.update(0, pad::A);                     // confirm: the game saves and quits
   assert(!keepGoing && s.relaunchMode() == "autotune");
   s.finish(true);                                            // the usual save and quit
   assert(fs::exists(autotune::startStatePath(root)) && autotune::loadRun(root, run));
   assert(run.plan.size() == 2 && run.plan[0].at(autotune::rewindKey) == "on" && run.core == "test core 1");
  }
  auto before = snapshot();
  {
   SessionOptions o = options("autotune");
   assert(o.launch.bench && o.launch.pass == 0);
   GameSession s(renderer, root, tgame, Platform::GBA, tprefix, "", hooks, o);
   state.assign(state.size(), 0);
   assert(s.benchmarking() && s.autotuneStart() && state[0] == 42); // back at the starting point
   bool going = true;
   Uint64 t0 = SDL_GetTicks64();
   for (int n = 0; going && SDL_GetTicks64() - t0 < 30000; ++n) {
    going = s.update(n % 2 ? pad::ZR : 0, n % 2 ? pad::ZR : 0); // quick save is ignored during tests
    if (!going) break;
    for (int f = 0; f < s.framesThisLoop(); ++f) s.afterFrame(1.0);
    s.drawOverlay();
    SDL_Delay(10);
   }
   assert(!going && s.relaunchMode() == "autotune");
   s.finish(true);
   assert(snapshot() == before && !fs::exists(tprefix + ".state"));
   assert(autotune::loadRun(root, run) && run.next == 1 && !run.inPass);
   assert(run.results[0].status == 1 && run.results[0].frames > 100 && run.results[0].speed > 0 && run.results[0].frameMs >= 1.0);
  }
  {
   SessionOptions o = options("autotune");
   assert(o.launch.bench && o.launch.pass == 1);
   GameSession s(renderer, root, tgame, Platform::GBA, tprefix, "", hooks, o);
   s.autotuneStart();
   for (int i = 0; i < 5; ++i) { s.update(0, 0); s.afterFrame(1.0); }
   bool going = s.update(pad::B, pad::B);                     // B stops the run
   if (going) going = s.update(0, 0);
   assert(!going && s.relaunchMode() == "autotune-done");
   s.finish(true);
   assert(snapshot() == before);
  }
  {
   SessionOptions o = options("autotune-done");
   assert(o.launch.finishing && !o.launch.bench);
   GameSession s(renderer, root, tgame, Platform::GBA, tprefix, "", hooks, o);
   state.assign(state.size(), 0);
   assert(s.autotuneStart() && state[0] == 42 && s.menuOpen()); // back where the player was
   assert(!autotune::loadRun(root, run) && !fs::exists(autotune::startStatePath(root))); // tidied away
   assert(!autotune::loadProfile(root, tgame).valid);        // nothing changed yet
   s.drawMenu(nullptr);
   s.update(0, pad::A);                                       // Use recommended settings
   auto p = autotune::loadProfile(root, tgame);
   assert(p.valid && p.settings.at(autotune::rewindKey) == "on" && p.core == "test core 1" && p.results.size() == 2);
   assert(p.results[1].status == 3);                          // the test that was stopped
   s.update(0, pad::Down);                                    // Reset
   s.update(0, pad::A);
   s.drawMenu(nullptr);
   s.update(0, pad::A);                                       // confirm
   assert(!autotune::loadProfile(root, tgame).valid);
   s.update(pad::Plus | pad::Minus, pad::Plus | pad::Minus);
   s.finish(false);
  }
 }
 SDL_DestroyRenderer(renderer);
 SDL_FreeSurface(surface);
 SDL_Quit();
 std::cout << "PASS: quick save/load, slot overwrite confirmation, load undo, fast forward, rewind, restart, per-game settings, auto save, play history, button remapping, restoring earlier saves and AutoTune (start, test without saving, stop, results, use, reset)\n";
 return 0;
}
