#!/usr/bin/env bash
set -euo pipefail
# Run natively on Raspberry Pi OS (Bookworm or newer) after installing Qt 6 development packages.
# -U PRG32_SDK_REVISION drops a cached pin so a reused build tree fetches the SDK commit CMakeLists.txt names.
cmake -S . -B build-raspbian -G Ninja -U PRG32_SDK_REVISION -DPRG32QT_BUILD_APP=ON "${@}"
cmake --build build-raspbian
ctest --test-dir build-raspbian --output-on-failure
