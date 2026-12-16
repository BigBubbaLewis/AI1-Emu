// SPDX-License-Identifier: MIT - AI1 Emu contributors, 2026.
// The PC updater's parts (desktop_update.h): picking the right GitHub release, reading its
// checksum list, unpacking .zip and .tar.gz packages, and installing without touching the
// player's data. No network: the download steps themselves are not run here.
#include "desktop_update.h"
#include <cassert>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <zlib.h>
namespace fs = std::filesystem;
using namespace desktopupdate;

static std::string deflateRaw(const std::string& in, bool gzip) {
 z_stream z{};
 deflateInit2(&z, 9, Z_DEFLATED, gzip ? 16 + MAX_WBITS : -MAX_WBITS, 8, Z_DEFAULT_STRATEGY);
 std::string out(deflateBound(&z, uLong(in.size())) + 64, '\0');
 z.next_in = (Bytef*)in.data(); z.avail_in = uInt(in.size());
 z.next_out = (Bytef*)out.data(); z.avail_out = uInt(out.size());
 int r = deflate(&z, Z_FINISH); assert(r == Z_STREAM_END);
 out.resize(z.total_out); deflateEnd(&z);
 return out;
}
static void put16(std::string& s, unsigned v) { s += char(v & 255); s += char(v >> 8 & 255); }
static void put32(std::string& s, unsigned long v) { put16(s, unsigned(v & 0xFFFF)); put16(s, unsigned(v >> 16)); }
// A zip with deflated files (and folders when the name ends in /).
static std::string makeZip(const std::vector<std::pair<std::string, std::string>>& files) {
 std::string zip, dir;
 for (auto& f : files) {
  bool folder = f.first.back() == '/';
  std::string packed = folder ? std::string() : deflateRaw(f.second, false);
  unsigned long crc = crc32(0L, (const Bytef*)f.second.data(), uInt(f.second.size()));
  unsigned long offset = zip.size();
  put32(zip, 0x04034b50); put16(zip, 20); put16(zip, 0); put16(zip, folder ? 0 : 8); put16(zip, 0); put16(zip, 0);
  put32(zip, crc); put32(zip, packed.size()); put32(zip, f.second.size()); put16(zip, unsigned(f.first.size())); put16(zip, 0);
  zip += f.first; zip += packed;
  put32(dir, 0x02014b50); put16(dir, 20); put16(dir, 20); put16(dir, 0); put16(dir, folder ? 0 : 8); put16(dir, 0); put16(dir, 0);
  put32(dir, crc); put32(dir, packed.size()); put32(dir, f.second.size()); put16(dir, unsigned(f.first.size())); put16(dir, 0); put16(dir, 0);
  put16(dir, 0); put16(dir, 0); put32(dir, 0); put32(dir, offset); dir += f.first;
 }
 unsigned long at = zip.size();
 zip += dir;
 put32(zip, 0x06054b50); put16(zip, 0); put16(zip, 0); put16(zip, unsigned(files.size())); put16(zip, unsigned(files.size()));
 put32(zip, dir.size()); put32(zip, at); put16(zip, 0);
 return zip;
}
static void tarHeader(std::string& tar, const std::string& name, size_t size, char type, const std::string& link = "", unsigned mode = 0644) {
 std::string h(512, '\0');
 std::snprintf(&h[0], 100, "%s", name.substr(0, 99).c_str());
 std::snprintf(&h[100], 8, "%07o", mode);
 std::snprintf(&h[124], 12, "%011o", unsigned(size));
 h[156] = type;
 std::snprintf(&h[157], 100, "%s", link.c_str());
 std::memcpy(&h[257], "ustar", 5);
 std::memset(&h[148], ' ', 8);
 unsigned sum = 0; for (unsigned char c : h) sum += c;
 std::snprintf(&h[148], 8, "%06o", sum);
 tar += h;
}
static void tarFile(std::string& tar, const std::string& name, const std::string& data, unsigned mode = 0644) {
 if (name.size() > 99) { tarHeader(tar, "././@LongLink", name.size() + 1, 'L'); tar += name; tar += '\0'; tar.append((512 - (name.size() + 1) % 512) % 512, '\0'); }
 tarHeader(tar, name, data.size(), '0', "", mode);
 tar += data; tar.append((512 - data.size() % 512) % 512, '\0');
}
static std::string read(const fs::path& p) { std::ifstream in(p, std::ios::binary); std::stringstream s; s << in.rdbuf(); return s.str(); }
static void write(const fs::path& p, const std::string& s) { fs::create_directories(p.parent_path()); std::ofstream(p, std::ios::binary) << s; }

int main() {
 // Versions
 int a[3], b[3];
 assert(parseVersion("v0.5.30-preview", a) && a[0] == 0 && a[1] == 5 && a[2] == 30);
 assert(parseVersion("0.5.29", b) && newer(a, b) && !newer(b, a) && !newer(a, a));
 assert(!parseVersion("preview", a) && !parseVersion("v1.2", a));

 // Releases: the newest one with a package for this system; drafts and other systems skipped.
 std::string json = R"([
  {"tag_name":"v0.6.0","draft":true,"assets":[{"name":"AI1-Emu-v0.6.0-Windows-x64.zip","size":10,"browser_download_url":"https://example.invalid/draft.zip"}]},
  {"tag_name":"v0.5.31","draft":false,"assets":[{"name":"AI1-Emu-v0.5.31-Android-preview.apk","size":5,"browser_download_url":"https://example.invalid/a.apk"},{"name":"SHA256SUMS.txt","size":1,"browser_download_url":"https://example.invalid/s1"}]},
  {"tag_name":"v0.5.30","draft":false,"assets":[{"name":"AI1-Emu-v0.5.30-Linux-x86_64.tar.gz","size":20,"browser_download_url":"https://example.invalid/l.tar.gz"},
   {"name":"AI1-Emu-v0.5.30-Windows-x64.zip","size":30,"browser_download_url":"https://example.invalid/w.zip"},{"name":"SHA256SUMS.txt","size":1,"browser_download_url":"https://example.invalid/s2"}],
   "body":"Escapes \" \\ \u00e9 \ud83d\ude00 and numbers 1.5e3"}
 ])";
 Release r; bool found = false; std::string error;
 assert(pickRelease(json, true, r, found, error) && found);
 assert(r.version == "0.5.30" && r.assetName == "AI1-Emu-v0.5.30-Windows-x64.zip" && r.size == 30 && r.sumsUrl == "https://example.invalid/s2");
 assert(pickRelease(json, false, r, found, error) && found && r.assetName == "AI1-Emu-v0.5.30-Linux-x86_64.tar.gz");
 assert(pickRelease(R"([{"tag_name":"v1.0.0","assets":[]}])", true, r, found, error) && !found);
 assert(!pickRelease("{not json", true, r, found, error));

 // Checksum lists ("hash  name" and "hash *name")
 std::string h1(64, 'a'), h2(64, 'B');
 std::string sums = h1 + "  AI1-Emu-v0.5.30-Linux-x86_64.tar.gz\r\n" + h2 + " *AI1-Emu-v0.5.30-Windows-x64.zip\n";
 assert(checksumFor(sums, "AI1-Emu-v0.5.30-Linux-x86_64.tar.gz") == h1);
 assert(checksumFor(sums, "AI1-Emu-v0.5.30-Windows-x64.zip") == std::string(64, 'b'));
 assert(checksumFor(sums, "other.zip").empty());

 // What an update never replaces
 assert(keepsUserData("data/saves/gba/x.sav") && keepsUserData("Data") && keepsUserData("azahar/user/config/qt-config.ini"));
 assert(keepsUserData("cemu/portable/keys.txt") && keepsUserData("userdata/x") && keepsUserData("portable"));
 assert(!keepsUserData("AI1Emu.exe") && !keepsUserData("cores/mgba.exe") && !keepsUserData("azahar/azahar.exe") && !keepsUserData("database.tsv"));

 // Zip: deflated files and folders; unsafe names refused
 std::vector<archive::Entry> entries;
 std::string big(200000, 'x'); for (size_t i = 0; i < big.size(); i += 7) big[i] = char('a' + i % 26);
 std::string zip = makeZip({{"Pkg/", ""}, {"Pkg/AI1Emu.exe", "new program"}, {"Pkg/cores/mgba.exe", big}});
 assert(archive::readZip(zip, entries, error));
 assert(entries.size() == 3 && entries[0].folder && entries[1].name == "Pkg/AI1Emu.exe" && entries[1].data == "new program" && entries[2].data == big);
 assert(!archive::readZip(makeZip({{"../evil.exe", "x"}}), entries, error));
 assert(!archive::readZip(makeZip({{"C:/evil.exe", "x"}}), entries, error));
 std::string damaged = zip; damaged[zip.size() / 3] ^= 0x55; // inside the compressed core
 assert(!archive::readZip(damaged, entries, error));
 assert(!archive::readZip("not a zip", entries, error));

 // tar.gz: files with modes, folders, links and long names
 std::string tar, longName = "Pkg/" + std::string(120, 'n') + ".txt";
 tarHeader(tar, "Pkg/", 0, '5', "", 0755);
 tarFile(tar, "Pkg/ai1emu-library", "linux program", 0755);
 tarFile(tar, longName, "long");
 tarHeader(tar, "Pkg/azahar/AppRun", 0, '2', "usr/bin/azahar", 0777);
 tar.append(1024, '\0');
 assert(archive::readTarGz(deflateRaw(tar, true), entries, error));
 assert(entries.size() == 4 && entries[0].folder && entries[1].mode == 0755 && entries[1].data == "linux program");
 assert(entries[2].name == longName && entries[3].link && entries[3].data == "usr/bin/azahar");
 std::string evil; tarFile(evil, "../x", "y"); evil.append(1024, '\0');
 assert(!archive::readTarGz(deflateRaw(evil, true), entries, error));

 // Installing: program files replaced (old ones kept), the player's data never touched.
 fs::path app = fs::temp_directory_path() / "ai1emu-update-test";
 fs::remove_all(app);
 write(app / "AI1Emu.exe", "old program");
 write(app / "cores/mgba.exe", "old core");
 write(app / "data/saves/gba/Game.sav", "my save");
 write(app / "data/settings.txt", "theme=night");
 write(app / "azahar/user/config/qt-config.ini", "my 3ds settings");
 write(app / "cemu/portable/keys.txt", "my keys");
 std::string pkg = makeZip({{"Pkg/", ""}, {"Pkg/AI1Emu.exe", "new program"}, {"Pkg/cores/mgba.exe", "new core"}, {"Pkg/cores/ppsspp.exe", "added core"},
  {"Pkg/data/roms/gba/", ""}, {"Pkg/data/settings.txt", "theme=white"}, {"Pkg/data/new-default.txt", "default"},
  {"Pkg/azahar/user/config/qt-config.ini", "package settings"}, {"Pkg/azahar/azahar.exe", "azahar app"}, {"Pkg/cemu/portable/", ""}});
 assert(archive::readZip(pkg, entries, error));
 int replaced = 0;
 assert(install(app, entries, "AI1Emu.exe", error, replaced));
 assert(read(app / "AI1Emu.exe") == "new program" && read(app / "cores/mgba.exe") == "new core" && read(app / "cores/ppsspp.exe") == "added core");
 assert(read(app / "azahar/azahar.exe") == "azahar app");
 assert(read(app / "data/saves/gba/Game.sav") == "my save" && read(app / "data/settings.txt") == "theme=night");
 assert(read(app / "data/new-default.txt") == "default"); // a missing default file is added
 assert(fs::is_directory(app / "data/roms/gba"));
 assert(read(app / "azahar/user/config/qt-config.ini") == "my 3ds settings" && read(app / "cemu/portable/keys.txt") == "my keys");
 assert(read(app / "update-previous/AI1Emu.exe") == "old program" && read(app / "update-previous/cores/mgba.exe") == "old core");
 assert(fs::exists(app / "update-previous/ABOUT.txt") && !fs::exists(app / "update-new"));
 assert(!fs::exists(app / "update-previous/data"));

 // A package without the program is refused, and nothing changes.
 assert(archive::readZip(makeZip({{"Pkg/cores/mgba.exe", "wrong"}}), entries, error));
 assert(!install(app, entries, "AI1Emu.exe", error, replaced));
 assert(read(app / "cores/mgba.exe") == "new core");
 fs::remove_all(app);
 std::puts("PASS: PC updater picks the right release, checks checksums, reads zip and tar.gz safely, and installs without touching data, azahar/user or cemu/portable");
 return 0;
}
