# Changelog

All notable changes to PRG32-QT will be documented here. The project follows Semantic Versioning once compatibility guarantees are established.

## [Unreleased]

- A+B+DOWN held for 2 seconds restarts, as on the console, from the keyboard (Z, X and Down), a controller, the touch
  controls or remote keys. It starts the default cartridge; without one, it goes back to the cartridge that started
  this one, such as PRG32-OS, and otherwise opens Setup. It did nothing before.
- Mouse for cartridges: `prg32_read_mouse()` (#180, ABI 1.16) reads the pointer over the game picture, and
  `read_mouse` (bit 20) is advertised, so cartridges that require it load. Movement is in game pixels; five buttons
  and the wheel are reported, and a click between two frames is not lost. The host pointer is hidden over the picture
  while a cartridge reads the mouse, and leaving the picture pushes the cartridge's pointer to that side.
- Cartridge slots for cartridges: calls #41 to #46 list the headers of `cart0` to `cart7`, keep a default slot and
  start another slot once the running call has returned. They answered with fixed values before. PRG32-OS 1.4 now
  runs and starts the stored cartridges.
- `prg32_wifi_current_ip()` (#28) and `prg32_wifi_current_ssid()` (#29) return text instead of NULL: the device's
  address, or `-` without a network, and an empty name. A cartridge that printed its address stopped with
  "load outside memory".
- A cartridge this host cannot run (not portable, another ABI, missing features) no longer stops the one that is
  running.
- `prg32qt-headless --mouse frame:dx,dy,wheel,buttons` scripts the mouse. New CTest `prg32qt_mouse_input`.
- PRG32 ABI 1.22 (hash `0x28080967`, 202 entries; PRG32 `development` `30bd4f2`, release v1.9.5). ABI 1.19 to 1.21
  cartridges (`0x23d9dda4`, `0x5aa3dfdd`, `0xe87fa0c4`) stay accepted; `cart_abi_minor` becomes 22. New for cartridges:
  - Ctrl and Alt in the high byte of a key typed on a physical keyboard (ABI 1.20, `key_modifiers`, bit 24).
  - Background web requests, `prg32_web_get()` (#194) to `prg32_web_close()` (#199), and `prg32_store_install()`
    (#200) into an empty slot (ABI 1.21, `web`, bit 26). The headless runner has no network and answers
    `PRG32_WEB_ERR_CONNECT`.
  - `prg32_cart_icon_read()` (#201), the icon packaged with a stored cartridge (ABI 1.22, `cart_icon`, bit 27).
  - `prg32_sd_eof()` (#191), `prg32_cart_card_list()` (#192) and `prg32_cart_card_run()` (#193, `sd_carts`, bit 25)
    answer `PRG32_SD_ERR_UNAVAILABLE`: this host has no card.
- `PRG32_SDK_REVISION` moves to PRG32 `development` `30bd4f2`. The engine sources this build compiles are unchanged
  since `b5a0cfe`.
- New CTest `prg32qt_console_service`: web requests, Store installation and icons against a loopback HTTP server.
- PRG32 ABI 1.19 (hash `0x23d9dda4`, 191 entries; PRG32 `development` `fd24a41`). The microSD file calls #182
  `prg32_sd_available` to #190 `prg32_sd_list` are installed and the `sd_files` feature (bit 23) is announced, as the
  firmware does on every target. This host has no card: `prg32_sd_available()` returns 0 and the other eight calls
  return `PRG32_SD_ERR_UNAVAILABLE` (-1), the answers of a console without a card slot. ABI 1.18 cartridges
  (`0x09996dc8`) stay accepted; `cart_abi_minor` becomes 19. New CTest case `testSdCallsWithoutCard`.
- `PRG32_SDK_REVISION` moves to PRG32 `development` `c234566` (ABI 1.19). Since `b5a0cfe` the SDK's
  `components/prg32_audio` changed only `audio_stress.c` and added `prg32_heap.h` (P4 PSRAM), neither built here: the
  engine sources this build compiles are byte-identical.

- `scripts/build-macos.sh` now looks for Homebrew Qt 6 (through `brew --prefix`) before the Qt 6.8.3 kit in
  `$HOME/Qt`, which fails to link with the Xcode 26 and later SDKs (`framework 'AGL' not found`). `QT_ROOT` and a kit named
  by the environment (`CMAKE_PREFIX_PATH`, `Qt6_DIR`, `QT_ROOT_DIR`) still come first, so CI is unchanged. The
  script prints the kit it chose.

- PRG32 ABI 1.18 (hash `0x09996dc8`, 182 entries; riscv-prg32/PRG32#61). The buzzer calls #5
  `prg32_buzzer_tone`, #7 `prg32_buzzer_play_notes` and #8 `prg32_buzzer_sample_u8` are retired: their slots stay,
  and like the firmware's `prg32_abi_retired_silent` they do nothing. The firmware audio engine already ignored
  them; the build without it (`PRG32QT_FIRMWARE_AUDIO=OFF`) no longer plays a tone or PCM or pulses the LED for
  them. ABI 1.17 cartridges (`0xfe1f7da3`) stay accepted, and `cart_abi_minor` becomes 18 with an unchanged feature
  mask. New CTest case `testRetiredBuzzerSilent`.
- `PRG32_SDK_REVISION` moves to PRG32 `main` `b5a0cfe` (ABI 1.18, PR #61 merge `e763b3d`), so the fetched SDK is
  the firmware revision whose ABI table the runtime installs. The firmware audio engine (`components/prg32_audio`)
  is byte-identical to `398299d`; behavior is unchanged.
- The platform build scripts configure with `-U PRG32_SDK_REVISION`, so an existing build tree follows a new pin
  instead of keeping the cached revision (a `build-macos/` cached at `5d2e650` failed to configure). An explicit
  `-DPRG32_SDK_REVISION` passed to the Linux, Raspberry Pi OS and Windows scripts still applies.

- Crackling sound on slow devices fixed (Pompeii on an iPhone 12, whose frames take 40 to 50 ms). The app now keeps
  the firmware audio engine 120 ms ahead of a wall clock (`FirmwareAudio::advanceTo()`), as the console's audio
  task mixes on its own clock, instead of rendering only 33 ms per finished frame. The audio device buffer grows
  from 2048 frames to 250 ms, and the device is given only queued sound while the engine streams, because Qt
  refills it from the GUI thread that a heavy frame blocks. On the iPhone, Pompeii went from about 0.75 s of
  silence in its first 7 s (and gaps every few seconds) to no underrun and no drop in 50 s. The headless runner
  is unchanged and stays deterministic.
- `/api/runtime` reports `diag.frame_us`, `diag.fps` and an `audio_output` object with the output queue,
  drop and underrun counters.

- PRG32 ABI 1.17 (hash `0xfe1f7da3`, 182 entries; PRG32 `development` `398299d`, PR #60). Index 181 is
  `prg32_debug(const char *format, ...)`, a `core` entry without a feature bit: the host formats the line like C
  `printf()` from the RV32 ILP32 variadic arguments, cuts a line over 255 bytes to 252 bytes and `...` as the
  firmware does, ignores `prg32_debug(NULL)`, and writes `prg32_cartridge_debug: <line>` to standard error
  (`prg32qt-headless`) or to Qt's message log (the app). ABI 1.16 cartridges (`0x61cd4735`) stay accepted, and
  `cart_abi_minor` becomes 17 with an unchanged feature mask. `Runtime::setDebugLineCallback()` receives the lines.
- `PRG32_SDK_REVISION` moves to `398299d`; the firmware audio engine is unchanged since `d57c705`.
- New CTest `prg32qt_debug_probe` runs `tests/fixtures/DebugProbe.prg32`, PRG32's own `prg32_debug()` probe built at
  that revision, and requires the lines the firmware printed on QEMU.

- `PRG32_SDK_REVISION` moves to `development` `d57c705` (Bluetooth removed, the asynchronous display flush and the
  free-heap targets are firmware-only and change nothing here). The firmware audio engine of that revision performs
  the MOD effect EFx, which inverts a sample's loop bytes in a RAM copy (PRG32 Phase D increment 19), so the feature
  bit `PRG32_FEATURE_AUDIO_MOD_INVERT_LOOP` (`1 << 22`) is provided with the engine. ABI 1.16 and its hash are
  unchanged; `cart_abi_features` becomes `0x6fffdd` with the firmware audio engine.

- The per-call instruction budget is now 100 million for `init`, `update` and `draw` (was 20 million for `init`
  and 10 million for `update` and `draw`), named `Runtime::InitInstructionBudget` and
  `Runtime::CallInstructionBudget`. Pompeii 2.2.0 retires up to 9.6 million instructions in one update plus draw
  and exceeded the 10 million limit in play on PRG32-iOS, which shared it. The console and the ABI define no such
  limit, so the budget only detects a hung cartridge. The debugger's resume budget is unchanged.
- Saves follow PRG32 Phase F increments 11 and 12 (firmware `development` `2c75b69`): a write or import equal to the
  stored save stores nothing and keeps its sequence; a cartridge's changed write of a slot less than 1000 ms after
  that slot's last write returns the new error `PRG32_SAVE_ERR_BUSY` (-8) and stores nothing. The feature bit
  `PRG32_FEATURE_SAVE_MIN_INTERVAL` (`1 << 21`) is provided; ABI 1.16 and its hash are unchanged, so
  `cart_abi_features` becomes `0x2fffdd` with the firmware audio engine.
- Device protocol: the first SAVE_LIST page has `store` (`appends`, `failures`, `skipped`, `busy`, and `compactions`
  0 and `dirty` false; no flash bank fields on a host), and HELLO `runtime` has `uptime_ms` and `reset_reason`
  (`UNKNOWN`).
- The save files moved from `AppController` into `SaveFiles` (`src/qt/SaveFiles.*`), with its own test
  (`prg32qt_save_files`); `prg32qt-headless --save-dir` now replaces a file through a temporary file and a rename.
- `save-matrix` from PRG32 passes every directed transfer between PRG32-Qt and the QEMU ESP32-C3 machine
  ([evidence](docs/evidence/phase-f-saves-2026-12-07/checks.md)).

- PRG32 ABI 1.16 (hash `0x61cd4735`, 181 entries; Phase E input trace). The loader accepts every hash of the
  firmware's `prg32_abi_hash.h`, from ABI 1.5 to 1.15. Two features are new: **saves** (ABI 1.9, calls #144 to #150,
  `1 << 9`) and **read_key** (ABI 1.16, `prg32_read_key()` #179, `1 << 19`). `prg32_read_mouse()` (#180) is installed with a neutral
  result but not advertised, so a cartridge that requires it is still refused.
- The audio calls of ABI 1.10 to 1.15 (#151 to #178) run on the firmware's own engine (PRG32 SDK `development`
  `41769e3`): MOD and extended MOD playback, voice handles, buses, scheduled events and mix modes, with features
  `1 << 10` to `1 << 18` advertised. `audio.c`, FreeRTOS code in that revision, is replaced by a host port, as the
  SDK's golden audio harness does. Without `PRG32QT_FIRMWARE_AUDIO` the calls keep their neutral results and their
  features stay unadvertised.
- Typed text for `prg32_read_key()` also comes from `POST /api/type` (the TYPE message's rules and replies) and
  from the player's physical keyboard; `prg32qt-headless --type` types before init, and `--save-dir` keeps saves
  in a folder between runs.
- Saves follow the firmware's limits, errors and `.prg32sav` containers. Each save is kept as its own file under
  `PRG32Saves/` in the app data folder. An application is named as the console names it: META `id`, or `name:`
  and the header name. The headless runner gives each run an empty store in memory.
- Device protocol: HELLO lists `saves` and `type`, and the server accepts TYPE (0x12), SAVE_LIST, SAVE_EXPORT,
  SAVE_IMPORT and SAVE_DELETE with the firmware's replies and error texts. So
  `python3 -m prg32 qemu input-trace --port socket://127.0.0.1:8081` from PRG32 gives the trace of the firmware
  targets.
- Input rules of PRG32 Phase E: LEFT with RIGHT and UP with DOWN cancel before the cartridge reads the frame's
  snapshot (`prg32_input_cancel_opposing()`). A KEY press stays down until its hold has passed and two frames have
  read it. Before, both directions of a pair reached `prg32_input_read()`, and a short press could be read in only
  one frame.
- `tests/io_protocol_check.py` checks TYPE and the save messages, and takes `--slot`.
- Faster interpreter and renderer, with identical output on every Store cartridge: one bounds check per memory
  access, one 32-bit fetch per instruction, and nearest-palette lookups cached per palette generation (Moana's
  frame time drops from 13.3 ms to 0.8 ms). `prg32qt-headless` prints a `PERF` line.
- Fix C.JALR with `rs1 = ra`: the jump target is read before `ra` is written.
- `PRG32_SDK_REVISION` moves to `development` `41769e3`.

- `/api/runtime` reports `multiplayer`: the server in use, whether it was found on the local network, the local
  server setting, the player ID (0 until admitted) and the live peer count.
- `--cartridge` accepts a path relative to the app's Documents folder, and a cartridge given at launch opens the
  player after the splash screen. On iOS a cartridge copied there with `devicectl` can be started without touching
  the device.

- Align with PRG32 SDK `main` (`5d2e650`; the cartridge ABI is unchanged at 1.8). Multiplayer now chooses its
  server as the firmware does: a server found on the local network by LAN discovery (UDP 8082), then the address
  typed in Settings, then the public `wss://multi.prg32.uniparthenope.it` after 10 s of finding nothing. The old
  default, the Store's `/api/multiplayer`, is not a WebSocket relay (it answers an upgrade with `200`), so with an
  empty Settings field no room could be joined. Settings gains **Use a local server first** and shows the server in
  use; a bare host typed there gets port 8081, and an invalid address is refused.
- Store downloads request the catalog's `latest_version`, read before `version` as the firmware's store setup
  reads it; the catalog sends no `version`, so the request had no version at all.
- `prg32qt_multiplayer_check` gains `discover` (consoles find the server themselves), `--keys` taps to reach a
  cartridge's online lobby, `--dump`, and `--wire` (CTest `prg32qt_multiplayer_wire`: address normalization and
  discovery parsing against the firmware's cases). `scripts/store-multiplayer.py` runs every multiplayer
  cartridge in the Store on several consoles.
- `PRG32_SDK_REVISION` moves to `5d2e650`.

- Align with PRG32 SDK `main` (`1fa8474`, ABI 1.8): a controller's left stick now drives the analog calls
  (#140 to #143) on macOS, through Apple GameController pads and generic USB HID joysticks, with the firmware's
  deadzone of 12 and its rule that a resting stick lets the directions steer. Without a stick the calls behave as
  before.
- ABI #3 `input_read_menu` keeps only `PRG32_INPUT_BUTTONS_MASK` (`0x7ff`), as `prg32_input.c` does.
- Refuse a portable cartridge whose ABI hash is 0, as `prg32_cart.c` does; only the current and compatible hashes load.
- Device protocol, as `prg32_usb_protocol.c`: `UPLOAD_BEGIN` needs `name`, `crc32`, a known `command`, and exactly
  `cart0` to `cart7`; `UPLOAD_DATA` refuses empty chunks and chunks over 4096 bytes, and acknowledges a resent chunk
  that ends where the data ends; `UPLOAD_END` without an upload, and `RUN` during an upload or without a slot, are
  refused with the firmware's messages; `RUN` answers `cartridge selected`. An upload is abandoned when its host
  disconnects or sends nothing for 10 s; before, a vanished host left KEY and RUN refused until restart.
- Add `prg32qt_multiplayer_check` (CTest `prg32qt_multiplayer`, skipped unless `PRG32QT_MULTIPLAYER_URL` names a
  server): several runtimes play the Poing Wall through a real PRG32 Multiplayer Server. Add
  `tests/io_protocol_check.py` for the device protocol of a running app.

- Render cartridge sound with the PRG32 firmware's own audio engine (`components/prg32_audio`): 8 voices, ADSR
  envelopes, the synth and filter, samples, the tracker, and the stereo mix. On by default through
  `PRG32QT_FIRMWARE_AUDIO`; `OFF` keeps the older float mixer, which has no ADSR and is not an audio reference.
- The default build now needs the PRG32 SDK sources: CMake fetches the pinned `PRG32_SDK_REVISION` during configure,
  so an offline build must set `PRG32_SDK_DIR` or turn the option off.
- ABI #5, #7, and #8 (the obsolete buzzer calls) stay silent with the firmware engine and are counted, as on the console.
- Add `prg32qt-headless --audio-wav` and an `AUDIO engine=prg32-firmware pcm_fnv1a=` result line.
- Align with firmware ABI 1.8: accept hash `0x71b93e23` and its compatible hashes, install the 144-entry table, and
  implement the local player ID (#139) and the analog calls (#140 to #143, with no stick on Qt hosts).
- Add buttons C, D, L, and R (bits 7 to 10) on keyboard (C, V, Q, E), controllers, and touch.
- Fix ABI #2: player 2 reads nothing and any other value reads the local buttons. Player 1 used to read zero, and
  the new buttons would have appeared as a remote player's input.
- Implement `prg32-multiplayer-1.0`: identity in `join`, admission through `welcome`, reconnection with backoff and
  jitter, policy errors, stale-snapshot rejection, and stable peer order. Add a multiplayer server address setting.
- Fix peer `last_seen_ms`, which used a different clock from `prg32_ticks_ms()`, so OutBun never counted peers as
  ready. Publish at the protocol's 20 snapshots per second at 30 frames per second, instead of 15.
- Device protocol: eight slots and 128 KiB cartridges, as the firmware; HELLO `firmware`, `target`, `slots`,
  `max_chunk`, `max_payload`, and `keys`; the KEY message; repeated-chunk handling; `received`/`total` replies; and
  `Wi-Fi is not available in this build` for the Wi-Fi messages. A `run` or `debug` request now opens the player.
- Add the loopback-only `prg32-io-1.0` development listener with automatic
  cartridge upload progress, store/run/debug actions, and performance-result
  retrieval for offline SDK workflows.
- Paint undefined playfield tiles with the firmware's zero tile (black foreground and background) instead of
  leaving stale pixels, so a cell switched back to a never-defined tile (ABI calls #85/#93) clears as it does
  on hardware. Transparent tile zero on layer 1 is unchanged.
- Keep `assert` checks active in the core test suite under Release builds; CI previously compiled them, and
  the calls inside them, away.
- Retry transient Store failures (HTTP 429/5xx and network errors) with backoff in `scripts/store-smoke.py`,
  fall back to a system CA bundle when Python has no default trust store, and add `--cache-dir` so accurate
  and Unlimited certification runs reuse the same downloaded packages.

## [0.4.1] - 2026-10-04

- Reject fully clipped extreme rectangle geometry without signed overflow in RGB565 and indexed ABI drawing
  calls.
- Retry Android NDK installation in CI and release builds after removing an incomplete package directory, so a
  truncated SDK archive download does not fail the Android or Android TV build permanently.

## [0.4.0] - 2026-10-01

- Add an optional desktop RV32IMAC debugger with a live, syntax-highlighted disassembly view, integer
  registers, bounded memory inspection, and pause/single-instruction-step/resume controls. The same debugger
  state and commands are available through `GET` and `POST /api/debug` for SDK and Python clients.
- Add one-click disassembly navigation to the cartridge `init`, `update`, and `draw` entry points, plus a PC
  button for returning to live instruction-following mode.
- Add persistent debugger playback rates from 0.01x slow motion through 4x fast forward, controllable from the
  debugger panel or the device HTTP API.
- Add guest-address instruction breakpoints that pause before execution, with UI toggle controls, disassembly
  markers, and shared HTTP debugger API state and commands.
- Add an IDE-style disassembly gutter: clicking beside any instruction address independently adds or removes
  that breakpoint, with every active breakpoint rendered as a filled red circle.
- Make Escape return from the desktop player/debugger to Setup, and add an accessible frame-advance transport
  button that executes exactly one guest instruction and remains paused.
- Add a bug-icon execution toggle beside the debugger transport: enabled uses instruction-level debugging and
  breakpoints; disabled runs normal cartridge frames while retaining the debugger screen. Add live input-mask,
  stereo waveform, and real-time execution telemetry below the virtual device.
- Extend the landscape telemetry frame across the full player container instead of limiting it to the central
  game-screen column.
- Make the persistent, default-off Settings option the single debug-mode selector. Run Cartridge now starts
  with the debugger visible and running when enabled, preserving game controls, and runs normally when disabled;
  redundant debugger launch buttons were removed.
- Improve debugger readability with a strong CURRENT-instruction highlight, platform-native monospace code and
  value fonts, and an always-visible playback multiplier plus effective milliseconds-per-frame readout.
- Make Init, Update, Draw, and PC mutually exclusive disassembly views, and distinguish the selected view from
  the highlighted current execution position.
- Execute debug playback in bounded instruction slices so the highlighted PC and register values visibly change
  in real time, while continuously refreshing the selected hexadecimal/ASCII memory range. Only the active
  instruction is visually distinguished; surrounding code remains unlabelled.
- Replace the debugger's textual Pause/Resume control with an accessible video-style transport toggle while
  retaining the existing playback-rate selector.
- Advertise the HTTP device API as `_prg32._tcp.local.` with Bonjour/mDNS metadata so PRG32 SDK tooling can
  discover PRG32-QT for cartridge deployment, execution, and debugging without a manually entered IP address.
- Report the available guest RAM and default load address before a cartridge is loaded so the SDK can validate
  and perform an initial network deployment.
- Reject out-of-range RV32 halfword and word stores before writing any guest-memory bytes, preventing partial
  memory corruption when a store crosses the cartridge-memory boundary.

## [0.3.3] - 2026-09-27

- Bundled the pinned OpenSSL 3 runtime in Android and Android TV APKs so HTTPS Cartridge Store requests work
  on devices that do not provide a compatible OpenSSL library, and report pre-HTTP network failures clearly.
- Made the macOS build helper discard stale deployed frameworks and cached Qt package locations before
  rebuilding, preventing startup crashes caused by loading plugins and frameworks from different Qt kits.

## [0.3.2] - 2026-09-26

- Aligned with upstream PRG32 commit `687251f7a09720e474d5c97fabdf2844271c7963`: the default Store now uses
  `https://store.prg32.uniparthenope.it/`, the player uses the refreshed canonical logo and title, procedural
  synth IDs use the documented waveform/pulse/cutoff/resonance bit layout, and tracker delta-0 events execute
  in one tick with the firmware's 256-event malformed-loop guard. The cartridge ABI remains 1.6.
- Added a dependency-complete Windows installer built from `windeployqt` output, its matching MinGW runtime,
  and NSIS. Release
  macOS DMGs continue to use `macdeployqt` for both Apple Silicon and Intel, while Android and Android TV are
  published as APKs.
- Expanded performance selection to Accurate (default), 30 FPS Optimal, and Unlimited modes, retaining
  deterministic ESP32-C6-oriented cartridge timing only in Accurate mode.
- Added persistent, cross-platform firmware-style top and bottom status bars. They are off by default, preserve
  the 320×200 cartridge viewport, and remain hidden in game-only fullscreen presentation.

- Added default, persistent ESP32-C6 Accurate performance emulation with deterministic RV32IMAC instruction
  classes, PRG32 ABI work charges, coherent cycle/time/instret counters, 160 MHz virtual timing, 33 ms frame
  boundaries, late-frame diagnostics, and an explicit Unlimited mode for development and certification.

## [0.3.1] - 2026-09-24

- Added a reproducible, checksum-pinned Qt 6.8.3 tvOS simulator kit build, made Apple TV a required compiled
  CI/release artifact, and fixed Xcode simulator SDK selection so Apple TV builds no longer publish a
  missing-kit limitation report.
- Added an explicit macOS 15 Intel (`x86_64`) CI and release build alongside the Apple Silicon macOS build.
- Kept Setup and Store windowed when the persistent desktop player-fullscreen preference is enabled, restored
  all Setup actions after fullscreen transitions, and made Escape reliably return a fullscreen player to a
  window.
- Restored Android and Android TV builds by using Qt's case-sensitive public Android application interface
  header, moved Linux CI to a deterministic Debian Trixie Qt 6.8 environment, and refreshed GitHub Actions to
  their Node.js 24-compatible major releases; Windows releases now publish the executable directly.
- Implemented the public PRG32 multiplayer ABI calls #32-#40 on every Qt target through the configured
  Cartridge Store WebSocket relay, including room validation, snapshot exchange, input masking, peer expiry,
  and the public 24-byte player-state layout; NaCup-napoli97 now passes headless execution.
- Made iOS player/setup content follow native safe-area insets, removed fullscreen UI from iOS and Android,
  kept Setup touchable, and centered the combined Start/Select control below the landscape game surface.
- Latched input press edges until the next emulated frame so short touch/controller taps reliably start games;
  Dukes of Duchesca now advances from its `PRESS START` title screen.
- Fixed ABI dual-playfield calls #94/#95 to composite layer 1 with transparent tile zero and to wrap scrolled
  map coordinates, restoring Spiriti! Napoli '97 background artwork.
- Added frame-exact headless input injection and framebuffer capture options for cartridge regression evidence.
- Fixed iOS window sizing across portrait/landscape rotation and preserved the 320:200 game-surface aspect ratio in both touch-player layouts.
- Added automatic Git-derived application/package versioning with one source-archive fallback and consistent
  runtime, About, Android and Apple bundle metadata.
- Added Apple TV and Android TV build targets, controller-first input, game-only fullscreen presentation,
  Android TV Leanback packaging and immersive system UI, platform documentation, and CI coverage.

- Added persistent Auto/Portrait/Landscape player selection and fullscreen TV mode with player, keyboard, and
  settings controls; desktop fullscreen shows only the aspect-correct game surface and exits with Escape; added
  current macOS Store/settings/player screenshots.
- Added a macOS IOKit fallback for generic USB HID joysticks/gamepads not exposed through Apple GameController.
- Expanded whole-Store certification with a 900-frame control sweep, framebuffer evidence, and audio-event/PCM
  evidence for every portable cartridge.
- Corrected CI runner/SDK selections for Android, macOS, iOS, and ARM64 Linux; repaired Store certification
  for object-valued variants and made pipeline failures propagate instead of appearing green.
- Added GitHub Actions CI artifacts and tag-driven continuous delivery with version validation, portable
  release tests, checksummed source archives, and generated GitHub Releases.
- Reformatted the C++ implementation for reviewability and added an enforced formatting, documentation,
  six-platform build, deterministic-test, and Cartridge Store certification workflow; runtime behavior and
  public contracts are unchanged.
- Matched the ESP32-C6 33 ms cartridge frame period and paused cartridge execution from Setup.
- Added the PRG32 local HTTP API, device IP display, screenshot and four cartridge slots.
- Implemented the version 1 cartridge performance broker and schema version 2 results.
- Revised portrait and landscape layouts for compact mobile screens.
- Fixed the iOS helper to select the Qt-compatible x86_64 simulator architecture while retaining arm64 device builds, and documented simulator and physical-device validation.
- Added repository instructions requiring Linux, Windows, Raspberry Pi OS, macOS, iOS and Android to remain buildable and working.
- Made the Android ARM64 build helper configure the host Qt, Android SDK and NDK explicitly, and documented the reproducible debug APK workflow and artifact.
- Restored the Qt-required Android activity metadata and file provider, set stable package/version metadata, and verified startup and Store browsing on an ARM64 API 35 emulator.
- Fixed Android raster rendering and compact-screen layouts so PRG32 and cartridge artwork is visible, Setup controls remain within the viewport, Store actions remain legible, and the complete About content fits without scrolling.

## [0.3.0] - 2026-09-21

- Completed feature-parity implementation against the public PRG32 runtime: audio/AUD0, graphics, tiles/playfields, platform helpers, sprites/bitplanes, local scores, RGB LED and metrics.
- Expanded RV32IMAC execution with atomics and counter CSRs used by portable cartridges.
- Added Store/search/settings/local-import/adaptive-player behavior for the Qt host.
- Added Windows and Linux/Raspberry Pi controller backends and build automation.
- Added Windows, Linux and ARM64-Linux CI alongside macOS, iOS and Android.
- Consolidated vision, architecture, licensing and authorship documentation under `docs/`.
- Added iOS-baseline Asteroids and Bach cartridge regression fixtures.

## [0.2.0] - 2026-09-20

- Renamed the project to **PRG32-QT**.
- Added independent UI, keyboard, and external-controller input sources.
- Added desktop keyboard mappings for LEFT, RIGHT, UP, DOWN, SELECT, A, and B.
- Added macOS USB/Bluetooth controller discovery and hot-plug support via GameController.
- Mapped D-pad/left stick, A/B, and Menu/Options to the PRG32 input mask.


## [0.1.0] - 2026-09-20

Initial public-source preparation.
