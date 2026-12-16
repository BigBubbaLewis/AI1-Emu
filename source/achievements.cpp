// SPDX-License-Identifier: MIT - AI1 Emu contributors, 2026.
#include "achievements.h"
#include "platform_library.h"
#include <algorithm>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

namespace fs = std::filesystem;

namespace awards {

const std::vector<Award>& all() {
 static const std::vector<Award> list = {
  {"first-game", "First steps", "Play your first game", 1, ""},
  {"ten-games", "Collector", "Play 10 different games", 10, "games"},
  {"consoles-3", "Explorer", "Play games on 3 consoles", 3, "consoles"},
  {"consoles-6", "World tour", "Play games on 6 consoles", 6, "consoles"},
  {"hooked", "Hooked", "Play one game for an hour", 60, "minutes"},
  {"hours-10", "Dedicated", "Play for 10 hours in all", 10, "hours"},
  {"hours-50", "Lifer", "Play for 50 hours in all", 50, "hours"},
  {"days-7", "Regular", "Play on 7 different days", 7, "days"},
  {"favourites-5", "Favourites", "Mark 5 games as favourites", 5, "favourites"},
  {"library-25", "Bookshelf", "Have 25 games in your library", 25, "games"},
  {"screenshot", "Shutterbug", "Take a screenshot in a game", 1, ""},
  {"rewind", "Second chance", "Rewind a game", 1, ""},
  {"state", "Bookmark", "Save a state from the game menu", 1, ""},
  {"shortcut", "Quick start", "Make a shortcut to a game", 1, ""},
  {"wifi", "Home network", "Sync with your PC on home Wi-Fi", 1, ""},
 };
 return list;
}

namespace {
std::string folder(const std::string& root) { return profileRoot(root); }

std::map<std::string, std::string> readTabbed(const std::string& path) {
 std::map<std::string, std::string> out;
 std::ifstream in(fs::u8path(path));
 std::string line;
 while (std::getline(in, line)) {
  if (!line.empty() && line.back() == '\r') line.pop_back();
  auto tab = line.find('\t');
  if (tab != std::string::npos && tab > 0) out[line.substr(0, tab)] = line.substr(tab + 1);
 }
 return out;
}

bool writeTabbed(const std::string& path, const std::map<std::string, std::string>& values) {
 std::error_code ec;
 fs::create_directories(fs::u8path(path).parent_path(), ec);
 std::string tmp = path + ".tmp";
 {
  std::ofstream out(fs::u8path(tmp), std::ios::trunc);
  for (auto& [k, v] : values) out << k << '\t' << v << '\n';
  if (!out) return false;
 }
 fs::rename(fs::u8path(tmp), fs::u8path(path), ec);
 return !ec;
}

long long number(const std::map<std::string, std::string>& m, const std::string& k) {
 auto it = m.find(k);
 if (it == m.end()) return 0;
 try { return std::stoll(it->second); } catch (...) { return 0; }
}

std::string today() {
 std::time_t now = std::time(nullptr);
 char text[16] = "";
 if (std::tm* t = std::localtime(&now)) std::strftime(text, sizeof text, "%Y%m%d", t);
 return text;
}
} // namespace

void note(const std::string& root, const std::string& event) {
 std::string path = folder(root) + "achievements-events.txt";
 auto events = readTabbed(path);
 events[event] = std::to_string(number(events, event) + 1);
 if (event == "play") {
  std::string day = today();
  if (events["last-day"] != day) { events["last-day"] = day; events["days"] = std::to_string(number(events, "days") + 1); }
 }
 writeTabbed(path, events);
}

std::vector<Status> evaluate(const std::string& root, const Facts& facts, std::vector<std::string>* newly) {
 auto events = readTabbed(folder(root) + "achievements-events.txt");
 std::string unlockedPath = folder(root) + "achievements.txt";
 auto unlocked = readTabbed(unlockedPath);
 long long total = 0, longest = 0;
 int gamesPlayed = 0;
 std::set<int> consoles;
 for (auto& [game, seconds] : facts.played) {
  ++gamesPlayed;
  total += std::max(0LL, seconds);
  longest = std::max(longest, seconds);
  Platform p = detectPlatform(game);
  if (p != Platform::Unknown) consoles.insert(int(p));
 }
 auto progressOf = [&](const std::string& id) -> long long {
  if (id == "first-game" || id == "ten-games") return gamesPlayed;
  if (id == "consoles-3" || id == "consoles-6") return (long long)(consoles.size());
  if (id == "hooked") return longest / 60;
  if (id == "hours-10" || id == "hours-50") return total / 3600;
  if (id == "days-7") return number(events, "days");
  if (id == "favourites-5") return (long long)(facts.favourites);
  if (id == "library-25") return (long long)(facts.library.size());
  return number(events, id); // one-off events: screenshot, rewind, state, shortcut, wifi
 };
 std::vector<Status> out;
 bool changed = false;
 long long now = (long long)std::time(nullptr);
 for (auto& a : all()) {
  Status s;
  s.award = &a;
  s.progress = int(std::min<long long>(a.goal, progressOf(a.id)));
  s.when = number(unlocked, a.id);
  s.unlocked = s.when > 0;
  if (!s.unlocked && s.progress >= a.goal) {
   s.unlocked = true; s.when = now;
   unlocked[a.id] = std::to_string(now);
   changed = true;
   if (newly) newly->push_back(a.name);
  }
  if (s.unlocked) s.progress = a.goal; // earned stays earned, even if a game is removed later
  out.push_back(s);
 }
 if (changed) writeTabbed(unlockedPath, unlocked);
 return out;
}

} // namespace awards
