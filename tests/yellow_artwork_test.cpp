#define SDL_MAIN_HANDLED
#include "library_ui.h"
#include "platform_library.h"
#include "game_database.h"
#include "cover_names.h"
#include <SDL.h>
#include <filesystem>
#include <fstream>
#include <vector>
#include <algorithm>
#include <cassert>
#include <cstring>
#include <cstdlib>
#include <chrono>
#include <iostream>
namespace fs = std::filesystem;
int main() {
 SDL_SetMainReady();
 SDL_setenv("SDL_VIDEODRIVER", "dummy", 1);
 assert(SDL_Init(SDL_INIT_VIDEO) == 0);
 std::string root = "build/yellow-fixture-" + std::to_string(std::chrono::high_resolution_clock::now().time_since_epoch().count());
 _putenv_s("AI1EMU_PREVIEW_ROOT", root.c_str());
 std::string title = "Pokemon - Yellow Version - Special Pikachu Edition (USA, Europe) (CGB+SGB Enhanced)";
 auto rom = root + "/roms/" + title + ".gb";
 fs::create_directories(root + "/roms");
 std::vector<char> header(512);
 header[0x143] = char(0x80);
 std::ofstream(rom, std::ios::binary).write(header.data(), header.size());
 fs::create_directories(root + "/artwork-cache/gb");
 fs::copy_file("romfs/app-icon.png", root + "/artwork-cache/gb/" + title + ".png");
 fs::create_directories(root + "/artwork-cache/gbc");
 std::ofstream(root + "/artwork-cache/gbc/" + title + ".png") << "invalid cached image";
 assert(detectPlatform(rom) == Platform::GBC);
 assert(gameTitle(rom) == title);
 auto surface = SDL_CreateRGBSurfaceWithFormat(0, 1280, 720, 32, SDL_PIXELFORMAT_ARGB8888);
 assert(surface);
 auto renderer = SDL_CreateSoftwareRenderer(surface);
 assert(renderer);
 {
  LibraryUI ui(renderer);
  ui.setGames({rom});
  ui.draw(false);
  auto key = root + "/artwork-cache/gb/" + title;
  assert(ui.images.count(key));
  // Covers decode on a background thread; the first frame shows a placeholder.
  for (int i = 0; i < 500 && !ui.artIdle(); ++i) { SDL_Delay(4); ui.draw(false); }
  assert(ui.artIdle());
  assert(ui.images[key].texture && ui.images[key].state == 1);
  ui.tab = LibraryUI::TabSettings;
  ui.section = LibraryUI::SecMap;
  ui.draw(false);
  ui.draw(false);
  assert(ui.mapState == 2 && ui.mapOwned.size() == 1);
  ui.setGames({rom, rom});
  ui.draw(false);
  assert(ui.mapOwned.size() == 1);
  // ROM hacks keep the original game code in their header (here Emerald's BPEE), so the
  // code alone must not rename them; a file named like the original still resolves.
  {
   fs::create_directories(root + "/roms/gba");
   auto gba = [&](const std::string& file) {
    std::vector<char> h(0x200, 0);
    std::memcpy(h.data() + 0xAC, "BPEE", 4);
    std::ofstream(root + "/roms/gba/" + file, std::ios::binary).write(h.data(), h.size());
    return root + "/roms/gba/" + file;
   };
   auto hack = gba("Pokemon Emerald Rogue.gba"), scene = gba("Pokemon Emerald (U).gba");
   assert(detectPlatform(hack) == Platform::GBA);
   assert(gameTitle(hack) == "Pokemon Emerald Rogue");
   assert(gameTitle(scene) == "Pokemon - Emerald Version (USA, Europe)");
   // Own covers: named like the ROM file, or like the game's title.
   fs::create_directories(root + "/covers/gba");
   fs::copy_file("romfs/app-icon.png", root + "/covers/gba/Pokemon Emerald Rogue.png");
   fs::copy_file("romfs/app-icon.png", root + "/covers/gba/Pokemon - Emerald Version (USA, Europe).png");
   assert(ui.coverFor(hack) == root + "/covers/gba/Pokemon Emerald Rogue");
   assert(ui.coverFor(scene) == root + "/covers/gba/Pokemon - Emerald Version (USA, Europe)");
   // Patched-game detection: the hack is recognised as based on Emerald, the original is not a hack.
   assert(gamePatchedFrom(hack) == "Pokemon - Emerald Version (USA, Europe)");
   assert(gamePatchedFrom(scene).empty());
   // Loose names: tags, case, accents, punctuation and versions ignored; different games kept apart.
   assert(looseNameKey("Pokemon_Unbound_v2.1") == looseNameKey("Pok\xC3\xA9mon Unbound (Hack)"));
   assert(looseNameKey("POKEMON - UNBOUND [Beta 3]") == "pokemonunbound");
   assert(looseNameKey("Pokemon Emerald") != looseNameKey("Pokemon Emerald Rogue"));
   // A hack with a versioned file name finds a cover with a similar name.
   std::vector<char> h(0x200, 0);
   std::memcpy(h.data() + 0xAC, "BPRE", 4);
   auto unbound = root + "/roms/gba/Pokemon_Unbound_v2.1.gba";
   std::ofstream(unbound, std::ios::binary).write(h.data(), h.size());
   fs::copy_file("romfs/app-icon.png", root + "/covers/gba/Pok\xC3\xA9mon Unbound.png");
   assert(gameTitle(unbound) == "Pokemon_Unbound_v2.1");
   assert(gamePatchedFrom(unbound) == "Pokemon - FireRed Version (USA, Europe)");
   assert(ui.coverFor(unbound) == root + "/covers/gba/Pok\xC3\xA9mon Unbound");
   // Cover matching beyond exact names: a 2-letter typo, a cover named with only part of the
   // game's name, and no false match between related but different games.
   const std::vector<std::string> covers = {"Pokemon Amythest", "Pokemon Sword and Shield", "Pokemon Emerald Azure", "Pokemon Phoenix Red"};
   assert(matchCover({"Pokemon Amethyst (v1.4.3)"}, covers) == 0);
   assert(matchCover({"Sword and Shield Ultimate Plus (1.2.1.2)"}, covers) == 1);
   assert(matchCover({"Pokemon Emerald Azure (0.6)"}, covers) == 2);
   assert(matchCover({"Pokemon - Emerald Version (USA, Europe)"}, covers) == -1);
   assert(matchCover({"Pokemon - FireRed Version (USA, Europe)"}, covers) == -1);
   assert(matchCover({"Pokemon Crestfall (2.1.0)"}, covers) == -1);
  }
  // Missing covers: a 3DS game is looked up on libretro-thumbnails by its file name;
  // the GB game already has its cover; a "no cover online" note stops further requests.
  {
   auto n3ds = root + "/roms/Pokemon Y (USA) (En,Ja,Fr,De,Es,It,Ko).3ds";
   std::ofstream(n3ds, std::ios::binary) << "3ds";
   ui.setGames({rom, n3ds});
   std::vector<LibraryUI::CoverJob> jobs;
   for (int i = 0; i < 4; ++i) for (auto& j : ui.missingCovers(1)) jobs.push_back(j);
   assert(jobs.size() == 1);
   assert(jobs[0].url == "https://raw.githubusercontent.com/libretro-thumbnails/Nintendo_-_Nintendo_3DS/master/Named_Boxarts/Pokemon%20Y%20%28USA%29%20%28En%2CJa%2CFr%2CDe%2CEs%2CIt%2CKo%29.png");
   assert(jobs[0].dest == root + "/artwork-cache/3ds/Pokemon Y (USA) (En,Ja,Fr,De,Es,It,Ko)");
   assert(jobs[0].alt.empty()); // no NCSD header in this stand-in, so no GameTDB ID
   fs::create_directories(root + "/artwork-cache/3ds");
   // A note from a version that tried fewer places is asked once more...
   std::ofstream(jobs[0].dest + ".none") << "No cover on libretro-thumbnails (also tried simpler names). Add your own in covers/.\n";
   ui.setGames({rom, n3ds});
   assert(ui.missingCovers(10).size() == 1);
   // ...a current note is not.
   std::ofstream(jobs[0].dest + ".none") << cover_names::noneNote() << "\n";
   ui.setGames({rom, n3ds});
   assert(ui.missingCovers(10).empty());
   // GameTDB is asked by the ID inside the file: a 3DS product code and a DS game code.
   {
    std::string cart(0x4200, '\0');
    cart.replace(0x100, 4, "NCSD"); cart[0x120] = 0x20; // first partition at 0x20 * 0x200 = 0x4000
    cart.replace(0x4100, 4, "NCCH"); cart.replace(0x4150, 10, "KTR-P-BD3E");
    auto n3ds2 = root + "/roms/Some New 3DS Game (USA).3ds";
    std::ofstream(n3ds2, std::ios::binary) << cart;
    std::string nds(0x200, '\0'); nds.replace(0x0C, 4, "AMCP");
    auto ds = root + "/roms/Some DS Game (Europe).nds";
    std::ofstream(ds, std::ios::binary) << nds;
    ui.setGames({n3ds2, ds});
    auto found = ui.missingCovers(10);
    assert(found.size() == 2);
    std::vector<std::string> alts = {found[0].alt, found[1].alt};
    assert(std::count(alts.begin(), alts.end(), "https://art.gametdb.com/3ds/box/US/BD3E.png") == 1);
    assert(std::count(alts.begin(), alts.end(), "https://art.gametdb.com/ds/box/EN/AMCP.png") == 1);
   }
   ui.coverArrived(key); // reloading a cover is safe and draws again
   ui.draw(false);
  }
  // A Windows icon beside a game: its embedded PNG is found by offset and size from the
  // icon directory (a large PNG, so a wrongly read size would cut it short).
  {
   fs::create_directories(root + "/nearby");
   auto game = root + "/nearby/Some Game (USA).gba";
   std::ofstream(game, std::ios::binary) << "gba";
   std::ifstream png("romfs/app-icon.png", std::ios::binary);
   std::vector<char> pngBytes((std::istreambuf_iterator<char>(png)), {});
   assert(pngBytes.size() > 100000);
   auto le = [](std::vector<char>& v, uint32_t x, int n) { for (int i = 0; i < n; ++i) v.push_back(char((x >> (8 * i)) & 255)); };
   std::vector<char> ico;
   le(ico, 0, 2); le(ico, 1, 2); le(ico, 1, 2);                // icon directory, one image
   ico.push_back(0); ico.push_back(0); ico.push_back(0); ico.push_back(0); // 256x256, no palette
   le(ico, 1, 2); le(ico, 32, 2); le(ico, uint32_t(pngBytes.size()), 4); le(ico, 22, 4);
   ico.insert(ico.end(), pngBytes.begin(), pngBytes.end());
   std::ofstream(root + "/nearby/Some_Game.ico", std::ios::binary).write(ico.data(), ico.size());
   ui.setGames({game});
   assert(ui.coverFor(game) == root + "/nearby/Some_Game");
   ui.art(root + "/nearby/Some_Game");
   for (int i = 0; i < 500 && !ui.artIdle(); ++i) { SDL_Delay(4); ui.draw(false); }
   assert(ui.images[root + "/nearby/Some_Game"].state == 1);
   ui.tab = LibraryUI::TabHome;
  }
  ui.stopStorageScan();
 }
 SDL_DestroyRenderer(renderer);
 SDL_FreeSurface(surface);
 SDL_Quit();
 std::cout << "PASS: enhanced GB header selects GBC while Yellow resolves GB database and renders cached GB cover in actual UI\n";
 return 0;
}
