# Phase F save store alignment — 2026-12-07

PRG32-QT's save store brought up to the PRG32 firmware's save ABI at PRG32 `development` `2c75b69` (Phase F
increments 3 to 14; specification `docs/software/save_abi.md` and the save messages of
`docs/software/usb_protocol.md`). Host: Apple M4 Max, macOS 26, Homebrew Qt 6, the `scripts/build-macos.sh` build
in `build-macos-saves` (`PRG32-QT 0.4.1-dev.24+g97e4290` plus this change).

## What changed

| Rule (PRG32 spec section) | PRG32-QT |
|---|---|
| `PRG32_SAVE_ERR_BUSY` (-8), 1000 ms per application and slot ("Minimum Time Between Writes") | `SaveStore::write()`, `SaveStore::MinIntervalMs` |
| Feature `PRG32_FEATURE_SAVE_MIN_INTERVAL` (`1 << 21`), ABI 1.16 and hash `0x61cd4735` kept | `Runtime::FeatureSaveMinInterval` in `ProvidedFeatures` |
| A write or import equal to the stored save stores nothing, keeps the sequence ("Flash Wear") | `SaveStore::sameAsStored()` |
| SAVE_LIST `store` with `skipped` and `busy` ("Store Counters") | `appends`, `failures`, `skipped`, `busy`, `compactions` 0, `dirty` false; no flash bank fields |
| HELLO `capabilities` with `saves`; `runtime.uptime_ms`, `runtime.reset_reason` | `saves` (already there); uptime since the listener started; `UNKNOWN` |
| Durable, atomic persistence per user | `SaveFiles`: one `.prg32sav` per save under the app data folder, `QSaveFile` (temporary file, flush, rename); damaged files skipped |

## Unit tests

- `prg32qt_core` adds `testSaveSkipTrace()` and `testSaveIntervalTrace()`, ports of the firmware's golden traces
  `tests/golden/expected/save_skip.txt` and `save_interval.txt` with a stepped clock: every result and every
  `appends`/`skipped`/`busy` value of the traces' steps that apply to a host (no flash reads, compactions or
  injected read failures), including the 999 ms and 1000 ms edges, a refused write not restarting the time, a
  delete keeping it, imports neither limited nor starting it, a restart clearing it, and the 32-bit wrap.
- `prg32qt_save_files` (new, Qt Core): files follow writes, imports and deletes byte for byte; a new store loads
  them and continues the sequence; a bad CRC, a cut file, an oversized file and a non-container are skipped (4 of
  4) while intact saves load; a temporary file left by a crash is not read; an unwritable directory returns
  `PRG32_SAVE_ERR_IO` and keeps the previous save.

## Every directed transfer

PRG32-QT running with its device protocol on `127.0.0.1:8081`; QEMU ESP32-C3 machine started with
`python3 -m prg32 qemu run --no-audio` (device protocol `127.0.0.1:5555`, firmware `v1.8.1-69-gd24e17c-dirty`:
increment 13 and the then-uncommitted increment 14, which reports `uptime_ms` and `reset_reason`). From the PRG32
repository at `2c75b69`:

```bash
python3 -m prg32 save-matrix --target qt=socket://127.0.0.1:8081 --target qemu=socket://127.0.0.1:5555
python3 -m prg32 save-matrix --target qemu=socket://127.0.0.1:5555 --target qt=socket://127.0.0.1:8081
```

Both orders: 2 of 2 directed transfers equal except sequence and CRC, the 16 KiB save and the empty save
starting once from PRG32-QT and once from QEMU; test saves deleted, other saves unchanged.
Records: [`save-matrix-qt-first.txt`](save-matrix-qt-first.txt) and `.json`,
[`save-matrix-qemu-first.txt`](save-matrix-qemu-first.txt) and `.json`.

## Equal import, restart, HELLO

[`restart-check.txt`](restart-check.txt): a container imported twice kept sequence 9 and counted `skipped 1`;
after quitting PRG32-QT and launching it again, the export was byte-identical (312 bytes), and SAVE_DELETE left
no file in `PRG32Saves/`. [`hello.txt`](hello.txt): PRG32-QT HELLO lists `saves`, `uptime_ms`,
`reset_reason UNKNOWN`, ABI minor 16 and `cart_abi_features` `0x2fffdd` (bit 21 set).

The SDK's `save-list` prints `None` for the bank fields PRG32-QT does not report; the counters it does report
print as on the firmware.

## Whole Store

[`store-accurate.txt`](store-accurate.txt) and [`store-unlimited.txt`](store-unlimited.txt): every cartridge of the
default Store (IDs, versions, non-black pixels, distinct framebuffer hashes, audio events, PCM samples) with the
Release headless runner, 900 frames, `--verify-media` and the input sweep, one shared package cache. Both runs
`catalog=38 passed=36 skipped_nonportable=2 failed=0`; the Accurate counts equal the 2026-12-06 certification
(`docs/STORE-CERTIFICATION-2026-12-06-SDK-DEV-41769E3.md`) for all 36 portable cartridges, and 9 Unlimited rows
differ slightly, as Unlimited is paced by the host clock. An earlier run with the unoptimized runner of the app
build timed out on Pompeii (120 s limit). No listening check was performed.

## Not covered

- The ESP32-C6 and ESP32-P4 boards were not used (not touched without the user's approval), nor the QEMU ESP32-C6
  machine; the firmware targets' transfers among themselves are PRG32's increment 9 evidence.
- A real power cut during a save on the host: the atomic rename is checked by the unit test's left-over
  temporary file only.
