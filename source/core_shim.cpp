// SPDX-License-Identifier: MIT - AI1 Emu contributors, 2026.
// A runner whose core is a prebuilt, unmodified libretro library (Azahar's official libretro
// build for 3DS), opened at run time. Every libretro entry point the runner calls is passed on.
//  Android: its internal name (azahar_libretro.so) is not one Android installs from an APK, so it
//           ships as lib<AI1_SHIM_CORE>.so and is opened by its full path in the app's library folder.
//  Windows: azahar_libretro.dll beside the runner (cores\azahar.exe).
#if (defined(__ANDROID__) || defined(_WIN32)) && defined(AI1_SHIM_AZAHAR)
#include <libretro.h>
#include <cstdio>
#include <cstdlib>
#include <string>
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace {
void* core() {
 static void* handle = [] () -> void* {
  std::wstring path(32768, L'\0');
  DWORD n = GetModuleFileNameW(nullptr, path.data(), DWORD(path.size()));
  if (!n || n >= path.size()) return nullptr;
  path.resize(n);
  path.resize(path.find_last_of(L"\\/") + 1);
  path += L"azahar_libretro.dll";
  HMODULE h = LoadLibraryExW(path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
  if (!h) std::fprintf(stderr, "Could not open azahar_libretro.dll (error %lu)\n", GetLastError());
  return reinterpret_cast<void*>(h);
 }();
 return handle;
}
template <typename F> F entry(const char* name) {
 void* h = core();
 void* f = h ? reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(h), name)) : nullptr;
 if (!f) { std::fprintf(stderr, "Core entry point missing: %s\n", name); std::abort(); }
 return reinterpret_cast<F>(f);
}
} // namespace
#else
#define AI1_SHIM_CORE "core_azahar"
#include <dlfcn.h>
#include <android/log.h>

namespace {
void* core() {
 static void* handle = [] () -> void* {
  Dl_info self{};
  if (!dladdr(reinterpret_cast<void*>(&core), &self) || !self.dli_fname) return nullptr;
  std::string dir = self.dli_fname;
  dir.resize(dir.find_last_of('/') + 1);
  std::string path = dir + "lib" AI1_SHIM_CORE ".so";
  void* h = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
  if (!h) __android_log_print(ANDROID_LOG_ERROR, "AI1Emu", "Could not open %s: %s", path.c_str(), dlerror());
  return h;
 }();
 return handle;
}
template <typename F> F entry(const char* name) {
 void* h = core();
 void* f = h ? dlsym(h, name) : nullptr;
 if (!f) { __android_log_print(ANDROID_LOG_ERROR, "AI1Emu", "Core entry point missing: %s", name); std::abort(); }
 return reinterpret_cast<F>(f);
}
} // namespace
#endif

#define FORWARD(ret, name, params, args) \
 RETRO_API ret name params { static auto f = entry<ret (*) params>(#name); return f args; }

extern "C" {
FORWARD(void, retro_set_environment, (retro_environment_t a), (a))
FORWARD(void, retro_set_video_refresh, (retro_video_refresh_t a), (a))
FORWARD(void, retro_set_audio_sample, (retro_audio_sample_t a), (a))
FORWARD(void, retro_set_audio_sample_batch, (retro_audio_sample_batch_t a), (a))
FORWARD(void, retro_set_input_poll, (retro_input_poll_t a), (a))
FORWARD(void, retro_set_input_state, (retro_input_state_t a), (a))
FORWARD(void, retro_init, (void), ())
FORWARD(void, retro_deinit, (void), ())
FORWARD(unsigned, retro_api_version, (void), ())
FORWARD(void, retro_get_system_info, (retro_system_info* a), (a))
FORWARD(void, retro_get_system_av_info, (retro_system_av_info* a), (a))
FORWARD(void, retro_set_controller_port_device, (unsigned a, unsigned b), (a, b))
FORWARD(void, retro_reset, (void), ())
FORWARD(void, retro_run, (void), ())
FORWARD(size_t, retro_serialize_size, (void), ())
FORWARD(bool, retro_serialize, (void* a, size_t b), (a, b))
FORWARD(bool, retro_unserialize, (const void* a, size_t b), (a, b))
FORWARD(void, retro_cheat_reset, (void), ())
FORWARD(void, retro_cheat_set, (unsigned a, bool b, const char* c), (a, b, c))
FORWARD(bool, retro_load_game, (const retro_game_info* a), (a))
FORWARD(void, retro_unload_game, (void), ())
FORWARD(unsigned, retro_get_region, (void), ())
FORWARD(void*, retro_get_memory_data, (unsigned a), (a))
FORWARD(size_t, retro_get_memory_size, (unsigned a), (a))
}
// True when the core library is present and opens (checked before the game starts).
bool ai1_shim_core_ready() { return core() != nullptr; }
#endif
