#!/usr/bin/env bash
set -euo pipefail
# -U PRG32_SDK_REVISION drops a cached pin so a reused build tree fetches the SDK commit CMakeLists.txt names.
cmake -S . -B build-linux -G Ninja -U PRG32_SDK_REVISION -DPRG32QT_BUILD_APP=ON "${@}"
cmake --build build-linux
ctest --test-dir build-linux --output-on-failure
