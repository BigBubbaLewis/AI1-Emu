// SPDX-License-Identifier: MIT - AI1 Emu contributors, 2026.
// Settings > Updates on Windows and Linux, the same steps as on Android (AppUpdate.java):
// check this repository's GitHub releases for a newer AI1 Emu for this system, download it,
// check it against the release's SHA256SUMS.txt, install it over the app's own files and
// restart. Never touched: data/ (games, saves, settings), azahar/user/, cemu/portable/ and, on
// Linux, userdata/ and the portable marker. Every replaced file is kept in update-previous/,
// so the update can be undone by copying that folder back.
#pragma once
#include <filesystem>
#include <string>
#include <vector>
#include "archive_extract.h"

namespace desktopupdate {

enum Phase { Idle, Checking, Latest, Available, Downloading, Ready, Failed, Installing, Installed };
struct State { int phase = Idle; int percent = 0; std::string message; };

State state();
// "check" (the Updates page opened: checks once) or "press" (the button).
void action(const std::string& what);
// True once after "Restart now": the caller starts the new app (restart()) and quits.
bool takeRestart();
bool restart();
// At start: removes what a finished update left behind (the old program file on Windows).
void cleanUp();

// --- Parts used by the steps above, separate so tests can check them ---
struct Release { std::string version, assetName, assetUrl, sumsUrl; long long size = 0; };
// "v0.5.30-preview" -> {0,5,30}; false when the text has no x.y.z at its start.
bool parseVersion(const std::string& text, int out[3]);
bool newer(const int a[3], const int b[3]);
// The newest non-draft release with a file for this system (Windows: "...windows....zip",
// Linux: "...linux....tar.gz"). found=false with no error when there is none.
bool pickRelease(const std::string& releasesJson, bool windows, Release& out, bool& found, std::string& error);
// The SHA-256 (lowercase hex) that a SHA256SUMS.txt lists for file, or "".
std::string checksumFor(const std::string& sums, const std::string& file);
// Paths an update never replaces (user data), relative with forward slashes.
bool keepsUserData(const std::string& relative);
// Installs the package's files into app (its single top folder, if any, removed first). The
// replaced files go to app/update-previous/; on any failure everything is put back.
bool install(const std::filesystem::path& app, std::vector<archive::Entry> entries, const std::string& mainFile, std::string& error, int& replaced);

} // namespace desktopupdate
