#!/bin/sh
# 用法: ./build.sh [linux|hi3511c]
# linux   本机 Release，默认。产物在 linux/bin。
# hi3511c 使用旁边 sdSecureGateway 的交叉工具链。产物在 hi3511c/bin。
set -eu
cd "$(dirname "$0")"

platform="${1:-linux}"
case "$platform" in
  linux)
    build_dir="build-linux"
    ;;
  hi3511c)
    build_dir="build-hi3511c"
    toolchain="$(pwd)/../sdSecureGateway/commlibs/cmake/toolchains/hi3511c.cmake"
    if [ ! -f "$toolchain" ]; then
      echo "缺少 HI3511C 工具链: $toolchain" >&2
      exit 1
    fi
    ;;
  *)
    echo "用法: ./build.sh [linux|hi3511c]" >&2
    exit 1
    ;;
esac

mkdir -p "$build_dir"
cd "$build_dir"
if [ "$platform" = "hi3511c" ]; then
  cmake .. -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE="$toolchain"
else
  cmake .. -DCMAKE_BUILD_TYPE=Release
fi
cmake --build . --target sipCoreSample
