// SPDX-License-Identifier: MIT
#include "cover_names.h"
#include <cassert>
#include <iostream>
using namespace cover_names;

int main() {
 const std::string url = "https://raw.githubusercontent.com/libretro-thumbnails/Nintendo_-_Nintendo_3DS/master/Named_Boxarts/Pokemon%20Omega%20Ruby%20%28USA%29%20%28En%2CJa%2CFr%2CDe%2CEs%2CIt%2CKo%29%20%28Rev%202%29.png";
 assert(nameFromUrl(url) == "Pokemon Omega Ruby (USA) (En,Ja,Fr,De,Es,It,Ko) (Rev 2).png");
 assert(urlWithName(url, nameFromUrl(url)) == url);

 // A symlinked picture served raw is the target's name; a PNG or a long page is not.
 assert(linkTarget("Pokemon Omega Ruby (USA) (En,Ja,Fr,De,Es,It,Ko).png") == "Pokemon Omega Ruby (USA) (En,Ja,Fr,De,Es,It,Ko).png");
 assert(linkTarget("../Named_Boxarts/Banjo-Kazooie (USA).png") == "Banjo-Kazooie (USA).png");
 assert(linkTarget(std::string("\x89PNG\r\n\x1a\n....", 12)).empty());
 assert(linkTarget("404: Not Found").empty());
 assert(linkTarget("line one\nline two.png").empty());
 assert(urlWithName(url, linkTarget("Pokemon Omega Ruby (USA) (En,Ja,Fr,De,Es,It,Ko).png")) ==
        "https://raw.githubusercontent.com/libretro-thumbnails/Nintendo_-_Nintendo_3DS/master/Named_Boxarts/Pokemon%20Omega%20Ruby%20%28USA%29%20%28En%2CJa%2CFr%2CDe%2CEs%2CIt%2CKo%29.png");

 // Simpler names: extra tags dropped, then only the first region.
 auto paper = fallbacks("Paper Mario (USA) (LodgeNet).png");
 assert(paper.size() == 1 && paper[0] == "Paper Mario (USA).png");
 auto wind = fallbacks("Legend of Zelda, The - The Wind Waker (USA, Canada).png");
 assert(wind.size() == 1 && wind[0] == "Legend of Zelda, The - The Wind Waker (USA).png");
 auto mk = fallbacks("Mario Kart DS (USA, Australia) (En,Fr,De,Es,It).png");
 assert(mk.size() == 2 && mk[0] == "Mario Kart DS (USA, Australia).png" && mk[1] == "Mario Kart DS (USA).png");
 assert(fallbacks("Pokemon Vega.png").empty());
 assert(fallbacks("Super Mario 64 (USA).png").empty());
 assert(std::string(noneNote()).find("GameTDB") != std::string::npos);
 std::cout << "PASS: cover names follow libretro links and try simpler names\n";
}
