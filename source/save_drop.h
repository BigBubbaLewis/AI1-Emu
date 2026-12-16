#pragma once
// Runner side of save_import.h: a save file dropped on the game window while its pause menu is
// open replaces the game's save (the previous one goes to <save>.backups first) and restarts the
// game so it reads the new save. Also used by the pause menu's Import save page on every version.
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <libretro.h>
#include "app_data.h"
#include "game_session.h"
#include "save_import.h"

inline void dropSave(const std::string& file, GameSession& menu, const std::string& prefix, bool exactOnly,
                     const std::function<void()>& persist) {
 if (!menu.menuOpen()) { menu.toast("Open the pause menu, then drop the save file on the game", ui::Icon::Info); return; }
 std::string data;
 {
  std::error_code ec;
  auto path = std::filesystem::u8path(file);
  auto size = std::filesystem::file_size(path, ec);
  if (ec || std::filesystem::is_directory(path, ec)) { menu.toast("Use a save file (.sav, .srm, .dsv)", ui::Icon::Info); return; }
  if (size > (64u << 20)) { menu.toast("That file is too big to be a save", ui::Icon::Info); return; }
  std::ifstream in(path, std::ios::binary);
  data.assign(std::istreambuf_iterator<char>(in), {});
 }
 void* ram = retro_get_memory_data(RETRO_MEMORY_SAVE_RAM);
 size_t ramSize = ram ? retro_get_memory_size(RETRO_MEMORY_SAVE_RAM) : 0;
 std::string save;
 auto result = save_import::prepare(data, ramSize, exactOnly, save);
 if (result == save_import::Result::Ok) {
  persist();          // the game's current save, as it is now...
  backupSave(prefix); // ...kept in <save>.backups
  std::memcpy(ram, save.data(), ramSize);
  persist();
  retro_reset();
 }
 auto footer = data.find("|<--Snip above here");
 menu.toast(save_import::message(result, footer == std::string::npos ? data.size() : footer, ramSize),
            result == save_import::Result::Ok ? ui::Icon::Check : ui::Icon::Info);
}
