# ABI 1.19, microSD file calls: checks, 2026-12-13

PRG32-QT `abi-1.19-sd-files` from `development` `6b505ab`, aligned with PRG32 `development` `fd24a41` (ABI 1.19,
hash `0x23d9dda4`, 191 entries; the microSD file calls #182 `prg32_sd_available` to #190 `prg32_sd_list`, feature
`sd_files`, bit 23; ABI 1.18 `0x09996dc8` kept compatible). `PRG32_SDK_REVISION` is PRG32 `development` `c234566`,
which contains `fd24a41`. Host: Apple Silicon, macOS 26, Homebrew Qt.

| Check | Result |
|---|---|
| `prg32/abi/prg32_abi.json` and `prg32_abi_hash.h` at `c234566` against `src/core/Runtime.h` | minor 19, 191 functions, hash `0x23d9dda4`, 15 compatible hashes (`0x09996dc8` last); `testAbi119Table` passes |
| A cartridge calls #182 to #190 (open, read, write, seek, close, size, delete, list) | `testSdCallsWithoutCard`: #182 returns 0, the other eight `PRG32_SD_ERR_UNAVAILABLE` (-1), and the buffer handed to `prg32_sd_list()` keeps its marker word. Before this change the table had 182 entries, so the calls fell to `default` and #182 returned -1 |
| `git diff b5a0cfe c234566 -- <the engine files this build compiles>` | empty: only `audio_stress.c` and the new `prg32_heap.h` (P4 PSRAM) changed, neither built here |

Builds and tests:

- Portable core, Debug and Release, SDK fetched at `c234566`, `PRG32QT_FIRMWARE_AUDIO` ON and OFF: CTest 5 of 5 each.
- macOS app, `QT_ROOT=/opt/homebrew scripts/build-macos.sh` (fresh build folder): no compiler warnings, CTest 9 run,
  8 passed, `prg32qt_multiplayer` skipped (no server named).
- `clang-format` on the changed C++ files; `scripts/check-docs.py`: pass.
- Not built here: Windows, Linux, Raspberry Pi OS, Android, Android TV, iOS and Apple TV (CI's matrix). The change is
  portable core code and documentation only.

Whole Store, Release headless runner (firmware audio ON), 900 frames, media verification and input sweep, one shared
package cache: [Accurate](store-accurate.txt) and [Unlimited](store-unlimited.txt) both `catalog=38 passed=36
skipped_nonportable=2 failed=0` (`space_invaders` and `terraforge` non-portable). No Store title calls the microSD
functions yet.

Against the ABI 1.18 records ([abi-1.18-retire-buzzer-2026-12-10](../abi-1.18-retire-buzzer-2026-12-10/)): in
Accurate every cartridge has the same graphics counts. `devicedemo`, `frogger`, `poing` and `wing_commander` are
1.0.2 in the Store now (1.0.0 then), rebuilt without the buzzer, and their audit audio events are back (20, 1, 8 and
68). In Unlimited, `debris`, both `galleria2007` and `skipass-madness-after-christmas` differ by a few pixels or
hashes; a [second Unlimited run](store-unlimited-run2.txt) of the same build differs from the first in the same
titles (`debris` 7,765 then 7,813 pixels, the 1.18 value), so Unlimited's wall-clock pacing, not this change, moves
them. No listening check was made.
