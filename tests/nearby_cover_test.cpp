// Pictures beside game files (a folder of games with their icons): loose names, numbers kept.
#include "game_database.h"
#include "platform_library.h"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

static std::string pick(const std::string& game, const std::vector<std::string>& pictures) {
 int i = matchNearbyPicture({game}, pictures);
 return i < 0 ? std::string() : pictures[size_t(i)];
}

int main() {
 const std::vector<std::string> pictures = {
  "Pokemon_Black", "Pokemon_Black_2", "Pokemon_White_2", "Pokemon_White", "Zelda_Majoras_Mask",
  "Zelda_Ocarina_of_Time", "The_Legend_of_Zelda_A_Link_to_the_Past", "Super_Mario_64", "Super_Mario_Bros_3",
  "New_Super_Mario_Bros", "Super_Mario_World", "Pokemon-Emerald-Seaglass", "Sonic Advance (USA) (En,Ja)",
  "Kirby_64_The_Crystal_Shards", "Pokemon_Crystal", "icon-2", "download (1)", "Mario_Kart_64", "Mario_Kart_DS"};
 assert(pick("Pokemon - Black Version (USA, Europe) (NDSi Enhanced)", pictures) == "Pokemon_Black");
 assert(pick("Pokemon - Black Version 2 (USA, Europe) (NDSi Enhanced)", pictures) == "Pokemon_Black_2");
 assert(pick("Pokemon - White Version (USA, Europe)", pictures) == "Pokemon_White");
 assert(pick("Pokemon - White Version 2 (USA, Europe)", pictures) == "Pokemon_White_2");
 assert(pick("Legend of Zelda, The - Majora's Mask (USA)", pictures) == "Zelda_Majoras_Mask");
 assert(pick("Legend of Zelda, The - Ocarina of Time (USA) (Rev 2)", pictures) == "Zelda_Ocarina_of_Time");
 assert(pick("Legend of Zelda, The - A Link to the Past (USA)", pictures) == "The_Legend_of_Zelda_A_Link_to_the_Past");
 assert(pick("Super Mario 64 (USA)", pictures) == "Super_Mario_64");
 assert(pick("Super Mario Bros. 3 (USA) (Rev 1) (Virtual Console)", pictures) == "Super_Mario_Bros_3");
 assert(pick("New Super Mario Bros. (USA, Australia)", pictures) == "New_Super_Mario_Bros");
 assert(pick("Super Mario World (USA)", pictures) == "Super_Mario_World");
 assert(pick("Pokemon-Emerald-Seaglass", pictures) == "Pokemon-Emerald-Seaglass");
 assert(pick("Sonic Advance (USA) (En,Ja)", pictures) == "Sonic Advance (USA) (En,Ja)");
 assert(pick("Kirby 64 - The Crystal Shards (USA)", pictures) == "Kirby_64_The_Crystal_Shards");
 assert(pick("Pokemon - Crystal Version (USA, Europe) (Rev 1)", pictures) == "Pokemon_Crystal");
 assert(pick("Mario Kart DS (USA, Australia)", pictures) == "Mario_Kart_DS");
 // No picture of its own: a related hack or a single shared word is not taken.
 assert(pick("Pokemon - Emerald Version (USA, Europe)", pictures).empty());
 assert(pick("Super Mario Bros. (World)", pictures).empty());
 // A remake or sequel with a number the picture lacks is another game (it gets downloaded box art).
 assert(pick("Legend of Zelda, The - Ocarina of Time 3D (USA) (En,Fr,Es) (Rev 1)", pictures).empty());
 assert(pick("Legend of Zelda, The - Majora's Mask 3D (USA) (En,Fr,Es) (Rev 1)", pictures).empty());
 assert(pick("Download", pictures) == "download (1)"); // same name is still the same name
 // Two equally specific pictures: none rather than a guess.
 assert(pick("Super Mario Kart Bros", {"Super_Mario", "Mario_Kart"}).empty());
#ifndef __SWITCH__
 // An extracted Wii U game is listed by its program (code/<name>.rpx) and named from meta/meta.xml.
 {const std::string d = "build/nearby-fixture/wiiu/Game/";
  std::filesystem::create_directories(d + "code"); std::filesystem::create_directories(d + "meta");
  std::ofstream(d + "code/U-King.rpx") << "x";
  std::ofstream(d + "meta/meta.xml") << "<?xml version=\"1.0\"?>\n<menu>\n  <longname_en type=\"string\" length=\"512\">Zelda &amp; Friends</longname_en>\n</menu>\n";
  assert(gameTitle(d + "code/U-King.rpx") == "Zelda & Friends");}
#endif
 std::cout << "PASS: pictures beside games matched loosely (numbers, apostrophes, tags), most specific wins, ties rejected; Wii U names from meta.xml\n";
}
