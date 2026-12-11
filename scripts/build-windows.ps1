$ErrorActionPreference = "Stop"
$PSNativeCommandUseErrorActionPreference = $true
# -U PRG32_SDK_REVISION drops a cached pin so a reused build tree fetches the SDK commit CMakeLists.txt names.
cmake -S . -B build-windows -G Ninja -U PRG32_SDK_REVISION -DPRG32QT_BUILD_APP=ON @args
cmake --build build-windows
ctest --test-dir build-windows --output-on-failure
