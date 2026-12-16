// SPDX-License-Identifier: MIT - AI1 Emu contributors, 2026.
// Reads the PC update packages in memory: .zip (Windows; stored or deflated entries) and
// .tar.gz (Linux; files, folders and symbolic links, GNU long names, pax paths).
// Every name is checked: no absolute paths, no "..", no drive letters. Uses zlib.
#pragma once
#include <zlib.h>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace archive {

struct Entry {
 std::string name;   // forward slashes, relative, without a trailing slash
 std::string data;   // file contents (empty for folders and links)
 bool folder = false;
 bool link = false;  // a symbolic link to data
 unsigned mode = 0;  // Unix permission bits from a tar (0 when unknown)
};

// A relative path made only of ordinary parts ("a/b.txt"), with "\" turned into "/".
inline bool cleanName(std::string& name) {
 for (char& c : name) if (c == '\\') c = '/';
 while (!name.empty() && name.back() == '/') name.pop_back();
 if (name.empty() || name[0] == '/' || name.find(':') != std::string::npos) return false;
 size_t start = 0;
 while (start <= name.size()) {
  size_t end = name.find('/', start);
  if (end == std::string::npos) end = name.size();
  std::string part = name.substr(start, end - start);
  if (part.empty() || part == "." || part == "..") return false;
  start = end + 1;
 }
 return true;
}

inline uint32_t le16(const unsigned char* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8; }
inline uint32_t le32(const unsigned char* p) { return le16(p) | le16(p + 2) << 16; }

// Raw deflate (zip) or gzip (tar.gz) data to bytes; limit guards against a bomb.
inline bool inflateAll(const unsigned char* in, size_t size, std::string& out, bool gzip, size_t limit, size_t expect = 0) {
 z_stream z{};
 if (inflateInit2(&z, gzip ? 16 + MAX_WBITS : -MAX_WBITS) != Z_OK) return false;
 out.clear();
 if (expect && expect <= limit) out.reserve(expect);
 z.next_in = const_cast<unsigned char*>(in);
 z.avail_in = uInt(size);
 char buffer[1 << 16];
 int result = Z_OK;
 while (result != Z_STREAM_END) {
  z.next_out = reinterpret_cast<Bytef*>(buffer);
  z.avail_out = sizeof buffer;
  result = inflate(&z, Z_NO_FLUSH);
  if (result != Z_OK && result != Z_STREAM_END) { inflateEnd(&z); return false; }
  out.append(buffer, sizeof buffer - z.avail_out);
  if (out.size() > limit) { inflateEnd(&z); return false; }
  if (result == Z_OK && z.avail_in == 0 && z.avail_out != 0) { inflateEnd(&z); return false; } // truncated
 }
 inflateEnd(&z);
 return true;
}

// A .zip: read through its central directory. Zip64 and encrypted entries are refused.
inline bool readZip(const std::string& zip, std::vector<Entry>& entries, std::string& error, size_t limit = size_t(2) << 30) {
 entries.clear();
 const auto* b = reinterpret_cast<const unsigned char*>(zip.data());
 size_t n = zip.size(), eocd = std::string::npos;
 if (n >= 22)
  for (size_t i = n - 22;; --i) { // the end record, after at most a 64 KB comment
   if (le32(b + i) == 0x06054b50) { eocd = i; break; }
   if (i == 0 || n - 22 - i >= 65535) break;
  }
 if (eocd == std::string::npos) { error = "not a zip file"; return false; }
 uint32_t count = le16(b + eocd + 10), dirSize = le32(b + eocd + 12), dirOffset = le32(b + eocd + 16);
 if (dirOffset == 0xFFFFFFFFu || size_t(dirOffset) + dirSize > n) { error = "unsupported zip"; return false; }
 size_t p = dirOffset, total = 0;
 for (uint32_t k = 0; k < count; ++k) {
  if (p + 46 > n || le32(b + p) != 0x02014b50) { error = "damaged zip"; return false; }
  uint32_t flags = le16(b + p + 8), method = le16(b + p + 10), packed = le32(b + p + 20), size = le32(b + p + 24);
  uint32_t nameLen = le16(b + p + 28), extraLen = le16(b + p + 30), commentLen = le16(b + p + 32), local = le32(b + p + 42);
  if (p + 46 + nameLen > n) { error = "damaged zip"; return false; }
  Entry e;
  e.name.assign(zip, p + 46, nameLen);
  e.folder = !e.name.empty() && (e.name.back() == '/' || e.name.back() == '\\');
  p += 46 + nameLen + extraLen + commentLen;
  if (!cleanName(e.name)) { error = "unsafe name in zip"; return false; }
  if (flags & 1) { error = "encrypted zip"; return false; }
  if (packed == 0xFFFFFFFFu || size == 0xFFFFFFFFu || local == 0xFFFFFFFFu) { error = "unsupported zip"; return false; }
  if (!e.folder) {
   if (size_t(local) + 30 > n || le32(b + local) != 0x04034b50) { error = "damaged zip"; return false; }
   size_t start = local + 30 + le16(b + local + 26) + le16(b + local + 28);
   if (start + packed > n) { error = "damaged zip"; return false; }
   total += size;
   if (total > limit) { error = "zip too large"; return false; }
   if (method == 0) { if (packed != size) { error = "damaged zip"; return false; } e.data.assign(zip, start, packed); }
   else if (method == 8) { if (!inflateAll(b + start, packed, e.data, false, size, size) || e.data.size() != size) { error = "damaged zip entry " + e.name; return false; } }
   else { error = "unsupported compression in zip"; return false; }
   if (uint32_t(crc32(0L, reinterpret_cast<const Bytef*>(e.data.data()), uInt(e.data.size()))) != le32(b + (p - 46 - nameLen - extraLen - commentLen) + 16)) { error = "checksum mismatch in zip entry " + e.name; return false; }
  }
  entries.push_back(std::move(e));
 }
 return true;
}

inline unsigned long long octal(const char* p, size_t len) {
 unsigned long long v = 0;
 for (size_t i = 0; i < len && p[i]; ++i) { if (p[i] == ' ') continue; if (p[i] < '0' || p[i] > '7') break; v = v * 8 + unsigned(p[i] - '0'); }
 return v;
}

// A .tar.gz (ustar / GNU / pax). Hard links and devices are refused.
inline bool readTarGz(const std::string& gz, std::vector<Entry>& entries, std::string& error, size_t limit = size_t(2) << 30) {
 entries.clear();
 std::string tar;
 if (!inflateAll(reinterpret_cast<const unsigned char*>(gz.data()), gz.size(), tar, true, limit)) { error = "damaged or too large tar.gz"; return false; }
 size_t p = 0;
 std::string longName, longLink;
 while (p + 512 <= tar.size()) {
  const char* h = tar.data() + p;
  bool zero = true;
  for (int i = 0; i < 512; ++i) if (h[i]) { zero = false; break; }
  if (zero) break;
  unsigned long long size = octal(h + 124, 12);
  char type = h[156];
  size_t body = p + 512, next = body + size_t((size + 511) / 512 * 512);
  if (body + size > tar.size()) { error = "damaged tar"; return false; }
  std::string content(tar, body, size_t(size));
  p = next;
  if (type == 'L') { longName = content.c_str(); continue; }
  if (type == 'K') { longLink = content.c_str(); continue; }
  if (type == 'x') { // pax: path= and linkpath= records
   size_t q = 0;
   while (q < content.size()) {
    size_t space = content.find(' ', q);
    if (space == std::string::npos) break;
    size_t len = std::stoul(content.substr(q, space - q));
    if (!len || q + len > content.size()) break;
    std::string rec = content.substr(space + 1, q + len - space - 2);
    if (rec.rfind("path=", 0) == 0) longName = rec.substr(5);
    if (rec.rfind("linkpath=", 0) == 0) longLink = rec.substr(9);
    q += len;
   }
   continue;
  }
  if (type == 'g') continue;
  Entry e;
  if (!longName.empty()) e.name = longName;
  else {
   std::string name(h, strnlen(h, 100)), prefix(h + 345, strnlen(h + 345, 155));
   e.name = prefix.empty() ? name : prefix + "/" + name;
  }
  std::string target = !longLink.empty() ? longLink : std::string(h + 157, strnlen(h + 157, 100));
  longName.clear(); longLink.clear();
  if (e.name == "." || e.name == "./") continue;
  if (e.name.rfind("./", 0) == 0) e.name.erase(0, 2);
  if (!cleanName(e.name)) { error = "unsafe name in tar"; return false; }
  e.mode = unsigned(octal(h + 100, 8)) & 0777;
  if (type == '5') e.folder = true;
  else if (type == '2') { e.link = true; e.data = target; if (target.empty() || target[0] == '/') { error = "unsafe link in tar"; return false; } }
  else if (type == '0' || type == '\0' || type == '7') e.data = std::move(content);
  else { error = "unsupported entry in tar"; return false; }
  entries.push_back(std::move(e));
 }
 return true;
}

} // namespace archive
