// SPDX-License-Identifier: MIT
#include "cover_fetch.h"
#include "app_version.h"
#include "app_log.h"
#include "cover_names.h"
#include "network.h"
#include "safe_file.h"
#include <cstring>
#include <filesystem>
#include <fstream>
#include "https_get.h"

namespace {
const size_t coverLimit = 4 * 1024 * 1024; // covers are small; refuse anything huge

} // namespace

CoverFetcher::~CoverFetcher() {
 { std::lock_guard<std::mutex> lock(mutex); stop = true; }
 wake.notify_all();
 cancelHttps();
 if (thread) SDL_WaitThread(thread, nullptr);
}

void CoverFetcher::add(Job job) {
 if (failed) return;
 { std::lock_guard<std::mutex> lock(mutex); queue.push_back(std::move(job)); }
 if (!thread) { thread = SDL_CreateThread(entry, "ai1-cover-fetch", this); appLog(thread ? "Covers: download thread started" : "Covers: thread failed"); }
 wake.notify_one();
}

std::vector<std::string> CoverFetcher::takeFinished() {
 std::lock_guard<std::mutex> lock(mutex);
 std::vector<std::string> out;
 out.swap(finished);
 return out;
}

int CoverFetcher::entry(void* self) { static_cast<CoverFetcher*>(self)->run(); return 0; }

void CoverFetcher::run() {
 SDL_SetThreadPriority(SDL_THREAD_PRIORITY_LOW); // the library screen always comes first
 if (!networkStart()) { failed = true; appLog("Covers: no network, stopping until next launch"); return; }
 unsigned saved = 0, none = 0;
 for (;;) {
  Job job;
  {
   std::unique_lock<std::mutex> lock(mutex);
   wake.wait(lock, [this] { return stop.load() || !queue.empty(); });
   if (stop) return;
   job = std::move(queue.front());
   queue.pop_front();
  }
  struct Sink { std::string data; } sink;
  long status = 0;
  std::string error, url = job.url;
  // Follow libretro's symlinked pictures, and try simpler names when the full one is missing.
  std::vector<std::string> simpler = cover_names::fallbacks(cover_names::nameFromUrl(job.url));
  size_t nextName = 0;
  int links = 0;
  bool ok = false;
  for (;;) {
   sink.data.clear();
   status = 0;
   ok = httpsGet(url, sink.data, status, error, stop, coverLimit);
   if (stop) return;
   if (!ok) break;
   std::string target;
   if (status == 200 && links < 3 && !(target = cover_names::linkTarget(sink.data)).empty()) { url = cover_names::urlWithName(job.url, target); ++links; continue; }
   if (status == 404 && nextName < simpler.size()) { url = cover_names::urlWithName(job.url, simpler[nextName++]); links = 0; continue; }
   // Not on libretro-thumbnails: GameTDB, by the game's own ID.
   if (status == 404 && !job.alt.empty() && url != job.alt) { url = job.alt; nextName = simpler.size(); links = 3; continue; }
   break;
  }
  if (!ok) { failed = true; appLog("Covers: HTTPS error " + error + ", stopping until next launch"); return; }
  std::error_code ec;
  std::filesystem::create_directories(std::filesystem::path(job.dest).parent_path(), ec);
  if (status == 404) { std::ofstream(job.dest + ".none") << cover_names::noneNote() << "\n"; appLog("Covers: none online (" + std::to_string(++none) + ")"); continue; }
  static const char png[] = "\x89PNG\r\n\x1a\n";
  if (status != 200 || sink.data.size() < 8 || std::memcmp(sink.data.data(), png, 8) != 0) { appLog("Covers: skipped, HTTP " + std::to_string(status)); continue; }
  if (safeWriteFile(job.dest + ".png", sink.data.data(), sink.data.size())) {
   std::lock_guard<std::mutex> lock(mutex);
   finished.push_back(job.dest);
   ++saved;
  }
  if (saved && saved % 10 == 1) appLog("Covers: " + std::to_string(saved) + " saved so far");
 }
}
