# PRG32 Compatibility

PRG32-QT targets portable ABI-table PRG32 cartridges and follows the public PRG32 implementation as its behavioral parity baseline.

## Current target

- PRG2 package ABI major 1.
- RISC-V RV32IMAC guest code, including RV32A word atomics and compressed instructions.
- PRG32 ABI 1.19, current hash `0x23d9dda4`.
- Compatible hashes, in the firmware's `prg32_abi_hash.h` order: `0x006427c2`, `0x6be6e8d0`, `0x260f6136`,
  `0xb3845925`, `0x71b93e23` (ABI 1.8), `0x37657de4` (1.9), `0x0c8e97ea` (1.10), `0xa54883e7` (1.11), `0x544d8242`
  (1.12), `0x22f1daae` (1.13), `0xe9738f6c` (1.14), `0x202d7587` (1.15), `0x61cd4735` (1.16), `0xfe1f7da3`
  (1.17), and `0x09996dc8` (1.18).
- Retired buzzer calls (ABI 1.18): #5 `prg32_buzzer_tone`, #7 `prg32_buzzer_play_notes` and #8
  `prg32_buzzer_sample_u8` keep their slots and do nothing, as the firmware's `prg32_abi_retired_silent`: no sound and
  no delay. Cartridges built before 1.18 that call them still load and run; new PRG32 source cannot call them.
- 191-entry ABI table. Calls #140 to #143 read the left stick of a macOS game controller (GameController or USB
  HID) with the firmware's deadzone of 12; a resting stick, or no stick, derives the axes from the directions, as
  on a board without one. The other platform backends report no stick. Buttons C, D, L, and R are bits 7 to 10.
- Provided features exactly matching the implemented public PRG32 ABI: audio, multiplayer, metrics,
  audio-plus, tilemap, platformer, sprites, saves (`1 << 9`), read_key (`1 << 19`), save_min_interval
  (`1 << 21`, no new table entry), and sd_files (`1 << 23`). With the firmware audio
  engine (`PRG32QT_FIRMWARE_AUDIO`, the default) also audio_pcm16 to audio_handles (`1 << 10` to `1 << 18`): calls
  #151 to #178 run on the engine of PRG32 SDK `main` at `PRG32_SDK_REVISION` (`c234566` on `development`, ABI 1.19). read_mouse (#180) is installed so the
  table has the ABI 1.19 layout, but its feature bit is not set: a cartridge that requires it is refused at load,
  and a call returns a zeroed record and 0 (no mouse). Without the firmware audio engine, #151 to #178 are
  installed the same way: 0 for counts and the clock, `0xffffffff` from `prg32_audio_mod_position()`, and `-1`
  from the calls that report a refusal.
- Saves (calls #144 to #150): the firmware's limits (slots 0 to 8, 16 KiB a save, 64 KiB stored per application,
  64 saves and 262,112 stored bytes in all), errors, and `.prg32sav` containers. An application is named as the
  console names it: the top-level `id` of the META block, otherwise `name:` and the header name. Each save is one
  file under `PRG32Saves/` in the per-user app data folder, replaced atomically; the timestamp is 0, as on the
  firmware. As since PRG32 Phase F increments 11 and 12, a write or import equal to the stored save stores nothing
  and keeps its sequence, and a cartridge's changed write of a slot within 1000 ms of that slot's last write
  returns `PRG32_SAVE_ERR_BUSY` (-8). The minimum interval starts again when the app starts.
- Debug output (call #181, ABI 1.17, `core`, no feature bit): `prg32_debug(const char *format, ...)` formats like
  C `printf()`, reading the variadic words as an RV32 ILP32 caller passes them (a1 to a7, then the stack; 64-bit
  values in an even-aligned pair; a `long double` by reference), and cuts a line longer than 255 bytes to 252 bytes
  and `...`, as the firmware's 256-byte buffer does. `prg32_debug(NULL)` prints nothing. The firmware writes the
  line to the serial console after the tag `prg32_cartridge_debug`; `prg32qt-headless` writes
  `prg32_cartridge_debug: <line>` to standard error and the app writes it to Qt's message log (the terminal on
  desktops, logcat on Android, the unified log on iOS and tvOS). `%n` stores the count in guest memory; a conversion
  the C standard does not define is printed as written.
- microSD files (calls #182 to #190, ABI 1.19, `sd_files`): this host has no card, so `prg32_sd_available()` returns
  0 and `prg32_sd_open`, `_read`, `_write`, `_seek`, `_close`, `_size`, `_delete` and `_list` return
  `PRG32_SD_ERR_UNAVAILABLE` (-1) without touching guest memory, as the firmware does on a board without a card slot
  (ESP32-C6, QEMU). Only the ESP32-P4 has a card.
- Typed keys (call #179): up to 32 characters wait, typed by the device protocol's TYPE message, by
  `POST /api/type` with the same rules, and by a physical keyboard in the player, which also presses the buttons
  its keys map to; keys typed before a cartridge loads are dropped. Touch controls press buttons only.
- Input rules of PRG32 Phase E: the cartridge sees one input snapshot per frame, after LEFT with RIGHT and UP with
  DOWN cancel (`prg32_input_cancel_opposing()`), and a KEY press stays down until its hold has passed and two frames
  have read it.
- 320×200 indexed framebuffer with a 256-entry RGB565 palette.
- `AUD0` packaged audio.
- Device protocol `prg32-io-1.0` on loopback port 8081 with the HELLO capabilities `upload`, `run`, `debug`,
  `performance`, `keys`, `saves` and `type`: the firmware's upload, RUN, KEY, TYPE, SAVE_LIST, SAVE_EXPORT,
  SAVE_IMPORT and SAVE_DELETE messages, with its replies and error texts. HELLO `runtime` adds `uptime_ms` (since
  the listener started) and `reset_reason` (always `UNKNOWN` on a host). The first SAVE_LIST page has `store` with
  `appends`, `failures`, `skipped`, `busy`, `compactions` (always 0) and `dirty` (always false); the firmware's flash
  bank fields (`bank`, `generation`, `bank_size`, `bank_end`, `mounts`, `formats` and the timings) are absent,
  because a host keeps one file per save.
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
