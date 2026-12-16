// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <string>
#include <vector>
// New consoles are added at the end: the number is passed to the emulators and stored.
enum class Platform { Unknown=-1,GBA=0,GB,GBC,NES,SNES,Genesis,MasterSystem,GameGear,DS,DSi /* removed in 0.5.29; the number is kept for saved data */,N64,N3DS,SegaCD,PS1,PSP,GameCube,Wii,PS2,WiiU };
struct PlatformInfo {Platform id;const char* slug;const char* name;const char* shortName;const char* core;};
const std::vector<PlatformInfo>& platforms();
const PlatformInfo& platformInfo(Platform platform);
Platform detectPlatform(const std::string& path);
std::vector<std::string> scanLibrary(const std::string& root);
// Desktop: extra game folders listed in <root>game-folders.txt (scanned with roms/).
std::vector<std::string> extraGameFolders(const std::string& root);
// Adds a folder to game-folders.txt. False when it is not a folder, is already listed or is inside roms/.
bool addGameFolder(const std::string& root, const std::string& folder);
// Dekopon's ROM folders (default roms/ plus roms_dir/roms_dir_2 from its config.ini).
std::vector<std::string> dekoponRomFolders(const std::string& dekoponRoot);
// True when two game files are copies of each other. Files above fullCompareLimit are
// compared at evenly spread sample blocks instead of in full (multi-GB 3DS games).
bool sameRomContent(const std::string& a, const std::string& b, std::uintmax_t fullCompareLimit);
// libretro-thumbnails repository holding this console's box art; nullptr when none.
const char* thumbnailRepository(Platform p);
std::vector<std::string> filterLibrary(const std::vector<std::string>& all,int category);
std::string gameSavePrefix(const std::string& root,const std::string& game);
// Players (Settings > Library > Player): up to four people sharing a console, each with their
// own saves, save states, play history, favourites and achievements. Player 1 keeps the
// original folders, so nothing ever moves; players 2-4 keep theirs in profiles/player<n>/.
constexpr int maxPlayers=4;
int activePlayer(const std::string& root);                 // 0..3, from profiles/active.txt
bool setActivePlayer(const std::string& root,int player);
std::string playerRoot(const std::string& root,int player); // root for player 1
std::string profileRoot(const std::string& root);           // the active player's playerRoot
std::string playerName(int player);                         // "Player 1"..
// gameSavePrefix for a given player's folder (saveRoot from playerRoot).
std::string gameSavePrefixIn(const std::string& root,const std::string& saveRoot,const std::string& game);
bool isDualScreen(Platform platform);
// Consoles that need full-memory application mode (not the album applet).
bool needsFullMemory(Platform platform);
