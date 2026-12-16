// SPDX-License-Identifier: MIT - AI1 Emu contributors, 2026.
// Everything that happens around a running game, shared by all emulator runners:
// the in-game menu, save-state slots with pictures, rewind, fast forward, cheats,
// display options, volume, on-screen messages and play-time tracking.
// It only uses SDL and the libretro entry points passed in, so the desktop
// preview can drive it too.
#pragma once
#include "app_data.h"
#include "autotune.h"
#include "online_cheats.h"
#include "platform_library.h"
#include "ui_kit.h"
#include <SDL.h>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

struct CoreHooks {
 std::function<size_t()> serializeSize;
 std::function<bool(void*, size_t)> serialize;
 std::function<bool(const void*, size_t)> unserialize;
 std::function<void()> reset;
 std::function<void()> cheatReset;
 std::function<void(unsigned, bool, const char*)> cheatSet;
 // Optional: provide the current picture when the runner cannot use captureFrame (N64).
 std::function<bool(std::vector<Uint32>& argb, int& w, int& h)> grabFrame;
 // Optional: replaces the game's save with this file (backing up the old one) and restarts the game.
 std::function<void(const std::string& file)> importSave;
};

struct SessionOptions {
 bool states = true, rewind = true, cheats = true, screenModes = true, looks = true;
 bool dualScreen = false, n64 = false;
 bool psp = false; // PSP (PPSSPP): OpenGL picture like N64, one analog stick
 bool hotkeys = true; // stick-click fast forward / rewind (off for DS: sticks drive the touch cursor)
 bool triggerButtons = false; // ZL/ZR are game buttons (PS1 L2/R2): quick save/load need Minus held, as on N64
 std::vector<std::pair<unsigned, std::string>> gameButtons; // console button names from the emulator (input_descriptors.h)
 std::string statesNote, cheatsNote;
 int* dsLayout = nullptr; // DS screen layout, changed from the Display page
 std::function<void(bool)> setBoost; // runner-provided CPU clock switch (Switch only)
 // AI1 AutoTune (autotune.h). Runners that can start themselves again for each test set
 // autotune; the others show the page greyed out with autotuneNote.
 bool autotune = false;
 std::string autotuneNote = "AutoTune isn't available for this console yet.";
 autotune::Launch launch;   // from autotune::prepareLaunch, done before the game loaded
 std::string coreId;        // "<core name> <core version>": a profile from another version is stale
 double coreFps = 60;       // the game's own frame rate
 double warmupSeconds = 3;  // longer for OpenGL cores (first shader compiles)
 std::map<std::string, std::vector<std::string>> declared;   // core options the core declared, with their values
 std::function<std::string(const std::string&)> optionValue; // the value a core option has now
 std::string glRenderer, glVersion; // OpenGL runners: the driver's own names
};

class GameSession {
public:
 GameSession(SDL_Renderer* renderer, std::string root, std::string game, Platform platform, std::string prefix,
             std::string coverPath, CoreHooks hooks, SessionOptions options);
 ~GameSession();

 // Call once per loop with Switch buttons mapped to pad:: bits. Returns false when the player chose to quit.
 bool update(uint32_t held, uint32_t down, bool cornerTap = false);
 bool menuOpen() const { return open; }
 // Number of emulated frames to run this loop (0 while paused). Present only the last one.
 int framesThisLoop();
 bool rewinding() const { return rewindActive; }
 bool fastForward() const { return ffActive; }
 // Once per emulated frame: rewind snapshots and timing. emuMs: time spent inside the
 // emulator for this frame (AutoTune tests and the speed watch use it); -1 when unknown.
 void afterFrame(double emuMs = -1);

 // AI1 AutoTune. While a test runs the game gets no input and nothing is saved: runners skip
 // writing the battery save, "last played" and save backups when savesAllowed() is false.
 bool benchmarking() const { return opt.launch.bench; }
 bool savesAllowed() const { return !opt.launch.bench; }
 // Test or return-from-test launches: loads the AutoTune starting point (and, when returning,
 // opens the results). Returns false for ordinary launches, so the runner resumes as usual.
 bool autotuneStart();
 // Not empty: start the runner again with this mode (autotune::requestRelaunch / chainload).
 const std::string& relaunchMode() const { return relaunch; }
 // The test card (configuration, progress, live numbers). N64/PSP draw it into their corner
 // overlay; returns its height. Width 470.
 int drawBenchCard(int x, int y);

 // Video helpers for runners that draw with SDL.
 void captureFrame(const void* data, unsigned w, unsigned h, size_t pitch, unsigned pixelFormat);
 SDL_Rect gameRect(int w, int h, double aspect) const;
 SDL_ScaleMode scaleMode() const;
 void drawLook(const SDL_Rect& dst, int sourceHeight);
 void drawOverlay(); // messages over the running game
 // Draws the whole paused screen: the game picture (via the callback), the menu and dialogs.
 void drawMenu(const std::function<void()>& drawGame);
 // Test hook: opens the menu on the page with this name (case-insensitive), e.g. "controls".
 bool openMenuOn(const std::string& page);

 float audioScale() const; // 0 mutes
 // Music in games (Settings > Sound): true while the player's music is being mixed in.
 bool musicPlaying() const;
 // The game's sound as it should be queued: volume and the game / music balance applied, and
 // the music mixed in. Returns `in` when nothing changes, otherwise scratch's data.
 const int16_t* mixAudio(const int16_t* in, size_t frames, unsigned rate, std::vector<int16_t>& scratch);
 // Saves the automatic slot and play time. Safe to call more than once.
 void finish(bool autoSave);
 bool loadSlot(int slot, bool silent = false);
 bool saveSlot(int slot, bool silent = false);
 void toast(const std::string& message, ui::Icon icon = ui::Icon::Check);
 const GameplaySettings& gameplay() const { return settings; }
 ui::Painter& painter() { return *paint; }

private:
 SDL_Renderer* r;
 std::unique_ptr<ui::Painter> paint;
 std::string root, game, prefix, title, coverFile;
 Platform platform;
 CoreHooks hooks;
 SessionOptions opt;
 AppSettings app;
 bool gameMusic = false; // the music is mixed into this game's sound
 void setGameMusic(bool on);
 GameplaySettings settings;
 bool perGame = false;
 std::vector<Cheat> cheats;
 std::string cheatFile;

 bool open = false, quitRequested = false, finished = false;
 int item = 0, row = 0;          // main list item and row inside the right pane
 bool paneFocus = false;
 int confirm = 0;                // pending dialog (see .cpp)
 int confirmSlot = 0;
 bool browsingFiles = false, browsingOnline = false;
 OnlineCheats onlineCheats;
 OnlineCheats::Phase cheatPhase = OnlineCheats::Idle;
 std::vector<CheatCandidate> onlineChoices;
 void pollCheats();
 std::vector<std::string> files;
 // Import save page
 std::vector<std::string> importFiles;
 // Earlier saves of this game, newest first, listed before importFiles: copies kept when the
 // game closed or before an import (<prefix>.backups) and saves Wi-Fi sync replaced
 // (saves/wifi-backups/<date>/<console>_<file>/save.sav).
 struct Backup { std::string path; long long time = 0; bool wifi = false, same = false; };
 std::vector<Backup> backups;
 std::string importPath, importName;
 int importPickerRows = 0; // 1 on Android: the system file picker row
 bool pickingFile = false;
 std::string importFolder() const;
 void refreshImports();
 bool settingsDirty = false;
 // Controls page: remapping. Waiting for the button to use for game button remapListening.
 int remapListening = -1;
 Uint64 remapUntil = 0;
 std::vector<std::pair<int, std::string>> remapTargets() const; // (remap index, the game's name for it)
 int controlsLeadRows() const; // D-pad and stick rows shown before the remappable buttons
 bool triggersRemapped() const; // ZL or ZR now plays a game button, so quick save/load need Minus
 void controlsNavigate(uint32_t down);

 // play time
 long long started = 0;
 Uint64 playMs = 0, lastTick = 0;

 // fast forward / rewind
 bool ffActive = false, ffHeldPrev = false;
 uint32_t touchPrev = 0; // Android shortcut row, last loop
 float ffAccumulator = 0;
 bool rewindActive = false;
 std::deque<std::vector<unsigned char>> rewindBuffer;
 size_t rewindBytes = 0, rewindLimit = 48u * 1024 * 1024;
 unsigned frameCounter = 0, rewindInterval = 4;
 std::vector<unsigned char> rewindScratch;
 std::vector<char> undoState;

 // last frame for thumbnails
 std::vector<unsigned char> frameData;
 unsigned frameW = 0, frameH = 0, framePixel = 0;
 size_t framePitch = 0;

 // messages
 std::string toastText;
 ui::Icon toastIcon = ui::Icon::Check;
 Uint64 toastUntil = 0, tipUntil = 0;

 // AI1 AutoTune
 std::vector<autotune::Knob> knobs; // what this core offers (filtered by what it declared)
 autotune::Meter meter;
 autotune::Monitor monitor;
 std::string relaunch;
 bool benchDone = false, rewindOverridden = false, userRewind = true, monitorSpoke = false;
 int tuneMode = autotune::Balanced, tuneView = 0, monitorMode = 1; // view: 0 main, 1 custom rules, 2 this device
 autotune::CustomPrefs prefs;
 std::vector<autotune::Result> tuneResults; // the last run's tests (from this launch or the profile)
 autotune::Config tuneBefore;               // the configuration in use when that run started
 double tuneFps = 60;
 std::string tuneStatus;                    // "done", "cancelled" or "" (results from the saved profile)
 HardwareInfo hw;
 bool hwRead = false;
 Uint64 monStart = 0;
 int monFrames = 0;
 autotune::Config currentConfig() const;
 std::string tuneUnavailable() const;       // why Run AutoTune is greyed out, or ""
 int tuneRowCount() const;
 int tuneRowKind(int index) const;          // see game_session.cpp (TuneRow)
 int recommended(bool* keptUp = nullptr) const;
 void startAutoTune();
 void finishBench(const autotune::Result& r);
 void cancelBench();
 void applyRecommended();
 void resetTuning();
 void dropTunedKnob(const std::string& key); // the player changed it by hand
 void onStruggle();
 void drawTune(int x, int y, int w, int h);
 void tuneActivate(int direction);

 // cached textures
 struct Pic { SDL_Texture* t = nullptr; int w = 0, h = 0; long long stamp = -1; };
 Pic cover, slotPics[slotCount];

 void openMenu();
 void closeMenu();
 void handleMenu(uint32_t down);
 void activate();
 void adjust(int direction);
 int rowCount() const;
 void saveSettings();
 void applyCheats();
 bool grab(std::vector<Uint32>& argb, int& w, int& h);
 bool writeThumb(const std::string& path, int maxW, int maxH);
 bool takeScreenshot();
 void makeShortcut(); // the in-game menu's Shortcut item (game_shortcut.h)
 bool rewindNoted = false; // achievements: the first rewind of this session was counted
 void captureRewind();
 bool stepRewind();
 Pic& slotPicture(int slot);
 void loadCover();

 void drawList(int x, int y, int w, int h);
 void drawPane(int x, int y, int w, int h);
 void drawSlots(int x, int y, int w, bool loading);
 void drawRows(int x, int y, int w);
 void drawDialog();
 void drawFooter(int x, int y, int w, const std::vector<std::pair<std::string, std::string>>& hints);
 void segment(int x, int y, int w, const std::vector<std::string>& labels, int selected, bool focused);
 void toggle(int x, int y, bool on);
};
