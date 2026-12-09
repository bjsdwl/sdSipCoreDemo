#!/bin/sh
# ./build.sh          本机：gcc
# ./build.sh hi3511c  板子：arm-linux-musleabi-gcc
set -eu
cd "$(dirname "$0")"
platform="${1:-linux}"

run() {
  printf '+'
  printf ' %s' "$@"
  printf '\n'
  "$@"
}

case "$platform" in
  linux)
    run gcc -O2 -o linux/bin/sdSipCoreDemo sample/sipCoreSample.c -Iinclude \
      -Llinux/lib -Wl,-rpath,'$ORIGIN/../lib' -lsdsipcore -lsd_os
    echo "已生成 linux/bin/sdSipCoreDemo"
    ;;
  hi3511c)
    if ! command -v arm-linux-musleabi-gcc >/dev/null 2>&1; then
      PATH="/opt/crosstool/gcc-20250305-arm-v01c02-linux-musleabi/arm-v01c02-linux-musleabi-gcc/bin:${PATH}"
      export PATH
    fi
    run arm-linux-musleabi-gcc -O2 -mcpu=cortex-a7 -mfloat-abi=softfp -mfpu=neon-vfpv4 \
      -o hi3511c/bin/sdSipCoreDemo sample/sipCoreSample.c -Iinclude \
      -Lhi3511c/lib -Wl,-rpath,'$ORIGIN/../lib' -Wl,-rpath-link,hi3511c/lib \
      -lsdsipcore -lsd_os
    echo "已生成 hi3511c/bin/sdSipCoreDemo"
    ;;
  *)
    echo "用法: ./build.sh [linux|hi3511c]" >&2
    exit 1
    ;;
esac
