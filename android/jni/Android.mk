# AI1 Emu for Android: native libraries, built by scripts/build-android.sh with ndk-build.
#   libSDL2.so            SDL2 (from SDL_PATH)
#   libmain.so            the library (source/windows_preview.cpp and the shared UI)
#   librunner_<core>.so   one game runner per emulator core (source/core_runner.cpp), as on
#                         PC: cores with different licenses are never linked together
#   libcore_<core>.so     the emulator cores, built beforehand from vendor/ (CORES_DIR)
LOCAL_PATH := $(call my-dir)
AI1_JNI := $(LOCAL_PATH)
SRC := ../../source

include $(SDL_PATH)/Android.mk

AI1_FLAGS := -std=c++17 -fexceptions -frtti -O2 -DRETROVERSE_WINDOWS_PREVIEW -DAI1EMU_DESKTOP_NETWORK -Wno-unused-parameter

# Code shared by the library and the runners
include $(CLEAR_VARS)
LOCAL_PATH := $(AI1_JNI)
LOCAL_MODULE := ai1shared
LOCAL_SRC_FILES := $(SRC)/ui_kit.cpp $(SRC)/ui_sound.cpp $(SRC)/app_data.cpp $(SRC)/game_session.cpp $(SRC)/game_shortcut.cpp $(SRC)/achievements.cpp $(SRC)/autotune.cpp $(SRC)/hw_info.cpp $(SRC)/online_cheats.cpp \
  $(SRC)/game_database.cpp $(SRC)/platform_library.cpp $(SRC)/https_get.cpp
LOCAL_C_INCLUDES := $(AI1_JNI)/$(SRC) $(SDL_PATH)/include
LOCAL_CPPFLAGS := $(AI1_FLAGS)
include $(BUILD_STATIC_LIBRARY)

# The library
include $(CLEAR_VARS)
LOCAL_PATH := $(AI1_JNI)
LOCAL_MODULE := main
LOCAL_SRC_FILES := $(SRC)/windows_preview.cpp $(SRC)/library_ui.cpp $(SRC)/cover_fetch.cpp $(SRC)/network.cpp $(SRC)/lan_share.cpp
LOCAL_C_INCLUDES := $(AI1_JNI)/$(SRC) $(SDL_PATH)/include
LOCAL_CPPFLAGS := $(AI1_FLAGS)
LOCAL_STATIC_LIBRARIES := ai1shared
LOCAL_SHARED_LIBRARIES := SDL2
LOCAL_LDLIBS := -lz -llog -landroid
include $(BUILD_SHARED_LIBRARY)

# One runner per core. $(1): runner name; $(2): core file in CORES_DIR/<abi>/ (.so or .a)
define ai1_runner
ifneq ($(1),azahar)
include $$(CLEAR_VARS)
LOCAL_PATH := $$(AI1_JNI)
LOCAL_MODULE := core_$(1)
LOCAL_SRC_FILES := $$(CORES_DIR)/$$(TARGET_ARCH_ABI)/$(2)
ifeq ($$(suffix $(2)),.a)
include $$(PREBUILT_STATIC_LIBRARY)
else
include $$(PREBUILT_SHARED_LIBRARY)
endif
endif

include $$(CLEAR_VARS)
LOCAL_PATH := $$(AI1_JNI)
LOCAL_MODULE := runner_$(1)
AI1_RUNNER_FLAGS :=
ifeq ($(1),mupen64plus_next)
# N64 has its own runner, drawing with the core on OpenGL ES 3 (n64_runner.cpp, as on PC)
LOCAL_SRC_FILES := $$(SRC)/n64_runner.cpp $$(SRC)/n64_video.cpp
AI1_RUNNER_GL := -lGLESv3 -lEGL -ldl
else ifeq ($(1),ppsspp)
# PSP: the N64 runner built with AI1_PSP (PSP buttons and options), as on PC
LOCAL_SRC_FILES := $$(SRC)/n64_runner.cpp $$(SRC)/n64_video.cpp
AI1_RUNNER_GL := -lGLESv3 -lEGL -ldl
AI1_RUNNER_FLAGS := -DAI1_PSP
else ifeq ($(1),azahar)
# 3DS: the same runner with AI1_3DS. Azahar's official Android core is used unmodified: its
# own library name is not one an APK installs, so build-android.sh packs it as
# libcore_azahar.so and core_shim.cpp opens it by path (no link-time dependency).
LOCAL_SRC_FILES := $$(SRC)/n64_runner.cpp $$(SRC)/n64_video.cpp $$(SRC)/core_shim.cpp
AI1_RUNNER_GL := -lGLESv3 -lEGL -ldl
AI1_RUNNER_FLAGS := -DAI1_3DS -DAI1_SHIM_AZAHAR
else
LOCAL_SRC_FILES := $$(SRC)/core_runner.cpp
AI1_RUNNER_GL :=
endif
LOCAL_C_INCLUDES := $$(AI1_JNI)/$$(SRC) $$(SDL_PATH)/include $$(AI1_JNI)/../../vendor/mgba/src/platform/libretro
LOCAL_CPPFLAGS := $$(AI1_FLAGS) $$(AI1_RUNNER_FLAGS)
LOCAL_STATIC_LIBRARIES := ai1shared
ifeq ($(1),azahar)
LOCAL_SHARED_LIBRARIES := SDL2
else ifeq ($$(suffix $(2)),.a)
LOCAL_WHOLE_STATIC_LIBRARIES := core_$(1)
LOCAL_SHARED_LIBRARIES := SDL2
else
LOCAL_SHARED_LIBRARIES := SDL2 core_$(1)
endif
LOCAL_LDLIBS := -lz -llog -landroid $$(AI1_RUNNER_GL)
include $$(BUILD_SHARED_LIBRARY)
endef

# AI1_CORES: "name:file" pairs, for example "mgba:libmgba_libretro.a fceumm:libcore_fceumm.so"
# Azahar (3DS) exists for arm64-v8a only.
$(foreach c,$(AI1_CORES),$(if $(and $(filter azahar:%,$(c)),$(filter-out arm64-v8a,$(TARGET_ARCH_ABI))),,$(eval $(call ai1_runner,$(word 1,$(subst :, ,$(c))),$(word 2,$(subst :, ,$(c)))))))
