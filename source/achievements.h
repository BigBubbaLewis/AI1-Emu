// SPDX-License-Identifier: MIT - AI1 Emu contributors, 2026.
// AI1 Emu achievements: earned across every console from what AI1 Emu itself sees (play time,
// consoles, favourites, screenshots, rewinds...), never from reading a game's memory. Each
// player (platform_library.h) has their own, in their folder:
//   achievements.txt         unlocked ones and when (written by the library)
//   achievements-events.txt  counters the game screens add to (screenshots, rewinds...)
#pragma once
#include <set>
#include <string>
#include <vector>

namespace awards {

struct Award {
 const char* id;
 const char* name;
 const char* how;  // what to do, shown while locked and after
 int goal;         // in `unit`s
 const char* unit; // "" for one-off ones; "games", "hours"...
};
const std::vector<Award>& all();

struct Status {
 const Award* award = nullptr;
 int progress = 0;     // clamped to the goal
 bool unlocked = false;
 long long when = 0;   // unix time it was unlocked
};

// Something happened ("screenshot", "rewind", "state", "shortcut", "wifi", "play"). "play" also
// counts a new day played. Safe to call from game screens; nothing is unlocked here.
void note(const std::string& root, const std::string& event);

// What the library knows: games in it, play history (seconds per game) and favourites.
struct Facts {
 std::vector<std::string> library;
 std::vector<std::pair<std::string, long long>> played; // game path, seconds played
 size_t favourites = 0;
};
// Every achievement for the active player. Newly reached ones are recorded with the time and
// their names returned in `newly`.
std::vector<Status> evaluate(const std::string& root, const Facts& facts, std::vector<std::string>* newly = nullptr);

} // namespace awards
