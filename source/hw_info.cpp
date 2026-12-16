// SPDX-License-Identifier: MIT - AI1 Emu contributors, 2026.
#include "hw_info.h"
#include <SDL.h>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <sstream>
#ifdef __SWITCH__
#include <switch.h>
#elif defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#elif defined(__linux__)
#include <sys/utsname.h>
#include <unistd.h>
#ifdef __ANDROID__
#include <sys/system_properties.h>
#endif
#endif

namespace hwparse {
std::string tidy(const std::string& s) {
 std::string out;
 bool space = false;
 for (char c : s) {
  if (c == '\t' || c == '\r' || c == '\n') c = ' ';
  if (c == ' ') { space = !out.empty(); continue; }
  if (space) out += ' ';
  space = false;
  out += c;
 }
 return out;
}
long long meminfoKb(const std::string& text, const char* field) {
 std::istringstream in(text);
 std::string line, name = std::string(field) + ":";
 while (std::getline(in, line)) {
  if (line.compare(0, name.size(), name) != 0) continue;
  long long kb = -1;
  if (std::sscanf(line.c_str() + name.size(), "%lld", &kb) == 1) return kb;
  return -1;
 }
 return -1;
}
static std::string fieldValue(const std::string& text, const char* field) {
 std::istringstream in(text);
 std::string line;
 while (std::getline(in, line)) {
  auto colon = line.find(':');
  if (colon == std::string::npos) continue;
  if (tidy(line.substr(0, colon)) != field) continue;
  std::string v = tidy(line.substr(colon + 1));
  if (!v.empty()) return v;
 }
 return "";
}
std::string cpuinfoModel(const std::string& text) {
 for (const char* f : {"model name", "Hardware", "Processor", "cpu model"}) {
  std::string v = fieldValue(text, f);
  // Old ARM kernels say "Processor : AArch64 Processor rev 4 (aarch64)": not a name worth showing alone, but better than nothing.
  if (!v.empty()) return v;
 }
 return "";
}
std::string osReleaseName(const std::string& text) {
 std::istringstream in(text);
 std::string line;
 while (std::getline(in, line)) {
  if (line.compare(0, 12, "PRETTY_NAME=") != 0) continue;
  std::string v = line.substr(12);
  if (v.size() >= 2 && (v.front() == '"' || v.front() == '\'')) v = v.substr(1, v.size() - 2);
  return v;
 }
 return "";
}
} // namespace hwparse

namespace {
std::string readText(const char* path) {
 std::ifstream f(path, std::ios::binary);
 return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}
std::string orUnknown(const std::string& s) { return s.empty() ? "unknown" : s; }
#ifdef __ANDROID__
std::string prop(const char* name) {
 char value[PROP_VALUE_MAX] = {0};
 return __system_property_get(name, value) > 0 ? hwparse::tidy(value) : std::string();
}
#endif

#if !defined(__SWITCH__)
#ifdef _WIN32
#define AI1_GLAPI __stdcall
#else
#define AI1_GLAPI
#endif
typedef const unsigned char*(AI1_GLAPI* GetStringFn)(unsigned);
const unsigned glVendor = 0x1F00, glRendererId = 0x1F01, glVersionId = 0x1F02;
// Reads the GPU's name from the OpenGL context that is current, if any.
bool currentGl(std::string& renderer, std::string& version) {
 if (!SDL_GL_GetCurrentContext()) return false;
 auto get = reinterpret_cast<GetStringFn>(SDL_GL_GetProcAddress("glGetString"));
 if (!get) return false;
 const unsigned char* rName = get(glRendererId);
 const unsigned char* vName = get(glVersionId);
 const unsigned char* vendor = get(glVendor);
 if (!rName) return false;
 renderer = hwparse::tidy(reinterpret_cast<const char*>(rName));
 std::string v = vendor ? hwparse::tidy(reinterpret_cast<const char*>(vendor)) : "";
 if (!v.empty() && renderer.find(v) == std::string::npos) renderer = v + " " + renderer;
 version = vName ? hwparse::tidy(reinterpret_cast<const char*>(vName)) : "";
 return true;
}
#endif
#if !defined(__SWITCH__) && !defined(__ANDROID__)
// Windows and Linux: a hidden 16x16 OpenGL window, only to ask the driver for its GPU name.
bool probeGl(std::string& renderer, std::string& version) {
 if (!SDL_WasInit(SDL_INIT_VIDEO)) return false;
 SDL_Window* prevWindow = SDL_GL_GetCurrentWindow();
 SDL_GLContext prevContext = SDL_GL_GetCurrentContext();
 SDL_Window* w = SDL_CreateWindow("AI1 Emu GPU check", 0, 0, 16, 16, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
 bool ok = false;
 if (w) {
  if (SDL_GLContext c = SDL_GL_CreateContext(w)) {
   ok = currentGl(renderer, version);
   SDL_GL_MakeCurrent(nullptr, nullptr);
   SDL_GL_DeleteContext(c);
  }
  SDL_DestroyWindow(w);
 }
 if (prevContext) SDL_GL_MakeCurrent(prevWindow, prevContext);
 return ok;
}
#endif

std::string sdlRenderers() {
 std::string out;
 int n = SDL_GetNumRenderDrivers();
 for (int i = 0; i < n; ++i) {
  SDL_RendererInfo info{};
  if (SDL_GetRenderDriverInfo(i, &info) != 0 || !info.name) continue;
  std::string name = info.name;
  if (name == "software") continue;
  if (name == "direct3d") name = "Direct3D 9";
  else if (name == "direct3d11") name = "Direct3D 11";
  else if (name == "direct3d12") name = "Direct3D 12";
  else if (name == "opengl") name = "OpenGL";
  else if (name == "opengles2") name = "OpenGL ES 2";
  else if (name == "opengles") name = "OpenGL ES 1";
  else if (name == "metal") name = "Metal";
  if (out.find(name) != std::string::npos) continue;
  if (!out.empty()) out += ", ";
  out += name;
 }
 return out;
}
} // namespace

double processMemoryMb() {
#ifdef __SWITCH__
 u64 used = 0;
 if (R_FAILED(svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0))) return -1;
 return double(used) / (1024.0 * 1024.0);
#elif defined(_WIN32)
 // K32GetProcessMemoryInfo lives in kernel32 (Windows 7+), so no psapi import is needed.
 struct Counters { DWORD cb, pageFaults; SIZE_T peakWorkingSet, workingSet, a, b, c, d, pagefile, peakPagefile; } counters{};
 counters.cb = sizeof counters;
 typedef BOOL(WINAPI * Fn)(HANDLE, Counters*, DWORD);
 auto fn = reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleA("kernel32.dll"), "K32GetProcessMemoryInfo")));
 if (!fn || !fn(GetCurrentProcess(), &counters, sizeof counters)) return -1;
 return double(counters.workingSet) / (1024.0 * 1024.0);
#elif defined(__linux__)
 FILE* f = std::fopen("/proc/self/statm", "r");
 if (!f) return -1;
 unsigned long long size = 0, rss = 0;
 int ok = std::fscanf(f, "%llu %llu", &size, &rss);
 std::fclose(f);
 return ok == 2 ? double(rss) * double(sysconf(_SC_PAGESIZE)) / (1024.0 * 1024.0) : -1;
#else
 return -1;
#endif
}

HardwareInfo detectHardware(bool probeGpu, const char* glRenderer, const char* glVersion) {
 HardwareInfo h;
 std::string glName = glRenderer ? hwparse::tidy(glRenderer) : "", glVer = glVersion ? hwparse::tidy(glVersion) : "";
 h.cpuThreads = SDL_GetCPUCount() > 0 ? SDL_GetCPUCount() : -1;
#ifdef __SWITCH__
 // Every Switch has a Tegra X1 family chip; the product model says which one.
 h.arch = "ARM64";
 std::string model = "unknown model";
 bool mariko = false;
 if (R_SUCCEEDED(setsysInitialize())) {
  SetSysProductModel m = SetSysProductModel_Invalid;
  if (R_SUCCEEDED(setsysGetProductModel(&m))) {
   switch (m) {
   case SetSysProductModel_Nx: model = "original (2017)"; break;
   case SetSysProductModel_Copper: model = "Copper"; break;
   case SetSysProductModel_Iowa: model = "2019 revision"; mariko = true; break;
   case SetSysProductModel_Hoag: model = "Lite"; mariko = true; break;
   case SetSysProductModel_Calcio: model = "Calcio"; mariko = true; break;
   case SetSysProductModel_Aula: model = "OLED"; mariko = true; break;
   default: break;
   }
  }
  setsysExit();
 }
 h.deviceClass = model == "unknown model" ? "switch" : mariko ? "switch-mariko" : "switch-erista";
 if (model != "unknown model") {
  h.cpu = std::string(mariko ? "NVIDIA Tegra X1+ (T214)" : "NVIDIA Tegra X1 (T210)") + ", 4x Cortex-A57";
  h.gpu = glName.empty() ? std::string(mariko ? "Tegra X1+" : "Tegra X1") + " Maxwell GPU" : glName;
 } else if (!glName.empty()) h.gpu = glName;
 u32 v = hosversionGet();
 h.os = "Switch " + model + ", system " + std::to_string(HOSVER_MAJOR(v)) + "." + std::to_string(HOSVER_MINOR(v)) + "." + std::to_string(HOSVER_MICRO(v));
 std::string apis = sdlRenderers();
 h.graphicsApis = apis.empty() ? (glVer.empty() ? "unknown" : "OpenGL " + glVer) : apis + (glVer.empty() ? "" : "; this game: OpenGL " + glVer);
 u64 total = 0, used = 0;
 if (R_SUCCEEDED(svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0)) && R_SUCCEEDED(svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0))) {
  h.totalRamMb = (long long)(total / (1024 * 1024));
  h.freeRamMb = (long long)((total - used) / (1024 * 1024));
 }
 h.ramScope = "memory given to AI1 Emu";
 if (appletGetOperationMode() == AppletOperationMode_Handheld) { h.screenW = 1280; h.screenH = 720; h.refreshHz = 60; h.screenNote = "handheld screen"; }
 else {
  h.screenNote = "docked";
  SDL_DisplayMode mode{};
  if (SDL_GetCurrentDisplayMode(0, &mode) == 0 && mode.w > 0) { h.screenW = mode.w; h.screenH = mode.h; h.refreshHz = mode.refresh_rate > 0 ? mode.refresh_rate : -1; }
 }
 if (R_SUCCEEDED(psmInitialize())) {
  u32 percent = 0;
  PsmChargerType charger = PsmChargerType_Unconnected;
  if (R_SUCCEEDED(psmGetBatteryChargePercentage(&percent))) h.batteryPercent = int(percent);
  if (R_SUCCEEDED(psmGetChargerType(&charger))) h.power = charger == PsmChargerType_Unconnected ? "on battery" : percent >= 100 ? "charged" : "charging";
  psmExit();
 }
#else
 // Architecture of the machine (Windows asks for the native one: an x64 build can run on ARM).
#if defined(_WIN32)
 SYSTEM_INFO si{};
 GetNativeSystemInfo(&si);
 switch (si.wProcessorArchitecture) {
 case PROCESSOR_ARCHITECTURE_AMD64: h.arch = "x86-64"; break;
 case 12 /* PROCESSOR_ARCHITECTURE_ARM64 */: h.arch = "ARM64"; break;
 case PROCESSOR_ARCHITECTURE_INTEL: h.arch = "x86"; break;
 default: break;
 }
 h.deviceClass = h.arch == "ARM64" ? "windows-arm64" : h.arch == "x86" ? "windows-x86" : "windows-x86_64";
 { // CPU name from the registry, as Task Manager shows it
  char name[256] = {0};
  DWORD size = sizeof name;
  if (RegGetValueA(HKEY_LOCAL_MACHINE, "HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", "ProcessorNameString", RRF_RT_REG_SZ, nullptr, name, &size) == ERROR_SUCCESS) h.cpu = orUnknown(hwparse::tidy(name));
 }
 { // RtlGetVersion reports the real version (GetVersionEx is capped by the manifest)
  struct Ver { ULONG size, major, minor, build, platform; WCHAR csd[128]; } ver{};
  ver.size = sizeof ver;
  typedef LONG(WINAPI * Fn)(Ver*);
  auto fn = reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleA("ntdll.dll"), "RtlGetVersion")));
  if (fn && fn(&ver) == 0) h.os = std::string(ver.major == 10 && ver.build >= 22000 ? "Windows 11" : ver.major == 10 ? "Windows 10" : "Windows") + " (" + std::to_string(ver.major) + "." + std::to_string(ver.minor) + " build " + std::to_string(ver.build) + ")";
 }
 MEMORYSTATUSEX mem{};
 mem.dwLength = sizeof mem;
 if (GlobalMemoryStatusEx(&mem)) { h.totalRamMb = (long long)(mem.ullTotalPhys / (1024 * 1024)); h.freeRamMb = (long long)(mem.ullAvailPhys / (1024 * 1024)); }
#elif defined(__linux__)
 struct utsname u{};
 std::string machine = uname(&u) == 0 ? u.machine : "";
 h.arch = machine == "x86_64" ? "x86-64" : machine == "aarch64" ? "ARM64" : machine.rfind("arm", 0) == 0 ? "ARM32" : orUnknown(machine);
 std::string archSlug = machine == "x86_64" ? "x86_64" : machine == "aarch64" ? "arm64" : orUnknown(machine);
 std::string cpuinfo = readText("/proc/cpuinfo"), meminfo = readText("/proc/meminfo");
 h.cpu = orUnknown(hwparse::cpuinfoModel(cpuinfo));
 long long total = hwparse::meminfoKb(meminfo, "MemTotal"), avail = hwparse::meminfoKb(meminfo, "MemAvailable");
 if (total > 0) h.totalRamMb = total / 1024;
 if (avail >= 0) h.freeRamMb = avail / 1024;
#ifdef __ANDROID__
 h.deviceClass = "android-" + archSlug;
 std::string soc = hwparse::tidy(prop("ro.soc.manufacturer") + " " + prop("ro.soc.model"));
 if (soc.empty()) soc = prop("ro.board.platform");
 if (!soc.empty() && (h.cpu == "unknown" || h.cpu.find("AArch64") != std::string::npos || h.cpu.find("Processor") != std::string::npos)) h.cpu = soc;
 std::string release = prop("ro.build.version.release"), sdk = prop("ro.build.version.sdk"), device = hwparse::tidy(prop("ro.product.manufacturer") + " " + prop("ro.product.model"));
 if (!release.empty()) h.os = "Android " + release + (sdk.empty() ? "" : " (API " + sdk + ")") + (device.empty() ? "" : ", " + device);
#else
 h.deviceClass = "linux-" + archSlug;
 std::string pretty = hwparse::osReleaseName(readText("/etc/os-release"));
 if (!pretty.empty() || u.release[0]) h.os = hwparse::tidy(pretty + (u.release[0] ? std::string(" (kernel ") + u.release + ")" : ""));
#endif
#endif
 // GPU: the caller's OpenGL context, else the current one, else (desktop, when asked) a hidden probe.
 std::string probeName, probeVersion;
 if (glName.empty() && currentGl(probeName, probeVersion)) { glName = probeName; if (glVer.empty()) glVer = probeVersion; }
#if !defined(__ANDROID__)
 if (glName.empty() && probeGpu && probeGl(probeName, probeVersion)) { glName = probeName; if (glVer.empty()) glVer = probeVersion; }
#else
 (void)probeGpu;
#endif
 if (!glName.empty()) h.gpu = glName;
 std::string apis = sdlRenderers();
 if (!glVer.empty()) apis += std::string(apis.empty() ? "" : "; ") + "OpenGL " + glVer;
 h.graphicsApis = orUnknown(apis);
 if (h.totalRamMb < 0) { int ram = SDL_GetSystemRAM(); if (ram > 0) h.totalRamMb = ram; }
 SDL_DisplayMode mode{};
 if (SDL_WasInit(SDL_INIT_VIDEO) && SDL_GetDesktopDisplayMode(0, &mode) == 0 && mode.w > 0) { h.screenW = mode.w; h.screenH = mode.h; h.refreshHz = mode.refresh_rate > 0 ? mode.refresh_rate : -1; }
 int seconds = -1, percent = -1;
 SDL_PowerState state = SDL_GetPowerInfo(&seconds, &percent);
 h.batteryPercent = percent;
 switch (state) {
 case SDL_POWERSTATE_ON_BATTERY: h.power = "on battery"; break;
 case SDL_POWERSTATE_CHARGING: h.power = "charging"; break;
 case SDL_POWERSTATE_CHARGED: h.power = "charged"; break;
 case SDL_POWERSTATE_NO_BATTERY: h.power = "plugged in, no battery"; break;
 default: h.power = "unknown"; break;
 }
#endif
 return h;
}

std::vector<std::pair<std::string, std::string>> HardwareInfo::lines() const {
 std::vector<std::pair<std::string, std::string>> out;
 out.push_back({"System", os});
 out.push_back({"Processor", cpu + (arch != "unknown" ? " \xC2\xB7 " + arch : "") + (cpuThreads > 0 ? " \xC2\xB7 " + std::to_string(cpuThreads) + " threads" : "")});
 out.push_back({"Graphics", gpu});
 out.push_back({"Graphics APIs", graphicsApis});
 std::string ram = "unknown";
 if (totalRamMb > 0) {
  char b[96];
  if (freeRamMb >= 0) std::snprintf(b, sizeof b, "%.1f GB free of %.1f GB", freeRamMb / 1024.0, totalRamMb / 1024.0);
  else std::snprintf(b, sizeof b, "%.1f GB, free unknown", totalRamMb / 1024.0);
  ram = b;
  if (ramScope != "system") ram += " (" + ramScope + ")";
 }
 out.push_back({"Memory", ram});
 std::string screen = screenW > 0 ? std::to_string(screenW) + "\xC3\x97" + std::to_string(screenH) + (refreshHz > 0 ? " at " + std::to_string(refreshHz) + " Hz" : ", refresh rate unknown") : "unknown";
 if (!screenNote.empty()) screen += " (" + screenNote + ")";
 out.push_back({"Screen", screen});
 std::string battery = batteryPercent >= 0 ? std::to_string(batteryPercent) + "%, " + power : power == "unknown" ? "unknown" : power;
 out.push_back({"Battery", battery});
 return out;
}

std::string HardwareInfo::fingerprint() const {
 // RAM to the nearest half GB, so a little memory reserved by a driver does not count as new hardware.
 long long halfGb = totalRamMb > 0 ? (long long)std::llround(totalRamMb / 512.0) : -1;
 return deviceClass + "|" + cpu + "|" + std::to_string(cpuThreads) + "|" + std::to_string(halfGb) + "|" + gpu;
}

std::string HardwareInfo::summary() const {
 char ram[32] = "RAM unknown";
 if (totalRamMb > 0) std::snprintf(ram, sizeof ram, "%.1f GB RAM", totalRamMb / 1024.0);
 return deviceClass + "; " + cpu + "; " + gpu + "; " + ram + "; " + os;
}
