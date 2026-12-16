// SPDX-License-Identifier: MIT
#pragma once
// Home Wi-Fi sync. The PC app shares the games and saves in its library with AI1 Emu on
// the same home network (LanShare). Android and Switch find the PC by themselves (LanSync):
// they download the games they do not have yet into roms/<console>/, send the PC the games it
// does not have (into its roms/<console>/), and keep each game's saves the same as the PC's:
// the newer save wins and the one it replaces is kept in saves/wifi-backups/<date>/.
// A PC syncs with another PC the same way (Settings > Library > Sync with another PC): it is
// then a device of the other PC, and never finds its own sharing.
//
// Nothing goes through the internet or a server: the PC answers only devices with a
// home-network address, and only for the games in its library and their saves. Sharing
// is off until it is switched on in Settings > Library on the PC.
//
// Pairing: the PC only answers devices it has allowed. Each device keeps a random secret in
// wifi-device.txt and sends it with every request; the PC keeps the SHA-256 of each allowed
// secret in wifi-paired.txt. A device the PC does not know asks to pair (a manual sync, not
// the automatic one): both show the same 6-digit code and the PC asks "Allow?". Pairing
// keeps other people on the same Wi-Fi out of the library; traffic is not encrypted.
//
// Games are matched by console and game file name, wherever each device keeps them, so a
// save follows "gba/Pokemon Emerald.gba" between devices. Battery saves (.sav and the
// emulator's save files) are synced; save states are not (emulator versions differ).
// Deleting a save is not synced, so a save can never be lost to a deletion elsewhere.
//
// Protocol (plain HTTP/1.0 on TCP port 47110; discovery on UDP port 47111):
//   UDP "AI1EMU?1 [token]"           -> "AI1EMU!1 <tcp port> <PC name>" (not to its own token)
//   GET /list                        -> "AI1EMU-LIST 1", then per game
//                                       "G\t<game>\t<console slug>\t<name>" followed by its files
//                                       "F\t<file>\t<size>\t<file name>" (a .cue's tracks too)
//   GET /file/<game>/<file>          -> the file's bytes
//   GET /saves                       -> "AI1EMU-SAVES 1", then "K\t<key>" per game with saves,
//                                       each followed by "S\t<part>\t<size>\t<unix time>\t<sha256>"
//   GET /save?k=<key>&s=<part>       -> one save file
//   PUT /save?k=<key>&s=<part>       -> replaces it (X-Mtime: <unix time>); old copy backed up
//   GET /part?c=<slug>&n=<file>&t=<size> -> "AI1EMU-PART <bytes the PC has> <1 when complete>"
//   PUT /game?c=<slug>&n=<file>&t=<size> -> a game file from the device (X-From: the bytes the
//                                       PC has, so a dropped upload carries on); 507 when full
//   GET /pair[?ask=1]                -> "AI1EMU-PAIR OK", "NEW" (not paired; ask=1 asks the PC),
//                                       "WAIT <code>", "NO" or "BUSY" (always 200)
// Every request carries "X-AI1-Device: <secret>" and "X-AI1-Name: <url-encoded device name>";
// other paths answer 403 until the device is paired.
// <key> is "<console slug>/<game file name>" (lower case), or "@psp" for the PSP memory stick
// (saves/psp/PSP/SAVEDATA/); <part> is ".sav", ".files/<path>", or a path inside SAVEDATA.
// "@autotune" carries AI1 AutoTune profiles (autotune/profiles/), <part> being
// "<device id>/<console slug>/<game file name>.profile". They move one way only: a device
// uploads its own (the PC keeps them as a backup) and downloads other devices' as copies.
// Neither side ever replaces its own device's profiles with another's; the PC refuses a PUT
// into its own device folder.
#include <atomic>
#include <chrono>
#include <cstdint>
#include <map>
#include <set>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace lan {
// 47110 / 47111; tests change them so they never meet a real AI1 Emu sharing on this PC.
extern int tcpPort, udpPort;
// Tests: listen on 127.0.0.1 only (no firewall prompt on the desktop while tests run).
extern bool loopbackOnly;
// A PC syncing with another PC skips its own sharing when it looks for one. Tests run the PC
// and the device in one program, so they turn this off.
extern bool skipOwnShare;

struct SharedFile { std::string path, name; uint64_t size = 0; };
struct SharedGame { std::string slug, name; std::vector<SharedFile> files; };
// The files to send for one library game: the game itself plus the tracks a .cue/.m3u/.ccd
// names. Empty when the game cannot be shared (folders such as Wii U games).
SharedGame describeGame(const std::string& path);
// True when this build can play the console (what a device downloads).
bool playableHere(const std::string& slug);
// True for addresses on a home network: 10/8, 172.16/12, 192.168/16, 169.254/16, 127/8.
bool isPrivateIPv4(uint32_t hostOrderAddress);
// "<console slug>/<game file name>" in lower case: the same game on every device.
std::string gameKey(const std::string& gamePath);
// Save files of the games (key -> part -> file path), plus "@psp" (PSP memory stick) and
// "@autotune" (AutoTune profiles).
std::map<std::string, std::map<std::string, std::string>> saveFiles(const std::string& root, const std::vector<std::string>& games);
// True for a part name that may be read or written for this key (no "..", no absolute paths).
bool validPart(const std::string& key, const std::string& part);
// AutoTune: the device id a profile part belongs to ("" when not one), and this data root's
// own device id (autotune/device.txt; "" before AutoTune has made one).
std::string autotuneDeviceOf(const std::string& part);
std::string autotuneOwnDevice(const std::string& root);

class LanShare {
public:
 ~LanShare() { stop(); }
 // Starts (or updates the list while) sharing these library games and their saves. False
 // with an error when the ports are taken.
 bool start(const std::string& root, const std::vector<std::string>& games, std::string& error);
 void stop();
 bool running() const { return thread.joinable(); }
 int sharedCount() const { return int(count); }
 std::string pcName() const;
 // Saves a device sent since the last call (to reload the library's "last played" info).
 int takeReceived() { return received.exchange(0); }
 // A device sent songs or settings since the last call: reload settings and the playlist.
 bool takeLookChanged() { return lookChanged.exchange(false); }
 // Game files a device sent since the last call (rescan the library).
 int takeGamesReceived() { return gamesIn.exchange(0); }
 // A device waiting to pair (its name and code), or false. answerPair: the player's choice.
 bool pairRequest(std::string& device, std::string& code);
 void answerPair(bool allow);
 int pairedCount() const;
 void forgetDevices(); // every device has to pair again
 // Tests: allow every device without asking.
 bool allowAll = false;
private:
 void serve();
 void client(intptr_t socket);
 std::thread thread;
 std::atomic<bool> stopping{false};
 std::atomic<int> active{0}, count{0}, received{0}, gamesIn{0};
 std::atomic<bool> lookChanged{false};
 mutable std::mutex lock;
 std::vector<SharedGame> games;
 std::vector<std::string> paths;
 std::string root, name;
 std::set<std::string> paired; // SHA-256 of allowed device secrets
 struct Pending { std::string hash, device, code; int answer = 0; std::chrono::steady_clock::time_point since; } pair;
 bool isPaired(const std::string& secret);
 std::string pairReply(const std::string& secret, const std::string& device, bool ask);
 intptr_t tcp = -1, udp = -1;
};

// Music and settings sync (Settings > Library > Sync music and settings): the shared part of
// settings.txt (look, sounds, accessibility) and themes/my-theme.theme, as one text.
std::string sharedSettingsText(const std::string& root); // "" before any setting was saved
bool exportSharedSettings(const std::string& root);      // writes it to sync/settings.txt when it changed
bool applySharedSettings(const std::string& root, const std::string& text); // false: not AI1 Emu settings
bool extrasWanted(const std::string& root);              // settings.txt sync_extras (on unless 0)

class LanSync {
public:
 ~LanSync() { cancel(); }
 // In the background: finds the PC, syncs saves, then (games) downloads the playable games
 // that are not in `have` (library paths; compared by console and file name). quiet: an
 // automatic run, which says nothing when no PC is found.
 void start(const std::string& root, const std::vector<std::string>& have, bool games, bool quiet);
 // In the background after a game closes: sends that game's saves to the PC.
 void afterGame(const std::string& root, const std::vector<std::string>& have, const std::string& game);
 // Before a game starts, waits (up to about 3 seconds) for a newer save of it from the PC.
 // Does nothing when no PC was found since the app started, or while a sync is running.
 void beforeGame(const std::string& root, const std::string& game);
 void cancel();
 bool busy() const { return thread.joinable() && !finished; }
 bool pcFound() const { return pcIp != 0; }
 // This device's pairing secret and the name the PC shows for it (made once, in wifi-device.txt).
 static std::string deviceSecret(const std::string& root);
 // Latest progress line and whether it changed since the last call. done: the last run
 // finished; games/saves: what it added; quiet: it was automatic.
 bool poll(std::string& status, bool& done, int& games, int& saves, bool& quiet);
 // Songs or settings came from the PC since the last call: reload settings and the playlist.
 bool takeExtrasChanged() { return extrasChanged.exchange(false); }
private:
 struct Job { std::string root; std::vector<std::string> have; bool games = false, quiet = true; std::string onlyKey; };
 void launch(Job job);
 void run(const Job& job);
 bool find(const std::string& root, bool quiet);
 bool pairWithPc(const Job& job, const std::string& pc); // true when the PC allows this device
 int syncSaves(const Job& job, const std::vector<std::string>& games, int timeoutMs);
 int getGames(const Job& job, std::vector<std::string>& added);
 int sendGames(const Job& job); // the device's games the PC does not have; -1: PC too old or gone
 void say(const std::string& s);
 std::thread thread;
 std::atomic<bool> stopping{false}, finished{true}, changed{false}, quietRun{true};
 std::atomic<int> gotGames{0}, gotSaves{0}, clashes{0}; // clashes: saves changed on both sides
 std::atomic<int> tooBigGames{0}; // games over 4 GB that this SD card (FAT32) cannot hold
 std::atomic<int> gotSongs{0}, sentGames{0};
 std::atomic<bool> gotSettings{false}, extrasChanged{false};
 std::atomic<uint32_t> pcIp{0};
 std::atomic<int> pcPort{tcpPort};
 std::mutex lock;
 std::string status, pcName;
};
} // namespace lan
