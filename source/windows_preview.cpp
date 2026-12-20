// SPDX-License-Identifier: MIT - AI1 Emu contributors, 2026.
// Desktop preview of the real v0.5 interface (library, in-game menu and on-screen
// messages) using the same SDL2 drawing code as the Switch app. Games are not
// emulated: a generated picture stands in for the game screen.
#ifndef __ANDROID__ // Android starts SDL_main from Java (SDLActivity)
#define SDL_MAIN_HANDLED
#endif
#include <SDL.h>
#include "app_version.h"
#include "autotune.h"
#include "game_database.h"
#include "game_session.h"
#include "keyboard.h"
#include "lan_share.h"
#include "library_ui.h"
#include "ui_sound.h"
#include "achievements.h"
#include "platform_library.h"
#include "runtime_paths.h"
#include "desktop_input.h"
#include "desktop_window.h"
#include "desktop_text_entry.h"
#include "desktop_folder_picker.h"
#include "android_glue.h"
#ifdef AI1EMU_DESKTOP_NETWORK
#include "cover_fetch.h"
#endif
#if defined(AI1EMU_DESKTOP_NETWORK) && !defined(__ANDROID__)
#include "desktop_update.h"
#define AI1EMU_SELF_UPDATE 1
#endif
#include <functional>
#include <algorithm>
// Real emulation through runner programs: always on Linux; on Windows when built with
// AI1EMU_WINDOWS_GAMES (scripts/build-windows-desktop.sh). Without it the Windows build
// stays the interface-only preview with a generated game picture.
#if defined(__linux__) || (defined(_WIN32) && defined(AI1EMU_WINDOWS_GAMES))
#define AI1EMU_DESKTOP_GAMES 1
#include <fstream>
#endif
#ifdef __linux__
#include <cerrno>
#include <sys/wait.h>
#include <unistd.h>
#endif
#if defined(_WIN32) && defined(AI1EMU_DESKTOP_GAMES)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <cstring>
#include <filesystem>
#include <memory>
#include <vector>
namespace fs = std::filesystem;

static bool screenshot(SDL_Renderer* r, const std::string& name) {
 SDL_Surface* s = SDL_CreateRGBSurfaceWithFormat(0, 1280, 720, 32, SDL_PIXELFORMAT_ARGB8888);
 if (!s) return false;
 bool ok = SDL_RenderReadPixels(r, nullptr, s->format->format, s->pixels, s->pitch) == 0 && SDL_SaveBMP(s, name.c_str()) == 0;
 SDL_FreeSurface(s);
 return ok;
}

static uint32_t keyboardPad() {
 const Uint8* k = SDL_GetKeyboardState(nullptr);
 uint32_t bits = 0;
 const std::pair<SDL_Scancode, uint32_t> keys[] = {
  {SDL_SCANCODE_A, pad::A}, {SDL_SCANCODE_RETURN, pad::A}, {SDL_SCANCODE_B, pad::B}, {SDL_SCANCODE_ESCAPE, pad::B}, {SDL_SCANCODE_X, pad::X}, {SDL_SCANCODE_Y, pad::Y},
  {SDL_SCANCODE_Q, pad::L}, {SDL_SCANCODE_E, pad::R}, {SDL_SCANCODE_1, pad::ZL}, {SDL_SCANCODE_2, pad::ZR}, {SDL_SCANCODE_EQUALS, pad::Plus}, {SDL_SCANCODE_MINUS, pad::Minus},
  {SDL_SCANCODE_UP, pad::Up}, {SDL_SCANCODE_DOWN, pad::Down}, {SDL_SCANCODE_LEFT, pad::Left}, {SDL_SCANCODE_RIGHT, pad::Right}, {SDL_SCANCODE_3, pad::LStick}, {SDL_SCANCODE_4, pad::RStick},
  {SDL_SCANCODE_AC_BACK, pad::B}}; // Android Back
 for (auto& key : keys) if (k[key.first]) bits |= key.second;
 return bits;
}

// What the "Playing in ..." screen asks of a separate emulator app while it runs.
enum ExternalAction { ExternalNone = 0, ExternalShow = 1, ExternalClose = 2 };

#if defined(__ANDROID__)
// Android: each console's runner is a library in the APK (librunner_<core>.so, core_runner.cpp
// linked with one core) started in GameActivity, a separate process. The library waits for it
// as it waits for a runner program on PC.
static std::string runnerFor(Platform platform) {
 std::string core = platformInfo(platform).core;
 if (core.empty()) core = "mgba"; // GBA / GB / GBC run in-process on Switch
 if (core.size() > 4 && core.compare(core.size() - 4, 4, ".nro") == 0) core.resize(core.size() - 4);
 for (char& c : core) if (c == '-') c = '_';
 std::string name = "runner_" + core;
 if (platform == Platform::N3DS) name = "runner_azahar"; // Azahar's Android core (3DS runs in Dekopon on Switch)
 return android::hasRunner(name) ? name : std::string();
}
static std::string bundledApp(const char*, const char*) { return {}; }
static bool runRunner(const std::string& runner, const std::vector<std::string>& args, int* exitCode = nullptr, const std::function<int()>& tick = {}) {
 if (!android::startGame(runner, args)) return false;
 // The library is paused while the game's activity is in front; SDL_PumpEvents waits for it
 // to come back. The game's process has ended (or is ending) by then.
 SDL_Delay(300);
 while (android::gameRunning()) {
  SDL_PumpEvents();
  if (tick) tick();
  SDL_Delay(50);
 }
 if (exitCode) *exitCode = 0;
 return true;
}
#elif defined(__linux__)
// Linux: real emulation. Each console's emulator is a separate runner program in
// <app>/cores/ (as on Switch, cores with different licenses are never linked
// together). The library hides its window, runs the runner with the Switch argument
// list "<game> <data root> <platform> <play|resume> <cover>" and waits for it.
static std::string runnerFor(Platform platform) {
 std::error_code ec;
 auto exe = fs::read_symlink("/proc/self/exe", ec);
 if (ec) return {};
 std::string core = platformInfo(platform).core;
 if (core.empty()) core = "mgba"; // GBA / GB / GBC run in-process on Switch
 if (core.size() > 4 && core.compare(core.size() - 4, 4, ".nro") == 0) core.resize(core.size() - 4);
 auto path = exe.parent_path() / "cores" / core;
 return fs::exists(path, ec) ? path.string() : std::string();
}
// Separate emulator apps (Azahar for 3DS, Dolphin, PCSX2) are bundled unpacked from their
// official AppImages in <app>/<folder> and opened with the game.
static std::string bundledApp(const char* folder, const char*) {
 std::error_code ec;
 auto exe = fs::read_symlink("/proc/self/exe", ec);
 if (ec) return {};
 auto path = exe.parent_path() / folder / "AppRun";
 return fs::exists(path, ec) ? path.string() : std::string();
}
// tick (separate emulator apps): called about 20 times a second while the app runs, to keep the
// library's "Playing in ..." screen drawn. Its answer (ExternalShow / ExternalClose) is ignored
// here: Linux has no portable way to raise or politely close another program's window.
static bool runRunner(const std::string& runner, const std::vector<std::string>& args, int* exitCode = nullptr, const std::function<int()>& tick = {}) {
 pid_t pid = fork();
 if (pid < 0) return false;
 if (pid == 0) {
  std::vector<char*> argv{const_cast<char*>(runner.c_str())};
  for (auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
  argv.push_back(nullptr);
  setenv("AI1EMU_HINTS", ui::keyboardHints ? "keys" : "pad", 1);
  execv(runner.c_str(), argv.data());
  _exit(127);
 }
 int status = 0;
 if (tick) {
  for (;;) {
   pid_t done = waitpid(pid, &status, WNOHANG);
   if (done == pid || (done < 0 && errno != EINTR)) break;
   SDL_PumpEvents();
   tick();
   SDL_Delay(50);
  }
 } else
  while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
 if (exitCode) *exitCode = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
 return true;
}
#elif defined(AI1EMU_DESKTOP_GAMES)
// Windows: the same runner design, with <app>\cores\<core>.exe started by CreateProcess.
static std::wstring widen(const std::string& s) {
 if (s.empty()) return {};
 int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
 std::wstring w(size_t(n), L'\0');
 MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
 return w;
}
static std::string runnerFor(Platform platform) {
 std::wstring buf(32768, L'\0');
 DWORD n = GetModuleFileNameW(nullptr, buf.data(), DWORD(buf.size()));
 if (!n || n >= buf.size()) return {};
 buf.resize(n);
 if (platform == Platform::N3DS) {
  // Azahar's official libretro core (azahar_libretro.dll) played by AI1 Emu's 3DS runner.
  std::error_code ec;
  auto dir = fs::path(buf).parent_path() / "cores";
  return fs::exists(dir / "azahar.exe", ec) && fs::exists(dir / "azahar_libretro.dll", ec) ? (dir / "azahar.exe").u8string() : std::string();
 }
 std::string core = platformInfo(platform).core;
 if (core.empty()) core = "mgba"; // GBA / GB / GBC run in-process on Switch
 if (core.size() > 4 && core.compare(core.size() - 4, 4, ".nro") == 0) core.resize(core.size() - 4);
 std::error_code ec;
 auto path = fs::path(buf).parent_path() / "cores" / (core + ".exe");
 return fs::exists(path, ec) ? path.u8string() : std::string();
}
// Separate emulator apps are bundled in <app>\<folder> and opened with the game: Azahar
// (3DS; its "user" folder there keeps 3DS settings and saves, portable mode), Dolphin and PCSX2.
static std::string bundledApp(const char* folder, const char* program) {
 std::wstring buf(32768, L'\0');
 DWORD n = GetModuleFileNameW(nullptr, buf.data(), DWORD(buf.size()));
 if (!n || n >= buf.size()) return {};
 buf.resize(n);
 std::error_code ec;
 auto path = fs::path(buf).parent_path() / folder / program;
 return fs::exists(path, ec) ? path.u8string() : std::string();
}
// Quotes one argument the way CommandLineToArgvW and the C runtime read it back.
static void appendArgument(std::wstring& line, const std::wstring& arg) {
 if (!line.empty()) line += L' ';
 line += L'"';
 size_t slashes = 0;
 for (wchar_t c : arg) {
  if (c == L'\\') { ++slashes; continue; }
  if (c == L'"') line.append(slashes * 2 + 1, L'\\');
  else line.append(slashes, L'\\');
  slashes = 0;
  line += c;
 }
 line.append(slashes * 2, L'\\');
 line += L'"';
}
// Top-level visible windows that belong to one process (a separate emulator app).
static std::vector<HWND> processWindows(DWORD pid) {
 struct Find { DWORD pid; std::vector<HWND> list; } find{pid, {}};
 EnumWindows([](HWND h, LPARAM p) -> BOOL {
  auto* f = reinterpret_cast<Find*>(p);
  DWORD owner = 0;
  GetWindowThreadProcessId(h, &owner);
  if (owner == f->pid && IsWindowVisible(h) && !GetWindow(h, GW_OWNER)) f->list.push_back(h);
  return TRUE;
 }, reinterpret_cast<LPARAM>(&find));
 return find.list;
}
// tick (separate emulator apps): called about 20 times a second while the app runs, to keep the
// library's "Playing in ..." screen drawn; ExternalShow brings the app's window to the front,
// ExternalClose asks it to close as its own close button would (it may still ask to confirm).
static bool runRunner(const std::string& runner, const std::vector<std::string>& args, int* exitCode = nullptr, const std::function<int()>& tick = {}) {
 std::wstring exe = widen(runner), line;
 appendArgument(line, exe);
 for (auto& a : args) appendArgument(line, widen(a));
 desktop::setEnv("AI1EMU_HINTS", ui::keyboardHints ? "keys" : "pad"); // inherited by the runner
 STARTUPINFOW si{};
 si.cb = sizeof si;
 PROCESS_INFORMATION pi{};
 if (!CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) return false;
 // Keep the (hidden) window responsive to the system while the game runs.
 Uint64 launched = SDL_GetTicks64();
 bool raised = false;
 while (WaitForSingleObject(pi.hProcess, 50) == WAIT_TIMEOUT) {
  SDL_PumpEvents();
  if (!tick) continue;
  int action = tick();
  // The library stays open behind the app: put the app's window in front once it appears.
  if (!raised && SDL_GetTicks64() - launched < 30000) {
   auto wins = processWindows(pi.dwProcessId);
   if (!wins.empty()) { SetForegroundWindow(wins.front()); raised = true; }
  }
  if (action == ExternalShow)
   for (HWND h : processWindows(pi.dwProcessId)) { if (IsIconic(h)) ShowWindow(h, SW_RESTORE); SetForegroundWindow(h); }
  else if (action == ExternalClose) // in front too, so a "Would you like to exit?" question is seen
   for (HWND h : processWindows(pi.dwProcessId)) { if (IsIconic(h)) ShowWindow(h, SW_RESTORE); SetForegroundWindow(h); PostMessageW(h, WM_CLOSE, 0, 0); }
 }
 DWORD code = 0;
 if (exitCode) *exitCode = GetExitCodeProcess(pi.hProcess, &code) ? int(code) : -1;
 CloseHandle(pi.hThread);
 CloseHandle(pi.hProcess);
 return true;
}
#endif

// A small generated top-down scene that stands in for a GBA game picture.
static std::vector<Uint32> fakeFrame(int seed) {
 const int W = 240, H = 160;
 std::vector<Uint32> px(size_t(W) * H);
 unsigned s = unsigned(seed) * 9301u + 49297u;
 auto rnd = [&] { s = (s * 9301u + 49297u) % 233280u; return s / 233280.f; };
 auto rect = [&](int x, int y, int w, int h, Uint32 c) { for (int j = std::max(0, y); j < std::min(H, y + h); ++j) for (int i = std::max(0, x); i < std::min(W, x + w); ++i) px[size_t(j) * W + i] = 0xFF000000u | c; };
 for (int y = 0; y < 10; ++y) for (int x = 0; x < 15; ++x) { rect(x * 16, y * 16, 16, 16, rnd() < .15f ? 0x70C870 : 0x60B860); if (rnd() < .25f) rect(x * 16 + int(rnd() * 12), y * 16 + int(rnd() * 12), 2, 2, 0x88D888); }
 int path = int(rnd() * 4) + 5;
 rect(path * 16, 0, 32, 160, 0xE0C890); rect(0, 96, 240, 32, 0xE0C890);
 rect(176, 0, 64, 48, 0x4890E0);
 for (int i = 0; i < 9; ++i) { int x = int(rnd() * 15), y = int(rnd() * 10); if ((x >= path && x <= path + 1) || y == 6 || y == 7 || (x >= 11 && y < 3)) continue; rect(x * 16 + 2, y * 16, 12, 12, 0x2F7A3A); rect(x * 16 + 2, y * 16 + 8, 12, 4, 0x205A28); rect(x * 16 + 6, y * 16 + 12, 4, 4, 0x704020); }
 rect(32, 16, 64, 48, 0xD8D8E8); rect(28, 10, 72, 14, 0xD04848); rect(56, 48, 10, 16, 0x584030);
 int cx = path * 16 + 10, cy = 100;
 rect(cx, cy, 12, 5, 0xE03030); rect(cx + 2, cy + 5, 8, 5, 0xF8D0A8); rect(cx + 1, cy + 10, 10, 5, 0x3050C0);
 rect(4, 128, 232, 28, 0xF8F8F8); rect(4, 128, 232, 2, 0x3868B0); rect(4, 154, 232, 2, 0x3868B0); rect(12, 136, 90, 4, 0x404040); rect(12, 144, 130, 4, 0x404040);
 return px;
}

int main(int argc, char** argv) {
 SDL_SetMainReady();
 std::error_code startEc;
 const fs::path startDir = fs::current_path(startEc); // --play paths are relative to this
#if defined(_WIN32) && defined(AI1EMU_DESKTOP_GAMES)
 // Windows: games, saves and settings live in data\ beside AI1Emu.exe (portable), so a
 // shortcut that starts elsewhere still finds them. AI1EMU_PREVIEW_ROOT overrides this.
 if (!std::getenv("AI1EMU_PREVIEW_ROOT")) {
  std::wstring buf(32768, L'\0');
  DWORD n = GetModuleFileNameW(nullptr, buf.data(), DWORD(buf.size()));
  if (n && n < buf.size()) { buf.resize(n); SetCurrentDirectoryW(fs::path(buf).parent_path().c_str()); }
  std::error_code ec;
  for (const char* c : {"gba", "gb", "gbc", "nes", "snes", "genesis", "sms", "gg", "segacd", "ps1", "nds", "3ds", "n64", "psp", "gc", "wii", "ps2", "wiiu"}) fs::create_directories(fs::path("data") / "roms" / c, ec);
 }
#endif
#ifdef __ANDROID__
 // Android: games, saves and settings live in AI1Emu/ on the phone's storage (or the app's own
 // folder without "All files access"); fonts are read from romfs/ in the app's files folder.
 android::prepareProcess();
 {
  std::string data = android::dataRoot();
  if (!data.empty()) SDL_setenv("AI1EMU_PREVIEW_ROOT", data.c_str(), 1);
  std::error_code ec;
  for (const char* c : {"gba", "gb", "gbc", "nes", "snes", "genesis", "sms", "gg", "segacd", "ps1", "nds", "n64", "psp", "3ds", "gc", "wii"}) fs::create_directories(fs::path(data) / "roms" / c, ec);
 }
#endif
 if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) != 0) return 1;
 desktop::openControllers();
 SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
#if defined(__ANDROID__)
 const char* title = "AI1 Emu";
#elif defined(__linux__)
 const char* title = "AI1 Emu v" AI1EMU_VERSION " - Linux";
#elif defined(AI1EMU_DESKTOP_GAMES)
 const char* title = "AI1 Emu v" AI1EMU_VERSION " - Windows";
#else
 const char* title = "AI1 Emu v" AI1EMU_VERSION " - UI preview";
#endif
 bool capture = argc > 1 && std::string(argv[1]) == "--capture";
 bool fullscreenArg = false;
 std::string playArg; // --play <game>: start that game at once (for shortcuts), then show the library
 for (int i = 1; i < argc; ++i) {
  if (std::string(argv[i]) == "--fullscreen") fullscreenArg = true;
  else if (std::string(argv[i]) == "--play" && i + 1 < argc) playArg = argv[++i];
 }
 const auto root = retroverseRoot();
#if defined(AI1EMU_SELF_UPDATE)
 if (!capture) desktopupdate::cleanUp();
#endif
 // Desktop window choices (fullscreen) are remembered in the data folder and passed to games.
 if (!capture) desktop::setEnv("AI1EMU_DESKTOP_FILE", (root + "desktop.txt").c_str());
 SDL_Window* w = SDL_CreateWindow(title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 1280, 720, SDL_WINDOW_SHOWN);
 if (!capture) { desktop::prepareWindow(w); if (fullscreenArg) desktop::setFullscreen(w, true, true); }
 desktop::CursorAutoHide cursor;
 SDL_Renderer* r = SDL_CreateRenderer(w, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
 if (!r) r = SDL_CreateRenderer(w, -1, SDL_RENDERER_SOFTWARE);
 if (!r) { SDL_Log("%s", SDL_GetError()); return 2; }
 SDL_RenderSetLogicalSize(r, 1280, 720);
 fs::create_directories("screenshots");
 // The screenshot tour shows controller labels unless AI1EMU_CAPTURE_KEYS is set.
 ui::keyboardHints = !capture || std::getenv("AI1EMU_CAPTURE_KEYS");
 std::vector<std::string> games = scanLibrary(root);
 // Artwork-only catalogue entries stand in for games when no files are present.
 if (games.empty() && fs::exists(root + "artwork-cache"))
  for (const auto& entry : fs::directory_iterator(root + "artwork-cache"))
   if (entry.path().extension() == ".png") games.push_back(root + "roms/" + entry.path().stem().string() + ".gba");

 // Typing: a real text box, except in the screenshot tour, which fills in sample text.
 static std::function<bool(const std::string&, const std::string&, std::string&)> typeText;
 if (capture) previewKeyboard = [](const std::string& guide, const std::string&, std::string& out) {
  if (guide.find("Search") != std::string::npos) out = "pokemon";
  else if (guide.find("name") != std::string::npos) out = "Infinite money";
  else out = "82025BC4 423F";
  return true;
 };
 else previewKeyboard = [](const std::string& guide, const std::string& initial, std::string& out) { return typeText && typeText(guide, initial, out); };

 {
  LibraryUI ui(r);
  ui.setGames(games);
  if (!capture) ui.showNotice();
  ui.battery = 72;
  ui.updateButton = "Check for updates";
  std::unique_ptr<GameSession> session;
  std::vector<Uint32> frame = fakeFrame(1);
  SDL_Texture* gameTexture = SDL_CreateTexture(r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, 240, 160);
  auto showFrame = [&](int seed) { frame = fakeFrame(seed); SDL_UpdateTexture(gameTexture, nullptr, frame.data(), 240 * 4); if (session) session->captureFrame(frame.data(), 240, 160, 240 * 4, 1); };
  std::vector<char> fakeState(64 * 1024, 7);
  // Home Wi-Fi sync of games and saves with the PC (lan_share.h); on a PC, with another PC.
  lan::LanSync wifiSync;
  auto startGame = [&](const std::string& path, bool resume) {
#ifdef AI1EMU_DESKTOP_GAMES
   if (!capture) {
    auto platform = detectPlatform(path);
    bool builtIn3ds = false; // Android, Windows: 3DS plays inside AI1 Emu when the Azahar core is there
#if defined(__ANDROID__) || defined(_WIN32)
    builtIn3ds = platform == Platform::N3DS && !runnerFor(platform).empty();
#endif
    if (!builtIn3ds && (platform == Platform::N3DS || platform == Platform::GameCube || platform == Platform::Wii || platform == Platform::PS2 || platform == Platform::WiiU)) {
#ifdef __ANDROID__
     // 3DS, GameCube and Wii open in the Azahar or Dolphin app, if installed (its own saves and
     // settings); PS2 and Wii U have no emulator that AI1 Emu can hand games to on Android.
     if (platform == Platform::PS2 || platform == Platform::WiiU) { ui.toast(std::string(platformInfo(platform).shortName) + " games can't be played on Android"); return; }
     std::string problem = android::openInApp(platform == Platform::N3DS ? 0 : 1, path);
     if (!problem.empty()) ui.toast(problem);
     else { auto mark = gameSavePrefix(root, path) + ".lastplayed"; std::error_code mec; fs::create_directories(fs::path(mark).parent_path(), mec); std::ofstream(mark) << std::time(nullptr); ui.reloadData(); } // shows under Recent
     return;
#endif
     // These open in their own emulator app, with its own window and menus; the library waits
     // and comes back when it closes. Dolphin keeps its saves in the data folder (-u), and
     // closes with the game (-b); PCSX2 does too (-batch) and asks for a PS2 BIOS the first time.
     // Cemu keeps Wii U saves in the data folder (-m, its mlc01 folder); its settings and keys.txt
     // are in cemu/portable beside it on Windows and in the data folder on Linux.
     std::string name, app; std::vector<std::string> args;
     std::error_code aec;
     if (platform == Platform::N3DS) { name = "Azahar"; app = bundledApp("azahar", "azahar.exe"); args = {path}; }
     else if (platform == Platform::PS2) { name = "PCSX2"; app = bundledApp("pcsx2", "pcsx2-qt.exe"); args = {"-batch", path}; }
     else if (platform == Platform::WiiU) {
      name = "Cemu"; app = bundledApp("cemu", "Cemu.exe");
      auto mlc = fs::absolute(root + "cemu/mlc01", aec);
      fs::create_directories(mlc, aec);
      args = {"-m", mlc.string(), "-g", path};
      // First launch: Cemu shows its "Getting started" setup only while settings.xml is missing,
      // so write a starter one (AI1 Emu passes the game itself, no game folder is needed there).
      // Its own update check is off: AI1 Emu updates the bundled Cemu.
#ifdef __linux__
      auto settings = fs::absolute(root + "cemu", aec) / "Cemu" / "settings.xml";
      fs::create_directories(settings.parent_path(), aec);
#else
      // Only in portable mode (cemu\portable exists); creating that folder would change where
      // an existing Cemu keeps its settings.
      auto settings = fs::path(app).parent_path() / "portable" / "settings.xml";
#endif
      if (fs::is_directory(settings.parent_path(), aec) && !fs::exists(settings, aec)) {
       std::ofstream(settings) << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<content>\n    <check_update>false</check_update>\n</content>\n";
      }
     }
     else {
      name = "Dolphin"; app = bundledApp("dolphin", "Dolphin.exe");
      auto user = fs::absolute(root + "dolphin", aec);
      // First launch: answer Dolphin's one-time usage statistics question with "no", so the
      // game starts straight away (it can be turned on in Dolphin's own settings).
      auto ini = user / "Config" / "Dolphin.ini";
      if (!fs::exists(ini, aec)) { fs::create_directories(ini.parent_path(), aec); std::ofstream(ini) << "[Analytics]\nEnabled = False\nPermissionAsked = True\n"; }
      args = {"-b", "-u", user.string(), "-e", path};
     }
     if (app.empty()) { ui.toast(std::string(platformInfo(platform).shortName) + " games need " + name + ", which is missing from this copy."); return; }
     // The library stays open behind the app with a screen that says where the game is and
     // how to come back: the app has its own menus, and AI1 Emu's game menu is not there.
     // Azahar keeps running (back at its own game list) when a game is stopped, so it says
     // the window has to be closed. On Windows, buttons bring the app forward or close it.
     const std::string gameName = ui::prettyTitle(gameTitle(path));
#ifdef _WIN32
     const bool canControl = true;
#else
     const bool canControl = false;
#endif
     SDL_Rect showBox{300, 446, 330, 64}, closeBox{650, 446, 330, 64};
     uint32_t heldBefore = desktop::keyboardBits() | desktop::controllerBits();
     Uint64 lastDraw = 0;
     auto waitingTick = [&]() -> int {
      int action = ExternalNone;
      SDL_Event e;
      bool redraw = false;
      while (SDL_PollEvent(&e)) {
       if (e.type == SDL_QUIT) action = canControl ? ExternalClose : ExternalNone;
       else if (e.type == SDL_WINDOWEVENT) redraw = true;
       else if (e.type == SDL_CONTROLLERDEVICEADDED || e.type == SDL_CONTROLLERDEVICEREMOVED) desktop::openControllers();
       else if (canControl && e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT) {
        SDL_Point at{e.button.x, e.button.y};
        if (SDL_PointInRect(&at, &showBox)) action = ExternalShow;
        else if (SDL_PointInRect(&at, &closeBox)) action = ExternalClose;
       }
      }
      // Buttons count only while the library window itself has focus, so presses meant for
      // the game never reach it.
      bool focused = SDL_GetWindowFlags(w) & SDL_WINDOW_INPUT_FOCUS;
      uint32_t held = focused ? (desktop::keyboardBits() | desktop::controllerBits()) : 0;
      uint32_t pressed = held & ~heldBefore;
      heldBefore = held;
      if (pressed) redraw = true;
      if (canControl && (pressed & pad::A)) action = ExternalShow;
      if (canControl && (pressed & pad::B)) action = ExternalClose;
      if (!redraw && SDL_GetTicks64() - lastDraw < 1000) return action;
      lastDraw = SDL_GetTicks64();
      auto& p = ui.paint;
      const auto& t = p.theme;
      p.fill(0, 0, 1280, 720, t.bg);
      const int top = canControl ? 170 : 200, height = canControl ? 380 : 300;
      p.shadow(240, top, 800, height, p.radius(28), 2);
      p.round(240, top, 800, height, p.radius(28), t.surf);
      p.round(608, top + 26, 64, 8, 4, ui::consoleColor(int(platform)));
      p.text("Playing in " + name, 280, top + 50, 40, t.text, ui::Heavy, 720, ui::AlignCenter);
      p.text(gameName, 280, top + 106, 24, t.muted, ui::Bold, 720, ui::AlignCenter);
      std::string help = "Your game is open in " + name + "'s own window, with " + name + "'s own menus (AI1 Emu's game menu isn't available there). ";
      if (platform == Platform::N3DS) help += "To come back here, close the Azahar window: stopping the game only takes you to Azahar's game list.";
      else help += "To come back here, close the " + name + " window.";
      p.paragraph(help, 300, top + 158, 24, t.text, 680, 34, 4);
      if (canControl) {
       auto drawButton = [&](const SDL_Rect& b, const std::string& glyph, const std::string& label, bool primary) {
        SDL_Color fill = primary ? t.acc : t.surf2, ink = primary ? t.accText : t.text;
        p.round(b.x, b.y, b.w, b.h, p.radius(18), fill);
        int gw = p.button(glyph, b.x + 22, b.y + b.h / 2, ui::alpha(ink, 40), ink);
        p.text(label, b.x + 34 + gw, b.y + b.h / 2 - 15, 24, ink, ui::Bold, b.w - 50 - gw);
       };
       drawButton(showBox, "A", "Show " + name, true); // shown as Enter / Esc when using keys
       drawButton(closeBox, "B", "Close " + name, false);
      }
      // Tests: AI1EMU_CAPTURE_WAITING=<file.bmp> saves the first picture of this screen.
      static bool captured = false;
      if (!captured && std::getenv("AI1EMU_CAPTURE_WAITING")) { captured = true; screenshot(r, std::getenv("AI1EMU_CAPTURE_WAITING")); }
      SDL_RenderPresent(r);
      return action;
     };
     int code = 0;
     Uint64 started = SDL_GetTicks64();
#ifdef __linux__
     // PCSX2 keeps its BIOS, settings and memory cards in $XDG_CONFIG_HOME/PCSX2, Cemu its
     // settings, keys.txt and caches in $XDG_CONFIG_HOME, $XDG_DATA_HOME and $XDG_CACHE_HOME /Cemu:
     // point those at the data folder while the app runs (on Windows, files in the apps' own
     // folders do the same).
     std::vector<std::pair<std::string, std::string>> xdgSet;
     if (platform == Platform::PS2) xdgSet = {{"XDG_CONFIG_HOME", fs::absolute(root + "pcsx2", aec).string()}};
     if (platform == Platform::WiiU) { auto c = fs::absolute(root + "cemu", aec).string(); xdgSet = {{"XDG_CONFIG_HOME", c}, {"XDG_DATA_HOME", c}, {"XDG_CACHE_HOME", c}}; }
     std::vector<std::pair<std::string, const char*>> xdgOld;
     std::vector<std::string> xdgKeep; xdgKeep.reserve(xdgSet.size());
     for (auto& [key, value] : xdgSet) { const char* old = getenv(key.c_str()); xdgKeep.push_back(old ? old : ""); xdgOld.push_back({key, old ? xdgKeep.back().c_str() : nullptr}); setenv(key.c_str(), value.c_str(), 1); }
#endif
     waitingTick(); // first picture straight away
     bool started_ok = runRunner(app, args, &code, waitingTick);
#ifdef __linux__
     for (auto& [key, old] : xdgOld) { if (old) setenv(key.c_str(), old, 1); else unsetenv(key.c_str()); }
#endif
     if (!started_ok) ui.toast("Could not start " + name + ".");
#ifdef __linux__
     // 127 straight away: a library Azahar expects from the system is missing (libjack, libusb).
     else if (platform == Platform::N3DS && code == 127 && SDL_GetTicks64() - started < 10000) ui.toast("Azahar needs two system libraries. Install them with: sudo apt install libjack-jackd2-0 libusb-1.0-0");
#endif
     else { // shows the game under Continue on Home
      auto prefix = gameSavePrefix(root, path);
      std::error_code ec;
      fs::create_directories(fs::path(prefix).parent_path(), ec);
      std::ofstream(prefix + ".lastplayed") << std::time(nullptr);
      // Play time: how long the app's window was open (for Azahar this includes time at
      // its own game list after the game was stopped).
      long long seconds = (long long)((SDL_GetTicks64() - started) / 1000);
      recordSession(root, path, (long long)std::time(nullptr) - seconds, seconds);
     }
     SDL_ShowWindow(w);
     SDL_RaiseWindow(w);
     SDL_FlushEvents(SDL_FIRSTEVENT, SDL_LASTEVENT);
     ui.reloadData();
     ui.select(path);
     return;
    }
    auto runner = runnerFor(platform);
    if (runner.empty()) { ui.toast("This console's emulator is not in this build yet."); return; }
    // A newer save of this game on the PC (played on another device) comes first. On a PC this
    // is another PC it synced with (Settings > Library > Sync with another PC).
    if (wifiSync.pcFound() && !wifiSync.busy()) { ui.showLaunching(path); wifiSync.beforeGame(root, path); }
    SDL_HideWindow(w);
    if (!runRunner(runner, {path, root, std::to_string(int(platform)), resume ? "resume" : "play", ui.coverFor(path)})) ui.toast("Could not start this console's emulator.");
    else {
     // AI1 AutoTune: each test is a fresh start of the runner with other settings. The runner
     // leaves the next mode in autotune/relaunch.txt (a bounded number of restarts).
     std::string mode;
     for (int n = 0; n < 24 && autotune::takeRelaunch(root, path, mode); ++n)
      if (!runRunner(runner, {path, root, std::to_string(int(platform)), mode, ui.coverFor(path)})) break;
    }
    SDL_ShowWindow(w);
    SDL_RaiseWindow(w);
    SDL_FlushEvents(SDL_FIRSTEVENT, SDL_LASTEVENT);
    ui.reloadData();
    ui.select(path);
    wifiSync.afterGame(root, ui.all, path); // this game's save goes to the PC
    std::string line;
    { std::ifstream errors(root + "launch-error.txt"); if (errors && std::getline(errors, line) && !line.empty()) ui.toast(line); }
    std::remove((root + "launch-error.txt").c_str());
    return;
   }
#endif
   CoreHooks hooks;
   hooks.serializeSize = [&] { return fakeState.size(); };
   hooks.serialize = [&](void* d, size_t n) { std::memcpy(d, fakeState.data(), std::min(n, fakeState.size())); return true; };
   hooks.unserialize = [](const void*, size_t) { return true; };
   hooks.reset = [] {};
   hooks.cheatReset = [] {};
   hooks.cheatSet = [](unsigned, bool, const char*) {};
   SessionOptions opt;
   session = std::make_unique<GameSession>(r, root, path, detectPlatform(path), gameSavePrefix(root, path), ui.coverFor(path), hooks, opt);
   showFrame(1);
   if (resume) session->loadSlot(0, true);
  };
  auto drawGame = [&] {
   SDL_SetRenderDrawColor(r, 0, 0, 0, 255);
   SDL_RenderClear(r);
   SDL_Rect dst = session->gameRect(240, 160, 1.5);
   SDL_SetTextureScaleMode(gameTexture, session->scaleMode());
   SDL_RenderCopy(r, gameTexture, nullptr, &dst);
   session->drawLook(dst, 160);
  };
  auto render = [&] {
   if (session) {
    if (session->menuOpen()) session->drawMenu(drawGame);
    else { drawGame(); session->drawOverlay(); }
   } else ui.draw(false);
  };
  typeText = [&](const std::string& guide, const std::string& initial, std::string& out) {
   return desktop::textEntry(session ? session->painter() : ui.paint, render, guide, initial, out);
  };
#ifdef AI1EMU_DESKTOP_NETWORK
  // Missing box art downloads in the background once the library has been up a second.
  CoverFetcher covers;
#endif
  bool running = true;
  int phase = 0;
  unsigned at = 0;
  unsigned frameNo = 0;
  uint32_t lastPad = 0;
  int shot = 0;
  auto save = [&](const char* name) { render(); char file[96]; std::snprintf(file, sizeof file, "screenshots/%02d-%s.bmp", ++shot, name); return screenshot(r, file); };
#ifdef AI1EMU_DESKTOP_GAMES
  if (!capture && !playArg.empty()) {
   std::error_code ec;
   fs::path game(playArg);
   if (game.is_relative() && !startDir.empty()) game = startDir / game;
   if (detectPlatform(playArg) != Platform::Unknown && fs::is_regular_file(game, ec)) startGame(game.lexically_normal().string(), false);
   else ui.toast("That game was moved or deleted. Make its shortcut again.");
  }
#endif
  // A game folder from drag and drop or Settings > Library > Add a game folder: listed in
  // game-folders.txt and scanned with its subfolders, like roms/.
  auto addFolder = [&](const std::string& folder) {
   std::string name = std::filesystem::u8path(folder).filename().u8string();
   if (name.empty()) name = folder;
   if (!addGameFolder(root, folder)) { ui.toast("\"" + name + "\" is already in your library"); return; }
   size_t before = ui.all.size();
   ui.setGames(scanLibrary(root));
   size_t added = ui.all.size() > before ? ui.all.size() - before : 0;
   if (added) ui.toast("Added \"" + name + "\": " + std::to_string(added) + (added == 1 ? " new game" : " new games"));
   else ui.toast("Added \"" + name + "\", but no new games were found in it");
  };
  desktop::FolderPicker picker;
  auto pickFolder = [&] { if (!picker.busy()) picker.open(w, "Choose a folder of games or mods"); };
  // Settings > Updates. Android checks, downloads and opens Android's installer (AppUpdate.java;
  // how: "check" when the page opens, "press" for the button). The PC previews do not update
  // themselves yet, so there the button explains how (it can be pressed again).
  // Windows and Linux (desktop_update.h) do the same steps as Android: check, download, install
  // over the app's own files (never data/) and restart.
#if defined(__ANDROID__) || defined(AI1EMU_SELF_UPDATE)
  ui.updateButton = "Check for updates";
  unsigned updatePolled = 0;
  auto updatePoll = [&] {
   if (SDL_GetTicks() - updatePolled < 200) return;
   updatePolled = SDL_GetTicks();
#if defined(__ANDROID__)
   android::UpdateState s = android::updateState();
#else
   desktopupdate::State s = desktopupdate::state();
#endif
   static const char* labels[] = {"Check for updates", "Checking...", "Check again", "Download", "Downloading", "Install", "Try again", "Installing...", "Restart now"};
   int p = s.phase < 0 || s.phase > 8 ? 0 : s.phase;
   ui.updateButton = p == 4 ? "Downloading " + std::to_string(s.percent) + "%" : labels[p];
   ui.updateStatus = s.message;
   ui.updateBusy = p == 1 || p == 4 || p == 7;
  };
#else
  ui.updateButton = "How to update";
#endif
  auto updateHelp = [&](const std::string& how) {
#if defined(__ANDROID__) || defined(AI1EMU_SELF_UPDATE)
#if defined(__ANDROID__)
   android::updateAction(how == "check" ? "check" : "press");
#else
   if (!capture) desktopupdate::action(how == "check" ? "check" : "press");
#endif
   updatePolled = 0;
   updatePoll();
#else
   (void)how;
   ui.updateStatus = "This PC preview does not update itself yet. Download the newest version from github.com/BigBubbaLewis/AI1-Emu-Linux/releases and keep your data folder: it holds your games, saves and settings.";
#endif
   ui.updateRequested = false;
  };
  // Home Wi-Fi game sync (lan_share.h): the PC shares its library when Settings > Library >
  // Share games on home Wi-Fi is on; Android gets the games it does not have from the PC.
#if defined(__ANDROID__)
  // Automatic: a sync starts a few seconds after the library opens; the button runs one now.
  bool wifiReported = true;
  unsigned wifiAutoAt = SDL_GetTicks() + 3000;
  auto wifiGames = [&] {
   if (wifiSync.busy()) { ui.toast("Already syncing with your PC"); return; }
   wifiSync.start(root, ui.all, true, false); wifiReported = false;
  };
  auto wifiTick = [&] {
   if (wifiAutoAt && SDL_GetTicks() > wifiAutoAt && !session) { wifiAutoAt = 0; wifiSync.start(root, ui.all, true, true); wifiReported = false; }
   std::string status; bool done = false, quiet = true; int games = 0, saves = 0;
   if (wifiSync.poll(status, done, games, saves, quiet) && !status.empty()) ui.wifiStatus = status;
   if (done && !wifiReported) {
    wifiReported = true;
    bool look = wifiSync.takeExtrasChanged(); // songs or settings came from the PC
    if (wifiSync.pcFound()) awards::note(root, "wifi");
    if (!quiet || games > 0 || saves > 0 || look) ui.toast(ui.wifiStatus);
    if (games > 0) ui.setGames(scanLibrary(root));
    if (look) ui.reloadLook(); else if (saves > 0) ui.reloadData();
   }
  };
#else
  lan::LanShare wifiShare;
  size_t wifiShared = 0;
  auto wifiGames = [&] {
   if (capture) return;
   if (!ui.settings.lanShare) { wifiShare.stop(); ui.wifiStatus.clear(); return; }
   std::string error;
   wifiShared = ui.all.size();
   if (wifiShare.start(root, ui.all, error))
    ui.wifiStatus = "Sharing " + std::to_string(wifiShare.sharedCount()) + " games as \"" + wifiShare.pcName() + "\". Allow AI1 Emu on private networks if your firewall asks";
   else { ui.wifiStatus = error; ui.toast(error); }
  };
  // First run with games: a one-time hint that sharing exists, since it is off by default.
  Uint64 wifiHintAt = (!ui.settings.lanShare && !ui.settings.wifiHintShown && !capture) ? SDL_GetTicks64() + 2500 : 0;
  // A device asking to pair (lan_share.h): the player allows it here, comparing the code.
  bool pairAsked = false, forgetAsked = false;
  // Syncing with another PC (lan_share.h, this PC acting as its device): Sync now, and by itself a
  // moment after opening once it has found one (home-pc.txt), like Android and Switch.
  bool pcSyncReported = true;
  std::error_code pcEc;
  Uint64 pcSyncAt = !capture && fs::exists(fs::u8path(root + "home-pc.txt"), pcEc) ? SDL_GetTicks64() + 5000 : 0;
  auto pcSyncNow = [&] {
   if (capture) return;
   if (wifiSync.busy()) { ui.toast("Already syncing with another PC"); return; }
   wifiSync.start(root, ui.all, true, false); pcSyncReported = false;
  };
  auto wifiTick = [&] {
   if (wifiShare.running() && !session && wifiShare.takeGamesReceived() > 0) { ui.setGames(scanLibrary(root)); ui.toast("Games arrived over home Wi-Fi"); }
   if (pcSyncAt && SDL_GetTicks64() > pcSyncAt && !session) { pcSyncAt = 0; wifiSync.start(root, ui.all, true, true); pcSyncReported = false; }
   {
    std::string status; bool done = false, quiet = true; int games = 0, saves = 0;
    if (wifiSync.poll(status, done, games, saves, quiet) && !status.empty()) ui.pcSyncStatus = status;
    if (done && !pcSyncReported) {
     pcSyncReported = true;
     bool look = wifiSync.takeExtrasChanged();
     if (!quiet || games > 0 || saves > 0 || look) ui.toast(ui.pcSyncStatus);
     if (games > 0) ui.setGames(scanLibrary(root));
     if (look) ui.reloadLook(); else if (saves > 0) ui.reloadData();
    }
   }
   if (wifiShare.running() && ui.all.size() != wifiShared) wifiGames(); // library rescanned
   ui.pairedDevices = wifiShare.running() ? wifiShare.pairedCount() : 0;
   if (wifiShare.takeLookChanged() && !session) ui.reloadLook(); // a device sent songs or settings
   if (forgetAsked && ui.askAnswer) {
    if (ui.askAnswer == 1) { wifiShare.forgetDevices(); ui.toast("Devices forgotten. Each one has to be allowed again"); }
    ui.askAnswer = 0; forgetAsked = false;
    return;
   }
   std::string device, code;
   if (!pairAsked && !forgetAsked && !session && wifiShare.pairRequest(device, code)) {
    pairAsked = true;
    ui.askTitle = "Sync with " + device + "?";
    ui.askYes = "Allow"; ui.askNo = "Don't allow";
    ui.askText = "It wants your games and saves over home Wi-Fi. Allow it only if it shows the code " + code.substr(0, 3) + " " + code.substr(3) + ". Allowed devices are remembered.";
    ui.askAnswer = 0;
   }
   if (pairAsked && ui.askAnswer) {
    wifiShare.answerPair(ui.askAnswer == 1);
    ui.toast(ui.askAnswer == 1 ? "Device allowed. It can sync now." : "Device not allowed");
    ui.askAnswer = 0; pairAsked = false;
   } else if (pairAsked && !wifiShare.pairRequest(device, code)) { ui.askTitle.clear(); pairAsked = false; } // the device gave up
   if (wifiHintAt && SDL_GetTicks64() > wifiHintAt && !session && !ui.all.empty()) {
    wifiHintAt = 0;
    if (ui.settings.lanShare) return;
    ui.toast("Tip: play these games on your phone, handheld or Switch. Settings > Library > Share games on home Wi-Fi", 9000);
    ui.settings.wifiHintShown = true;
    saveSettings(root, ui.settings);
   }
  };
  if (ui.settings.lanShare) wifiGames();
#endif
  while (running) {
   SDL_Event e;
   while (SDL_PollEvent(&e)) {
    if (e.type == SDL_QUIT) running = false;
    if (e.type == SDL_CONTROLLERDEVICEADDED || e.type == SDL_CONTROLLERDEVICEREMOVED) desktop::openControllers();
    if (!session) {
     auto cmd = ui.handlePointer(e);
     if (cmd.type == LibraryUI::Command::Launch) startGame(cmd.path, cmd.resume);
     if (cmd.type == LibraryUI::Command::AddFolder && !capture) pickFolder();
     if (cmd.type == LibraryUI::Command::WifiGames && !capture) wifiGames();
#if !defined(__ANDROID__)
     if (cmd.type == LibraryUI::Command::WifiSyncPc) pcSyncNow();
#endif
     if (cmd.type == LibraryUI::Command::Update) updateHelp(cmd.path);
     if (cmd.type == LibraryUI::Command::Quit) running = false;
     if (cmd.type == LibraryUI::Command::Search) { std::string q; if (showKeyboard("Search your games", ui.query, q)) ui.setQuery(q); }
    } else if (e.type == SDL_MOUSEBUTTONDOWN && e.button.x > 1160 && e.button.y < 120) {
     session->update(0, 0, true);
    }
    cursor.event(e);
    if (!capture && e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_F11 && !e.key.repeat) desktop::setFullscreen(w, !desktop::isFullscreen(w), true);
    // Drag a folder (or a game inside one) onto the window to add it as a game folder; F5 rescans.
    if (e.type == SDL_DROPFILE && e.drop.file) {
     std::string dropped = e.drop.file; SDL_free(e.drop.file); // freed even when the drop is ignored
     if (capture || session) continue;
     std::error_code ec; std::string folder = std::filesystem::is_directory(dropped, ec) ? dropped : std::filesystem::path(dropped).parent_path().string();
     addFolder(folder);
    }
    if (!capture && !session && e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_F5 && !e.key.repeat) { ui.setGames(scanLibrary(root)); ui.toast("Library rescanned: " + std::to_string(ui.all.size()) + " games"); }
    if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_F12) { render(); screenshot(r, "screenshots/manual-" + std::to_string(SDL_GetTicks()) + ".bmp"); }
   }
   if (!capture && keyboardPad()) ui::keyboardHints = true;
   cursor.tick(w);
   uint32_t held = keyboardPad() | (capture ? 0u : desktop::controllerBits()) | (capture && phase >= 17 ? uint32_t(pad::RStick) : 0u), down = held & ~lastPad;
   lastPad = held;
   ui.padHeld = held;
   if (session) {
    if (!session->update(held, down)) { session->finish(true); session.reset(); ui.reloadData(); }
   } else {
    auto cmd = ui.update(down, held);
    if (cmd.type == LibraryUI::Command::Launch) startGame(cmd.path, cmd.resume);
    if (cmd.type == LibraryUI::Command::AddFolder && !capture) pickFolder();
    if (cmd.type == LibraryUI::Command::WifiGames && !capture) wifiGames();
#if !defined(__ANDROID__)
    if (cmd.type == LibraryUI::Command::WifiSyncPc) pcSyncNow();
#endif
#if !defined(__ANDROID__)
    if (cmd.type == LibraryUI::Command::ForgetDevices && !pairAsked) {
     ui.askTitle = "Forget paired devices?";
     ui.askText = std::to_string(ui.pairedDevices) + (ui.pairedDevices == 1 ? " device is" : " devices are") + " allowed to sync with this PC. Forgotten devices stop syncing until you allow them again. Their games and saves stay on them.";
     ui.askYes = "Forget"; ui.askNo = "Keep"; ui.askAnswer = 0; forgetAsked = true;
    }
#endif
    if (cmd.type == LibraryUI::Command::Quit) running = false;
    if (cmd.type == LibraryUI::Command::Search) { std::string q; if (showKeyboard("Search your games", ui.query, q)) ui.setQuery(q); }
    if (cmd.type == LibraryUI::Command::Update) updateHelp(cmd.path);
   }
   if (!capture) wifiTick();
#if defined(AI1EMU_SELF_UPDATE)
   if (!session) updatePoll();
   if (!session && desktopupdate::takeRestart()) {
    if (desktopupdate::restart()) running = false;
    else ui.toast("Could not start the new version. Close AI1 Emu and open it again");
   }
#endif
#if defined(__ANDROID__)
   if (!session) updatePoll();
   if (!session && !capture && frameNo % 15 == 0) { // a game shortcut tapped while the library is open
    std::string play = android::takePendingPlay();
    std::error_code pec;
    if (!play.empty()) { if (detectPlatform(play) != Platform::Unknown && fs::is_regular_file(fs::u8path(play), pec)) startGame(play, false); else ui.toast("That game was moved or deleted. Make its shortcut again."); }
   }
#endif
   if (!session) { // a folder picked while a game was starting waits until the library is back
    std::string folder;
    auto picked = picker.poll(folder);
    if (picked == desktop::FolderPicker::Result::Picked) addFolder(folder);
#if defined(__ANDROID__)
    else if (picked == desktop::FolderPicker::Result::Unavailable) ui.toast("Allow All files access for AI1 Emu in Android settings to add other folders");
#elif defined(_WIN32)
    else if (picked == desktop::FolderPicker::Result::Unavailable) ui.toast("Could not open the folder picker. You can drag a folder onto this window instead");
#else
    else if (picked == desktop::FolderPicker::Result::Unavailable) ui.toast("No folder picker found (install zenity). You can drag a folder onto this window instead");
#endif
   }
#ifdef AI1EMU_DESKTOP_NETWORK
   if (!capture && !session && frameNo >= 60) {
    if (!covers.offline()) for (auto& job : ui.missingCovers(4)) covers.add({job.url, job.dest, job.alt});
    for (auto& done : covers.takeFinished()) ui.coverArrived(done);
   }
#endif
   if (capture) {
    // Scripted tour of every v0.5 screen; each capture is a real SDL2 frame.
    auto after = [&](unsigned n) { return frameNo >= at + n; };
    auto next = [&] { ++phase; at = frameNo; };
    auto pressUi = [&](uint32_t bits) { auto cmd = ui.update(bits, 0); if (cmd.type == LibraryUI::Command::Launch) startGame(cmd.path, cmd.resume); };
    switch (phase) {
    case 0: if (after(40)) { if (!save("home")) return 3; pressUi(pad::Down); pressUi(pad::Right); pressUi(pad::Right); next(); } break;
    case 1: if (after(30)) { if (!save("home-shelf")) return 3; ui.tab = LibraryUI::TabLibrary; ui.gridIndex = 1; next(); } break;
    case 2: if (after(40)) { if (!save("library")) return 3; ui.tab = LibraryUI::TabSettings; ui.section = LibraryUI::SecGameplay; ui.sectionFocus = true; ui.settingRow = 0; next(); } break;
    case 3: if (after(25)) { if (!save("settings-gameplay")) return 3; ui.section = LibraryUI::SecThemes; ui.settingRow = 0; next(); } break;
    case 4: if (after(25)) { if (!save("settings-themes")) return 3; ui.section = LibraryUI::SecControls; ui.padHeld = pad::A | pad::L; next(); } break;
    case 5: if (after(25)) { if (!save("settings-controls")) return 3; ui.section = LibraryUI::SecUpdates; ui.sectionFocus = false; next(); } break;
    case 6: if (after(25)) { if (!save("settings-updates")) return 3; ui.section = LibraryUI::SecAwards; next(); } break;
    case 7: if (after(30)) { ui.section = LibraryUI::SecAwards; ui.refreshAwards(false); if (!save("settings-achievements")) return 3; ui.section = LibraryUI::SecAbout; next(); } break;
    case 8: if (after(30) && (ui.storageState == 2 || after(400))) { if (!save("settings-about")) return 3; ui.settings.theme = "black"; ui.reloadData(); ui.settings.theme = "black"; ui.paint.setTheme(ui::presetTheme("black")); ui.tab = LibraryUI::TabHome; ui.homeZone = 0; next(); } break;
    case 9: if (after(25)) { if (!save("home-black")) return 3; ui.paint.setTheme(resolveTheme(loadSettings(root))); ui.tab = LibraryUI::TabHome; ui.homeZone = 0; ui.homeIndex = 0; pressUi(pad::A); next(); } break;
    case 10: if (after(20) && session) { showFrame(3); session->saveSlot(1, true); showFrame(4); session->saveSlot(2, true); showFrame(1); session->update(pad::Plus | pad::Minus, pad::Plus | pad::Minus); next(); } break;
    case 11: if (after(20)) { if (!save("menu-resume")) return 3; session->update(0, pad::Down); session->update(0, pad::A); next(); } break;
    case 12: if (after(20)) { if (!save("menu-save")) return 3; for (uint32_t b : {pad::B, pad::Down, pad::Down, pad::Down, pad::A}) session->update(0, b); next(); } break;
    case 13: if (after(20)) { if (!save("menu-speed")) return 3; for (uint32_t b : {pad::B, pad::Down, pad::A, pad::X, pad::Up}) session->update(0, b); next(); } break;
    case 14: if (after(20)) { if (!save("menu-cheats")) return 3; for (uint32_t b : {pad::B, pad::Down, pad::A}) session->update(0, b); next(); } break;
    case 15: if (after(20)) { if (!save("menu-display")) return 3; for (uint32_t b : {pad::B, pad::Up, pad::Up, pad::Up, pad::Up, pad::A, pad::Right}) session->update(0, b); next(); } break;
    case 16: if (after(20)) { if (!save("menu-load")) return 3; session->update(0, pad::B); session->update(0, pad::B); session->toast("Saved to Slot 2"); next(); } break;
    case 17: if (after(20)) { if (!save("game-overlay")) return 3; session->finish(false); session.reset(); ui.reloadData(); ui.tab = LibraryUI::TabSettings; ui.section = LibraryUI::SecLibrary; ui.sectionFocus = true; ui.settingRow = 1; next(); } break;
#ifdef RETROVERSE_WINDOWS_PREVIEW
    case 18: if (after(25)) { if (!save("settings-library")) return 3; ui.tab = LibraryUI::TabMusic; ui.musicList = true; ui.songIndex = 1; next(); } break;
    case 19: if (after(40)) { if (!save("music")) return 3; running = false; } break;
#endif
    }
   }
   if (session && !session->menuOpen()) for (int i = session->framesThisLoop(); i > 0; --i) session->afterFrame();
   render();
   SDL_RenderPresent(r);
   ++frameNo;
   if (capture && frameNo > 3000) running = false;
  }
  typeText = nullptr;
  if (session) session->finish(false);
  SDL_DestroyTexture(gameTexture);
 }
 desktop::closeControllers();
 uisound::shutdown(); // stops the music thread; one left running at exit ends the program with an error
 SDL_DestroyRenderer(r);
 SDL_DestroyWindow(w);
 SDL_Quit();
 return 0;
}
