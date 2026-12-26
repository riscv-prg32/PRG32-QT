# ABI 1.20 to 1.22: checks, 2026-12-26

PRG32-QT aligned with PRG32 `development` `30bd4f2` (ABI 1.22, hash `0x28080967`, 202 entries; release v1.9.5 has the
same ABI). The one later commit at the time, `a82a465`, changes only documentation and evidence. Host: Apple Silicon,
macOS 26, Homebrew Qt.

| Check | Result |
|---|---|
| `prg32_abi.json` and `prg32_abi_hash.h` of the fetched SDK against `src/core/Runtime.h` | minor 22, 202 functions, the same hash, and all 18 compatible hashes |
| Engine sources this build compiles, `b5a0cfe` against `30bd4f2` | unchanged |
| Core CTest, Release with the firmware audio engine and Debug without it | 5 of 5 each |
| macOS app CTest | 10 run, 9 passed, `prg32qt_multiplayer` skipped without a server |
| `prg32qt_multiplayer` against a local PRG32 Multiplayer Server | passed |
| iOS device build, unsigned | succeeded |

## Probe cartridge

[console_probe.c](console_probe.c) was built with the SDK at `30bd4f2`, requiring read_key, key_modifiers, sd_files,
sd_carts, web and cart_icon.

- [In the app](probe-app.txt), with a separate home folder: HTTPS GET of `store:/api/games?limit=2` gave 200, 26,721
  bytes and the final address; `it.uniparthenope.pong` 1.0.0 was installed into the empty `cart7` (200); the first
  bytes of its icon are `89 PNG`; a second installation into `cart7` was refused with -8.
- [In the headless runner](probe-headless.txt), which has no network: both requests end with -4.

## Whole Store

Release headless runner, 900 frames, media verification and input sweep: [Accurate](store-accurate.txt) and
[Unlimited](store-unlimited.txt) both `catalog=41 passed=38 skipped_nonportable=3 failed=0`. Unlimited ran as four
parallel parts, whose totals are added. Not portable: `space_invaders` and `terraforge` (no ABI table) and PRG32-OS
1.4.0, which the Store offers only for `esp32c6`.

Against the [ABI 1.19 record](../abi-1.19-sd-files-2026-12-13/store-accurate.txt), every Accurate row of an unchanged
version is identical. Skipass Madness is 3.0.0 now (2.1.0 then); SpaceFall, The Nuthacker and PRG32-OS are new.
Unlimited follows the host's clock, and six titles differ by a few pixels, hashes or audio events.
