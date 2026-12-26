# Mouse and cartridge slots: checks, 2026-12-26

`prg32_read_mouse()` (#180) and the slot calls #41 to #46, against PRG32 `development` `835581c` (`prg32_cart.c`,
`prg32_controller.c`, `prg32_input_common.c`). Host: Apple Silicon, macOS 26, Homebrew Qt 6.12 unless noted.

| Check | Result |
|---|---|
| Core CTest, Release with the firmware audio engine and Debug without it | 5 of 5 each |
| macOS app CTest | 11 run, 10 passed, `prg32qt_multiplayer` skipped without a server |
| `prg32qt_multiplayer` against a local PRG32 Multiplayer Server | passed |
| `prg32qt_console_service` and `prg32qt_mouse_input` sources built with Qt 6.8.3, the version CI uses | passed |
| iOS device build, unsigned | succeeded |

## PRG32-OS 1.4.0

The Store offers it only for `esp32c6`, so the whole-Store run still skips it; these runs used that package.

- Headless runner: 120 frames, then a scripted mouse (`--mouse`) that moved to the Carts icon and clicked it.
- App, with a separate home folder on Qt's offscreen display, and mouse events sent to its window by a test helper:
  started from `cart0`, it [listed the four stored cartridges with their icons](prg32os-slots.png); leaving the
  picture on the left brought its pointer to that side; a double click on Pong started it from `cart1`.
- A stored cartridge that requires an unknown feature: the same double click left PRG32-OS running, and
  `/api/games/select` answered 400 with the earlier cartridge still running. With a cartridge that can run in the
  same slot, the same double click started it.
- Found on the way: PRG32-OS stopped in its first frame ("load outside memory") because #28
  `prg32_wifi_current_ip()` returned NULL. The firmware always returns text, and so does this host now
  (`testNetworkText`).

## Whole Store

Release headless runner, 900 frames, media verification and input sweep: [Accurate](store-accurate.txt) and
[Unlimited](store-unlimited.txt) both `catalog=42 passed=39 skipped_nonportable=3 failed=0`. Not portable:
`space_invaders`, `terraforge` and PRG32-OS. Every Accurate row is identical to the
[ABI 1.22 record](../abi-1.22-console-services-2026-12-26/store-accurate.txt), apart from Christmas Fireplace 1.0.0,
which is new in the catalog. Unlimited follows the host's clock, and a few titles differ slightly.

## Not checked

A physical mouse, wheel and side buttons; a mouse on a phone, tablet or TV; Windows, Linux, Raspberry Pi OS, Android,
Android TV and Apple TV on devices (CI builds them).
