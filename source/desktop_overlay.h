// SPDX-License-Identifier: MIT - AI1 Emu contributors, 2026.
// Speed overlay (in-game menu > Display > Speed overlay, or F3 on PC). Shows frames shown per second,
// emulation speed, time spent emulating each frame, this runner's CPU use (100% = one
// core) and memory (resident set), and the pacing mode. GPU load has no portable
// source on Linux, so the overlay names the renderer instead of guessing a number.
// Where CPU or memory cannot be read (Switch, Android), those lines are left out.
#pragma once
#include <SDL.h>
#include <cstdio>
#include <cstring>
#include <string>
#include "ui_kit.h"
#if defined(__linux__) && !defined(__SWITCH__)
#include <unistd.h>
#endif
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>
#endif

struct PerfOverlay {
 double windowStart = 0, cpuStart = 0, runMs = 0;
 unsigned shown = 0, emulated = 0;
 // Last full second.
 double shownFps = 0, speed = 0, frameMs = 0, cpu = -1, ramMb = -1;
 bool ready = false;

 static double now() { return double(SDL_GetPerformanceCounter()) / double(SDL_GetPerformanceFrequency()); }
 static double processCpuSeconds() {
#if defined(__linux__) && !defined(__SWITCH__)
  FILE* f = std::fopen("/proc/self/stat", "r");
  if (!f) return -1;
  char buf[1024];
  size_t n = std::fread(buf, 1, sizeof buf - 1, f);
  std::fclose(f);
  buf[n] = 0;
  // Fields after the command name (which may contain spaces): utime is field 14, stime 15.
  const char* p = std::strrchr(buf, ')');
  if (!p) return -1;
  unsigned long long ut = 0, st = 0;
  if (std::sscanf(p + 2, "%*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %llu %llu", &ut, &st) != 2) return -1;
  return double(ut + st) / double(sysconf(_SC_CLK_TCK));
#elif defined(_WIN32)
  FILETIME created, exited, kernel, user;
  if (!GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user)) return -1;
  auto ticks = [](const FILETIME& f) { return double((unsigned long long)f.dwHighDateTime << 32 | f.dwLowDateTime); };
  return (ticks(kernel) + ticks(user)) / 1e7; // 100 ns units
#else
  return -1;
#endif
 }
 static double residentMb() {
#if defined(__linux__) && !defined(__SWITCH__)
  FILE* f = std::fopen("/proc/self/statm", "r");
  if (!f) return -1;
  unsigned long long size = 0, rss = 0;
  int ok = std::fscanf(f, "%llu %llu", &size, &rss);
  std::fclose(f);
  return ok == 2 ? double(rss) * double(sysconf(_SC_PAGESIZE)) / (1024.0 * 1024.0) : -1;
#elif defined(_WIN32)
  PROCESS_MEMORY_COUNTERS counters{};
  if (!GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof counters)) return -1;
  return double(counters.WorkingSetSize) / (1024.0 * 1024.0);
#else
  return -1;
#endif
 }

 void ranFrame(double ms) { ++emulated; runMs += ms; }
 // Once per presented frame.
 void presented(double coreFps) {
  double t = now();
  if (windowStart == 0) { windowStart = t; cpuStart = processCpuSeconds(); return; }
  ++shown;
  double span = t - windowStart;
  if (span < 1) return;
  double cpuNow = processCpuSeconds();
  shownFps = shown / span;
  speed = coreFps > 0 ? emulated / span / coreFps * 100 : 0;
  frameMs = emulated ? runMs / emulated : 0;
  cpu = cpuNow >= 0 && cpuStart >= 0 ? (cpuNow - cpuStart) / span * 100 : -1;
  ramMb = residentMb();
  windowStart = t; cpuStart = cpuNow; shown = emulated = 0; runMs = 0; ready = true;
 }

 // Draws the box at (16, 16), 330 wide; returns its height. pacing may be null (not shown).
 int draw(ui::Painter& p, SDL_Renderer* renderer, const char* pacing) {
  SDL_RendererInfo info{};
  SDL_GetRendererInfo(renderer, &info);
  char lines[5][96];
  int count = 0;
  if (!ready) std::snprintf(lines[count++], sizeof lines[0], "Measuring...");
  else {
   std::snprintf(lines[count++], sizeof lines[0], "%.1f fps shown   %.0f%% speed", shownFps, speed);
   std::snprintf(lines[count++], sizeof lines[0], "Emulation %.2f ms per frame", frameMs);
   if (cpu >= 0) std::snprintf(lines[count++], sizeof lines[0], "CPU %.0f%% of one core", cpu);
   if (ramMb >= 0) std::snprintf(lines[count++], sizeof lines[0], "Memory %.0f MB", ramMb);
   if (pacing) std::snprintf(lines[count++], sizeof lines[0], "%s, %s pacing", info.name ? info.name : "renderer", pacing);
  }
  const auto& t = p.theme;
  SDL_Color back = t.surf;
  back.a = 225;
  int height = 26 + 26 + (count - 1) * 22 - 8; // 132 with all five lines
 p.round(16, 16, 330, height, 14, back);
  int y = 26;
  for (int i = 0; i < count; ++i) { p.text(lines[i], 30, y, i ? 14 : 16, i ? t.muted : t.text, i ? ui::Medium : ui::Bold, 300); y += i ? 22 : 26; }
 return height;
 }
};
