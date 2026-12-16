// SPDX-License-Identifier: MIT - AI1 Emu contributors, 2026.
// AI1 AutoTune helpers for the runners: remembers which core options (and which values) the
// running core declared, so AutoTune only ever tries settings this core really has.
#pragma once
#include <libretro.h>
#include <map>
#include <string>
#include <vector>

namespace autotune {
using Declared = std::map<std::string, std::vector<std::string>>;
inline void declare(Declared& out, const retro_core_option_definition* defs) {
 if (!defs) return;
 for (auto* d = defs; d->key; ++d) {
  auto& values = out[d->key];
  values.clear();
  for (int i = 0; i < RETRO_NUM_CORE_OPTION_VALUES_MAX && d->values[i].value; ++i) values.push_back(d->values[i].value);
 }
}
inline void declare(Declared& out, const retro_core_option_v2_definition* defs) {
 if (!defs) return;
 for (auto* d = defs; d->key; ++d) {
  auto& values = out[d->key];
  values.clear();
  for (int i = 0; i < RETRO_NUM_CORE_OPTION_VALUES_MAX && d->values[i].value; ++i) values.push_back(d->values[i].value);
 }
}
// Old-style variables: "Description; first|second|third".
inline void declare(Declared& out, const retro_variable* vars) {
 for (auto* v = vars; v && v->key; ++v) {
  std::string text = v->value ? v->value : "";
  auto at = text.find(';');
  if (at == std::string::npos) continue;
  text = text.substr(at + 1);
  while (!text.empty() && text.front() == ' ') text.erase(0, 1);
  auto& values = out[v->key];
  values.clear();
  size_t start = 0;
  while (start <= text.size()) {
   size_t bar = text.find('|', start);
   values.push_back(text.substr(start, bar == std::string::npos ? std::string::npos : bar - start));
   if (bar == std::string::npos) break;
   start = bar + 1;
  }
 }
}
} // namespace autotune
