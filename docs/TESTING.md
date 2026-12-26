# Testing

PRG32-QT uses layered validation.

## A+B+DOWN restart (2026-12-27)

Apple Silicon macOS, Homebrew Qt: macOS app CTest and core CTest pass, with the hold's timing in `core_tests.cpp`. In
the app, with key events sent to its window by a test helper and with the device protocol's KEY message: a shorter hold
does nothing; a hold over 2 s returns from Pong to PRG32-OS, which had started it, starts the default slot when one is
set, and otherwise opens Setup. Not checked: a physical keyboard, a controller and touch.

## Mouse and cartridge slots (2026-12-26)

`prg32_read_mouse()` (#180) and the slot calls #41 to #46 work as on the console, and PRG32-OS 1.4 runs. Apple Silicon
macOS 26, Homebrew Qt:

- Core CTest 5 of 5 with the firmware audio engine ON (Release) and OFF (Debug): new `testSlotCalls`, `testReadMouse`
  and `testNetworkText`.
- `scripts/build-macos.sh`: CTest 11 run, 10 passed, including the new `prg32qt_mouse_input`; `prg32qt_multiplayer`
  skipped there, and passed against a local PRG32 Multiplayer Server.
- Whole Store, 900 frames, Accurate and Unlimited: both `catalog=42 passed=39 skipped_nonportable=3 failed=0`.
- App: PRG32-OS listed the stored cartridges and started one with a double click (events sent to the window by a test
  helper, not by a physical mouse).
- `scripts/build-ios.sh` (device, unsigned) builds. Android, Android TV, Apple TV, Windows, Linux and Raspberry Pi OS are
  built only in CI.
- Not checked: a physical mouse, and a mouse on a phone, tablet or TV.

Details: [evidence/mouse-and-slots-2026-12-26](evidence/mouse-and-slots-2026-12-26/checks.md).

## ABI 1.22, web requests, Store installation and icons (2026-12-26)

The runtime installs the ABI 1.22 table of PRG32 `development` `30bd4f2` (202 entries, hash `0x28080967`, ABI 1.19 to
1.21 compatible), which is also `PRG32_SDK_REVISION`. Apple Silicon macOS 26, Homebrew Qt:

- Core CTest 5 of 5 with the firmware audio engine ON (Release) and OFF (Debug): `testAbi122Table`,
  `testSdCallsWithoutCard` (now #182 to #193), `testConsoleServiceRules`, `testConsoleCalls`, `testTypedKeyModifiers`.
- `scripts/build-macos.sh`: CTest 10 run, 9 passed, including the new `prg32qt_console_service`;
  `prg32qt_multiplayer` skipped there, and passed against a local PRG32 Multiplayer Server.
- Whole Store, 900 frames, media verification and input sweep, Accurate and Unlimited: both `catalog=41 passed=38
  skipped_nonportable=3 failed=0`.
- App: a probe cartridge built with the SDK fetched a catalog page over HTTPS, installed a game and read its icon.
- `scripts/build-ios.sh` (device, unsigned) builds. Not built on this Mac, for lack of their Qt kits: Android, Android
  TV, Apple TV; nor Windows, Linux and Raspberry Pi OS, which CI builds.
- Not checked: Ctrl and Option with a physical keyboard (the mapping is unit-tested), a game controller, and sound by
  ear.

Details: [evidence/abi-1.22-console-services-2026-12-26](evidence/abi-1.22-console-services-2026-12-26/checks.md).

## ABI 1.19, microSD file calls (2026-12-13)

The runtime installs the ABI 1.19 table of PRG32 `development` `fd24a41` (191 entries, hash `0x23d9dda4`, ABI 1.18
`0x09996dc8` compatible), and `PRG32_SDK_REVISION` is `c234566`. The microSD calls #182 to #190 answer as a console
without a card slot: `testSdCallsWithoutCard`. Core CTest 5 of 5 with the firmware audio engine ON and OFF, macOS app
CTest 8 of 9 (multiplayer skipped), whole Store Accurate and Unlimited `catalog=38 passed=36 skipped_nonportable=2
failed=0`. Details: [evidence/abi-1.19-sd-files-2026-12-13](evidence/abi-1.19-sd-files-2026-12-13/checks.md).

## `build-macos.sh` prefers Homebrew Qt (2026-12-11)

On `main` at `32d0d05`, a plain `scripts/build-macos.sh` picked the Qt 6.8.3 kit in `~/Qt` and failed to link
`prg32qt_audio_device_check` (`ld: framework 'AGL' not found`, Xcode 27.2 SDK). The script now tries `QT_ROOT`, then a
kit named by the environment, then Homebrew Qt, then `~/Qt/6.8.3/macos`. Apple M4 Max, macOS 26.6.2, Xcode 27.2, Homebrew Qt 6.12.1,
with `QT_ROOT`, `CMAKE_PREFIX_PATH`, `Qt6_DIR` and `QT_ROOT_DIR` unset:

- Fresh build directory: the script reported Homebrew Qt (`Qt6_DIR=/opt/homebrew/lib/cmake/Qt6`), no compiler
  warnings, CTest 9 run, 8 passed, `prg32qt_multiplayer` skipped (no server named).
- The existing `build-macos/`: same kit and the same CTest result.
- `QT_ROOT=/opt/homebrew` and `Qt6_DIR=/opt/homebrew/lib/cmake/Qt6` each selected their own branch and passed the
  same CTest run.
- Not run here: the macOS and macOS-Intel CI jobs, which install Qt 6.8.3 and keep the environment branch.

## PRG32 SDK pin at firmware HEAD `b5a0cfe` (2026-12-10)

`PRG32_SDK_REVISION` moves from `398299d` to PRG32 `main` `b5a0cfe` (ABI 1.18; later commits touch only `evidence/`).
The ABI table, hash and compatible hashes already matched; the audio engine is byte-identical. Apple Silicon macOS,
Homebrew Qt, fresh build directories: core CTest 5 of 5 with the SDK fetched at `b5a0cfe`; `scripts/build-macos.sh`
CTest 9 run, 8 passed, `prg32qt_multiplayer` skipped; whole Store, 900 frames, Accurate:
`catalog=38 passed=36 skipped_nonportable=2 failed=0`. The platform build scripts now configure with
`-U PRG32_SDK_REVISION`: rerunning `scripts/build-macos.sh` on an existing `build-macos/` that cached `5d2e650`
fetched `b5a0cfe` and passed CTest 8 of 9 (multiplayer skipped); `-U` followed by `-DPRG32_SDK_REVISION=398299d`
kept the explicit value. Evidence:
`docs/evidence/sdk-pin-b5a0cfe-2026-12-10/`.

## Pre-merge macOS check of `development` at `031fefb` (2026-12-07)

The tree to merge into `main`: ABI 1.17 `prg32_debug()`, MOD EFx and the audio wall clock, pinned to SDK `398299d`.
Apple M4 Max, macOS 26.6.2, Homebrew Qt 6.12.1, fresh build directories.

- `clang-format` 23.1.7 dry run on the changed sources and `scripts/check-docs.py`: pass.
- Portable core, Release (`-DPRG32QT_BUILD_APP=OFF`): CTest 5 of 5, `prg32qt_debug_probe` included; the Store
  parser unit tests: 9 of 9.
- `scripts/build-macos.sh` with `QT_ROOT=/opt/homebrew`: CTest 9 of 9 run, 8 passed, `prg32qt_multiplayer` skipped
  (no server named). The Qt 6.8.3 kit in `~/Qt` still fails to link on macOS 26 (AGL).
- Whole Store, 900 frames, media verification and input sweep, Release headless runner: Accurate and Unlimited both
  `catalog=39 passed=37 skipped_nonportable=2 failed=0` (`space_invaders`, `terraforge`). Every Accurate row matches
  the ABI 1.17 record; Unlimited differs in the hash and event counts of eight cartridges, as its pacing follows the
  host.
- App (unoptimized build) on the MacBook Pro Speakers, loaded through `/api/games`: `DebugProbe.prg32` printed the
  same five `prg32_cartridge_debug:` lines as `prg32qt-headless`, the long one cut to 255 bytes ending `...`, and
  `/api/runtime` reported `cart_abi_minor` 17. Pompeii 2.2.1 at 7 FPS (130 ms frames) for 30 s: no underrun, no
  dropped frame, queue steady at 3,700 to 4,000 frames, and 10.33 to 10.37 s of device time per 10.3 to 10.4 s
  sample. No listening check.
- Not built here: Windows, Linux Qt app, Raspberry Pi OS, Android, Android TV, iOS and Apple TV; CI builds them.

## Audio on a wall clock: Pompeii on the iPhone (2026-12-07)

Pompeii crackled on an iPhone 12 Pro Max: its frames take 40 to 50 ms there, the engine rendered 33 ms per frame,
and Qt refilled a 43 ms device buffer from the blocked GUI thread. The app now keeps the engine 120 ms ahead of a
wall clock and uses a 250 ms device buffer. Details and counters:
[evidence/ios-audio-clock-2026-12-07](evidence/ios-audio-clock-2026-12-07/checks.md).

- iPhone, Pompeii title screen: underruns went from 36,446 device frames in 7 s to none in 54 s, with no drop.
- macOS app (unoptimized build, 7 FPS on Pompeii): continuous after a 4,096-frame underrun at start.
- Core CTest 5 of 5 (new `testFirmwareAudioAdvanceTo`), macOS app CTest 8 of 9 passed with multiplayer skipped,
  iOS signed Release built; Store Accurate `catalog=39 passed=37 skipped_nonportable=2 failed=0`, identical rows.
- Listening check: on the iPhone's built-in speaker the user reported Pompeii clean with the final build (hiss and
  cracks before).
- No other platform was built.

## ABI 1.18, buzzer calls retired (2026-12-10)

The runtime installs the ABI 1.18 table of riscv-prg32/PRG32#61 `b9fea29` (182 entries, hash `0x09996dc8`, ABI 1.17
`0xfe1f7da3` compatible) and makes the retired buzzer calls #5, #7 and #8 do nothing. `testAbi118Table` checks the
table and `testRetiredBuzzerSilent` that the three calls reach no audio sink. Core CTest 5 of 5 with the firmware audio
engine ON and OFF, macOS app CTest 8 of 9 (multiplayer skipped), whole Store Accurate and Unlimited `catalog=38
passed=36 skipped_nonportable=2 failed=0`; four Store titles that still call the buzzer report fewer audit audio
events. Details: [evidence/abi-1.18-retire-buzzer-2026-12-10](evidence/abi-1.18-retire-buzzer-2026-12-10/checks.md).

## ABI 1.17, `prg32_debug()` (2026-12-07)

The runtime installs the ABI 1.17 table of PRG32 `development` `398299d` (182 entries, hash `0xfe1f7da3`, ABI 1.16
compatible) and formats `prg32_debug()` (#181) in `DebugFormat`. Apple M4 Max, macOS 26. Details and records:
[evidence/abi-1.17-debug-2026-12-07](evidence/abi-1.17-debug-2026-12-07/checks.md).

- `testAbi117Table` and `testDebugFormat` in `prg32qt_core`; the new CTest `prg32qt_debug_probe` runs PRG32's own
  probe cartridge (`tests/fixtures/DebugProbe.prg32`, built with the SDK at `398299d`) and requires the lines the
  firmware printed on QEMU, including the 255-byte cut.
- macOS app with Homebrew Qt 6: CTest 9 of 9 run, 8 passed, multiplayer skipped (no server named). The app printed
  the probe's lines to Qt's message log and reported minor 17 and hash `0xfe1f7da3` in `/api/runtime`.
- Linux core (Ubuntu 24.04 arm64 container, GCC 13.3, `-Wall -Wextra`): CTest 5 of 5.
- iPhone 12 Pro Max, signed Release (team `B57UXM7RWR`): the probe ran at 30 FPS and its `prg32_debug()` lines
  reached the `devicectl --console` output unchanged (255-byte cut included); `/api/runtime` reported minor 17 and
  hash `0xfe1f7da3`; Pompeii 2.2.1 (ABI 1.16) loaded and ran at 30 FPS.
- `clang-format` 18.1.3 and 23.1.7 dry runs and `scripts/check-docs.py` pass.
- Whole Store, 900 frames, media verification and input sweep: Accurate and Unlimited both
  `catalog=39 passed=37 skipped_nonportable=2 failed=0`; the Accurate counts of every cartridge also in the previous
  run are unchanged. No listening check.
- Not built here: Windows, Linux Qt app, Raspberry Pi OS, Android, Android TV and Apple TV (no kits); CI builds them.

## Per-call instruction budget raised to 100 million (2026-12-07)

`Runtime::InitInstructionBudget` and `Runtime::CallInstructionBudget` replace the literal 20 and 10 million budgets
of `init`, `update` and `draw`. Pompeii 2.2.0 exceeded 10 million in play on PRG32-iOS, which shared the limit.

- `testCallInstructionBudget`: a 12.6 million instruction call completes; a call that never returns stops with
  "instruction budget exhausted". `ctest --output-on-failure` passes 4 of 4 in Release and in Debug. The working
  tree also held the uncommitted Phase F save-store changes.
- Whole Store, Release headless runner, 900 frames, media verification and input sweep, one shared package cache:
  Accurate and Unlimited both `catalog=38 passed=36 skipped_nonportable=2 failed=0` (`space_invaders`,
  `terraforge` non-portable). Graphics and audio counts were not compared row by row with the previous run. No
  listening check. The scene in which Pompeii exceeded the old limit was not reproduced in the headless runner.
- `scripts/check-docs.py` passes. Only macOS was built; the other platforms are left to CI.

## Phase F save store: busy interval, equal-write skip, atomic files (2026-12-07)

The save store follows PRG32 `development` `2c75b69` (Phase F increments 3 to 14): `PRG32_SAVE_ERR_BUSY`, feature
`1 << 21`, equal writes and imports skipped, SAVE_LIST `store`, HELLO `uptime_ms`/`reset_reason`, and `SaveFiles`.
Apple M4 Max, macOS 26. Details and records:
[evidence/phase-f-saves-2026-12-07](evidence/phase-f-saves-2026-12-07/checks.md).

- macOS app with Homebrew Qt 6 (`QT_ROOT=/opt/homebrew scripts/build-macos.sh`, `build-macos-saves`): CTest 8 of 8
  (multiplayer skipped, no server named), including the new `prg32qt_save_files` and the golden `save_skip` and
  `save_interval` ports in `prg32qt_core`. The Qt 6.8.3 kit in `~/Qt` still does not link on macOS 26 (AGL).
- iOS: `scripts/build-ios.sh`, arm64 Release, unsigned: `BUILD SUCCEEDED`. Not installed on a device.
- Linux core: Ubuntu 24.04 arm64 container, GCC 13.3, Release, `-Wall -Wextra`: CTest 4 of 4; the only warning is
  an existing unused `rs1` in `Rv32Cpu.cpp`.
- `clang-format` 18.1.8 (CI's version) and 23.1.7 dry runs and `scripts/check-docs.py` pass.
- PRG32 `save-matrix` between PRG32-QT (`socket://127.0.0.1:8081`) and the QEMU ESP32-C3 machine
  (`socket://127.0.0.1:5555`), both orders: 2 of 2 directed transfers equal each time. An equal import kept its
  sequence and counted `skipped`; a save exported byte-identical after an app restart.
- Whole Store, Release headless runner (`build-core-saves`), 900 frames, media verification and input sweep, one
  shared package cache: Accurate and Unlimited both `catalog=38 passed=36 skipped_nonportable=2 failed=0`
  (`space_invaders`, `terraforge` non-portable). Accurate graphics and audio counts are identical to the 2026-12-06
  certification for all 36; 9 Unlimited rows differ slightly, as wall-clock-paced Unlimited runs do. A first run
  with the unoptimized app-build runner timed out on Pompeii (120 s for 900 frames). No listening check.
- Not built here: Windows, Linux Qt app, Raspberry Pi OS, Android, Android TV (no Android Qt kit) and Apple TV (no
  tvOS Qt kit); CI builds them. The boards and the QEMU ESP32-C6 machine were not part of the matrix.

## `development`: Phase E merged with the firmware audio engine and interpreter work (2026-12-06)

`development` was created from `main` (pull request #6, Phase E) and merged with `iphone-multiplayer-check`. Where
both implemented the same ABI 1.16 service (saves, typed keys, TYPE), `main`'s implementation was kept; the branch
adds the firmware engine's audio calls #151-#178 (features `1 << 10` to `1 << 18`), `POST /api/type` and keyboard
typing through `AppController::typeRequest()`, `prg32qt-headless --type`/`--save-dir`, the interpreter and
palette-cache speed-ups, and the C.JALR fix. Apple M4 Max, macOS 26; iPhone 12 Pro Max.

- Desktop Release build and CTest 7 of 7 (multiplayer on `wss://multi.prg32.uniparthenope.it`); GCC 13.3 core
  build on Ubuntu 24.04 (arm64 container), no warnings, CTest 4 of 4; `clang-format` 18.1.8 and
  `scripts/check-docs.py` pass.
- `tests/io_protocol_check.py tests/fixtures/Asteroids.prg32` against the desktop app: all passed (KEY, TYPE,
  SAVE_LIST/EXPORT/IMPORT/DELETE). `POST /api/type` typed `hi\n` (3 keys) after a reload and refused `é` with
  400 `cannot type character 0xc3`. `/api/runtime`: hash `0x61cd4735`, minor 16, features `0xfffdd`.
- SDK examples: `save_data_c` wrote `6e616d653a536176654461746143-0.prg32sav` with `--save-dir` and showed a
  different screen on the second run; `moddemo` rendered 22,050 Hz stereo PCM at RMS 2423.
- Whole Store, 900 frames, media verification and input sweep: Accurate and Unlimited both
  `catalog=38 passed=36 skipped_nonportable=2 failed=0`, with every cartridge's graphics counts identical to the
  branch's certification run. `scripts/store-multiplayer.py`, public server, 2 consoles: `passed=8 failed=0`.
- iPhone 12 Pro Max, Release, team `B57UXM7RWR`: Sensational Soccer with two Mac consoles on the public server.
  The Macs saw `peers=2 other_hosts=1`, the phone reported `peers=2` with its own player ID, about 30 FPS, and
  features `0xfffdd`; `POST /api/type` typed 6 keys.
- Not built here: Windows, Linux (Qt app), Raspberry Pi OS, Android, Android TV, and Apple TV (no kits); CI builds
  them.

## Phase E input trace, ABI 1.16 (2026-12-06)

Apple Silicon macOS 26.6.2, Homebrew Qt for the desktop app, Qt 6.8.3 (aqtinstall) for iOS. PRG32 checkout
`6e873e5`. The trace cartridge `build/input-trace/input-trace.prg32` was built from `tests/input_trace/trace.c`
after the last change to that file. It needs `read_key` and has hash `0x61cd4735`.

- `python3 -m prg32 qemu input-trace --port socket://127.0.0.1:8081 --slot cart5 --cartridge …` against the desktop
  app (Debug build): 6 runs of 6 equal `tests/input_trace/default.expected.txt`, with 45 events and
  `state cursor=(10,1) score=10 moves=11 blocked=1 submits=1 text='PRG32 ok' hash=0xa4a422dd`. The last three ran
  while the Store certification below loaded the computer (load average about 8). This is the trace of QEMU and the
  ESP32-C6 and ESP32-P4 boards.
- Earlier runs where someone pressed keys in the app window got extra events from the keyboard. They show that
  every source joins the register, not a fault of the protocol path. Leave the window alone during a trace.
- Before this change, the same trace could not run: ABI 1.8 refused the cartridge's hash, HELLO had no `type` or
  `saves`, and LEFT+RIGHT reached the cartridge as `003`.
- iPhone 12 Pro Max (arm64), Release, signed by the team of the installed app and installed over it with
  `devicectl`. The phone's loopback port 8081 was forwarded over USB with `iproxy 18081:8081` (libimobiledevice).
  HELLO reported `upload, run, debug, performance, keys, saves, type` and `cart_abi_minor` 16. The trace to
  `socket://127.0.0.1:18081 --slot cart5` (every slot on the phone was empty) gave the expected trace in 3 runs of 3.
  The trace cartridge stays in the phone's `cart5`.
- `tests/io_protocol_check.py tests/fixtures/Asteroids.prg32 --slot cart5` against the desktop app passed 43 cases
  of 43. They include TYPE refusals and the full 32-key queue, and save import (short header, damaged CRC, resend
  with flag bit 1), export in 960-byte pieces with the sequence check, list, and delete.
- Saves persist across a restart: a container imported with SAVE_IMPORT was in `PRG32Saves/` after the app quit,
  exported unchanged after relaunch, and its file was removed by SAVE_DELETE.
- `scripts/build-macos.sh` steps (configure, build, CTest): 7 of 7 pass, `prg32qt_multiplayer` skipped (no server
  set). The core tests add the 1.16 table and hashes, opposing-direction cancel, `prg32_read_key()`, the save calls,
  and a container that matches `prg32sav.pack()` byte for byte (CRC `0x2b77a2df`).
- `scripts/build-ios.sh` (device, unsigned and signed): `BUILD SUCCEEDED`.
- Whole Store, 900 frames, Release headless runner with media verification and the input sweep: Accurate and
  Unlimited both `catalog=38 passed=36 skipped_nonportable=2 failed=0`.
- `clang-format` 23.1.6 `--dry-run --Werror` and `scripts/check-docs.py` pass.
- Not run here: Windows, Linux, Raspberry Pi OS, Android, Android TV and Apple TV (no kits installed; CI builds
  them), and the iOS simulator. No game controller was connected, so the cancel rule was checked for controllers
  only in the core tests. Nobody checked audio by ear.
## SDK `development` (`d57c705`, ABI 1.16) alignment (2026-12-07)

Against PRG32 SDK `development` `d57c705` (Bluetooth removed; MOD effect EFx in the firmware audio engine, feature
`1 << 22`, so `cart_abi_features` is `0x6fffdd`). Apple M4 Max, macOS 26, Homebrew Qt 6, Release.

- Portable core fetched through `PRG32_SDK_REVISION` (`-DPRG32QT_BUILD_APP=OFF`): CTest 4 of 4.
- Desktop app and tests: CTest 8 of 8 (`prg32qt_multiplayer` skipped its network part without a URL).
- Whole Store, 900 frames: `catalog=38 passed=36 skipped_nonportable=2 failed=0` (the two legacy cartridges
  `space_invaders` and `terraforge`).
- `scripts/store-multiplayer.py` with local-network discovery against a local PRG32 multiplayer server: `passed=8
  failed=0`; the five-target room (QEMU, ESP32-C6, ESP32-P4, PRG32-Qt, PRG32-iOS) is recorded in PRG32's
  `evidence/platform-alignment-2026-12-07/`.

## SDK `development` (`41769e3`, ABI 1.16) alignment (2026-12-06)

Measured on the `iphone-multiplayer-check` branch before it was merged with the Phase E work above; that build
also advertised `read_mouse` (features `0x1fffdd`). The merged build is in the section above.

Against PRG32 SDK `development` `41769e3`, fetched through `PRG32_SDK_REVISION` into a configured tree
(`cmake -U PRG32_SDK_REVISION` refreshes a cache that still holds an older default). Apple M4 Max, macOS 26,
Homebrew Qt 6 for the desktop build, Qt 6.8.3 (aqtinstall) for iOS.

- Desktop app and tests, Release: build without new warnings; CTest 7 of 7 pass, `prg32qt_multiplayer` with
  `PRG32QT_MULTIPLAYER_URL=wss://multi.prg32.uniparthenope.it`. New core tests: saves (limits, error codes,
  container persistence across a new store), `read_key`/`read_mouse` (queue, saturation, NULL probe), and the
  firmware engine's extended audio calls. `clang-format` 18.1.8 (CI's major) `--dry-run --Werror` over CI's file
  list and `scripts/check-docs.py` pass.
- Portable core with GCC 13.3 on Ubuntu 24.04 (arm64 Docker container, `-DPRG32QT_BUILD_APP=OFF`): no warnings,
  CTest 4 of 4.
- Whole Store from an empty cache, 900 frames, media verification and input sweep: Accurate and Unlimited both
  `catalog=38 passed=36 skipped_nonportable=2 failed=0`; per-cartridge media and performance figures in
  `docs/STORE-CERTIFICATION-2026-12-06-SDK-DEV-41769E3.md`. No listening check was performed.
- Performance: the interpreter changes (one bounds check per access, a single 32-bit fetch, a palette-generation
  cache for nearest-colour lookups) leave every Store cartridge's frames, PCM, instruction counts, and late frames
  bit-identical to the previous build. On the Mac only Pompeii 2.2.0 needs more than 33 ms of host time per frame
  (34 ms on average, 8.55 M guest instructions); it also exceeds the modelled ESP32-C6 budget on every frame, as
  Entomo does, so both run below 30 FPS on the console as well.
- SDK examples built with the ESP-IDF `riscv32-esp-elf` toolchain: `moddemo` (8-channel MOD, extended MOD feature)
  plays; `save_data_c` keeps its counters across runs with `--save-dir`.
- `scripts/store-multiplayer.py` on `wss://multi.prg32.uniparthenope.it`, 2 consoles: `passed=8 failed=0`.
- iPhone 12 Pro Max (iPhone13,4, arm64), Release, development-signed by team `B57UXM7RWR` and installed over the
  earlier build with `devicectl`. This time the phone answered HTTP from the Mac on the same Wi-Fi.
  - `/api/runtime` reported ABI 1.16, hash `0x61cd4735`, features `0x1fffdd` (bits 0 to 20 less Wi-Fi and the
    older keyboard service).
  - Sensational Soccer 1.1.0 and Skipass Madness 2.1.0 on the phone, each with two Mac consoles of the same game on
    the public server: the Mac consoles saw `peers=2 other_hosts=1`, and the phone's `/api/runtime` showed its own
    player ID and `peers=2` for the whole run, so the phone both sent and received.
  - Frame rate from `frame_count` over 10 s: Soccer and Skipass 30 FPS; Entomo, Galleria 2007, and OutBun about
    30 FPS; Pompeii about 18 FPS (about 28 on the Mac).
  - `POST /api/type` with `PRG32\n` returned `typed=6`; `é` returned 400 `cannot type character 0xc3`.
  - Not verified on the phone: touch input (nothing was tapped), saves (no Store cartridge uses the save ABI yet),
    and the device protocol's `TYPE` message, which listens on the phone's loopback only.
- Not built here: Windows, Linux (Qt app), Raspberry Pi OS, Android, Android TV, and Apple TV. Only the macOS and
  iOS Qt kits are installed; CI builds the other targets.

## iPhone multiplayer (2026-11-15)

iPhone 12 Pro Max (arm64), PRG32-QT 0.4.1 built with Qt 6.8.3 for iOS (aqtinstall), Release, development-signed by
the team that signed the installed 0.4.0, installed over it with `devicectl` and launched with
`--cartridge <name>.prg32` from its Documents folder.

- The iPhone and the Mac were on one Wi-Fi subnet that isolates clients: ping and HTTP from the Mac to the phone
  timed out, so `/api/runtime` and LAN discovery could not be used. The phone found no local server and used the
  public server after the 10 s fallback, as designed.
- Sensational Soccer 1.1.0 and Skipass Madness 2.1.0, which join their rooms at boot, ran on the iPhone while two
  Mac consoles of the same game ran `prg32qt_multiplayer_check ... wss://multi.prg32.uniparthenope.it 2 30`. Both Mac
  consoles were admitted and saw three consoles in the room (`peers=2 other_hosts=1`), twice for each game. With the
  app stopped on the phone, the same Sensational Soccer check saw `other_hosts=0`, so the third console was the
  iPhone, admitted and sending snapshots.
- Screenshots (`devicectl device capture screenshot`) showed Setup and the player in portrait at 30 FPS with the touch
  controls, and both games running. Opening the player at once at launch laid it out before the window had its
  safe-area insets, under the status bar; the player now opens after the splash screen, and its header sits below
  the status bar.
- Not verified on the phone: what it receives from its peers (no API access on this network, and the games show no
  peer count in their demos), LAN discovery, typed addresses, and any touch input; nothing was tapped.

## SDK `main` (`5d2e650`) alignment and Store multiplayer (2026-11-15)

Against PRG32 SDK `main` `5d2e650` (fetched through `PRG32_SDK_REVISION`), Apple Silicon macOS, Homebrew Qt.
Between `1fa8474` and `5d2e650` the cartridge ABI and `prg32_abi.h` are unchanged; the firmware changed how a console
finds its multiplayer server and how its store screen keeps ids and versions.

- `scripts/build-macos.sh`: app and tests build; CTest 7 of 7 pass, with `prg32qt_multiplayer` skipped (no
  `PRG32QT_MULTIPLAYER_URL`) and the new `prg32qt_multiplayer_wire` passing. The speaker test played its tones;
  nobody listened. `clang-format` 18.1.8 `--dry-run --Werror` and `scripts/check-docs.py` pass.
- The old default multiplayer endpoint, the Store's `/api/multiplayer`, answers a WebSocket upgrade with
  `200 OK`, not `101`: it is not a relay. `wss://multi.prg32.uniparthenope.it` answers `101`.
- Whole Store, 900 frames with media verification and input sweep, Release runner: Accurate and Unlimited both
  `catalog=38 passed=36 skipped_nonportable=2 failed=0` (`space_invaders`, `terraforge`). Every cartridge's pixel and
  frame-hash counts agree with the unoptimized runner's run. That run timed out on Pompeii 2.1.0 (120 s): it needs
  about 26 s per 60 frames unoptimized and 39 s per 900 frames in Release, as CI builds it.
- `prg32qt_multiplayer_check` with the Poing Wall fixture: 2 consoles on `wss://multi.prg32.uniparthenope.it`; 4
  consoles that found a local PRG32 Multiplayer Server (`5411482`, `PORT=18081`, discovery on UDP 8082) by LAN
  discovery and showed it as LOCAL; 4 consoles with the typed address; and, with no server on the network, 2 consoles
  that moved to the public server after 10 s and saw each other.
- `scripts/store-multiplayer.py`, every Store cartridge declaring multiplayer (8: Azzurra's Pro Tennis Challenge
  2.2.0, Drumfight 1.1.0, FairWind 5.0.0, Galleria 2007 0.2.0 and its English edition, OutBun 1.1.0, Sensational Soccer
  1.1.0, Skipass Madness 2.1.0), each walked to its online lobby by scripted keys: `passed=8 failed=0` with 2 consoles
  by LAN discovery, with 4 consoles by LAN discovery, and with 2 consoles on `wss://multi.prg32.uniparthenope.it`. Every
  console was admitted with its own player ID and saw every other console as a peer. Dukes of Duchesca, NapRider,
  Pompeii and Spiriti mention multiplayer in their entries but declare `multiplayer: false`.
- One earlier 2-console discovery run, while the computer's load average was near 13, failed Galleria (no peers) and
  OutBun (one console not admitted): the scripted keys are counted in frames and the run in seconds, so the last keys
  came too late. The check now also waits 150 frames after the last key, up to three times the requested time. The
  4-console and public-server runs followed that change; the passing 2-console discovery run, on an idle computer,
  came just before it.
- The desktop app searched the local network at start-up and showed `Server: LOCAL (ws://…)` in Settings, and the
  public server once the local server was stopped; `docs/images/macos-display-settings.png` was refreshed.
- Not run: a match played to its end, and a room shared with QEMU or an ESP32-C6. The firmware's mDNS lookup of
  `_prg32mp._tcp` is not implemented here. Windows, Linux, Raspberry Pi OS, iOS, Android, Android TV and Apple TV were
  not built here: no kits are installed. CI builds them. LAN discovery there is unverified (see
  [Platforms](PLATFORMS.md)).

## SDK `main` (`1fa8474`) for the firmware audio engine (2026-11-04)

The SDK's `audio.c` now includes `esp_log.h` and creates a binary semaphore, so the port's shim gains `esp_log.h` (the log
macros do nothing) and `xSemaphoreCreateBinary`, and `PRG32_SDK_REVISION` moves to `1fa8474`. On Apple Silicon macOS,
Release, `-DPRG32QT_BUILD_APP=OFF`, `PRG32_SDK_DIR` at `1fa8474`:

- Without the change the build stops (`'esp_log.h' file not found`); with it, CTest passed 4 of 4.
- `prg32qt-headless` on the PRG32-Construction-Kit's audio conformance cartridge, 170 frames: `pcm_fnv1a=2e6c5af207d3d5f2`,
  the same as the kit's browser core built from the same SDK.
- `clang-format --dry-run --Werror` on the changed headers passed (clang-format 23).
- The desktop app and `prg32qt_audio_device_check` were not run.

## Firmware audio engine merge review (2026-11-01)

PR #1 merged with `main` at `b98a6aa`, on Apple Silicon macOS with Homebrew Qt 6.11.2, Release, and SDK `679dfb5`,
whose `components/prg32_audio` is identical to firmware `82b8925`.

- CTest passed 5 of 5 with the option on and 4 of 4 with `PRG32QT_FIRMWARE_AUDIO=OFF`. Documentation consistency and
  `clang-format --dry-run --Werror` passed.
- Whole Store, 900 frames with media verification and input sweep, accurate and `--unlimited`: `catalog=34 passed=32
  skipped_nonportable=2 failed=0` in both. Its audio counts come from the `Runtime` sink, so they do not measure the
  engine's PCM.
- Malformed `AUD0` with the audio flag clear: before the fix, a bus error in `prg32_audio_tracker_step`; now ignored,
  covered by `prg32qt_core`. With the flag set, `AudioBlock::parse` rejects it. The running app stayed up with it for 8 s.
- 1,700 mutated audio blocks (Bach and three Store cartridges with samples), half with the flag clear, 60 frames each,
  under AddressSanitizer and UBSan: no ASan report and no crash. 383 were rejected by the validator. UBSan reports
  were not gathered as a separate pass/fail signal.
- `prg32qt_audio_device_check` on MacBook Pro Speakers, 60 s of Bach with the precise 33 ms timer: 1,818 frames, 0
  dropped, 1,267 frames queued (57 ms), 1,384 device frames underrun, played frames equal to the engine's, non-zero
  telemetry waveform. A coarse timer ran at 32 FPS and overflowed the queue, so the check now uses the app's precise
  timer and fails on any dropped frame.
- No listening check was performed: these are instrumentation results, not evidence of audible quality.
- The queue reset on load, stop, and pause was not exercised by an automated test.
- Not built here: Windows, Linux, Raspberry Pi OS, Intel macOS, iOS, Android, Android TV, and Apple TV; CI must confirm
  them.

## SDK main alignment (2026-11-05)

Against PRG32 SDK `main` `1fa8474` (`-DPRG32_SDK_DIR`), Apple Silicon macOS, Homebrew Qt 6.11.2, default options.

- Core build and desktop app build with no warnings; CTest 5 of 5 with `PRG32QT_MULTIPLAYER_URL` set (the
  speaker test `prg32qt_audio_device` was excluded on purpose, so nothing was played aloud).
- `prg32qt_multiplayer_check` against a local PRG32 Multiplayer Server (`36de74b`, port 18081): 2 and 4 consoles,
  every one admitted with its own player ID and seeing every other as a peer.
- `tests/io_protocol_check.py` against the running app: 20 of 20 device-protocol cases answer as the firmware does.
- Whole Store, 300 frames with media verification and input sweep: `catalog=34 passed=32 skipped_nonportable=2
  failed=0`, with per-cartridge pixel and frame-hash counts identical to the same run before these changes.
- Not run: the analog stick with a physical controller (none attached), and every non-macOS platform. No Qt for iOS
  kit is installed, so PRG32-QT was not built for the connected iPhone.

## Firmware ABI 1.8 and multiplayer alignment (2026-11-01)

Against PRG32 firmware `82b8925` on Apple Silicon macOS with Homebrew Qt 6.11.2, Release.

- CTest passed 4 of 4; documentation consistency and `clang-format --dry-run --Werror` passed.
- Whole Store, 900 frames with media verification and input sweep: `catalog=34 passed=32 skipped_nonportable=2
  failed=0`; the two are the legacy `space_invaders` and `terraforge`.
- Device protocol through `socket://127.0.0.1:8081` with the PRG32 SDK: HELLO, `store`, `run`, refusals, corrupt frame,
  repeated and out-of-order chunks, all 11 keys, chord, `SELECT`, early release, every KEY refusal, reconnection, HTTP
  endpoints, and a completed performance suite. This agrees with the same checks on the firmware.
- Multiplayer against a real PRG32 Multiplayer Server, in rooms with QEMU and an ESP32-C6: OutBun, FairWind, Poing
  Wall, Galleria 2007, Blackjack, and Drumfight, at 20 snapshots per second with no server errors. `room_full`, a
  server restart, and `leave` were exercised. `wss://`, `rate_limited`, and `device_blocked` were not.
- The Qt window was not looked at after the desktop locked during the run. Evidence for the player is
  `/api/screenshot.bmp` and server traffic. The new settings field and the mobile L, C, D, R buttons were not exercised.
- Not built or run here: Windows, Linux, Raspberry Pi OS, Intel macOS, iOS, Android, Android TV, and Apple TV; no such
  kits are installed. The Linux and Windows controller mappings were only edited. CI must confirm them.
- With **Run cartridges in RISC-V debug mode** on, a frame runs in slices, so `/api/screenshot.bmp` can return a partly
  drawn frame. This misled the first test run and is unchanged.
## Offline device-protocol validation (2026-10-27)

- The local Qt application build and CTest suite exercise the same runtime and
  cartridge parser used by the new loopback device listener.
- A live SDK upload to `socket://127.0.0.1:8081` verifies metadata, ordered
  transfer, CRC validation, slot persistence, run/debug selection, the upload
  overlay, and performance JSON retrieval.
- Verified on Apple Silicon macOS using DeviceDemo in `cart0`; the SDK returned
  the cartridge name and enabled the debugger after the transfer. All four
  CTest targets, documentation consistency, and clang-format checks passed.
- The listener is verified bound only to loopback; network-facing HTTP/mDNS
  behavior remains unchanged.

## Store certification recovery validation (2026-10-17)

- The Debug portable target built with Ninja and Apple Clang on Apple Silicon macOS 26.6.2. All four CTest
  targets passed: the core suite, Asteroids, Bach, and the required PerformanceTest contract.
- The Store-smoke Python regression suite passed all nine tests, the documentation-consistency check passed,
  and LLVM 22 `clang-format --dry-run --Werror` passed for the complete CI source list.
- The first live 900-frame sweep hit HTTP 503 after six packages and is not counted. Once the Store answered
  again, the Release runner certified the 32-entry catalog in Accurate and Unlimited modes with a shared
  package cache: `passed=30 skipped_nonportable=2 failed=0` in both. Per-cartridge evidence and the 0.4.1
  frame comparison are in the [firmware-tile Store certification](STORE-CERTIFICATION-2026-10-17-FIRMWARE-TILES.md).
- Windows, Linux, Raspberry Pi OS, Intel macOS, iOS, Android, Android TV, and Apple TV toolchains or runners
  were not available in this local macOS environment. No physical device, simulator, controller, speaker, or
  listening check was exercised; the normal CI platform matrix remains authoritative for those targets.

## 0.4.1 release validation (2026-10-04)

- The Apple Silicon macOS host passed the optimized portable build and all four CTest targets: the core suite,
  Asteroids, Bach, and the required PerformanceTest contract. The native macOS Qt application also compiled
  with Homebrew Qt 6.11.2 and passed the same four tests.
- The documentation-consistency check passed. The release contains the Android NDK download-recovery change
  and the ABI calls #56/#136 extreme rectangle-clipping fix certified by the 2026-10-02 Store run below.
- The locally installed official Qt 6.8.3 macOS, iOS, tvOS, and Android kits could not complete QML import
  scanning on this host because their scanner aborted with `Incompatible processor` and reported a missing
  `neon` feature. Windows, Linux x86-64, Raspberry Pi OS ARM64, Intel macOS, iOS, Android, Android TV, and
  Apple TV therefore require the tag-triggered native release runners. No compatible physical mobile or TV
  device was available for installation testing.
- The tag-triggered release workflow is the packaging authority. It publishes the dependency-deployed Windows
  NSIS installer, macOS Apple Silicon and Intel DMGs, dependency-declared Linux and Raspberry Pi OS Debian
  packages, self-contained Android and Android TV APKs, and installable iOS and Apple TV simulator bundles,
  together with source archives and SHA-256 manifests. Publication is blocked unless every packaging job
  succeeds and all 11 expected platform assets are present.

## Rectangle clipping validation (2026-10-02)

- Core regression coverage passes the signed 32-bit minimum and maximum coordinates and extents accepted by
  ABI calls #56 and #136 through indexed rectangle clipping.
- The Debug AddressSanitizer/UndefinedBehaviorSanitizer build and all four CTest targets pass on Apple Silicon
  macOS. The native macOS Qt target was also rebuilt locally. Windows, Linux, Raspberry Pi OS, iOS, Android,
  Android TV, and Apple TV require the normal CI matrix because their toolchains/runners are unavailable on
  this host.
- Accurate and Unlimited 900-frame media/input sweeps each passed all 30 portable cartridges in the current
  32-entry default Store; the two non-portable cartridges were explicitly excluded. The complete catalog and
  media counters are recorded in the [rectangle-clipping Store certification](STORE-CERTIFICATION-2026-10-02-RECTANGLE-CLIPPING.md).

## Android NDK download recovery (2026-10-01)

GitHub Actions run 36893506650 failed only in the Android ARM64 job because `sdkmanager` received a truncated
NDK 26.1.10909125 ZIP and reported `Error reading Zip content from a SeekableByteChannel`. Every other job in
that run passed, and the subsequent v0.4.0 release workflow installed the same NDK and built both Android
packages successfully. CI and release workflows now install the NDK separately with up to three attempts,
removing only the incomplete version directory between attempts.

## Debugger validation (2026-10-01)

- The 0.4.0 release candidate passed the live default-Store 900-frame media/input sweep: 29 portable cartridges
  passed and two non-portable packages were explicitly excluded. The complete catalog and per-cartridge media
  counters are recorded in the [debugger release Store certification](STORE-CERTIFICATION-2026-10-01-DEBUGGER.md).
- The startup splash was rebuilt with a single centered PRG32 logo; the obsolete second title-logo image was
  removed from the splash component.
- Apple Silicon macOS, arm64: the Qt application compiled with the locally installed Qt kit. The portable core
  suite, Asteroids and Bach headless fixtures, and required PerformanceTest contract all passed.
- Core tests cover resumable call preparation, one-instruction stepping, call completion, and representative
  RV32 disassembly. The desktop debugger UI and HTTP API compiled; interactive panel inspection and live API
  actuation verified that Step advances the PC/register state and Resume returns to continuous execution. The
  panel distinguishes a paused frame boundary (`READY`) from continuous execution (`RUNNING`) and a partially
  stepped update/draw call. Debugger playback-rate selection covers the supported 0.01x, 0.025x, 0.05x, 0.1x,
  0.25x, 0.5x, 1x, 2x, and 4x timer intervals; physical timing observation remains a manual UI check.
- The default-off Settings selector is the sole UI control for debug mode. With it enabled, Run Cartridge opens
  the player running with game input active; with it disabled, Run Cartridge resumes normal play without the
  debugger panel. Pause remains explicit for instruction stepping.
- On macOS, Init, Update, Draw, and PC were verified as one exclusive selector group. The execution highlight
  tracks the current execution position independently from the chosen disassembly view.
- Core tests verify retirement-trace ordering. The macOS PC panel was checked for a single active-instruction
  highlight, visibly advancing PC/register state between execution slices, and a refreshed hexadecimal/ASCII
  dump for the selected guest address.
- The macOS transport toggle was checked for `⏸` while running and `▶` while paused, with matching Pause/Resume
  accessible names; changing transport state does not alter the selected playback rate.
- Guest-address breakpoints were checked for add/remove, a pre-retirement pause at the marked PC, one-instruction
  progress after Resume, clearing on cartridge load, and matching HTTP API state.
- The macOS disassembly gutter was checked with multiple simultaneous breakpoints. Clicking beside an address
  adds a filled red circle, clicking it again removes only that breakpoint, and other breakpoint rows remain set.
- The `▶│` control was checked to retire one instruction per activation while remaining paused. Escape was
  checked from windowed and fullscreen debugger views and returned to Setup without sending cartridge input.
- The bug toggle was checked in both states: active execution honored breakpoints and instruction stepping;
  inactive execution continued through the regular frame path with the debugger screen still visible. The player
  telemetry displayed the merged input mask, independent left/right mixer snapshots, host execution microseconds,
  FPS, retired instruction and virtual-cycle counters, and accurate-mode late-frame count.
- In landscape debug presentation, the telemetry frame was checked against the full player-container width; its
  border and the left/right waveform row extend beneath the complete virtual-console layout.
- Windows, Linux, Raspberry Pi OS, iOS, Android, Apple TV, and Android TV were not locally built because their
  toolchains/runners are unavailable on this macOS host; the shared C++/Qt sources remain in their build graph
  and require the normal eight-target CI matrix before merge.

## Bonjour/mDNS device discovery validation (2026-10-01)

- The native arm64 macOS application built with Qt 6.11.2 and passed all four CTest targets. With the application
  running, `dns-sd -B _prg32._tcp local.` found the PRG32-QT instance and `dns-sd -L` resolved it to port 8080
  with `api=prg32-http-1`, `path=/api`, `runtime=qt`, and the application version in its TXT record.
- The API was reached through the resolved `.local` hostname. The PRG32 SDK then used that hostname to upload
  the Asteroids fixture into `cart0`, select and run it, and read live runtime/debug metadata. The cartridge
  advanced frames after selection.
- The dependency-free Qt UDP backend used by non-Apple targets was compiled independently with warnings enabled.
  A live harness advertised port 18080, and the macOS Bonjour browser resolved its SRV, A, and TXT records.
- The final official Store retry executed all 27 portable cartridges for 900 frames with media verification and
  the input sweep; all passed. `space_invaders` and `terraforge` were the two explicit non-portable exclusions.
  The first attempt lost Store DNS resolution after 11 passes, so no cartridge result from that interrupted run
  was used as certification evidence. No physical speaker listening check was performed.
- Android and Android TV declare multicast permission and acquire a Wi-Fi multicast lock while advertising.
  The Android Qt kit was unavailable on the local host. GitHub Actions run 36854482897 subsequently compiled
  the Windows, Linux, ARM64 Raspberry Pi compatibility, macOS arm64/x86_64, iOS, Android, Android TV, and Apple
  TV targets successfully, including the Android JNI branch. Physical-device discovery was not exercised on
  Android, Android TV, iOS, or Apple TV and remains a release-qualification check.

## RV32 store-boundary validation (2026-10-01)

The optimized portable build, an AddressSanitizer/UndefinedBehaviorSanitizer build, and the native arm64 macOS
Qt 6.11.2 application passed all four CTest targets after making out-of-range halfword and word stores atomic.
The native application also launched and rendered the Setup page. The official Store snapshot contained 29
entries; all 27 portable cartridges passed the 900-frame media/input sweep and the two non-portable entries were
explicitly excluded. See the [complete catalog, media evidence, and platform limitations](STORE-CERTIFICATION-2026-10-01-RV32-STORES.md).

## Portable deterministic suite

```sh
cmake -S . -B build-core -G Ninja -DPRG32QT_BUILD_APP=OFF
cmake --build build-core
ctest --test-dir build-core --output-on-failure
```

The suite includes core unit tests plus `Asteroids.prg32` and `Bach.prg32` included as compatibility fixtures. Each fixture is initialized and executed for 300 frames, covering graphics/runtime behavior and the audio-heavy cartridge path.

## Platform compilation

`.github/workflows/ci.yml` builds the Qt application for Windows, Linux, ARM64 Linux, Apple Silicon macOS,
Intel macOS, iOS, Android, Android TV, and Apple TV. ARM64 Debian Trixie is the continuous architecture/build proxy for Raspberry Pi
OS/Raspbian portability; release qualification should also be performed natively on the target Pi
hardware/image. The Apple TV job builds and caches a patched Qt 6.8.3 tvOS simulator kit from checksum-pinned
source before compiling the application.

The same workflow runs a dedicated Qt-free Release build and uploads its Linux headless runner. Successful
desktop jobs upload their application build as a short-lived Actions artifact. These CI artifacts are diagnostic
outputs. The Windows CI job also runs `windeployqt` over a staging copy so dependency deployment is validated
before tagging. For a `vX.Y.Z` tag, `.github/workflows/release.yml` repeats the platform builds, packages each output,
generates SHA-256 checksums, and publishes all assets together only after every required job succeeds. The iOS
and Apple TV outputs are unsigned simulator builds, Android outputs are debug-signed APKs, Windows is an NSIS
installer containing `windeployqt` output and the matching MinGW runtime, and both macOS architectures are
`macdeployqt` DMG installers. These installers are not code-signed or notarized by the public workflow.

### 0.3.2 upstream-alignment release validation (2026-09-26)

- Compared against upstream PRG32 commit `687251f7a09720e474d5c97fabdf2844271c7963`. ABI 1.6, its 139-entry
  table, and hash `0x260f6136` are unchanged. Host-visible changes are the official HTTPS Store, refreshed
  artwork, corrected procedural synth-ID decoding, and same-tick delta-0 tracker behavior.
- The portable Release build and all four CTest targets passed on Apple Silicon macOS: core tests, Asteroids,
  Bach, and the required 605-frame performance contract. The native arm64 Homebrew Qt 6.11.2 application also
  built and passed the same four tests.
- The official HTTPS Store returned 27 entries. In both Accurate and Unlimited 900-frame media/input sweeps,
  all 25 portable cartridges passed and the two native-only cartridges (`Space Invaders` and `TerraForge`)
  were explicitly excluded. Every pass recorded non-black pixels and distinct framebuffer hashes; audio event
  and PCM counts were recorded by the runner. No physical speaker listening check was performed.
- On 2026-09-27, the Android and Android TV ARM64 debug APKs built locally with Qt 6.8.3, NDK
  26.1.10909125, and Gradle. Archive inspection confirmed that both APKs contain `libcrypto_3.so` and
  `libssl_3.so` alongside Qt's OpenSSL backend. No Android device or emulator was connected for an HTTPS
  request in this session.
- The `build-macos` application was rebuilt with Homebrew Qt 6.11.2 after clearing stale Qt package locations
  and deployed frameworks. All four CTests passed; the application started, rendered the Setup screenshot,
  and exited cleanly without loading duplicate Qt frameworks.
- Xcode device discovery returned only the Apple Silicon Mac and CoreDevice timed out while initializing; no
  iPhone was available to install or launch this build during the recorded local validation.

### Release-asset automation validation (2026-09-24)

- The release workflow parsed as YAML, the documentation-consistency check passed, and CMake created and
  listed a ZIP containing the macOS `PRG32.app` bundle using the same command used by the release job.
- The application rebuilt on an Apple Silicon arm64 macOS host with the Homebrew Qt 6.11.2 Core, Multimedia,
  and WebSockets packages. All four CTest targets passed. The default local Qt 6.8.3 kit lacked Qt WebSockets,
  so the available complete Homebrew kit was used instead.
- Windows, Linux, Raspberry Pi OS, iOS, Android, Android TV, and Apple TV packaging could not be executed on
  this macOS host. The release workflow uses the same platform scripts and hosted-runner configurations as CI;
  the first tagged run remains the end-to-end validation for those release assets.

To reproduce the Android ARM64 compilation and debug packaging locally after installing the dependencies in [Platform support](PLATFORMS.md):

```sh
./scripts/build-android.sh
```

A successful run compiles the native host library, deploys its Qt/QML dependencies, and runs Gradle `assembleDebug`. Verify that `build-android/android-build/build/outputs/apk/debug/android-build-debug.apk` exists. This is a build/package check; the physical-device checks below remain required for release qualification.

The Android smoke test was verified on an ARM64 Android API 35 emulator. Install and launch the debug APK with:

```sh
adb install -r build-android/android-build/build/outputs/apk/debug/android-build-debug.apk
adb shell monkey -p org.riscvprg32.prg32qt \
  -c android.intent.category.LAUNCHER 1
```

Confirm that Setup renders the PRG32 logo with every button contained inside the viewport. Open Browse Store and verify the catalog loads with distinct cartridge icons and legible action labels. Open About and verify the logo, description, authors, university/lab information and license all fit without scrolling. Finally, confirm the application process remains alive and `adb logcat` contains neither a fatal exception nor a Qt main-library loading failure.

## TV validation

For Android TV, install the APK on an ARM64 Leanback emulator or device, confirm it appears in the TV launcher,
and verify system navigation/status UI remains hidden after focus changes. Navigate Setup and Store with a TV
remote, launch a cartridge, and verify the game-only 320:200 surface remains aspect-correct. Exercise D-pad,
A, B and Select with both the remote where available and a controller; no touch controls or player chrome may
be visible.

For Apple TV, install the signed application on hardware and repeat the fullscreen/aspect/input checks with a
Siri Remote and Apple GameController device. Record the Qt tvOS kit revision, Xcode/tvOS SDK, hardware model,
display mode and controller product. A plist/build-contract check without a tvOS Qt kit is not a platform
compile or physical-device certification.

## iOS validation

Use the build, install and launch commands in [Platform support](PLATFORMS.md). For both simulator and device, confirm that Setup renders in portrait and landscape, reports the device IP and API endpoint, and keeps its controls reachable. Load a cartridge, verify the 33 ms frame cadence, return to Setup and confirm execution pauses. Exercise Store browsing, local import, touch input, audio, `/api/runtime`, and the performance action when the selected cartridge declares performance contracts.

Validated on 2026-09-27:

- PRG32-QT 0.3.2 at Git commit `c618c67de68a6da43654bec62c2f15b3c76b624e` was built for arm64 with
  Xcode 27.0 and Qt 6.8.3, development-signed, installed over the existing application, and launched on the
  wired iPhone 12 Pro Max (`iPhone13,4`, iOS 27.0) with `devicectl`.
- The automated session verified successful installation and process launch. Physical touch/controller
  actuation, orientation changes, Store browsing, and speaker listening were not repeated for this build.

Validated on 2026-09-25:

- PRG32-QT 0.3.1 at Git commit `89de9b15f977fc3729d35be61df7a792114e491c` was development-signed,
  installed, and launched on the wired iPhone 12 Pro Max (`iPhone13,4`, iOS 27.0). The portrait Setup screen
  respected the safe area and `/api/runtime` reported `qt-0.3.1`, ABI 1.6, and feature mask 477.
- The complete 27-entry Store snapshot produced 25 portable passes and two explicit non-portable exclusions
  on both the 900-frame host media/input sweep and the iPhone upload/select/framebuffer run, with zero portable
  failures. All four CTest targets passed. See the [complete catalog and device evidence](STORE-CERTIFICATION-2026-09-25-IPHONE.md).
- Physical touch/controller actuation, visible Store browsing, and speaker listening were not performed in
  the automated device session and remain open for hands-on release qualification.

Validated on 2026-09-22:

- iPhone 16 Pro Max simulator, iOS 18.1, x86_64 through Rosetta on Apple Silicon: Release build, install and launch succeeded; the Setup screen rendered in portrait; `GET /api/runtime` returned the active runtime state.
- iPhone 12 Pro Max, iOS 27.0, arm64: Release build was development signed, installed and launched on the connected device; the application process remained active after launch.
- iPhone 12 Pro Max, iOS 27.0, arm64: the mobile window-sizing fix was development signed as `0.3.0-dev.16+g845ff3a9e42e`, installed, launched, and rotated through portrait and landscape with `devicectl`. Device screenshots at 1284×2778 and 2778×1284 confirmed that the application fills the display in both orientations; the player framebuffer is constrained to its 320:200 aspect ratio by the same build. Physical touch input was not actuated during this automated verification.
- The connected iPhone was updated to bundle version `3000015` (`0.3.0-dev.15+g3e45eb76c8b1`). Its Setup screen rendered and `/api/runtime` reported the same version. The full 23-entry official Store catalog was exercised: 21 portable packages loaded, advanced frames, and produced non-black framebuffer output on the device; Space Invaders and Terraforge received the expected non-portable ABI rejection. The 900-frame host media/input sweep passed all 21 portable packages with no failures. See the [complete catalog and device evidence](STORE-CERTIFICATION-2026-09-22-IPHONE.md). Physical touch/controller actuation, UI Store browsing, orientation changes, and speaker listening were not performed in this automated device session.

## Whole-Store certification

```sh
python3 scripts/store-smoke.py --runner ./build-core/prg32qt-headless \
  --store https://store.prg32.uniparthenope.it/ --frames 900 --cache-dir store-packages
python3 scripts/store-smoke.py --runner ./build-core/prg32qt-headless \
  --store https://store.prg32.uniparthenope.it/ --frames 900 --unlimited --cache-dir store-packages
```

This enumerates the Store, downloads PRG2 portable variants and executes each supported package headlessly.
The shared cache makes the Accurate and Unlimited runs certify the same downloaded package bytes.
Media mode cycles neutral, directional, A, B, Select, and combined inputs; samples the framebuffer every 15
frames; rejects an entirely black run; and reports distinct hashes plus audio sink activity.
The report includes cartridge IDs, versions, pass/fail outcomes, and explicit skips for packages rejected as
non-portable ABI-table cartridges. An empty catalog, a catalog with no executed portable cartridge, or a runtime
error in a portable cartridge fails certification. CI preserves the combined report as an artifact even on failure.
The live Store is an external dependency; its state can change independently of the repository.

For a frame-exact cartridge regression, repeat `--input frame:mask` as needed and save the final framebuffer
with `--dump-ppm path`. This is used to prove title-screen transitions and graphics-layer composition without
depending on host event timing.

## Mobile safe-area and cartridge regression validation (2026-09-23)

- The arm64 iOS device target compiled with Qt 6.8.3 and Xcode/iPhoneOS SDK 27.0, was development-signed by
  team `B57UXM7RWR`, installed, and launched on an iPhone 12 Pro Max (`iPhone13,4`, iOS 27.0). CoreDevice
  screenshots at 1284×2778 and 2778×1284 verify that portrait content starts below the status/notch area,
  landscape content stays inside the side insets, Setup remains visible, and no mobile fullscreen control is
  present. See `docs/images/ios-device-safe-area-{portrait,landscape}.png`.
- The native arm64 macOS Qt application compiled. A short UI click on the centered `START / SELECT` control
  advanced Dukes of Duchesca 1.0.0 from `PRESS START` to gameplay, verifying frame-edge input latching.
- Spiriti! Napoli '97 1.2.3 was run with a frame-exact A press. The repaired ABI #94 dual-playfield composition
  produced the Naples map background instead of the opaque layer-1 tile-zero fill. Regression captures are
  stored in `docs/images/macos-player-start-select.png` and `docs/images/spiriti-background-fixed.png`.
- The live 25-entry Store sweep passed all 22 portable cartridges at 900 frames, with the three non-portable
  exclusions named and no portable failures. The complete snapshot and per-cartridge media evidence are in
  [the safe-area revision certification](STORE-CERTIFICATION-2026-09-22-SAFE-AREA.md).
- Android ARM64 configuration reached Qt's target QML import scan, where the installed target-side scanner
  aborted because it requires a different NEON host feature set. Windows, Linux, Raspberry Pi OS, Android TV,
  and Apple TV were not locally executable on this macOS host; their checked-in platform scripts and distinct
  CI jobs remain the required target verification.
- Physical rotation was exercised. The Setup page was reached and its controls were visually confirmed inside
  the safe area, but physical Setup-to-player touch actuation, external controller actuation, and speaker
  listening were not completed for this revision.

## NaCup-napoli97 multiplayer validation (2026-09-23)

- The Store `org.riscv-prg32.nacup-napoli97` 3.1.0 qemu package was downloaded through the official Store API.
  Its 64,786-byte payload matched SHA-256
  `970da9cb5f9db8888d18417d3b834b6ecb060c260293e9421591dd6f78ce93fd`.
- After implementing public PRG32 multiplayer ABI calls #32-#40, the arm64 macOS headless runner executed the
  package for 900 frames. Media verification reported 64,000 non-black pixels, 10 distinct framebuffer hashes,
  eight audio events, and zero PCM samples. Two independent Qt clients joined a live Store relay room and
  exchanged validated position, sprite, flags, input, and frame snapshots in both directions.
- The native arm64 macOS application built with the Homebrew Qt kit and all four CTest targets passed. The
  standard `$HOME/Qt/6.8.3/macos` helper remains blocked because its QML scanner aborts with a NEON
  processor-feature mismatch.
- A development-signed arm64 iOS build of Git version `0.3.0-dev.18+g3a35b448dd36` with Qt WebSockets compiled,
  installed, and launched on the wired iPhone 12 Pro Max (`iPhone13,4`, iOS 27.0). The device API accepted and
  selected the exact package in `cart0`; `/api/runtime` reported feature mask 477, `cart_loaded=true`, and 98
  frames after the three-second sample.
- Android ARM64 and Android TV ARM64 configuration reached Qt's target QML import scan, where the installed
  scanner aborted because it requires an incompatible NEON host feature set. The tvOS Qt kit was not
  installed. Windows PowerShell and a Windows runner, a Linux host, and Raspberry Pi hardware/Raspberry Pi OS
  were unavailable on this macOS host. These targets therefore have no cartridge execution result from this
  run and require their platform CI runners or physical hardware for qualification.
- The post-change 25-entry Store sweep passed all 23 portable cartridges for 900 frames, including NaCup, with
  two explicit non-portable exclusions and no portable failures. This was instrumented media evidence rather
  than a physical speaker listening check.

## Physical-device checks

Before signed releases verify startup, Store browsing/download, local import, graphics, audio and input on representative devices. On desktops also verify keyboard and controller connect/disconnect behavior; on mobile verify both portrait and landscape touch layouts.

## Apple TV source-kit and simulator validation (2026-09-24)

- Apple Silicon arm64 macOS host with Xcode 27.0 and tvOS 27.0 SDK: Qt 6.8.3 was built from the official
  checksum-pinned source archive with `patches/qt-6.8.3-tvos.patch`, then PRG32 was compiled for arm64 with
  `scripts/build-tvos.sh`.
- The unsigned application was installed and launched on an Apple TV 4K (3rd generation) tvOS 27 simulator,
  UUID `AAFB9942-9888-4A57-9604-D2EEA2490D17`, at 3840x2160. The foreground Setup screen reported `TVOS`,
  RV32IMAC at 30 FPS, 25 cartridges, local networking, and the Web API. Runtime logs confirmed a visible UIKit
  scene, Metal shader compilation, GameController discovery, and CoreAudio startup.
- No physical Apple TV, Siri Remote, or external Apple GameController was available; physical button
  actuation, display overscan, signing, and listening checks remain required for device certification.

## 0.3.0 release validation (2026-09-24)
- The Release portable build passed all four CTest targets: core, Asteroids, Bach, and the required
  `PerformanceTest.prg32 --require-performance` contract.
- Whole-Store certification executed 23 portable cartridges for 300 frames with media verification and
  recorded per-cartridge non-black-pixel, distinct-framebuffer-hash, audio-event, and PCM-sample counts. Two
  non-portable cartridges (`space_invaders` and `terraforge`) were explicitly excluded; no portable cartridge
  failed. No physical listening check was performed.
- Android and Android TV ARM64 packages built successfully with Qt 6.8.3, Android platform 34, and NDK
  26.1.10909125. The macOS Qt build compiled all C++ and QML sources but could not link because Xcode 27 no
  longer supplies AGL; CI remains pinned to macOS 15 for the Qt 6.8.3 AGL dependency.
- An x86_64 Debian Trixie container with Qt 6.8 built the Linux application and passed all four CTest targets.
  C++ formatting, documentation consistency, and Store parser unit tests passed. Windows was not locally
  executable; its CI job remains the release gate.

## macOS Setup and fullscreen regression validation (2026-09-23)

- Apple Silicon arm64 macOS host with the native Homebrew Qt kit: the application rebuilt successfully and
  all four CTest targets passed.
- The Setup page was captured through the application's documentation-screenshot path after a fullscreen
  transition. Run, Store, Import, Settings, and About actions were visibly rendered with stable geometry.
- The bundled Asteroids fixture was opened in the desktop player, entered game-only fullscreen, and returned
  to the windowed player with `Escape`. The restored title bar, Setup action, player controls, and Full Screen
  action were visually confirmed.
- `scripts/check-docs.py` passed. Windows, Linux, Raspberry Pi OS, iOS, Android, Apple TV, and Android TV were
  not locally executable during this macOS-specific UI regression check.

## macOS display, media, and input validation (2026-09-22)

- Apple Silicon arm64 macOS host, native Homebrew Qt kit: application build and all four CTest targets passed.
  The separate `$HOME/Qt/6.8.3/macos` helper attempt remains unusable on this host because its QML scanner
  aborts with a NEON processor-feature mismatch.
- The live Store contained 23 entries. A 900-frame control sweep passed all 21 portable variants with nonzero
  graphics and 5–60 distinct sampled frame hashes. Audio calls were observed for 14 titles; seven declare no
  cartridge audio. Space Invaders 1.0.0 and Terraforge 1.0.0 were explicitly excluded because their packages
  are not portable ABI-table cartridges. No portable variant failed.
- The Bach audio fixture produced visible eight-channel stereo activity and the instrumented audio path emitted
  451 events in the Store run. The Qt Multimedia startup tone and game audio path were exercised; this run did
  not use calibrated acoustic capture, so it certifies engine activity rather than speaker frequency response.
- Keyboard Left/Right/Up/Down, Z, X, and Return were sent to a running Asteroids cartridge; the game framebuffer
  changed after the sequence. The source/unit contract also fixes W/A/S/D, J/K, and Space aliases to the same
  seven PRG32 mask bits.
- A Retro Games LTD `THEGamepad` USB HID joystick (`0x1c59:0x0026`) was attached. The original GameController-only
  backend did not enumerate it; after the IOKit fallback was added, the running player displayed `THEGamepad`.
  Physical button actuation was not automated, while the HID axis/hat/button mapping is shared with the asserted
  canonical input-mask constants.
- Auto/Portrait/Landscape selection, persisted settings, the Full Screen/Exit Full Screen button, `Escape`, and
  the fullscreen presentation were visually exercised. Current screenshots are stored under `docs/images/`.

The `prg32qt_performance_contract` test executes the public reference performance cartridge for 605 frames and requires its broker state to be complete. This covers descriptor validation, case lifecycle, sample recording, aggregate calculation, and performance ABI return values.

## ESP32-C6 performance-emulation validation (2026-09-25)

- Apple Silicon (`arm64`) macOS built the Qt-free core and native Homebrew Qt application. All four CTest
  targets passed: core timing/counter tests, Asteroids and Bach at 300 frames, and the 605-frame
  `PerformanceTest.prg32 --require-performance` contract. The documentation consistency check and Store smoke
  Python unit tests passed. The separate `$HOME/Qt/6.8.3/macos` kit still fails QML import scanning with its
  existing NEON processor mismatch; the native Homebrew Qt build succeeded.
- The live 27-entry default Store was certified for 900 frames in both default ESP32-C6 Accurate and explicit
  Unlimited modes with the input/media sweep. Each mode passed all 25 portable cartridges with non-black
  graphics and multiple framebuffer hashes where the workload changes; Space Invaders 1.0.0 and Terraforge
  1.0.0 were the two explicit non-portable exclusions. No portable cartridge failed.
- Accurate mode produced instrumented audio events for 17 cartridges and 157,008 PCM samples for Space Belt
  Madness. Unlimited mode produced instrumented audio events for the same declared workloads and 111,184 PCM
  samples for Space Belt Madness. These are engine instrumentation results, not an acoustic listening check.
  Mode-dependent time progression intentionally changes audio event counts and some framebuffer-hash counts.
- The reference PRG32 firmware checkout at commit `596bcf954a77a296db20f5b69756f078721232f3`
  supplied the verified 160 MHz CPU configuration and exact 33 ms frame policy. No physical ESP32-C6 board was
  connected for instruction/ABI microbenchmark calibration, so `tests/performance/reference/esp32c6.json`
  records calibration as pending and no 5%/10% physical-parity claim is made.
- Windows, Linux, Raspberry Pi OS, iOS, Android, Apple TV, and Android TV were unavailable for local compilation
  in this macOS session. Their source paths share the compiled portable core; their platform scripts and CI jobs
  remain required before merge. No physical controller, touch surface, speaker, TV, or mobile device was tested.

## 0.3.2 release qualification (2026-09-26)

- Portable core CTest, formatting, documentation consistency, workflow YAML parsing, and Store certification
  parser tests passed locally on Apple Silicon macOS. The native Homebrew Qt macOS application compiled.
- The shared Settings dialog exposes ESP32-C6 Accurate by default and Unlimited on desktop, iOS, Android,
  Apple TV, and Android TV. Only the desktop-only fullscreen checkbox remains platform-gated; the performance
  control is not hidden on mobile or TV.
- The connected iPhone 12 Pro Max (`iPhone13,4`, UDID ending `29001E`) was paired and available. The arm64 iOS
  project built against the iPhoneOS 27.0 SDK. Because the production bundle identifier belongs to a different
  Apple team, device validation used the development-only identifier `com.raffaelemontella.prg32qt` without
  changing repository metadata. The signed app installed and launched successfully; touch, rotation,
  persistence, and on-device timing were not fully certified.

## Three performance modes and status bars (2026-09-26)

- The Qt-free core build and all four CTest targets passed on Apple Silicon macOS, including the 605-frame
  performance contract. Core tests now verify that Optimal uses lightweight retired-instruction counter
  semantics separately from Accurate. Documentation consistency, Store-certification parser tests, and the
  native macOS Qt application build passed.
- The shared Settings UI was rendered from the macOS build and verified to expose Accurate (default), Optimal
  (30 FPS), Unlimited, and the disabled-by-default top/bottom status-bar switch without clipping.
- Unsigned iOS arm64, Android arm64, Android TV arm64, and Apple TV simulator builds passed. The signed iOS
  build installed on the connected iPhone 12 Pro Max under the development-only bundle identifier
  `com.raffaelemontella.prg32qt`; automated launch remained blocked while the device was locked.
- No ESP32-C6 serial device or PRG32 HTTP endpoint was available on the local network. Accurate therefore
  retains the source-verified 160 MHz clock and 33 ms firmware frame policy, but the physical instruction/ABI
  coefficient calibration remains pending in `tests/performance/reference/esp32c6.json`; no unmeasured parity
  claim is made.
- Windows, Linux, and Raspberry Pi OS were not locally runnable on this macOS host. Their platform scripts and
  CI jobs remain required before merge.

## Readability-pass validation (2026-09-22)

- Portable core: Apple Silicon (`arm64`) macOS host, Ninja build in `build-core`; all four CTest targets
  passed, including both 300-frame cartridges and the 605-frame performance contract.
- Qt desktop host: Apple Silicon (`arm64`) macOS host with Homebrew Qt, full application build in
  `build-macos-brew` succeeded. The default `scripts/build-macos.sh` path selected an incompatible locally
  installed Qt tool whose QML import scanner requires a different processor feature set; the source was
  therefore validated with the native Homebrew Qt kit.
- Android recompiled the portable library, headless runner, tests, and generated Qt metadata through the QML
  type-registration step. Packaging could not finish because the configured host-side Qt tool reports an
  incompatible processor/NEON requirement.
- The iOS simulator Xcode build reached target dependency and toolchain evaluation but could not create its
  module-session cache because this validation environment does not permit writes to Xcode DerivedData.
- Windows, Linux, and Raspberry Pi OS were not executable in this local macOS validation session. Their build
  helpers remain the CI entry points, and the workflow records each target as a distinct, visible job rather
  than silently omitting it.
- The default Store catalog snapshot contained 22 cartridges. Twenty qemu variants completed 300 headless
  frames. `it.uniparthenope.space_invaders` 1.0.0 and `it.uniparthenope.terraforge` 1.0.0 were rejected because
  they are not portable ABI-table cartridges. The subsequent CI repair taught `store-smoke.py` to consume
  object-valued variants and to report these two exclusions explicitly; the 22-entry snapshot then completed
  with 20 passes, two non-portable skips, and no portable runtime failures.

## Actions run repair (2026-09-22)

Run `35691364645` exposed CI environment assumptions: the obsolete Android SDK `tools` package, a macOS SDK
without AGL, an iOS Qt path outside the helper's default home directory, and ARM64 Ubuntu's Qt 6.4.2 below the
project's minimum. The CI workflow now selects maintained Android SDK packages, a macOS 15/Xcode 16 image, the
Qt install action's exported iOS/Android paths, and a Debian Trixie ARM64 Qt kit. The Store job additionally
uses `pipefail` so a certification-script exception cannot be hidden by `tee`. Local validation covered the
portable CMake/CTest suite, Store parser unit tests, documentation consistency, and the live 22-entry Store
catalog. Hosted platform jobs remain to be confirmed by the next Actions run.

## Automatic versioning and TV target validation (2026-09-22)

- The Git-derived version was configured locally in a Qt-free build and compared with the application compile
  definition and generated package values. The untagged checkout derived the expected
  `0.3.0-dev.N+gCOMMIT` form; the macOS Qt application compiled with that definition.
- The native Apple Silicon macOS Qt application and QML cache compiled, and all four CTest targets passed.
  The Android TV Java activity compiled against Android API 34 and Qt 6.8.3's Android activity base.
- Android TV ARM64 configuration reached Qt QML import scanning. The installed target-side Qt scanner aborts
  on this host with an incompatible NEON-feature check, the same local-kit limitation as the handheld Android
  build; APK/Leanback launcher validation therefore remains assigned to the Linux CI job.
- Apple Silicon macOS was the available host. No Qt tvOS kit, Apple TV hardware, Android TV emulator or Android
  TV hardware was installed, so those target application/device checks remain required. The Apple TV CI job
  records the missing public binary-kit constraint instead of claiming a compile.
- The default Store contained 23 entries. The 900-frame media/input sweep passed all 21 portable variants with
  non-black graphics and 5–60 distinct framebuffer hashes. Space Invaders 1.0.0 and Terraforge 1.0.0 were the
  two explicit non-portable exclusions; no portable cartridge failed. Fourteen cartridges emitted audio
  events and seven declared no cartridge audio; this was instrumentation evidence, not a listening check.
