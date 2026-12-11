# ABI 1.18, buzzer calls retired: checks, 2026-12-10

PRG32-QT `development` at `99c4803`, aligned with riscv-prg32/PRG32#61 at `b9fea29` (ABI 1.18, hash `0x09996dc8`,
182 entries; #5 `prg32_buzzer_tone`, #7 `prg32_buzzer_play_notes` and #8 `prg32_buzzer_sample_u8` retired to the
firmware's `prg32_abi_retired_silent`; ABI 1.17 `0xfe1f7da3` kept compatible). The PR was not merged upstream when
checked; its CI passed on `b9fea29` (run 48491114208). Host: Apple M4 Max, macOS 26.

| Check | Result |
|---|---|
| Table: 182 entries, minor 18, hash `0x09996dc8`, compatible hashes 1.5 to 1.17 | `testAbi118Table` passes |
| A cartridge calls #5, #7 and #8 with a counting audio sink, firmware audio engine ON and OFF | `testRetiredBuzzerSilent`: no sound request reaches the sink. With `Runtime.cpp` as before this change the OFF build fails it (`sink.requests == 0`), so the test covers the change |

Builds and tests:

- Portable core, Release, AppleClang, `PRG32_SDK_DIR` = the PRG32 checkout (its `components/prg32_audio` is
  unchanged by PR #61), `PRG32QT_FIRMWARE_AUDIO` ON and OFF: CTest 5 of 5 each.
- macOS app, `QT_ROOT=/opt/homebrew scripts/build-macos.sh` (fresh build folder, SDK fetched at the pinned
  `PRG32_SDK_REVISION` `398299d`, whose audio engine PR #61 does not change): no compiler warnings, CTest 9 run,
  8 passed and `prg32qt_multiplayer` skipped (no server named).
- `clang-format --dry-run --Werror` 23.1.7 on the changed C++ files: pass.
- `scripts/check-docs.py`: pass.
- Not built here: Windows, Linux, Raspberry Pi OS, Android, Android TV, iOS and Apple TV (CI's matrix). The change is
  portable core code and documentation only.

Whole Store, Release headless runner (firmware audio ON), 900 frames, media verification and input sweep, one
shared package cache: [Accurate](store-accurate.txt) and [Unlimited](store-unlimited.txt) both `catalog=38
passed=36 skipped_nonportable=2 failed=0` (`space_invaders` and `terraforge` non-portable).

Against the ABI 1.17 Accurate record ([abi-1.17-debug-2026-12-07](../abi-1.17-debug-2026-12-07/store-accurate.txt)):
graphics counts are identical for every cartridge in both runs. The catalog lost `the-trerrote-connection` and moved
`overclocking-nerds` to 1.0.3. Four Store packages still call the retired buzzer, and their audit audio counts drop
by those calls: `frogger` (1 event to 0), `poing` (8 to 0), `wing_commander` (68 to 0) and `devicedemo` (22 to 19).
These counts are the requests `Runtime` passed to the headless audit sink. In the app with the firmware audio engine
(the default) `Runtime`'s sink is silent and `FirmwareAudio` already ignored #5, #7 and #8, so nothing audible
changes there. With `PRG32QT_FIRMWARE_AUDIO=OFF` these titles played buzzer tones before and are silent now. On the
firmware's QEMU they also lose their buzzer sound under ABI 1.18. They get sound back when rebuilt from PRG32 sources
that use `prg32_audio_note` (PR #61 migrates `frogger`, `wing_commander` and `devicedemo`) and republished to the Store.
No listening check was made.
