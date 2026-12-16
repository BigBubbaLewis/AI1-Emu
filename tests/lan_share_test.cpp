// Home Wi-Fi sync, end to end on this computer: a "PC" data folder shared with LanShare and a
// "device" data folder synced with LanSync over the loopback network (found through
// home-pc.txt, as a device finds the PC it used last).
#include "lan_share.h"
#include "platform_library.h"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <thread>
namespace fs = std::filesystem;

static void put(const fs::path& p, const std::string& data) { fs::create_directories(p.parent_path()); std::ofstream(p, std::ios::binary) << data; }
static std::string get(const fs::path& p) { std::ifstream in(p, std::ios::binary); std::ostringstream s; s << in.rdbuf(); return s.str(); }
static void age(const fs::path& p, int seconds) { fs::last_write_time(p, fs::file_time_type::clock::now() - std::chrono::seconds(seconds)); }

// The PC's answer when a device asks to pair (1 allow, 0 deny), and the last sync message.
static lan::LanShare* pcShare = nullptr;
static int pairAnswer = 1;
static std::string lastStatus;
static void runSync(lan::LanSync& sync, const std::string& root, bool games, int& gotGames, int& gotSaves, bool quietRun = false) {
 sync.start(root, scanLibrary(root), games, quietRun);
 std::string status; bool done = false, quiet = false;
 for (int i = 0; i < 1500 && !done; ++i) {
  if (sync.poll(status, done, gotGames, gotSaves, quiet)) lastStatus = status;
  std::string device, code;
  if (pcShare && pcShare->pairRequest(device, code)) { assert(code.size() == 6 && !device.empty()); pcShare->answerPair(pairAnswer == 1); }
  std::this_thread::sleep_for(std::chrono::milliseconds(10));
 }
 assert(done);
 if (sync.poll(status, done, gotGames, gotSaves, quiet)) lastStatus = status;
 sync.cancel();
}

int main() {
 assert(lan::isPrivateIPv4(0xC0A80102) && lan::isPrivateIPv4(0x0A000001) && lan::isPrivateIPv4(0xAC100001) && lan::isPrivateIPv4(0x7F000001));
 assert(!lan::isPrivateIPv4(0x08080808) && !lan::isPrivateIPv4(0xAC200001));
 assert(lan::validPart("gba/a.gba", ".sav") && lan::validPart("gba/a.gba", ".files/x/y.dat") && lan::validPart("@psp", "ULUS1/DATA.BIN"));
 assert(!lan::validPart("gba/a.gba", "../x") && !lan::validPart("gba/a.gba", ".files/../../x") && !lan::validPart("@psp", "../x"));
 assert(!lan::validPart("@psp", "/etc/x") && !lan::validPart("gba/a.gba", "x.sav") && !lan::validPart("@psp", "a\\b") && !lan::validPart("@psp", "C:x"));
 // AutoTune profiles: only "<16 hex device id>/<console>/<game>.profile".
 assert(lan::validPart("@autotune", "0123456789abcdef/n64/some game.z64.profile"));
 assert(!lan::validPart("@autotune", "0123456789abcdef/n64/some game.z64.profile.bak") && !lan::validPart("@autotune", "0123456789abcdef/journal.txt"));
 assert(!lan::validPart("@autotune", "XYZ/n64/a.profile") && !lan::validPart("@autotune", "0123456789abcdef/../a.profile") && !lan::validPart("@autotune", "0123456789abcdef/N64/a.profile"));
 assert(!lan::validPart("@autotune", "0123456789abcdef/n64/x/a.profile") && !lan::validPart("@autotune", "0123456789abcdef/n64/.profile"));
 assert(lan::autotuneDeviceOf("0123456789abcdef/n64/a.profile") == "0123456789abcdef" && lan::autotuneDeviceOf("nope/n64/a.profile").empty());

 lan::loopbackOnly = true;
 lan::skipOwnShare = false; // the PC and the device are one program here
 lan::tcpPort = 47190; lan::udpPort = 47191; // not the real ports: a copy of AI1 Emu may be sharing on this PC
 fs::path base = fs::temp_directory_path() / "ai1emu-lan-test";
 fs::remove_all(base);
 std::string pc = (base / "pc").generic_string() + "/", dev = (base / "dev").generic_string() + "/";
 // PC: two games (one a disc with its track), a save for the first. Device: the first game
 // in another folder, no save; it has never synced.
 put(pc + "roms/gba/Alpha.gba", std::string(4096, 'A'));
 put(pc + "roms/ps1/Disc.cue", "FILE \"Disc.bin\" BINARY\n  TRACK 01 MODE2/2352\n");
 put(pc + "roms/ps1/Disc.bin", std::string(300000, 'D'));
 put(pc + "roms/wiiu/Big.wux", "not shared to devices");
 put(dev + "roms/gba/handheld/Alpha.gba", std::string(4096, 'A'));
 std::string pcSave = gameSavePrefix(pc, pc + "roms/gba/Alpha.gba") + ".sav";
 put(pcSave, "save from the PC");
 age(pcSave, 600);
 put(dev + "home-pc.txt", "127.0.0.1\n");

 lan::LanShare share;
 std::string error;
 assert(share.start(pc, scanLibrary(pc), error));
 assert(share.sharedCount() >= 3);

 pcShare = &share;
 lan::LanSync sync;
 int games = 0, saves = 0;
 // 0. Pairing. An automatic sync from a device the PC has not allowed gets nothing and asks nothing.
 runSync(sync, dev, true, games, saves, true);
 assert(games == 0 && saves == 0 && lastStatus.find("Not paired") != std::string::npos && share.pairedCount() == 0);
 // Asking: the PC says no.
 pairAnswer = 0;
 runSync(sync, dev, true, games, saves);
 assert(games == 0 && saves == 0 && lastStatus.find("did not allow") != std::string::npos && share.pairedCount() == 0);
 assert(!fs::exists(dev + "roms/ps1/Disc.bin"));
 pairAnswer = 1; // from here on the PC allows it (once; it is remembered)

 // 1. First sync: the device pairs, then gets the PC's save and the disc game (with its track); not Wii U.
 runSync(sync, dev, true, games, saves);
 assert(sync.pcFound() && share.pairedCount() == 1 && fs::exists(pc + "wifi-paired.txt") && fs::exists(dev + "wifi-device.txt"));
 assert(games == 1 && saves == 1);
 assert(get(dev + "roms/ps1/Disc.bin").size() == 300000 && fs::exists(dev + "roms/ps1/Disc.cue"));
 assert(!fs::exists(dev + "roms/wiiu/Big.wux"));
 assert(!fs::exists(dev + "roms/ps1/Disc.bin.part"));
 std::string devSave = gameSavePrefix(dev, dev + "roms/gba/handheld/Alpha.gba") + ".sav";
 assert(get(devSave) == "save from the PC");

 // 2. Played on the device: its save goes to the PC; the PC's old save is backed up.
 put(devSave, "played on the device");
 runSync(sync, dev, false, games, saves);
 assert(saves == 0 && get(pcSave) == "played on the device");
 bool backedUp = false;
 for (auto& e : fs::recursive_directory_iterator(pc + "saves/wifi-backups")) if (e.is_regular_file() && get(e.path()) == "save from the PC") backedUp = true;
 assert(backedUp);

 // 3. Played on the PC (or another device): the device gets it before the game starts.
 put(pcSave, "played on the PC");
 sync.beforeGame(dev, dev + "roms/gba/handheld/Alpha.gba");
 assert(get(devSave) == "played on the PC");

 // 4. Both changed: the newer one wins, the other is kept in a backup.
 put(pcSave, "older PC save"); age(pcSave, 3600);
 put(devSave, "newer device save");
 runSync(sync, dev, false, games, saves);
 assert(get(pcSave) == "newer device save" && get(devSave) == "newer device save");
 assert(lastStatus.find("newer one was kept") != std::string::npos); // the player is told

 // 5. Nothing changed: nothing moves.
 runSync(sync, dev, true, games, saves);
 assert(games == 0 && saves == 0);

 // 6. PSP memory stick saves sync as a whole folder.
 put(pc + "roms/psp/Game.iso", std::string(2048, 'P'));
 put(pc + "saves/psp/PSP/SAVEDATA/ULUS10000/DATA.BIN", "psp save");
 assert(share.start(pc, scanLibrary(pc), error)); // library rescanned on the PC
 runSync(sync, dev, true, games, saves);
 assert(games == 1 && get(dev + "saves/psp/PSP/SAVEDATA/ULUS10000/DATA.BIN") == "psp save");

 // 6a. A download that dropped part way carries on from the bytes already saved (.part).
 {
  std::string whole;
  for (int i = 0; i < 700000; ++i) whole += char('a' + (i * 7 + i / 1000) % 26);
  put(pc + "roms/nes/Resume.nes", whole);
  // Marked bytes: they stay, which shows only the rest was fetched (a real .part holds the start).
  put(dev + "roms/nes/Resume.nes.part", std::string(300000, 'Z'));
  assert(share.start(pc, scanLibrary(pc), error));
  runSync(sync, dev, true, games, saves);
  assert(games == 1 && get(dev + "roms/nes/Resume.nes") == std::string(300000, 'Z') + whole.substr(300000));
  assert(!fs::exists(dev + "roms/nes/Resume.nes.part"));
 }

 // 6b. AutoTune profiles: the device's own go up as a backup, other devices' come down as
 //     copies, and neither side's own profiles are ever replaced by another device's.
 {
  const std::string devId = "aaaaaaaaaaaaaaaa", pcId = "bbbbbbbbbbbbbbbb", thirdId = "cccccccccccccccc";
  put(dev + "autotune/device.txt", "id=" + devId + "\nname=Handheld\n");
  put(pc + "autotune/device.txt", "id=" + pcId + "\nname=PC\n");
  std::string mine = "autotune/profiles/" + devId + "/gba/alpha.gba.profile";
  std::string pcOwn = "autotune/profiles/" + pcId + "/gba/alpha.gba.profile";
  std::string third = "autotune/profiles/" + thirdId + "/gba/alpha.gba.profile";
  put(dev + mine, "device profile");
  put(dev + mine + ".bak", "device backup (not synced)");
  put(pc + pcOwn, "pc profile");
  put(pc + third, "third device profile");
  put(dev + pcOwn, "stale copy of the pc profile on the device"); age(dev + pcOwn, -7200);
  runSync(sync, dev, true, games, saves);
  assert(saves == 0); // profiles are not counted as game saves
  assert(get(pc + mine) == "device profile");                  // backed up on the PC
  assert(get(dev + third) == "third device profile");          // copy of another device's
  assert(get(pc + pcOwn) == "pc profile");                     // the PC's own never replaced
  assert(get(dev + pcOwn) == "pc profile");                    // the device's copy follows the PC
  assert(!fs::exists(pc + mine + ".bak"));
  // The PC's copy of the device's profile changes (another device uploaded under its id?):
  // the device keeps its own.
  put(pc + mine, "someone else's version"); age(pc + mine, -7200);
  runSync(sync, dev, true, games, saves);
  assert(get(dev + mine) == "device profile" && get(pc + mine) == "device profile");
  // A profile reset on the device does not come back from the PC.
  fs::remove(dev + mine);
  runSync(sync, dev, true, games, saves);
  assert(!fs::exists(dev + mine));
 }

 // 6c. Music and settings: songs go both ways; the look and sounds follow the newer side, and
 //     every other setting stays as it was on each side.
 {
  const auto npos = std::string::npos;
  assert(lan::validPart("@music", "Song.MP3") && lan::validPart("@music", "a.wav"));
  assert(!lan::validPart("@music", "x/a.mp3") && !lan::validPart("@music", ".a.mp3") && !lan::validPart("@music", "a.txt") && !lan::validPart("@music", "../a.mp3"));
  assert(lan::validPart("@settings", "settings.txt") && !lan::validPart("@settings", "other.txt"));
  assert(!lan::applySharedSettings(dev, "not settings\ntheme=x\n"));
  put(pc + "themes/music/PC Song.mp3", std::string(200000, 'S'));
  put(dev + "themes/music/Device Song.mp3", std::string(1000, 'd'));
  put(dev + "themes/music/notes.txt", "not a song");
  put(pc + "settings.txt", "# AI1 Emu settings\ntheme=dark\nsort=2\nmusic=1\nmusic_volume=2\n");
  age(pc + "settings.txt", 600);
  put(dev + "settings.txt", "# AI1 Emu settings\ntheme=white\nsort=1\nlan_share=0\n");
  age(dev + "settings.txt", 3600); // changed longer ago than the PC's: the PC's look wins
  runSync(sync, dev, true, games, saves);
  assert(saves == 0); // songs and settings are not counted as saves
  assert(get(dev + "themes/music/PC Song.mp3") == std::string(200000, 'S'));
  assert(get(pc + "themes/music/Device Song.mp3") == std::string(1000, 'd'));
  assert(!fs::exists(pc + "themes/music/notes.txt"));
  std::string d = get(dev + "settings.txt");
  assert(d.find("theme=dark\n") != npos && d.find("music=1\n") != npos && d.find("music_volume=2\n") != npos);
  assert(d.find("sort=1\n") != npos && d.find("lan_share=0\n") != npos && d.find("theme=white") == npos);
  assert(get(pc + "settings.txt").find("sort=2\n") != npos);
  assert(lastStatus.find("1 song") != npos && lastStatus.find("your settings") != npos);
  assert(share.takeLookChanged()); // the device's song went up
  // Changed on the device afterwards: the PC follows, keeping its own other settings.
  put(dev + "settings.txt", "# AI1 Emu settings\ntheme=ocean\nsort=1\nmusic=1\nmusic_volume=2\n");
  put(dev + "themes/my-theme.theme", "name=My theme\nbase=white\naccent=#112233\n");
  runSync(sync, dev, true, games, saves);
  std::string p = get(pc + "settings.txt");
  assert(p.find("theme=ocean\n") != npos && p.find("sort=2\n") != npos && p.find("theme=dark") == npos);
  assert(get(pc + "themes/my-theme.theme").find("accent=#112233") != npos);
  assert(share.takeLookChanged() && !share.takeLookChanged());
  // Nothing changed: nothing moves, and the settings stay put on both sides.
  runSync(sync, dev, true, games, saves);
  assert(lastStatus.find("Up to date") != npos);
  // Turned off on the device: songs and settings stay where they are.
  put(dev + "settings.txt", "# AI1 Emu settings\ntheme=forest\nsync_extras=0\n");
  put(pc + "themes/music/New.mp3", "new song");
  runSync(sync, dev, true, games, saves);
  assert(!fs::exists(dev + "themes/music/New.mp3") && get(pc + "settings.txt").find("theme=ocean\n") != npos);
 }

 // 6d. Players: player 1 keeps the original folders; a device playing as player 2 syncs only
 //     player 2's saves, into player 2's folder on the PC.
 {
  std::string game = dev + "roms/gba/handheld/Alpha.gba";
  assert(activePlayer(dev) == 0 && playerRoot(dev, 0) == dev && profileRoot(dev) == dev);
  std::string p1 = gameSavePrefix(dev, game);
  assert(p1 + ".sav" == devSave);
  assert(setActivePlayer(dev, 1) && activePlayer(dev) == 1);
  std::string p2 = gameSavePrefix(dev, game);
  assert(p2 != p1 && p2.rfind(dev + "profiles/player2/saves/gba/", 0) == 0);
  put(p2 + ".sav", "player two save");
  runSync(sync, dev, false, games, saves);
  assert(get(gameSavePrefixIn(pc, playerRoot(pc, 1), pc + "roms/gba/Alpha.gba") + ".sav") == "player two save");
  assert(get(pcSave) == "newer device save" && get(devSave) == "newer device save"); // player 1's untouched
  assert(activePlayer(pc) == 0);
  assert(setActivePlayer(dev, 0) && gameSavePrefix(dev, game) == p1);
  assert(!setActivePlayer(dev, 4));
 }

 // 6e. Games go both ways: the device sends the PC the games it does not have (a disc's track
 //     first), carrying on from what the PC already got; files the PC has are not sent again.
 {
  std::string mine;
  for (int i = 0; i < 600000; ++i) mine += char('A' + (i * 13 + i / 777) % 26);
  put(dev + "roms/snes/Mine.sfc", mine);
  put(dev + "roms/ps1/Trip.cue", "FILE \"Trip.bin\" BINARY\n  TRACK 01 MODE2/2352\n");
  put(dev + "roms/ps1/Trip.bin", std::string(250000, 'T'));
  // Marked bytes in the PC's .part stay, which shows only the rest was sent.
  put(pc + "roms/snes/Mine.sfc.part", std::string(200000, 'Y'));
  runSync(sync, dev, true, games, saves);
  assert(get(pc + "roms/snes/Mine.sfc") == std::string(200000, 'Y') + mine.substr(200000));
  assert(!fs::exists(pc + "roms/snes/Mine.sfc.part"));
  assert(get(pc + "roms/ps1/Trip.bin") == std::string(250000, 'T') && fs::exists(pc + "roms/ps1/Trip.cue"));
  assert(lastStatus.find("Sent 2 games") != std::string::npos);
  assert(share.takeGamesReceived() == 3 && share.takeGamesReceived() == 0);
  assert(!fs::exists(pc + "roms/gba/Alpha.gba.part")); // a game the PC has is not sent
  assert(share.start(pc, scanLibrary(pc), error));
  runSync(sync, dev, true, games, saves);
  assert(games == 0 && lastStatus.find("Sent") == std::string::npos && share.takeGamesReceived() == 0);
 }

 share.stop();
 // 7. PC gone: an automatic sync says so quietly and changes nothing.
 lan::LanSync later;
 later.start(dev, scanLibrary(dev), true, true);
 std::string status; bool done = false, quiet = false;
 for (int i = 0; i < 1000 && !done; ++i) { later.poll(status, done, games, saves, quiet); std::this_thread::sleep_for(std::chrono::milliseconds(10)); }
 later.poll(status, done, games, saves, quiet);
 assert(done && quiet && !later.pcFound() && games == 0);
 assert(get(devSave) == "newer device save");

 fs::remove_all(base);
 share.forgetDevices();
 assert(share.pairedCount() == 0 && !fs::exists(pc + "wifi-paired.txt"));
 std::puts("PASS: home Wi-Fi sync pairs with the PC's permission (unpaired and refused devices get nothing), finds the PC, copies games with their tracks (not Wii U) and sends the PC the device's games (resuming), syncs saves both ways with backups, newer wins, PSP memory stick, AutoTune profiles one way per device, songs and settings both ways (newer look wins, other settings stay, can be turned off), each player's saves apart, path tricks refused, PC gone is quiet");
 return 0;
}
