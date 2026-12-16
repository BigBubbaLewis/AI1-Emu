// SPDX-License-Identifier: MIT - AI1 Emu contributors, 2026.
// Switch game shortcut (game_shortcut.h): a tiny NRO that opens AI1 Emu straight into one game.
// AI1 Emu copies this program once per game to sdmc:/switch/ai1emu-<name>/ai1emu-<name>.nro,
// with the game's name in its title, and writes the game's path next to it in a .game file.
// Run from the Homebrew Menu (or from an NRO forwarder pointing at it), it reads that file and
// asks the loader to start AI1Emu.nro with --play "<game>". It changes nothing else.
#include <switch.h>
#include <cstdio>
#include <cstring>
#include <string>

static const char* const app = "sdmc:/switch/ai1emu/AI1Emu.nro";

static void showError(const char* text) {
 consoleInit(nullptr);
 padConfigureInput(1, HidNpadStyleSet_NpadStandard);
 PadState pad;
 padInitializeDefault(&pad);
 std::printf("\n  AI1 Emu game shortcut\n\n  %s\n\n  Press + to close.\n", text);
 consoleUpdate(nullptr);
 while (appletMainLoop()) {
  padUpdate(&pad);
  if (padGetButtonsDown(&pad) & HidNpadButton_Plus) break;
  consoleUpdate(nullptr);
 }
 consoleExit(nullptr);
}

int main(int argc, char** argv) {
 std::string self = argc > 0 && argv[0] ? argv[0] : "";
 if (!self.empty() && self.rfind("sdmc:", 0) != 0 && self[0] == '/') self = "sdmc:" + self; // some forwarders omit the device
 size_t dot = self.rfind(".nro");
 if (dot == std::string::npos) { showError("Could not tell where this shortcut is. Start it from the Homebrew Menu."); return 0; }
 std::string gameFile = self.substr(0, dot) + ".game";
 FILE* f = std::fopen(gameFile.c_str(), "rb");
 char buf[1024] = {0};
 size_t n = f ? std::fread(buf, 1, sizeof(buf) - 1, f) : 0;
 if (f) std::fclose(f);
 std::string game(buf, n);
 while (!game.empty() && (game.back() == '\n' || game.back() == '\r')) game.pop_back();
 if (game.empty()) { showError("This shortcut's .game file is missing. Make the shortcut again in AI1 Emu."); return 0; }
 FILE* check = std::fopen(app, "rb");
 if (!check) { showError("AI1 Emu is not at sdmc:/switch/ai1emu/AI1Emu.nro."); return 0; }
 std::fclose(check);
 if (!envHasNextLoad()) { showError("This loader cannot start AI1 Emu. Use the Homebrew Menu in application mode (hold R on a game)."); return 0; }
 std::string args = std::string(app) + " --play \"" + game + "\"";
 envSetNextLoad(app, args.c_str());
 return 0;
}
