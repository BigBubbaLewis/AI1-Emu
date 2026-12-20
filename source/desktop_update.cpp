// SPDX-License-Identifier: MIT - AI1 Emu contributors, 2026.
#include "desktop_update.h"
#include "app_version.h"
#include "https_get.h"
#include "sha256.h"
#include <algorithm>
#include <atomic>
#include <cctype>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <spawn.h>
#include <unistd.h>
extern char** environ;
#endif

namespace fs = std::filesystem;
namespace desktopupdate {

// ---------------------------------------------------------------- a small JSON reader
namespace {
struct Json {
 enum Type { Null, Bool, Number, String, Array, Object } type = Null;
 bool b = false; double n = 0; std::string s;
 std::vector<Json> items; std::vector<std::pair<std::string, Json>> fields;
 const Json* get(const std::string& key) const { for (auto& f : fields) if (f.first == key) return &f.second; return nullptr; }
 std::string str(const std::string& key) const { auto* v = get(key); return v && v->type == String ? v->s : std::string(); }
 bool flag(const std::string& key) const { auto* v = get(key); return v && v->type == Bool && v->b; }
 long long num(const std::string& key) const { auto* v = get(key); return v && v->type == Number ? (long long)v->n : 0; }
};
struct Parser {
 const std::string& t; size_t p = 0; int depth = 0;
 explicit Parser(const std::string& text) : t(text) {}
 void ws() { while (p < t.size() && std::isspace((unsigned char)t[p])) ++p; }
 bool lit(const char* w) { size_t n = std::strlen(w); if (t.compare(p, n, w) != 0) return false; p += n; return true; }
 bool hex4(unsigned& v) { if (p + 4 > t.size()) return false; v = 0; for (int i = 0; i < 4; ++i) { char c = t[p++]; v <<= 4; if (c >= '0' && c <= '9') v |= unsigned(c - '0'); else if (c >= 'a' && c <= 'f') v |= unsigned(c - 'a' + 10); else if (c >= 'A' && c <= 'F') v |= unsigned(c - 'A' + 10); else return false; } return true; }
 void utf8(std::string& o, unsigned c) {
  if (c < 0x80) o += char(c);
  else if (c < 0x800) { o += char(0xC0 | (c >> 6)); o += char(0x80 | (c & 63)); }
  else if (c < 0x10000) { o += char(0xE0 | (c >> 12)); o += char(0x80 | ((c >> 6) & 63)); o += char(0x80 | (c & 63)); }
  else { o += char(0xF0 | (c >> 18)); o += char(0x80 | ((c >> 12) & 63)); o += char(0x80 | ((c >> 6) & 63)); o += char(0x80 | (c & 63)); }
 }
 bool string(std::string& o) {
  if (p >= t.size() || t[p] != '"') return false;
  ++p;
  while (p < t.size()) {
   char c = t[p++];
   if (c == '"') return true;
   if (c != '\\') { o += c; continue; }
   if (p >= t.size()) return false;
   char e = t[p++];
   switch (e) {
    case '"': o += '"'; break; case '\\': o += '\\'; break; case '/': o += '/'; break;
    case 'b': o += '\b'; break; case 'f': o += '\f'; break; case 'n': o += '\n'; break; case 'r': o += '\r'; break; case 't': o += '\t'; break;
    case 'u': {
     unsigned c1; if (!hex4(c1)) return false;
     if (c1 >= 0xD800 && c1 < 0xDC00 && t.compare(p, 2, "\\u") == 0) { p += 2; unsigned c2; if (!hex4(c2)) return false; c1 = 0x10000 + ((c1 - 0xD800) << 10) + (c2 - 0xDC00); }
     utf8(o, c1); break;
    }
    default: return false;
   }
  }
  return false;
 }
 bool value(Json& v) {
  if (++depth > 64) return false;
  ws();
  if (p >= t.size()) return false;
  char c = t[p];
  bool ok = true;
  if (c == '{') {
   v.type = Json::Object; ++p; ws();
   if (p < t.size() && t[p] == '}') ++p;
   else for (;;) {
    std::string key; ws();
    if (!string(key)) { ok = false; break; }
    ws(); if (p >= t.size() || t[p] != ':') { ok = false; break; } ++p;
    Json item; if (!value(item)) { ok = false; break; }
    v.fields.emplace_back(std::move(key), std::move(item));
    ws(); if (p < t.size() && t[p] == ',') { ++p; continue; }
    if (p < t.size() && t[p] == '}') { ++p; break; }
    ok = false; break;
   }
  } else if (c == '[') {
   v.type = Json::Array; ++p; ws();
   if (p < t.size() && t[p] == ']') ++p;
   else for (;;) {
    Json item; if (!value(item)) { ok = false; break; }
    v.items.push_back(std::move(item));
    ws(); if (p < t.size() && t[p] == ',') { ++p; continue; }
    if (p < t.size() && t[p] == ']') { ++p; break; }
    ok = false; break;
   }
  } else if (c == '"') { v.type = Json::String; ok = string(v.s); }
  else if (lit("true")) { v.type = Json::Bool; v.b = true; }
  else if (lit("false")) { v.type = Json::Bool; }
  else if (lit("null")) { v.type = Json::Null; }
  else {
   size_t start = p;
   while (p < t.size() && (std::isdigit((unsigned char)t[p]) || std::strchr("+-.eE", t[p]))) ++p;
   if (p == start) ok = false;
   else { v.type = Json::Number; try { v.n = std::stod(t.substr(start, p - start)); } catch (...) { ok = false; } }
  }
  --depth;
  return ok;
 }
};
std::string lower(std::string s) { for (char& c : s) c = char(std::tolower((unsigned char)c)); return s; }
} // namespace

bool parseVersion(const std::string& text, int out[3]) {
 size_t p = 0;
 if (p < text.size() && (text[p] == 'v' || text[p] == 'V')) ++p;
 for (int i = 0; i < 3; ++i) {
  size_t start = p;
  long v = 0;
  while (p < text.size() && std::isdigit((unsigned char)text[p]) && p - start < 4) v = v * 10 + (text[p++] - '0');
  if (p == start) return false;
  out[i] = int(v);
  if (i < 2) { if (p >= text.size() || text[p] != '.') return false; ++p; }
 }
 return true;
}
bool newer(const int a[3], const int b[3]) { for (int i = 0; i < 3; ++i) if (a[i] != b[i]) return a[i] > b[i]; return false; }

bool pickRelease(const std::string& releasesJson, bool windows, Release& out, bool& found, std::string& error) {
 found = false;
 Json root;
 Parser parser(releasesJson);
 if (!parser.value(root) || root.type != Json::Array) { error = "GitHub's answer could not be read"; return false; }
 for (auto& r : root.items) {
  if (r.type != Json::Object || r.flag("draft")) continue;
  auto* assets = r.get("assets");
  if (!assets || assets->type != Json::Array) continue;
  const Json* package = nullptr; const Json* sums = nullptr;
  for (auto& a : assets->items) {
   std::string name = a.str("name"), low = lower(name);
   bool match = windows ? (low.find("windows") != std::string::npos && low.size() > 4 && low.compare(low.size() - 4, 4, ".zip") == 0)
                        : (low.find("linux") != std::string::npos && low.size() > 7 && low.compare(low.size() - 7, 7, ".tar.gz") == 0);
   if (match && !package) package = &a;
   if (name == "SHA256SUMS.txt") sums = &a;
  }
  if (!package) continue; // a Switch or Android release: look further back
  int v[3];
  if (!parseVersion(r.str("tag_name"), v)) continue;
  out.version = std::to_string(v[0]) + "." + std::to_string(v[1]) + "." + std::to_string(v[2]);
  out.assetName = package->str("name");
  out.assetUrl = package->str("browser_download_url");
  out.size = package->num("size");
  out.sumsUrl = sums ? sums->str("browser_download_url") : std::string();
  found = true;
  return true;
 }
 return true;
}

std::string checksumFor(const std::string& sums, const std::string& file) {
 size_t p = 0;
 while (p < sums.size()) {
  size_t end = sums.find('\n', p);
  if (end == std::string::npos) end = sums.size();
  std::string line = sums.substr(p, end - p);
  p = end + 1;
  while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
  if (line.size() < 66) continue;
  std::string hash = line.substr(0, 64), rest = line.substr(64);
  size_t i = 0;
  while (i < rest.size() && (rest[i] == ' ' || rest[i] == '*' || rest[i] == '\t')) ++i;
  if (i == 0 || rest.substr(i) != file) continue;
  bool hex = std::all_of(hash.begin(), hash.end(), [](char c) { return std::isxdigit((unsigned char)c) != 0; });
  if (hex) return lower(hash);
 }
 return "";
}

bool keepsUserData(const std::string& relative) {
 std::string r = lower(relative);
 for (const char* dir : {"data", "azahar/user", "cemu/portable", "userdata", "update-new", "update-previous"}) {
  std::string d = dir;
  if (r == d || r.rfind(d + "/", 0) == 0) return true;
 }
 return r == "portable";
}

bool install(const fs::path& app, std::vector<archive::Entry> entries, const std::string& mainFile, std::string& error, int& replaced) {
 replaced = 0;
 // Packages hold one top folder ("AI1-Emu-v0.5.30-Windows-x64/..."): install what is inside it.
 std::string top;
 bool oneTop = !entries.empty();
 for (auto& e : entries) {
  std::string first = e.name.substr(0, e.name.find('/'));
  if (top.empty()) top = first;
  if (first != top || (e.name == first && !e.folder)) { oneTop = false; break; }
 }
 if (oneTop) {
  std::vector<archive::Entry> inner;
  for (auto& e : entries) if (e.name.size() > top.size() + 1) { e.name.erase(0, top.size() + 1); inner.push_back(std::move(e)); }
  entries.swap(inner);
 }
 bool hasMain = false;
 for (auto& e : entries) if (!e.folder && !e.link && e.name == mainFile && !e.data.empty()) hasMain = true;
 if (!hasMain) { error = "the download is not an AI1 Emu package for this system"; return false; }

 std::error_code ec;
 fs::path staging = app / "update-new", previous = app / "update-previous";
 fs::remove_all(staging, ec);
 fs::remove_all(previous, ec);
 ec.clear();
 fs::create_directories(staging, ec);
 if (ec) { error = "could not write in the app folder (" + ec.message() + ")"; return false; }
 // 1. Write everything into update-new/ first, so a full drive stops here with nothing changed.
 for (auto& e : entries) {
  if (e.folder || e.link) continue;
  fs::path to = staging / fs::u8path(e.name);
  fs::create_directories(to.parent_path(), ec);
  std::ofstream out(to, std::ios::binary);
  out.write(e.data.data(), std::streamsize(e.data.size()));
  out.close();
  if (!out) { fs::remove_all(staging, ec); error = "could not write the new files (is the drive full?)"; return false; }
#ifndef _WIN32
  if (e.mode) fs::permissions(to, fs::perms(e.mode & 0777), ec);
#endif
 }
 // 2. Swap each file in, keeping the old one in update-previous/. Undone on any failure.
 struct Move { fs::path from, to; };
 std::vector<Move> done;
 auto undo = [&] {
  for (auto it = done.rbegin(); it != done.rend(); ++it) { std::error_code e2; fs::rename(it->to, it->from, e2); }
  std::error_code e2;
  fs::remove_all(staging, e2);
 };
 for (auto& e : entries) {
  fs::path dest = app / fs::u8path(e.name);
  if (e.folder) { if (!fs::exists(dest, ec)) fs::create_directories(dest, ec); continue; }
  bool exists = fs::exists(fs::symlink_status(dest, ec));
  if (keepsUserData(e.name) && exists) continue; // never replace the player's own files
  fs::create_directories(dest.parent_path(), ec);
  if (exists) {
   fs::path keep = previous / fs::u8path(e.name);
   fs::create_directories(keep.parent_path(), ec);
   ec.clear();
   fs::rename(dest, keep, ec);
   if (ec) { undo(); error = "could not replace " + e.name + " (" + ec.message() + "). Nothing was changed"; return false; }
   done.push_back({dest, keep});
  }
  ec.clear();
  if (e.link) {
#ifndef _WIN32
   fs::create_symlink(fs::u8path(e.data), dest, ec);
#endif
  } else fs::rename(staging / fs::u8path(e.name), dest, ec);
  if (ec) { undo(); error = "could not install " + e.name + " (" + ec.message() + "). Nothing was changed"; return false; }
  done.push_back({fs::path(), dest}); // marker: a new file (removed on undo below)
  done.back().from = staging / fs::u8path(e.name);
  ++replaced;
 }
 fs::remove_all(staging, ec);
 std::ofstream note(previous / "ABOUT.txt");
 note << "AI1 Emu kept the files its update replaced here (it was version " AI1EMU_VERSION ").\n"
         "To go back, close AI1 Emu and copy everything in this folder over the app folder.\n"
         "The next update replaces this folder.\n";
 return true;
}

// ---------------------------------------------------------------- the steps, on a worker thread
namespace {
std::mutex lock;
State current;
Release offer;
std::string package; // the verified download
std::atomic<size_t> received{0};
std::atomic<bool> busy{false}, restartAsked{false};
std::atomic<bool> never{false};

#ifdef _WIN32
const bool onWindows = true;
const char* mainName = "AI1Emu.exe";
#else
const bool onWindows = false;
const char* mainName = "ai1emu-library";
#endif

fs::path appFolder() {
#ifdef _WIN32
 std::wstring buf(32768, L'\0');
 DWORD n = GetModuleFileNameW(nullptr, buf.data(), DWORD(buf.size()));
 buf.resize(n);
 fs::path self(buf);
#else
 std::error_code ec;
 fs::path self = fs::read_symlink("/proc/self/exe", ec);
#endif
 fs::path dir = self.parent_path();
 if (dir.filename() == "cores") dir = dir.parent_path();
 return dir;
}
void set(int phase, const std::string& message, int percent = 0) {
 std::lock_guard<std::mutex> g(lock);
 current.phase = phase; current.message = message; current.percent = percent;
}
std::string mb(long long bytes) { return std::to_string((bytes + 524288) / 1048576) + " MB"; }

void check() {
 int mine[3];
 parseVersion(AI1EMU_VERSION, mine);
 set(Checking, "Looking for a newer version...");
 std::string body, error;
 long status = 0;
 HttpsOptions o; o.followRedirects = true;
 if (!httpsGet("https://api.github.com/repos/BigBubbaLewis/AI1-Emu/releases?per_page=20", body, status, error, never, 8u << 20, o) || status != 200) {
  set(Failed, "Could not check for updates. Check the internet connection and try again.");
  return;
 }
 Release r; bool found = false;
 if (!pickRelease(body, onWindows, r, found, error)) { set(Failed, "Could not check for updates (" + error + ")."); return; }
 std::string here = AI1EMU_VERSION;
 int v[3];
 if (!found || !parseVersion(r.version, v) || !newer(v, mine)) {
  set(Latest, "You have the newest version (" + here + ")." + (found ? "" : std::string(" No newer ") + (onWindows ? "Windows" : "Linux") + " version has been published."));
  return;
 }
 if (r.sumsUrl.empty()) { set(Failed, "Version " + r.version + " has no checksum file, so it can't be checked. Nothing was downloaded."); return; }
 if (r.size <= 0 || r.size > (1ll << 30) || r.assetUrl.rfind("https://", 0) != 0) { set(Failed, "Version " + r.version + " has an unexpected size. Nothing was downloaded."); return; }
 { std::lock_guard<std::mutex> g(lock); offer = r; }
 set(Available, "Version " + r.version + " is available (" + mb(r.size) + "). Press A to download it. Your games, saves and settings stay.");
}

void download() {
 Release r;
 { std::lock_guard<std::mutex> g(lock); r = offer; }
 set(Downloading, "Downloading version " + r.version + "...", 0);
 std::string sums, error, data;
 long status = 0;
 HttpsOptions small; small.followRedirects = true;
 if (!httpsGet(r.sumsUrl, sums, status, error, never, 1u << 20, small) || status != 200) { set(Failed, "Could not download the checksum file. Nothing was installed."); return; }
 std::string want = checksumFor(sums, r.assetName);
 if (want.empty()) { set(Failed, "Version " + r.version + " is not in its checksum file, so it can't be checked. Nothing was downloaded."); return; }
 received = 0;
 // GitHub hands each download to one of several servers, and on some home connections one of
 // them crawls (tens of KB/s) while the others are fast. A connection that slows to a crawl is
 // dropped and a new one carries on from the bytes already here; the last tries keep any speed,
 // so a connection that is simply slow still finishes.
 const int tries = 12, fussyTries = 8;
 for (int attempt = 0; attempt < tries && (long long)data.size() < r.size; ++attempt) {
  HttpsOptions big; big.followRedirects = true; big.longTransfer = true; big.received = &received;
  big.resumeFrom = data.size();
  big.minBytesPerSec = attempt < fussyTries ? 200u * 1024 : 0;
  std::string part;
  status = 0;
  bool ok = httpsGet(r.assetUrl, part, status, error, never, size_t(r.size) + 1 - data.size(), big);
  // Kept even when the connection slowed or dropped part-way: it is the file from that point.
  if (status == 200) data.swap(part);                       // from the start (resuming ignored)
  else if (status == 206 && big.resumeFrom) data += part;   // the rest
  else if (ok) break;                                       // an HTTP error: retrying won't help
  received = data.size();
 }
 if ((status != 200 && status != 206) || (long long)data.size() != r.size) {
  set(Failed, "The download stopped. Check the internet connection and try again. Nothing was installed.");
  return;
 }
 if (sha256Hex(data.data(), data.size()) != want) { set(Failed, "The download does not match its checksum, so it was thrown away. Nothing was installed."); return; }
 { std::lock_guard<std::mutex> g(lock); package.swap(data); }
 set(Ready, "Version " + r.version + " is downloaded and checked. Press A to install it: AI1 Emu restarts, and your games, saves and settings stay.");
}

void installNow() {
 Release r;
 std::string data;
 { std::lock_guard<std::mutex> g(lock); r = offer; data.swap(package); }
 set(Installing, "Installing version " + r.version + "...");
 std::vector<archive::Entry> entries;
 std::string error;
 bool ok = onWindows ? archive::readZip(data, entries, error) : archive::readTarGz(data, entries, error);
 data.clear(); data.shrink_to_fit();
 int replaced = 0;
 if (ok) ok = install(appFolder(), std::move(entries), mainName, error, replaced);
 if (!ok) { set(Failed, "The update could not be installed: " + error + "."); return; }
 set(Installed, "Version " + r.version + " is installed. Press A to restart AI1 Emu. (The old files are kept in update-previous.)");
}

void run(void (*step)()) {
 if (busy.exchange(true)) return;
 std::thread([step] { step(); busy = false; }).detach();
}
} // namespace

State state() {
 State s;
 { std::lock_guard<std::mutex> g(lock); s = current; }
 if (s.phase == Downloading) {
  long long size = offer.size;
  s.percent = size > 0 ? int(std::min<long long>(100, (long long)received * 100 / size)) : 0;
 }
 return s;
}

void action(const std::string& what) {
 if (busy) return;
 int p = state().phase;
 if (what == "check") { if (p == Idle) run(check); return; }
 if (p == Available) run(download);
 else if (p == Ready) run(installNow);
 else if (p == Installed) restartAsked = true;
 else run(check);
}

bool takeRestart() { return restartAsked.exchange(false); }

bool restart() {
 fs::path app = appFolder();
#ifdef _WIN32
 std::wstring exe = (app / "AI1Emu.exe").wstring(), cmd = L"\"" + exe + L"\"";
 STARTUPINFOW si{}; si.cb = sizeof si;
 PROCESS_INFORMATION pi{};
 if (!CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, app.wstring().c_str(), &si, &pi)) return false;
 CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
 return true;
#else
 fs::path launcher = app / "ai1emu";
 std::error_code ec;
 std::string exe = (fs::exists(launcher, ec) ? launcher : app / "ai1emu-library").string();
 char* argv[] = {exe.data(), nullptr};
 pid_t pid;
 return posix_spawn(&pid, exe.c_str(), nullptr, nullptr, argv, environ) == 0;
#endif
}

void cleanUp() {
 std::error_code ec;
 fs::remove_all(appFolder() / "update-new", ec);
}

} // namespace desktopupdate
