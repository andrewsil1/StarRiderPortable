#!/usr/bin/env bash
set -euo pipefail

if (( $# < 2 )); then
    echo "Usage: $0 {windows-x64|linux-x64|pi4-arm64} /absolute/path/to/new-build-dir [toolchain flags]" >&2
    exit 2
fi
target=$1
work=$2
shift 2
case "$work" in /*) ;; *) echo "Use an absolute build directory" >&2; exit 2;; esac
case "$target" in
    windows-x64)
        decoders=h264,aac
        version=8.1.3
        digest=7138d28c96d9d3e3af4ee3d8cad72741f8ffb40da90c1112235dea3ecd3178a3
        platform=(--arch=x86_64 --target-os=mingw32 --disable-pthreads --enable-w32threads --extra-ldflags=-static-libgcc)
        ;;
    linux-x64)
        decoders=h264,aac,hevc
        version=6.1.1
        digest=8684f4b00f94b85461884c3719382f1261f0d9eb3d59640a1f4ac0873616f968
        platform=(--arch=x86_64 --target-os=linux --disable-postproc)
        ;;
    pi4-arm64)
        # In 7.1.1 HEVC supplies a film-grain helper shared with H.264.
        decoders=h264,aac,hevc
        version=7.1.1
        digest=733984395e0dbbe5c046abda2dc49a5544e7e0e1e2366bba849222ae9e3a03b1
        # Match the Batocera runtime's unversioned FFmpeg symbols.
        platform=(--arch=aarch64 --target-os=linux --cpu=cortex-a72 --disable-symver --disable-postproc)
        ;;
    *) echo "Unknown target: $target" >&2; exit 2 ;;
esac

mkdir -p "$(dirname "$work")"
mkdir "$work"
cd "$work"
archive=ffmpeg-$version.tar.xz
curl --proto '=https' --fail --location --retry 3 --silent --show-error \
    --output "$archive" "https://ffmpeg.org/releases/$archive"
printf '%s  %s\n' "$digest" "$archive" | sha256sum -c -
tar -xf "$archive"
mkdir build
cd build
flags=(--disable-autodetect --disable-libzvbi --disable-gpl --disable-nonfree
       --disable-programs --disable-doc --disable-static --enable-shared
       --disable-everything --disable-avdevice --disable-avfilter
       --enable-demuxer=mov --enable-decoder="$decoders"
       --enable-parser=h264,aac --enable-protocol=file)
"../ffmpeg-$version/configure" --prefix="$PWD/../sdk" "${platform[@]}" "$@" "${flags[@]}"
grep -qx '#define CONFIG_LIBZVBI 0' config.h
grep -qx '#define CONFIG_GPL 0' config.h
grep -qx '#define CONFIG_NONFREE 0' config.h
if [[ $target == windows-x64 ]]; then
    grep -qx '#define CONFIG_H264_DECODER 1' config_components.h
    grep -qx '#define CONFIG_AAC_DECODER 1' config_components.h
    grep -qx '#define CONFIG_HEVC_DECODER 0' config_components.h
fi
make -j"${BUILD_JOBS:-4}"
make install
