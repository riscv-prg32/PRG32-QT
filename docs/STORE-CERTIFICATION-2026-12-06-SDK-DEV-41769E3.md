# SDK development 41769e3 Store certification — 2026-12-06

The working tree under test aligns PRG32-QT with PRG32 SDK `development` `41769e3` (ABI 1.16, hash `0x61cd4735`,
181 calls). The Apple Silicon macOS host (M4 Max, macOS 26) used the arm64 Release headless runner from
`build-macos-release`, the default Store, 900 frames, media verification, the standard input sweep, and one shared
`--cache-dir` filled by the Accurate run from an empty folder, so both runs certified identical package bytes.
`px/hash` records final non-black pixels and distinct framebuffer hashes; `events/pcm` records audio events and PCM
samples. No listening check was performed, so these counters do not claim audible output.

Summary: Accurate and Unlimited both `catalog=38 passed=36 skipped_nonportable=2 failed=0`.

The performance columns come from a separate 300-frame Accurate run of each package (`PERF` line of
`prg32qt-headless`, load average about 1.5). *Late frames* are frames whose guest work exceeded the modelled
ESP32-C6 budget (160 MHz, 33 ms): they are slow on the console too, and are a property of the cartridge, not of the
host. Host time over 33 ms per frame is the host falling behind 30 FPS: only Pompeii, at 34 ms on average.

| Cartridge | Version | Accurate px/hash | Accurate events/pcm | Unlimited px/hash | Unlimited events/pcm | Instructions/frame | Host µs/frame (max) | Late frames /300 | Result |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---|
| `it.uniparthenope.asteroids` | 1.0.0 | 567/60 | 0/0 | 567/60 | 0/0 | 125 | 1 (4) | 0 | Pass |
| `it.uniparthenope.audiotest` | 1.0.0 | 3834/10 | 87/0 | 3834/10 | 87/0 | 197 | 3 (7) | 0 | Pass |
| `org.riscv-prg32.azzurra-pro-tennis` | 2.2.0 | 64000/46 | 334/0 | 64000/2 | 13/0 | 13,738 | 60 (10,300) | 1 | Pass |
| `it.uniparthenope.bachdemo` | 1.0.0 | 12183/19 | 814/0 | 9495/3 | 475/0 | 854 | 9 (16) | 0 | Pass |
| `it.uniparthenope.blackjack` | 1.0.0 | 64000/17 | 239/0 | 64000/17 | 239/0 | 932 | 8 (19) | 0 | Pass |
| `it.uniparthenope.breakout` | 1.0.0 | 3599/60 | 0/0 | 3599/60 | 0/0 | 278 | 2 (5) | 0 | Pass |
| `prg32.cockroaches` | 2.0.1 | 62274/49 | 835/0 | 57370/1 | 6/0 | 72,947 | 306 (4,950) | 0 | Pass |
| `it.uniparthenope.debris` | 1.0.0 | 7765/54 | 14/0 | 7765/54 | 14/0 | 2,829 | 15 (22) | 0 | Pass |
| `it.uniparthenope.devicedemo` | 1.0.0 | 26164/44 | 22/0 | 26164/31 | 22/0 | 332 | 15 (25) | 0 | Pass |
| `org.riscv-prg32.drumfight-napoli97` | 1.1.0 | 31476/54 | 179/514810 | 31476/10 | 21/70551 | 460 | 1 (69) | 0 | Pass |
| `org.riscv-prg32.dukesofduchesca-napoli97` | 2.4.0 | 60890/44 | 841/0 | 60271/12 | 63/0 | 14,806 | 75 (93) | 0 | Pass |
| `org.riscv-prg32.entomo-napoli2010` | 1.0.0 | 64000/54 | 537/0 | 64000/54 | 156/0 | 4,168,370 | 16,721 (18,382) | 300 | Pass |
| `org.riscv-prg32.fairwind-napoli97` | 5.0.0 | 64000/49 | 1262/0 | 64000/49 | 95/0 | 258,514 | 1,134 (1,300) | 0 | Pass |
| `it.uniparthenope.frogger` | 1.0.0 | 63998/58 | 1/0 | 63998/58 | 1/0 | 928 | 6 (18) | 0 | Pass |
| `org.riscv-prg32.galleria2007` | 0.2.0 | 55990/46 | 268/14599 | 26977/6 | 7/0 | 2,168,948 | 8,937 (12,019) | 0 | Pass |
| `org.riscv-prg32.galleria2007.en` | 0.2.0 | 56000/46 | 268/14599 | 27087/6 | 7/0 | 2,202,148 | 8,896 (12,370) | 0 | Pass |
| `org.uniparthenope.prg32.inputtester` | 1.0.0 | 1169/11 | 64/0 | 1169/11 | 64/0 | 48 | 0 (3) | 0 | Pass |
| `org.uniparthenope.prg32.moana-lemon-apocalypse` | 1.1.0 | 64000/49 | 575/830200 | 64000/49 | 575/830200 | 197,442 | 963 (1,094) | 0 | Pass |
| `org.riscv-prg32.naprider-napoli97` | 2.0.0 | 49963/45 | 537/0 | 49963/45 | 60/0 | 10,761 | 150 (189) | 0 | Pass |
| `org.riscv-prg32.outbun-napoli97` | 1.1.0 | 64000/60 | 139/0 | 64000/60 | 34/0 | 704,933 | 2,987 (4,343) | 0 | Pass |
| `it.uniparthenope.pacman` | 1.0.0 | 5600/19 | 0/0 | 5600/19 | 0/0 | 296 | 2 (5) | 0 | Pass |
| `it.uniparthenope.platformer` | 1.0.0 | 62418/20 | 0/0 | 62418/11 | 0/0 | 448 | 25 (32) | 0 | Pass |
| `it.uniparthenope.poing` | 1.0.0 | 17435/53 | 8/0 | 17435/53 | 8/0 | 253,074 | 1,062 (1,142) | 0 | Pass |
| `org.riscv-prg32.pompeii` | 2.2.0 | 64000/60 | 886/0 | 64000/60 | 886/0 | 8,551,804 | 33,946 (40,049) | 300 | Pass |
| `it.uniparthenope.pong` | 1.0.0 | 1167/60 | 0/0 | 1167/60 | 0/0 | 163 | 1 (5) | 0 | Pass |
| `it.uniparthenope.raycaster` | 1.0.0 | 61562/51 | 0/0 | 61562/51 | 0/0 | 44,928 | 200 (215) | 0 | Pass |
| `org.riscv-prg32.sensational-soccer` | 1.1.0 | 64000/60 | 321/0 | 64000/60 | 191/0 | 89,311 | 445 (490) | 0 | Pass |
| `it.uniparthenope.performancetest` | 1.0.0 | 63211/13 | 0/0 | 63211/13 | 0/0 | 2,187 | 17 (40) | 0 | Pass |
| `org.riscv-prg32.skipass-madness-after-christmas` | 2.1.0 | 64000/40 | 1745/0 | 64000/7 | 372/0 | 486,470 | 1,993 (2,162) | 0 | Pass |
| `prg32.spacebeltmadness` | 1.1.0 | 64000/42 | 2143/130552 | 64000/42 | 295/83536 | 124,434 | 563 (1,097) | 0 | Pass |
| `it.uniparthenope.space_invaders` | 1.0.0 | - | - | - | - | - | - | - | Skipped (non-portable) |
| `org.riscv-prg32.spiriti-napoli97` | 3.0.0 | 64000/58 | 657/0 | 64000/4 | 49/0 | 14,494 | 136 (172) | 0 | Pass |
| `it.uniparthenope.terraforge` | 1.0.0 | - | - | - | - | - | - | - | Skipped (non-portable) |
| `org.riscv-prg32.the-trerrote-connection` | 1.1.1 | 64000/31 | 1116/0 | 64000/1 | 0/0 | 9,104 | 37 (8,199) | 0 | Pass |
| `it.uniparthenope.grendizer_c` | 1.0.0 | 64000/36 | 318/0 | 64000/36 | 318/0 | 6,240 | 27 (53) | 0 | Pass |
| `it.uniparthenope.wing_commander` | 1.0.0 | 17043/60 | 68/0 | 17043/60 | 68/0 | 647 | 33 (39) | 0 | Pass |
| `org.riscv-prg32.you-have-got-pizza-deluxe` | 1.0.0 | 64000/40 | 541/0 | 64000/1 | 0/0 | 6,344 | 31 (86) | 0 | Pass |
| `it.uniparthenope.youhavegotpizza` | 1.0.0 | 55598/52 | 18/0 | 55598/52 | 18/0 | 4,064 | 25 (40) | 0 | Pass |

## Multiplayer

`scripts/store-multiplayer.py --server wss://multi.prg32.uniparthenope.it --consoles 2`:
`multiplayer_catalog=8 passed=8 failed=0` (Azzurra's Pro Tennis Challenge 2.2.0, Drumfight 1.1.0, FairWind 5.0.0,
Galleria 2007 0.2.0 and its English edition, OutBun 1.1.0, Sensational Soccer 1.1.0, Skipass Madness 2.1.0). Every
console was admitted with its own player ID and saw the other as a peer. The iPhone runs are in `docs/TESTING.md`.
