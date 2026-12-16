// SPDX-License-Identifier: MIT - AI1 Emu contributors, 2026.
// Android: a runner whose core is a prebuilt, unmodified libretro library (Azahar's official
// Android build for 3DS). Its internal library name (azahar_libretro.so) is not one Android
// installs from an APK, so it ships as lib<AI1_SHIM_CORE>.so and is opened here by its full
// path in the app's library folder. Every libretro entry point the runner calls is passed on.
#if defined(__ANDROID__) && defined(AI1_SHIM_AZAHAR)
#define AI1_SHIM_CORE "core_azahar"
#include <libretro.h>
#include <dlfcn.h>
#include <android/log.h>
#include <cstdlib>
#include <string>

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
