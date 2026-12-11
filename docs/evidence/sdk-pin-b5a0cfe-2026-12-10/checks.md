# PRG32 SDK pin moved to `b5a0cfe` (2026-12-10)

PRG32-QT `align/prg32-b5a0cfe` from `development` `62e3a1f`. `PRG32_SDK_REVISION` moves from `398299d` to PRG32
`main` `b5a0cfe47a9a3d71643a63accfcc187a920b977f`, the firmware HEAD (equal to `development`), which contains the
ABI 1.18 merge `e763b3d` (riscv-prg32/PRG32#61). Every PRG32 commit after `e763b3d` touches only `evidence/`.

| Check | Result |
| --- | --- |
| `prg32/abi/prg32_abi.json` at `b5a0cfe` against `src/core/Runtime.h` | major 1, minor 18, 182 functions; hash `0x09996dc8` and the 14 compatible hashes equal `CurrentAbiHash` and `CompatibleAbiHashes` |
| `git diff 398299d b5a0cfe -- components/prg32_audio` | empty: the fetched audio engine is byte-identical |
| Fresh core build, Release, SDK fetched at `b5a0cfe` | CTest 5 of 5 |
| `scripts/build-macos.sh`, fresh build directory, Homebrew Qt | CTest 9 run, 8 passed, `prg32qt_multiplayer` skipped (no server named) |
| `scripts/store-smoke.py --frames 900`, Accurate, media verification and input sweep | `catalog=38 passed=36 skipped_nonportable=2 failed=0` (`space_invaders`, `terraforge`); the ABI 1.18 rebuilds `devicedemo`, `frogger`, `poing`, `wing_commander` 1.0.2 pass; full rows in `store-accurate.txt` |
| `clang-format` | no C++ source changed |
| `scripts/check-docs.py` | pass |

Not run: Unlimited mode, the other seven platform builds (left to CI), a listening check (the engine is unchanged).
