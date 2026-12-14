// SPDX-License-Identifier: MIT
#pragma once
#include <string>
#include <vector>
// Name handling for libretro-thumbnails box art (used by the cover downloader).
namespace cover_names {

// Text of a "<dest>.none" note written before name fallbacks and links were followed.
// Such notes are asked again once; newer notes start with a different line.
inline const char* oldNoneNote() { return "No cover on libretro-thumbnails. Add your own in covers/."; }
inline const char* noneNote() { return "No cover on libretro-thumbnails (also tried simpler names). Add your own in covers/."; }

inline std::string percentEncode(const std::string& name) {
 static const char* hex = "0123456789ABCDEF";
 std::string out;
 for (unsigned char c : name) {
  if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') out += char(c);
  else { out += '%'; out += hex[c >> 4]; out += hex[c & 15]; }
 }
 return out;
}

inline std::string percentDecode(const std::string& text) {
 auto value = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; };
 std::string out;
 for (size_t i = 0; i < text.size(); ++i) {
  if (text[i] == '%' && i + 2 < text.size() && value(text[i + 1]) >= 0 && value(text[i + 2]) >= 0) { out += char(value(text[i + 1]) * 16 + value(text[i + 2])); i += 2; }
  else out += text[i];
 }
 return out;
}

// The picture name at the end of a cover URL, decoded ("Name (USA).png").
inline std::string nameFromUrl(const std::string& url) {
 auto slash = url.rfind('/');
 return percentDecode(slash == std::string::npos ? url : url.substr(slash + 1));
}

// The same URL with its last part replaced by another picture name.
inline std::string urlWithName(const std::string& url, const std::string& name) {
 auto slash = url.rfind('/');
 return (slash == std::string::npos ? std::string() : url.substr(0, slash + 1)) + percentEncode(name);
}

// Many libretro-thumbnails pictures are git symlinks to another picture. Served raw,
// such a file is just the target's name ("Pokemon Omega Ruby (USA) (...).png").
// Returns that target's file name, or "" when the body is not a link.
inline std::string linkTarget(const std::string& body) {
 if (body.empty() || body.size() > 400) return "";
 for (unsigned char c : body) if (c < 0x20) return "";
 if (body.size() < 5 || body.compare(body.size() - 4, 4, ".png") != 0) return "";
 auto slash = body.rfind('/');
 std::string name = slash == std::string::npos ? body : body.substr(slash + 1);
 return name.size() > 4 ? name : "";
}

// Simpler names to try when a cover is not found under the game's full name:
// "Paper Mario (USA) (LodgeNet).png" -> "Paper Mario (USA).png", and
// "Legend of Zelda, The - The Wind Waker (USA, Canada).png" -> "... (USA).png".
inline std::vector<std::string> fallbacks(const std::string& name) {
 std::vector<std::string> out;
 if (name.size() < 5 || name.compare(name.size() - 4, 4, ".png") != 0) return out;
 std::string title = name.substr(0, name.size() - 4);
 auto open = title.find(" (");
 if (open == std::string::npos) return out;
 auto close = title.find(')', open);
 if (close == std::string::npos) return out;
 std::string base = title.substr(0, open), group = title.substr(open + 1, close - open);
 auto add = [&](const std::string& candidate) {
  if (candidate == name) return;
  for (auto& o : out) if (o == candidate) return;
  out.push_back(candidate);
 };
 add(base + " " + group + ".png");
 std::string inner = group.substr(1, group.size() - 2);
 auto comma = inner.find(", ");
 if (comma != std::string::npos) add(base + " (" + inner.substr(0, comma) + ").png");
 return out;
}

} // namespace cover_names
