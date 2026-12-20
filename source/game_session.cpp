// SPDX-License-Identifier: MIT - AI1 Emu contributors, 2026.
#include "game_session.h"
#include "safe_file.h"
#include "keyboard.h"
#include "app_version.h"
#include "hw_info.h"
#include "ui_sound.h"
#include "game_shortcut.h"
#include "achievements.h"
#include "third_party/stb_image.h"
#include <cctype>
#include <zlib.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <iterator>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#ifdef __ANDROID__
#include "android_glue.h"
#include "touch_pad.h"
#endif
static const int lookCount = 5; // Sharp, Smooth, LCD, CRT, Crisp
namespace fs = std::filesystem;
using ui::Icon;

namespace {
// Width Painter::button gives a hint, after any keyboard translation of its label.
int buttonWidth(ui::Painter& p, const std::string& padLabel) {
 const std::string label = ui::keyLabel(padLabel);
 return label.size() > 1 ? std::max(30, p.measure(label, 14, ui::Heavy) + 16) : 30;
}
enum Item { Resume, SaveState, LoadState, ImportSave, Rewind, Speed, Cheats, Display, Controls, AutoTune, Screenshot, Shortcut, Restart, Quit, ItemCount };
const char* itemName(int i) {
 static const char* names[ItemCount] = {"Resume", "Save state", "Load state", "Restore save", "Rewind", "Speed", "Cheats", "Display", "Controls", "AutoTune", "Screenshot", "Shortcut", "Restart", "Save and quit"};
 return names[i];
}
Icon itemIcon(int i) {
 static const Icon icons[ItemCount] = {Icon::Play, Icon::Save, Icon::Load, Icon::Folder, Icon::Rewind, Icon::FastForward, Icon::Cheat, Icon::Display, Icon::Pad, Icon::Settings, Icon::Camera, Icon::Home, Icon::Restart, Icon::Power};
 return icons[i];
}
enum Dialog { NoDialog, OverwriteSlot, DeleteSlot, RestartGame, DeleteCheat, ImportSaveFile, RunAutoTune, ResetTuning, RestartTuned };
// AutoTune page rows of the main view, in order; some appear only sometimes (tuneRowKind).
enum TuneRow { TuneMode, TuneCustom, TuneRun, TuneUse, TuneReset, TuneMonitor, TuneDevice, TuneRowEnd };
// Rows of the Custom rules view.
enum CustomRow { CustomQuality, CustomRewind, CustomSpeed, CustomRowEnd };
std::string fixed1(double v) { char b[32]; std::snprintf(b, sizeof b, "%.1f", v); return b; }
std::string fixed2(double v) { char b[32]; std::snprintf(b, sizeof b, "%.2f", v); return b; }
std::string shortTitle(const std::string& path) { return ui::prettyTitle(fs::path(path).stem().string()); }
std::vector<char> readFile(const std::string& p) {
 std::ifstream f(p, std::ios::binary | std::ios::ate);
 if (!f) f.open(p+".previous", std::ios::binary | std::ios::ate);
 if (!f) return {};
 auto n = f.tellg();
 if (n <= 0 || n > 256LL * 1024 * 1024) return {};
 std::vector<char> out(static_cast<size_t>(n));
 f.seekg(0);
 f.read(out.data(), out.size());
 return f ? out : std::vector<char>{};
}
bool writeFile(const std::string& p, const void* d, size_t n) { return safeWriteFile(p,d,n); }
std::string readFileText(const std::string& p) { std::ifstream f(fs::u8path(p), std::ios::binary); return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()}; }
std::string slotName(int slot) { return slot == 0 ? "Auto save" : "Slot " + std::to_string(slot); }
std::string clockText(long long stamp) {
 if (stamp <= 0) return "";
 std::time_t t = std::time_t(stamp);
 char b[32];
 std::strftime(b, sizeof b, "%I:%M %p", std::localtime(&t));
 std::string s = b;
 if (s[0] == '0') s.erase(0, 1);
 return formatWhen(stamp, std::time(nullptr)) + " " + s;
}
} // namespace

GameSession::GameSession(SDL_Renderer* renderer, std::string rootDir, std::string gamePath, Platform p, std::string savePrefix,
                         std::string coverPath, CoreHooks h, SessionOptions o)
 : r(renderer), root(std::move(rootDir)), game(std::move(gamePath)), prefix(std::move(savePrefix)), coverFile(std::move(coverPath)),
   platform(p), hooks(std::move(h)), opt(std::move(o)) {
 paint = std::make_unique<ui::Painter>(r);
 app = loadSettings(root);
 paint->setTheme(resolveTheme(app));
 paint->family = app.font;
 paint->corners = app.corners;
 perGame = hasGameOverrides(prefix);
 settings = loadGameplay(root, prefix);
 if (settings.boost && opt.setBoost) opt.setBoost(true);
 title = shortTitle(game);
 cheatFile = cheatPath(root, game);
 cheats = loadCheats(cheatFile);
 if (!cheats.empty()) applyCheats();
 if (!opt.launch.bench) awards::note(root, "play"); // achievements: days played (achievements.h)
 if (app.music && app.musicInGame && !opt.launch.bench) setGameMusic(true); // Music tab > Music in games
 started = (long long)std::time(nullptr);
 lastTick = SDL_GetTicks64();
 if (!app.tipShown && !opt.launch.bench) {
  tipUntil = lastTick + 7000;
  app.tipShown = true;
  ::saveSettings(root, app);
 }
 // AI1 AutoTune: this device's profile for the game was applied by the runner (core options);
 // rewind is AI1 Emu's own, so it is applied here, for this session only (never saved as the
 // player's setting).
 userRewind = settings.rewind;
 auto rw = opt.launch.overrides.find(autotune::rewindKey);
 if (rw != opt.launch.overrides.end() && opt.rewind) { settings.rewind = rw->second == "on"; rewindOverridden = settings.rewind != userRewind; }
 knobs = autotune::availableKnobs(platform, opt.declared, opt.rewind && userRewind);
 monitorMode = autotune::monitorSetting(root);
 tuneFps = opt.coreFps > 1 ? opt.coreFps : 60;
 const auto& profile = opt.launch.profile;
 if (profile.valid) { tuneMode = profile.mode; prefs = profile.prefs; tuneResults = profile.results; tuneBefore = profile.before.config; }
 for (auto& note : opt.launch.notes) toast(note, Icon::Info);
 monStart = lastTick;
}

GameSession::~GameSession() {
 if (gameMusic) uisound::stopInGame();
 if (cover.t) SDL_DestroyTexture(cover.t);
 for (auto& s : slotPics) if (s.t) SDL_DestroyTexture(s.t);
}

// ------------------------------------------------------------------ input
bool GameSession::update(uint32_t held, uint32_t down, bool cornerTap) {
 pollCheats();
#ifdef __ANDROID__
 if (pickingFile) { // Import save: the system file picker has answered
  std::string picked = android::pickedFile();
  if (picked == "-") pickingFile = false;
  else if (!picked.empty()) { pickingFile = false; importPath = picked; importName = "the file you chose"; confirm = ImportSaveFile; }
 }
#endif
 Uint64 now = SDL_GetTicks64();
 if (!open) playMs += std::min<Uint64>(now - lastTick, 250);
 lastTick = now;
 const uint32_t chord = pad::Plus | pad::Minus;
 if (opt.launch.bench) {
  // An AutoTune test: the game plays by itself; B, + and - or a corner tap stop the run.
  if (!benchDone && ((down & (pad::B | pad::Menu)) || ((held & chord) == chord && (down & chord)) || cornerTap)) cancelBench();
  return !quitRequested;
 }
 // Speed watch (AutoTune monitor): one reading per second of real play.
 if (open || ffActive || rewindActive || playMs < 5000) { monStart = now; monFrames = 0; }
 else if (now - monStart >= 1000) {
  bool counted = now - monStart < 1500; // a long gap (loading, a hitch in the app) is not a reading
  monitor.second(monFrames * 1000.0 / double(now - monStart) / tuneFps * 100, counted);
  monStart = now;
  monFrames = 0;
  if (monitor.takeAlarm()) onStruggle();
 }
 if (((held & chord) == chord && (down & chord)) || (down & pad::Menu) || cornerTap) {
  if (open) closeMenu(); else openMenu();
  return !quitRequested;
 }
#ifdef __ANDROID__
 // The on-screen shortcut row (touch_pad.h) does what the stick clicks and ZL / ZR do.
 uint32_t touchHeld = touchpad::shortcutsHeld(), touchDown = touchHeld & ~touchPrev;
 touchPrev = touchHeld;
 using touchpad::Rewind; using touchpad::FastForward; using touchpad::QuickSave; using touchpad::QuickLoad;
#else
 const uint32_t touchHeld = 0, touchDown = 0, Rewind = 0, FastForward = 0, QuickSave = 0, QuickLoad = 0;
#endif
 if (open) { handleMenu(down); return !quitRequested; }

 // Quick save / load: ZR / ZL (N64: hold Minus as well, because ZL is the Z trigger).
 bool quickAllowed = !(opt.n64 || opt.triggerButtons || triggersRemapped()) || (held & pad::Minus);
 if ((quickAllowed && (down & pad::ZR)) || (touchDown & QuickSave)) saveSlot(1);
 if ((quickAllowed && (down & pad::ZL)) || (touchDown & QuickLoad)) loadSlot(1);

 bool ffHeld = (opt.hotkeys && (held & pad::RStick)) || (touchHeld & FastForward);
 bool ffPressed = (opt.hotkeys && (down & pad::RStick)) || (touchDown & FastForward);
 bool rewindHeld = (opt.hotkeys && (held & pad::LStick)) || (touchHeld & Rewind);
 if (opt.hotkeys || touchHeld || touchDown) {
  if (settings.ffToggle) { if (ffPressed) ffActive = !ffActive; }
  else ffActive = ffHeld || ffHeldPrev;
 }
 rewindActive = false;
 if (opt.rewind && settings.rewind && rewindHeld) rewindActive = stepRewind();
 if (rewindActive && !rewindNoted && !opt.launch.bench) { rewindNoted = true; awards::note(root, "rewind"); }
 return true;
}

int GameSession::framesThisLoop() {
 if (open) return 0;
 if (rewindActive) return 1;
 if (!ffActive) { ffAccumulator = 0; return 1; }
 ffAccumulator += fastForwardSpeeds()[settings.ffSpeed];
 int n = int(ffAccumulator);
 ffAccumulator -= n;
 return std::max(1, n);
}

void GameSession::afterFrame(double emuMs) {
 ++frameCounter;
 ++monFrames;
 double rewindMs = 0;
 if (!rewindActive && opt.rewind && settings.rewind && frameCounter % rewindInterval == 0) {
  Uint64 t = SDL_GetPerformanceCounter();
  captureRewind();
  rewindMs = double(SDL_GetPerformanceCounter() - t) * 1000.0 / double(SDL_GetPerformanceFrequency());
 }
 if (opt.launch.bench && !benchDone) {
  // Work per frame counts the rewind snapshot too, so "rewind on" shows what it costs.
  double now = double(SDL_GetPerformanceCounter()) / double(SDL_GetPerformanceFrequency());
  if (!meter.running()) meter.start(now, tuneFps, opt.warmupSeconds, 10);
  meter.frame(now, emuMs >= 0 ? emuMs + rewindMs : -1);
  if (meter.done()) finishBench(meter.result(processMemoryMb()));
 }
}

bool GameSession::openMenuOn(const std::string& page) {
 for (int i = 0; i < ItemCount; ++i) {
  std::string name = itemName(i);
  for (char& c : name) c = char(std::tolower((unsigned char)c));
  if (name != page) continue;
  openMenu();
  item = i;
  return true;
 }
 return false;
}

// Import save: files in <data folder>/import/ (any name; the runner checks the size and format).
std::string GameSession::importFolder() const { return root + "import/"; }
void GameSession::refreshImports() {
#ifdef __ANDROID__
 importPickerRows = 1; // "Choose a file" (system picker)
#endif
 importFiles.clear();
 backups.clear();
 if (!hooks.importSave) return;
 {
  std::error_code ec;
  std::string now = readFileText(prefix + ".sav");
  auto add = [&](const fs::path& file, bool wifi) {
   std::error_code e;
   if (!fs::is_regular_file(file, e) || fs::file_size(file, e) == 0) return;
   auto stamp = fs::last_write_time(file, e);
   long long when = (long long)std::chrono::duration_cast<std::chrono::seconds>(stamp - fs::file_time_type::clock::now()).count() + (long long)std::time(nullptr);
   backups.push_back({file.u8string(), when, wifi, !now.empty() && readFileText(file.u8string()) == now});
  };
  for (fs::directory_iterator it(fs::u8path(prefix + ".backups"), ec), end; !ec && it != end; it.increment(ec))
   if (it->path().extension() == ".sav") add(it->path(), false);
  // Wi-Fi sync names a game "<console slug>/<file name>" in lower case, with / : @ \\ as _.
  std::string key = std::string(platformInfo(platform).slug) + "_" + fs::u8path(game).filename().u8string();
  for (char& c : key) { c = char(std::tolower((unsigned char)c)); if (c == '/' || c == '\\' || c == ':' || c == '@') c = '_'; }
  ec.clear();
  for (fs::directory_iterator it(fs::u8path(profileRoot(root) + "saves/wifi-backups"), ec), end; !ec && it != end; it.increment(ec))
   add(it->path() / fs::u8path(key) / "save.sav", true);
  std::sort(backups.begin(), backups.end(), [](const Backup& a, const Backup& b) { return a.time > b.time; });
  if (backups.size() > 30) backups.resize(30);
 }
 std::error_code ec;
 fs::create_directories(fs::u8path(importFolder()), ec);
 for (fs::directory_iterator it(fs::u8path(importFolder()), ec), end; !ec && it != end; it.increment(ec)) {
  std::string name = it->path().filename().u8string();
  if (name.empty() || name[0] == '.' || !it->is_regular_file(ec)) continue;
  importFiles.push_back(it->path().u8string());
  if (importFiles.size() >= 200) break;
 }
 std::sort(importFiles.begin(), importFiles.end());
}

void GameSession::openMenu() {
 ui::gameMenuOpen = true;
 open = true;
 paneFocus = false;
 item = Resume;
 row = 0;
 confirm = NoDialog;
 browsingFiles = false;
 tuneView = 0;
 refreshImports();
 ffActive = false;
 ffHeldPrev = false;
 rewindActive = false;
 app = loadSettings(root);
 paint->setTheme(resolveTheme(app));
 paint->family = app.font;
 paint->corners = app.corners;
 for (auto& s : slotPics) s.stamp = -1;
}

void GameSession::closeMenu() {
 ui::gameMenuOpen = false;
 open = false;
 confirm = NoDialog;
 if (settingsDirty) { saveSettings(); settingsDirty = false; }
}

int GameSession::rowCount() const {
 switch (item) {
 case SaveState: case LoadState: return opt.states ? slotCount : 0;
 case ImportSave: return hooks.importSave ? importPickerRows + int(backups.size()) + int(importFiles.size()) : 0;
 case Rewind: return opt.rewind ? 1 : 0;
 case Speed: return 10;
 case Cheats: return !opt.cheats ? 0 : browsingOnline ? int(onlineChoices.size()) : browsingFiles ? int(files.size()) : int(cheats.size()) + 3;
 case Display: return opt.dualScreen ? 5 : 4; // the last row is the speed overlay
 case Controls: return remapTargets().empty() ? 0 : int(remapTargets().size()) + 2; // buttons, "Settings apply to", "Reset"
 case AutoTune: return tuneRowCount();
 default: return 0;
 }
}

void GameSession::handleMenu(uint32_t down) {
 if (confirm != NoDialog) {
  if (down & pad::A) {
   int c = confirm;
   confirm = NoDialog;
   if (c == OverwriteSlot) saveSlot(confirmSlot);
   else if (c == DeleteSlot) { std::remove(slotStatePath(prefix, confirmSlot).c_str()); std::remove(slotThumbPath(prefix, confirmSlot).c_str()); slotPics[confirmSlot].stamp = -1; toast(slotName(confirmSlot) + " deleted", Icon::Trash); }
   else if (c == RestartGame) { if (hooks.reset) hooks.reset(); rewindBuffer.clear(); rewindBytes = 0; closeMenu(); toast("Game restarted", Icon::Restart); }
   else if (c == ImportSaveFile && hooks.importSave) { hooks.importSave(importPath); refreshImports(); }
   else if (c == RunAutoTune) startAutoTune();
   else if (c == ResetTuning) resetTuning();
   else if (c == RestartTuned) { relaunch = "resume"; quitRequested = true; closeMenu(); }
   else if (c == DeleteCheat && confirmSlot < int(cheats.size())) { cheats.erase(cheats.begin() + confirmSlot); saveCheats(cheatFile, cheats); applyCheats(); row = std::min(row, rowCount() - 1); }
  } else if (down & pad::B) confirm = NoDialog;
  return;
 }
 if (remapListening >= 0) { // Controls: the next button pressed plays this game button
  auto targets = remapTargets();
  if (SDL_GetTicks64() > remapUntil || (down & (pad::Up | pad::Down | pad::Left | pad::Right))) { remapListening = -1; if (down) toast("Not changed", Icon::Info); return; }
  for (int i = 0; i < remapButtonCount; ++i) {
   if (!(down & (1u << i))) continue; // pad:: bits 0-9 are the ten remappable buttons
   assignButton(settings, remapListening, i);
   settingsDirty = true;
   std::string name;
   for (auto& t : targets) if (t.first == remapListening) name = t.second;
   toast(name + ": " + ui::keyLabel(remapButtonName(i)), Icon::Pad);
   remapListening = -1;
   return;
  }
  return;
 }
 if (!paneFocus) {
  if (down & pad::Up) item = (item + ItemCount - 1) % ItemCount;
  if (down & pad::Down) item = (item + 1) % ItemCount;
  if (down & pad::B) { closeMenu(); return; }
  if (down & (pad::A | pad::Right)) {
   if (item == Resume) { if (down & pad::A) closeMenu(); return; }
   if (item == Screenshot) { if (down & pad::A) takeScreenshot(); return; }
   if (item == Shortcut) { if (down & pad::A) makeShortcut(); return; }
   if (item == Restart) { if (down & pad::A) confirm = RestartGame; return; }
   if (item == Quit) { if (down & pad::A) { quitRequested = true; closeMenu(); } return; }
   if (item == ImportSave && rowCount() == 0) { if (down & pad::A) toast(hooks.importSave ? "Put save files in the import folder: " + importFolder() : std::string("Not available for this console"), Icon::Folder); return; }
   if (rowCount() > 0) { paneFocus = true; row = item == SaveState ? 1 : 0; }
   else if (item == Controls && (down & pad::A)) toast("This console's buttons cannot be changed here", Icon::Info);
  }
  return;
 }
 int rows = rowCount();
 bool grid = item == SaveState || item == LoadState;
 if (item == AutoTune) {
  if (down & pad::B) {
   if (tuneView != 0) { int back = tuneView == 1 ? TuneCustom : TuneDevice; tuneView = 0; row = 0; for (int i = 0; i < tuneRowCount(); ++i) if (tuneRowKind(i) == back) row = i; }
   else paneFocus = false;
   return;
  }
  if (rows <= 0) { paneFocus = false; return; }
  if (down & pad::Up) row = (row + rows - 1) % rows;
  if (down & pad::Down) row = (row + 1) % rows;
  row = std::min(row, rows - 1);
  if (down & pad::Left) tuneActivate(-1);
  if (down & pad::Right) tuneActivate(1);
  if (down & pad::A) tuneActivate(0);
  return;
 }
 if (down & pad::B) { if (browsingOnline) { browsingOnline=false; row=int(cheats.size())+2; return; } if (browsingFiles) { browsingFiles = false; row = int(cheats.size()) + 1; } else paneFocus = false; return; }
 if (grid) {
  int minCell = item == SaveState ? 1 : 0;
  if (down & pad::Left) { if (row % 3 == 0 || row - 1 < minCell) paneFocus = false; else --row; }
  if ((down & pad::Right) && row % 3 < 2) ++row;
  if ((down & pad::Up) && row >= 3 && row - 3 >= minCell) row -= 3;
  if ((down & pad::Down) && row < 3) row += 3;
  if (down & pad::A) activate();
  if ((down & pad::Y) && row >= 1 && slotTime(prefix, row)) { confirm = DeleteSlot; confirmSlot = row; }
  if ((down & pad::X) && item == LoadState && !undoState.empty()) {
   if (hooks.unserialize(undoState.data(), undoState.size())) { toast("Load undone", Icon::Undo); undoState.clear(); rewindBuffer.clear(); rewindBytes = 0; }
  }
  return;
 }
 if (rows <= 0) { paneFocus = false; return; }
 if (item == Controls) { controlsNavigate(down); return; }
 if (down & pad::Up) row = (row + rows - 1) % rows;
 if (down & pad::Down) row = (row + 1) % rows;
 bool adjustable = item == Speed || item == Display || item == Rewind;
 if (down & pad::Left) { if (adjustable) adjust(-1); else paneFocus = false; }
 if ((down & pad::Right) && adjustable) adjust(1);
 if (down & pad::A) activate();
 if (item == Cheats && !browsingFiles && !browsingOnline) {
  if (down & pad::X) { row = int(cheats.size()); activate(); }
  if ((down & pad::Y) && row < int(cheats.size())) { confirm = DeleteCheat; confirmSlot = row; }
 }
}

void GameSession::adjust(int d) {
 auto cycle = [d](int v, int n) { return (v + d + n) % n; };
 if (item == Rewind) {
  settings.rewind = !settings.rewind;
  userRewind = settings.rewind;
  if (rewindOverridden) { rewindOverridden = false; dropTunedKnob(autotune::rewindKey); } // the player's choice wins over AutoTune's
  knobs = autotune::availableKnobs(platform, opt.declared, opt.rewind && userRewind);
  settingsDirty = true;
  if (!settings.rewind) { rewindBuffer.clear(); rewindBytes = 0; }
  return;
 }
 if (row == 0 && (item == Speed || item == Display)) {
  perGame = !perGame;
  if (!perGame) { clearGameOverrides(prefix); settings = loadSettings(root).gameplay; if (opt.setBoost) opt.setBoost(settings.boost); }
  settingsDirty = true;
  return;
 }
 if (item == Speed) {
  switch (row) {
  case 1: settings.ffSpeed = cycle(settings.ffSpeed, 4); break;
  case 2: settings.ffToggle = !settings.ffToggle; break;
  case 3: ffHeldPrev = !ffHeldPrev; ffActive = ffHeldPrev; return;
  case 4: settings.muteFastForward = !settings.muteFastForward; break;
  case 5: settings.volume = cycle(settings.volume, 4); break;
  case 6: settings.boost = !settings.boost; if (opt.setBoost) opt.setBoost(settings.boost); break;
  case 8: if (gameMusic) { uisound::setMusicPaused(false); uisound::skipSong(d < 0 ? -1 : 1); } return; // the song playing
  case 7: case 9: { // music in games and the game / music balance: app settings, for every game
   if (row == 7) {
    app.musicInGame = !gameMusic;
    if (app.musicInGame) app.music = true;
    setGameMusic(app.musicInGame);
    if (app.musicInGame && !gameMusic) { toast("Put .mp3 or .wav files in the themes/music folder first", Icon::Folder); app.musicInGame = false; }
   } else app.musicMix = std::max(0, std::min(10, app.musicMix + (d ? d : 1)));
   AppSettings stored = loadSettings(root);
   stored.music = app.music; stored.musicInGame = app.musicInGame; stored.musicMix = app.musicMix;
   ::saveSettings(root, stored);
   return;
  }
  }
  settingsDirty = true;
 } else if (item == Display) {
  if (row == 1) {
   if (opt.dualScreen && opt.dsLayout) { *opt.dsLayout = cycle(*opt.dsLayout, 3); return; }
   if (!opt.screenModes) return;
   settings.screen = cycle(settings.screen, opt.n64 || opt.psp ? 2 : 3);
  }
  if (row == 2) {
   if (!opt.looks) return;
   settings.look = cycle(settings.look, lookCount);
#ifdef __SWITCH__
   if (settings.look == 4) toast("Crisp can slow some games down on Switch", Icon::Info);
#endif
  }
  if (row == rowCount() - 1) settings.stats = !settings.stats;
  else if (row == 3 && opt.dualScreen) { settings.dsThreaded = !settings.dsThreaded; dropTunedKnob("melonds_threaded_renderer"); toast("Takes effect the next time you start this game", Icon::Info); }
  settingsDirty = true;
 }
}

// The console buttons this game plays from the ten remappable ones, named by the emulator.
std::vector<std::pair<int, std::string>> GameSession::remapTargets() const {
 static const char* pads[] = {"B", "Y", "-", "+", "", "", "", "", "A", "X", "L", "R", "ZL", "ZR"};
 std::vector<std::pair<int, std::string>> out;
 for (auto& b : opt.gameButtons) {
  if (b.first >= 14 || (b.first >= 4 && b.first <= 7) || (b.first >= 12 && !opt.triggerButtons && !opt.n64)) continue;
  int index = remapButtonIndex(pads[b.first]);
  bool seen = false;
  for (auto& o : out) seen = seen || o.first == index;
  if (index >= 0 && !seen) out.push_back({index, b.second});
 }
 std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
 return out;
}
int GameSession::controlsLeadRows() const {
 bool dpad = false;
 for (auto& b : opt.gameButtons) dpad = dpad || (b.first >= 4 && b.first <= 7);
 return (dpad ? 1 : 0) + (opt.n64 ? 2 : 0) + (opt.psp ? 1 : 0);
}
bool GameSession::triggersRemapped() const {
 for (int i = 0; i < remapButtonCount; ++i) if (settings.buttons[i] != i && (settings.buttons[i] == 6 || settings.buttons[i] == 7)) return true;
 return false;
}
// Controls page: the buttons sit in two columns after the D-pad and stick rows, then
// "Settings apply to" and "Reset" share a row. Arrows move around that grid.
void GameSession::controlsNavigate(uint32_t down) {
 int n = int(remapTargets().size()), lead = controlsLeadRows(), count = n + 2;
 auto place = [&](int i) { int cell = i < n ? lead + i : 0; return i < n ? std::make_pair(cell / 2, cell % 2) : std::make_pair((lead + n + 1) / 2 + 1, i - n); };
 auto [r0, c0] = place(row);
 auto find = [&](int r, int c) { for (int i = 0; i < count; ++i) if (place(i) == std::make_pair(r, c)) return i; return -1; };
 auto vertical = [&](int dir) {
  int best = -1, bestRow = 0;
  for (int i = 0; i < count; ++i) {
   auto [r, c] = place(i);
   if ((dir < 0 ? r >= r0 : r <= r0)) continue;
   bool closer = best < 0 || (dir < 0 ? r > bestRow : r < bestRow) || (r == bestRow && c == c0);
   if (closer) { best = i; bestRow = r; }
  }
  if (best >= 0) row = best;
 };
 if (down & pad::Up) vertical(-1);
 else if (down & pad::Down) vertical(1);
 else if (down & pad::Left) { int i = c0 > 0 ? find(r0, c0 - 1) : -1; if (i >= 0) row = i; else paneFocus = false; }
 else if (down & pad::Right) { int i = find(r0, c0 + 1); if (i >= 0) row = i; }
 else if (down & pad::A) activate();
}

void GameSession::activate() {
 switch (item) {
 case Controls: {
  auto targets = remapTargets();
  int n = int(targets.size());
  if (row < n) { remapListening = targets[row].first; remapUntil = SDL_GetTicks64() + 5000; }
  else if (row == n) {
   perGame = !perGame;
   if (!perGame) { clearGameOverrides(prefix); settings = loadSettings(root).gameplay; if (opt.setBoost) opt.setBoost(settings.boost); }
   settingsDirty = true;
  } else if (buttonsRemapped(settings)) {
   for (int i = 0; i < remapButtonCount; ++i) settings.buttons[i] = (unsigned char)i;
   settingsDirty = true;
   toast("Buttons back to normal", Icon::Restart);
  }
  break;
 }
 case SaveState:
  if (row < 1) return;
  if (slotTime(prefix, row)) { confirm = OverwriteSlot; confirmSlot = row; } else saveSlot(row);
  break;
 case LoadState:
  if (!slotTime(prefix, row)) { toast(slotName(row) + " is empty", Icon::Info); return; }
  if (loadSlot(row)) closeMenu();
  break;
 case ImportSave:
  if (row < importPickerRows) {
#ifdef __ANDROID__
   pickingFile = true;
   android::pickFile();
#endif
   return;
  }
  if (row - importPickerRows < int(backups.size())) {
   auto& b = backups[row - importPickerRows];
   if (b.same) { toast("This is the same as your save now", Icon::Info); return; }
   importPath = b.path;
   importName = "your save from " + clockText(b.time);
   confirm = ImportSaveFile;
  } else if (row - importPickerRows - int(backups.size()) < int(importFiles.size())) {
   importPath = importFiles[row - importPickerRows - int(backups.size())];
   importName = fs::u8path(importPath).filename().u8string();
   confirm = ImportSaveFile;
  }
  break;
 case Speed: case Display: case Rewind: adjust(1); break;
 case Cheats:
  if (browsingOnline) {
   if(row>=0 && row<int(onlineChoices.size())) {
    if(onlineCheats.phase()==OnlineCheats::Downloading) return;
    onlineCheats.download(onlineChoices[row],root+"cheats/cache/");
    browsingOnline=false; row=int(cheats.size())+2;
   }
  } else if (browsingFiles) {
   if (row < int(files.size())) {
    auto extra = loadCheats(files[row]);
    for (auto& c : extra) { c.enabled = false; cheats.push_back(c); }
    saveCheats(cheatFile, cheats);
    applyCheats();
    toast(std::to_string(extra.size()) + (extra.size() == 1 ? " cheat added" : " cheats added"), Icon::Cheat);
    browsingFiles = false;
    row = 0;
   }
  } else if (row < int(cheats.size())) {
   cheats[row].enabled = !cheats[row].enabled;
   saveCheats(cheatFile, cheats);
   applyCheats();
  } else if (row == int(cheats.size())) {
   std::string name, code;
   if (!showKeyboard("Cheat name", "", name, 48)) { toast("Keyboard unavailable. Put a .cht file in cheats/" + std::string(platformInfo(platform).slug) + "/", Icon::Info); return; }
   if (!showKeyboard("Code (separate lines with +)", "", code, 200) || code.empty()) return;
   cheats.push_back({name.empty() ? "Cheat " + std::to_string(cheats.size() + 1) : name, code, true});
   saveCheats(cheatFile, cheats);
   applyCheats();
   toast("Cheat added and turned on", Icon::Cheat);
  } else if(row == int(cheats.size())+2) {
   if(onlineCheats.phase()==OnlineCheats::Searching || onlineCheats.phase()==OnlineCheats::Downloading) {toast(onlineCheats.message(),Icon::Info);return;}
   onlineCheats.search(platformInfo(platform).slug,fs::path(game).filename().string());
  } else {
   files = cheatFilesFor(root, game);
   if (files.empty()) { toast("No .cht files in cheats/" + std::string(platformInfo(platform).slug) + "/", Icon::Folder); return; }
   browsingFiles = true;
   row = 0;
  }
  break;
 default: break;
 }
}

void GameSession::saveSettings() {
 // A rewind setting AutoTune or the speed watch changed for this session is not the player's own.
 GameplaySettings own = settings;
 if (rewindOverridden) own.rewind = userRewind;
 if (perGame) saveGameOverrides(prefix, own);
 else {
  clearGameOverrides(prefix);
  app = loadSettings(root);
  app.gameplay = own;
  ::saveSettings(root, app);
 }
}

void GameSession::applyCheats() {
 if (!opt.cheats || !hooks.cheatReset || !hooks.cheatSet) return;
 hooks.cheatReset();
 for (size_t i = 0; i < cheats.size(); ++i) if (cheats[i].enabled) hooks.cheatSet(unsigned(i), true, cheats[i].code.c_str());
}

void GameSession::pollCheats() {
 auto phase=onlineCheats.phase();if(phase==cheatPhase)return;cheatPhase=phase;
 if(phase==OnlineCheats::Choices) {
  onlineChoices=onlineCheats.candidates();
  if(onlineChoices.empty()){toast("No matching database cheats; website search is not available yet",Icon::Info);return;}
  if(open && item==Cheats){browsingOnline=true;browsingFiles=false;paneFocus=true;row=0;}
  else toast("Cheat matches ready. Open Cheats to search again.",Icon::Info);
 } else if(phase==OnlineCheats::Ready) {
  auto downloaded=loadCheats(onlineCheats.cachedFile());auto merged=cheats;size_t added=0;
  for(auto c:downloaded){if(merged.size()>=512)break;if(c.code.size()>8192 || c.code.find_first_of("\r\n\"")!=std::string::npos)continue;if(std::any_of(merged.begin(),merged.end(),[&](const Cheat& old){return old.code==c.code;}))continue;c.enabled=false;merged.push_back(c);++added;}
  if(!added){toast(downloaded.empty()?"Downloaded file has no supported codes":"No new cheats; existing cheats preserved",Icon::Info);return;}
  if(!saveCheats(cheatFile,merged)){toast("Could not save cheats; existing cheats unchanged",Icon::Info);return;}
  cheats=std::move(merged);applyCheats();row=std::min(row,int(cheats.size())+2);toast(std::to_string(added)+" cheats added, all disabled",Icon::Cheat);
 } else if(phase==OnlineCheats::Failed) toast(onlineCheats.message(),Icon::Info);
}

// ------------------------------------------------------------------ states
bool GameSession::saveSlot(int slot, bool silent) {
 if (!opt.states) { if (!silent) toast(opt.statesNote.empty() ? "Save states are not available for this game" : opt.statesNote, Icon::Info); return false; }
 size_t n = hooks.serializeSize ? hooks.serializeSize() : 0;
 if (!n || n > 64u * 1024 * 1024) { if (!silent) toast("Save states are not available for this game", Icon::Info); return false; }
 std::vector<char> state(n);
 std::error_code e;
 fs::create_directories(fs::path(prefix).parent_path(), e);
 if (!hooks.serialize(state.data(), n) || !writeFile(slotStatePath(prefix, slot), state.data(), n)) { if (!silent) toast("Could not save. Check free SD space.", Icon::Info); return false; }
 writeThumb(slotThumbPath(prefix, slot), 320, 240);
 slotPics[slot].stamp = -1;
 if (!silent) { toast("Saved to " + slotName(slot), Icon::Check); if (!opt.launch.bench) awards::note(root, "state"); }
 return true;
}

bool GameSession::loadSlot(int slot, bool silent) {
 if (!opt.states) return false;
 auto state = readFile(slotStatePath(prefix, slot));
 if (state.empty()) { if (!silent) toast(slotName(slot) + " is empty", Icon::Info); return false; }
 size_t n = hooks.serializeSize ? hooks.serializeSize() : 0;
 if (n && n <= 64u * 1024 * 1024) { undoState.resize(n); if (!hooks.serialize(undoState.data(), n)) undoState.clear(); }
 if (!hooks.unserialize(state.data(), state.size())) { if (!silent) toast("This save could not be loaded", Icon::Info); return false; }
 rewindBuffer.clear();
 rewindBytes = 0;
 if (!silent) toast("Loaded " + slotName(slot), Icon::Load);
 return true;
}

void GameSession::captureRewind() {
 size_t n = hooks.serializeSize ? hooks.serializeSize() : 0;
 if (!n || n > 32u * 1024 * 1024) return;
 if (rewindScratch.size() < n) rewindScratch.resize(n);
 if (!hooks.serialize(rewindScratch.data(), n)) return;
 uLongf packed = compressBound(uLong(n));
 std::vector<unsigned char> out(packed + 8);
 std::memcpy(out.data(), &n, sizeof(uint32_t));
 if (compress2(out.data() + 8, &packed, rewindScratch.data(), uLong(n), 1) != Z_OK) return;
 out.resize(packed + 8);
 rewindBytes += out.size();
 rewindBuffer.push_back(std::move(out));
 size_t maxSnapshots = size_t(20 * 60 / rewindInterval);
 while (!rewindBuffer.empty() && (rewindBytes > rewindLimit || rewindBuffer.size() > maxSnapshots)) { rewindBytes -= rewindBuffer.front().size(); rewindBuffer.pop_front(); }
}

bool GameSession::stepRewind() {
 if (rewindBuffer.empty()) return false;
 auto snap = std::move(rewindBuffer.back());
 rewindBuffer.pop_back();
 rewindBytes -= snap.size();
 uint32_t n = 0;
 std::memcpy(&n, snap.data(), sizeof n);
 if (rewindScratch.size() < n) rewindScratch.resize(n);
 uLongf len = n;
 if (uncompress(rewindScratch.data(), &len, snap.data() + 8, uLong(snap.size() - 8)) != Z_OK) return false;
 return hooks.unserialize(rewindScratch.data(), len);
}

void GameSession::finish(bool autoSave) {
 if (finished) return;
 finished = true;
 if (opt.launch.bench) return; // an AutoTune test: no auto save, settings or play time
 if (autoSave) saveSlot(0, true);
 if (settingsDirty) saveSettings();
 recordSession(root, game, started, (long long)(playMs / 1000));
}

// ------------------------------------------------------------------ pictures
void GameSession::captureFrame(const void* data, unsigned w, unsigned h, size_t pitch, unsigned pixelFormat) {
 if (!data || !w || !h) return;
 size_t bytes = pitch * h;
 if (frameData.size() != bytes) frameData.resize(bytes);
 std::memcpy(frameData.data(), data, bytes);
 frameW = w; frameH = h; framePitch = pitch; framePixel = pixelFormat;
}

bool GameSession::grab(std::vector<Uint32>& argb, int& w, int& h) {
 if (hooks.grabFrame) return hooks.grabFrame(argb, w, h);
 if (frameData.empty()) return false;
 w = int(frameW);
 h = int(frameH);
 if (opt.dualScreen && frameH == frameW * 3 / 2) h /= 2; // top screen only
 argb.resize(size_t(w) * h);
 for (int y = 0; y < h; ++y) {
  const unsigned char* line = frameData.data() + size_t(y) * framePitch;
  for (int x = 0; x < w; ++x) {
   Uint32 c;
   if (framePixel == 1) { Uint32 v; std::memcpy(&v, line + x * 4, 4); c = v | 0xFF000000u; }
   else {
    uint16_t v; std::memcpy(&v, line + x * 2, 2);
    unsigned rr, gg, bb;
    if (framePixel == 2) { rr = (v >> 11) & 31; gg = (v >> 5) & 63; bb = v & 31; gg = (gg << 2) | (gg >> 4); }
    else { rr = (v >> 10) & 31; gg = (v >> 5) & 31; bb = v & 31; gg = (gg << 3) | (gg >> 2); }
    rr = (rr << 3) | (rr >> 2); bb = (bb << 3) | (bb >> 2);
    c = 0xFF000000u | (rr << 16) | (gg << 8) | bb;
   }
   argb[size_t(y) * w + x] = c;
  }
 }
 return true;
}

bool GameSession::writeThumb(const std::string& path, int maxW, int maxH) {
 std::vector<Uint32> px;
 int w = 0, h = 0;
 if (!grab(px, w, h) || w <= 0 || h <= 0) return false;
 float s = std::min(1.f, std::min(float(maxW) / w, float(maxH) / h));
 int tw = std::max(1, int(w * s)), th = std::max(1, int(h * s));
 std::vector<Uint32> out(size_t(tw) * th);
 for (int y = 0; y < th; ++y) for (int x = 0; x < tw; ++x) out[size_t(y) * tw + x] = px[size_t(y * h / th) * w + size_t(x * w / tw)];
 SDL_Surface* surface = SDL_CreateRGBSurfaceWithFormatFrom(out.data(), tw, th, 32, tw * 4, SDL_PIXELFORMAT_ARGB8888);
 if (!surface) return false;
 bool ok = SDL_SaveBMP(surface, (path + ".tmp").c_str()) == 0;
 SDL_FreeSurface(surface);
 if (ok) { std::remove(path.c_str()); ok = std::rename((path + ".tmp").c_str(), path.c_str()) == 0; }
 return ok;
}

bool GameSession::takeScreenshot() {
 std::string dir = root + "screenshots/" + platformInfo(platform).slug + "/";
 std::error_code e;
 fs::create_directories(dir, e);
 std::time_t now = std::time(nullptr);
 char stamp[32];
 std::strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", std::localtime(&now));
 bool ok = writeThumb(dir + fs::path(game).stem().string() + "-" + stamp + ".bmp", 4096, 4096);
 toast(ok ? "Screenshot saved" : "Could not save the screenshot", ok ? Icon::Camera : Icon::Info);
 if (ok && !opt.launch.bench) awards::note(root, "screenshot");
 return ok;
}

GameSession::Pic& GameSession::slotPicture(int slot) {
 Pic& p = slotPics[slot];
 long long t = slotTime(prefix, slot);
 if (p.stamp == t) return p;
 if (p.t) SDL_DestroyTexture(p.t);
 p = {};
 p.stamp = t;
 if (!t) return p;
 if (SDL_Surface* s = SDL_LoadBMP(slotThumbPath(prefix, slot).c_str())) {
  p.t = SDL_CreateTextureFromSurface(r, s);
  p.w = s->w; p.h = s->h;
  SDL_FreeSurface(s);
 }
 return p;
}

void GameSession::loadCover() {
 if (cover.stamp == 0) return;
 cover.stamp = 0;
 for (const char* ext : {"", ".png", ".jpg", ".jpeg"}) {
  std::string file = coverFile + ext;
  if (coverFile.empty() || !fs::exists(file)) continue;
  int w = 0, h = 0, c = 0;
  if (!stbi_info(file.c_str(), &w, &h, &c) || w > 2048 || h > 2048) continue;
  unsigned char* data = stbi_load(file.c_str(), &w, &h, &c, 4);
  if (!data) continue;
  if (SDL_Surface* s = SDL_CreateRGBSurfaceWithFormatFrom(data, w, h, 32, w * 4, SDL_PIXELFORMAT_ABGR8888)) {
   cover.t = SDL_CreateTextureFromSurface(r, s);
   cover.w = w; cover.h = h;
   SDL_FreeSurface(s);
  }
  stbi_image_free(data);
  break;
 }
}

void GameSession::toast(const std::string& message, Icon icon) {
 toastText = message;
 toastIcon = icon;
 toastUntil = SDL_GetTicks64() + 2200;
}

// ------------------------------------------------------------------ video helpers
SDL_Rect GameSession::gameRect(int w, int h, double aspect) const {
 double ratio = aspect > 0 ? aspect : double(w) / std::max(1, h);
 if (settings.screen == 2) return {0, 0, 1280, 720};
 if (settings.screen == 1 && h > 0 && !opt.n64 && !opt.psp) {
  int s = std::max(1, 720 / h);
  int width = int(h * s * ratio + .5);
  while (s > 1 && width > 1280) { --s; width = int(h * s * ratio + .5); }
  int height = h * s;
  if (width <= 1280) return {(1280 - width) / 2, (720 - height) / 2, width, height};
 }
 int width = std::min(1280, int(720 * ratio)), height = int(width / ratio);
 return {(1280 - width) / 2, (720 - height) / 2, width, height};
}

SDL_ScaleMode GameSession::scaleMode() const { return settings.look == 1 ? SDL_ScaleModeLinear : SDL_ScaleModeNearest; }

void GameSession::drawLook(const SDL_Rect& dst, int sourceHeight) {
 if (settings.look < 2 || settings.look > 3 || sourceHeight <= 0 || !opt.looks) return;
 float step = float(dst.h) / sourceHeight;
 if (step < 2.f) return;
 std::vector<SDL_Rect> lines;
 int thick = settings.look == 3 ? std::max(1, int(step / 2)) : 1;
 for (float y = dst.y + step - thick; y < dst.y + dst.h; y += step) lines.push_back({dst.x, int(y), dst.w, thick});
 if (settings.look == 2) for (float x = dst.x + step - 1; x < dst.x + dst.w; x += step) lines.push_back({int(x), dst.y, 1, dst.h});
 SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
 SDL_SetRenderDrawColor(r, 0, 0, 0, settings.look == 3 ? 90 : 46);
 if (!lines.empty()) SDL_RenderFillRects(r, lines.data(), int(lines.size()));
}

void GameSession::makeShortcut() {
 if (opt.launch.bench) return;
 std::string message;
 bool ok = shortcut::create({root, game, title, coverFile}, message);
 if (ok) awards::note(root, "shortcut");
 toast(message, ok ? Icon::Check : Icon::Info);
}

float GameSession::audioScale() const {
 if (open || rewindActive) return 0.f;
 if (ffActive && settings.muteFastForward) return 0.f;
 return volumeScale(settings.volume) * (gameMusic ? gameMixScale(app.musicMix) : 1.f);
}

bool GameSession::musicPlaying() const { return gameMusic && !open && !rewindActive && !ffActive; }

void GameSession::setGameMusic(bool on) {
 if (on == gameMusic) return;
 if (on) gameMusic = uisound::startInGame(app.musicVolume, root + "themes/music.wav");
 else { uisound::stopInGame(); gameMusic = false; }
}

const int16_t* GameSession::mixAudio(const int16_t* in, size_t frames, unsigned rate, std::vector<int16_t>& scratch) {
 float gain = audioScale();
 bool music = musicPlaying();
 if (!music && gain >= .999f) return in;
 scratch.assign(in, in + frames * 2);
 if (gain < .999f) for (auto& s : scratch) s = int16_t(s * gain);
 if (music) uisound::mixInto(scratch.data(), frames, rate, musicMixScale(app.musicMix));
 return scratch.data();
}

// ------------------------------------------------------------------ drawing
void GameSession::drawOverlay() {
 auto& p = *paint;
 Uint64 now = SDL_GetTicks64();
 const SDL_Color glass{28, 29, 33, 215}, white{255, 255, 255, 255};
 auto pill = [&](int x, int y, Icon icon, const std::string& text, bool center) {
  int w = p.measure(text, 17, ui::Bold) + 62;
  if (center) x -= w / 2;
  p.round(x, y, w, 46, 12, glass);
  p.icon(icon, x + 28, y + 23, 22, white);
  p.text(text, x + 46, y + 13, 17, white, ui::Bold);
 };
 if (opt.launch.bench) { drawBenchCard(32, 32); return; }
 if (open) {
  // In the menu only the confirmation message shows, in the pane's empty top-right corner.
  if (now < toastUntil && !toastText.empty()) { int w = p.measure(toastText, 17, ui::Bold) + 62; pill(1224 - w, 50, toastIcon, toastText, false); }
  return;
 }
 if (ffActive) pill(32, 642, Icon::FastForward, fastForwardLabel(settings.ffSpeed), false);
 if (rewindActive) {
  pill(640, 590, Icon::Rewind, "Rewinding", true);
  size_t maxSnapshots = size_t(20 * 60 / rewindInterval);
  float left = std::min(1.f, float(rewindBuffer.size()) / maxSnapshots);
  p.round(360, 654, 560, 8, 4, {255, 255, 255, 64});
  p.round(360, 654, std::max(8, int(560 * left)), 8, 4, white);
 }
 if (now < toastUntil && !toastText.empty()) {
  int w = p.measure(toastText, 17, ui::Bold) + 62;
  pill(1248 - w, 642, toastIcon, toastText, false);
 }
 if (now < tipUntil) {
  std::string a = "Press ", b = ui::keyboardHints ? " for the menu" : " together for the menu";
  int keysW = ui::keyboardHints ? buttonWidth(p, "+ -") + 4 : 30 + 4 + 30 + 4;
  int wa = p.measure(a, 16, ui::Bold), wb = p.measure(b, 16, ui::Bold), total = wa + wb + keysW + 40;
  int x = 640 - total / 2;
  p.round(x, 28, total, 46, 12, glass);
  p.text(a, x + 20, 41, 16, white, ui::Bold);
  int bx = x + 20 + wa;
  if (ui::keyboardHints) bx += p.button("+ -", bx, 51, white, {28, 29, 33, 255}) + 4;
  else {
   bx += p.button("+", bx, 51, white, {28, 29, 33, 255}) + 4;
   bx += p.button("-", bx, 51, white, {28, 29, 33, 255}) + 4;
  }
  p.text(b, bx + 2, 41, 16, white, ui::Bold);
 }
}

void GameSession::segment(int x, int y, int w, const std::vector<std::string>& labels, int selected, bool focused) {
 auto& p = *paint;
 auto& t = p.theme;
 int total = 8;
 std::vector<int> widths;
 for (auto& l : labels) { widths.push_back(p.measure(l, 15, ui::Bold) + 30); total += widths.back(); }
 int sx = x + w - total;
 p.round(sx, y, total, 40, 20, t.surf2);
 int cx = sx + 4;
 for (size_t i = 0; i < labels.size(); ++i) {
  bool on = int(i) == selected;
  if (on) p.round(cx, y + 4, widths[i], 32, 16, focused ? t.acc : t.surf);
  p.text(labels[i], cx, y + 12, 15, on ? (focused ? t.accText : t.text) : t.muted, ui::Bold, widths[i], ui::AlignCenter);
  cx += widths[i];
 }
}

void GameSession::toggle(int x, int y, bool on) {
 auto& p = *paint;
 p.round(x, y, 56, 32, 16, on ? p.theme.acc : p.theme.surf2);
 p.circle(on ? x + 40 : x + 16, y + 16, 12, {255, 255, 255, 255});
}

void GameSession::drawFooter(int x, int y, int w, const std::vector<std::pair<std::string, std::string>>& hints) {
 auto& p = *paint;
 p.fill(x, y, w, 2, p.theme.line);
 int cx = x + w - 24;
 for (auto it = hints.rbegin(); it != hints.rend(); ++it) {
  int lw = p.measure(it->second, 16, ui::Bold);
  cx -= lw;
  p.text(it->second, cx, y + 20, 16, p.theme.text, ui::Bold);
  const std::string key = ui::keyLabel(it->first);
  int bw = key.size() > 1 ? std::max(30, p.measure(key, 14, ui::Heavy) + 16) : 30;
  cx -= bw + 9;
  p.button(it->first, cx, y + 29, p.theme.btn, p.theme.btnText);
  cx -= 26;
 }
}

void GameSession::drawMenu(const std::function<void()>& drawGame) {
 auto& p = *paint;
 if (drawGame) drawGame();
 else { SDL_SetRenderDrawColor(r, 0, 0, 0, 255); SDL_RenderClear(r); }
 p.fill(0, 0, 1280, 720, {0, 0, 0, 120});
 drawList(28, 28, 360, 664);
 drawPane(412, 28, 840, 664);
 if (confirm != NoDialog) drawDialog();
 drawOverlay();
}

void GameSession::drawList(int x, int y, int w, int h) {
 auto& p = *paint;
 auto& t = p.theme;
 int rad = p.radius(20);
 p.shadow(x, y, w, h, rad, 3);
 p.round(x, y, w, h, rad, t.surf);
 loadCover();
 if (cover.t) p.picture(cover.t, cover.w, cover.h, x + 20, y + 20, 56, 56, p.radius(9), t.surf);
 else {
  p.round(x + 20, y + 20, 56, 56, p.radius(9), ui::mix(ui::consoleColor(int(platform)), t.surf, .15f));
  p.text(ui::initials(title), x + 20, y + 36, 22, {255, 255, 255, 255}, ui::Heavy, 56, ui::AlignCenter);
 }
 p.text(title, x + 90, y + 24, 18, t.text, ui::Heavy, w - 110);
 long long session = (long long)(playMs / 1000);
 p.text(session < 60 ? std::string("Paused \xC2\xB7 just started") : "Paused \xC2\xB7 " + formatPlaytime(session) + " this session", x + 90, y + 50, 14, t.muted, ui::Medium, w - 110);
 p.fill(x, y + 96, w, 2, t.line);
 int iy = y + 108;
 for (int i = 0; i < ItemCount; ++i) {
  if (i == Restart) { p.fill(x + 20, iy + 4, w - 40, 2, t.line); iy += 12; }
  bool sel = i == item;
  int rx = x + 12, rw = w - 24, rh = 32; // 14 items fit between the header and the clock
  if (sel && !paneFocus) { p.cursor(rx, iy, rw, rh, p.radius(10), t.surf); p.round(rx, iy, rw, rh, p.radius(10), t.surf); }
  else if (sel) p.round(rx, iy, rw, rh, p.radius(10), t.surf2);
  SDL_Color ink = i == Quit ? ui::rgba(0xD9463B) : t.text;
  p.icon(itemIcon(i), rx + 26, iy + rh / 2, 22, sel ? (i == Quit ? ink : t.acc) : (i == Quit ? ink : t.muted));
  p.text(itemName(i), rx + 50, iy + (rh - 20) / 2, 17, ink, ui::Bold, rw - 120);
  std::string value;
  if (i == Rewind) value = !opt.rewind ? "Off" : settings.rewind ? "On" : "Off";
  if (i == Speed) value = ffActive ? fastForwardLabel(settings.ffSpeed) : "1\xC3\x97";
  if (i == Cheats) { int on = 0; for (auto& c : cheats) on += c.enabled; value = opt.cheats ? (on ? std::to_string(on) + " on" : "") : "N/A"; }
  if (i == AutoTune) value = !opt.autotune ? "N/A" : opt.launch.profile.valid ? (autotune::staleReasons(opt.launch.profile, opt.coreId, "").empty() ? "On" : "Stale") : "";
  if (!value.empty()) p.text(value, rx + rw - 110, iy + (rh - 18) / 2, 15, t.muted, ui::Medium, 96, ui::AlignRight);
  iy += rh + 2;
 }
 p.fill(x, y + h - 52, w, 2, t.line);
 std::time_t now = std::time(nullptr);
 char clock[16];
 std::strftime(clock, sizeof clock, "%I:%M %p", std::localtime(&now));
 std::string c = clock;
 if (c[0] == '0') c.erase(0, 1);
 p.text(c, x + 22, y + h - 36, 15, t.muted, ui::Bold);
 p.text(platformInfo(platform).name, x + w - 222, y + h - 36, 15, t.muted, ui::Bold, 200, ui::AlignRight);
}

void GameSession::drawSlots(int x, int y, int w, bool loading) {
 auto& p = *paint;
 auto& t = p.theme;
 int gap = 18, cw = (w - 2 * gap) / 3, ph = cw * 2 / 3, ch = ph + 58;
 for (int i = 0; i < slotCount; ++i) {
  int cx = x + (i % 3) * (cw + gap), cy = y + (i / 3) * (ch + gap);
  bool sel = paneFocus && row == i, exists = slotTime(prefix, i) != 0;
  int rad = p.radius(12);
  bool disabled = !loading && i == 0;
  if (sel) p.cursor(cx, cy, cw, ch, rad, t.bg);
  if (exists) {
   p.shadow(cx, cy, cw, ch, rad, 1);
   p.round(cx, cy, cw, ch, rad, t.surf);
   auto& pic = slotPicture(i);
   if (pic.t) {
    SDL_SetTextureScaleMode(pic.t, SDL_ScaleModeNearest);
    SDL_Rect dst{cx, cy, cw, ph};
    SDL_RenderCopy(r, pic.t, nullptr, &dst);
    p.maskCorners(cx, cy, cw, ph + rad, rad, t.surf);
    p.fill(cx, cy + ph, cw, rad, t.surf);
   } else p.round(cx, cy, cw, ph, rad, t.surf2);
   p.text(slotName(i), cx + 14, cy + ph + 8, 16, disabled ? t.muted : t.text, ui::Heavy, cw - 80);
   if (i == 0) { int tw = p.measure("AUTO", 11, ui::Heavy) + 14; p.round(cx + cw - tw - 12, cy + ph + 10, tw, 20, 6, t.surf2); p.text("AUTO", cx + cw - tw - 12, cy + ph + 13, 11, t.muted, ui::Heavy, tw, ui::AlignCenter); }
   p.text(clockText(slotTime(prefix, i)), cx + 14, cy + ph + 32, 14, t.muted, ui::Medium, cw - 28);
  } else {
   SDL_Color line = t.line;
   p.round(cx, cy, cw, ch, rad, sel ? t.surf : line);
   if (!sel) p.round(cx + 2, cy + 2, cw - 4, ch - 4, std::max(0, rad - 2), t.bg);
   std::string label = i == 0 ? "Made when you quit" : (sel && !loading ? "Save to " + slotName(i) : slotName(i) + ": empty");
   if (sel && !loading && i > 0) p.icon(Icon::Plus, cx + cw / 2, cy + ch / 2 - 16, 28, t.text);
   p.text(label, cx, cy + ch / 2 + (sel && !loading && i > 0 ? 6 : -9), 15, sel ? t.text : t.muted, ui::Bold, cw, ui::AlignCenter);
  }
 }
}

void GameSession::drawRows(int x, int y, int w) {
 auto& p = *paint;
 auto& t = p.theme;
 struct RowDef { std::string label, sub; int kind; std::vector<std::string> options; int value; bool enabled; };
 std::vector<RowDef> rows;
 std::vector<std::string> applyTo = {"This game", "All games"};
 if (item == Rewind) {
  rows.push_back({"Rewind", opt.rewind ? "Hold the left stick button (L3) to go back up to 20 seconds" : "Not available for this console", 1, {}, settings.rewind && opt.rewind, opt.rewind});
 } else if (item == Speed) {
  rows.push_back({"Settings apply to", perGame ? "Only this game" : "Every game without its own settings", 0, applyTo, perGame ? 0 : 1, true});
  rows.push_back({"Fast forward speed", opt.hotkeys ? "Right stick button (R3) while playing" : "Turn it on below while playing", 0, {"1.5\xC3\x97", "2\xC3\x97", "3\xC3\x97", "4\xC3\x97"}, settings.ffSpeed, true});
  rows.push_back({"Fast forward button", "Hold to speed up, or press to switch on and off", 0, {"Hold", "Toggle"}, settings.ffToggle, opt.hotkeys});
  rows.push_back({"Fast forward now", "Stays on until you turn it off", 1, {}, ffHeldPrev, true});
  rows.push_back({"Mute while fast forwarding", "Avoids sped-up sound", 1, {}, settings.muteFastForward, true});
  rows.push_back({"Volume", "Game sound level", 0, {"Mute", "50%", "75%", "100%"}, settings.volume, true});
  rows.push_back({"Performance boost", opt.setBoost ? "Faster CPU while you play. Uses more battery and runs warmer." : "Not available here", 1, {}, settings.boost, bool(opt.setBoost)});
  rows.push_back({"Music", "Your music from themes/music, mixed with the game's sound", 1, {}, gameMusic, !opt.launch.bench});
  {
   std::string song = gameMusic ? uisound::nowPlaying() : std::string();
   if (song.empty()) song = gameMusic ? "Starting..." : "Music is off";
   if (song.size() > 30) { size_t cut = 29; while (cut > 0 && (static_cast<unsigned char>(song[cut]) & 0xC0) == 0x80) --cut; song = song.substr(0, cut) + "\xE2\x80\xA6"; }
   rows.push_back({"Song", gameMusic ? "Left: previous song \xC2\xB7 Right or A: next song" : "Turn Music on to choose a song", 0, {song}, 0, gameMusic});
  }
  {
   std::vector<std::string> mix;
   for (int i = 0; i <= 10; ++i) mix.push_back(musicMixLabel(i));
   rows.push_back({"Game / music balance", gameMusic ? "Left: more game \xC2\xB7 Right: more music" : "Turn Music on to use it", 3, {musicMixLabel(app.musicMix)}, app.musicMix, gameMusic});
  }
 } else if (item == Display) {
  rows.push_back({"Settings apply to", perGame ? "Only this game" : "Every game without its own settings", 0, applyTo, perGame ? 0 : 1, true});
  if (opt.dualScreen && opt.dsLayout) rows.push_back({"Screen layout", "Also: click the left stick (L3) while playing", 0, {"Side by side", "Stacked", "Large top"}, *opt.dsLayout % 3, true});
  else rows.push_back({"Screen size", opt.screenModes ? "Pixel perfect keeps every pixel the same size" : "Not available for this console", 0, opt.n64 || opt.psp ? std::vector<std::string>{"Fit", "Stretch"} : std::vector<std::string>{"Fit", "Pixel perfect", "Stretch"}, opt.n64 || opt.psp ? (settings.screen == 2 ? 1 : 0) : settings.screen, opt.screenModes});
#ifdef __SWITCH__
  // Crisp draws the picture twice each frame, which the Switch's GPU feels in some games.
  const char* lookNote = settings.look == 4 ? "Warning: Crisp can slow some games down on Switch. Pick Sharp if a game stutters." : "Crisp keeps pixels sharp and even (can be slower on Switch); Smooth softens them; LCD and CRT add a retro screen";
#else
  const char* lookNote = "Crisp keeps pixels sharp and even at any size; Smooth softens them; LCD and CRT add a retro screen";
#endif
  rows.push_back({"Look", opt.looks ? lookNote : "Not available for this console", 0, {"Sharp", "Smooth", "LCD", "CRT", "Crisp"}, settings.look, opt.looks});
  if (opt.dualScreen) rows.push_back({"3D rendering", "Two cores is faster in 3D games. Applies when the game next starts.", 0, {"Two cores", "One core"}, settings.dsThreaded ? 0 : 1, true});
  rows.push_back({"Speed overlay", "Shows frames per second and game speed in the corner", 1, {}, settings.stats, true});
 }
 int ry = y;
 for (size_t i = 0; i < rows.size(); ++i) {
  auto& d = rows[i];
  bool sel = paneFocus && row == int(i);
  bool compact = rows.size() > 5;
  int rh = compact ? 56 : 66, rad = p.radius(12);
  if (sel) p.cursor(x, ry, w, rh, rad, t.bg);
  else p.shadow(x, ry, w, rh, rad, 1);
  p.round(x, ry, w, rh, rad, t.surf);
  p.text(d.label, x + 20, ry + (compact ? 8 : 12), 17, d.enabled ? t.text : t.muted, ui::Bold, w - 360);
  p.text(d.sub, x + 20, ry + (compact ? 31 : 37), 14, t.muted, ui::Medium, d.kind == 0 || d.kind == 3 ? w - 40 - 330 : w - 120);
  if (d.kind == 3) ui::drawSlider(p, x + w - 80 - 240, ry + rh - (compact ? 17 : 21), 240, d.value, 10, sel, d.enabled, d.options.empty() ? std::string() : d.options[0], "Game", "Music");
  else if (d.kind == 0) segment(x, ry + (rh - 40) / 2, w - 16, d.options, d.value, sel);
  else toggle(x + w - 76, ry + (rh - 32) / 2, d.value != 0);
  ry += rh + (compact ? 8 : 12);
 }
}

void GameSession::drawPane(int x, int y, int w, int h) {
 auto& p = *paint;
 auto& t = p.theme;
 int rad = p.radius(20);
 p.shadow(x, y, w, h, rad, 3);
 p.round(x, y, w, h, rad, t.bg);
 int cx = x + 30, cw = w - 60, top = y + 28;
 std::string heading = itemName(item), sub;
 std::vector<std::pair<std::string, std::string>> hints;
 switch (item) {
 case Resume: sub = "Pick up right where you paused."; hints = {{"A", "Resume"}, {"B", "Resume"}}; break;
 case SaveState: sub = opt.states ? "Choose a slot. You'll be asked before a save is replaced." : opt.statesNote; hints = paneFocus ? std::vector<std::pair<std::string, std::string>>{{"A", "Save"}, {"Y", "Delete"}, {"B", "Back"}} : std::vector<std::pair<std::string, std::string>>{{"A", "Choose"}, {"B", "Resume"}}; break;
 case LoadState: sub = opt.states ? "Your game continues from the picture you choose." : opt.statesNote; hints = paneFocus ? std::vector<std::pair<std::string, std::string>>{{"A", "Load"}, {"Y", "Delete"}, {"B", "Back"}} : std::vector<std::pair<std::string, std::string>>{{"A", "Choose"}, {"B", "Resume"}}; if (paneFocus && !undoState.empty()) hints.insert(hints.begin() + 1, {"X", "Undo load"}); break;
 case ImportSave: sub = hooks.importSave ? "Go back to an earlier save, or use one from another emulator or device. Your current save is backed up first." : "Not available for this console."; hints = {{"A", "Restore"}, {"B", "Back"}}; break;
 case Rewind: sub = "Made a mistake? Go back a few seconds."; hints = {{"A", "On / Off"}, {"B", "Back"}}; break;
 case Speed: sub = "Fast forward and sound."; hints = {{"A", "Change"}, {"B", "Back"}}; break;
 case Cheats: sub = opt.cheats ? (browsingFiles ? "Choose a cheat file to add its codes." : "Changes take effect when you resume.") : opt.cheatsNote; hints = browsingFiles ? std::vector<std::pair<std::string, std::string>>{{"A", "Add"}, {"B", "Back"}} : std::vector<std::pair<std::string, std::string>>{{"A", "On / Off"}, {"X", "Add code"}, {"Y", "Delete"}, {"B", "Back"}}; break;
 case Display: sub = "How the game looks on your screen."; hints = {{"A", "Change"}, {"B", "Back"}}; break;
 case Controls:
  sub = rowCount() > 0 ? "Buttons while you play. Choose one to swap it for another button." : "Buttons while you play.";
  if (remapListening >= 0) hints = {};
  else if (paneFocus) hints = {{"A", "Change"}, {"B", "Back"}};
  else if (rowCount() > 0) hints = {{"A", "Change buttons"}, {"B", "Resume"}};
  else hints = {{"B", "Resume"}};
  break;
 case AutoTune:
  sub = tuneView == 1 ? "Your own rules for picking settings." : tuneView == 2 ? "Read from this device just now. Anything it doesn't report says unknown." : "Measures settings on this device and picks the best ones for this game.";
  if (tuneView == 1) heading = "AutoTune: custom rules";
  if (tuneView == 2) heading = "AutoTune: this device";
  hints = paneFocus ? std::vector<std::pair<std::string, std::string>>{{"A", "Choose"}, {"B", "Back"}} : std::vector<std::pair<std::string, std::string>>{{"A", "Open"}, {"B", "Resume"}};
  break;
 case Screenshot: sub = "Saves a picture of the game to your SD card."; hints = {{"A", "Take screenshot"}, {"B", "Resume"}}; break;
 case Shortcut: sub = "Start this game straight from outside AI1 Emu. The shortcut opens the game file where it is now."; hints = {{"A", "Create shortcut"}, {"B", "Resume"}}; break;
 case Restart: sub = "Start this game again from the beginning."; hints = {{"A", "Restart"}, {"B", "Resume"}}; break;
 case Quit: sub = "Saves exactly where you are, then goes back to your library."; hints = {{"A", "Save and quit"}, {"B", "Resume"}}; break;
 }
 p.text(heading, cx, top, 26, t.text, ui::Heavy, cw);
 p.text(sub, cx, top + 38, 15, t.muted, ui::Medium, cw);
 int body = top + 78;
 switch (item) {
 case Resume: {
  p.circle(x + w / 2, y + 300, 58, t.surf);
  p.icon(Icon::Play, x + w / 2 + 3, y + 300, 52, t.acc);
  p.text("Paused", x, y + 382, 24, t.text, ui::Heavy, w, ui::AlignCenter);
  p.text(ui::keyboardHints ? std::string("Press Esc to keep playing.") : ui::menuKeyAlone ? std::string("Press B or Home to keep playing.") : std::string("Press B, or + and - together, to keep playing."), x, y + 418, 16, t.muted, ui::Medium, w, ui::AlignCenter);
  break;
 }
 case SaveState: case LoadState:
  if (opt.states) drawSlots(cx, body, cw, item == LoadState);
  else p.paragraph(opt.statesNote, cx, body, 17, t.muted, cw, 26);
  break;
 case Rewind: case Speed: case Display: drawRows(cx, body, cw); break;
 case AutoTune: drawTune(cx, body, cw, y + h - 60 - body - 8); break;
 case ImportSave: {
  if (!hooks.importSave) break;
  int count = rowCount(), visible = 6, first = std::clamp(row - visible + 2, 0, std::max(0, count - visible));
  int ry = body;
  for (int i = first; i < count && i < first + visible; ++i) {
   bool sel = paneFocus && row == i;
   int rh = 64, rad = p.radius(12);
   if (sel) p.cursor(cx, ry, cw, rh, rad, t.bg);
   if (i < importPickerRows) { // Android: the system file picker
    p.round(cx, ry, cw, rh, rad, sel ? t.surf : t.line);
    if (!sel) p.round(cx + 2, ry + 2, cw - 4, rh - 4, std::max(0, rad - 2), t.bg);
    p.icon(Icon::Folder, cx + 32, ry + 32, 24, sel ? t.acc : t.muted);
    p.text(pickingFile ? "Waiting for your choice..." : "Choose a file", cx + 60, ry + 12, 17, t.text, ui::Bold, cw - 80);
    p.text("Downloads, Drive or any folder on your device", cx + 60, ry + 37, 14, t.muted, ui::Medium, cw - 80);
   } else {
    if (!sel) p.shadow(cx, ry, cw, rh, rad, 1);
    p.round(cx, ry, cw, rh, rad, t.surf);
    int k = i - importPickerRows;
    if (k < int(backups.size())) {
     auto& b = backups[k];
     p.icon(b.wifi ? Icon::Wifi : Icon::Clock, cx + 32, ry + 32, 24, b.same ? t.muted : t.acc);
     p.text("Save from " + clockText(b.time), cx + 60, ry + 12, 17, b.same ? t.muted : t.text, ui::Bold, cw - 80);
     p.text(b.same ? "The same as your save now" : b.wifi ? "Replaced by a newer save from Wi-Fi sync" : "Kept by AI1 Emu when the game closed or before an import", cx + 60, ry + 37, 14, t.muted, ui::Medium, cw - 80);
    } else {
     p.icon(Icon::Save, cx + 32, ry + 32, 24, t.muted);
     p.text(fs::u8path(importFiles[k - int(backups.size())]).filename().u8string(), cx + 60, ry + 12, 17, t.text, ui::Bold, cw - 80);
     p.text("From the import folder", cx + 60, ry + 37, 14, t.muted, ui::Medium, cw - 80);
    }
   }
   ry += rh + 10;
  }
  p.paragraph(std::string(backups.empty() ? "No earlier saves of this game yet: AI1 Emu keeps one each time the game closes. " : "") + "Saves from elsewhere go in the import folder: " + importFolder(), cx, ry + 6, 15, t.muted, cw, 22, 2);
  break;
 }
 case Cheats: {
  if (!opt.cheats) { p.paragraph(opt.cheatsNote, cx, body, 17, t.muted, cw, 26); break; }
  int count = rowCount(), visible = 6, first = std::clamp(row - visible + 2, 0, std::max(0, count - visible));
  int ry = body;
  for (int i = first; i < count && i < first + visible; ++i) {
   bool sel = paneFocus && row == i;
   int rh = 64, rad = p.radius(12);
   bool special = !browsingFiles && !browsingOnline && i >= int(cheats.size());
   if (sel) p.cursor(cx, ry, cw, rh, rad, t.bg);
   if (special) {
    p.round(cx, ry, cw, rh, rad, sel ? t.surf : t.line);
    if (!sel) p.round(cx + 2, ry + 2, cw - 4, rh - 4, std::max(0, rad - 2), t.bg);
    bool add = i == int(cheats.size());
    bool download = i == int(cheats.size())+2;
    p.icon(add ? Icon::Keyboard : Icon::Folder, cx + 32, ry + 32, 24, sel ? t.acc : t.muted);
    p.text(download ? "Download via database" : add ? "Type a new code" : "Load from SD card", cx + 60, ry + 12, 17, t.text, ui::Bold, cw - 80);
    p.text(download ? (onlineCheats.phase()==OnlineCheats::Searching || onlineCheats.phase()==OnlineCheats::Downloading ? onlineCheats.message() : "Online catalog / cached files / codes stay disabled") : add ? "Name it, then enter the code" : "cheats/" + std::string(platformInfo(platform).slug) + "/ on your SD card", cx + 60, ry + 37, 14, t.muted, ui::Medium, cw - 80);
   } else if (browsingOnline) {
    p.round(cx,ry,cw,rh,rad,t.surf);
    p.text(onlineChoices[i].title,cx+20,ry+10,16,t.text,ui::Bold,cw-40);
    p.text(std::to_string(onlineChoices[i].count)+" codes / choose your region and revision",cx+20,ry+37,13,t.muted,ui::Medium,cw-40);
   } else if (browsingFiles) {
    if (!sel) p.shadow(cx, ry, cw, rh, rad, 1);
    p.round(cx, ry, cw, rh, rad, t.surf);
    p.icon(Icon::Folder, cx + 32, ry + 32, 24, t.muted);
    p.text(fs::path(files[i]).stem().string(), cx + 60, ry + 21, 17, t.text, ui::Bold, cw - 80);
   } else {
    if (!sel) p.shadow(cx, ry, cw, rh, rad, 1);
    p.round(cx, ry, cw, rh, rad, t.surf);
    p.text(cheats[i].description, cx + 20, ry + 12, 17, t.text, ui::Bold, cw - 120);
    p.text(cheats[i].code, cx + 20, ry + 37, 13, t.muted, ui::Mono, cw - 120);
    toggle(cx + cw - 76, ry + 16, cheats[i].enabled);
   }
   ry += rh + 10;
  }
  if (!browsingFiles && !browsingOnline && cheats.empty() && !paneFocus) p.text("No cheats yet for this game.", cx, ry + 6, 15, t.muted, ui::Medium, cw);
  break;
 }
 case Controls: {
  // Two lists: this console's own buttons (named by its emulator, so a Genesis game shows
  // A/B/C and Mode, a PlayStation game Cross/Circle), then AI1 Emu's shortcuts. Chips show
  // key names on a keyboard, button names on a controller, and both when a keyboard is in
  // use with a controller plugged in.
  const bool keys = ui::keyboardHints;
  auto chipText = [&](const std::string& padLabel) {
   if (!keys) return padLabel;
   std::string key = ui::keyLabel(padLabel);
   return ui::controllerConnected && key != padLabel ? key + " / " + padLabel : key;
  };
  using Row = std::pair<std::string, std::string>;
  std::vector<Row> buttons;
  bool dpad = false;
  for (auto& b : opt.gameButtons) {
   static const char* pads[] = {"B", "Y", "-", "+", "", "", "", "", "A", "X", "L", "R", "ZL", "ZR"};
   if (b.first >= 4 && b.first <= 7) { /* libretro up, down, left, right */ if (!dpad) buttons.insert(buttons.begin(), {"D-pad", "Move"}); dpad = true; continue; }
   if (b.first >= 14 || (b.first >= 12 && !opt.triggerButtons && !opt.n64)) continue; // not played from this controller
   buttons.push_back({pads[b.first], b.second});
  }
  if (opt.n64) { buttons.insert(buttons.begin(), {"R stick", "C buttons"}); buttons.insert(buttons.begin(), {"L stick", "Analog stick"}); }
  if (opt.psp) buttons.insert(buttons.begin(), {"L stick", "Analog stick"});
  { // same order for every console: D-pad, face buttons, shoulders, then Start and Select
   static const char* order[] = {"D-pad", "L stick", "R stick", "A", "B", "X", "Y", "L", "R", "ZL", "ZR", "+", "-"};
   auto rank = [](const Row& r) { for (int i = 0; i < 13; ++i) if (r.first == order[i]) return i; return 13; };
   std::stable_sort(buttons.begin(), buttons.end(), [&](const Row& a, const Row& b) { return rank(a) < rank(b); });
  }
  // Remapping: each button row the player can change gets its place in the pane's list
  // (see controlsNavigate) and shows the player's button that now plays it.
  const auto targets = remapTargets();
  const int targetCount = int(targets.size());
  std::vector<int> buttonList(buttons.size(), -1), remapOf(buttons.size(), -1);
  for (size_t i = 0; i < buttons.size(); ++i) {
   int index = remapButtonIndex(buttons[i].first);
   for (int k = 0; k < targetCount; ++k) if (targets[k].first == index) { buttonList[i] = k; remapOf[i] = index; }
  }
  std::vector<Row> shortcuts = {{"+ -", keys || ui::menuKeyAlone ? "Open this menu" : "Press together to open this menu"}};
  if (opt.n64 || opt.triggerButtons || triggersRemapped()) { shortcuts.push_back({"- ZR", "Quick save to Slot 1"}); shortcuts.push_back({"- ZL", "Quick load Slot 1"}); }
  else { shortcuts.push_back({"ZR", "Quick save to Slot 1"}); shortcuts.push_back({"ZL", "Quick load Slot 1"}); }
  if (opt.hotkeys) { shortcuts.push_back({"R3", settings.ffToggle ? "Fast forward on / off" : "Hold to fast forward"}); if (opt.rewind) shortcuts.push_back({"L3", "Hold to rewind"}); }
  if (opt.dualScreen) {
   // The stick cursor needs a controller; with only a keyboard the mouse is the stylus.
   if (ui::controllerConnected) { shortcuts.push_back({"R stick", "Move the touch cursor"}); shortcuts.push_back({"R3", "Touch the bottom screen"}); }
   shortcuts.push_back({"L3", "Change the screen layout"});
  }
#ifdef __SWITCH__
  shortcuts.push_back({"Touch", opt.dualScreen ? "Use the bottom screen directly" : "Tap the top-right corner for the menu"});
#else
  shortcuts.push_back({"Mouse", opt.dualScreen ? "Click the bottom screen directly" : "Click the top-right corner for the menu"});
#endif
  int ry = body - 6, colW = (cw - 20) / 2;
  auto section = [&](const std::string& title, const std::vector<Row>& rows, const std::vector<int>& listIndex = {}, const std::vector<int>& remapIndex = {}) {
   p.text(title, cx, ry, 14, t.muted, ui::Bold, cw);
   ry += 26;
   for (size_t i = 0; i < rows.size(); ++i) {
    int rx = cx + int(i % 2) * (colW + 20), rowY = ry + int(i / 2) * 44;
    std::string chip = rows[i].first == "Mouse" ? std::string("Click") : rows[i].first == "D-pad" && !keys ? std::string("D-pad") : chipText(rows[i].first);
#ifndef __SWITCH__
    // N64 on a keyboard: arrows tilt the analog stick, I J K L are the C buttons.
    if (opt.n64 && keys && (rows[i].first == "L stick" || rows[i].first == "R stick")) {
     chip = rows[i].first == "L stick" ? "Arrows" : "I J K L";
     if (ui::controllerConnected) chip += " / " + rows[i].first;
    }
    // PSP on a keyboard: the arrows are the D-pad and I J K L the analog stick.
    if (opt.psp && keys && rows[i].first == "L stick") chip = ui::controllerConnected ? "I J K L / L stick" : "I J K L";
#endif
    int list = i < listIndex.size() ? listIndex[i] : -1, remap = i < remapIndex.size() ? remapIndex[i] : -1;
    bool sel = list >= 0 && paneFocus && row == list, changed = false;
    if (remap >= 0) { int source = settings.buttons[remap]; changed = source != remap; chip = chipText(remapButtonName(source)); }
    if (sel && remapListening >= 0) chip = "Press a button";
    if (sel) p.cursor(rx - 8, rowY - 5, colW + 16, 42, p.radius(10), t.bg);
    int kw = std::max(44, p.measure(chip, 14, ui::Heavy) + 22);
    p.round(rx, rowY, kw, 32, 16, changed || (sel && remapListening >= 0) ? t.acc : t.btn);
    p.text(chip, rx, rowY + 8, 14, changed || (sel && remapListening >= 0) ? t.accText : t.btnText, ui::Heavy, kw, ui::AlignCenter);
    p.text(rows[i].second, rx + kw + 14, rowY + 7, 16, t.text, ui::Bold, colW - kw - 16);
   }
   ry += int((rows.size() + 1) / 2) * 44 + 14;
  };
  if (!buttons.empty()) section(std::string(platformInfo(platform).shortName) + " buttons", buttons, buttonList, remapOf);
  if (paneFocus && targetCount > 0) {
   // While changing buttons the shortcuts make room for the two choices that go with it.
   section("Button setup", {{perGame ? "This game" : "All games", "Settings apply to"}, {"Reset", buttonsRemapped(settings) ? "Back to normal buttons" : "Buttons are normal"}}, {targetCount, targetCount + 1});
   std::string note = remapListening >= 0 ? "Press the button to use instead. Press the D-pad to cancel." : "Two buttons swap when you pick one that is already used. Menus and shortcuts keep their usual buttons.";
   p.text(note, cx, ry + 2, 14, remapListening >= 0 ? t.acc : t.muted, ui::Bold, cw);
  } else section("Shortcuts", shortcuts);
  break;
 }
 case Screenshot: case Shortcut: case Restart: case Quit: {
  Icon big = item == Screenshot ? Icon::Camera : item == Shortcut ? Icon::Home : item == Restart ? Icon::Restart : Icon::Power;
  p.circle(x + w / 2, y + 300, 58, t.surf);
  p.icon(big, x + w / 2, y + 300, 52, item == Quit ? ui::rgba(0xD9463B) : t.acc);
  std::string line = item == Screenshot ? "Saved to screenshots/" + std::string(platformInfo(platform).slug) + "/"
                   : item == Shortcut ? shortcut::where()
                   : item == Restart ? "Anything you haven't saved will be lost."
                   : "Choose Resume on the Home screen to continue from here.";
  p.text(line, x, y + 390, 16, t.muted, ui::Medium, w, ui::AlignCenter);
  break;
 }
 }
 drawFooter(x, y + h - 60, w, hints);
}

void GameSession::drawDialog() {
 auto& p = *paint;
 auto& t = p.theme;
 p.fill(0, 0, 1280, 720, {0, 0, 0, 110});
 int w = 560, h = 230, x = (1280 - w) / 2, y = (720 - h) / 2, rad = p.radius(20);
 p.shadow(x, y, w, h, rad, 4);
 p.round(x, y, w, h, rad, t.surf);
 std::string head, body, yes;
 switch (confirm) {
 case OverwriteSlot: head = "Replace " + slotName(confirmSlot) + "?"; body = "The save already in this slot will be replaced."; yes = "Replace"; break;
 case DeleteSlot: head = "Delete " + slotName(confirmSlot) + "?"; body = "This save can't be brought back."; yes = "Delete"; break;
 case RestartGame: head = "Restart the game?"; body = "Anything you haven't saved will be lost."; yes = "Restart"; break;
 case ImportSaveFile: head = "Use this save?"; body = "The game restarts with " + importName + ". Your save now is kept too, so you can come back to it here."; yes = "Restore"; break;
 case DeleteCheat: head = "Delete this cheat?"; body = confirmSlot < int(cheats.size()) ? cheats[confirmSlot].description : ""; yes = "Delete"; break;
 case RunAutoTune: {
  size_t tests = autotune::planPasses(currentConfig(), knobs).size();
  int minutes = int(std::ceil(tests * (opt.warmupSeconds + 10 + 8) / 60.0));
  head = "Run AutoTune?";
  body = "Your game saves, then restarts " + std::to_string(tests) + (tests == 1 ? " time" : " times") + " (about " + std::to_string(minutes) + " min) and plays itself from here. Nothing is saved during the tests. B stops it.";
  yes = "Start";
  break;
 }
 case ResetTuning: head = "Reset AutoTune for this game?"; body = "This game goes back to the emulator's usual settings on this device. A copy of the profile is kept."; yes = "Reset"; break;
 case RestartTuned: head = "Restart the game now?"; body = "These settings start with the game. It saves, restarts and comes back to this exact moment."; yes = "Restart"; break;
 }
 p.text(head, x + 32, y + 32, 24, t.text, ui::Heavy, w - 64);
 p.paragraph(body, x + 32, y + 76, 16, t.muted, w - 64, 24, 3);
 p.fill(x, y + h - 70, w, 2, t.line);
 int bx = x + w - 32;
 int lw = p.measure("Cancel", 16, ui::Bold);
 bx -= lw; p.text("Cancel", bx, y + h - 45, 16, t.text, ui::Bold); bx -= buttonWidth(p, "B") + 9; p.button("B", bx, y + h - 36, t.btn, t.btnText);
 bx -= 28; lw = p.measure(yes, 16, ui::Bold); bx -= lw; p.text(yes, bx, y + h - 45, 16, t.text, ui::Bold); bx -= buttonWidth(p, "A") + 9; p.button("A", bx, y + h - 36, t.acc, t.accText);
}

// ------------------------------------------------------------------ AI1 AutoTune
autotune::Config GameSession::currentConfig() const {
 autotune::Config c;
 for (auto& k : knobs) {
  if (k.key == autotune::rewindKey) c[k.key] = settings.rewind ? "on" : "off";
  else if (opt.optionValue) { std::string v = opt.optionValue(k.key); if (!v.empty()) c[k.key] = v; }
 }
 return c;
}

std::string GameSession::tuneUnavailable() const {
 if (!opt.autotune) return opt.autotuneNote;
 if (!opt.states || !hooks.serialize || !hooks.unserialize || !hooks.serializeSize) return "AutoTune needs save states to test from the same moment, and this game has none here.";
 return "";
}

int GameSession::tuneRowKind(int index) const {
 if (tuneView == 1) return index; // CustomRow
 if (tuneView == 2) return TuneDevice;
 int k = 0;
 for (int kind = 0; kind < TuneRowEnd; ++kind) {
  if (kind == TuneCustom && tuneMode != autotune::Custom) continue;
  if (k == index) return kind;
  ++k;
 }
 return TuneRowEnd;
}

int GameSession::tuneRowCount() const {
 if (tuneView == 1) return CustomRowEnd;
 if (tuneView == 2) return 1;
 return tuneMode == autotune::Custom ? TuneRowEnd : TuneRowEnd - 1;
}

int GameSession::recommended(bool* keptUp) const {
 return autotune::choose(tuneResults, knobs, tuneFps, tuneMode, prefs, keptUp);
}

void GameSession::startAutoTune() {
 std::string why = tuneUnavailable();
 if (!why.empty()) { toast(why, Icon::Info); return; }
 // The moment every test starts from (and where the player comes back to).
 size_t n = hooks.serializeSize();
 std::vector<char> state(n);
 autotune::clearRun(root);
 // Up to 256 MB: 3DS starting points hold much more memory than other consoles'.
 if (!n || n > 256u * 1024 * 1024 || !hooks.serialize(state.data(), n) || !writeFile(autotune::startStatePath(root), state.data(), n)) { toast("Couldn't keep your place, so AutoTune didn't start", Icon::Info); return; }
 autotune::Run run;
 run.game = game;
 run.platform = int(platform);
 run.core = opt.coreId;
 run.started = (long long)std::time(nullptr);
 run.targetFps = tuneFps;
 run.current = currentConfig();
 run.plan = autotune::planPasses(run.current, knobs);
 run.results.resize(run.plan.size());
 if (!autotune::saveRun(root, run)) { toast("Couldn't write the AutoTune plan. Check free space.", Icon::Info); return; }
 relaunch = "autotune";
 quitRequested = true; // the usual save and quit, then the first test
 closeMenu();
}

void GameSession::finishBench(const autotune::Result& measured) {
 benchDone = true;
 auto& run = opt.launch.run;
 size_t pass = size_t(std::max(0, opt.launch.pass));
 if (pass < run.results.size()) { run.results[pass] = measured; run.results[pass].config = run.plan[pass]; }
 run.inPass = false;
 run.next = int(pass) + 1;
 bool more = false;
 for (size_t i = size_t(run.next); i < run.plan.size() && !more; ++i) more = !autotune::hopeless(run.plan[i], run.results, autotune::knobsFor(platform));
 if (!more) {
  run.status = "done";
  for (size_t i = size_t(run.next); i < run.results.size(); ++i)
   if (!run.results[i].status) { run.results[i].status = 3; run.results[i].note = "Skipped: a lighter setting was already too slow"; }
 }
 autotune::saveRun(root, run);
 relaunch = more ? "autotune" : "autotune-done";
 quitRequested = true;
}

void GameSession::cancelBench() {
 benchDone = true;
 auto& run = opt.launch.run;
 size_t pass = size_t(std::max(0, opt.launch.pass));
 if (pass < run.results.size()) { run.results[pass].status = 3; run.results[pass].note = "Stopped by you"; }
 run.inPass = false;
 run.status = "cancelled";
 autotune::saveRun(root, run);
 relaunch = "autotune-done";
 quitRequested = true;
}

bool GameSession::autotuneStart() {
 auto& l = opt.launch;
 if (!l.bench && !l.finishing) return false;
 auto state = readFile(autotune::startStatePath(root));
 bool ok = !state.empty() && hooks.unserialize && hooks.unserialize(state.data(), state.size());
 if (l.bench) {
  if (!ok) { autotune::Result r; r.status = 2; r.note = "Couldn't start from your place with this setting"; finishBench(r); }
  return true;
 }
 // Back from a run: the player's place, then the results.
 if (!ok) loadSlot(0, true);
 if (!l.run.plan.empty()) {
  tuneResults = l.run.results;
  tuneBefore = l.run.current;
  if (l.run.targetFps > 1) tuneFps = l.run.targetFps;
  tuneStatus = l.run.status;
 }
 autotune::clearRun(root);
 openMenu();
 item = AutoTune;
 paneFocus = true;
 row = 0;
 for (int i = 0; i < tuneRowCount(); ++i) if (tuneRowKind(i) == TuneUse) row = i;
 toast(ok ? "Back where you were" : "Back from your auto save", Icon::Check);
 return true;
}

void GameSession::applyRecommended() {
 bool keptUp = false;
 int best = recommended(&keptUp);
 if (best < 0) { toast("Run AutoTune first", Icon::Info); return; }
 const auto& chosen = tuneResults[size_t(best)];
 auto device = autotune::thisDevice(root);
 HardwareInfo h = autotune::deviceHardware(root, false, opt.glRenderer.empty() ? nullptr : opt.glRenderer.c_str(), opt.glVersion.empty() ? nullptr : opt.glVersion.c_str());
 autotune::Profile p;
 p.valid = true;
 p.device = device.id;
 p.deviceName = device.name;
 p.deviceClass = h.deviceClass;
 p.hardware = h.summary();
 p.fingerprint = h.fingerprint();
 p.app = AI1EMU_VERSION;
 p.core = opt.coreId;
 p.game = game;
 p.mode = tuneMode;
 p.prefs = prefs;
 p.when = (long long)std::time(nullptr);
 for (auto& [k, v] : chosen.config) if (autotune::allowedOverride(platform, k, v)) p.settings[k] = v;
 p.after = chosen;
 for (auto& r : tuneResults) if (r.config == tuneBefore) p.before = r;
 p.results = tuneResults;
 // What starts with the game is compared with what runs now: core options need a restart.
 auto now = currentConfig();
 bool restart = false;
 for (auto& k : knobs) {
  if (k.frontend) continue;
  auto a = p.settings.find(k.key), b = now.find(k.key);
  if (a != p.settings.end() && (b == now.end() || a->second != b->second)) restart = true;
 }
 if (!autotune::saveProfile(root, p)) { toast("Couldn't save the profile. Check free space.", Icon::Info); return; }
 opt.launch.profile = p;
 auto rw = p.settings.find(autotune::rewindKey);
 if (rw != p.settings.end() && opt.rewind) {
  settings.rewind = rw->second == "on";
  rewindOverridden = settings.rewind != userRewind;
  if (!settings.rewind) { rewindBuffer.clear(); rewindBytes = 0; }
 }
 if (restart) confirm = RestartTuned;
 else toast(keptUp ? "Saved for this game on this device" : "Saved: the fastest settings found", Icon::Check);
}

void GameSession::resetTuning() {
 bool coreChanged = false;
 for (auto& [k, v] : opt.launch.overrides) if (k != autotune::rewindKey) coreChanged = true;
 autotune::resetProfile(root, game);
 opt.launch.profile = autotune::Profile();
 if (rewindOverridden) { settings.rewind = userRewind; rewindOverridden = false; }
 if (coreChanged) confirm = RestartTuned;
 else toast("Back to the usual settings", Icon::Restart);
}

void GameSession::dropTunedKnob(const std::string& key) {
 auto& p = opt.launch.profile;
 if (!p.valid || !p.settings.count(key)) return;
 p.settings.erase(key);
 autotune::saveProfile(root, p);
}

void GameSession::onStruggle() {
 if (monitorMode == 0 || monitorSpoke || opt.launch.bench) return;
 monitorSpoke = true; // once per session
 if (monitorMode == 2 && opt.rewind && settings.rewind) {
  // The only change that is safe while playing: AI1 Emu's own rewind snapshots.
  settings.rewind = false;
  rewindOverridden = settings.rewind != userRewind;
  rewindBuffer.clear();
  rewindBytes = 0;
  toast("Running slowly, so AutoTune turned rewind off for now", Icon::Rewind);
 } else toast(opt.autotune ? "Running slowly. Menu > AutoTune can find faster settings" : "This game is running slowly on this device", Icon::Info);
 toastUntil += 3500;
}

void GameSession::tuneActivate(int d) {
 int kind = tuneRowKind(row);
 auto cycle = [d](int v, int n) { return (v + (d ? d : 1) + n) % n; };
 if (tuneView == 2) { if (d == 0) { tuneView = 0; row = 0; for (int i = 0; i < tuneRowCount(); ++i) if (tuneRowKind(i) == TuneDevice) row = i; } return; }
 if (tuneView == 1) {
  const autotune::Knob* quality = nullptr;
  for (auto& k : knobs) if (k.quality) quality = &k;
  if (kind == CustomQuality) { if (quality) prefs.minQuality = cycle(std::min(prefs.minQuality, int(quality->values.size()) - 1), int(quality->values.size())); }
  else if (kind == CustomRewind) prefs.allowRewindOff = !prefs.allowRewindOff;
  else if (kind == CustomSpeed) prefs.minSpeed = prefs.minSpeed >= 100 ? 95 : 100;
  return;
 }
 switch (kind) {
 case TuneMode: {
  int before = tuneMode;
  tuneMode = cycle(tuneMode, autotune::ModeCount);
  // Keep the cursor on the Mode row while the Custom row comes and goes.
  if ((before == autotune::Custom) != (tuneMode == autotune::Custom)) row = 0;
  break;
 }
 case TuneCustom: if (d == 0) { tuneView = 1; row = 0; } break;
 case TuneRun: if (d == 0) { std::string why = tuneUnavailable(); if (why.empty()) confirm = RunAutoTune; else toast(why, Icon::Info); } break;
 case TuneUse: if (d == 0) applyRecommended(); break;
 case TuneReset: if (d == 0) { if (opt.launch.profile.valid) confirm = ResetTuning; else toast("Nothing to reset: this game uses the usual settings", Icon::Info); } break;
 case TuneMonitor: monitorMode = d == 0 ? (monitorMode + 1) % 3 : std::clamp(monitorMode + d, 0, 2); autotune::setMonitorSetting(root, monitorMode); break;
 case TuneDevice: if (d == 0) { if (!hwRead) { hw = autotune::deviceHardware(root, true, opt.glRenderer.empty() ? nullptr : opt.glRenderer.c_str(), opt.glVersion.empty() ? nullptr : opt.glVersion.c_str()); hwRead = true; } tuneView = 2; row = 0; } break;
 default: break;
 }
}

int GameSession::drawBenchCard(int x, int y) {
 auto& p = *paint;
 const SDL_Color glass{28, 29, 33, 225}, white{255, 255, 255, 255}, dim{200, 202, 210, 255};
 const auto& run = opt.launch.run;
 size_t pass = size_t(std::max(0, opt.launch.pass));
 int w = 470, h = 172;
 p.round(x, y, w, h, 16, glass);
 p.icon(Icon::Settings, x + 30, y + 30, 22, white);
 p.text("AI1 AutoTune \xC2\xB7 test " + std::to_string(pass + 1) + " of " + std::to_string(run.plan.size()), x + 52, y + 18, 18, white, ui::Heavy, w - 70);
 std::string config = pass < run.plan.size() ? autotune::describe(run.plan[pass], autotune::knobsFor(platform)) : "";
 p.text(config, x + 22, y + 50, 16, white, ui::Bold, w - 44);
 std::string phase = !meter.running() ? "Starting from your place..." : meter.warming() ? "Warming up (first shaders and caches; not measured)" : "Measuring";
 p.text(phase, x + 22, y + 76, 14, dim, ui::Medium, w - 44);
 p.round(x + 22, y + 102, w - 44, 8, 4, {255, 255, 255, 60});
 p.round(x + 22, y + 102, std::max(8, int((w - 44) * meter.progress())), 8, 4, white);
 std::string live = meter.running() && meter.liveFps() > 0 ? fixed1(meter.liveFps()) + " fps \xC2\xB7 " + std::to_string(int(meter.liveSpeed() + .5)) + "% speed" : "Measuring...";
 p.text(live, x + 22, y + 122, 16, white, ui::Bold, w - 150);
 int bx = x + w - 22 - p.measure("Stop", 15, ui::Bold);
 p.text("Stop", bx, y + 136, 15, white, ui::Bold);
 p.button("B", bx - 36, y + 145, white, {28, 29, 33, 255});
 p.text("Nothing is saved during tests", x + 22, y + 146, 13, dim, ui::Medium, w - 200);
 return h;
}

void GameSession::drawTune(int x, int y, int w, int h) {
 auto& p = *paint;
 auto& t = p.theme;
 const SDL_Color warn = ui::rgba(0xD9463B);
 const autotune::Knob* quality = nullptr;
 for (auto& k : knobs) if (k.quality) quality = &k;
 struct RowDef { std::string label, sub; int kind; std::vector<std::string> options; int value; bool enabled; std::string action; };
 std::vector<RowDef> rows;
 bool keptUp = false;
 int best = recommended(&keptUp);
 if (tuneView == 2) {
  // This device: what was detected, "unknown" where the system says nothing.
  int ry = y;
  for (auto& line : hw.lines()) {
   p.text(line.first, x, ry + 2, 14, t.muted, ui::Bold, 170);
   p.paragraph(line.second, x + 180, ry, 16, line.second == "unknown" ? t.muted : t.text, w - 180, 21, 2, ui::Bold);
   ry += line.second.size() > 60 ? 50 : 34;
  }
  auto device = autotune::thisDevice(root);
  int others = autotune::otherDeviceProfiles(root);
  ry += 6;
  p.fill(x, ry, w, 2, t.line);
  ry += 14;
  p.paragraph("AutoTune id for this device: " + device.id + ". Profiles are kept per device and per game. " + (others ? std::to_string(others) + (others == 1 ? " profile" : " profiles") + " from your other devices are backed up here by Wi-Fi sync; they are never applied on this device." : std::string("Wi-Fi sync backs profiles up between your devices; each device only uses its own.")), x, ry, 14, t.muted, w, 20, 4);
  return;
 }
 if (tuneView == 1) {
  std::vector<std::string> levels = quality ? quality->names : std::vector<std::string>{"No choice here"};
  rows.push_back({"Lowest picture level", quality ? "AutoTune never goes below this" : "This emulator has no picture levels to choose from", 0, levels, quality ? std::min(prefs.minQuality, int(levels.size()) - 1) : 0, quality != nullptr, ""});
  rows.push_back({"Rewind may be turned off", "Rewind snapshots take time each frame", 1, {}, prefs.allowRewindOff, true, ""});
  rows.push_back({"Speed to keep", "95% lets the game run slightly slow for a sharper picture", 0, {"100%", "95%"}, prefs.minSpeed >= 100 ? 0 : 1, true, ""});
 } else {
  std::string why = tuneUnavailable();
  size_t tests = autotune::planPasses(currentConfig(), knobs).size();
  const auto& profile = opt.launch.profile;
  std::string useSub = tuneResults.empty() ? "Run AutoTune first" : best < 0 ? "Nothing could be measured" : (keptUp ? "Recommended: " : "Nothing kept full speed. Fastest: ") + autotune::describe(tuneResults[size_t(best)].config, knobs);
  for (int i = 0; i < tuneRowCount(); ++i) {
   switch (tuneRowKind(i)) {
   case TuneMode: { std::vector<std::string> names; for (int m = 0; m < autotune::ModeCount; ++m) names.push_back(autotune::modeShort(m)); rows.push_back({"Mode", autotune::modeHint(tuneMode), 0, names, tuneMode, true, ""}); break; }
   case TuneCustom: rows.push_back({"Custom rules", std::string("Picture at least ") + (quality ? quality->names[size_t(std::min(prefs.minQuality, int(quality->names.size()) - 1))] : std::string("(any)")) + (prefs.allowRewindOff ? ", rewind may go off" : ", rewind stays on") + ", keep " + std::to_string(prefs.minSpeed) + "%", 2, {}, 0, true, "Edit"}); break;
   case TuneRun: rows.push_back({"Run AutoTune", !why.empty() ? why : knobs.empty() ? "Measures how this game runs now; this emulator has no options to vary here" : "Tests " + std::to_string(tests) + " settings from this moment. Your saves aren't touched.", 2, {}, 0, why.empty(), "Run"}); break;
   case TuneUse: rows.push_back({"Use recommended settings", useSub, 2, {}, 0, best >= 0, "Use"}); break;
   case TuneReset: rows.push_back({"Reset to usual settings", profile.valid ? "Active now: " + autotune::describe(profile.settings, autotune::knobsFor(platform)) : "This game uses the emulator's usual settings", 2, {}, 0, profile.valid, "Reset"}); break;
   case TuneMonitor: rows.push_back({"While playing", monitorMode == 0 ? "No speed watch" : monitorMode == 1 ? "Tells you if the game keeps running slowly" : "Turns rewind off if the game keeps running slowly (the only safe live change)", 0, {"Off", "Suggest", "Adjust"}, monitorMode, true, ""}); break;
   case TuneDevice: rows.push_back({"This device", "Processor, graphics, memory, screen and battery", 2, {}, 0, true, "Show"}); break;
   }
  }
 }
 int ry = y;
 for (size_t i = 0; i < rows.size(); ++i) {
  auto& d = rows[i];
  bool sel = paneFocus && row == int(i);
  int rh = 48, rad = p.radius(12);
  if (sel) p.cursor(x, ry, w, rh, rad, t.bg);
  else p.shadow(x, ry, w, rh, rad, 1);
  p.round(x, ry, w, rh, rad, t.surf);
  int controlW = 0;
  if (d.kind == 0) { controlW = 12; for (auto& o : d.options) controlW += p.measure(o, 15, ui::Bold) + 30; segment(x, ry + 4, w - 12, d.options, d.value, sel); }
  else if (d.kind == 1) { controlW = 76; toggle(x + w - 76, ry + 8, d.value != 0); }
  else {
   controlW = p.measure(d.action, 15, ui::Bold) + 40;
   p.round(x + w - controlW - 4, ry + 8, controlW - 12, 32, 16, d.enabled ? (sel ? t.acc : t.surf2) : t.surf2);
   p.text(d.action, x + w - controlW - 4, ry + 16, 15, d.enabled ? (sel ? t.accText : t.text) : t.muted, ui::Bold, controlW - 12, ui::AlignCenter);
  }
  p.text(d.label, x + 18, ry + 5, 16, d.enabled ? t.text : t.muted, ui::Bold, w - controlW - 40);
  p.text(d.sub, x + 18, ry + 27, 13, t.muted, ui::Medium, w - controlW - 40);
  ry += rh + 6;
 }
 if (tuneView == 1) {
  p.paragraph("AutoTune picks the sharpest picture that follows these rules and still keeps up. If nothing does, it shows the fastest setting it found and says so.", x, ry + 8, 14, t.muted, w, 20, 3);
  return;
 }
 // Results: measured on this device, never estimated.
 int bottom = y + h;
 ry += 4;
 const auto& profile = opt.launch.profile;
 auto stale = autotune::staleReasons(profile, opt.coreId, "");
 if (!stale.empty()) { p.text("Profile is stale: " + stale.front() + ". Run AutoTune again.", x, ry, 14, warn, ui::Bold, w); ry += 22; }
 if (tuneResults.empty()) {
  p.paragraph("Not tuned on this device yet. Each test loads this moment, lets the game warm up (first shader compiles are not counted), then measures 10 seconds: frames per second, the slowest 1%, game speed, time per frame and memory.", x, ry, 14, t.muted, w, 20, 4);
  return;
 }
 int done = 0;
 for (auto& r : tuneResults) done += r.status == 1;
 std::string head = tuneStatus == "cancelled" ? "Stopped: " + std::to_string(done) + " of " + std::to_string(tuneResults.size()) + " tests measured" : std::to_string(done) + " of " + std::to_string(tuneResults.size()) + " tests measured on this device";
 p.text(head, x, ry, 14, t.text, ui::Heavy, w);
 ry += 22;
 int cols[] = {x, x + w - 400, x + w - 320, x + w - 240, x + w - 150, x + w - 64};
 const char* names[] = {"Setting", "Speed", "Avg fps", "1% low", "ms/frame", "Hitches"};
 for (int c = 0; c < 6; ++c) p.text(names[c], cols[c], ry, 12, t.muted, ui::Bold, c ? 90 : w - 410);
 ry += 18;
 int lineH = 19;
 int fit = std::max(1, (bottom - ry - 22) / lineH);
 // The recommended test always shows, then the others in test order.
 std::vector<int> order;
 if (best >= 0) order.push_back(best);
 for (size_t i = 0; i < tuneResults.size(); ++i) if (int(i) != best) order.push_back(int(i));
 if (int(order.size()) > fit) order.resize(size_t(fit));
 std::sort(order.begin(), order.end());
 for (int i : order) {
  const auto& r = tuneResults[size_t(i)];
  bool rec = i == best;
  SDL_Color ink = rec ? t.acc : r.status == 1 ? t.text : t.muted;
  std::string label = autotune::describe(r.config, knobs) + (r.config == tuneBefore ? " (before)" : "");
  p.text((rec ? "\xE2\x97\x8F " : "") + label, cols[0], ry, 14, ink, rec ? ui::Heavy : ui::Bold, w - 410);
  if (r.status == 1) {
   p.text(std::to_string(int(r.speed + .5)) + "%", cols[1], ry, 14, ink, ui::Bold, 80);
   p.text(fixed1(r.avgFps), cols[2], ry, 14, ink, ui::Bold, 80);
   p.text(r.lowFps > 0 ? fixed1(r.lowFps) : "-", cols[3], ry, 14, ink, ui::Bold, 80);
   p.text(r.frameMs >= 0 ? fixed2(r.frameMs) : "unknown", cols[4], ry, 14, ink, ui::Bold, 90);
   p.text(std::to_string(r.hitches), cols[5], ry, 14, ink, ui::Bold, 60);
  } else p.text(r.status == 0 ? std::string("Not run") : r.note, cols[1], ry, 13, t.muted, ui::Medium, w - (cols[1] - x));
  ry += lineH;
 }
 // Before and after, both measured.
 const autotune::Result* before = nullptr;
 for (auto& r : tuneResults) if (r.config == tuneBefore && r.status == 1) before = &r;
 if (best >= 0 && ry + 18 <= bottom + 6) {
  const auto& a = tuneResults[size_t(best)];
  std::string ram = a.ramMb >= 0 ? ", " + std::to_string(int(a.ramMb + .5)) + " MB" : "";
  std::string line = before ? "Before " + std::to_string(int(before->speed + .5)) + "% / " + fixed2(before->frameMs) + " ms \xE2\x86\x92 recommended " + std::to_string(int(a.speed + .5)) + "% / " + fixed2(a.frameMs) + " ms" + ram
                            : "Recommended: " + std::to_string(int(a.speed + .5)) + "% speed, " + fixed2(a.frameMs) + " ms per frame" + ram;
  if (!keptUp) line = "Nothing kept full speed here. " + line;
  p.text(line, x, ry + 2, 13, keptUp ? t.muted : warn, ui::Bold, w);
 }
}
