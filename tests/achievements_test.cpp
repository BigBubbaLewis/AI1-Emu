// SPDX-License-Identifier: MIT - AI1 Emu contributors, 2026.
// Achievements: earned from play history, favourites, the library and noted events; each
// player has their own; earned ones stay earned.
#include "../source/achievements.h"
#include "../source/platform_library.h"
#include <cassert>
#include <cstdio>
#include <filesystem>
#include <string>

namespace fs = std::filesystem;

static const awards::Status& find(const std::vector<awards::Status>& list, const std::string& id) {
 for (auto& s : list) if (s.award->id == id) return s;
 assert(!"no such achievement");
 return list.front();
}

int main() {
 fs::path dir = fs::temp_directory_path() / "ai1emu-awards-test";
 fs::remove_all(dir);
 fs::create_directories(dir);
 std::string root = dir.generic_string() + "/";

 // Nothing done yet: nothing unlocked, nothing announced.
 awards::Facts facts;
 std::vector<std::string> newly;
 auto list = awards::evaluate(root, facts, &newly);
 assert(list.size() == awards::all().size() && newly.empty());
 for (auto& s : list) assert(!s.unlocked && s.progress == 0);

 // One hour of one GBA game, a few minutes on SNES and NES, two favourites.
 facts.library = {"roms/gba/a.gba", "roms/snes/b.sfc", "roms/nes/c.nes"};
 facts.played = {{"roms/gba/a.gba", 3700}, {"roms/snes/b.sfc", 120}, {"roms/nes/c.nes", 0}};
 facts.favourites = 2;
 awards::note(root, "screenshot");
 awards::note(root, "play");
 awards::note(root, "play"); // the same day counts once
 list = awards::evaluate(root, facts, &newly);
 assert(find(list, "first-game").unlocked && find(list, "consoles-3").unlocked && find(list, "hooked").unlocked && find(list, "screenshot").unlocked);
 assert(!find(list, "ten-games").unlocked && find(list, "ten-games").progress == 3);
 assert(find(list, "consoles-6").progress == 3 && find(list, "hours-10").progress == 1);
 assert(find(list, "days-7").progress == 1 && find(list, "favourites-5").progress == 2 && !find(list, "rewind").unlocked);
 assert(newly.size() == 4);
 // Asking again announces nothing new.
 newly.clear();
 list = awards::evaluate(root, facts, &newly);
 assert(newly.empty() && find(list, "hooked").unlocked && find(list, "hooked").when > 0);

 // Earned stays earned: history cleared, still unlocked.
 newly.clear();
 list = awards::evaluate(root, awards::Facts{}, &newly);
 assert(newly.empty() && find(list, "consoles-3").unlocked && find(list, "consoles-3").progress == 3);

 // Player 2 starts fresh; player 1's stay.
 assert(setActivePlayer(root, 1));
 list = awards::evaluate(root, awards::Facts{}, &newly);
 assert(!find(list, "screenshot").unlocked && !find(list, "hooked").unlocked);
 awards::note(root, "rewind");
 list = awards::evaluate(root, awards::Facts{}, &newly);
 assert(find(list, "rewind").unlocked && fs::exists(root + "profiles/player2/achievements.txt"));
 assert(setActivePlayer(root, 0));
 list = awards::evaluate(root, awards::Facts{}, &newly);
 assert(find(list, "screenshot").unlocked && !find(list, "rewind").unlocked);

 fs::remove_all(dir);
 std::puts("PASS: achievements from play history, consoles, favourites and events; once a day; earned stays earned; each player their own");
 return 0;
}
