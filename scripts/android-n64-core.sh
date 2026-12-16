#!/usr/bin/env bash
# Builds Mupen64Plus-Next (GPL-2.0, its own program) for Android as a static library for the N64
# runner: GLideN64 on OpenGL ES 3, HLE RSP, the ARM64 recompiler on arm64-v8a (the x86_64 build,
# for the Android emulator, uses the interpreter: its recompiler needs nasm).
# Called by scripts/build-android.sh:  android-n64-core.sh <work> <ndk> <abi> <jobs> <output.a>
# The source is copied to the work folder first, so no objects are written into vendor/.
set -euo pipefail
work="$1" ndk="$2" abi="$3" jobs="$4" out="$5"
repo="$(cd "$(dirname "$0")/.." && pwd)"
tc="$ndk/toolchains/llvm/prebuilt/windows-x86_64/bin"
src="$work/cores/$abi/mupen64plus_next-src"
case "$abi" in
  arm64-v8a) target=aarch64-linux-android24; dynarec=aarch64 ;;
  x86_64) target=x86_64-linux-android24; dynarec= ;;
  *) echo "Unsupported ABI: $abi"; exit 1 ;;
esac
if [ ! -f "$src/Makefile" ]; then
  mkdir -p "$src"
  (cd "$repo/vendor/mupen64plus-next" && tar --exclude='*.a' --exclude='*.o' --exclude='*.d' -cf - .) | (cd "$src" && tar -xf -)
fi
# llvm-ar is given its member list in a response file: the object list is longer than the
# 32K a Windows command line allows (make and this script, MSYS programs, have no such limit).
mkdir -p "$work/tools"
cat >"$work/tools/ar-rsp.sh" <<EOF
#!/usr/bin/env bash
op="\$1"; lib="\$2"; shift 2
printf '%s\n' "\$@" >"\$lib.rsp"
exec "$tc/llvm-ar.exe" "\$op" "\$lib" "@\$lib.rsp"
EOF
chmod +x "$work/tools/ar-rsp.sh"
make -C "$src" -j"$jobs" platform=android-gles3 STATIC_LINKING=1 PIC=1 LLE=0 \
  HAVE_PARALLEL_RSP=0 HAVE_PARALLEL_RDP=0 HAVE_THR_AL=0 HAVE_NEON=0 WITH_DYNAREC="$dynarec" \
  CC="$tc/clang.exe --target=$target" CXX="$tc/clang++.exe --target=$target" CC_AS="$tc/clang.exe --target=$target" \
  AR="$work/tools/ar-rsp.sh" STRINGS="$tc/llvm-strings.exe" CPUFLAGS="-DANDROID -DEGL_EGLEXT_PROTOTYPES"
# With STATIC_LINKING the Makefile only renames .dylib targets, so on Android the archive keeps
# its .so name; it is a static library (llvm-ar) either way.
lib="$src/mupen64plus_next_gles3_libretro_android.a"
[ -f "$lib" ] || lib="$src/mupen64plus_next_gles3_libretro_android.so"
cp "$lib" "$out"
