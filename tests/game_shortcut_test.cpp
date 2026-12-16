// SPDX-License-Identifier: MIT - AI1 Emu contributors, 2026.
// Game shortcuts: safe names, the icon files (PNG, ICO) and the Switch launcher NRO's title.
#define STB_IMAGE_IMPLEMENTATION
#include "../source/third_party/stb_image.h"
#include "../source/game_shortcut.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

namespace fs = std::filesystem;

static std::vector<unsigned char> readAll(const fs::path& p) {
 std::ifstream f(p, std::ios::binary);
 return {std::istreambuf_iterator<char>(f), {}};
}

int main() {
 // Names safe as file names everywhere, readable, never empty.
 assert(shortcut::safeName("Pokemon: Red Version") == "Pokemon - Red Version");
 assert(shortcut::safeName("  \"Quoted\" / Game?  ") == "Quoted - Game");
 assert(shortcut::safeName("") == "Game");
 assert(shortcut::safeName("$%`") == "Game");
 assert(shortcut::safeName(std::string(100, 'A')).size() == 60);

 fs::path dir = fs::temp_directory_path() / "ai1emu-shortcut-test";
 fs::remove_all(dir);
 fs::create_directories(dir);

 // A 40 x 20 picture: left half red, right half blue.
 std::vector<unsigned char> px(40 * 20 * 4);
 for (int y = 0; y < 20; ++y)
  for (int x = 0; x < 40; ++x) {
   unsigned char* p = &px[size_t(y * 40 + x) * 4];
   p[0] = x < 20 ? 255 : 0; p[1] = 0; p[2] = x < 20 ? 0 : 255; p[3] = 255;
  }
 std::string cover = (dir / "cover").string();
 assert(shortcut::writePng(cover + ".png", px.data(), 40, 20));
 // The PNG reads back exactly.
 int w = 0, h = 0, c = 0;
 unsigned char* back = stbi_load((cover + ".png").c_str(), &w, &h, &c, 4);
 assert(back && w == 40 && h == 20 && std::memcmp(back, px.data(), px.size()) == 0);
 stbi_image_free(back);

 // Square icon: the picture fits the width, centred, transparent above and below.
 auto icon = shortcut::squareIcon(cover, 64);
 assert(icon.size() == 64 * 64 * 4);
 auto at = [&](int x, int y) { return &icon[size_t(y * 64 + x) * 4]; };
 assert(at(32, 0)[3] == 0 && at(32, 63)[3] == 0);           // edges transparent
 assert(at(5, 32)[0] == 255 && at(5, 32)[3] == 255);         // red on the left
 assert(at(58, 32)[2] == 255 && at(58, 32)[0] == 0);         // blue on the right
 assert(shortcut::squareIcon((dir / "missing").string(), 64).empty());

 // ICO: one 256 x 256 entry holding a PNG.
 auto big = shortcut::squareIcon(cover, 256);
 assert(shortcut::writeIco((dir / "game.ico").string(), big.data(), 256));
 auto ico = readAll(dir / "game.ico");
 assert(ico.size() > 22 && ico[2] == 1 && ico[4] == 1 && ico[6] == 0 && ico[7] == 0);
 uint32_t size = ico[14] | (ico[15] << 8) | (ico[16] << 16) | (uint32_t(ico[17]) << 24);
 uint32_t offset = ico[18] | (ico[19] << 8) | (ico[20] << 16) | (uint32_t(ico[21]) << 24);
 assert(offset == 22 && size == ico.size() - 22 && ico[22] == 0x89 && ico[23] == 'P');
 // An .ico picture beside a game (a PC library cover) also makes the shortcut icon.
 auto fromIco = shortcut::squareIcon((dir / "game").string(), 64);
 assert(fromIco.size() == size_t(64) * 64 * 4);
 assert(fromIco[(32 * 64 + 32) * 4 + 3] == 255 && fromIco[3] == 0); // picture in the middle, clear above

 // Switch launcher: the stub's NACP title becomes the game's name in every language, and
 // nothing else changes.
 std::vector<unsigned char> stub(0x200 + 0x38 + 0x4000, 0xAB);
 std::memcpy(&stub[0x10], "NRO0", 4);
 uint32_t nroSize = 0x200;
 for (int i = 0; i < 4; ++i) stub[0x18 + i] = (unsigned char)(nroSize >> (8 * i));
 std::memcpy(&stub[nroSize], "ASET", 4);
 auto put64 = [&](size_t pos, uint64_t v) { for (int i = 0; i < 8; ++i) stub[pos + size_t(i)] = (unsigned char)(v >> (8 * i)); };
 put64(nroSize + 0x08, 0); put64(nroSize + 0x10, 0); // no icon
 put64(nroSize + 0x18, 0x38); put64(nroSize + 0x20, 0x4000); // NACP right after the header
 put64(nroSize + 0x28, 0); put64(nroSize + 0x30, 0);
 auto nro = shortcut::launcherNro(stub, "Pok\xC3\xA9mon Emerald");
 assert(nro.size() == stub.size());
 size_t nacp = nroSize + 0x38;
 for (int lang = 0; lang < 16; ++lang) {
  const char* name = reinterpret_cast<const char*>(&nro[nacp + size_t(lang) * 0x300]);
  assert(std::strcmp(name, "Pok\xC3\xA9mon Emerald") == 0);
  assert(nro[nacp + size_t(lang) * 0x300 + 0x200] == 0xAB); // author untouched
 }
 assert(std::memcmp(nro.data(), stub.data(), nacp) == 0); // code untouched
 assert(nro[nacp + 0x3000] == 0xAB);                      // the rest of the NACP untouched
 // Not an NRO, or no assets: nothing.
 assert(shortcut::launcherNro(std::vector<unsigned char>(100, 0), "x").empty());
 auto noAssets = stub; std::memcpy(&noAssets[nroSize], "XXXX", 4);
 assert(shortcut::launcherNro(noAssets, "x").empty());

 fs::remove_all(dir);
 std::puts("PASS: shortcut names, PNG and ICO icons, cover scaling, Switch launcher title");
 return 0;
}
