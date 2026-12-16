// SPDX-License-Identifier: MIT - AI1 Emu contributors, 2026.
// AI1 AutoTune: what this device is, read from the system rather than guessed.
// Every field that the platform does not expose stays "unknown" (or -1 for numbers).
#pragma once
#include <string>
#include <utility>
#include <vector>

struct HardwareInfo {
 std::string deviceClass = "unknown"; // "windows-x86_64", "linux-arm64", "android-arm64", "switch-mariko"...
 std::string os = "unknown";
 std::string cpu = "unknown";
 std::string arch = "unknown";
 int cpuThreads = -1;                  // logical processors
 std::string gpu = "unknown";          // the graphics driver's own name for the GPU
 std::string graphicsApis = "unknown"; // what AI1 Emu can draw with here
 long long totalRamMb = -1, freeRamMb = -1;
 std::string ramScope = "system";      // Switch: the memory pool given to AI1 Emu, not the whole console
 int screenW = -1, screenH = -1, refreshHz = -1;
 std::string screenNote;               // Switch: "handheld" or "docked"
 int batteryPercent = -1;
 std::string power = "unknown";        // "on battery", "charging", "charged", "plugged in, no battery", "unknown"

 // (label, value) pairs for the AutoTune page, with "unknown" where nothing was readable.
 std::vector<std::pair<std::string, std::string>> lines() const;
 // Stable description of the parts that change performance: device class, CPU, threads,
 // RAM (rounded to 0.5 GB) and GPU. A profile measured with another fingerprint is stale.
 std::string fingerprint() const;
 // One line for profile files and logs.
 std::string summary() const;
};

// Reads everything that is cheap to read. glRenderer / glVersion: from a current OpenGL
// context when the caller has one (the N64/PSP runners); otherwise the GPU is probed with a
// hidden window on Windows and Linux only when probeGpu is true (it takes a moment).
HardwareInfo detectHardware(bool probeGpu, const char* glRenderer = nullptr, const char* glVersion = nullptr);
// Memory this process uses right now (resident set / working set / Switch used memory); -1 if unknown.
double processMemoryMb();

namespace hwparse {
// Value in kB of a /proc/meminfo field such as "MemTotal" or "MemAvailable"; -1 when missing.
long long meminfoKb(const std::string& text, const char* field);
// The CPU's name from /proc/cpuinfo ("model name", else "Hardware", else "Processor"); "" when none.
std::string cpuinfoModel(const std::string& text);
// PRETTY_NAME from /etc/os-release; "" when missing.
std::string osReleaseName(const std::string& text);
// Collapses runs of spaces and trims (CPU brand strings are padded).
std::string tidy(const std::string& s);
}
