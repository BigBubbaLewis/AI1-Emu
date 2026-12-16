// SPDX-License-Identifier: MIT - AI1 Emu contributors, 2026.
#include "game_shortcut.h"
#include "third_party/stb_image.h"
#include <zlib.h>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#ifdef _WIN32
#include <windows.h>
#include <objbase.h>
#include <shlobj.h>
#include <shobjidl.h>
#endif
#if defined(__linux__) && !defined(__ANDROID__)
#include <sys/stat.h>
#include <unistd.h>
#endif
#ifdef __ANDROID__
#include "android_glue.h"
#endif

namespace fs = std::filesystem;

namespace shortcut {
namespace {
bool writeFile(const std::string& path, const void* data, size_t n) {
 std::error_code ec;
 fs::create_directories(fs::u8path(path).parent_path(), ec);
 std::string tmp = path + ".tmp";
 {
  std::ofstream f(fs::u8path(tmp), std::ios::binary | std::ios::trunc);
  if (!f) return false;
  f.write(static_cast<const char*>(data), std::streamsize(n));
  if (!f) return false;
 }
 fs::rename(fs::u8path(tmp), fs::u8path(path), ec);
 if (ec) { fs::remove(fs::u8path(path), ec); ec.clear(); fs::rename(fs::u8path(tmp), fs::u8path(path), ec); }
 return !ec;
}
void put32(std::vector<unsigned char>& v, uint32_t x) { for (int s = 24; s >= 0; s -= 8) v.push_back((unsigned char)(x >> s)); }
void chunk(std::vector<unsigned char>& png, const char* type, const std::vector<unsigned char>& data) {
 put32(png, uint32_t(data.size()));
 size_t start = png.size();
 png.insert(png.end(), type, type + 4);
 png.insert(png.end(), data.begin(), data.end());
 uLong crc = crc32(0L, png.data() + start, uInt(png.size() - start));
 put32(png, uint32_t(crc));
}
#if defined(_WIN32) || (defined(__linux__) && !defined(__ANDROID__))
// The folder holding AI1 Emu's own program (the runner programs live in its cores/ folder).
fs::path appFolder() {
#ifdef _WIN32
 wchar_t buf[MAX_PATH * 4];
 DWORD n = GetModuleFileNameW(nullptr, buf, DWORD(std::size(buf)));
 fs::path self = n ? fs::path(std::wstring(buf, n)) : fs::path();
#else
 std::error_code ec;
 fs::path self = fs::read_symlink("/proc/self/exe", ec);
#endif
 fs::path dir = self.parent_path();
 if (dir.filename() == "cores") dir = dir.parent_path();
 return dir;
}
#endif
} // namespace

std::string safeName(const std::string& title) {
 std::string out;
 for (unsigned char c : title) {
  if (c < 32 || c == '"' || c == '`' || c == '$' || c == '%') continue;
  if (std::strchr("<>:/\\|?*", c)) {
   while (!out.empty() && out.back() == ' ') out.pop_back();
   if (!out.empty() && out.back() != '-') out += " - ";
   continue;
  }
  out += char(c);
 }
 while (!out.empty() && (out.back() == ' ' || out.back() == '.' || out.back() == '-')) out.pop_back();
 size_t start = out.find_first_not_of(" .-");
 out = start == std::string::npos ? std::string() : out.substr(start);
 std::string squeezed;
 for (char c : out) if (!(c == ' ' && !squeezed.empty() && squeezed.back() == ' ')) squeezed += c;
 if (squeezed.size() > 60) { size_t cut = 60; while (cut > 0 && (static_cast<unsigned char>(squeezed[cut]) & 0xC0) == 0x80) --cut; squeezed.resize(cut); }
 return squeezed.empty() ? std::string("Game") : squeezed;
}

// Decodes a picture file to RGBA (free with stbi_image_free). A Windows icon (.ico), which the
// PC library also uses as a cover, gives its largest embedded PNG picture.
static unsigned char* decodePicture(const std::string& name, int& w, int& h) {
 std::error_code ec;
 if (!fs::is_regular_file(fs::u8path(name), ec)) return nullptr;
 std::ifstream file(fs::u8path(name), std::ios::binary | std::ios::ate);
 if (!file) return nullptr;
 auto size = file.tellg();
 if (size <= 0 || size > 8 * 1024 * 1024) return nullptr;
 std::vector<unsigned char> bytes(static_cast<size_t>(size));
 file.seekg(0);
 if (!file.read(reinterpret_cast<char*>(bytes.data()), size)) return nullptr;
 const unsigned char* data = bytes.data();
 size_t length = bytes.size();
 auto u16 = [&](size_t at) { return unsigned(data[at] | data[at + 1] << 8); };
 auto u32 = [&](size_t at) { return size_t(data[at] | data[at + 1] << 8 | data[at + 2] << 16 | size_t(data[at + 3]) << 24); };
 if (length >= 6 && u16(0) == 0 && u16(2) == 1) { // icon directory
  size_t best = 0, bestArea = 0;
  for (unsigned i = 0, n = u16(4); i < n && 6 + 16 * (i + 1) <= length; ++i) {
   size_t entry = 6 + 16 * i, bytesHere = u32(entry + 8), offset = u32(entry + 12);
   if (offset >= length || bytesHere > length - offset || bytesHere < 8 || std::memcmp(data + offset, "\x89PNG", 4) != 0) continue;
   size_t side = data[entry] ? data[entry] : 256, area = side * (data[entry + 1] ? data[entry + 1] : 256);
   if (area > bestArea) { bestArea = area; best = entry; }
  }
  if (!bestArea) return nullptr;
  size_t offset = u32(best + 12), bytesHere = u32(best + 8);
  data += offset; length = bytesHere;
 }
 int c = 0;
 if (!stbi_info_from_memory(data, int(length), &w, &h, &c) || w <= 0 || h <= 0 || w > 4096 || h > 4096) return nullptr;
 return stbi_load_from_memory(data, int(length), &w, &h, &c, 4);
}

std::vector<unsigned char> squareIcon(const std::string& cover, int n) {
 std::vector<unsigned char> out;
 if (cover.empty() || n <= 0) return out;
 for (const char* ext : {"", ".png", ".jpg", ".jpeg", ".ico"}) {
  int w = 0, h = 0;
  unsigned char* px = decodePicture(cover + ext, w, h);
  if (!px) continue;
  out.assign(size_t(n) * size_t(n) * 4, 0);
  float scale = std::min(float(n) / float(w), float(n) / float(h));
  int dw = std::max(1, int(w * scale + .5f)), dh = std::max(1, int(h * scale + .5f));
  int ox = (n - dw) / 2, oy = (n - dh) / 2;
  // Box filter: each output pixel averages the source pixels it covers.
  for (int y = 0; y < dh; ++y) {
   int sy0 = y * h / dh, sy1 = std::max(sy0 + 1, (y + 1) * h / dh);
   for (int x = 0; x < dw; ++x) {
    int sx0 = x * w / dw, sx1 = std::max(sx0 + 1, (x + 1) * w / dw);
    unsigned sum[4] = {0, 0, 0, 0}, count = 0;
    for (int sy = sy0; sy < sy1; ++sy)
     for (int sx = sx0; sx < sx1; ++sx) {
      const unsigned char* p = px + (size_t(sy) * size_t(w) + size_t(sx)) * 4;
      for (int k = 0; k < 4; ++k) sum[k] += p[k];
      ++count;
     }
    unsigned char* o = out.data() + (size_t(oy + y) * size_t(n) + size_t(ox + x)) * 4;
    for (int k = 0; k < 4; ++k) o[k] = (unsigned char)(sum[k] / count);
   }
  }
  stbi_image_free(px);
  return out;
 }
 return out;
}

std::vector<unsigned char> pngBytes(const unsigned char* rgba, int w, int h) {
 std::vector<unsigned char> raw;
 raw.reserve(size_t(h) * (size_t(w) * 4 + 1));
 for (int y = 0; y < h; ++y) {
  raw.push_back(0); // no filter
  raw.insert(raw.end(), rgba + size_t(y) * size_t(w) * 4, rgba + size_t(y + 1) * size_t(w) * 4);
 }
 uLongf packedSize = compressBound(uLong(raw.size()));
 std::vector<unsigned char> packed(packedSize);
 if (compress2(packed.data(), &packedSize, raw.data(), uLong(raw.size()), 9) != Z_OK) return {};
 packed.resize(packedSize);
 std::vector<unsigned char> png = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
 std::vector<unsigned char> ihdr;
 put32(ihdr, uint32_t(w)); put32(ihdr, uint32_t(h));
 ihdr.insert(ihdr.end(), {8, 6, 0, 0, 0}); // 8-bit RGBA
 chunk(png, "IHDR", ihdr);
 chunk(png, "IDAT", packed);
 chunk(png, "IEND", {});
 return png;
}

bool writePng(const std::string& path, const unsigned char* rgba, int w, int h) {
 auto png = pngBytes(rgba, w, h);
 return !png.empty() && writeFile(path, png.data(), png.size());
}

bool writeIco(const std::string& path, const unsigned char* rgba, int n) {
 auto png = pngBytes(rgba, n, n);
 if (png.empty()) return false;
 std::vector<unsigned char> ico = {0, 0, 1, 0, 1, 0};
 auto le16 = [&](unsigned v) { ico.push_back((unsigned char)v); ico.push_back((unsigned char)(v >> 8)); };
 auto le32 = [&](uint32_t v) { for (int s = 0; s < 32; s += 8) ico.push_back((unsigned char)(v >> s)); };
 ico.push_back((unsigned char)(n >= 256 ? 0 : n)); ico.push_back((unsigned char)(n >= 256 ? 0 : n));
 ico.push_back(0); ico.push_back(0);
 le16(1); le16(32); le32(uint32_t(png.size())); le32(22);
 ico.insert(ico.end(), png.begin(), png.end());
 return writeFile(path, ico.data(), ico.size());
}

std::vector<unsigned char> launcherNro(const std::vector<unsigned char>& stub, const std::string& title) {
 auto rd32 = [&](size_t at) { uint32_t v = 0; for (int i = 3; i >= 0; --i) v = (v << 8) | stub[at + size_t(i)]; return v; };
 auto rd64 = [&](size_t at) { uint64_t v = 0; for (int i = 7; i >= 0; --i) v = (v << 8) | stub[at + size_t(i)]; return v; };
 if (stub.size() < 0x80 || std::memcmp(stub.data() + 0x10, "NRO0", 4) != 0) return {};
 size_t nroSize = rd32(0x18);
 if (nroSize + 0x38 > stub.size() || std::memcmp(stub.data() + nroSize, "ASET", 4) != 0) return {};
 uint64_t nacpOffset = rd64(nroSize + 0x18), nacpSize = rd64(nroSize + 0x20);
 if (nacpSize < 0x3000 || nroSize + nacpOffset + nacpSize > stub.size()) return {};
 std::vector<unsigned char> out = stub;
 size_t nacp = nroSize + size_t(nacpOffset);
 std::string name = title;
 if (name.size() > 0x1FF) { size_t cut = 0x1FF; while (cut > 0 && (static_cast<unsigned char>(name[cut]) & 0xC0) == 0x80) --cut; name.resize(cut); }
 for (int lang = 0; lang < 16; ++lang) {
  unsigned char* entry = out.data() + nacp + size_t(lang) * 0x300;
  std::memset(entry, 0, 0x200);
  std::memcpy(entry, name.data(), name.size());
 }
 return out;
}

std::string where() {
#if defined(_WIN32)
 return "On your desktop and in the Start menu (AI1 Emu folder)";
#elif defined(__ANDROID__)
 return "On your home screen (your launcher asks first)";
#elif defined(__SWITCH__)
 return "In the Homebrew Menu, under the game's name";
#elif defined(__linux__)
 return "In your applications menu and on your desktop";
#else
 return "Not available here";
#endif
}

bool create(const Request& r, std::string& message) {
 std::string name = safeName(r.title);
 std::error_code ec;
 if (r.game.find_first_of("\"\r\n") != std::string::npos) { message = "Rename this game file to remove quotes first"; return false; }
 if (!fs::is_regular_file(fs::u8path(r.game), ec)) { message = "This game file is not on this device"; return false; }
 std::string icons = r.root + "shortcuts/icons/";
 std::vector<unsigned char> icon = squareIcon(r.cover, 256);
#if defined(_WIN32)
 fs::path app = appFolder();
 fs::path exe = app / "AI1Emu.exe";
 if (!fs::exists(exe, ec)) { message = "Could not find AI1Emu.exe"; return false; }
 std::string ico = icons + name + ".ico";
 bool haveIcon = !icon.empty() && writeIco(ico, icon.data(), 256);
 auto wide = [](const std::string& s) { int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0); std::wstring w(size_t(n > 0 ? n - 1 : 0), L'\0'); if (n > 1) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &w[0], n); return w; };
 HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
 auto save = [&](const fs::path& lnk) {
  IShellLinkW* link = nullptr;
  if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, reinterpret_cast<void**>(&link)))) return false;
  link->SetPath(exe.wstring().c_str());
  link->SetArguments((L"--play \"" + wide(r.game) + L"\"").c_str());
  link->SetWorkingDirectory(app.wstring().c_str());
  link->SetDescription(wide("Play " + r.title + " in AI1 Emu").c_str());
  link->SetIconLocation(haveIcon ? fs::u8path(ico).wstring().c_str() : exe.wstring().c_str(), 0);
  IPersistFile* file = nullptr;
  bool ok = SUCCEEDED(link->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&file)));
  if (ok) { std::error_code e; fs::create_directories(lnk.parent_path(), e); ok = SUCCEEDED(file->Save(lnk.wstring().c_str(), TRUE)); file->Release(); }
  link->Release();
  return ok;
 };
 auto known = [](REFKNOWNFOLDERID id) { PWSTR p = nullptr; fs::path out; if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &p))) out = p; CoTaskMemFree(p); return out; };
 fs::path desktop = known(FOLDERID_Desktop), programs = known(FOLDERID_Programs);
 bool onDesktop = !desktop.empty() && save(desktop / fs::u8path(name + ".lnk"));
 bool inStart = !programs.empty() && save(programs / "AI1 Emu" / fs::u8path(name + ".lnk"));
 if (SUCCEEDED(init)) CoUninitialize();
 if (!onDesktop && !inStart) { message = "Windows did not allow the shortcut to be made"; return false; }
 message = onDesktop && inStart ? "Shortcut added to your desktop and Start menu" : onDesktop ? "Shortcut added to your desktop" : "Shortcut added to the Start menu";
 return true;
#elif defined(__ANDROID__)
 std::string png = icons + name + ".png";
 bool haveIcon = !icon.empty() && writePng(png, icon.data(), 256, 256);
 message = android::pinShortcut(name, r.game, haveIcon ? png : std::string());
 if (message.empty()) { message = "Check your home screen: your launcher may ask first"; return true; }
 return false;
#elif defined(__SWITCH__)
 const std::string stubPath = "sdmc:/switch/ai1emu/launch-stub.nro";
 std::ifstream in(stubPath, std::ios::binary);
 std::vector<unsigned char> stub{std::istreambuf_iterator<char>(in), {}};
 std::vector<unsigned char> nro = launcherNro(stub, r.title);
 if (nro.empty()) { message = "Open AI1 Emu once from the Homebrew Menu, then try again"; return false; }
 std::string folder = "sdmc:/switch/ai1emu-" + name + "/";
 std::string base = folder + "ai1emu-" + name;
 std::string gameLine = r.game + "\n";
 if (!writeFile(base + ".game", gameLine.data(), gameLine.size()) || !writeFile(base + ".nro", nro.data(), nro.size())) {
  message = "Could not write to the SD card"; return false;
 }
 if (!icon.empty()) writePng(base + ".png", icon.data(), 256, 256); // for NRO forwarder tools
 message = "Added to the Homebrew Menu as \"" + r.title + "\"";
 return true;
#elif defined(__linux__)
 fs::path app = appFolder();
 fs::path script = app / "ai1emu";
 if (!fs::exists(script, ec)) { message = "Could not find AI1 Emu's start script"; return false; }
 std::string png = icons + name + ".png";
 bool haveIcon = !icon.empty() && writePng(png, icon.data(), 256, 256);
 // Exec quoting: " ` $ \ are escaped with a backslash inside the quotes, and the file's string
 // escaping doubles every backslash again (so a literal backslash is four); % is doubled.
 auto quote = [](const std::string& s) {
  std::string q = "\"";
  for (char c : s) {
   if (c == '\\') q += "\\\\\\\\";
   else if (c == '"' || c == '`' || c == '$') { q += "\\\\"; q += c; }
   else if (c == '%') q += "%%";
   else q += c;
  }
  return q + "\"";
 };
 std::string entry = "[Desktop Entry]\nType=Application\nName=" + r.title + "\nComment=Play in AI1 Emu\nExec=" + quote(script.string()) + " --play " + quote(r.game) +
                     "\nIcon=" + (haveIcon ? png : (app / "ai1emu.png").string()) + "\nTerminal=false\nCategories=Game;\n";
 const char* home = std::getenv("HOME");
 const char* data = std::getenv("XDG_DATA_HOME");
 fs::path apps = data && *data ? fs::path(data) / "applications" : fs::path(home ? home : "") / ".local/share/applications";
 std::string file = "ai1emu-game-" + name + ".desktop";
 bool inMenu = home && writeFile((apps / file).string(), entry.data(), entry.size());
 // The desktop folder: XDG_DESKTOP_DIR from user-dirs.dirs, else ~/Desktop.
 fs::path desktop;
 if (home) {
  std::ifstream dirs(fs::path(home) / ".config/user-dirs.dirs");
  std::string line;
  while (std::getline(dirs, line)) if (line.rfind("XDG_DESKTOP_DIR=", 0) == 0) {
   std::string v = line.substr(16);
   if (v.size() >= 2 && v.front() == '"') v = v.substr(1, v.size() - 2);
   if (v.rfind("$HOME", 0) == 0) v = std::string(home) + v.substr(5);
   desktop = v;
  }
  if (desktop.empty()) desktop = fs::path(home) / "Desktop";
 }
 bool onDesktop = false;
 if (!desktop.empty() && fs::is_directory(desktop, ec)) {
  fs::path target = desktop / file;
  onDesktop = writeFile(target.string(), entry.data(), entry.size());
  if (onDesktop) chmod(target.c_str(), 0755); // desktops only run marked entries
 }
 if (!inMenu && !onDesktop) { message = "Could not write the shortcut"; return false; }
 message = inMenu && onDesktop ? "Shortcut added to your apps menu and desktop" : inMenu ? "Shortcut added to your apps menu" : "Shortcut added to your desktop";
 return true;
#else
 (void)icon; (void)name;
 message = "Shortcuts are not available here";
 return false;
#endif
}
} // namespace shortcut
