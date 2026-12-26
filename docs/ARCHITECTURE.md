# PRG32-QT Architecture

PRG32-QT is deliberately split into a Qt-free portable guest runtime and a thin Qt/platform host. The design follows the same guest-visible behavior as the public PRG32 runtime while making the host reusable on Windows, Linux, Raspberry Pi OS/Raspbian, macOS, iOS, and Android.

## Layer 1 — Portable C++ runtime (`src/core`)

### Cartridge and metadata

`Cartridge` validates `PRG2` headers, entry points, bounded guest-memory sizes, CRC32, ABI/import-model information, required feature bits, optional metadata trailers, and packaged `AUD0` audio blocks.

### RV32IMAC interpreter

`Rv32Cpu` interprets RV32I plus the M, A, and C extensions used by portable PRG32 cartridges. It includes integer multiplication/division corner cases, LR/SC and AMO word operations, compressed instructions, FENCE/FENCE.I no-op semantics for the single-threaded interpreter, and read-only cycle/time/instret-style counters used by optimized code.

`VirtualClock` and the ESP32-C6 timing profile separate guest execution time from host wall time. In the default
accurate mode, `cycle` is accumulated effective ESP32-C6 work, `time` is virtual nanoseconds derived from that
clock, and `instret` remains the retired guest instruction count. Instruction classes and ABI #0-#180 local work
receive deterministic charges. Network latency and host rendering latency never alter guest virtual time.

Downloaded cartridge bytes are never treated as host-native code.

The interpreter can also prepare a guest call without running it to completion. `Runtime::debugStep` uses this
to preserve the update/draw phase across timer stops and retire exactly one instruction. Debug memory reads use
the CPU's normal bounded guest-address translation; resuming a partially stepped frame completes it before
returning to normal frame execution.

### Synthetic ABI

The runtime installs the PRG32 ABI 1.22 table in guest-visible memory and maps 202 ABI entries to synthetic
host-call addresses. Current ABI hash `0x28080967` is accepted, and so are the compatible hashes of firmware
`prg32_abi_hash.h`: `0x006427c2`, `0x6be6e8d0`, `0x260f6136`, `0xb3845925`, `0x71b93e23` (ABI 1.8), `0x37657de4`,
`0x0c8e97ea`, `0xa54883e7`, `0x544d8242`, `0x22f1daae`, `0xe9738f6c`, `0x202d7587` (ABI 1.15), `0x61cd4735`
(ABI 1.16), `0xfe1f7da3` (ABI 1.17), `0x09996dc8` (ABI 1.18), `0x23d9dda4` (ABI 1.19), `0x5aa3dfdd` (ABI 1.20), and
`0xe87fa0c4` (ABI 1.21), each an unchanged prefix of the 1.22 table apart from the retired buzzer slots (`Runtime::abiHashCompatible()`).

ABI 1.18 retires the buzzer calls #5 (`prg32_buzzer_tone`), #7 (`prg32_buzzer_play_notes`) and #8
(`prg32_buzzer_sample_u8`): the firmware keeps the three slots and points them at `prg32_abi_retired_silent`.
`Runtime::hostCallCore()` does the same for every cartridge: no tone, no PCM, no LED pulse and no delay, with or
without the firmware audio engine (`FirmwareAudio` still counts the calls as `obsolete_buzzer_calls`).

The provided feature mask intentionally includes only implemented public PRG32 services: audio, multiplayer,
metrics, extended audio, tile maps, platform helpers, sprites, saves, the save minimum interval, read_key,
read_mouse, sd_files, key_modifiers, sd_carts, web, and cart_icon, and, with the firmware audio
engine (`PRG32QT_FIRMWARE_AUDIO`, the default), the audio features of ABI 1.10 to 1.15. Wi-Fi and the
keyboard/text-input screens keep safe unavailable/stub semantics and are not advertised.

ABI 1.19 appends the microSD file calls #182 to #190 (`prg32_sd_available`, `_open`, `_read`, `_write`, `_seek`,
`_close`, `_size`, `_delete`, `_list`; feature `sd_files`, bit 23). The firmware announces `sd_files` on every target
and answers on a target without a card slot (ESP32-C6, QEMU) with no card: `prg32_sd_available()` returns 0 and every
other call `PRG32_SD_ERR_UNAVAILABLE` (-1). This host has no card either and answers the same way
(`Runtime::SdCallFirst` to `SdCallLast`): no file is opened and no guest memory is written, so a cartridge that keeps
its data on the card falls back as it does on a console without one.

ABI 1.20 appends `prg32_sd_eof()` (#191), and ABI 1.21 `prg32_cart_card_list()` (#192) and `prg32_cart_card_run()`
(#193, feature `sd_carts`, bit 25); without a card they return `PRG32_SD_ERR_UNAVAILABLE` too.

ABI 1.21 and 1.22 let a cartridge read the web, install Store games and show the icons of stored cartridges: #194
`prg32_web_get` to #199 `prg32_web_close` and #200 `prg32_store_install` (feature `web`, bit 26), and #201
`prg32_cart_icon_read` (`cart_icon`, bit 27). `src/core/ConsoleService.*` holds the argument rules and request states
of the firmware's `prg32_web.c` and is by itself a console with no network and empty slots: an accepted request ends
in `PRG32_WEB_ERR_CONNECT`. `prg32qt-headless` runs that one, so certification never depends on a cartridge's
network traffic. The app installs `src/qt/QtConsoleService.*`, which transfers on the Qt event loop between frames.
`Runtime` checks every guest pointer before it copies, and closes the request when a cartridge is loaded or stopped.

ABI 1.17 appends `prg32_debug(const char *format, ...)` at index 181 (`Runtime::AbiDebugCall`), a `core` entry with
no feature bit. `Runtime::debugCall()` reads the format at a0 and gives `formatDebugLine()` (`src/core/DebugFormat.*`)
the variadic argument slots of the RV32 ILP32 convention: slots 1 to 7 are a1 to a7 and slot 8 onwards are the words
at the caller's stack pointer (x2); a 64-bit value (`ll`, `j`, a promoted `double`) starts at the next even slot, and
a `long double` (IEEE binary128, wider than two words) arrives by reference. Each conversion is rebuilt from its parsed
flags, width, precision and length and printed with the host's `snprintf()`, with width and precision capped at 256
so a guest cannot make the host allocate more than a line. The line is cut as `prg32_debug.c` cuts it (more than 255
bytes keeps 252 and `...`) and goes to `Runtime::setDebugLineCallback()`, or to standard error as
`prg32_cartridge_debug: <line>` when no receiver is set. `AppController` sends it to `qInfo()`.

The audio calls #151 to #178 are installed in `Runtime` with neutral results; with the firmware audio engine,
`FirmwareAudio`'s after-hook hands each one to the engine of PRG32 SDK `development` (`audio_mixer`,
`audio_schedule`, `audio_mod`, `audio_synth`, `audio_tracker`), rendered in 20 ms steps at 22,050 Hz, and returns
the engine's result. In that revision `audio.c` is FreeRTOS code, so `audio_port.c` replaces it, as the SDK's golden
audio harness does.

### Saves and typed keys

`SaveStore` (`src/core/SaveStore.*`) implements save ABI 1.9 without Qt: it holds each save as its `.prg32sav`
container, applies the firmware's slot, size, quota and room limits, gives every write the next sequence number,
and names an application with a port of the firmware's META scanner. It also follows PRG32 Phase F increments 11
and 12 (`prg32_save.c` at PRG32 `development` `2c75b69`):

- A cartridge write or host import equal to the stored save (length, schema, timestamp for an import, payload)
  stores nothing, keeps the stored sequence, returns 0 and is counted in `skipped`.
- A cartridge's changed write of a slot less than `SaveStore::MinIntervalMs` (1000 ms) after that slot's last
  committed write returns `PRG32_SAVE_ERR_BUSY` (-8), stores nothing and is counted in `busy`. The time is kept per
  application and slot in RAM, survives a delete, starts at zero when the store is created (the host's "boot"),
  and is compared modulo 2^32 like the firmware's millisecond clock. Equal writes are compared first and never
  refused; host imports and deletes are not limited and do not start the time; a refused write does not restart
  it. The feature bit `PRG32_FEATURE_SAVE_MIN_INTERVAL` (`1 << 21`) is provided; it adds no table entry.
- `SaveStore::stats()` counts `appends` (writes, imports and deletes that changed the store), `failures` (refused
  persistence), `skipped` and `busy`.

`SaveFiles` (`src/qt/SaveFiles.*`) keeps the store in `PRG32Saves/` in the per-user app data folder, one file per
save named `<identity in hexadecimal>-<slot>.prg32sav`. `AppController` calls `SaveFiles::attach()` at start-up: it
restores every file, skips damaged ones with a warning, and installs the persistence hook that writes each save
before the store accepts it. Each file is replaced atomically: `QSaveFile` writes a temporary file next to it,
flushes it to the disk on commit and renames it over the old one, so a crash leaves every save old or new, never
mixed. A failed write returns `PRG32_SAVE_ERR_IO` and keeps the old save. The device protocol's SAVE_LIST,
SAVE_EXPORT, SAVE_IMPORT and SAVE_DELETE messages work on the same store.

`Runtime` keeps the typed-key queue of `prg32_read_key()`: 32 keys, filled whole or not at all by the TYPE message
or `POST /api/type` (both through `AppController::typeRequest()`), one key at a time by a physical keyboard in the
player, and emptied when a cartridge loads. `prg32qt-headless --save-dir` gives the runner the same one-file-per-save
persistence as the app, written to a temporary file and renamed, without the explicit flush to the disk.

### Cartridge slots

`Runtime::slotCall()` answers #41 to #46 from `ConsoleService`, whose own version has eight empty slots
(`prg32qt-headless`). `QtConsoleService` reads `cart0.prg32` to `cart7.prg32` and parses a file again only when its
time or size changed. `prg32_cart_select_slot()` only records the request: `Runtime::frame()` and `debugStep()` then
leave out the draw, as `call_entry()` in `prg32_cart.c` does, and `AppController::startRequestedSlot()` takes it with
`Runtime::takeSlotRequest()` before the next frame. `Runtime::refusal()` is asked before anything is stopped, so a
cartridge that cannot run leaves the running one alone.

### Mouse

`FrameItem` turns Qt's hover, mouse and wheel events over the picture into game-pixel movement, wheel notches and
`PRG32_MOUSE_*` bits; events that Qt makes from touches are ignored. `AppController` passes them to `Runtime`, which
adds the movement up, keeps at most 1,000,000 counts, and hands out what fits `prg32_mouse_t`, as
`prg32_input_common.c` does. `FrameItem` takes clicks and hides the host pointer only once the cartridge has read the
mouse (`Runtime::mouseUsed()`). A cartridge sees movement, not a position, and may scale it, so its pointer drifts
from the host's; the push when the pointer leaves the picture makes both meet at that edge without capturing the
pointer, which not every desktop allows.

### Input rules

`Runtime::frame()` stores the frame's input once, after `Runtime::cancelOpposing()` (the firmware's
`prg32_input_cancel_opposing()`), so the register, the menu and player reads, and the digital axes all see the
same snapshot. `AppController` keeps a remote (KEY) press down until its hold time has passed and two frames have
read it, as the firmware's remote key table does.

Before each frame `AppController::restartHeld()` looks for A+B+DOWN in the joined sources (`LongPress` in
`InputState.h`), and after 2 seconds `restartConsole()` starts the default slot, the launching slot, or Setup.

### Multiplayer

ABI calls #32 through #40 and #139 follow the public PRG32 `prg32_multiplayer` contract. `MultiplayerService` keeps
the portable runtime independent of Qt and preserves the 24-byte guest snapshot layout. `QtMultiplayerService`
implements `prg32-multiplayer-1.0` as the firmware's `prg32_multiplayer.c` does: the local ID is 0 until `welcome`,
a lost socket is a new session with reconnection backoff and jitter, `room_full` repeats `join` every 5 s,
`device_blocked` ends the session until a new join, snapshots older than the held frame are dropped, and peers are
ordered by player ID so a cartridge's index does not move. `join` carries platform `prg32-qt` and a random
installation UUID kept in `QSettings`. Peers age on real time; `last_seen_ms` reaches the cartridge on the runtime's
clock, because cartridges compare it with `prg32_ticks_ms()`.

The server is chosen as in the firmware's `prg32_multiplayer.h` (PRG32 SDK `5d2e650`). With the local server
setting on (`multiplayer/localServer`, default on), a server found on the local network comes first: the service
broadcasts `{"type":"discover","protocol":"prg32-multiplayer-1.0"}` to UDP port 8082 every 2 s, on
`255.255.255.255` and each IPv4 network's broadcast address, and the first `server` answer or beacon whose URL
passes `validServerUrl()` (printable `ws://` or `wss://`, a host, at most 127 characters) is used and shown as
`LOCAL`. Next is the address typed in Settings (`multiplayer/serverUrl`), normalized as
`prg32_mp_normalize_server_url()` does: a bare host gets port 8081. Last is the public server
`wss://multi.prg32.uniparthenope.it`. A join with no address known stands while the search runs and moves to the
fallback after 10 s; a known address gets 3 s before a lost connection starts a search, and a local server that
stays silent for 10 s gives way to the fallback. The application searches once when it starts, as the firmware
does when Wi-Fi connects. The firmware's mDNS lookup of `_prg32mp._tcp` is not implemented: the PRG32 Multiplayer
Server answers LAN discovery by default, and a server reached only through mDNS must be typed in.

### Graphics

`Framebuffer` keeps the canonical 320×200 indexed framebuffer and 256-entry RGB565 palette. RGB565 drawing is quantized through the palette, matching the public PRG32 ABI. Implemented paths include primitives, 5×7 host text in 8×8 cells, 1-bpp sprites, RGB565 sprites, packed 1/2/4/8-bpp sprites, bitplanes, palette operations, and row snapshots.

### Tiles and platform helpers

The runtime implements 8×8 tile definitions, 40×25 direct tile screens, two 64×32 playfields, absolute/relative scrolling, 8.8-style parallax factors, camera positioning, tile flags, collision queries, actor initialization/motion/step helpers, and camera follow.

### Audio

`AudioBlock` parses packaged `AUD0` samples, instruments, tracks, and events. `Runtime` implements tones, notes, unsigned 8-bit PCM, sample playback, pitch, loop ranges, per-channel volume/pan, master volume, track tempo/event playback, and note/sample-driven RGB LED pulses through the abstract `AudioSink` interface.

With `PRG32QT_FIRMWARE_AUDIO=ON`, the default, `FirmwareAudio` makes the sound and the `Runtime` sink stays silent. It compiles the SDK's `components/prg32_audio` unchanged; `src/core/firmware_audio/` replaces only the audio task and the I2S driver. `Runtime` host-call hooks forward ABI #5 to #25 to the engine. Frame N starts at N x 33 ms, its audio calls take effect at that start, and the engine renders whole 20 ms buffers up to the next frame.

The engine trusts the layout of an `AUD0` block, so `FirmwareAudio::attach` gives it a block only when the PRG2 header sets the audio flag and `AudioBlock::parse` accepted that block. This matches the console's flag check; any other trailing `AUD0` bytes are ignored.

On the console the audio task mixes on its own real-time clock, so a slow frame never starves the speaker. The app does the same: after each frame, `AppController` calls `FirmwareAudio::advanceTo()` with a wall clock (`audioClock_`) plus a 120 ms lead, so the engine renders up to real time even when frames run late (Pompeii on an iPhone 12 takes 40 to 50 ms a frame). The clock starts at the first finished frame after a load or resume, so init and paused time are neither queued as latency nor made up afterwards. The frame-based schedule above still applies when frames keep up, and in debug mode the app keeps to it alone. `prg32qt-headless` never calls `advanceTo()`, so its PCM, hash and WAV stay deterministic.

`QtAudioEngine` queues at most one second of engine PCM and resamples it to the device. Loading a cartridge, stopping, or pausing clears the queue. Qt fills the device buffer from the GUI thread, which a heavy frame blocks, so the buffer is 250 ms; while the engine streams, `readData()` returns only the frames the queue can fill, so the device buffer holds queued sound rather than silence. An empty queue still gets a full request of silence, counted in `underrun_device_frames`. In Unlimited mode frames outrun real time, so the oldest queued audio is dropped and counted: sound there is not a faithful recording of the run. Use `prg32qt-headless --audio-wav` for that.

### Scores and metrics

Local scores and the public performance broker are implemented. The host also serves the PRG32 HTTP API on port 8080.

## Layer 2 — Qt host (`src/qt`)

`AppController` owns one runtime instance, the reference firmware's 33 ms frame timer, persistent performance and
display settings, local cartridge persistence, input multiplexing, RGB LED presentation state, and the Qt audio
backend. `StoreClient` owns Store settings, catalog/discovery requests, architecture-aware downloads, and an in-memory icon cache. `FrameItem` renders the 320×200 image without smoothing. `RasterImageItem` paints bundled and data-URL raster artwork through `QPainter`, providing consistent image rendering on Qt's Android graphics path.

`QtAudioEngine` uses Qt Multimedia and `QtMultiplayerService` uses Qt WebSockets; both implementations are
shared across all Qt targets.

On desktop, the optional debugger panel presents the game alongside highlighted RV32IMAC disassembly, the 32
integer registers, and a bounded hexadecimal/ASCII memory monitor. `WebApiServer` exposes the same debugger
state machine at `/api/debug`, so local UI, SDK commands, and Python automation cannot disagree about state.
The mutually exclusive disassembly views can navigate directly to the cartridge header's init, update, and draw
offsets without altering CPU state, or follow live execution in the PC view. The interpreter separately records
the last retired guest-instruction address so the execution highlight is not confused with the first address of
a selected entry-point view.
The CPU retains a bounded 64-address retirement trace for presentation only. The PC view combines its recent
tail with the current execution position and sequential look-ahead; this trace does not alter architectural
state. Continuous debug playback divides each update/draw cycle into eight adaptive instruction slices and
publishes debugger state after every slice. Register and selected memory-range rendering is regenerated on each
debugger state notification.
Debugger playback applies a persistent 0.01x-to-4x multiplier to the 33 ms host frame timer. Closing the debugger
restores the selected normal performance profile's timer behavior.
Address breakpoints are owned by `AppController` and checked before each guest instruction in a debug slice.
Hitting one pauses before retirement; resuming ignores that address once to permit forward progress. Breakpoints
are cleared when another cartridge is loaded and never modify guest memory.
The QML assembly list exposes a separate clickable gutter for every decoded row. Gutter state is derived from
the same controller breakpoint set used by the HTTP API, allowing independent multi-breakpoint toggling without
embedding debugger metadata in cartridge memory.
The single-instruction transport invokes `Runtime::debugStep` once and does not restart the frame timer. The
desktop Escape shortcut routes through the common Setup transition, which pauses execution and also normalizes
fullscreen presentation.
The debugger execution toggle selects between bounded `Runtime::debugStep` slices and the normal `Runtime::frame`
path while leaving the surrounding inspection UI mounted. Breakpoint checks and single-step are active only on
the instruction-level path. `QtAudioEngine` retains bounded copies of its latest 64 stereo samples, taken after
tones and firmware engine PCM are mixed, for display; the copies are protected by its mixer mutex and do not alter audio output. Player telemetry also reads
the merged host input mask and runtime instruction/cycle/late-frame counters, plus measured host execution time.
Debug mode is a default-off desktop setting. The common Run Cartridge action checks that setting and either
enters the running player with the debugger panel or resumes ordinary cartridge execution; there is no separate
debug launch path. The debugger does not consume keyboard/controller input, so controls remain live until Pause.

## Layer 3 — Input adapters

Inputs are maintained independently and OR-combined before every emulated frame. A release from one source cannot cancel a button still held by another.

- UI/touch: QML digital D-pad with diagonals, A, B, SELECT.
- Keyboard: arrows/WASD, Z/J, X/K, Enter/Return/Space, and C, V, Q, E for the firmware buttons C, D, L, R.
- Apple: GameController framework with hot-plug support.
- Windows: WinMM joystick polling.
- Linux/Raspberry Pi OS: Linux joystick devices under `/dev/input/js*`.

All adapters produce the same PRG32 bit mask.

## Layer 4 — Qt Quick UI (`qml`)

The UI provides: startup splash/tone, a viewport-constrained setup menu, Store browser, search and tag filtering, Store settings/testing, local `.prg32` import, cartridge icons, adaptive portrait/landscape player, touch controls, RGB LED/bezel feedback, controller status, and a compact non-scrolling About panel.

## Platform packaging

- Windows and Linux: standard Qt desktop executable.
- Raspberry Pi OS/Raspbian: native ARM Qt build; no architecture-specific runtime code.
- macOS: application bundle and Apple GameController integration.
- iOS: Qt iOS bundle, touch UI, Apple GameController integration, ATS exception for configured HTTP Stores,
  local-network purpose declaration, and native Bonjour registration.
- Android: Qt Android activity, touch UI, Internet and multicast permissions, cleartext allowance for configured
  HTTP Stores, and the Qt UDP mDNS backend with an Android Wi-Fi multicast lock.

## Test architecture

1. Portable unit tests verify CRC, framebuffer behavior, input-source merging, CPU execution, and cartridge parsing.
2. `Asteroids.prg32` and `Bach.prg32` run headlessly for repeated frames.
3. Store certification enumerates and executes every cartridge exposed by the configured PRG32 Store.
4. GitHub Actions build the native Qt application on desktop/mobile targets where matching SDKs are available.

## Frame pacing, pause, and local API

The Qt host follows the ESP32-C6 firmware frame loop at one update/draw cycle every 33 ms. `QTimer` uses precise timing, and it does not schedule catch-up frames after a delay. Opening Setup from a cartridge stops the frame timer, clears input, and pauses audio. Returning to the player resumes the existing runtime state.

The default ESP32-C6 Accurate mode advances virtual time to each 33 ms boundary when work finishes early and
preserves overruns when calibrated work crosses it. The host timer paces a fast host in real time; a slow host
does not rewrite virtual counters. Optimal uses one-count-per-retired-instruction counters while retaining the
33 ms host timer, ensuring a maximum presentation cadence of approximately 30 FPS without imposing modeled
ESP32-C6 work costs. Unlimited removes host pacing and retains the same lightweight counter behavior for
developer workflows. The mode is re-anchored when changed or a cartridge loads.

The Qt renderer optionally composes the firmware's 320×240 panel layout from a 20-pixel FPS status band, the
unaltered 320×200 cartridge framebuffer, and a 20-pixel game-information band. This presentation setting is
off by default and does not alter screenshots or cartridge-visible framebuffer memory. Game-only desktop and
TV fullscreen deliberately suppresses the bands.

The host listens on TCP port 8080 and publishes the PRG32 device endpoints: `GET /api`, `/api/runtime`, `/api/games`, `/api/screenshot.bmp`, `/api/performance.json`, `/api/scores`, and `/api/memory`, plus `POST /api/games`, `/api/games/select`, and `/api/scores`. Cartridge uploads use the four `cart0` through `cart3` slots. The Setup and player screens show the active local IPv4 address and API URL.

The running API is advertised with DNS-SD as `_prg32._tcp.local.`. Its TXT record declares
`api=prg32-http-1`, `path=/api`, `runtime=qt`, and the PRG32-QT version. Apple targets use the system Bonjour
registration API; the remaining targets use the same wire contract through a Qt UDP mDNS responder. This lets
SDK tooling locate the host, then use the existing upload, select/run, runtime, memory, screenshot, and
performance endpoints without a manually entered IP address.
The normative service metadata, endpoint table, platform backends, and trust boundary are documented in
[Network discovery and PRG32 SDK access](NETWORKING.md).

Performance ABI calls 124 through 132 implement the public version 1 broker. A cartridge that declares a `performance_contract` or `performance` metadata value, or uses a `benchmark` or `performance` tag, receives a visible performance action. Results use the PRG32 performance JSON schema version 2.
