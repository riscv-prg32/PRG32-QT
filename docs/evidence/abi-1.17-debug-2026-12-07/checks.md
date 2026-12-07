# ABI 1.17 `prg32_debug()` (#181): checks, 2026-12-07

PRG32-QT `development` after `beb269c`, aligned with PRG32 `development` `398299d` (PR #60 merge `417aa20`: ABI 1.17
appends `prg32_debug` at index 181, `core`, hash `0xfe1f7da3`, ABI 1.16 `0x61cd4735` kept compatible). Host: Apple
M4 Max, macOS 26.

| Check | Result |
|---|---|
| Table: 182 entries, minor 17, hash `0xfe1f7da3`, compatible hashes 1.5 to 1.16 | `testAbi117Table` passes; the app's `/api/runtime` reported `cart_abi_minor` 17, `cart_abi_hash` `0xfe1f7da3`, `cart_abi_features` `0x6fffdd` (unchanged) |
| Formatter: flags, `*` width and precision, hh/h/ll, `%p`, NULL `%s`, `%n`, doubles in aligned pairs, binary128 `long double` by reference, stack slots, 255-byte cut, capped widths | `testDebugFormat` passes |
| A cartridge calls #181 with a1 to a3 (`%d %llx`) and with NULL | One line, `n=42 189abcdef` |
| PRG32's probe `evidence/pr60-debug-2026-12-07/debug_probe.c`, built with `python3 -m prg32 cartridge build --portable` at `398299d` (ESP-IDF GCC 14.2.0), kept as `tests/fixtures/DebugProbe.prg32` (SHA-256 `9551a0553d4853611e44687c8a2f061eb3694e132714323049ac3363afe95f67`) | `prg32qt-headless` prints the lines the firmware printed on QEMU ESP32-C3: `DBGCHECK init 42 text 0xbeef`, `DBGCHECK frame 30`, the long line cut after 76 a, 76 b, 76 c and 10 d with `...`, and nothing for `prg32_debug(NULL)`; CTest `prg32qt_debug_probe` |
| The macOS app (Homebrew Qt 6), probe uploaded to the empty slot `cart1` over `POST /api/games` and selected | 7 `prg32_cartridge_debug: ...` lines in Qt's message log in 3 s, the same text as the headless runner |

Builds and tests:

- macOS app, `QT_ROOT=/opt/homebrew scripts/build-macos.sh` (fresh build folder, SDK fetched at `398299d`): CTest 9
  of 9 run, 8 passed and `prg32qt_multiplayer` skipped (no server named). The Qt 6.8.3 kit in `~/Qt` still does
  not link on macOS 26 (AGL).
- Portable core, Release, AppleClang: CTest 5 of 5.
- Linux core: Ubuntu 24.04 container (arm64), GCC 13.3, Release, `-Wall -Wextra`, `PRG32_SDK_DIR` at `398299d`:
  CTest 5 of 5; the only warning is the existing unused `rs1` in `Rv32Cpu.cpp`.
- iOS: `scripts/build-ios.sh`, arm64 Release: `BUILD SUCCEEDED` unsigned and signed. That build folder kept its
  cached `PRG32_SDK_REVISION` (`d57c705`), whose audio engine is identical to `398299d`.
- iPhone 12 Pro Max (iPhone13,4, arm64), Qt 6.8.3, Release signed by team `B57UXM7RWR`
  (`IOS_TEAM_ID=B57UXM7RWR IOS_DESTINATION='platform=iOS,id=<udid>' scripts/build-ios.sh`), installed with
  `devicectl` and started with `--cartridge DebugProbe.prg32 --console`: the probe ran at 30 FPS showing
  `DEBUG CHECK`, and the console received 77 `prg32_cartridge_debug:` lines (init, then frames 30 to 1140 every
  30 frames, until the next launch replaced the app), the same text as on QEMU and the desktop; each long line is 255 bytes (76 a, 76 b, 76 c, 10 d, `...`)
  ([console](iphone-console.txt)). `/api/runtime` over Wi-Fi reported `cart_abi_minor` 17, `cart_abi_hash`
  `0xfe1f7da3` and `cart_abi_features` `0x6fffdd`. Pompeii 2.2.1 from the Store, an ABI 1.16 cartridge
  (`0x61cd4735`), loaded and ran its title screen at 30 FPS. No listening check, no touch input exercised.
- `clang-format --dry-run --Werror` with 18.1.3 (Ubuntu 24.04, CI's package) and 23.1.7: pass.
- `scripts/check-docs.py`: pass.

Whole Store, Release headless runner, 900 frames, media verification and input sweep, one shared package cache:
[Accurate](store-accurate.txt) and [Unlimited](store-unlimited.txt) both `catalog=39 passed=37
skipped_nonportable=2 failed=0` (`space_invaders` and `terraforge` non-portable). The Store gained
`org.riscv-prg32.overclocking-nerds` 1.0.2 and moved Pompeii to 2.2.1 since the 2026-12-07 save-store run; the
Accurate graphics and audio counts of the other 35 cartridges, and Pompeii's, are identical to that run. No
listening check.

Not built here: Windows, Linux Qt app, Raspberry Pi OS, Android, Android TV (no Android Qt kit) and Apple TV (no
tvOS Qt kit); CI builds them. No PRG32 board or QEMU machine was part of this run.
