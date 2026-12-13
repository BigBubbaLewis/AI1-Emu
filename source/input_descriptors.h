// SPDX-License-Identifier: MIT - AI1 Emu contributors, 2026.
// The console's own button names, as the emulator reports them
// (RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS): first controller, joypad only, libretro
// button id -> name, e.g. "C" and "Mode" on Genesis or "Cross" on PlayStation.
// Shown on the in-game Controls page, so every console lists its own buttons.
#pragma once
#include <libretro.h>
#include <algorithm>
#include <string>
#include <utility>
#include <vector>

inline std::vector<std::pair<unsigned, std::string>>& gameButtonNames() {
 static std::vector<std::pair<unsigned, std::string>> names;
 return names;
}

inline void readInputDescriptors(const void* data) {
 auto& names = gameButtonNames();
 names.clear();
 for (auto* d = static_cast<const retro_input_descriptor*>(data); d && d->description; ++d) {
  if (d->port != 0 || d->device != RETRO_DEVICE_JOYPAD || d->index != 0) continue;
  bool known = std::any_of(names.begin(), names.end(), [&](const std::pair<unsigned, std::string>& n) { return n.first == d->id; });
  if (!known && *d->description) names.push_back({d->id, d->description});
 }
}
