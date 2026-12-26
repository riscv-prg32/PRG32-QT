# Platform support

PRG32-QT keeps cartridge execution in portable C++20 and confines host-specific work to Qt and small controller adapters. The supported matrix is:

| Host | UI/runtime | Input | Build validation |
|---|---|---|---|
| Windows 10/11 | Qt 6 desktop | keyboard, mouse + WinMM USB/game controllers | GitHub Actions Windows Qt job |
| Linux desktop | Qt 6 desktop | keyboard, mouse + Linux joystick devices | GitHub Actions Linux Qt job |
| Raspberry Pi OS / Raspbian | Qt 6 Linux ARM | keyboard, mouse + `/dev/input/js*` controllers | ARM64 Debian Trixie Qt build proxy in CI plus native Pi build script |
| macOS | Qt 6 desktop | keyboard, mouse + Apple GameController + generic USB HID joystick/gamepad fallback | GitHub Actions macOS Qt job |
| iOS | Qt 6 mobile | adaptive touch controls; Apple GameController backend is available | GitHub Actions Qt iOS build |
| Android | Qt 6 mobile | adaptive touch controls | GitHub Actions Qt Android ARM64 build |
| Apple TV | Qt 6 tvOS | Siri Remote / Apple GameController | CI contract check and Qt-tvOS-kit build when configured |
| Android TV | Qt 6 Android/Leanback | TV remote and Android game controller key events | GitHub Actions Qt Android TV ARM64 build |

## Common requirements

CMake 3.21+, a C++20 compiler, Qt 6.5+ with Core, Gui, Quick, QuickControls2, Network, Multimedia and
WebSockets. CI currently uses Qt 6.8.3 where binary Qt kits are installed.

Every target also compiles the PRG32 firmware audio engine. Configuring fetches its sources from
`riscv-prg32/PRG32` at the pinned `PRG32_SDK_REVISION`, so Git and network access are needed once. Offline builds
pass `-DPRG32_SDK_DIR=/path/to/PRG32`, or `-DPRG32QT_FIRMWARE_AUDIO=OFF` for the older mixer. Every platform build
script configures with `-U PRG32_SDK_REVISION`, so a reused build tree follows the pin in `CMakeLists.txt` instead of
an older cached value; Linux, Raspberry Pi OS and Windows pass their arguments after it, so an explicit
`-DPRG32_SDK_REVISION=<commit>` still applies.

Every interactive target listens for the PRG32 device HTTP API on TCP port 8080 and advertises
`_prg32._tcp.local.` on multicast-capable local networks. See
[Network discovery and PRG32 SDK access](NETWORKING.md) for SDK commands, service metadata, firewall guidance,
and the distinction between device and Cartridge Store discovery.

Multiplayer looks for a PRG32 Multiplayer Server on the local network with a UDP broadcast to port 8082, then uses
the address typed in Settings, then `wss://multi.prg32.uniparthenope.it`. A network or platform that blocks the
broadcast only skips the first step. That fallback is verified on macOS only. iOS and tvOS may need the multicast
networking entitlement to send broadcasts, and Android may filter the server's beacons (answers to the console's
own query are unicast); neither has been checked on a device.

## Windows

Install Qt 6 desktop and Ninja, then from PowerShell:

```powershell
./scripts/build-windows.ps1
```

WinMM is used only for legacy/native joystick discovery and button polling; the emulator core has no Windows dependency.
Tagged releases run `windeployqt` for Qt frameworks, QML modules, and plugins, include the matching MinGW
runtime from the Windows runner, and package the result in an NSIS Setup executable.

## Linux

Install the Qt 6 development modules and Ninja:

```sh
./scripts/build-linux.sh
```

Access to `/dev/input/js*` may depend on local device permissions/group policy.

## Raspberry Pi OS / Raspbian

On a current Raspberry Pi OS release with Qt 6 packages installed, build natively:

```sh
sudo apt update
sudo apt install cmake ninja-build g++ qt6-base-dev qt6-declarative-dev qt6-multimedia-dev qt6-websockets-dev
./scripts/build-raspbian.sh
```

The project contains no x86 assumptions. RV32 cartridge code is interpreted by the portable core, so a Pi host can be either ARM32 or ARM64 when the required Qt 6 packages are available. CI exercises the full Qt application in an ARM64 Debian Trixie container; this is an architecture proxy, not a Raspberry Pi OS image. Ubuntu 24.04's Qt 6.4.2 is below the application's Qt 6.5 minimum. Final release qualification must run on the intended Raspberry Pi model and Raspberry Pi OS image with a sufficiently recent Qt kit.

## macOS

```sh
./scripts/build-macos.sh
```

The script picks the Qt kit in this order and prints its choice: `QT_ROOT`; a kit the environment already exposes
(`CMAKE_PREFIX_PATH`, `Qt6_DIR`, or the `QT_ROOT_DIR` that CI's `install-qt-action` exports); Homebrew Qt 6, found
through `brew --prefix`; the Qt 6.8.3 binary kit in `$HOME/Qt/6.8.3/macos`; CMake's default search. The 6.8.3
kit links Apple's AGL framework and fails to link with the Xcode 26 and later SDKs, so on macOS 26 use Homebrew Qt or set
`QT_ROOT` to a newer kit.

Apple GameController handles supported USB/Bluetooth controllers and hot-plug notifications. An IOKit HID
fallback covers generic USB joysticks/gamepads that macOS exposes on Generic Desktop usage `Joystick` or
`Game Pad` but does not surface through GameController. X/Y axes and hats map to movement, HID buttons 1/2 map
to A/B, and buttons 7–10 map to Select.
CI uses the macOS 15 runner with Xcode 16 because the Qt 6.8.3 binary kit still links Apple's AGL framework,
which is absent from the newer Xcode 26 SDK on `macos-latest`.
Tagged releases run `macdeployqt` and publish DMG installers from separate Apple Silicon (`arm64`) and Intel
(`x86_64`) runners; the application bundle contains its Qt frameworks, QML modules, and plugins.
The application registers the device API through the system Bonjour daemon, which handles interface changes,
record probing, and instance-name collisions.

Settings exposes Accurate (default), Optimal (30 FPS), and Unlimited performance profiles on every target,
together with Auto, Portrait, and Landscape player layouts and optional firmware-style status bars. Fullscreen can be toggled from the player,
with `F11`, or with `Control+Command+F`; `Escape` leaves the desktop player and returns to Setup. On desktop,
fullscreen deliberately hides all chrome and touch controls and displays only the aspect-correct game surface
for keyboard/controller play.
These choices persist through `QSettings`. Status bars are disabled by default and are not shown in game-only
desktop or TV fullscreen mode.

## iOS

Install Xcode and a Qt iOS kit, then:

```sh
QT_ROOT=/path/to/Qt/6.8.3/ios ./scripts/build-ios.sh
```

Set `IOS_TEAM_ID` to your Apple development team ID and `IOS_DESTINATION` to a connected device destination to build a signed installable app. Set `IOS_DESTINATION` to a simulator destination for simulator builds.

The helper selects an `arm64` device build or an `x86_64` simulator build from `IOS_DESTINATION`. Qt's binary iOS package provides x86_64 simulator libraries, so Apple Silicon hosts run the simulator build with Rosetta installed. `IOS_ARCHS` can override the selected architecture for a custom Qt kit.

The handheld UI reads UIKit safe-area insets after launch and orientation changes. Setup and player chrome stay
below the status/notch region and above the home indicator; desktop fullscreen controls and settings are hidden.
Landscape keeps the combined Start/Select control centered beneath the 320:200 game surface.

Build, install and launch an iPhone simulator app with:

```sh
IOS_DESTINATION='platform=iOS Simulator,id=<simulator-udid>' ./scripts/build-ios.sh
xcrun simctl install <simulator-udid> build-ios-sim/Release-iphonesimulator/PRG32.app
xcrun simctl launch --terminate-running-process <simulator-udid> org.riscv-prg32.prg32qt
```

Build and deploy to a development-signed physical device with:

```sh
IOS_TEAM_ID=<team-id> \
IOS_DESTINATION='platform=iOS,id=<device-udid>' \
./scripts/build-ios.sh
xcrun devicectl device install app --device <device-udid> \
  build-ios-device/Release-iphoneos/PRG32.app
xcrun devicectl device process launch --device <device-udid> \
  org.riscv-prg32.prg32qt
```

An installed app keeps its data only when it is re-signed by the same team; a build from another team is refused
with `MismatchedApplicationIdentifierEntitlement`. To start a cartridge without touching the device, copy it into
the app's Documents folder and pass its name with `--cartridge`; a relative path resolves against Documents, and the
player opens after the splash screen:

```sh
xcrun devicectl device copy to --device <device-udid> --source game.prg32 \
  --destination Documents/game.prg32 --domain-type appDataContainer \
  --domain-identifier org.riscv-prg32.prg32qt
xcrun devicectl device process launch --device <device-udid> --terminate-existing \
  org.riscv-prg32.prg32qt --cartridge game.prg32
xcrun devicectl device capture screenshot --device <device-udid> --destination screen.png
```

Last verified on a device on 2026-12-07: iPhone 12 Pro Max (iPhone13,4, arm64), ABI 1.17, PRG32 SDK `development`
`398299d` (audio engine as `d57c705`),
Qt 6.8.3; see `docs/TESTING.md`.

The default Store uses HTTPS. The existing App Transport Security allowance remains only for user-configured
development Stores that still use plain HTTP.
The bundle declares `_prg32._tcp` in `NSBonjourServices` and provides a local-network usage description. iOS
prompts for local-network access when Bonjour/API access is first used; denying it prevents SDK discovery and
connections until the permission is restored in system settings.

## Apple TV

Apple TV uses the portable runtime and Apple GameController backend, built with a Qt kit compiled for tvOS.
The player is always a game-only, aspect-correct fullscreen surface. Siri Remote and game-controller D-pad,
A/B and Menu/Options input map to PRG32 input; touch and desktop window controls are not shown.

```sh
QT_ROOT=/path/to/Qt/tvos \
QT_HOST_ROOT=/path/to/Qt/macos \
TVOS_DESTINATION='generic/platform=tvOS Simulator' \
./scripts/build-tvos.sh
```

For a signed device build, set `TVOS_TEAM_ID` and use `platform=tvOS,id=<device-udid>`. The helper selects
`appletvsimulator` with the host architecture or `appletvos`/`arm64`; `TVOS_ARCHS` can override the
architecture. Qt's public online installer does not publish a tvOS binary kit. Build the checksum-pinned Qt
6.8.3 simulator kit with `QT_HOST_ROOT=/path/to/Qt/macos ./scripts/build-qt-tvos.sh`; the script prints the
resulting `QT_ROOT`. CI caches that source-built kit and requires the Apple TV application to compile.
The tvOS bundle declares the same Bonjour service and local-network purpose string as iOS.

## Android

Install an Android SDK with platform 34, NDK 26.1.10909125 (r26b), JDK 17 or newer, Ninja, and matching Qt host and Android ARM64 kits. Both Qt kits must include Core, Gui, Quick, QuickControls2, Network and Multimedia. With Qt 6.8.3 in the standard macOS locations, build with:

```sh
./scripts/build-android.sh
```

The helper defaults to `$HOME/Qt/6.8.3/android_arm64_v8a`, `$HOME/Qt/6.8.3/macos`, `$HOME/Library/Android/sdk`, and NDK `26.1.10909125`. Override any nonstandard installation explicitly:

```sh
QT_ROOT=/path/to/Qt/android_arm64_v8a \
QT_HOST_PATH=/path/to/Qt/host \
ANDROID_SDK_ROOT=/path/to/android-sdk \
ANDROID_NDK_ROOT=/path/to/android-ndk \
./scripts/build-android.sh
```

The build creates an ARM64 debug APK at `build-android/android-build/build/outputs/apk/debug/android-build-debug.apk` with application ID `org.riscvprg32.prg32qt`. It is debug-signed by Gradle; configure a release keystore and release packaging separately before distribution. The APK contains the required Qt libraries and plugins, plus checksum-pinned OpenSSL 3 libraries for Qt Network HTTPS on Android. The manifest enables Internet access, permits cleartext HTTP only for user-configured development Stores, and retains Qt's required activity metadata and file provider.

The manifest also grants `CHANGE_WIFI_MULTICAST_STATE`. While the device API is advertised, PRG32-QT holds an
Android Wi-Fi multicast lock so DNS-SD browse/resolve requests reach the Qt mDNS responder; the lock is released
when the advertiser stops.

The Android player reads system-bar and display-cutout `WindowInsets`, keeps all setup/player controls inside
that safe region, and hides the desktop fullscreen preference and button.

## Android TV

Android TV reuses the Android ARM64 Qt kit and SDK/NDK requirements:

```sh
./scripts/build-android-tv.sh
```

The APK below `build-android-tv/android-build/build/outputs/apk/` uses application ID
`org.riscvprg32.prg32qt.tv`. Its manifest requires Leanback, makes touch optional, fixes landscape orientation,
and advertises a TV banner. Its activity reapplies immersive fullscreen whenever it regains focus. In the
player, remote/gamepad keys feed the PRG32 D-pad, A, B and Select masks. The game surface is letterboxed to
320:200 and navigation/touch chrome is hidden.
Android TV uses the same multicast permission, lock lifetime, and `_prg32._tcp.local.` contract as Android.
