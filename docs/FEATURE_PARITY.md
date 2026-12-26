# PRG32 Feature Compatibility

The public PRG32 ABI is the compatibility baseline for this checklist. A feature is marked implemented only when PRG32-QT has a corresponding code path rather than merely documenting an intention.

| PRG32 capability | PRG32-QT implementation |
|---|---|
| PRG2 header, bounds, entry-point and CRC validation | `src/core/Cartridge.*` |
| ABI-table portability/import validation | `Cartridge`, `Runtime` |
| ABI 1.22 / 202 host calls / compatible hashes back to 1.5 | `Runtime` |
| microSD file and cartridge calls (ABI 1.19 to 1.21): no card, as a console without a card slot | `Runtime` |
| Web requests and Store installation (ABI 1.21), stored cartridges' icons (ABI 1.22) | `ConsoleService`, `QtConsoleService` |
| Save ABI 1.9 calls, `.prg32sav` containers, application identity | `SaveStore`, `Runtime`, `AppController` |
| Typed keys, `prg32_read_key()` (ABI 1.16), Ctrl and Alt (ABI 1.20) | `Runtime`, `TypedKey`, TYPE in `IoProtocolServer` |
| Cartridge debug lines, `prg32_debug()` (ABI 1.17) | `Runtime`, `DebugFormat`, `AppController` (Qt message log) |
| Input rules: one snapshot per frame, opposing directions cancel, remote keys read twice | `Runtime`, `AppController` |
| Device protocol KEY, TYPE and save messages | `IoProtocolServer` |
| Audio calls of ABI 1.10 to 1.15 | `FirmwareAudio`; installed but not advertised without the firmware engine |
| Mouse, `prg32_read_mouse()` (ABI 1.16) | `FrameItem`, `Runtime` |
| Cartridge slots #41 to #46: list, start, default | `ConsoleService`, `QtConsoleService`, `Runtime`, `AppController` |
| RV32I/M/A/C guest execution | `Rv32Cpu` |
| Counter CSR reads used by optimized code | `Rv32Cpu` |
| 320×200 indexed framebuffer + RGB565 palette | `Framebuffer` |
| Pixel, rectangle, text, row snapshot | `Framebuffer`, `Runtime` |
| 1-bpp, RGB565, indexed and bitplane sprites | `Framebuffer`, `Runtime` |
| Sprite frames and animation helpers | `Runtime` |
| Tile screen, dual playfields, scrolling, parallax, camera | `Runtime` |
| Platform tile flags, collision, actor move/step, camera follow | `Runtime` |
| Note audio; the buzzer calls retired by ABI 1.18 are silent with either engine (counted with the firmware engine) | `Runtime`, `FirmwareAudio`, `QtAudioEngine` |
| `AUD0` samples/instruments/tracks, ADSR, synth and filter, using the firmware's engine | `Audio`, `FirmwareAudio`, `QtAudioEngine` |
| Volume, channel volume, stereo pan, tempo | `FirmwareAudio`, `QtAudioEngine` |
| RGB LED emulation driven by audio/runtime activity | `Runtime`, QML player |
| Touch D-pad with diagonals, A, B, Start/Select and frame-edge latching | `qml/Main.qml`, `InputState` |
| Adaptive portrait/landscape player | `qml/Main.qml` |
| iOS/Android native safe-area integration | `MobileSafeArea_ios`, `MobileSafeArea_android`, QML player/setup container |
| Startup splash and startup tone | QML + `QtAudioEngine` |
| Store browser/downloader | `StoreClient`, QML |
| Default Store `https://store.prg32.uniparthenope.it/` | build definition / `StoreClient` |
| Store URL persistence, settings, test connection | `QSettings`, QML |
| Search and tag filtering | QML |
| Store cartridge icons | `StoreClient` image cache, `RasterImageItem`, QML |
| Local `.prg32` import | Qt `FileDialog` + `AppController` |
| Save successfully launched cartridges in app data | `AppController` |
| PRG32 device HTTP API for upload/run/runtime/debug access | `WebApiServer`, `AppController` |
| Bonjour/mDNS `_prg32._tcp.local.` device discovery | `MdnsAdvertiser` platform backends |
| Local score APIs/current player | `Runtime` |
| Performance ABI calls | `Runtime` |
| Multiplayer rooms and player snapshots | `MultiplayerService`, `QtMultiplayerService`, `Runtime` ABI #32-#40, #139 |
| Safe unavailable Wi-Fi semantics | `Runtime` |
| Band/keyboard/text-input baseline stub semantics | `Runtime` |
| Canonical PRG32 artwork | `assets/` |
| PRG32 regression cartridges | `tests/fixtures/` + CTest |

## Qt-only extensions

PRG32-QT adds desktop keyboard input, external game-controller support, and local-network SDK access without
changing guest ABI semantics. The combined input mask is identical to the iOS touch mask. Network discovery is
a host integration feature and is distinct from cartridge-visible Wi-Fi ABI support.
