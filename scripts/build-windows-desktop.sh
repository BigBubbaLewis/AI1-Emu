#!/usr/bin/env bash
# Builds the Windows preview that plays games: the AI1 Emu library plus one runner
# program per emulator core (as on Switch and Linux, cores with different licenses
# are never linked together). Cross-compiled with MinGW-w64 on Linux or WSL, fully
# static (no DLLs to ship).
#
# Ubuntu / WSL:
#   sudo apt install build-essential cmake rsync mingw-w64 python3
# (licence notices for the static MinGW-w64 and GCC runtimes are copied from /usr/share/doc)
# SDL2 2.28.5 and zlib 1.3.1 are built from build/v03-dependency-sources/.
#
# Output: build/windows-desktop/AI1-Emu-v<version>-Windows-Preview-x64.zip
# Usage: bash scripts/build-windows-desktop.sh   (FORCE_CORES=1 rebuilds the cores)
set -euo pipefail
cd "$(dirname "$0")/.."
version="$(sed -n 's/.*AI1EMU_VERSION "\(.*\)".*/\1/p' source/app_version.h)"
out="$PWD/build/windows-desktop"
work="${AI1EMU_WINDOWS_WORK:-$HOME/.cache/ai1emu-windows-build}"   # off the Windows drive (faster under WSL)
deps="$PWD/build/v03-dependency-sources"
host=x86_64-w64-mingw32
CC="$host-gcc-posix"; CXX="$host-g++-posix"; AR="$host-ar"; WINDRES="$host-windres"
command -v "$CXX" >/dev/null || { CC="$host-gcc"; CXX="$host-g++"; }
jobs="$(nproc)"
bin="$work/bin"
mkdir -p "$out" "$work/obj" "$work/cores" "$bin/cores"

# --- zlib -------------------------------------------------------------------------
if [ ! -f "$work/zlib/lib/libz.a" ]; then
  echo "Building zlib"
  rm -rf "$work/zlib-1.3.1" && tar -xzf "$deps/zlib-1.3.1.tar.gz" -C "$work"
  make -C "$work/zlib-1.3.1" -f win32/Makefile.gcc PREFIX="$host-" -j"$jobs" libz.a >"$work/zlib-make.log"
  mkdir -p "$work/zlib/lib" "$work/zlib/include"
  cp "$work/zlib-1.3.1/libz.a" "$work/zlib/lib/"; cp "$work/zlib-1.3.1/"{zlib.h,zconf.h} "$work/zlib/include/"
fi

# --- SDL2 -------------------------------------------------------------------------
if [ ! -f "$work/sdl2/lib/libSDL2.a" ]; then
  echo "Building SDL2"
  rm -rf "$work/SDL2-2.28.5" && tar -xzf "$deps/SDL2-2.28.5.tar.gz" -C "$work"
  (cd "$work/SDL2-2.28.5" && ./configure --host="$host" CC="$CC" CXX="$CXX" --prefix="$work/sdl2" \
     --disable-shared --enable-static >"$work/sdl-configure.log" \
   && make -j"$jobs" >"$work/sdl-make.log" && make install >/dev/null)
fi
sdl_cflags="-I$work/sdl2/include/SDL2 -I$work/zlib/include"
sdl_libs="$(sh "$work/sdl2/bin/sdl2-config" --static-libs)"

# --- Emulator cores (static archives) ---------------------------------------------
cores="$work/cores"
copy_core() { rsync -a --delete --exclude='*.o' --exclude='*.a' --exclude='*.d' --exclude='*.so' --exclude='*.dll' --exclude='.git' "vendor/$1/" "$cores/$1-src/"; }
archive() { # archive <tree> <out.a> [object names to leave out]
  local tree=$1 lib=$2; shift 2
  local skip=(); for name in "$@"; do skip+=(! -name "$name"); done
  rm -f "$lib"; find "$tree" -name '*.o' "${skip[@]}" -print0 | xargs -0 "$AR" rcs "$lib"
}
need() { [ "${FORCE_CORES:-0}" = 1 ] || [ ! -f "$1" ]; }
coremake() { make CC="$CC" CXX="$CXX" AR="$AR" platform=win -j"$jobs" "$@"; }

if need "$cores/mgba.a"; then
  echo "Building mGBA"; copy_core mgba
  # The libretro core has no directory support; mGBA's build still globs every Windows file,
  # and its directory code does not compile without it. Built from a copy without that file.
  rm -f "$cores/mgba-src/src/platform/windows/vfs-w32.c"
  cmake -S "$cores/mgba-src" -B "$cores/mgba-build" -G 'Unix Makefiles' -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_SYSTEM_NAME=Windows -DCMAKE_SYSTEM_PROCESSOR=x86_64 -DCMAKE_C_COMPILER="$CC" -DCMAKE_CXX_COMPILER="$CXX" \
    -DCMAKE_RC_COMPILER="$WINDRES" -DCMAKE_FIND_ROOT_PATH="/usr/$host" \
    -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DBUILD_LIBRETRO=ON -DBUILD_QT=OFF -DBUILD_SDL=OFF \
    -DBUILD_SHARED=OFF -DBUILD_STATIC=OFF -DM_CORE_GBA=ON -DM_CORE_GB=ON \
    -DUSE_FFMPEG=OFF -DUSE_ZLIB=OFF -DUSE_MINIZIP=OFF -DUSE_PNG=OFF -DUSE_LIBZIP=OFF \
    -DUSE_SQLITE3=OFF -DUSE_ELF=OFF -DUSE_LUA=OFF -DUSE_JSON_C=OFF -DUSE_FREETYPE=OFF \
    -DUSE_LZMA=OFF -DUSE_DISCORD_RPC=OFF -DENABLE_SCRIPTING=OFF -DBUILD_LTO=OFF -DUSE_EPOXY=OFF -DSKIP_LIBRARY=ON >"$cores/mgba-cmake.log"
  cmake --build "$cores/mgba-build" --target mgba_libretro -j"$jobs" >"$cores/mgba-make.log"
  cp "$cores/mgba-build/mgba_libretro.a" "$cores/mgba.a"
fi
if need "$cores/fceumm.a"; then
  echo "Building FCEUmm"; copy_core fceumm
  coremake -C "$cores/fceumm-src" -f Makefile.libretro STATIC_LINKING=1 >"$cores/fceumm-make.log"
  archive "$cores/fceumm-src" "$cores/fceumm.a"
fi
if need "$cores/snes9x.a"; then
  echo "Building Snes9x"; copy_core snes9x
  coremake -C "$cores/snes9x-src/libretro" STATIC_LINKING=1 >"$cores/snes9x-make.log"
  archive "$cores/snes9x-src" "$cores/snes9x.a"
fi
if need "$cores/genesis-plus-gx.a"; then
  echo "Building Genesis Plus GX"; copy_core genesis-plus-gx
  coremake -C "$cores/genesis-plus-gx-src" -f Makefile.libretro STATIC_LINKING=1 >"$cores/genesis-make.log"
  # Its embedded zlib is left out so one zlib is linked, as on Switch and Linux.
  archive "$cores/genesis-plus-gx-src" "$cores/genesis-plus-gx.a" adler32.o crc32.o inflate.o inftrees.o zutil.o
fi
if need "$cores/pcsx-rearmed.a"; then
  echo "Building PCSX ReARMed"; copy_core pcsx_rearmed; rm -rf "$cores/pcsx_rearmed-src/obj" # every object here is archived
  coremake -C "$cores/pcsx_rearmed-src" -f Makefile.libretro STATIC_LINKING=1 HAVE_PHYSICAL_CDROM=0 >"$cores/pcsx-make.log"
  archive "$cores/pcsx_rearmed-src/obj" "$cores/pcsx-rearmed.a" # its static build keeps the .so name on Linux
fi
# melonDS (GPL-3.0, its own program): software rendering in the shared runner (no OpenGL), render thread on, no Wi-Fi.
if need "$cores/melonds.a"; then
  echo "Building melonDS"; copy_core melonds-libretro
  coremake -C "$cores/melonds-libretro-src" STATIC_LINKING=1 HAVE_OPENGL=0 HAVE_THREADS=1 HAVE_WIFI=0 JIT_ARCH= >"$cores/melonds-make.log"
  archive "$cores/melonds-libretro-src" "$cores/melonds.a"
fi
# Mupen64Plus-Next (GPL-2.0, its own program): GLideN64 on OpenGL, HLE RSP, x86-64 recompiler (needs nasm).
if need "$cores/mupen64plus-next.a"; then
  echo "Building Mupen64Plus-Next"; copy_core mupen64plus-next
  coremake -C "$cores/mupen64plus-next-src" MSYSTEM=MINGW64 STATIC_LINKING=1 WITH_DYNAREC=x86_64 HAVE_PARALLEL_RSP=0 HAVE_PARALLEL_RDP=0 HAVE_THR_AL=0 LLE=0 >"$cores/n64-make.log"
  archive "$cores/mupen64plus-next-src" "$cores/mupen64plus-next.a"
fi

# PPSSPP (GPL-2.0-or-later, its own program): PSP. Built from the pinned source that
# scripts/fetch-ppsspp.sh prepares (PPSSPP_SRC, default ~/src/ppsspp), hard-linked into
# the work tree so its objects stay apart from other platforms' builds.
ppsspp_src="${PPSSPP_SRC:-$HOME/src/ppsspp}"
if need "$cores/ppsspp.a"; then
  echo "Building PPSSPP"
  [ -f "$ppsspp_src/libretro/Makefile" ] || { echo "PPSSPP source missing: run scripts/fetch-ppsspp.sh"; exit 1; }
  [ -d "$cores/ppsspp-src" ] || cp -al "$ppsspp_src" "$cores/ppsspp-src"
  # Its sources name Windows headers with capitals (Windows.h); MinGW on Linux has them in lower case.
  winc="$cores/ppsspp-winc"; mkdir -p "$winc"
  for h in Windows.h WindowsX.h ShlObj.h WS2tcpip.h Winsock2.h D3Dcompiler.h D3Dcommon.h; do
    ln -sf "/usr/share/mingw-w64/include/${h,,}" "$winc/$h"
  done
  # Winsock TCP options that older MinGW headers lack (values from the Windows SDK ws2ipdef.h).
  printf '#ifdef _WIN32\n#ifndef TCP_KEEPALIVE\n#define TCP_KEEPALIVE 3\n#endif\n#ifndef TCP_MAXSEG\n#define TCP_MAXSEG 4\n#endif\n#ifndef TCP_KEEPCNT\n#define TCP_KEEPCNT 16\n#endif\n#ifndef TCP_KEEPINTVL\n#define TCP_KEEPINTVL 17\n#endif\n#endif\n' >"$winc/ai1-mingw-compat.h"
  make -C "$cores/ppsspp-src/libretro" CC="$CC -I$winc -DZSTD_DISABLE_ASM" CXX="$CXX -I$winc -DZSTD_DISABLE_ASM -include $winc/ai1-mingw-compat.h" AR="$AR" platform=win STATIC_LINKING=1 -j"$jobs" >"$cores/ppsspp-make.log"
  archive "$cores/ppsspp-src" "$cores/ppsspp.a" minixmlvalid.o # a UPnP test program with its own main()
fi

# --- Windows resources: UTF-8 file names (manifest) ---------------------------------
# activeCodePage UTF-8 (Windows 10 1903 and later) lets the app's narrow-string file
# code open games named with accents or other non-ASCII characters.
cat >"$work/obj/app.manifest" <<'EOF'
<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<assembly xmlns="urn:schemas-microsoft-com:asm.v1" manifestVersion="1.0">
  <application xmlns="urn:schemas-microsoft-com:asm.v3">
    <windowsSettings>
      <activeCodePage xmlns="http://schemas.microsoft.com/SMI/2019/WindowsSettings">UTF-8</activeCodePage>
    </windowsSettings>
  </application>
  <compatibility xmlns="urn:schemas-microsoft-com:compatibility.v1">
    <application><supportedOS Id="{8e0f7a12-bfb3-4fe8-b9a5-48fd50a15a9a}"/></application>
  </compatibility>
</assembly>
EOF
# The AI1 Emu logo (resources/ai1emu.ico, made from romfs/app-icon.png) for Explorer, the taskbar and shortcuts.
cp resources/ai1emu.ico "$work/obj/"
printf '1 24 "app.manifest"\n1 ICON "ai1emu.ico"\n' >"$work/obj/app.rc"
(cd "$work/obj" && "$WINDRES" app.rc -O coff -o app-res.o)

# --- Frontend objects -----------------------------------------------------------------
cxx() { "$CXX" -std=c++17 -O2 -DRETROVERSE_WINDOWS_PREVIEW -DAI1EMU_DESKTOP_NETWORK -DAI1EMU_WINDOWS_GAMES $sdl_cflags -Ivendor/mgba/src/platform/libretro "$@"; }
front=(windows_preview library_ui ui_sound ui_kit app_data game_session game_shortcut achievements autotune hw_info online_cheats game_database platform_library core_runner n64_runner n64_video cover_fetch network https_get lan_share desktop_update)
pids=()
for s in "${front[@]}"; do
  if [ ! -f "$work/obj/$s.o" ] || [ "source/$s.cpp" -nt "$work/obj/$s.o" ] || [ -n "$(find source -name '*.h' -newer "$work/obj/$s.o" -print -quit)" ]; then
    cxx -c "source/$s.cpp" -o "$work/obj/$s.o" & pids+=($!)
  fi
done
# The PSP runner is the N64 runner built with AI1_PSP.
if [ ! -f "$work/obj/psp_runner.o" ] || [ "source/n64_runner.cpp" -nt "$work/obj/psp_runner.o" ] || [ -n "$(find source -name '*.h' -newer "$work/obj/psp_runner.o" -print -quit)" ]; then
  cxx -DAI1_PSP -c source/n64_runner.cpp -o "$work/obj/psp_runner.o" & pids+=($!)
fi
# The 3DS runner is the N64 runner built with AI1_3DS. Azahar's official libretro core
# (azahar_libretro.dll, unmodified, not linked) is opened beside it at run time (core_shim.cpp).
stale() { [ ! -f "$1" ] || [ "$2" -nt "$1" ] || [ -n "$(find source -name '*.h' -newer "$1" -print -quit)" ]; }
if stale "$work/obj/3ds_runner.o" source/n64_runner.cpp; then cxx -DAI1_3DS -DAI1_SHIM_AZAHAR -c source/n64_runner.cpp -o "$work/obj/3ds_runner.o" & pids+=($!); fi
if stale "$work/obj/3ds_video.o" source/n64_video.cpp; then cxx -DAI1_3DS -c source/n64_video.cpp -o "$work/obj/3ds_video.o" & pids+=($!); fi
if stale "$work/obj/3ds_shim.o" source/core_shim.cpp; then cxx -DAI1_SHIM_AZAHAR -c source/core_shim.cpp -o "$work/obj/3ds_shim.o" & pids+=($!); fi
for p in "${pids[@]}"; do wait "$p"; done
shared=("$work/obj/ui_kit.o" "$work/obj/ui_sound.o" "$work/obj/game_shortcut.o" "$work/obj/achievements.o" "$work/obj/app_data.o" "$work/obj/game_session.o" "$work/obj/autotune.o" "$work/obj/hw_info.o" "$work/obj/online_cheats.o" "$work/obj/game_database.o" "$work/obj/platform_library.o" "$work/obj/https_get.o")
link() { "$CXX" -static -s "$@" -L"$work/zlib/lib" $sdl_libs -lz -lwinhttp -lshlwapi -lws2_32 -lole32 -luuid -lshell32 -mwindows; }

link "$work/obj/windows_preview.o" "$work/obj/library_ui.o" "$work/obj/cover_fetch.o" "$work/obj/network.o" "$work/obj/lan_share.o" "$work/obj/desktop_update.o" "${shared[@]}" "$work/obj/app-res.o" -lwinhttp -o "$bin/AI1Emu.exe"
for core in mgba fceumm snes9x genesis-plus-gx pcsx-rearmed melonds; do
  link "$work/obj/core_runner.o" "${shared[@]}" "$cores/$core.a" "$work/obj/app-res.o" -lpsapi -o "$bin/cores/$core.exe"
done
link "$work/obj/n64_runner.o" "$work/obj/n64_video.o" "${shared[@]}" "$cores/mupen64plus-next.a" "$work/obj/app-res.o" -lopengl32 -lpsapi -o "$bin/cores/mupen64plus-next.exe"
ff="$ppsspp_src/ffmpeg/Windows/x86_64/lib"
link "$work/obj/psp_runner.o" "$work/obj/n64_video.o" "${shared[@]}" "$cores/ppsspp.a" "$work/obj/app-res.o" -L"$ff" -lavformat -lavcodec -lswresample -lswscale -lavutil \
  -lopengl32 -lpsapi -lwinmm -liphlpapi -lbcrypt -lole32 -luuid -lshell32 -ldxguid -o "$bin/cores/ppsspp.exe"
link "$work/obj/3ds_runner.o" "$work/obj/3ds_video.o" "$work/obj/3ds_shim.o" "${shared[@]}" "$work/obj/app-res.o" -lopengl32 -lpsapi -o "$bin/cores/azahar.exe"

# --- Package --------------------------------------------------------------------------
pkg="AI1-Emu-v$version-Windows-Preview-x64"
stage="$work/stage/$pkg"; rm -rf "$work/stage"; mkdir -p "$stage/licenses" "$stage/cores" "$stage/data/roms"
cp "$bin/AI1Emu.exe" "$stage/"
cp "$bin"/cores/*.exe "$stage/cores/"
cp -r romfs "$stage/romfs"
for c in gba gb gbc nes snes genesis sms gg segacd ps1 nds 3ds n64 psp gc wii ps2 wiiu; do mkdir -p "$stage/data/roms/$c"; done
# PPSSPP reads its own files (PSP fonts, compatibility list) from ppsspp/PPSSPP beside the app.
mkdir -p "$stage/ppsspp"; cp -r "$ppsspp_src/assets" "$stage/ppsspp/PPSSPP"
cp licenses/AI1-MIT.txt licenses/SDL2-LICENSE.txt licenses/zlib-LICENSE.txt licenses/*OFL*.txt licenses/DejaVu-LICENSE.txt \
   licenses/DATABASE-ATTRIBUTION.txt licenses/libretro-database-LICENSE.txt "$stage/licenses/"
cp vendor/mgba/LICENSE "$stage/licenses/mGBA-MPL-2.0.txt"
cp vendor/fceumm/Copying "$stage/licenses/FCEUmm-GPL-2.0.txt"
cp vendor/snes9x/LICENSE "$stage/licenses/Snes9x-LICENSE.txt"
cp vendor/genesis-plus-gx/LICENSE.txt "$stage/licenses/Genesis-Plus-GX-LICENSE.txt"
cp vendor/pcsx_rearmed/COPYING "$stage/licenses/PCSX-ReARMed-GPL-2.0.txt"
cp vendor/melonds-libretro/LICENSE "$stage/licenses/melonDS-GPL-3.0.txt"
cp vendor/mupen64plus-next/LICENSE "$stage/licenses/Mupen64Plus-Next-GPL-2.0.txt"
cp "$ppsspp_src/LICENSE.TXT" "$stage/licenses/PPSSPP-GPL-2.0.txt"
cp "$ppsspp_src/ffmpeg/COPYING.LGPLv2.1" "$stage/licenses/FFmpeg-LGPL-2.1.txt"
# 3DS: Azahar (GPL-3.0) is a separate app, bundled unmodified from its official release
# (github.com/azahar-emu/azahar). Put the release files in build/azahar/ (see docs/DESKTOP-3DS.md).
azv=2127.1.1; az=build/azahar; azsrc="$az/azahar-unified-source-$azv.tar.xz"
azahar_notes() {
  tar -xJf "$azsrc" -O "azahar-unified-source-$azv/LICENSE.txt" >"$stage/licenses/Azahar-GPL-3.0.txt"
  cat >"$stage/licenses/Azahar-SOURCE.txt" <<NOTE
Azahar $azv (3DS emulator), unmodified, from https://github.com/azahar-emu/azahar/releases/tag/$azv
Its complete corresponding source is azahar-unified-source-$azv.tar.xz, published with
this AI1 Emu release and at that address. The licenses of the libraries it bundles are
in that archive (externals/ and dist/).
NOTE
}
if [ -f "$az/azahar-windows-msvc-$azv.zip" ] && [ -f "$azsrc" ]; then
  # The zip names its files with backslashes, so unpack it by hand.
  python3 - "$az/azahar-windows-msvc-$azv.zip" "$stage/azahar" <<'PY'
import os, sys, zipfile
with zipfile.ZipFile(sys.argv[1]) as z:
    for e in z.infolist():
        parts = e.filename.replace('\\', '/').split('/')[1:]
        if not parts or not parts[-1] or '..' in parts: continue
        out = os.path.join(sys.argv[2], *parts)
        os.makedirs(os.path.dirname(out), exist_ok=True)
        with z.open(e) as src, open(out, 'wb') as dst: dst.write(src.read())
PY
  mkdir -p "$stage/azahar/user" # portable mode: 3DS settings and saves stay in this folder
  azahar_notes
else echo "warning: Azahar is not in build/azahar; this package cannot open 3DS games"; fi
# 3DS inside AI1 Emu: Azahar's official Windows libretro core, unmodified, beside the 3DS runner
# (cores\azahar.exe). Without it 3DS games open in the Azahar app above.
azcore="$az/azahar-libretro-windows-x86_64-$azv.zip"
if [ -f "$azcore" ] && [ -f "$azsrc" ]; then
  python3 -c 'import sys, zipfile; z = zipfile.ZipFile(sys.argv[1]); open(sys.argv[2] + "/azahar_libretro.dll", "wb").write(z.read("azahar_libretro.dll"))' "$azcore" "$stage/cores"
  [ -f "$stage/licenses/Azahar-GPL-3.0.txt" ] || azahar_notes
  cat >>"$stage/licenses/Azahar-SOURCE.txt" <<NOTE

cores\azahar_libretro.dll is Azahar $azv's official Windows libretro core
(azahar-libretro-windows-x86_64-$azv.zip from the same release), unmodified. AI1 Emu's 3DS
runner (cores\azahar.exe) opens it; the same source archive is its corresponding source.
NOTE
else rm -f "$stage/cores/azahar.exe"; echo "warning: Azahar's libretro core is not in build/azahar; 3DS games open in the Azahar app"; fi

# GameCube / Wii: Dolphin (GPL-2.0-or-later), PS2: PCSX2 (GPL-3.0-or-later) and Wii U: Cemu
# (MPL-2.0) are separate apps, bundled unmodified from their official releases.
# Put the downloads in AI1EMU_APPS (default build/apps): dolphin-$dolv/, pcsx2-$pcsx2v/ and
# cemu-$cemuv/ (with Cemu's LICENSE.txt from its tag, which the release zip leaves out)
# (file names below; checksums in docs/DESKTOP-3DS.md).
apps="${AI1EMU_APPS:-build/apps}"; dolv=2609b; pcsx2v=v2.8.2; cemuv=2.6
app_note() { # app_note <name> <version> <license> <source url> [where its license text is]
  cat >"$stage/licenses/$1-SOURCE.txt" <<NOTE
$1 $2, unmodified, from its official release. License: $3 (${5:-its own license files are in
its folder}). Its complete corresponding source is the $2 tag at $4
NOTE
}
dol="$apps/dolphin-$dolv/dolphin-$dolv-x64.7z"
if [ -f "$dol" ]; then
  rm -rf "$work/unpack"; 7z x -y -bd -o"$work/unpack" "$dol" >/dev/null
  mv "$work/unpack/Dolphin-x64" "$stage/dolphin"; rm -rf "$work/unpack"
  [ -f "$stage/dolphin/Dolphin.exe" ] || { echo "Dolphin unpack failed"; exit 1; }
  app_note Dolphin "$dolv" GPL-2.0-or-later "https://github.com/dolphin-emu/dolphin/tree/$dolv"
else echo "warning: Dolphin is not in $apps; this package cannot open GameCube or Wii games"; fi
ps2="$apps/pcsx2-$pcsx2v/pcsx2-$pcsx2v-windows-x64-Qt.7z"
if [ -f "$ps2" ]; then
  7z x -y -bd -o"$stage/pcsx2" "$ps2" >/dev/null
  [ -f "$stage/pcsx2/pcsx2-qt.exe" ] || { echo "PCSX2 unpack failed"; exit 1; }
  printf %s "..\\data\\pcsx2" >"$stage/pcsx2/portable.txt" # its BIOS, settings and memory cards go in data\pcsx2
  app_note PCSX2 "$pcsx2v" GPL-3.0-or-later "https://github.com/PCSX2/pcsx2/tree/$pcsx2v"
else echo "warning: PCSX2 is not in $apps; this package cannot open PS2 games"; fi
cemu="$apps/cemu-$cemuv/cemu-$cemuv-windows-x64.zip"
if [ -f "$cemu" ] && [ -f "$apps/cemu-$cemuv/LICENSE.txt" ]; then
  rm -rf "$work/unpack"; 7z x -y -bd -o"$work/unpack" "$cemu" >/dev/null
  mv "$work/unpack/Cemu_$cemuv" "$stage/cemu"; rm -rf "$work/unpack"
  [ -f "$stage/cemu/Cemu.exe" ] || { echo "Cemu unpack failed"; exit 1; }
  # Portable mode: its settings, keys.txt and graphic packs stay in cemu\portable (AI1 Emu
  # puts Wii U saves in data\cemu\mlc01 with -m).
  mkdir -p "$stage/cemu/portable"
  cp "$apps/cemu-$cemuv/LICENSE.txt" "$stage/licenses/Cemu-MPL-2.0.txt"
  app_note Cemu "v$cemuv" MPL-2.0 "https://github.com/cemu-project/Cemu/tree/v$cemuv" "licenses/Cemu-MPL-2.0.txt"
else echo "warning: Cemu is not in $apps; this package cannot open Wii U games"; fi
# Statically linked MinGW-w64 runtime (C runtime, winpthreads) and GCC runtime notices.
cp /usr/share/doc/mingw-w64-x86-64-dev/copyright "$stage/licenses/MinGW-w64-runtime-COPYRIGHT.txt"
for d in gcc-mingw-w64-x86-64-posix-runtime gcc-mingw-w64-base; do
  [ -f "/usr/share/doc/$d/copyright" ] && { cp "/usr/share/doc/$d/copyright" "$stage/licenses/GCC-runtime-COPYRIGHT.txt"; break; }
done
sed 's/$/\r/' >"$stage/README.txt" <<EOF
AI1 Emu $version - Windows preview (64-bit)

Plays Game Boy Advance, Game Boy, Game Boy Color, NES, SNES, Genesis / Mega Drive,
Master System, Game Gear, Sega CD, PlayStation, DS, N64, 3DS and PSP (experimental) games
with the AI1 Emu interface and in-game menu (save states, rewind, fast forward, cheats).
In a game, Esc or a controller's Home button opens the menu.
3DS games (decrypted .3ds, .cci, .cxi) play inside AI1 Emu with Azahar's libretro core
(cores\\azahar_libretro.dll); the first time, saves from the Azahar app in the azahar
folder are copied to data\\saves\\3ds\\Azahar (the azahar\\user folder is left as it was).
Other consoles open in separate emulators included in their own folders; close one to
come back to the library:
  3DS          Azahar  (azahar folder; only if cores\\azahar_libretro.dll is missing)
  GameCube/Wii Dolphin (dolphin folder; settings and saves go in data\\dolphin)
  PS2          PCSX2   (pcsx2 folder; needs a BIOS dumped from your own PS2, which its
               setup asks for the first time; BIOS, settings and memory cards go in data\\pcsx2)
  Wii U        Cemu    (cemu folder; .wua, .wud, .wux or extracted games; saves go in
               data\\cemu\\mlc01, settings and keys.txt in cemu\\portable: keep that folder
               when updating; encrypted .wud / .wux need keys from your own console)
Settings > Updates checks for, downloads and installs newer versions; your data folder
(games, saves, settings) stays, and replaced files are kept in update-previous.
This is a preview: expect rough edges.

Run:    AI1Emu.exe   (F11 toggles fullscreen; AI1Emu.exe --fullscreen starts fullscreen)
Games:  data\\roms\\<console>\\   (gba gb gbc nes snes genesis sms gg segacd ps1 nds 3ds n64
        psp gc wii ps2 wiiu), or drag a folder of
        games onto the library window. Use your own legally obtained game files; none
        are included.
Saves:  data\\saves   - everything stays in this folder, so it can live on a USB drive.
Keys:   arrows move, Enter = A, Esc = B, X, Y, Q/E = L/R, 1/2 = ZL/ZR, = and - = Plus/Minus.
        In a game, Tab opens the menu, F3 shows the performance overlay. F5 rescans the
        library. Game controllers also work.
Needs:  64-bit Windows 10 (version 1903 or later) or Windows 11.

Each emulator is a separate program in cores\\ under its own license (see licenses\\):
mGBA (MPL-2.0), FCEUmm, PCSX ReARMed, Mupen64Plus-Next and PPSSPP (GPL-2.0), melonDS
(GPL-3.0), Snes9x and Genesis Plus GX (non-commercial terms); Azahar and PCSX2 are
GPL-3.0, Dolphin GPL-2.0-or-later, Cemu MPL-2.0. Sega CD needs your own BIOS in data\\system\\segacd\\; PlayStation
runs without one, and your own (scph5501.bin) in data\\system\\ps1\\ improves compatibility.
Source: https://github.com/BigBubbaLewis/AI1-Emu-Linux (including vendor\\ for the
emulator sources). AI1 Emu is an independent homebrew project, unaffiliated with
Nintendo, Sega or the game publishers.
EOF
rm -f "$work/$pkg.zip"
(cd "$work/stage" && python3 - "$pkg" <<'EOF'
import os, sys, zipfile
pkg = sys.argv[1]
with zipfile.ZipFile(pkg + ".zip", "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
    for folder, dirs, files in os.walk(pkg):
        dirs.sort()
        if not files and not dirs:
            z.write(folder, folder + "/")
        for name in sorted(files):
            z.write(os.path.join(folder, name))
EOF
)
cp "$work/stage/$pkg.zip" "$out/"
echo "Built $out/$pkg.zip"
