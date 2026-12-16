// SPDX-License-Identifier: MIT
// Home Wi-Fi sync of games and saves (see lan_share.h).
#include "lan_share.h"
#include "platform_library.h"
#include "sha256.h"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <random>
#include <set>
#include <sstream>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
using sock_t = SOCKET;
static const sock_t badSock = INVALID_SOCKET;
static void closeSock(sock_t s) { closesocket(s); }
static void setBlocking(sock_t s, bool on) { u_long nb = on ? 0 : 1; ioctlsocket(s, FIONBIO, &nb); }
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
using sock_t = int;
static const sock_t badSock = -1;
static void closeSock(sock_t s) { close(s); }
static void setBlocking(sock_t s, bool on) { int f = fcntl(s, F_GETFL, 0); if (f >= 0) fcntl(s, F_SETFL, on ? (f & ~O_NONBLOCK) : (f | O_NONBLOCK)); }
#endif
#if defined(__SWITCH__)
#include <switch.h>
#include "network.h"
#endif
#if !defined(__SWITCH__) && !defined(__ANDROID__)
#define AI1_LAN_SERVER 1
#endif

namespace fs = std::filesystem;

namespace lan {
namespace {
constexpr uint64_t maxSave = 64ull << 20; // larger "saves" are not synced

bool socketsUp() {
#ifdef _WIN32
 static bool ok = [] { WSADATA d; return WSAStartup(MAKEWORD(2, 2), &d) == 0; }();
 return ok;
#elif defined(__SWITCH__)
 return networkStart();
#else
 return true;
#endif
}
// Waits up to ms for the socket to be readable (or writable). False on timeout or error.
bool waitSock(sock_t s, int ms, bool write = false) {
 fd_set set; FD_ZERO(&set); FD_SET(s, &set);
 timeval tv{ms / 1000, (ms % 1000) * 1000};
 int n = write ? select(int(s) + 1, nullptr, &set, nullptr, &tv) : select(int(s) + 1, &set, nullptr, nullptr, &tv);
 return n > 0;
}
bool sendAll(sock_t s, const char* data, size_t size, const std::atomic<bool>& stop) {
 while (size) {
  if (stop || !waitSock(s, 15000, true)) return false;
  int n = int(send(s, data, int(std::min<size_t>(size, 1 << 16)), 0));
  if (n <= 0) return false;
  data += n; size -= size_t(n);
 }
 return true;
}
// Dotted IPv4 text <-> host-order address (no inet_pton: older MinGW headers hide it).
bool parseIPv4(const std::string& s, uint32_t& out) {
 unsigned a, b, c, d; char tail;
 if (std::sscanf(s.c_str(), "%u.%u.%u.%u%c", &a, &b, &c, &d, &tail) != 4 || a > 255 || b > 255 || c > 255 || d > 255) return false;
 out = (a << 24) | (b << 16) | (c << 8) | d;
 return true;
}
std::string formatIPv4(uint32_t ip) { return std::to_string(ip >> 24) + "." + std::to_string((ip >> 16) & 255) + "." + std::to_string((ip >> 8) & 255) + "." + std::to_string(ip & 255); }
std::string lower(std::string s) { for (char& c : s) c = char(std::tolower((unsigned char)c)); return s; }
std::string fileName(const std::string& path) { return fs::u8path(path).filename().u8string(); }
uint64_t sizeOf(const fs::path& p) { std::error_code ec; auto n = fs::file_size(p, ec); return ec ? 0 : uint64_t(n); }
int64_t unixTime(const fs::path& p) {
 std::error_code ec;
 auto t = fs::last_write_time(p, ec);
 if (ec) return 0;
 auto sys = std::chrono::system_clock::now() + std::chrono::duration_cast<std::chrono::system_clock::duration>(t - fs::file_time_type::clock::now());
 return int64_t(std::chrono::duration_cast<std::chrono::seconds>(sys.time_since_epoch()).count());
}
void setUnixTime(const fs::path& p, int64_t when) {
 if (when <= 0) return;
 std::error_code ec;
 auto sys = std::chrono::system_clock::time_point(std::chrono::seconds(when));
 fs::last_write_time(p, fs::file_time_type::clock::now() + std::chrono::duration_cast<fs::file_time_type::duration>(sys - std::chrono::system_clock::now()), ec);
}
bool readFile(const fs::path& p, std::string& out) {
 if (sizeOf(p) > maxSave) return false;
 std::ifstream in(p, std::ios::binary);
 if (!in) return false;
 std::ostringstream s; s << in.rdbuf();
 out = s.str();
 return true;
}
// remember: songs only. Their hash is kept by size and exact write time, so they are not read
// again on every sync. Saves are always read: a game can rewrite one at the same size.
std::string hashFile(const fs::path& p, bool remember = false) {
 if (!remember) { std::string data; return readFile(p, data) ? sha256Hex(data.data(), data.size()) : std::string(); }
 static std::mutex cacheLock;
 static std::map<std::string, std::pair<std::pair<uint64_t, int64_t>, std::string>> cache;
 std::string key = p.u8string();
 std::error_code ec;
 auto stamp = std::make_pair(sizeOf(p), int64_t(fs::last_write_time(p, ec).time_since_epoch().count()));
 { std::lock_guard<std::mutex> l(cacheLock); auto it = cache.find(key); if (it != cache.end() && it->second.first == stamp) return it->second.second; }
 std::string data;
 if (!readFile(p, data)) return {};
 std::string hash = sha256Hex(data.data(), data.size());
 std::lock_guard<std::mutex> l(cacheLock);
 if (cache.size() > 20000) cache.clear();
 cache[key] = {stamp, hash};
 return hash;
}
std::string stampNow() {
 std::time_t now = std::time(nullptr);
 char text[32] = "backup";
 if (std::tm* t = std::localtime(&now)) std::strftime(text, sizeof text, "%Y-%m-%d_%H%M%S", t);
 return text;
}
// Copies a save that is about to be replaced into <root>saves/wifi-backups/<date>/.
void backupSave(const std::string& root, const fs::path& file, const std::string& key, const std::string& part, const std::string& stamp) {
 std::error_code ec;
 if (!fs::is_regular_file(file, ec)) return;
 std::string safe = key;
 for (char& c : safe) if (c == '/' || c == '\\' || c == ':' || c == '@') c = '_';
 fs::path dest = fs::u8path(root + "saves/wifi-backups/" + stamp + "/" + safe + "/") / fs::u8path(part[0] == '.' ? "save" + part : part);
 fs::create_directories(dest.parent_path(), ec);
 fs::copy_file(file, dest, fs::copy_options::overwrite_existing, ec);
}
// Writes a save in place: a temporary file first, so a lost connection never leaves half a save.
bool writeSave(const fs::path& file, const std::string& data, int64_t when) {
 std::error_code ec;
 fs::create_directories(file.parent_path(), ec);
 fs::path tmp = file; tmp += ".wifi-tmp";
 { std::ofstream out(tmp, std::ios::binary | std::ios::trunc); if (!out.write(data.data(), std::streamsize(data.size()))) { fs::remove(tmp, ec); return false; } }
 fs::rename(tmp, file, ec);
 if (ec) { fs::remove(tmp, ec); return false; }
 setUnixTime(file, when);
 return true;
}
std::string urlEncode(const std::string& s) {
 static const char* hex = "0123456789ABCDEF";
 std::string out;
 for (unsigned char c : s) {
  if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out += char(c);
  else { out += '%'; out += hex[c >> 4]; out += hex[c & 15]; }
 }
 return out;
}
std::string urlDecode(const std::string& s) {
 std::string out;
 for (size_t i = 0; i < s.size(); ++i) {
  if (s[i] == '%' && i + 2 < s.size() && std::isxdigit((unsigned char)s[i + 1]) && std::isxdigit((unsigned char)s[i + 2])) { out += char(std::stoi(s.substr(i + 1, 2), nullptr, 16)); i += 2; }
  else out += s[i] == '+' ? ' ' : s[i];
 }
 return out;
}
// "k=..&s=.." from a request path.
std::map<std::string, std::string> query(const std::string& path) {
 std::map<std::string, std::string> q;
 auto at = path.find('?');
 if (at == std::string::npos) return q;
 std::istringstream in(path.substr(at + 1));
 std::string pair;
 while (std::getline(in, pair, '&')) { auto eq = pair.find('='); if (eq != std::string::npos) q[pair.substr(0, eq)] = urlDecode(pair.substr(eq + 1)); }
 return q;
}
// A companion file named inside a .cue / .m3u, kept only when it sits beside the game.
void addCompanion(SharedGame& g, const fs::path& dir, std::string name) {
 while (!name.empty() && (name.back() == '\r' || name.back() == ' ' || name.back() == '"')) name.pop_back();
 while (!name.empty() && (name.front() == ' ' || name.front() == '"')) name.erase(0, 1);
 if (name.empty() || name.find('/') != std::string::npos || name.find('\\') != std::string::npos || name == "." || name == "..") return;
 fs::path p = dir / fs::u8path(name);
 std::error_code ec;
 if (!fs::is_regular_file(p, ec)) return;
 for (auto& f : g.files) if (f.name == name) return;
 g.files.push_back({p.u8string(), name, sizeOf(p)});
}
void addListed(SharedGame& g, const fs::path& file, int depth) {
 std::string ext = lower(file.extension().u8string());
 fs::path dir = file.parent_path();
 if (ext == ".ccd") {
  for (const char* e : {".img", ".sub"}) { fs::path p = file; p.replace_extension(e); addCompanion(g, dir, p.filename().u8string()); }
  return;
 }
 if (ext != ".cue" && ext != ".m3u") return;
 std::ifstream in(file);
 std::string line;
 for (int lines = 0; std::getline(in, line) && lines < 400; ++lines) {
  if (ext == ".cue") {
   auto at = lower(line).find("file ");
   if (at == std::string::npos) continue;
   std::string rest = line.substr(at + 5);
   size_t q1 = rest.find('"'), q2 = q1 == std::string::npos ? q1 : rest.find('"', q1 + 1);
   addCompanion(g, dir, q2 != std::string::npos ? rest.substr(q1 + 1, q2 - q1 - 1) : rest.substr(0, rest.find(' ')));
  } else if (!line.empty() && line[0] != '#') {
   size_t before = g.files.size();
   addCompanion(g, dir, line);
   if (g.files.size() > before && depth < 1) addListed(g, fs::u8path(g.files.back().path), depth + 1);
  }
 }
}
bool readLine(sock_t s, std::string& buffer, std::string& line, const std::atomic<bool>& stop, int ms = 10000) {
 for (;;) {
  auto nl = buffer.find('\n');
  if (nl != std::string::npos) { line = buffer.substr(0, nl); if (!line.empty() && line.back() == '\r') line.pop_back(); buffer.erase(0, nl + 1); return true; }
  if (buffer.size() > 65536 || stop || !waitSock(s, ms)) return false;
  char chunk[4096];
  int n = int(recv(s, chunk, sizeof chunk, 0));
  if (n <= 0) return false;
  buffer.append(chunk, size_t(n));
 }
}
// Reads exactly `size` bytes (after what is already in `rest`).
bool readBody(sock_t s, std::string& rest, uint64_t size, std::string& out, const std::atomic<bool>& stop, int ms) {
 out.swap(rest); rest.clear();
 if (out.size() > size) out.resize(size_t(size));
 std::vector<char> chunk(1 << 16);
 while (out.size() < size) {
  if (stop || !waitSock(s, ms)) return false;
  int n = int(recv(s, chunk.data(), int(std::min<uint64_t>(chunk.size(), size - out.size())), 0));
  if (n <= 0) return false;
  out.append(chunk.data(), size_t(n));
 }
 return true;
}
// Connects within ms milliseconds (a PC that went away must not freeze a game start).
sock_t connectTo(uint32_t ip, int port, int ms = 3000) {
 sock_t s = socket(AF_INET, SOCK_STREAM, 0);
 if (s == badSock) return badSock;
 sockaddr_in a{}; a.sin_family = AF_INET; a.sin_port = htons(uint16_t(port)); a.sin_addr.s_addr = htonl(ip);
 setBlocking(s, false);
 bool ok = connect(s, (sockaddr*)&a, sizeof a) == 0;
 if (!ok && waitSock(s, ms, true)) {
  int err = 0; socklen_t len = sizeof err;
  ok = getsockopt(s, SOL_SOCKET, SO_ERROR, (char*)&err, &len) == 0 && err == 0;
 }
 setBlocking(s, true);
 if (!ok) { closeSock(s); return badSock; }
 return s;
}
// Sends a request and reads the reply's headers. Returns the content length (-1 on failure).
// Sent with every request a device makes (set when a sync starts): its pairing secret and name.
std::string deviceHeaders;
int64_t request(sock_t s, const std::string& head, const std::string& body, std::string& rest, const std::atomic<bool>& stop, int ms = 10000) {
 std::string req = head + deviceHeaders + "User-Agent: AI1Emu\r\nContent-Length: " + std::to_string(body.size()) + "\r\n\r\n";
 if (!sendAll(s, req.data(), req.size(), stop) || !sendAll(s, body.data(), body.size(), stop)) return -1;
 std::string line;
 if (!readLine(s, rest, line, stop, ms) || line.find(" 200") == std::string::npos) return -1;
 int64_t length = -1;
 while (readLine(s, rest, line, stop, ms)) {
  if (line.empty()) return length;
  if (lower(line).rfind("content-length:", 0) == 0) length = std::strtoll(line.c_str() + 15, nullptr, 10);
 }
 return -1;
}
int64_t get(sock_t s, const std::string& path, std::string& rest, const std::atomic<bool>& stop, int ms = 10000) { return request(s, "GET " + path + " HTTP/1.0\r\n", "", rest, stop, ms); }
std::vector<std::string> split(const std::string& line) {
 std::vector<std::string> f; std::string cell; std::istringstream in(line);
 while (std::getline(in, cell, '\t')) f.push_back(cell);
 return f;
}
bool isDeviceId(const std::string& s) {
 return s.size() == 16 && s.find_first_not_of("0123456789abcdef") == std::string::npos;
}
} // namespace

// AI1 AutoTune profiles: <root>autotune/profiles/<device id>/<console>/<game>.profile. Each
// device owns its own folder; the others are copies (a backup on the PC, shown on devices).
std::string autotuneDeviceOf(const std::string& part) {
 auto slash = part.find('/');
 std::string id = slash == std::string::npos ? std::string() : part.substr(0, slash);
 return isDeviceId(id) ? id : std::string();
}
std::string autotuneOwnDevice(const std::string& root) {
 std::ifstream in(fs::u8path(root + "autotune/device.txt"));
 std::string line;
 while (std::getline(in, line)) {
  if (!line.empty() && line.back() == '\r') line.pop_back();
  if (line.rfind("id=", 0) == 0 && isDeviceId(line.substr(3))) return line.substr(3);
 }
 return {};
}

bool loopbackOnly = false;
bool skipOwnShare = true;
int tcpPort = 47110, udpPort = 47111;

bool isPrivateIPv4(uint32_t a) {
 return (a >> 24) == 10 || (a >> 24) == 127 || (a >> 20) == 0xAC1 || (a >> 16) == 0xC0A8 || (a >> 16) == 0xA9FE;
}

bool playableHere(const std::string& slug) {
 if (slug == "wiiu" || slug == "ps2" || slug == "unknown") return false;
#if defined(__SWITCH__)
 if (slug == "gc" || slug == "wii") return false;
#endif
 return true;
}

std::string gameKey(const std::string& path) { return lower(std::string(platformInfo(detectPlatform(path)).slug) + "/" + fileName(path)); }

bool validPart(const std::string& key, const std::string& part) {
 if (part.empty() || part.size() > 300 || part[0] == '/' || part.find('\\') != std::string::npos || part.find(':') != std::string::npos) return false;
 std::istringstream in(part); std::string piece;
 while (std::getline(in, piece, '/')) if (piece == ".." || (piece.empty() && key == "@psp")) return false;
 if (key == "@psp") return true;
 if (key == "@settings") return part == "settings.txt";
 if (key == "@music") {
  // One song file in themes/music: no folders, hidden files or other kinds of file.
  if (part.size() > 160 || part[0] == '.' || part.find('/') != std::string::npos) return false;
  std::string l = lower(part);
  return l.size() > 4 && (l.compare(l.size() - 4, 4, ".mp3") == 0 || l.compare(l.size() - 4, 4, ".wav") == 0);
 }
 if (key == "@autotune") {
  // Exactly <device id>/<console>/<game>.profile: no backups, journals or anything else.
  std::vector<std::string> pieces; std::istringstream again(part);
  while (std::getline(again, piece, '/')) pieces.push_back(piece);
  if (pieces.size() != 3 || !isDeviceId(pieces[0]) || pieces[1].empty() || pieces[2].size() <= 8) return false;
  if (pieces[1].find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-_") != std::string::npos) return false;
  return pieces[2].compare(pieces[2].size() - 8, 8, ".profile") == 0 && part.back() != '/';
 }
 return part == ".sav" || (part.rfind(".files/", 0) == 0 && part.size() > 7 && part.find("/../") == std::string::npos);
}

// ------------------------------------------------------------------ music and settings
// Settings that follow the player between the PC and devices: the look, sounds and
// accessibility. Screen, controls, library and Wi-Fi choices stay on each device.
static const char* const sharedKeys[] = {"theme", "accent", "font", "corners", "ui_sounds", "ui_sound_volume", "music", "music_volume",
                                         "music_in_game", "music_mix", "background_dim", "background_blur", "text_size", "high_contrast", "reduce_motion"};
static bool isSharedKey(const std::string& k) { for (const char* s : sharedKeys) if (k == s) return true; return false; }
static const char* sharedHeader = "AI1EMU-SETTINGS 1";

std::string sharedSettingsText(const std::string& root) {
 std::ifstream in(fs::u8path(root + "settings.txt"));
 if (!in) return {};
 std::map<std::string, std::string> values;
 std::string line;
 while (std::getline(in, line)) {
  if (!line.empty() && line.back() == '\r') line.pop_back();
  auto eq = line.find('=');
  if (eq != std::string::npos && isSharedKey(line.substr(0, eq))) values[line.substr(0, eq)] = line.substr(eq + 1);
 }
 std::string out = std::string(sharedHeader) + "\n";
 for (auto& [k, v] : values) out += k + "=" + v + "\n";
 std::ifstream theme(fs::u8path(root + "themes/my-theme.theme"));
 while (theme && std::getline(theme, line)) { if (!line.empty() && line.back() == '\r') line.pop_back(); if (!line.empty()) out += "my_theme:" + line + "\n"; }
 return out;
}

bool exportSharedSettings(const std::string& root) {
 std::string text = sharedSettingsText(root);
 if (text.empty()) return false; // nothing set here yet: this device takes the others' settings
 fs::path file = fs::u8path(root + "sync/settings.txt");
 std::string have;
 if (readFile(file, have) && have == text) return true;
 // Dated like settings.txt, so when both sides changed the newer settings win.
 return writeSave(file, text, unixTime(fs::u8path(root + "settings.txt")));
}

bool applySharedSettings(const std::string& root, const std::string& text) {
 std::istringstream in(text);
 std::string line;
 if (!std::getline(in, line) || line != sharedHeader) return false;
 std::map<std::string, std::string> values;
 std::string myTheme;
 while (std::getline(in, line)) {
  if (line.rfind("my_theme:", 0) == 0) { myTheme += line.substr(9) + "\n"; continue; }
  auto eq = line.find('=');
  if (eq != std::string::npos && isSharedKey(line.substr(0, eq))) values[line.substr(0, eq)] = line.substr(eq + 1);
 }
 // Rewrites settings.txt with the shared lines replaced; every other line stays.
 std::string out, old;
 readFile(fs::u8path(root + "settings.txt"), old);
 std::istringstream lines(old);
 std::set<std::string> done;
 while (std::getline(lines, line)) {
  if (!line.empty() && line.back() == '\r') line.pop_back();
  auto eq = line.find('=');
  std::string k = eq == std::string::npos ? std::string() : line.substr(0, eq);
  if (values.count(k)) { if (done.insert(k).second) out += k + "=" + values[k] + "\n"; continue; }
  out += line + "\n";
 }
 if (out.empty()) out = "# AI1 Emu settings\n";
 for (auto& [k, v] : values) if (!done.count(k)) out += k + "=" + v + "\n";
 if (!myTheme.empty() && !writeSave(fs::u8path(root + "themes/my-theme.theme"), myTheme, 0)) return false;
 return writeSave(fs::u8path(root + "settings.txt"), out, 0);
}

bool extrasWanted(const std::string& root) {
 std::ifstream in(fs::u8path(root + "settings.txt"));
 std::string line;
 while (std::getline(in, line)) if (line.rfind("sync_extras=", 0) == 0) return line.compare(12, 1, "0") != 0;
 return true;
}

std::map<std::string, std::map<std::string, std::string>> saveFiles(const std::string& root, const std::vector<std::string>& games, const std::string& saveRoot) {
 std::map<std::string, std::map<std::string, std::string>> out;
 std::error_code ec;
 auto addTree = [&](const std::string& key, const std::string& dir, const std::string& partPrefix) {
  fs::path base = fs::u8path(dir);
  if (!fs::is_directory(base, ec)) { ec.clear(); return; }
  fs::recursive_directory_iterator it(base, fs::directory_options::skip_permission_denied, ec), end;
  for (int n = 0; !ec && it != end && n < 4000; it.increment(ec), ++n) {
   if (!it->is_regular_file(ec)) continue;
   std::string rel = fs::relative(it->path(), base, ec).generic_u8string();
   if (ec || rel.empty() || sizeOf(it->path()) > maxSave) { ec.clear(); continue; }
   std::string name = it->path().filename().u8string();
   if (name.size() > 9 && name.compare(name.size() - 9, 9, ".wifi-tmp") == 0) continue;
   if (validPart(key, partPrefix + rel)) out[key][partPrefix + rel] = it->path().u8string();
  }
  ec.clear();
 };
 std::set<std::string> seen;
 for (auto& game : games) {
  std::string key = gameKey(game);
  if (key.rfind("unknown/", 0) == 0 || !seen.insert(key).second) continue; // the first copy of a game speaks for it
  std::string prefix = gameSavePrefixIn(root, saveRoot, game);
  if (fs::is_regular_file(fs::u8path(prefix + ".sav"), ec) && sizeOf(fs::u8path(prefix + ".sav")) <= maxSave) out[key][".sav"] = prefix + ".sav";
  ec.clear();
  addTree(key, prefix + ".files", ".files/");
 }
 addTree("@psp", saveRoot + "saves/psp/PSP/SAVEDATA", "");
 addTree("@autotune", root + "autotune/profiles", "");
 addTree("@music", root + "themes/music", "");
 exportSharedSettings(root);
 addTree("@settings", root + "sync", "");
 return out;
}

SharedGame describeGame(const std::string& path) {
 SharedGame g;
 fs::path p = fs::u8path(path);
 std::error_code ec;
 if (!fs::is_regular_file(p, ec)) return g;
 g.slug = platformInfo(detectPlatform(path)).slug;
 g.name = p.filename().u8string();
 g.files.push_back({path, g.name, sizeOf(p)});
 addListed(g, p, 0);
 return g;
}

// ------------------------------------------------------------------ PC: sharing
std::string LanShare::pcName() const { std::lock_guard<std::mutex> l(lock); return name; }

namespace {
std::set<std::string> readPaired(const std::string& root) {
 std::set<std::string> out;
 std::ifstream in(fs::u8path(root + "wifi-paired.txt"));
 std::string line;
 while (std::getline(in, line)) { auto f = split(line); if (!f.empty() && f[0].size() == 64) out.insert(f[0]); }
 return out;
}
std::string randomHex(size_t bytes) {
 std::random_device rd;
 static const char* hex = "0123456789abcdef";
 std::string out;
 for (size_t i = 0; i < bytes; ++i) { unsigned v = rd() & 255; out += hex[v >> 4]; out += hex[v & 15]; }
 return out;
}
// Sent when this program looks for a PC; its own sharing does not answer it (PC-to-PC sync).
const std::string& ownToken() { static const std::string t = randomHex(8); return t; }
// A game file name a device may send: one name, no folders or tricks.
bool safeGameName(const std::string& n) {
 if (n.empty() || n.size() > 240 || n == "." || n == ".." || n.find_first_of("/\\:*?\"<>|") != std::string::npos) return false;
 for (unsigned char c : n) if (c < 32) return false;
 return lower(n).size() < 5 || lower(n).compare(n.size() - 5, 5, ".part") != 0;
}
} // namespace

bool LanShare::isPaired(const std::string& secret) {
 if (allowAll) return true;
 if (secret.size() < 32) return false;
 std::lock_guard<std::mutex> l(lock);
 return paired.count(sha256Hex(secret.data(), secret.size())) > 0;
}
// One device pairs at a time: its request waits up to 2 minutes for the player's answer.
std::string LanShare::pairReply(const std::string& secret, const std::string& deviceName, bool ask) {
 if (secret.size() < 32) return "NO";
 if (isPaired(secret)) return "OK";
 std::string hash = sha256Hex(secret.data(), secret.size());
 std::lock_guard<std::mutex> l(lock);
 auto now = std::chrono::steady_clock::now();
 bool live = !pair.hash.empty() && now - pair.since < std::chrono::minutes(2);
 if (live && pair.hash != hash && pair.answer == 0) return "BUSY";
 if (live && pair.hash == hash) {
  if (pair.answer == 2) { pair = {}; return "NO"; }
  return "WAIT " + pair.code;
 }
 if (!ask) return "NEW"; // automatic syncs only check; asking is the player's choice on the device
 std::string name = deviceName.substr(0, 40);
 for (char& c : name) if ((unsigned char)c < 32 || c == '\t') c = ' ';
 if (name.empty()) name = "A device";
 std::random_device rd;
 char code[8];
 std::snprintf(code, sizeof code, "%06u", unsigned(rd() % 1000000u));
 pair = {hash, name, code, 0, now};
 return "WAIT " + pair.code;
}
bool LanShare::pairRequest(std::string& device, std::string& code) {
 std::lock_guard<std::mutex> l(lock);
 if (pair.hash.empty() || pair.answer != 0 || std::chrono::steady_clock::now() - pair.since > std::chrono::minutes(2)) return false;
 device = pair.device; code = pair.code;
 return true;
}
void LanShare::answerPair(bool allow) {
 std::lock_guard<std::mutex> l(lock);
 if (pair.hash.empty()) return;
 if (!allow) { pair.answer = 2; return; }
 paired.insert(pair.hash);
 std::ofstream out(fs::u8path(root + "wifi-paired.txt"), std::ios::app);
 char day[16]; std::time_t t = std::time(nullptr); std::strftime(day, sizeof day, "%Y-%m-%d", std::localtime(&t));
 out << pair.hash << "\t" << pair.device << "\t" << day << "\n";
 pair = {};
}
int LanShare::pairedCount() const { std::lock_guard<std::mutex> l(lock); return int(paired.size()); }
void LanShare::forgetDevices() {
 std::lock_guard<std::mutex> l(lock);
 paired.clear();
 std::error_code ec;
 fs::remove(fs::u8path(root + "wifi-paired.txt"), ec);
}

bool LanShare::start(const std::string& dataRoot, const std::vector<std::string>& list, std::string& error) {
#ifndef AI1_LAN_SERVER
 (void)dataRoot; (void)list; error = "Sharing is done from AI1 Emu on a PC";
 return false;
#else
 std::vector<SharedGame> shared;
 std::vector<std::string> kept;
 for (auto& path : list) {
  SharedGame g = describeGame(path);
  if (!g.files.empty() && g.slug != "unknown") { shared.push_back(std::move(g)); kept.push_back(path); }
 }
 auto known = readPaired(dataRoot);
 if (running()) { std::lock_guard<std::mutex> l(lock); games = std::move(shared); paths = std::move(kept); count = int(games.size()); paired = std::move(known); return true; }
 if (!socketsUp()) { error = "Networking is not available"; return false; }
 sock_t t = socket(AF_INET, SOCK_STREAM, 0), u = socket(AF_INET, SOCK_DGRAM, 0);
#ifndef _WIN32
 int yes = 1;
 if (t != badSock) setsockopt(t, SOL_SOCKET, SO_REUSEADDR, (const char*)&yes, sizeof yes);
#endif
 sockaddr_in a{}; a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(loopbackOnly ? INADDR_LOOPBACK : INADDR_ANY);
 a.sin_port = htons(tcpPort);
 bool ok = t != badSock && u != badSock && bind(t, (sockaddr*)&a, sizeof a) == 0 && listen(t, 8) == 0;
 a.sin_port = htons(udpPort);
 ok = ok && bind(u, (sockaddr*)&a, sizeof a) == 0;
 if (!ok) {
  if (t != badSock) closeSock(t);
  if (u != badSock) closeSock(u);
  error = "Could not start sharing: another program is using ports 47110 and 47111";
  return false;
 }
 char host[128] = {};
 if (gethostname(host, sizeof host - 1) != 0 || !host[0]) std::strcpy(host, "PC");
 {
  std::lock_guard<std::mutex> l(lock);
  games = std::move(shared); paths = std::move(kept); count = int(games.size()); name = host; root = dataRoot; paired = std::move(known);
 }
 tcp = intptr_t(t); udp = intptr_t(u);
 stopping = false;
 thread = std::thread([this] { serve(); });
 return true;
#endif
}

void LanShare::stop() {
 if (!thread.joinable()) return;
 stopping = true;
 thread.join();
 while (active > 0) std::this_thread::sleep_for(std::chrono::milliseconds(20));
 closeSock(sock_t(tcp)); closeSock(sock_t(udp));
 tcp = udp = -1;
}

void LanShare::serve() {
 sock_t t = sock_t(tcp), u = sock_t(udp);
 while (!stopping) {
  fd_set set; FD_ZERO(&set); FD_SET(t, &set); FD_SET(u, &set);
  timeval tv{0, 250000};
  int top = int(std::max(t, u)) + 1;
  if (select(top, &set, nullptr, nullptr, &tv) <= 0) continue;
  if (FD_ISSET(u, &set)) {
   char msg[64] = {}; sockaddr_in from{}; socklen_t len = sizeof from;
   int n = int(recvfrom(u, msg, sizeof msg - 1, 0, (sockaddr*)&from, &len));
   bool own = skipOwnShare && n > 9 && std::string(msg + 9, size_t(n - 9)) == ownToken();
   if (n >= 8 && !own && !std::memcmp(msg, "AI1EMU?1", 8) && isPrivateIPv4(ntohl(from.sin_addr.s_addr))) {
    std::string reply = "AI1EMU!1 " + std::to_string(tcpPort) + " " + pcName();
    sendto(u, reply.data(), int(reply.size()), 0, (sockaddr*)&from, len);
   }
  }
  if (FD_ISSET(t, &set)) {
   sockaddr_in from{}; socklen_t len = sizeof from;
   sock_t c = accept(t, (sockaddr*)&from, &len);
   if (c == badSock) continue;
   if (!isPrivateIPv4(ntohl(from.sin_addr.s_addr)) || active >= 4) { closeSock(c); continue; }
   ++active;
   std::thread([this, c] { client(intptr_t(c)); closeSock(c); --active; }).detach();
  }
 }
}

void LanShare::client(intptr_t socket) {
 sock_t s = sock_t(socket);
 std::string buffer, line, header;
 if (!readLine(s, buffer, line, stopping)) return;
 int64_t length = 0, when = 0;
 uint64_t from = 0; // X-From: resume a game file from this byte
 int player = 0; // the device's player (platform_library.h): their saves only
 std::string secret, device;
 while (readLine(s, buffer, header, stopping) && !header.empty()) {
  std::string h = lower(header);
  if (h.rfind("x-ai1-device:", 0) == 0) { secret = header.substr(13); while (!secret.empty() && secret.front() == ' ') secret.erase(0, 1); }
  if (h.rfind("x-ai1-name:", 0) == 0) { device = urlDecode(header.substr(11)); while (!device.empty() && device.front() == ' ') device.erase(0, 1); }
  if (h.rfind("content-length:", 0) == 0) length = std::strtoll(header.c_str() + 15, nullptr, 10);
  if (h.rfind("x-mtime:", 0) == 0) when = std::strtoll(header.c_str() + 8, nullptr, 10);
  if (h.rfind("x-from:", 0) == 0) from = std::strtoull(header.c_str() + 7, nullptr, 10);
  if (h.rfind("x-ai1-player:", 0) == 0) player = int(std::strtol(header.c_str() + 13, nullptr, 10)) - 1;
 }
 std::string method, path;
 { std::istringstream in(line); in >> method >> path; }
 auto reply = [&](const std::string& status, const std::string& body) {
  std::string out = "HTTP/1.0 " + status + "\r\nContent-Type: text/plain; charset=utf-8\r\nContent-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
  sendAll(s, out.data(), out.size(), stopping);
 };
 auto sendFile = [&](const std::string& file) {
  std::ifstream in(fs::u8path(file), std::ios::binary);
  uint64_t size = sizeOf(fs::u8path(file));
  if (!in) { reply("404 Not Found", "Not found\n"); return; }
  // A device whose download dropped asks for the rest (X-From); the length tells it which it got.
  uint64_t start = from < size ? from : 0;
  if (start) in.seekg(std::streamoff(start));
  if (!in) { reply("404 Not Found", "Not found\n"); return; }
  std::string head = "HTTP/1.0 200 OK\r\nContent-Type: application/octet-stream\r\nContent-Length: " + std::to_string(size - start) + "\r\n\r\n";
  if (!sendAll(s, head.data(), head.size(), stopping)) return;
  std::vector<char> chunk(1 << 18);
  while (in && !stopping) {
   in.read(chunk.data(), std::streamsize(chunk.size()));
   if (in.gcount() <= 0 || !sendAll(s, chunk.data(), size_t(in.gcount()), stopping)) return;
  }
 };
 if (method == "GET" && path.rfind("/pair", 0) == 0) { reply("200 OK", "AI1EMU-PAIR " + pairReply(secret, device, path.find("ask=1") != std::string::npos) + "\n"); return; }
 if (!isPaired(secret)) { reply("403 Forbidden", "AI1EMU-PAIR\n"); return; }
 std::string dataRoot;
 std::vector<std::string> list;
 { std::lock_guard<std::mutex> l(lock); dataRoot = root; if (path.rfind("/save", 0) == 0) list = paths; }
 std::string saveRoot = playerRoot(dataRoot, player < 0 || player >= maxPlayers ? 0 : player);

 if (method == "GET" && path == "/list") {
  std::string body = "AI1EMU-LIST 1\n";
  std::lock_guard<std::mutex> l(lock);
  for (size_t gi = 0; gi < games.size(); ++gi) {
   auto& g = games[gi];
   body += "G\t" + std::to_string(gi) + "\t" + g.slug + "\t" + g.name + "\n";
   for (size_t fi = 0; fi < g.files.size(); ++fi) body += "F\t" + std::to_string(fi) + "\t" + std::to_string(g.files[fi].size) + "\t" + g.files[fi].name + "\n";
  }
  reply("200 OK", body);
  return;
 }
 if (method == "GET" && path.rfind("/file/", 0) == 0) {
  unsigned gi = 0, fi = 0;
  std::string file;
  if (std::sscanf(path.c_str(), "/file/%u/%u", &gi, &fi) == 2) {
   std::lock_guard<std::mutex> l(lock);
   if (gi < games.size() && fi < games[gi].files.size()) file = games[gi].files[fi].path;
  }
  if (file.empty()) reply("404 Not Found", "Not found\n"); else sendFile(file);
  return;
 }
 if (method == "GET" && path == "/saves") {
  std::string body = "AI1EMU-SAVES 1\n";
  for (auto& [key, parts] : saveFiles(dataRoot, list, saveRoot)) {
   body += "K\t" + key + "\n";
   for (auto& [part, file] : parts) body += "S\t" + part + "\t" + std::to_string(sizeOf(fs::u8path(file))) + "\t" + std::to_string(unixTime(fs::u8path(file))) + "\t" + hashFile(fs::u8path(file), key == "@music") + "\n";
  }
  reply("200 OK", body);
  return;
 }
 if (path.rfind("/save?", 0) == 0 && (method == "GET" || method == "PUT")) {
  auto q = query(path);
  std::string key = q["k"], part = q["s"];
  if (!validPart(key, part)) { reply("400 Bad Request", "Bad save name\n"); return; }
  // The PC's file for this save: an existing one, or where it belongs for a library game.
  std::string file;
  if (key == "@psp") file = saveRoot + "saves/psp/PSP/SAVEDATA/" + part;
  else if (key == "@music") file = dataRoot + "themes/music/" + part;
  else if (key == "@settings") file = dataRoot + "sync/settings.txt";
  else if (key == "@autotune") {
   // This PC's own AutoTune profiles are never replaced by another device's.
   if (method == "PUT" && autotuneDeviceOf(part) == autotuneOwnDevice(dataRoot)) { reply("403 Forbidden", "That profile belongs to this PC\n"); return; }
   file = dataRoot + "autotune/profiles/" + part;
  }
  else for (auto& game : list) if (gameKey(game) == key) { file = gameSavePrefixIn(dataRoot, saveRoot, game) + part; break; }
  if (file.empty()) { reply("404 Not Found", "This PC does not have that game\n"); return; }
  if (method == "GET") { sendFile(file); return; }
  std::string data;
  if (length < 0 || uint64_t(length) > maxSave || !readBody(s, buffer, uint64_t(length), data, stopping, 15000)) { reply("400 Bad Request", "Save not received\n"); return; }
  if (key != "@music") backupSave(key == "@settings" || key == "@autotune" ? dataRoot : saveRoot, fs::u8path(file), key, part, stampNow());
  if (!writeSave(fs::u8path(file), data, when)) { reply("500 Error", "Could not write the save\n"); return; }
  if (key == "@settings" && !applySharedSettings(dataRoot, data)) { reply("400 Bad Request", "Not AI1 Emu settings\n"); return; }
  if (key == "@music" || key == "@settings") lookChanged = true; else ++received;
  reply("200 OK", "OK\n");
  return;
 }
 // A device sending a game this PC does not have, one file at a time; a dropped upload
 // carries on from the .part file. The library lists it once the app rescans.
 if ((method == "GET" && path.rfind("/part?", 0) == 0) || (method == "PUT" && path.rfind("/game?", 0) == 0)) {
  auto q = query(path);
  std::string slug = q["c"], name = q["n"];
  bool known = false;
  for (auto& info : platforms()) if (slug == info.slug && info.id != Platform::Unknown) known = true;
  uint64_t total = std::strtoull(q["t"].c_str(), nullptr, 10);
  if (!known || !safeGameName(name)) { reply("400 Bad Request", "Bad game name\n"); return; }
  fs::path dir = fs::u8path(dataRoot + "roms/" + slug), out = dir / fs::u8path(name), part = out;
  part += ".part";
  std::error_code ec;
  uint64_t have = fs::exists(part, ec) ? sizeOf(part) : 0;
  if (have > total) { fs::remove(part, ec); have = 0; }
  bool complete = fs::exists(out, ec);
  std::string state = "AI1EMU-PART " + std::to_string(have) + " " + (complete ? "1" : "0") + "\n";
  if (method == "GET") { reply("200 OK", state); return; }
  if (complete || length < 0 || from != have || from + uint64_t(length) != total) { reply("409 Conflict", state); return; }
  fs::create_directories(dir, ec);
  auto space = fs::space(dir, ec);
  if (!ec && space.available < uint64_t(length) + (256ull << 20)) { reply("507 Insufficient Storage", "Not enough free space on this PC\n"); return; }
  std::ofstream file(part, std::ios::binary | (from ? std::ios::app : std::ios::trunc));
  if (!file) { reply("500 Error", "Could not write the game\n"); return; }
  uint64_t left = uint64_t(length);
  size_t first = size_t(std::min<uint64_t>(buffer.size(), left));
  file.write(buffer.data(), std::streamsize(first)); left -= first; buffer.clear();
  std::vector<char> chunk(1 << 18);
  while (left > 0 && file && !stopping && waitSock(s, 30000)) {
   int n = int(recv(s, chunk.data(), int(std::min<uint64_t>(left, chunk.size())), 0));
   if (n <= 0) break;
   file.write(chunk.data(), n); left -= uint64_t(n);
  }
  file.close();
  if (left || !file) { reply("400 Bad Request", "Game not received\n"); return; } // the .part stays for next time
  if (sizeOf(part) == total) { fs::rename(part, out, ec); if (ec) { reply("500 Error", "Could not write the game\n"); return; } ++gamesIn; }
  reply("200 OK", "OK\n");
  return;
 }
 reply("404 Not Found", "Not found\n");
}

// ------------------------------------------------------------------ devices: syncing with the PC
std::string LanSync::deviceSecret(const std::string& root) {
 std::string path = root + "wifi-device.txt", secret;
 { std::ifstream in(fs::u8path(path)); std::getline(in, secret); }
 if (secret.size() < 32 || secret.find_first_not_of("0123456789abcdef") != std::string::npos) {
  secret = randomHex(32);
  std::ofstream out(fs::u8path(path), std::ios::trunc); out << secret << "\n";
 }
 return secret;
}
static std::string deviceName() {
#if defined(__SWITCH__)
 return "Nintendo Switch";
#elif defined(__ANDROID__)
 return "Android device";
#else
 char host[256] = {};
 return gethostname(host, sizeof host - 1) == 0 && host[0] ? std::string(host) : std::string("Computer");
#endif
}
// Asks the PC to pair. Shows the code and waits (up to 2 minutes) for the player to allow it there.
bool LanSync::pairWithPc(const Job& job, const std::string& pc) {
 std::string shown;
 for (int i = 0; i < 240 && !stopping; ++i) {
  sock_t s = connectTo(pcIp, pcPort, 3000);
  std::string rest, body;
  int64_t n = s == badSock ? -1 : get(s, job.quiet ? "/pair" : "/pair?ask=1", rest, stopping);
  if (n > 0 && n < 200) readBody(s, rest, uint64_t(n), body, stopping, 3000);
  if (s != badSock) closeSock(s);
  if (body.rfind("AI1EMU-PAIR ", 0) != 0) { say("Could not reach " + pc + ". Try again."); return false; }
  std::string answer = body.substr(12);
  while (!answer.empty() && (answer.back() == '\n' || answer.back() == '\r')) answer.pop_back();
  if (answer == "OK") return true;
  if (answer == "NO") { say(pc + " did not allow this device. Sync again to ask once more."); return false; }
  if (answer == "BUSY") { say("Another device is pairing with " + pc + ". Try again in a minute."); return false; }
  if (job.quiet) { say("Not paired with " + pc + " yet. Choose Sync to pair this device."); return false; }
  if (answer.rfind("WAIT ", 0) == 0 && answer.substr(5) != shown) {
   shown = answer.substr(5);
   say("On " + pc + ", choose Allow for \"" + deviceName() + "\". Code: " + shown.substr(0, 3) + " " + shown.substr(3));
  }
  std::this_thread::sleep_for(std::chrono::milliseconds(500));
 }
 if (!stopping) say("Pairing timed out. Sync again to get a new code.");
 return false;
}

void LanSync::say(const std::string& s) { std::lock_guard<std::mutex> l(lock); status = s; changed = true; }

bool LanSync::poll(std::string& s, bool& done, int& games, int& saves, bool& quiet) {
 done = finished; games = gotGames; saves = gotSaves; quiet = quietRun;
 if (!changed.exchange(false)) return false;
 std::lock_guard<std::mutex> l(lock);
 s = status;
 return true;
}

void LanSync::launch(Job job) {
 cancel();
 stopping = false; finished = false; gotGames = 0; sentGames = 0; gotSaves = 0; clashes = 0; tooBigGames = 0; gotSongs = 0; gotSettings = false; quietRun = job.quiet;
 thread = std::thread([this, job] { run(job); finished = true; changed = true; });
}

void LanSync::start(const std::string& root, const std::vector<std::string>& have, bool games, bool quiet) {
 if (busy()) return;
 Job job; job.root = root; job.have = have; job.games = games; job.quiet = quiet;
 launch(std::move(job));
}

void LanSync::afterGame(const std::string& root, const std::vector<std::string>& have, const std::string& game) {
 if (busy() || !pcIp) return;
 Job job; job.root = root; job.have = have; job.quiet = true; job.onlyKey = gameKey(game);
 launch(std::move(job));
}

void LanSync::beforeGame(const std::string& root, const std::string& game) {
 if (busy() || !pcIp) return;
 cancel();
 stopping = false;
 Job job; job.root = root; job.have = {game}; job.quiet = true; job.onlyKey = gameKey(game);
 syncSaves(job, job.have, 1500);
}

void LanSync::cancel() {
 if (!thread.joinable()) return;
 stopping = true;
 thread.join();
}

bool LanSync::find(const std::string& root, bool quiet) {
 if (!socketsUp()) return false;
 std::string lastPath = root + "home-pc.txt";
 sock_t u = socket(AF_INET, SOCK_DGRAM, 0);
 if (u == badSock) return false;
 int yes = 1;
 setsockopt(u, SOL_SOCKET, SO_BROADCAST, (const char*)&yes, sizeof yes);
 sockaddr_in a{}; a.sin_family = AF_INET; a.sin_port = htons(udpPort);
 // A broadcast on the home network; the last PC that answered is asked directly too.
 std::vector<uint32_t> targets{0xFFFFFFFFu};
 { std::ifstream last(lastPath); std::string s; uint32_t x = 0; if (last >> s && parseIPv4(s, x) && isPrivateIPv4(x)) targets.push_back(x); }
 // Some routers (and the Switch) drop 255.255.255.255: also try this network's own broadcast
 // address. Connecting a UDP socket sends nothing; it only picks the address used for Wi-Fi.
 {
  sock_t probe = socket(AF_INET, SOCK_DGRAM, 0);
  if (probe != badSock) {
   sockaddr_in out{}; out.sin_family = AF_INET; out.sin_port = htons(9); out.sin_addr.s_addr = htonl(0x01010101u);
   sockaddr_in me{}; socklen_t meLen = sizeof me;
   if (connect(probe, (sockaddr*)&out, sizeof out) == 0 && getsockname(probe, (sockaddr*)&me, &meLen) == 0) {
    uint32_t mine = ntohl(me.sin_addr.s_addr);
    if (isPrivateIPv4(mine)) targets.push_back(mine | 0xFFu); // home networks are almost always /24
   }
   closeSock(probe);
  }
 }
 uint32_t ip = 0;
 for (int round = 0; round < (quiet ? 2 : 3) && !ip && !stopping; ++round) {
  std::string ask = "AI1EMU?1 " + ownToken();
  for (uint32_t t : targets) { a.sin_addr.s_addr = htonl(t); sendto(u, ask.data(), int(ask.size()), 0, (sockaddr*)&a, sizeof a); }
  auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(700);
  while (!ip && !stopping && std::chrono::steady_clock::now() < until) {
   if (!waitSock(u, 100)) continue;
   char msg[200] = {}; sockaddr_in from{}; socklen_t len = sizeof from;
   int n = int(recvfrom(u, msg, sizeof msg - 1, 0, (sockaddr*)&from, &len));
   uint32_t who = ntohl(from.sin_addr.s_addr);
   if (n < 9 || std::memcmp(msg, "AI1EMU!1 ", 9) || !isPrivateIPv4(who)) continue;
   char* end = nullptr;
   long p = std::strtol(msg + 9, &end, 10);
   if (p <= 0 || p > 65535) continue;
   ip = who; pcPort = int(p);
   std::lock_guard<std::mutex> l(lock);
   pcName = (end && *end == ' ') ? std::string(end + 1) : std::string("your PC");
  }
 }
 closeSock(u);
 if (!ip) return false;
 pcIp = ip;
 std::ofstream last(lastPath, std::ios::trunc); last << formatIPv4(ip) << "\n";
 return true;
}

// Brings the saves of these games in line with the PC's. Returns the number of saves
// downloaded, or -1 when the PC could not be reached.
int LanSync::syncSaves(const Job& job, const std::vector<std::string>& games, int timeoutMs) {
 uint32_t ip = pcIp; int port = pcPort;
 // What both sides had at the last sync (key \t part \t sha256): tells which side changed.
 const std::string saveRoot = profileRoot(job.root); // this device's player: their saves only
 std::string basePath = saveRoot + "wifi-sync.txt";
 std::map<std::pair<std::string, std::string>, std::string> base;
 { std::ifstream in(basePath); std::string line; while (std::getline(in, line)) { auto f = split(line); if (f.size() == 3) base[{f[0], f[1]}] = f[2]; } }
 struct Remote { uint64_t size = 0; int64_t time = 0; std::string hash; };
 std::map<std::string, std::map<std::string, Remote>> remote;
 {
  sock_t s = connectTo(ip, port, timeoutMs);
  std::string rest, line, key;
  if (s == badSock || get(s, "/saves", rest, stopping, timeoutMs * 4) < 0) { if (s != badSock) closeSock(s); return -1; }
  while (readLine(s, rest, line, stopping, timeoutMs * 4)) {
   auto f = split(line);
   if (f.size() == 2 && f[0] == "K") key = f[1];
   else if (f.size() == 5 && f[0] == "S" && !key.empty() && validPart(key, f[1])) remote[key][f[1]] = {std::strtoull(f[2].c_str(), nullptr, 10), std::strtoll(f[3].c_str(), nullptr, 10), f[4]};
  }
  closeSock(s);
 }
 auto local = saveFiles(job.root, games, saveRoot);
 // Where a save from the PC goes on this device: beside the game's other saves.
 std::map<std::string, std::string> prefixes;
 for (auto& game : games) { std::string key = gameKey(game); if (!prefixes.count(key)) prefixes[key] = gameSavePrefixIn(job.root, saveRoot, game); }
 bool psp = false;
 for (auto& game : games) if (platformInfo(detectPlatform(game)).id == Platform::PSP) psp = true;
 std::string stamp = stampNow();
 int downloaded = 0;
 std::set<std::string> keys;
 for (auto& [key, prefix] : prefixes) keys.insert(key);
 if (psp || job.onlyKey.empty()) keys.insert("@psp");
 keys.insert("@autotune"); // AutoTune profiles: a few small text files, synced every time
 if (job.onlyKey.empty() && extrasWanted(job.root)) { keys.insert("@music"); keys.insert("@settings"); } // Settings > Library > Sync music and settings
 std::string ownDevice = autotuneOwnDevice(job.root);
 for (auto& key : keys) {
  if (stopping) break;
  if (!job.onlyKey.empty() && key != job.onlyKey && key != "@psp" && key != "@autotune") continue;
  if (key != "@psp" && !remote.count(key) && !local.count(key)) continue;
  std::set<std::string> parts;
  for (auto& [part, file] : local[key]) parts.insert(part);
  for (auto& [part, r] : remote[key]) parts.insert(part);
  for (auto& part : parts) {
   if (stopping) break;
   fs::path file = local[key].count(part) ? fs::u8path(local[key][part])
                 : key == "@psp" ? fs::u8path(saveRoot + "saves/psp/PSP/SAVEDATA/" + part)
                 : key == "@autotune" ? fs::u8path(job.root + "autotune/profiles/" + part)
                 : key == "@music" ? fs::u8path(job.root + "themes/music/" + part)
                 : key == "@settings" ? fs::u8path(job.root + "sync/settings.txt") : fs::u8path(prefixes[key] + part);
   std::string mine = local[key].count(part) ? hashFile(file, key == "@music") : std::string();
   bool there = remote[key].count(part) != 0;
   Remote theirs = there ? remote[key][part] : Remote{};
   std::string& was = base[{key, part}];
   if (mine == theirs.hash) { was = mine; continue; }
   bool upload, clash = false, extra = key == "@music" || key == "@settings";
   if (key == "@autotune") {
    // One way only: this device's own profiles go up (a backup) and are never replaced from
    // the PC; another device's profiles come down as read-only copies and never go up.
    bool own = !ownDevice.empty() && autotuneDeviceOf(part) == ownDevice;
    if (own ? mine.empty() : !there) continue;
    upload = own;
   }
   else if (!there) upload = true;
   else if (mine.empty()) upload = false;
   else if (theirs.hash == was) upload = true;   // only this device changed it
   else if (mine == was) upload = false;         // only the PC (another device) changed it
   else { upload = unixTime(file) >= theirs.time; clash = true; } // both changed: the newer save wins
   sock_t s = connectTo(ip, port, timeoutMs);
   if (s == badSock) return -1;
   std::string rest, q = "/save?k=" + urlEncode(key) + "&s=" + urlEncode(part);
   if (upload) {
    std::string data;
    if (!readFile(file, data)) { closeSock(s); continue; }
    if (request(s, "PUT " + q + " HTTP/1.0\r\nX-Mtime: " + std::to_string(unixTime(file)) + "\r\n", data, rest, stopping, timeoutMs * 4) >= 0) { was = mine; if (clash && !extra) ++clashes; }
   } else {
    int64_t length = get(s, q, rest, stopping, timeoutMs * 4);
    std::string data;
    if (length >= 0 && uint64_t(length) <= maxSave && readBody(s, rest, uint64_t(length), data, stopping, timeoutMs * 4) && sha256Hex(data.data(), data.size()) == theirs.hash) {
     if (key == "@settings") {
      if (writeSave(file, data, theirs.time) && applySharedSettings(job.root, data)) { was = theirs.hash; gotSettings = true; extrasChanged = true; }
     } else if (key == "@music") {
      if (writeSave(file, data, theirs.time)) { was = theirs.hash; ++gotSongs; extrasChanged = true; }
     } else {
      backupSave(key == "@autotune" ? job.root : saveRoot, file, key, part, stamp);
      if (writeSave(file, data, theirs.time)) { was = theirs.hash; if (key != "@autotune") ++downloaded; if (clash) ++clashes; }
     }
    }
   }
   closeSock(s);
  }
 }
 std::ostringstream out;
 for (auto& [k, hash] : base) if (!hash.empty()) out << k.first << "\t" << k.second << "\t" << hash << "\n";
 std::error_code ec;
 { std::ofstream file(basePath + ".tmp", std::ios::trunc); file << out.str(); }
 fs::rename(basePath + ".tmp", basePath, ec);
 return downloaded;
}

// Downloads the playable games this device does not have. Returns how many it got.
int LanSync::getGames(const Job& job, std::vector<std::string>& added) {
 uint32_t ip = pcIp; int port = pcPort;
 std::string pc; { std::lock_guard<std::mutex> l(lock); pc = pcName; }
 struct Want { unsigned game; std::string slug; std::vector<std::pair<std::string, uint64_t>> files; uint64_t total = 0; };
 std::vector<Want> want;
 {
  sock_t s = connectTo(ip, port);
  std::string rest, line;
  if (s == badSock || get(s, "/list", rest, stopping) < 0) { if (s != badSock) closeSock(s); say("Could not read the games on " + pc + ". Try again."); return -1; }
  std::set<std::string> mine;
  for (auto& h : job.have) mine.insert(gameKey(h));
  bool skip = true;
  while (readLine(s, rest, line, stopping)) {
   auto f = split(line);
   if (f.size() == 4 && f[0] == "G") {
    skip = !playableHere(f[2]) || mine.count(lower(f[2] + "/" + f[3])) || f[2].find_first_of("/\\.") != std::string::npos;
    if (!skip) want.push_back({unsigned(std::strtoul(f[1].c_str(), nullptr, 10)), f[2], {}, 0});
   } else if (f.size() == 4 && f[0] == "F" && !skip && !want.empty()) {
    uint64_t size = std::strtoull(f[2].c_str(), nullptr, 10);
    if (f[3].empty() || f[3].find_first_of("/\\:") != std::string::npos || f[3] == "." || f[3] == "..") { want.pop_back(); skip = true; continue; }
    want.back().files.push_back({f[3], size});
    want.back().total += size;
   }
  }
  closeSock(s);
 }
 int index = 0, got = 0;
 std::error_code fatEc;
 bool max4gb = fs::exists(fs::u8path(job.root + "sync/sd-max-4gb.txt"), fatEc);
 for (auto& g : want) {
  if (stopping || g.files.empty()) continue;
  ++index;
  if (max4gb && std::any_of(g.files.begin(), g.files.end(), [](const auto& f) { return f.second > 0xFFFFFFFFull; })) { ++tooBigGames; continue; }
  fs::path dir = fs::u8path(job.root + "roms/" + g.slug);
  std::error_code ec;
  fs::create_directories(dir, ec);
  auto space = fs::space(dir, ec);
  uint64_t partial = 0;
  for (auto& f : g.files) { fs::path p = dir / fs::u8path(f.first); p += ".part"; if (fs::exists(p, ec)) partial += std::min<uint64_t>(sizeOf(p), f.second); }
  if (!ec && space.available + partial < g.total + (64ull << 20)) { say("Not enough free space for " + g.files[0].first + ". Free some space and it will be fetched next time."); return got; }
  uint64_t done = 0;
  bool ok = true, tooBig = false, diskFailed = false;
  for (unsigned fi = 0; fi < g.files.size() && ok; ++fi) {
   fs::path out = dir / fs::u8path(g.files[fi].first), part = out;
   part += ".part";
   uint64_t size = g.files[fi].second, before = done;
   if (fs::exists(out, ec) && sizeOf(out) == size) { done += size; continue; }
   // A dropped connection is retried, carrying on from the bytes already in the .part file,
   // which is also kept for the next sync. A PC without resume sends the whole file again.
   bool fileOk = false;
   const int tries = 6;
   for (int attempt = 0; attempt < tries && !fileOk && !stopping; ++attempt) {
    if (attempt) {
     say("The Wi-Fi connection to " + pc + " dropped. Carrying on (try " + std::to_string(attempt + 1) + " of " + std::to_string(tries) + ")\xE2\x80\xA6");
     for (int w = 0; w < 30 && !stopping; ++w) std::this_thread::sleep_for(std::chrono::milliseconds(100));
     if (stopping) break;
    }
    uint64_t have = fs::exists(part, ec) ? sizeOf(part) : 0;
    if (have >= size) { fs::remove(part, ec); have = 0; }
    sock_t s = connectTo(ip, port);
    std::string rest;
    std::string head = "GET /file/" + std::to_string(g.game) + "/" + std::to_string(fi) + " HTTP/1.0\r\n" + (have ? "X-From: " + std::to_string(have) + "\r\n" : std::string());
    int64_t length = s == badSock ? -1 : request(s, head, "", rest, stopping);
    bool resumed = have > 0 && length >= 0 && uint64_t(length) == size - have;
    if (!resumed) have = 0;
    if (length < 0 || uint64_t(length) != size - have) { if (s != badSock) closeSock(s); continue; }
    done = before + have;
    std::ofstream file(part, std::ios::binary | (resumed ? std::ios::app : std::ios::trunc));
    if (!file) { closeSock(s); diskFailed = true; break; }
    uint64_t left = size - have;
    bool writeFailed = false;
    auto put = [&](const char* data, size_t n) { file.write(data, std::streamsize(n)); if (!file) writeFailed = true; left -= n; done += n; };
    if (!rest.empty()) put(rest.data(), size_t(std::min<uint64_t>(rest.size(), left)));
    std::vector<char> chunk(1 << 18);
    auto lastSay = std::chrono::steady_clock::now() - std::chrono::seconds(1);
    while (!writeFailed && left > 0) {
     if (stopping || !waitSock(s, 20000)) break;
     int n = int(recv(s, chunk.data(), int(std::min<uint64_t>(left, chunk.size())), 0));
     if (n <= 0) break;
     put(chunk.data(), size_t(n));
     if (std::chrono::steady_clock::now() - lastSay > std::chrono::milliseconds(500)) {
      lastSay = std::chrono::steady_clock::now();
      int pct = g.total ? int(done * 100 / g.total) : 100;
      say("Getting game " + std::to_string(index) + " of " + std::to_string(want.size()) + " from " + pc + ": " + g.files[0].first + " (" + std::to_string(pct) + "%)");
     }
    }
    closeSock(s);
    file.close();
    if (!file) writeFailed = true;
    if (writeFailed) {
     // FAT32 SD cards hold files up to 4 GB - 1 byte; anything else is a full or failing card.
     uint64_t reached = sizeOf(part);
     fs::remove(part, ec);
     if (size > 0xFFFFFFFFull && reached >= 0xFFFF0000ull) tooBig = true; else diskFailed = true;
     break;
    }
    if (left == 0) { fs::rename(part, out, ec); fileOk = !ec; if (ec) { diskFailed = true; break; } }
   }
   if (!fileOk) ok = false;
   if (tooBig || diskFailed) break;
  }
  if (stopping) return got;
  if (tooBig) {
   // Remembered on this card, so later syncs skip games this big instead of fetching 4 GB again.
   fs::create_directories(fs::u8path(job.root + "sync"), ec);
   std::ofstream(fs::u8path(job.root + "sync/sd-max-4gb.txt")) << "This SD card (FAT32) cannot hold files of 4 GB or more.\n";
   for (unsigned fi = 0; fi < g.files.size(); ++fi) { fs::path f = dir / fs::u8path(g.files[fi].first); fs::remove(f, ec); }
   ++tooBigGames;
   continue;
  }
  if (diskFailed) { say("Could not save " + g.files[0].first + " on this device's storage. Check it has space and try again."); return got; }
  if (!ok) { say("Lost the connection to " + pc + ". The next sync carries on where this one stopped."); return got; }
  ++got; ++gotGames;
  added.push_back((dir / fs::u8path(g.files[0].first)).u8string());
 }
 return got;
}

// Sends the PC this device's games that it does not have (matched like downloads, by console
// and file name), tracks first and the game file last. Each file carries on from what the PC
// already got. Returns the games sent, or -1 when the PC is too old for this or went away.
int LanSync::sendGames(const Job& job) {
 uint32_t ip = pcIp; int port = pcPort;
 std::string pc; { std::lock_guard<std::mutex> l(lock); pc = pcName; }
 std::set<std::string> theirs;
 {
  sock_t s = connectTo(ip, port);
  std::string rest, line;
  if (s == badSock || get(s, "/list", rest, stopping) < 0) { if (s != badSock) closeSock(s); return -1; }
  while (readLine(s, rest, line, stopping)) { auto f = split(line); if (f.size() == 4 && f[0] == "G") theirs.insert(lower(f[2] + "/" + f[3])); }
  closeSock(s);
 }
 std::vector<SharedGame> send;
 std::set<std::string> seen;
 for (auto& path : job.have) {
  if (detectPlatform(path) == Platform::Unknown) continue;
  std::string key = gameKey(path);
  if (theirs.count(key) || !seen.insert(key).second) continue;
  SharedGame g = describeGame(path);
  if (!g.files.empty()) send.push_back(std::move(g));
 }
 int sent = 0, index = 0;
 bool asked = false;
 for (auto& g : send) {
  if (stopping) break;
  ++index;
  uint64_t total = 0, done = 0;
  for (auto& f : g.files) total += f.size;
  std::vector<SharedFile> order(g.files.begin() + 1, g.files.end());
  order.push_back(g.files[0]);
  bool ok = true;
  for (auto& f : order) {
   if (!ok || stopping) break;
   bool fileOk = false;
   const int tries = 4;
   for (int attempt = 0; attempt < tries && !fileOk && !stopping; ++attempt) {
    if (attempt) {
     say("The Wi-Fi connection to " + pc + " dropped. Carrying on (try " + std::to_string(attempt + 1) + " of " + std::to_string(tries) + ")\xE2\x80\xA6");
     for (int w = 0; w < 30 && !stopping; ++w) std::this_thread::sleep_for(std::chrono::milliseconds(100));
     if (stopping) break;
    }
    std::string q = "c=" + urlEncode(g.slug) + "&n=" + urlEncode(f.name) + "&t=" + std::to_string(f.size);
    uint64_t have = 0;
    {
     sock_t s = connectTo(ip, port);
     std::string rest, body;
     int64_t n = s == badSock ? -1 : get(s, "/part?" + q, rest, stopping);
     if (n > 0 && n < 200) readBody(s, rest, uint64_t(n), body, stopping, 5000);
     if (s != badSock) closeSock(s);
     if (body.rfind("AI1EMU-PART ", 0) != 0) { if (!asked) return -1; continue; } // a PC older than 0.5.29 does not take games
     asked = true;
     unsigned long long h = 0; int c = 0;
     std::sscanf(body.c_str() + 12, "%llu %d", &h, &c);
     if (c == 1) { fileOk = true; break; }
     have = h <= f.size ? h : 0;
    }
    std::ifstream in(fs::u8path(f.path), std::ios::binary);
    if (have) in.seekg(std::streamoff(have));
    sock_t s = in ? connectTo(ip, port) : badSock;
    if (s == badSock) continue;
    std::string head = "PUT /game?" + q + " HTTP/1.0\r\n" + deviceHeaders + "User-Agent: AI1Emu\r\nX-From: " + std::to_string(have) + "\r\nContent-Length: " + std::to_string(f.size - have) + "\r\n\r\n";
    bool good = sendAll(s, head.data(), head.size(), stopping);
    uint64_t left = f.size - have;
    std::vector<char> chunk(1 << 18);
    auto lastSay = std::chrono::steady_clock::now() - std::chrono::seconds(1);
    while (good && left > 0 && !stopping) {
     in.read(chunk.data(), std::streamsize(std::min<uint64_t>(left, chunk.size())));
     std::streamsize n = in.gcount();
     if (n <= 0 || !sendAll(s, chunk.data(), size_t(n), stopping)) { good = false; break; }
     left -= uint64_t(n);
     if (std::chrono::steady_clock::now() - lastSay > std::chrono::milliseconds(500)) {
      lastSay = std::chrono::steady_clock::now();
      uint64_t at = done + (f.size - left);
      say("Sending game " + std::to_string(index) + " of " + std::to_string(send.size()) + " to " + pc + ": " + g.name + " (" + std::to_string(total ? int(at * 100 / total) : 100) + "%)");
     }
    }
    std::string rest, line;
    bool replied = good && left == 0 && readLine(s, rest, line, stopping, 60000);
    closeSock(s);
    if (replied && line.find(" 200") != std::string::npos) fileOk = true;
    else if (replied && line.find(" 507") != std::string::npos) { say("Not enough free space on " + pc + " for " + g.name + ". Free some space there and it is sent next time."); return sent; }
   }
   if (fileOk) done += f.size; else ok = false;
  }
  if (stopping) return sent;
  if (!ok) { say("Lost the connection to " + pc + " while sending " + g.name + ". The next sync carries on where this one stopped."); return sent; }
  ++sent; ++sentGames;
 }
 return sent;
}

void LanSync::run(const Job& job) {
#if defined(__SWITCH__)
 // Auto-sleep would turn the Wi-Fi off part way through a long download.
 appletSetAutoSleepDisabled(true);
 struct Awake { ~Awake() { appletSetAutoSleepDisabled(false); } } awake;
#endif
 if (!pcIp || job.onlyKey.empty()) {
  say("Looking for AI1 Emu on your PC\xE2\x80\xA6");
  if (!find(job.root, job.quiet)) {
   if (stopping) return;
   say(job.quiet ? "PC not found on this Wi-Fi. Games and saves sync when it is."
                 : "No PC found. On your PC: open AI1 Emu and turn on Settings > Library > Share games on home Wi-Fi. Both need the same Wi-Fi.");
   return;
  }
 }
 std::string pc; { std::lock_guard<std::mutex> l(lock); pc = pcName; }
 deviceHeaders = "X-AI1-Device: " + deviceSecret(job.root) + "\r\nX-AI1-Name: " + urlEncode(deviceName()) + "\r\nX-AI1-Player: " + std::to_string(activePlayer(job.root) + 1) + "\r\n";
 if (job.onlyKey.empty() && !pairWithPc(job, pc)) return;
 if (!job.onlyKey.empty()) {
  int n = syncSaves(job, job.have, 3000);
  if (n < 0) { pcIp = 0; say("Could not reach " + pc + " to sync this game's save. It syncs next time."); return; }
  gotSaves += n;
  say("Save synced with " + pc);
  return;
 }
 say("Syncing saves with " + pc + "\xE2\x80\xA6");
 int saves = syncSaves(job, job.have, 3000);
 if (saves < 0) { pcIp = 0; say("Could not reach " + pc + ". Try again."); return; }
 gotSaves += saves;
 std::vector<std::string> added;
 if (job.games) {
  say("Checking " + pc + " for new games\xE2\x80\xA6");
  if (getGames(job, added) > 0) {
   int more = syncSaves(job, added, 3000); // saves of the games just added
   if (more > 0) gotSaves += more;
  }
  if (stopping) return;
  { std::lock_guard<std::mutex> l(lock); if (status.rfind("Not enough", 0) == 0 || status.rfind("Lost", 0) == 0 || status.rfind("Could not save", 0) == 0) return; }
  say("Checking which games " + pc + " does not have\xE2\x80\xA6");
  sendGames(job);
  if (stopping) return;
 }
 std::string what;
 if (gotGames) what = std::to_string(gotGames) + (gotGames == 1 ? " new game" : " new games");
 if (gotSaves) what += std::string(what.empty() ? "" : " and ") + std::to_string(gotSaves) + (gotSaves == 1 ? " newer save" : " newer saves");
 if (gotSongs) what += std::string(what.empty() ? "" : " and ") + std::to_string(gotSongs) + (gotSongs == 1 ? " song" : " songs");
 if (gotSettings) what += std::string(what.empty() ? "" : " and ") + "your settings";
 { std::lock_guard<std::mutex> l(lock); if (status.rfind("Not enough", 0) == 0 || status.rfind("Lost", 0) == 0 || status.rfind("Could not save", 0) == 0) return; }
 std::string clashNote = clashes == 0 ? std::string() : clashes == 1
  ? ". A save changed here and on " + pc + ": the newer one was kept, the other is in the game's Restore save page"
  : ". " + std::to_string(clashes) + " saves changed here and on " + pc + ": the newer ones were kept, the others are in each game's Restore save page";
 std::string bigNote = tooBigGames == 0 ? std::string() : ". " + std::to_string(int(tooBigGames)) + (tooBigGames == 1 ? " game is" : " games are")
  + " over 4 GB, too big for this SD card (FAT32). Formatting the card as exFAT allows them";
 std::string sentNote = sentGames == 0 ? std::string() : "Sent " + std::to_string(int(sentGames)) + (sentGames == 1 ? " game to " : " games to ") + pc;
 say((what.empty() ? (sentNote.empty() ? "Up to date with " + pc + " \xC2\xB7 games and saves" : sentNote) : "Got " + what + " from " + pc + (sentNote.empty() ? "" : ". " + sentNote)) + clashNote + bigNote);
}
} // namespace lan
