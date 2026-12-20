// SPDX-License-Identifier: MIT - AI1 Emu contributors, 2026.
// v0.5 persistent data shared by the library and every emulator runner:
// settings, themes, favourites, play history, cheats and save-state slots.
// Everything is a small text file under the data root, so it survives updates.
#pragma once
#include "ui_kit.h"
#include <array>
#include <cstdint>
#include <ctime>
#include <map>
#include <set>
#include <string>
#include <vector>

// ------------------------------------------------------------------ settings
// Gameplay options can be set for all games or overridden for one game.
struct GameplaySettings {
 int ffSpeed = 1;      // index into fastForwardSpeeds(): 1.5x, 2x, 3x, 4x
 bool ffToggle = false; // false: hold the button, true: press to toggle
 bool rewind = true;
 int screen = 0;       // 0 fit, 1 pixel perfect, 2 stretch
 int look = 0;         // 0 sharp, 1 smooth, 2 LCD grid, 3 CRT lines, 4 crisp (even sharp pixels)
 bool muteFastForward = true;
 int volume = 3;       // 0 mute, 1 50%, 2 75%, 3 100%
 bool boost = false;   // raise the CPU clock while playing (more heat and battery use)
 bool dsThreaded = true; // DS: draw 3D on a second CPU core (applies when the game starts)
 bool stats = false;   // speed overlay: frames per second and game speed while playing
 // Button remapping: for each of the game's buttons (in remapButtonName order), the index of
 // the player's button that presses it. {0..9} is the normal layout.
 std::array<unsigned char, 10> buttons{{0, 1, 2, 3, 4, 5, 6, 7, 8, 9}};
};
// The ten buttons that can be remapped: A B X Y L R ZL ZR + -. Index i is pad:: bit i.
constexpr int remapButtonCount = 10;
const char* remapButtonName(int index);   // "A", "B", ..., "ZR", "+", "-"
int remapButtonIndex(const std::string& name); // -1 when it is not one of the ten
bool buttonsRemapped(const GameplaySettings& g);
// Applies the remapping to Switch-layout button bits (HidNpadButton: A=0 B=1 X=2 Y=3 L=6 R=7
// ZL=8 ZR=9 Plus=10 Minus=11, the same on every platform). Other bits pass through unchanged.
uint64_t remapButtons(const GameplaySettings& g, uint64_t held);
// Gives the game's button `target` to the player's button `source`; whichever game button
// had `source` before takes `target`'s old button, so every button still does one thing.
void assignButton(GameplaySettings& g, int target, int source);
const float* fastForwardSpeeds(); // 4 entries
const char* fastForwardLabel(int index);
float volumeScale(int volume);
// Game / music balance (0..10), like a party chat slider: 5 plays both at full volume, lower
// values turn the music down, higher values turn the game down.
float gameMixScale(int mix);
float musicMixScale(int mix);
std::string musicMixLabel(int mix); // "Game 100% \u00b7 Music 60%", "Game only", ...

struct AppSettings {
 std::string theme = "white";  // preset id or "custom"
 std::string accent;           // optional "#RRGGBB" override
 int font = 0;                 // ui::FontFamily
 int corners = 1;              // 0 square, 1 soft, 2 round
 bool wallpaper = false;       // use themes/wallpaper.png|jpg as the background
 int sort = 0;                 // 0 recently played, 1 A-Z, 2 Z-A, 3 most played
 bool tipShown = false;        // first-game "open the menu" tip
#ifdef __ANDROID__
 int homeStyle = 1;            // 0 classic, 1 big picture (large covers, game art fills the screen)
#else
 int homeStyle = 0;
#endif
 bool lanShare = false;        // PC: share the library's games on the home network (lan_share.h)
 bool wifiHintShown = false;   // PC: the one-time "share on home Wi-Fi" hint has been shown
 bool noticeShown = false;     // the first-run "no games included, play games you own" notice
 // Settings > Sound
 bool uiSounds = false;        // menu sounds, made in code (ui_sound.h)
 int uiSoundVolume = 1;        // 0 low, 1 medium, 2 high
 // Music tab (Settings > Sound before 0.5.31)
 bool music = false;           // background music: the player's own songs in themes/music/
 int musicVolume = 1;
 bool musicInGame = false;     // keep the music playing in games, mixed into the game's sound
 int musicMix = 5;             // game / music balance, 0 (game only) .. 10 (music only); 5 both full
 // Settings > Display
 int background = 0;           // 0 theme colour, 1 my picture, 2 slideshow (themes/wallpapers/), 3 game art
 int backgroundDim = 1;        // 0 none, 1 light, 2 medium, 3 strong: shade over pictures
 bool backgroundBlur = false;  // softens pictures behind the menus
 int textSize = 0;             // 0 normal, 1 large, 2 larger
 bool highContrast = false;    // stronger text and outlines
 bool reduceMotion = false;    // no sliding or fading
 bool syncExtras = true;       // devices: songs and the look come and go with the PC (lan_share.h)
 GameplaySettings gameplay;
};
std::string settingsPath(const std::string& root);
AppSettings loadSettings(const std::string& root);
bool saveSettings(const std::string& root, const AppSettings& s);
// Per-game gameplay overrides live next to the save files: <prefix>.options
bool hasGameOverrides(const std::string& prefix);
GameplaySettings loadGameplay(const std::string& root, const std::string& prefix);
bool saveGameOverrides(const std::string& prefix, const GameplaySettings& g);
void clearGameOverrides(const std::string& prefix);
// Keeps up to 10 dated copies of a game's battery save in <prefix>.backups/
// (e.g. 2026-12-07_154500.sav); skipped when the save has not changed. Called when a game closes.
void backupSave(const std::string& prefix);

// Resolved theme for the current settings (preset + custom accent).
ui::Theme resolveTheme(const AppSettings& s);
// "Save my theme": writes themes/my-theme.theme and makes it selectable.
bool saveCustomTheme(const std::string& root, const AppSettings& s);
bool loadCustomTheme(const std::string& root, AppSettings& s);
// Shared themes: every *.theme file in themes/ ("My theme" first, at most 4). A theme
// file is shared by copying it into someone else's themes folder.
std::vector<std::string> themeFiles(const std::string& root);
bool loadThemeFile(const std::string& path, AppSettings& s);
std::string themeFileName(const std::string& path); // its name= line, or the file name
std::string wallpaperPath(const std::string& root); // without extension

// ------------------------------------------------------------------ library data
struct PlayRecord { long long lastPlayed = 0; long long seconds = 0; };
std::map<std::string, PlayRecord> loadHistory(const std::string& root);
// Adds a finished play session (called by the runners when a game closes).
void recordSession(const std::string& root, const std::string& game, long long started, long long seconds);
std::set<std::string> loadFavorites(const std::string& root);
bool saveFavorites(const std::string& root, const std::set<std::string>& favorites);

std::string formatPlaytime(long long seconds, bool shortForm = false);
std::string formatWhen(long long stamp, std::time_t now);

// ------------------------------------------------------------------ cheats
struct Cheat { std::string description, code; bool enabled = false; };
std::string cheatPath(const std::string& root, const std::string& game);
std::vector<Cheat> loadCheats(const std::string& file);
bool saveCheats(const std::string& file, const std::vector<Cheat>& cheats);
std::vector<std::string> cheatFilesFor(const std::string& root, const std::string& game);

// ------------------------------------------------------------------ save slots
// Slot 0 is the automatic save made on quit; slot 1 is the existing quick state
// (".state", so v0.4 states keep working); slots 2-5 are extra manual slots.
constexpr int slotCount = 6;
std::string slotStatePath(const std::string& prefix, int slot);
std::string slotThumbPath(const std::string& prefix, int slot);
long long slotTime(const std::string& prefix, int slot); // 0 when empty
int usedSlots(const std::string& prefix);
