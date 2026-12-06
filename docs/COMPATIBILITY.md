# PRG32 Compatibility

PRG32-QT targets portable ABI-table PRG32 cartridges and follows the public PRG32 implementation as its behavioral parity baseline.

## Current target

- PRG2 package ABI major 1.
- RISC-V RV32IMAC guest code, including RV32A word atomics and compressed instructions.
- PRG32 ABI 1.16 (PRG32 SDK `development` `41769e3`), current hash `0x61cd4735`.
- Compatible hashes `0x006427c2`, `0x6be6e8d0`, `0x260f6136`, `0xb3845925`, `0x71b93e23`, `0x37657de4`, `0x0c8e97ea`, `0xa54883e7`, `0x544d8242`, `0x22f1daae`, `0xe9738f6c`, and `0x202d7587`.
- 181-entry ABI table: saves (#144-#150), the firmware engine's extended audio (#151-#178), `read_key` (#179), and
  `read_mouse` (#180, reporting no mouse on every target). Calls #140 to #143 read the left stick of a macOS game controller (GameController or USB
  HID) with the firmware's deadzone of 12; a resting stick, or no stick, derives the axes from the directions, as
  on a board without one. The other platform backends report no stick. Buttons C, D, L, and R are bits 7 to 10.
- Provided features exactly matching the implemented public PRG32 ABI: audio, multiplayer, metrics,
  audio-plus, tilemap, platformer, sprites, saves, read-key, and read-mouse; with the firmware audio engine also
  audio PCM16, buses, schedule, voices, MOD, long samples, extended MOD, mix, and handles.
- 320×200 indexed framebuffer with a 256-entry RGB565 palette.
- `AUD0` packaged audio.
- Device HTTP API for cartridge slots, upload/select, runtime/debug metadata, screenshots, performance, memory,
  and scores.
- DNS-SD device advertisement `_prg32._tcp.local.` with API contract `prg32-http-1`; this is distinct from the
  Cartridge Store's `_prg32store._tcp.local.` discovery ABI.
- Multiplayer ABI calls #32-#40 and #139 and the `prg32-multiplayer-1.0` protocol, against a PRG32 Multiplayer Server found by LAN discovery, typed in Settings, or the public `wss://multi.prg32.uniparthenope.it`.

Hardware-specific cartridges that bypass the portable ABI and depend directly on ESP32 peripherals are outside this host's compatibility target.

## Regression baseline

`tests/fixtures/Asteroids.prg32` and `tests/fixtures/Bach.prg32` are included as compatibility fixtures and must both initialize and execute repeated frames in CTest. `Bach` is particularly useful for exercising packaged audio metadata and audio ABI calls.

## Store compatibility

`scripts/store-smoke.py` enumerates the configured Store, downloads every offered portable cartridge, validates it, initializes the runtime, and executes frames. Store certification is separate from deterministic pull-request CI because it depends on external network availability.
