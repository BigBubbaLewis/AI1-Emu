#!/usr/bin/env bash
# Fetches the pinned PPSSPP source (PSP emulator, GPL-2.0-or-later) for the desktop builds,
# with only the submodules the libretro core needs, and builds its FFmpeg for MinGW.
#
#   bash scripts/fetch-ppsspp.sh [dir]      (default: ~/src/ppsspp; builds use PPSSPP_SRC)
#
# Run it on Linux or WSL (git, mingw-w64 and make installed). About 1.5 GB.
set -euo pipefail
tag=v1.20.4
commit=fa50bb1976065c4f8b1b47af227d367fe9771555
ffmpeg_commit=1e3b4965632f60b1d85360261d1b9dd45444bc71
dir="${1:-$HOME/src/ppsspp}"

if [ ! -d "$dir/.git" ]; then
  git clone -q --depth 1 --branch "$tag" https://github.com/hrydgard/ppsspp.git "$dir"
fi
cd "$dir"
[ "$(git rev-parse HEAD)" = "$commit" ] || { echo "PPSSPP checkout is not $tag ($commit)"; exit 1; }
for m in libretro/libretro-common ext/armips ext/glslang ext/SPIRV-Cross ext/rapidjson ext/miniupnp ext/zstd \
         ext/cpu_features ext/rcheevos ext/naett ext/libchdr ext/lua ext/freetype ext/nanosvg ext/aemu_postoffice ext/OpenXR-SDK; do
  git submodule update --init --depth 1 -q -- "$m"
done
# Android only: libadrenotools (and its linkernsbypass), used by PPSSPP's Android build.
git submodule update --init --recursive --depth 1 -q -- ext/libadrenotools

# FFmpeg (game videos): PPSSPP's own FFmpeg tree, without the prebuilt libraries for
# other platforms. Its Linux x86-64 and Android arm64 / x86-64 libraries are used as they
# are; Windows ones are built here with MinGW, using the decoders PPSSPP's own build
# scripts enable. An older checkout without the Android ones gets them added.
sparse='/*\n!/android/armv7/\n!/android/x86/\n!/ios/\n!/macosx/\n!/Windows/aarch64/\n!/Windows/x86/\n!/Windows/ARM/\n!/Windows/ARM64/\n!/WindowsUWP/\n!/linux/arm*/\n!/linux/aarch64/\n!/linux/mips*/\n!/linux/riscv*/\n!/linux/loongarch*/\n!/linux/x86/\n!/tvos/\n!/wiiu/\n'
if [ -e ffmpeg/.git ] && [ ! -d ffmpeg/android/arm64 ]; then
  (cd ffmpeg && printf "$sparse" >"$(git rev-parse --git-dir)/info/sparse-checkout" && git sparse-checkout reapply)
fi
if [ ! -d ffmpeg/.git ] && [ ! -f ffmpeg/.git ]; then
  rm -rf ffmpeg
  git clone -q --filter=blob:none --no-checkout https://github.com/hrydgard/ppsspp-ffmpeg.git ffmpeg
  (cd ffmpeg && git sparse-checkout init --no-cone \
    && printf "$sparse" >.git/info/sparse-checkout \
    && git checkout -q "$ffmpeg_commit")
fi
if [ ! -f ffmpeg/Windows/x86_64/lib/libavcodec.a ]; then
  (cd ffmpeg && rm -f config.h && ./configure --prefix="$PWD/Windows/x86_64" --target-os=mingw32 --cross-prefix=x86_64-w64-mingw32- --arch=x86_64 \
    --disable-shared --enable-static --extra-cflags="-D__STDC_CONSTANT_MACROS -O3" --disable-yasm --disable-everything \
    --disable-iconv --disable-zlib --disable-bzlib --disable-lzma --disable-w32threads --disable-pthreads --disable-os2threads \
    --disable-avdevice --disable-filters --disable-programs --disable-network --disable-avfilter --disable-postproc --disable-encoders --disable-doc \
    --disable-ffplay --disable-ffprobe --disable-ffserver --disable-ffmpeg \
    --enable-decoder=h264 --enable-decoder=mpeg4 --enable-decoder=h263 --enable-decoder=h263p --enable-decoder=mpeg2video --enable-decoder=mjpeg --enable-decoder=mjpegb \
    --enable-decoder=aac --enable-decoder=aac_latm --enable-decoder=atrac3 --enable-decoder=atrac3p --enable-decoder=mp3 --enable-decoder=pcm_s16le --enable-decoder=pcm_s8 \
    --enable-encoder=ffv1 --enable-encoder=huffyuv --enable-encoder=mpeg4 --enable-encoder=pcm_s16le --enable-muxer=avi \
    --enable-demuxer=h264 --enable-demuxer=h263 --enable-demuxer=m4v --enable-demuxer=mpegps --enable-demuxer=mpegvideo --enable-demuxer=avi --enable-demuxer=mp3 --enable-demuxer=aac --enable-demuxer=pmp --enable-demuxer=oma --enable-demuxer=pcm_s16le --enable-demuxer=pcm_s8 --enable-demuxer=wav \
    --enable-parser=h264 --enable-parser=mpeg4video --enable-parser=mpegvideo --enable-parser=aac --enable-parser=aac_latm --enable-parser=mpegaudio \
    --enable-protocol=file >/dev/null && make -j"$(nproc)" >/dev/null && make install >/dev/null && { make distclean >/dev/null || true; })
fi
echo "PPSSPP $tag ready in $dir"
