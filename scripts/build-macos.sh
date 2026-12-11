#!/bin/sh
set -eu
BUILD_DIR="${PRG32QT_BUILD_DIR:-build-macos}"
# A deployed bundle can retain frameworks from an older Qt kit. Remove the generated app and clear cached
# Qt package locations before configuring so the executable and every bundled plugin use the selected kit.
cmake -E remove_directory "$BUILD_DIR/PRG32.app"

# Qt kit selection, first match wins:
#   1. QT_ROOT, when the caller names a kit.
#   2. A kit the environment already exposes (CMAKE_PREFIX_PATH, Qt6_DIR, or QT_ROOT_DIR, which CI's
#      install-qt-action exports); CMake's default search finds it.
#   3. Homebrew Qt 6, located through `brew --prefix`, so Apple Silicon (/opt/homebrew) and Intel (/usr/local)
#      installations both resolve. Homebrew's Qt does not link AGL.
#   4. The Qt 6.8.3 binary kit in $HOME/Qt. It links Apple's AGL framework, which the Xcode 26 and later SDKs no
#      longer ship, so it only links with Xcode 16 or older.
#   5. CMake's default search.
QT_PREFIX=""
QT_SOURCE="CMake default search"
HOMEBREW_PREFIX_DIR=""
if command -v brew >/dev/null 2>&1; then
  HOMEBREW_PREFIX_DIR="$(brew --prefix)"
fi
if [ -n "${QT_ROOT:-}" ]; then
  QT_PREFIX="$QT_ROOT"
  QT_SOURCE="QT_ROOT"
elif [ -n "${CMAKE_PREFIX_PATH:-}" ] || [ -n "${Qt6_DIR:-}" ] || [ -n "${QT_ROOT_DIR:-}" ]; then
  QT_SOURCE="Qt from the environment"
elif [ -n "$HOMEBREW_PREFIX_DIR" ] && [ -f "$HOMEBREW_PREFIX_DIR/lib/cmake/Qt6/Qt6Config.cmake" ]; then
  QT_PREFIX="$HOMEBREW_PREFIX_DIR"
  QT_SOURCE="Homebrew Qt"
elif [ -d "$HOME/Qt/6.8.3/macos" ]; then
  QT_PREFIX="$HOME/Qt/6.8.3/macos"
  QT_SOURCE="Qt 6.8.3 kit in \$HOME/Qt"
fi
echo "build-macos.sh: using ${QT_SOURCE}${QT_PREFIX:+ ($QT_PREFIX)}"

# -U PRG32_SDK_REVISION drops a cached pin so a reused build tree fetches the SDK commit CMakeLists.txt names.
if [ -n "$QT_PREFIX" ]; then
  cmake -S . -B "$BUILD_DIR" -G Ninja -U 'Qt6*' -U PRG32_SDK_REVISION -DCMAKE_PREFIX_PATH="$QT_PREFIX" -DPRG32QT_BUILD_APP=ON
else
  # -U CMAKE_PREFIX_PATH drops a kit cached by an earlier run, so the environment or default search decides.
  cmake -S . -B "$BUILD_DIR" -G Ninja -U 'Qt6*' -U CMAKE_PREFIX_PATH -U PRG32_SDK_REVISION -DPRG32QT_BUILD_APP=ON
fi
cmake --build "$BUILD_DIR"
ctest --test-dir "$BUILD_DIR" --output-on-failure
