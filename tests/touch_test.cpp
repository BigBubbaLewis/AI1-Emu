// v0.5 library input: tabs, Home, Library grid, Settings and footer hints, by touch and controller.
#define SDL_MAIN_HANDLED
#include "library_ui.h"
#include "platform_library.h"
#include "ui_kit.h"
#include "ui_sound.h"
#include <SDL.h>
#include <algorithm>
#include <cassert>
#include <cmath>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
int main() {
 SDL_SetMainReady();
 SDL_setenv("SDL_VIDEODRIVER", "dummy", 1);
 SDL_setenv("SDL_AUDIODRIVER", "dummy", 1);
 assert(SDL_Init(SDL_INIT_VIDEO) == 0);
 auto root = std::string("build/touch-") + std::to_string(std::chrono::high_resolution_clock::now().time_since_epoch().count());
 _putenv_s("AI1EMU_PREVIEW_ROOT", root.c_str());
 std::filesystem::create_directories(root);
 auto surface = SDL_CreateRGBSurfaceWithFormat(0, 1280, 720, 32, SDL_PIXELFORMAT_ARGB8888);
 auto renderer = SDL_CreateSoftwareRenderer(surface);
 assert(renderer);
 {
  LibraryUI ui(renderer);
  std::vector<std::string> games;
  for (int i = 0; i < 9; ++i) games.push_back(root + "/roms/game-" + std::to_string(i) + ".gba");
  ui.setGames(games);
  auto tap = [&](int x, int y) {
   ui.draw(false); // hit areas come from the last drawn frame
   SDL_Event e{};
   e.type = SDL_MOUSEBUTTONDOWN; e.button.button = SDL_BUTTON_LEFT; e.button.x = x; e.button.y = y;
   ui.handlePointer(e);
   e.type = SDL_MOUSEBUTTONUP;
   return ui.handlePointer(e);
  };
  // Tabs: Home, Library, Music, Settings across the top centre, found by tapping along the bar.
  assert(ui.tab == LibraryUI::TabHome);
  int tabX[LibraryUI::tabCount] = {};
  // The first x where a tap switches to each tab: start on Settings (on Home, for Settings itself).
  for (int x = 300; x <= 980; x += 4) {
   ui.tab = LibraryUI::TabSettings; tap(x, 47);
   if (ui.tab != LibraryUI::TabSettings && !tabX[ui.tab]) tabX[ui.tab] = x;
   ui.tab = LibraryUI::TabHome; tap(x, 47);
   if (ui.tab == LibraryUI::TabSettings && !tabX[ui.tab]) tabX[ui.tab] = x;
  }
  for (int i = 0; i < LibraryUI::tabCount; ++i) assert(tabX[i] > 0);
  assert(tabX[0] < tabX[1] && tabX[1] < tabX[2] && tabX[2] < tabX[3]); // in that order, left to right
  ui.tab = LibraryUI::TabHome;
  tap(tabX[1] + 10, 47); assert(ui.tab == LibraryUI::TabLibrary);
  tap(tabX[2] + 10, 47); assert(ui.tab == LibraryUI::TabMusic);
  tap(tabX[3] + 10, 47); assert(ui.tab == LibraryUI::TabSettings);
  tap(tabX[0] + 10, 47); assert(ui.tab == LibraryUI::TabHome);
  // Controller: L/R cycle through all four, + toggles Settings.
  ui.update(pad::R, 0); assert(ui.tab == LibraryUI::TabLibrary);
  ui.update(pad::R, 0); assert(ui.tab == LibraryUI::TabMusic);
  ui.update(pad::L, 0); ui.update(pad::L, 0); ui.update(pad::L, 0); assert(ui.tab == LibraryUI::TabSettings);
  ui.update(pad::Plus, 0); assert(ui.tab == LibraryUI::TabHome);
  // Library grid: first tap selects, second tap launches.
  ui.tab = LibraryUI::TabLibrary;
  assert(tap(290, 240).type == LibraryUI::Command::None && ui.gridIndex == 1);
  auto launch = tap(290, 240);
  assert(launch.type == LibraryUI::Command::Launch && launch.path == ui.view[1] && !launch.resume);
  // D-pad moves through the grid (5 columns).
  ui.gridIndex = 0; ui.update(pad::Down, 0); assert(ui.gridIndex == 5);
  ui.update(pad::Right, 0); assert(ui.gridIndex == 6);
  // Dragging a long grid: it stays where the finger leaves it (no snap-back), and the
  // D-pad then continues from what is on screen.
  {
   LibraryUI big(renderer);
   std::vector<std::string> many;
   for (int i = 0; i < 40; ++i) many.push_back(root + "/roms/many-" + std::to_string(100 + i) + ".gba");
   big.setGames(many);
   big.tab = LibraryUI::TabLibrary;
   big.draw(false);
   SDL_Event e{};
   e.type = SDL_MOUSEBUTTONDOWN; e.button.button = SDL_BUTTON_LEFT; e.button.x = 400; e.button.y = 600; big.handlePointer(e);
   for (int y = 590; y >= 150; y -= 20) { SDL_Event m{}; m.type = SDL_MOUSEMOTION; m.motion.x = 400; m.motion.y = y; big.handlePointer(m); big.draw(false); }
   e.type = SDL_MOUSEBUTTONUP; e.button.y = 150; big.handlePointer(e);
   float afterDrag = big.gridScroll;
   assert(afterDrag > 380 && !big.gridFollow);
   for (int i = 0; i < 120; ++i) { SDL_Delay(1); big.draw(false); }
   assert(big.gridScroll >= afterDrag - 1); // no snap-back to the selected (first) game
   size_t firstVisibleRow = size_t(std::ceil(big.gridScroll / 213.f));
   big.update(pad::Down, 0);
   assert(big.gridFollow && big.gridIndex >= firstVisibleRow * 5 && big.gridIndex <= firstVisibleRow * 5 + 5);
   big.stopStorageScan();
  }
  // Search pill and footer hints.
  assert(tap(150, 122).type == LibraryUI::Command::Search);
  assert(ui.update(pad::A, 0).type == LibraryUI::Command::Launch);
  // Filters: ZR cycles All -> Favourites -> GBA.
  ui.update(pad::ZR, 0); assert(ui.filter == 1 && ui.view.empty());
  ui.update(pad::Y, 0); // nothing selected: no crash
  ui.update(pad::ZR, 0); assert(ui.filter == 2 && ui.view.size() == 9);
  ui.update(pad::Y, 0); assert(ui.favorites.size() == 1);
  // Every console filter, 3DS included, is selectable by touch. On Switch they all fit at once;
  // the PC builds have more consoles than fit, so the row scrolls and the arrow at its right end
  // reaches the rest, bringing the chosen one into view.
  ui.draw(false);
  assert(ui.chipRects.size() == 2 + platforms().size());
  for (size_t i = 0; i < ui.chipRects.size(); ++i) {
   ui.draw(false);
   SDL_Rect r = ui.chipRects[i];
#ifdef __SWITCH__
   assert(r.w > 0);
#endif
   if (r.w == 0) { assert(i > 0 && ui.filter == int(i) - 1); tap(1216, 123); ui.draw(false); r = ui.chipRects[i]; }
   assert(r.w > 0 && r.x >= 0 && r.x + r.w <= 1232);
   tap(r.x + r.w / 2, r.y + r.h / 2);
   assert(ui.filter == int(i));
  }
  assert(platformInfo(Platform(ui.consoles.back())).id == Platform::N3DS || std::find(ui.consoles.begin(), ui.consoles.end(), int(Platform::N3DS)) != ui.consoles.end());
  ui.update(pad::ZR, 0); assert(ui.filter == 0); // ZR wraps from the last console to All
  ui.update(pad::ZR, 0); ui.update(pad::ZR, 0); assert(ui.filter == 2);
  // Settings: tap a section, then a row.
  ui.tab = LibraryUI::TabSettings;
  tap(180, 190); assert(ui.section == LibraryUI::SecGameplay && ui.sectionFocus);
  int before = ui.settings.gameplay.ffSpeed;
  ui.update(pad::Right, 0); assert(ui.settings.gameplay.ffSpeed == (before + 1) % 4);
  ui.update(pad::B, 0); assert(!ui.sectionFocus);
  ui.update(pad::Down, 0); assert(ui.section == LibraryUI::SecControls);
  ui.update(pad::A, 0); assert(ui.sectionFocus);
  ui.update(pad::X | pad::L, 0); assert(ui.tab == LibraryUI::TabSettings); // buttons are captured on Controls
  ui.update(pad::B, 0); assert(!ui.sectionFocus);
  // Home: B twice closes the app.
  ui.tab = LibraryUI::TabHome;
  assert(ui.update(pad::B, 0).type == LibraryUI::Command::None);
  assert(ui.update(pad::B, 0).type == LibraryUI::Command::Quit);
  // Synthetic mouse events from touch are ignored (touch arrives as finger events).
  SDL_Event e{};
  e.type = SDL_MOUSEBUTTONDOWN; e.button.which = SDL_TOUCH_MOUSEID; e.button.button = SDL_BUTTON_LEFT; e.button.x = 645; e.button.y = 47;
  ui.handlePointer(e); e.type = SDL_MOUSEBUTTONUP; ui.handlePointer(e);
  assert(ui.tab == LibraryUI::TabHome);
  // Mouse on PC: right click goes back, the wheel moves through Settings (stopping at the ends),
  // and a question card takes every click so only its own buttons answer it.
  auto mouse = [&](Uint8 button, int x, int y) {
   ui.draw(false);
   SDL_Event m{};
   m.type = SDL_MOUSEBUTTONDOWN; m.button.button = button; m.button.x = x; m.button.y = y;
   auto down = ui.handlePointer(m);
   m.type = SDL_MOUSEBUTTONUP;
   auto up = ui.handlePointer(m);
   return down.type != LibraryUI::Command::None ? down : up;
  };
  auto wheel = [&](int x, int y, int dy) {
   ui.draw(false);
   SDL_Event m{};
   m.type = SDL_MOUSEMOTION; m.motion.x = x; m.motion.y = y; ui.handlePointer(m);
   m = {}; m.type = SDL_MOUSEWHEEL; m.wheel.y = dy;
   return ui.handlePointer(m);
  };
  ui.tab = LibraryUI::TabSettings; ui.section = LibraryUI::SecLibrary; ui.sectionFocus = false; ui.settingRow = 0;
  wheel(180, 300, 1); assert(ui.section == LibraryUI::SecLibrary && !ui.sectionFocus);
  wheel(180, 300, -1); assert(ui.section == LibraryUI::SecGameplay && !ui.sectionFocus);
  wheel(800, 300, -1); assert(ui.sectionFocus && ui.settingRow == 1);
  wheel(800, 300, 1); wheel(800, 300, 1); assert(ui.settingRow == 0);
  wheel(180, 300, -1); assert(ui.section == LibraryUI::SecControls && !ui.sectionFocus);
  mouse(SDL_BUTTON_RIGHT, 800, 300); assert(ui.tab == LibraryUI::TabHome);
  ui.tab = LibraryUI::TabSettings; ui.section = LibraryUI::SecGameplay; ui.sectionFocus = true;
  mouse(SDL_BUTTON_X1, 800, 300); assert(ui.tab == LibraryUI::TabSettings && !ui.sectionFocus);
  ui.tab = LibraryUI::TabHome;
  ui.askTitle = "Sync with Test PC?"; ui.askText = "Test"; ui.askAnswer = 0;
  mouse(SDL_BUTTON_LEFT, 645, 47); assert(ui.tab == LibraryUI::TabHome && !ui.askTitle.empty());
  wheel(640, 600, -1); assert(!ui.askTitle.empty() && ui.askAnswer == 0);
  mouse(SDL_BUTTON_LEFT, 900, 457); assert(ui.askAnswer == 1 && ui.askTitle.empty());
  ui.askTitle = "Again?"; ui.askAnswer = 0;
  mouse(SDL_BUTTON_LEFT, 640, 360); assert(ui.askAnswer == 0 && !ui.askTitle.empty()); // the card's text, not a button
  mouse(SDL_BUTTON_RIGHT, 640, 360); assert(ui.askAnswer == 2 && ui.askTitle.empty());
  ui.askAnswer = 0;
  // Music tab: two short silent songs. Play / pause (X and the round button), choosing a song
  // (A and a click), skipping and going back (ZR / ZL), and the music settings that moved here.
  {
   std::filesystem::create_directories(root + "/themes/music");
   auto writeWav = [&](const std::string& name) {
    const uint32_t rate = 48000, frames = rate * 2, data = frames * 4;
    std::string w = "RIFF";
    auto u32 = [&](uint32_t v) { for (int i = 0; i < 4; ++i) w += char((v >> (8 * i)) & 0xFF); };
    auto u16 = [&](uint16_t v) { w += char(v & 0xFF); w += char(v >> 8); };
    u32(36 + data); w += "WAVEfmt "; u32(16); u16(1); u16(2); u32(rate); u32(rate * 4); u16(4); u16(16); w += "data"; u32(data);
    w.append(data, '\0');
    FILE* f = std::fopen((root + "/themes/music/" + name + ".wav").c_str(), "wb"); assert(f);
    std::fwrite(w.data(), 1, w.size(), f); std::fclose(f);
   };
   writeWav("Beta"); writeWav("Alpha");
   auto waitFor = [&](const std::string& song) {
    for (int i = 0; i < 300 && uisound::nowPlaying() != song; ++i) SDL_Delay(10);
    return uisound::nowPlaying() == song;
   };
   ui.settings.music = false; ui.reloadLook();
   ui.tab = LibraryUI::TabMusic;
   ui.draw(false);
   assert(ui.songs.size() == 2 && ui.songs[0] == "Alpha" && ui.songs[1] == "Beta");
   // X with the music off switches it on and plays; X again pauses, and again resumes.
   ui.update(pad::X, 0); assert(ui.settings.music && !uisound::musicPaused());
   ui.update(pad::X, 0); assert(uisound::musicPaused());
   ui.update(pad::X, 0); assert(!uisound::musicPaused());
   // Y goes to the songs; A plays the highlighted one.
   ui.update(pad::Y, 0); assert(ui.musicList);
   ui.update(pad::Down, 0); assert(ui.songIndex == 1);
   ui.update(pad::A, 0); assert(waitFor("Beta"));
   // Paused, then skipped: skipping resumes and moves to the other song; back returns.
   ui.update(pad::X, 0); assert(uisound::musicPaused());
   ui.update(pad::ZR, 0); assert(!uisound::musicPaused() && waitFor("Alpha"));
   ui.update(pad::ZL, 0); assert(waitFor("Beta"));
   // Clicking a song plays it; the round middle button pauses; the wheel moves through the list.
   ui.draw(false);
   assert(tap(900, 64 + 100 + 20).type == LibraryUI::Command::None && waitFor("Alpha"));
   tap(48 + 280, 100 + 150); assert(uisound::musicPaused());
   tap(48 + 280, 100 + 150); assert(!uisound::musicPaused());
   wheel(900, 300, -1); assert(ui.musicList && ui.songIndex == 1);
   wheel(900, 300, -1); assert(ui.songIndex == 1); // stays on the last song
   // The settings column: Y back to it, Down to Music volume, Right changes it.
   ui.update(pad::Y, 0); assert(!ui.musicList);
   ui.musicRow = 0; ui.update(pad::Down, 0); ui.update(pad::Down, 0); assert(ui.musicRow == 2);
   int volume = ui.settings.musicVolume;
   ui.update(pad::Right, 0); assert(ui.settings.musicVolume == (volume + 1) % 3);
   ui.update(pad::Down, 0); ui.update(pad::A, 0); assert(ui.settings.musicInGame);
   ui.update(pad::A, 0); assert(!ui.settings.musicInGame);
   ui.update(pad::Up, 0); ui.update(pad::Up, 0); ui.update(pad::A, 0); assert(!ui.settings.music); // Music off
   // Settings > Sound keeps only the menu sounds: two rows, so Down wraps from the second to the first.
   ui.tab = LibraryUI::TabSettings; ui.section = LibraryUI::SecSound; ui.sectionFocus = true; ui.settingRow = 1;
   ui.update(pad::Down, 0); assert(ui.settingRow == 0);
   ui.update(pad::B, 0); ui.tab = LibraryUI::TabHome;
  }
  ui.stopStorageScan();
 }
 SDL_DestroyRenderer(renderer);
 SDL_FreeSurface(surface);
 SDL_Quit();
 std::cout << "PASS: tabs, Home quit, grid select and launch, search, filters, favourites, settings rows, controls capture, synthetic-mouse suppression, right click, wheel, question cards and the Music tab.\n";
 return 0;
}
