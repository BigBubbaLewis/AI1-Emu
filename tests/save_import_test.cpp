// Save files dropped on a game's pause menu (PC previews): what save_import::prepare accepts.
#include "save_import.h"
#include <cassert>
#include <cstdio>
#include <string>

int main() {
 using save_import::Result;
 std::string out;
 // Same size: taken as it is.
 std::string gba(64 * 1024, 'a');
 assert(save_import::prepare(gba, 64 * 1024, false, out) == Result::Ok && out == gba);
 // Smaller (another emulator's 32 KB file for 64 KB flash): start filled, rest blank 0xFF.
 std::string half(32 * 1024, 'b');
 assert(save_import::prepare(half, 64 * 1024, false, out) == Result::Ok);
 assert(out.size() == 64 * 1024 && out.compare(0, half.size(), half) == 0 && out.back() == char(0xFF));
 // Bigger than the game's save memory: refused, the message says both sizes.
 assert(save_import::prepare(gba, 8 * 1024, false, out) == Result::TooBig);
 assert(save_import::message(Result::TooBig, 64 * 1024, 8 * 1024).find("64 KB") != std::string::npos);
 assert(save_import::message(Result::TooBig, 64 * 1024, 8 * 1024).find("8 KB") != std::string::npos);
 // mGBA's 128 KB flash save with its 16-byte clock after it (a Pokemon hack's .sav): clock dropped.
 std::string flash(128 * 1024, 'f');
 assert(save_import::prepare(flash + std::string(16, '\x26'), 128 * 1024, false, out) == Result::Ok && out == flash);
 // ...but not a much longer file.
 assert(save_import::prepare(flash + std::string(4096, 'x'), 128 * 1024, false, out) == Result::TooBig);
 // DeSmuME .dsv: its text footer is removed.
 std::string ds(512 * 1024, 'c');
 std::string dsv = ds + "|<--Snip above here to create a raw sav by excluding this DeSmuME savedata footer:" + std::string(40, '\x01');
 assert(save_import::prepare(dsv, 512 * 1024, false, out) == Result::Ok && out == ds);
 // N64: only the same size.
 assert(save_import::prepare(std::string(2048, 'e'), 0x48800, true, out) == Result::WrongSize);
 assert(save_import::prepare(std::string(0x48800, 'e'), 0x48800, true, out) == Result::Ok);
 // Empty files and games without save memory (saves kept as files, e.g. PSP).
 assert(save_import::prepare("", 8192, false, out) == Result::Empty);
 assert(save_import::prepare(gba, 0, false, out) == Result::NoSaveMemory);
 std::puts("PASS: dropped saves: same size, shorter files padded, too big refused, .dsv footer removed, N64 exact size, empty and file-based saves refused");
 return 0;
}
