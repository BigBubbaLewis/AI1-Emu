#!/usr/bin/env bash
# Builds the AI1 Emu Android preview APK on Windows (Git Bash), without Gradle:
#   bash scripts/build-android.sh
# Needs: Android SDK (build-tools 36.0.0, platform android-34) from Android Studio, its
# bundled Java (jbr), NDK r27c and SDK CMake 3.22.1 unpacked in the work folder, and the
# SDL2 2.28.5 source (unpacked there from build/v03-dependency-sources/ on first run).
# Work folder (large: cores and objects): AI1EMU_ANDROID_WORK, default E:/AI1Emu-android.
# Output: build/android/AI1-Emu-v<version>-Android-preview.apk
# Options: ABIS="arm64-v8a x86_64"  CORES="mgba fceumm ..."  FORCE_CORES=1
# PSP (PPSSPP): its source with Android FFmpeg, prepared by scripts/fetch-ppsspp.sh and copied
# without .git to PPSSPP_ANDROID_SRC (default <work>/ppsspp-src). Without it PSP is skipped.
set -euo pipefail
cd "$(dirname "$0")/.."
repo="$PWD"
version="$(sed -n 's/.*AI1EMU_VERSION "\(.*\)".*/\1/p' source/app_version.h)"
work="${AI1EMU_ANDROID_WORK:-/e/AI1Emu-android}"
ndk="${ANDROID_NDK:-$work/android-ndk-r27c}"
sdk="${ANDROID_SDK:-$(cygpath -u "$LOCALAPPDATA")/Android/Sdk}"
jdk="$(cygpath -u "${JAVA_HOME:-C:/Program Files/Android/Android Studio/jbr}")"
export JAVA_HOME="$(cygpath -w "$jdk")" PATH="$jdk/bin:$PATH" # d8.bat and apksigner.bat look for Java here
bt="$sdk/build-tools/36.0.0"
androidJar="$sdk/platforms/android-34/android.jar"
cmake="$work/cmake/bin/cmake.exe"
sdl="$work/SDL2-2.28.5"
abis="${ABIS:-arm64-v8a x86_64}"
cores="${CORES:-mgba fceumm snes9x genesis_plus_gx pcsx_rearmed melonds mupen64plus_next ppsspp azahar}"
# 3DS (Azahar, GPL-3.0): its official, unmodified Android libretro core (arm64-v8a only) and its
# source, from https://github.com/azahar-emu/azahar/releases (AZAHAR_DIR, default <work>/azahar-dl).
# Without the core zip 3DS stays a hand-off to the Azahar app.
azv=2127.1.1
azdir="${AZAHAR_DIR:-$work/azahar-dl}"
jobs="${JOBS:-$(nproc)}"
out="$repo/build/android"
b="$work/build"
mkdir -p "$out" "$b" "$work/cores"
win() { cygpath -m "$1"; }
# Short commands: object lists go in response files (Windows limits a command line to 32K).
ndkbuild() { "$ndk/ndk-build.cmd" APP_SHORT_COMMANDS=true "$@"; }

for need in "$ndk/ndk-build.cmd" "$bt/aapt2.exe" "$androidJar" "$jdk/bin/javac.exe" "$cmake"; do
  [ -e "$need" ] || { echo "Missing: $need"; exit 1; }
done
if [ ! -f "$sdl/Android.mk" ]; then
  echo "Unpacking SDL2"
  tar -xzf build/v03-dependency-sources/SDL2-2.28.5.tar.gz -C "$work"
fi
# NDK r27 removed ALooper_pollAll; SDL 2.30 switched to ALooper_pollOnce, as here.
sed -i 's/ALooper_pollAll(/ALooper_pollOnce(/' "$sdl/src/sensor/android/SDL_androidsensor.c"

# --- Emulator cores ---------------------------------------------------------------
# Each core's own Android build (jni/Android.mk) makes "libretro.so"; it is renamed
# libcore_<name>.so, with a matching soname so its runner finds it. mGBA (GBA, GB, GBC)
# builds with CMake as a static library linked into its runner, as on PC; Mupen64Plus-Next
# (N64) with its own Makefile (scripts/android-n64-core.sh), linked into the N64 runner.
core_file() { case "$1" in mgba) echo libmgba_libretro.a ;; mupen64plus_next) echo libmupen64plus_next.a ;; *) echo "libcore_$1.so" ;; esac; }
core_jni() {
  case "$1" in
    fceumm) echo vendor/fceumm/jni ;;
    snes9x) echo vendor/snes9x/libretro/jni ;;
    genesis_plus_gx) echo vendor/genesis-plus-gx/libretro/jni ;;
    pcsx_rearmed) echo vendor/pcsx_rearmed/jni ;;
    melonds) echo vendor/melonds-libretro/jni ;;
  esac
}
core_args() { case "$1" in pcsx_rearmed) echo "HAVE_PHYSICAL_CDROM=0" ;; melonds) echo "HAVE_OPENGL=0 HAVE_THREADS=1 HAVE_WIFI=0" ;; esac; }
for abi in $abis; do
  mkdir -p "$work/cores/$abi"
  for core in $cores; do
    if [ "$core" = ppsspp ] && [ ! -f "${PPSSPP_ANDROID_SRC:-$work/ppsspp-src}/libretro/jni/Android.mk" ]; then
      echo "PPSSPP source missing: PSP is left out (see the PPSSPP_ANDROID_SRC note above)"; continue
    fi
    file="$work/cores/$abi/$(core_file "$core")"
    if [ "$core" = azahar ]; then
      [ "$abi" = arm64-v8a ] || continue
      zip="$azdir/azahar-libretro-android-arm64-v8a-$azv.zip"
      [ -f "$zip" ] || { echo "Azahar Android core missing ($zip): 3DS stays a hand-off to the Azahar app"; continue; }
      rm -rf "$work/cores/$abi/azahar-unpack" && mkdir -p "$work/cores/$abi/azahar-unpack"
      (cd "$work/cores/$abi/azahar-unpack" && "$cmake" -E tar xf "$(win "$zip")")
      cp "$work/cores/$abi/azahar-unpack/azahar_libretro.so" "$file" # unmodified; opened by path (core_shim.cpp)
      continue
    fi
    [ -f "$file" ] && [ -z "${FORCE_CORES:-}" ] && continue
    echo "Building $core ($abi)"
    log="$work/cores/$abi/$core.log"
    if [ "$core" = mgba ]; then
      cb="$work/cores/$abi/mgba-build"
      "$cmake" -S vendor/mgba -B "$cb" -G Ninja -DCMAKE_MAKE_PROGRAM="$(win "$work/cmake/bin/ninja.exe")" \
        -DCMAKE_TOOLCHAIN_FILE="$(win "$ndk/build/cmake/android.toolchain.cmake")" -DANDROID_ABI="$abi" -DANDROID_PLATFORM=android-24 \
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DBUILD_LIBRETRO=ON -DBUILD_QT=OFF -DBUILD_SDL=OFF \
        -DBUILD_SHARED=OFF -DBUILD_STATIC=OFF -DSKIP_LIBRARY=ON -DM_CORE_GBA=ON -DM_CORE_GB=ON \
        -DUSE_FFMPEG=OFF -DUSE_ZLIB=OFF -DUSE_MINIZIP=OFF -DUSE_PNG=OFF -DUSE_LIBZIP=OFF -DUSE_EPOXY=OFF \
        -DUSE_SQLITE3=OFF -DUSE_ELF=OFF -DUSE_LUA=OFF -DUSE_JSON_C=OFF -DUSE_FREETYPE=OFF -DUSE_DEBUGGERS=OFF \
        -DUSE_LZMA=OFF -DUSE_DISCORD_RPC=OFF -DENABLE_SCRIPTING=OFF -DBUILD_LTO=OFF -DBUILD_GL=OFF -DBUILD_GLES2=OFF -DBUILD_GLES3=OFF >"$log" 2>&1
      "$cmake" --build "$cb" --target mgba_libretro -j "$jobs" >>"$log" 2>&1
      cp "$cb/mgba_libretro.a" "$file"
    elif [ "$core" = ppsspp ]; then
      # PPSSPP's own Android build (OpenGL ES 3, prebuilt FFmpeg), as a shared core like the others.
      psrc="${PPSSPP_ANDROID_SRC:-$work/ppsspp-src}"
      # Its makefile writes git-version.cpp with echo, which on Windows keeps the quote marks;
      # written here instead (NO_UPDATE 1 stops the makefile rewriting it).
      rm -rf "$work/cores/$abi/$core-obj" # never reuse objects built with other flags
      printf 'const char *PPSSPP_GIT_VERSION = "v1.20.4";\n#define PPSSPP_GIT_VERSION_NO_UPDATE 1\n' >"$psrc/git-version.cpp"
      # Its Android.mk includes ../../libretro/Makefile.common, so it runs from libretro/jni.
      (cd "$psrc/libretro/jni" && ndkbuild -j"$jobs" NDK_PROJECT_PATH=null APP_BUILD_SCRIPT="$(win "$psrc/libretro/jni/Android.mk")" \
        NDK_APPLICATION_MK="$(win "$psrc/libretro/jni/Application.mk")" APP_ABI="$abi" APP_PLATFORM=android-24 \
        NDK_OUT="$(win "$work/cores/$abi/$core-obj")" NDK_LIBS_OUT="$(win "$work/cores/$abi/$core-lib")" \
        APP_CFLAGS="-DPNG_ARM_NEON_OPT=0" APP_CPPFLAGS="-frtti -fexceptions -DPNG_ARM_NEON_OPT=0" APP_LDFLAGS="-Wl,-soname,libcore_$core.so") >"$log" 2>&1 || { tail -30 "$log"; exit 1; }
      cp "$work/cores/$abi/$core-lib/$abi/libretro.so" "$file" 2>/dev/null || cp "$work/cores/$abi/$core-lib/$abi/"*.so "$file"
    elif [ "$core" = mupen64plus_next ]; then
      bash scripts/android-n64-core.sh "$work" "$ndk" "$abi" "$jobs" "$file" >"$log" 2>&1 || { tail -30 "$log"; exit 1; }
    else
      jni="$(core_jni "$core")"
      [ -n "$jni" ] || { echo "Unknown core: $core"; exit 1; }
      # shellcheck disable=SC2046
      ndkbuild -j"$jobs" NDK_PROJECT_PATH=null APP_BUILD_SCRIPT="$(win "$repo/$jni/Android.mk")" \
        NDK_APPLICATION_MK="$(win "$repo/$jni/Application.mk")" APP_ABI="$abi" APP_PLATFORM=android-24 \
        NDK_OUT="$(win "$work/cores/$abi/$core-obj")" NDK_LIBS_OUT="$(win "$work/cores/$abi/$core-lib")" \
        APP_LDFLAGS="-Wl,-soname,libcore_$core.so" $(core_args "$core") >"$log" 2>&1
      cp "$work/cores/$abi/$core-lib/$abi/libretro.so" "$file"
    fi
  done
done

# --- AI1 Emu native libraries --------------------------------------------------------
pairs=""
for core in $cores; do [ -f "$work/cores/${abis%% *}/$(core_file "$core")" ] && pairs="$pairs $core:$(core_file "$core")"; done
echo "Building AI1 Emu native libraries"
ndkbuild -j"$jobs" NDK_PROJECT_PATH=null APP_BUILD_SCRIPT="$(win "$repo/android/jni/Android.mk")" \
  NDK_APPLICATION_MK="$(win "$repo/android/jni/Application.mk")" APP_ABI="$abis" \
  NDK_OUT="$(win "$b/obj")" NDK_LIBS_OUT="$(win "$b/lib")" SDL_PATH="$(win "$sdl")" \
  CORES_DIR="$(win "$work/cores")" AI1_CORES="${pairs# }" >"$b/ndk-build.log" 2>&1 || { tail -40 "$b/ndk-build.log"; exit 1; }
# The Azahar core is not linked (see core_shim.cpp): it goes beside its runner as is.
if [[ " $pairs " == *" azahar:"* ]] && [ -d "$b/lib/arm64-v8a" ]; then cp "$work/cores/arm64-v8a/libcore_azahar.so" "$b/lib/arm64-v8a/"; fi

# --- Java ------------------------------------------------------------------------------
echo "Compiling Java"
rm -rf "$b/classes" "$b/dex" && mkdir -p "$b/classes" "$b/dex"
find android/java "$sdl/android-project/app/src/main/java" -name '*.java' >"$b/java-files.txt"
"$jdk/bin/javac.exe" --release 11 -Xlint:-options -nowarn -encoding UTF-8 -classpath "$(win "$androidJar")" \
  -d "$(win "$b/classes")" $(while read -r f; do win "$f"; done <"$b/java-files.txt") >"$b/javac.log" 2>&1 || { cat "$b/javac.log"; exit 1; }
(cd "$b/classes" && find . -name '*.class' | sed 's|^\./||' >"$b/class-files.txt")
(cd "$b/classes" && "$bt/d8.bat" --release --min-api 24 --lib "$(win "$androidJar")" --output "$(win "$b/dex")" $(cat "$b/class-files.txt"))

# --- Package -----------------------------------------------------------------------------
echo "Packaging"
code="$(git rev-list --count HEAD 2>/dev/null || date +%s)"
rm -rf "$b/apk" "$b/assets" && mkdir -p "$b/apk/lib" "$b/apk/assets/romfs"
# Assets go in with jar, not aapt2 -A: the Windows aapt2 writes their paths with backslashes.
cp romfs/* "$b/apk/assets/romfs/"
# Licenses of AI1 Emu, SDL2, the fonts, the databases and every emulator core in the APK.
lic="$b/apk/assets/licenses"; mkdir -p "$lic"
cp licenses/AI1-MIT.txt licenses/SDL2-LICENSE.txt licenses/zlib-LICENSE.txt licenses/*OFL*.txt licenses/DejaVu-LICENSE.txt \
   licenses/DATABASE-ATTRIBUTION.txt licenses/libretro-database-LICENSE.txt "$lic/"
cp vendor/mgba/LICENSE "$lic/mGBA-MPL-2.0.txt"
cp vendor/fceumm/Copying "$lic/FCEUmm-GPL-2.0.txt"
cp vendor/snes9x/LICENSE "$lic/Snes9x-LICENSE.txt"
cp vendor/genesis-plus-gx/LICENSE.txt "$lic/Genesis-Plus-GX-LICENSE.txt"
cp vendor/pcsx_rearmed/COPYING "$lic/PCSX-ReARMed-GPL-2.0.txt"
cp vendor/melonds-libretro/LICENSE "$lic/melonDS-GPL-3.0.txt"
cp vendor/mupen64plus-next/LICENSE "$lic/Mupen64Plus-Next-GPL-2.0.txt"
# PSP: PPSSPP reads its own files (PSP fonts, compatibility list) from <system>/PPSSPP.
psrc="${PPSSPP_ANDROID_SRC:-$work/ppsspp-src}"
if [[ " $pairs " == *" ppsspp:"* ]] && [ -d "$psrc/assets" ]; then
  mkdir -p "$b/apk/assets/ppsspp/PPSSPP" && cp -r "$psrc/assets/." "$b/apk/assets/ppsspp/PPSSPP/"
  cp "$psrc/LICENSE.TXT" "$lic/PPSSPP-GPL-2.0.txt"
  cp "$psrc/ffmpeg/COPYING.LGPLv2.1" "$lic/FFmpeg-LGPL-2.1.txt"
fi
if [[ " $pairs " == *" azahar:"* ]]; then
  azsrc="${AZAHAR_SRC_DIR:-$work/azahar-src/azahar-unified-source-$azv}"
  [ -f "$azsrc/LICENSE.txt" ] || { echo "Azahar source missing ($azsrc): its license must ship with the core"; exit 1; }
  cp "$azsrc/LICENSE.txt" "$lic/Azahar-GPL-3.0.txt"
  cat >"$lic/Azahar-SOURCE.txt" <<NOTE
Azahar $azv (3DS emulator), its official Android libretro core, unmodified, from
https://github.com/azahar-emu/azahar/releases/tag/$azv (azahar-libretro-android-arm64-v8a-$azv.zip).
Its complete corresponding source is azahar-unified-source-$azv.tar.xz, published with
this AI1 Emu release and at that address. The licenses of the libraries it bundles are
in that archive (externals/ and dist/).
NOTE
fi
"$bt/aapt2.exe" compile --dir "$(win "$repo/android/res")" -o "$(win "$b/res.zip")"
"$bt/aapt2.exe" link -o "$(win "$b/base.apk")" -I "$(win "$androidJar")" --manifest "$(win "$repo/android/AndroidManifest.xml")" \
  --min-sdk-version 24 --target-sdk-version 34 --version-code "$code" --version-name "$version-android-preview" \
  "$(win "$b/res.zip")"
cp "$b/dex/classes.dex" "$b/apk/"
for abi in $abis; do mkdir -p "$b/apk/lib/$abi"; cp "$b/lib/$abi/"*.so "$b/apk/lib/$abi/"; done
(cd "$b/apk" && "$jdk/bin/jar.exe" -u -M -f "$(win "$b/base.apk")" classes.dex lib assets)
"$bt/zipalign.exe" -f -p 4 "$(win "$b/base.apk")" "$(win "$b/aligned.apk")"

# Test signing key, made once in the work folder (never committed). A release key belongs to
# the project owner: set AI1EMU_KEYSTORE / AI1EMU_KEYSTORE_PASS to use it instead.
ks="${AI1EMU_KEYSTORE:-$work/keys/ai1emu-test.jks}"
if [ -z "${AI1EMU_KEYSTORE:-}" ] && [ ! -f "$ks" ]; then
  mkdir -p "$work/keys"
  head -c 24 /dev/urandom | base64 | tr -dc 'A-Za-z0-9' >"$work/keys/password.txt"
  "$jdk/bin/keytool.exe" -genkeypair -keystore "$(win "$ks")" -storepass "$(cat "$work/keys/password.txt")" -alias ai1emu \
    -keyalg RSA -keysize 3072 -validity 10000 -dname "CN=AI1 Emu test build" >/dev/null 2>&1
fi
pass="${AI1EMU_KEYSTORE_PASS:-$(cat "$work/keys/password.txt")}"
apk="$out/AI1-Emu-v$version-Android-preview.apk"
"$bt/apksigner.bat" sign --ks "$(win "$ks")" --ks-pass "pass:$pass" --out "$(win "$apk")" "$(win "$b/aligned.apk")"
"$bt/apksigner.bat" verify "$(win "$apk")"
ls -l "$apk"
sha256sum "$apk"
