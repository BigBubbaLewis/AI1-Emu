#pragma once
// Save files dragged onto a running game's window (PC previews): the game's pause menu takes a
// save from another emulator or device and loads it into this game.
#include <cstddef>
#include <string>

namespace save_import {

enum class Result { Ok, Empty, TooBig, WrongSize, NoSaveMemory };

// Turns a dropped file's bytes into this game's save memory (ramSize bytes) in out.
// - DeSmuME .dsv files end with a text footer; it is removed.
// - A smaller save fills the start and the rest is 0xFF (blank flash), as other emulators
//   write shorter files for the same cartridge (e.g. 32 KB vs 64 KB GBA flash).
// - exactOnly (N64, whose save memory holds every save type in one block) takes only a save
//   of exactly the same size.
inline Result prepare(std::string data, size_t ramSize, bool exactOnly, std::string& out) {
 if (!ramSize) return Result::NoSaveMemory;
 auto footer = data.find("|<--Snip above here to create a raw sav");
 if (footer != std::string::npos) data.resize(footer);
 if (data.empty()) return Result::Empty;
 // A short tail after the save is emulator information, not save data: mGBA and VBA add the
 // cartridge clock (16 bytes in mGBA) to saves of games with one, such as Pokemon.
 if (!exactOnly && data.size() > ramSize && data.size() - ramSize <= 64) data.resize(ramSize);
 if (data.size() > ramSize) return Result::TooBig;
 if (exactOnly && data.size() != ramSize) return Result::WrongSize;
 out = data;
 out.resize(ramSize, char(0xFF));
 return Result::Ok;
}

inline std::string sizeText(size_t n) {
 return n >= 1024 && n % 1024 == 0 ? std::to_string(n / 1024) + " KB" : std::to_string(n) + " bytes";
}

// What the pause menu shows after a drop.
inline std::string message(Result r, size_t fileSize, size_t ramSize) {
 switch (r) {
 case Result::Ok: return "Save imported. The game restarted with it (old save kept in backups)";
 case Result::Empty: return "That save file is empty";
 case Result::TooBig: return "That save is " + sizeText(fileSize) + ", this game's is " + sizeText(ramSize) + ". Is it for this game?";
 case Result::WrongSize: return "That save is " + sizeText(fileSize) + ", this game needs " + sizeText(ramSize) + " (a RetroArch .srm)";
 case Result::NoSaveMemory: return "This game keeps its saves as files, so a save can't be dropped here";
 }
 return {};
}

} // namespace save_import
