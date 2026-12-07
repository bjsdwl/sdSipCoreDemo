#!/bin/sh
set -eu
cd "$(dirname "$0")"
mkdir -p build
cd build

cmake .. -DCMAKE_BUILD_TYPE=Release
cmake --build . --target sipCoreSample
