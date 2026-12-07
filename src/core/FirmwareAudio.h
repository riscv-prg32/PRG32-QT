#pragma once
// The PRG32 firmware's own audio engine (components/prg32_audio of the PRG32 SDK), driven by
// a Runtime's host calls, so PRG32-QT renders exactly what the console mixes: 8 voices, the
// SID-like synth and its filter, ADSR envelopes, 8- and 16-bit samples, the tracker, the MOD
// player, music and SFX buses, scheduled calls, voice handles, and the stereo mix.
// Built when PRG32QT_FIRMWARE_AUDIO is ON (CMake option; CMake fetches the pinned SDK sources
// unless PRG32_SDK_DIR names a checkout).
#include "Runtime.h"
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace prg32 {
class FirmwareAudio {
  public:
    static constexpr int SampleRate = 22050;

    /** Start the engine as the console does for a cartridge: its AUD0 block (if any) replaces the assets.
     *  The engine trusts the block's layout, so only a block that `parsed` declares through
     *  Cartridge::FlagAudioBlock and that AudioBlock::parse accepted reaches it; `image` must be the
     *  bytes `parsed` came from. The Runtime's own AudioSink must not make sound: the engine does. */
    bool
    attach(Runtime& runtime, const Cartridge& parsed, std::span<const uint8_t> image, std::string& error);
    /** Whether attach gave the engine a cartridge AUD0 block. */
    bool hasAudioBlock() const {
        return !block_.empty();
    }
    /** One frame (update + draw) has run: render the audio up to the next frame's start.
     *
     *  The scheduling boundary (the same in the PRG32 firmware under QEMU and in the
     *  Construction Kit's browser core): frame N, counting from 0 after init, starts at
     *  N x 33 ms, and every audio call made by init or by that frame takes effect at its
     *  start, whatever the instruction count. The engine renders whole 20 ms buffers. */
    void frameDone();
    /**
     * Render up to `nanoseconds` of cartridge time, in whole milliseconds, when that is later than the frames
     * have reached; earlier times do nothing. On the console the audio task mixes on its own real-time clock,
     * so a frame that runs late never starves the speaker. The live app calls this with its wall clock (plus
     * a small lead) to do the same; the headless runner does not, so its output stays deterministic.
     */
    void advanceTo(uint64_t nanoseconds);
    /** Cartridge time the engine has rendered up to, in nanoseconds since attach. */
    uint64_t audioNanoseconds() const {
        return audioNanoseconds_;
    }
    /** Interleaved signed 16-bit stereo frames mixed since the last take (left, right, ...). */
    std::vector<int16_t> take();
    /** 64-bit FNV-1a over every sample mixed since attach (equal on every build of the same sound). */
    uint64_t pcmHash() const;
    uint32_t obsoleteBuzzerCalls() const {
        return buzzerCalls_;
    }

  private:
    void before(uint32_t index);
    void after(uint32_t index);
    /** ABI #151-#178: buses, scheduled calls, voices, MOD playback, the per-bus mix, and voice handles. */
    void afterExtended(uint32_t index);
    void catchUp();
    Runtime* runtime_ = nullptr;
    std::vector<uint8_t> block_;
    uint64_t frames_ = 0;           // frames run since attach
    uint64_t audioNanoseconds_ = 0; // cartridge time the engine has reached
    uint32_t args_[8]{};
    uint32_t buzzerCalls_ = 0;
};
} // namespace prg32
