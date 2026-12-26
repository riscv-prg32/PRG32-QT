# PRG32 Compatibility

PRG32-QT targets portable ABI-table PRG32 cartridges and follows the public PRG32 implementation as its behavioral parity baseline.

## Current target

- PRG2 package ABI major 1.
- RISC-V RV32IMAC guest code, including RV32A word atomics and compressed instructions.
- PRG32 ABI 1.22, current hash `0x28080967`.
- Compatible hashes, in the firmware's `prg32_abi_hash.h` order: `0x006427c2`, `0x6be6e8d0`, `0x260f6136`,
  `0xb3845925`, `0x71b93e23` (ABI 1.8), `0x37657de4` (1.9), `0x0c8e97ea` (1.10), `0xa54883e7` (1.11), `0x544d8242`
  (1.12), `0x22f1daae` (1.13), `0xe9738f6c` (1.14), `0x202d7587` (1.15), `0x61cd4735` (1.16), `0xfe1f7da3`
  (1.17), `0x09996dc8` (1.18), `0x23d9dda4` (1.19), `0x5aa3dfdd` (1.20), and `0xe87fa0c4` (1.21).
- Retired buzzer calls (ABI 1.18): #5 `prg32_buzzer_tone`, #7 `prg32_buzzer_play_notes` and #8
  `prg32_buzzer_sample_u8` keep their slots and do nothing, as the firmware's `prg32_abi_retired_silent`: no sound and
  no delay. Cartridges built before 1.18 that call them still load and run; new PRG32 source cannot call them.
- 202-entry ABI table. Calls #140 to #143 read the left stick of a macOS game controller (GameController or USB
  HID) with the firmware's deadzone of 12; a resting stick, or no stick, derives the axes from the directions, as
  on a board without one. The other platform backends report no stick. Buttons C, D, L, and R are bits 7 to 10.
- Provided features exactly matching the implemented public PRG32 ABI: audio, multiplayer, metrics,
  audio-plus, tilemap, platformer, sprites, saves (`1 << 9`), read_key (`1 << 19`), read_mouse (`1 << 20`), save_min_interval
  (`1 << 21`, no new table entry), sd_files (`1 << 23`), key_modifiers (`1 << 24`, no new table entry), sd_carts
  (`1 << 25`), web (`1 << 26`), and cart_icon (`1 << 27`). With the firmware audio
  engine (`PRG32QT_FIRMWARE_AUDIO`, the default) also audio_pcm16 to audio_handles (`1 << 10` to `1 << 18`): calls
  #151 to #178 run on the engine of PRG32 SDK `development` at `PRG32_SDK_REVISION` (`30bd4f2`, ABI 1.22). Without the
  firmware audio engine, #151 to #178 are installed but not advertised, so a cartridge that requires them is refused
  at load, and they answer 0 for counts and the clock, `0xffffffff` from `prg32_audio_mod_position()`, and `-1`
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
- microSD end of file and cartridges (#191 `prg32_sd_eof`, ABI 1.20; #192 `prg32_cart_card_list` and #193
  `prg32_cart_card_run`, ABI 1.21, `sd_carts`): `PRG32_SD_ERR_UNAVAILABLE` (-1), for the same reason.
- Web requests (#194 to #199, ABI 1.21, `web`): one background HTTP or HTTPS GET at a time, with the firmware's
  limits: addresses of at most 255 printable characters, five redirects, 8 s without data, and a 256 KB body (the
  limit of a console with PSRAM; an ESP32-C6 keeps 48 KB). `store:/path` names the Cartridge Store chosen in
  Settings. HTTPS certificates are checked against the system's trust store, and no cookie or credential is sent or
  kept. As on the console, a cartridge can reach any address this device can, the local network included.
- Store installation (#200 `prg32_store_install`): downloads a game into an empty slot, `cart0` to `cart7`, after
  the loader's own checks. It takes the first variant the Store has of `qt`, `qemu`, `esp32c6` and `ios`. A used slot
  and the microSD card (`PRG32_STORE_TO_CARD`) give `PRG32_WEB_ERR_SLOT`.
- Icons (#201 `prg32_cart_icon_read`, ABI 1.22, `cart_icon`): the PNG or JPEG of the ICON block of the package in
  slot 0 to 7, as packaged.
- Cartridge slots (#41 to #46): `cart0` to `cart7`, the files the device protocol, `/api/games` and Store
  installation write. `prg32_cart_get_slot_info()` fills the 68-byte `prg32_cart_info_t` from the stored header;
  `loaded` is set for the slot the running cartridge was started from. `prg32_cart_select_slot()` and `_select_default()`
  return at once, and the switch happens when the cartridge's update returns, without another draw. An empty slot
  gives -1. As on the console, a stored cartridge that cannot run here is accepted by the call and then refused, and
  the caller goes on. The default slot is kept in the app's settings; the app starts it only on
  the restart below, not when it opens.
- Restart: A+B+DOWN held for 2 seconds, from any input source, with the timing of `prg32_input_long_press()`. The
  default slot starts, as on firmware built to start it. Without a default, the console opens its Setup menu, which
  lists the cartridges; Setup here has no such list, so the app first goes back to the slot whose cartridge started
  the running one, and opens Setup (with the game paused) when there is none.
- Mouse (#180, `read_mouse`): movement of the pointer over the game picture since the last call, one count per game
  pixel (+x right, +y down), wheel notches, and the left, right, middle, back and forward buttons. A button pressed
  and released between two calls is reported once. Desktops always report a mouse; phones, tablets and TVs report one
  after its first movement over the picture, and never for a finger. Two differences from a USB mouse on the console:
  the mouse does not also move the axes or press buttons A, B, SELECT, L and R, and when the pointer leaves the
  picture the cartridge gets 1000 counts towards that side, which brings a drifted on-screen pointer back in step.
- Network text (#28, #29): the device's IPv4 address, or `-` without one, and an empty network name; never NULL.
- Typed keys (call #179): up to 32 characters wait, typed by the device protocol's TYPE message, by
  `POST /api/type` with the same rules, and by a physical keyboard in the player, which also presses the buttons
  its keys map to; keys typed before a cartridge loads are dropped. Touch controls press buttons only.
  Since ABI 1.20 a key typed on a physical keyboard with Ctrl or Alt carries `PRG32_KEY_MOD_CTRL` (`0x0100`) or
  `PRG32_KEY_MOD_ALT` (`0x0200`); on macOS these are the Control and Option keys, and Command adds nothing. A
  character that Option or AltGr composes, such as `@` on an Italian keyboard, is typed without modifiers. TYPE adds
  none.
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
