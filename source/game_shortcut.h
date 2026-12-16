// SPDX-License-Identifier: MIT - AI1 Emu contributors, 2026.
// Game shortcuts ("forwarders"): open AI1 Emu straight into one game from outside it.
// Every shortcut points at the original game file (nothing is copied) and starts the game
// through AI1 Emu's own launch option, so the usual emulator, settings, AutoTune profile,
// Wi-Fi save check and play-time tracking all apply.
//
//   Windows  a .lnk on the desktop and in the Start menu ("AI1 Emu" folder):
//            AI1Emu.exe --play "<game>", with the cover as its icon (shortcuts/icons/*.ico).
//   Linux    a .desktop entry in the applications menu and on the desktop:
//            <app>/ai1emu --play "<game>", with the cover as its icon (shortcuts/icons/*.png).
//   Android  a pinned home-screen shortcut (the launcher asks first; Android 8 or newer).
//   Switch   a small launcher NRO per game in sdmc:/switch/ai1emu-<name>/, listed in the
//            Homebrew Menu under the game's name. It starts AI1Emu.nro with --play. An NRO
//            forwarder tool can point a HOME menu icon at it; AI1 Emu itself never installs
//            anything outside the SD card's switch folder.
#pragma once
#include <string>
#include <vector>

namespace shortcut {
struct Request {
 std::string root;   // AI1 Emu data folder
 std::string game;   // the game file
 std::string title;  // shown name
 std::string cover;  // cover picture without extension (as GameSession has it), may be ""
};
// Creates the shortcut. Returns true on success; message says what happened either way.
bool create(const Request& r, std::string& message);
// Where shortcuts go on this platform, for the menu page.
std::string where();
// A name that is safe as a file name on every platform ("Pokemon: Red" -> "Pokemon - Red").
std::string safeName(const std::string& title);

// Shared helpers (tested on the host).
// The cover scaled to fit an n x n square (centred, transparent edges), RGBA; empty when the
// picture cannot be read.
std::vector<unsigned char> squareIcon(const std::string& coverWithoutExt, int n);
// A PNG file (8-bit RGBA). False when it could not be written.
bool writePng(const std::string& path, const unsigned char* rgba, int w, int h);
std::vector<unsigned char> pngBytes(const unsigned char* rgba, int w, int h);
// A Windows .ico holding one PNG image.
bool writeIco(const std::string& path, const unsigned char* rgba, int n);
// Switch: a launcher NRO made from the stub, with the game's name in its NACP (every
// language). Empty when the stub is not a valid NRO with assets.
std::vector<unsigned char> launcherNro(const std::vector<unsigned char>& stub, const std::string& title);
} // namespace shortcut
