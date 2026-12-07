# Crackling Pompeii audio on the iPhone: diagnosis and fix, 2026-12-07

Reported on the iPhone 12 Pro Max (iPhone13,4, iOS, signed Release, Qt 6.8.3): hiss and cracks, only in Pompeii
2.2.1 (`org.riscv-prg32.pompeii`, ABI 1.16).

## Diagnosis

- The engine's own output is clean: `prg32qt-headless Pompeii.prg32 900 --audio-wav` (22,050 Hz stereo, 654,885
  frames) has no clipped sample, peak 13,549, and no sample-to-sample jump above 12,000.
- Pompeii is the Store's heaviest cartridge: 5.6 million instructions and 24 ms a frame on average (35 ms at most)
  in the Release headless runner on an Apple M4 Max; 40 to 50 ms a frame on the iPhone, where its title screen
  runs at 18 to 25 FPS.
- Before the fix (counters added to `/api/runtime`), the iPhone's output played 36,446 device frames of silence
  (about 0.75 s) in the first 7 s and 1,656 more in the next 7 s: the engine rendered only 33 ms per finished frame.
- With the engine on a wall clock alone, underruns stopped, but in 27 s the device took only 27.0 s of sound
  against about 30 s of real time, and 64,449 queued frames (2.9 s) were dropped from a full queue: Qt refills the
  2048-frame (43 ms) device buffer from the GUI thread, which a 49 ms frame blocks, so Core Audio played silence.

## Fix

`FirmwareAudio::advanceTo()` keeps the engine 120 ms ahead of a wall clock started at the first finished frame
after a load or resume; the device buffer is 250 ms; `QtAudioEngine::readData()` gives the device only the frames
the queue can fill while the engine streams.

## Results

| Run | FPS | Underrun device frames | Dropped frames | Device time against real time |
|---|---|---|---|---|
| iPhone, Pompeii title, before | 18 to 30 | 36,446 in 7 s, then 1,656 per 7 s | 0 | behind by the gaps |
| iPhone, after (wall clock only) | 24 to 30 | 0 | 64,449 in 27 s | 27.0 s in about 30 s |
| iPhone, after (final) | 19 to 21 | 0 in 54 s | 0 | 5.16 s per 5 s sample interval; queue steady at 2,200 to 4,400 frames |
| macOS app, unoptimized build, Pompeii | 7 (130 ms frames) | 4,096 at start only | 0 | 10.3 s per 10 s |

- `testFirmwareAudioAdvanceTo` passes; portable core CTest 5 of 5; macOS app CTest 9 of 9 run, 8 passed,
  multiplayer skipped; iOS signed Release `BUILD SUCCEEDED`.
- Whole Store, Release headless runner, Accurate, 900 frames, media verification and input sweep:
  `catalog=39 passed=37 skipped_nonportable=2 failed=0`, every row identical to the ABI 1.17 run
  ([store-accurate.txt](store-accurate.txt)): the headless path does not use the wall clock.
- Listening check (2026-12-07): the user listened to Pompeii on the iPhone 12 Pro Max's built-in speaker with the
  final build and reported it sounds clean (before: hiss and cracks). The iPhone 12 still cannot run Pompeii at
  30 FPS.
