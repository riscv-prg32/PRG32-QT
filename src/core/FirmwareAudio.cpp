#include "FirmwareAudio.h"
#include <algorithm>
#include <cstring>

extern "C" {
#include "audio_port.h"
#include "prg32_audio.h"
}

namespace prg32 {
namespace {
// The portable ABI's audio entries: #5-#25 since ABI 1.0, and #151-#178 since ABI 1.10-1.15
// (components/prg32/include/prg32_abi_index.h, PRG32 SDK development 41769e3).
constexpr uint32_t FirstAudioCall = 5;
constexpr uint32_t LastAudioCall = 25;
constexpr uint32_t FirstExtendedAudioCall = 151;
constexpr uint32_t LastExtendedAudioCall = 178;

bool isAudioCall(uint32_t index) {
    return (index >= FirstAudioCall && index <= LastAudioCall) ||
           (index >= FirstExtendedAudioCall && index <= LastExtendedAudioCall);
}

/** The cartridge's AUD0 block, where the console looks for it: after the header and the code. */
std::vector<uint8_t> audioBlockOf(std::span<const uint8_t> data) {
    if (data.size() < 20)
        return {};
    const uint32_t headerSize = uint32_t(data[8]) | uint32_t(data[9]) << 8;
    const uint32_t codeSize =
        uint32_t(data[16]) | uint32_t(data[17]) << 8 | uint32_t(data[18]) << 16 | uint32_t(data[19]) << 24;
    const uint64_t offset = uint64_t(headerSize) + codeSize;
    if (offset + 40 > data.size() || std::memcmp(data.data() + offset, "AUD0", 4) != 0)
        return {};
    const uint8_t* block = data.data() + offset;
    const uint32_t blockSize = uint32_t(block[36]) | uint32_t(block[37]) << 8 | uint32_t(block[38]) << 16 |
                               uint32_t(block[39]) << 24;
    if (blockSize < 40 || offset + blockSize > data.size())
        return {};
    return {block, block + blockSize};
}
} // namespace

bool FirmwareAudio::attach(Runtime& runtime,
                           const Cartridge& parsed,
                           std::span<const uint8_t> image,
                           std::string& error) {
    runtime_ = &runtime;
    frames_ = 0;
    audioNanoseconds_ = 0;
    if (prg32_kit_audio_start() != 0) {
        error = "the audio engine did not start";
        return false;
    }
    // Cartridge::parse sets audio() only for a validated block under the PRG2 header's FlagAudioBlock,
    // as the console's loader requires. Any other trailing AUD0 bytes never reach the engine.
    block_ = parsed.audio() ? audioBlockOf(image) : std::vector<uint8_t>{};
    if (prg32_kit_audio_load(block_.data(), block_.size()) != 0) {
        error = "failed to load cartridge AUDIO block";
        return false;
    }
    runtime.setHostHooks([this](uint32_t i) { before(i); }, [this](uint32_t i) { after(i); });
    return true;
}

void FirmwareAudio::frameDone() {
    ++frames_;
    catchUp();
}

void FirmwareAudio::catchUp() {
    advanceTo(frames_ * VirtualClock::FramePeriodNanoseconds);
}

void FirmwareAudio::advanceTo(uint64_t nanoseconds) {
    constexpr uint64_t NanosecondsPerMillisecond = 1000000ull;
    // prg32_kit_audio_advance_ms() takes a 32-bit count; one minute bounds a single catch-up.
    constexpr uint64_t MaximumAdvanceMilliseconds = 60000;
    if (nanoseconds <= audioNanoseconds_)
        return;
    const uint64_t ms = (nanoseconds - audioNanoseconds_) / NanosecondsPerMillisecond;
    if (ms == 0)
        return;
    audioNanoseconds_ += ms * NanosecondsPerMillisecond;
    prg32_kit_audio_advance_ms(uint32_t(std::min<uint64_t>(ms, MaximumAdvanceMilliseconds)));
}

std::vector<int16_t> FirmwareAudio::take() {
    const size_t frames = prg32_kit_audio_frames();
    const int16_t* pcm = prg32_kit_audio_pcm();
    std::vector<int16_t> out(pcm, pcm + frames * 2);
    prg32_kit_audio_clear();
    return out;
}

uint64_t FirmwareAudio::pcmHash() const {
    return prg32_kit_audio_hash();
}

void FirmwareAudio::before(uint32_t index) {
    if (!isAudioCall(index))
        return;
    catchUp(); // the call takes effect at the start of the frame that makes it
    for (int n = 0; n < 8; ++n)
        args_[n] = runtime_->registerValue(10 + n);
}

void FirmwareAudio::after(uint32_t index) {
    if (!isAudioCall(index))
        return;
    if (index >= FirstExtendedAudioCall) {
        afterExtended(index);
        return;
    }
    const uint32_t* a = args_;
    auto& runtime = *runtime_;
    auto u8 = [](uint32_t v) { return uint8_t(v); };
    auto i8 = [](uint32_t v) { return int8_t(uint8_t(v)); };
    switch (index) {
    case 5: // prg32_buzzer_tone, prg32_buzzer_play_notes, prg32_buzzer_sample_u8: retired by ABI 1.18, silent
    case 7:
    case 8:
        ++buzzerCalls_;
        break;
    case 6:
        prg32_audio_note(u8(a[0]), u8(a[1]), u8(a[2]), u8(a[3]), a[4]);
        break;
    case 9: {
        prg32_audio_config_t config{};
        config.sample_rate = SampleRate;
        config.mode = PRG32_AUDIO_MODE_STEREO;
        config.max_voices = 8;
        if (a[0]) {
            const auto bytes = runtime.debugMemory(a[0], 9);
            if (bytes.size() == 9) {
                const uint32_t mode = uint32_t(bytes[4]) | uint32_t(bytes[5]) << 8;
                config.mode = mode == PRG32_AUDIO_MODE_MONO ? PRG32_AUDIO_MODE_MONO : PRG32_AUDIO_MODE_STEREO;
                config.max_voices = bytes[8] && bytes[8] < 8 ? bytes[8] : 8;
            }
        }
        config.gpio_bclk = config.gpio_lrclk = config.gpio_data = config.gpio_sd = -1;
        runtime.setHostResult(prg32_audio_init(&config) ? 1 : 0);
        break;
    }
    case 10:
        prg32_audio_shutdown();
        break;
    case 11:
        runtime.setHostResult(uint32_t(prg32_audio_get_mode()));
        break;
    case 12:
        runtime.setHostResult(uint32_t(prg32_audio_play_sample(uint16_t(a[0]), u8(a[1]), uint16_t(a[2]))));
        break;
    case 13:
        runtime.setHostResult(
            uint32_t(prg32_audio_play_sample_pan(uint16_t(a[0]), u8(a[1]), uint16_t(a[2]), i8(a[3]))));
        break;
    case 14:
        prg32_audio_stop_channel(int32_t(a[0]));
        break;
    case 15:
        prg32_audio_stop_all();
        break;
    case 16:
        prg32_audio_note_on(u8(a[0]), u8(a[1]), u8(a[2]), u8(a[3]));
        break;
    case 17:
        prg32_audio_note_on_pan(u8(a[0]), u8(a[1]), u8(a[2]), u8(a[3]), i8(a[4]));
        break;
    case 18:
        prg32_audio_note_off(u8(a[0]));
        break;
    case 19: {
        const uint32_t count = std::min<uint32_t>(a[4], 256);
        const auto bytes = runtime.debugMemory(a[3], size_t(count) * 4);
        std::vector<prg32_midi_note_t> notes;
        for (size_t n = 0; n + 4 <= bytes.size(); n += 4)
            notes.push_back({bytes[n], uint16_t(bytes[n + 2] | bytes[n + 3] << 8)});
        prg32_audio_notes(u8(a[0]), u8(a[1]), u8(a[2]), notes.data(), notes.size());
        break;
    }
    case 20:
        prg32_audio_play_track(uint16_t(a[0]));
        break;
    case 21:
        prg32_audio_stop_track();
        break;
    case 22:
        prg32_audio_set_tempo(uint16_t(a[0]));
        break;
    case 23:
        prg32_audio_set_master_volume(u8(a[0]));
        break;
    case 24:
        prg32_audio_set_channel_volume(u8(a[0]), u8(a[1]));
        break;
    case 25:
        prg32_audio_set_channel_pan(u8(a[0]), i8(a[1]));
        break;
    default:
        break;
    }
}
void FirmwareAudio::afterExtended(uint32_t index) {
    // Arguments arrive in a0-a7 as the RISC-V calling convention passes them; narrower C parameters are
    // the low bits of each register. Every result goes back in a0.
    const uint32_t* a = args_;
    auto& runtime = *runtime_;
    auto u8 = [](uint32_t value) { return uint8_t(value); };
    auto u16 = [](uint32_t value) { return uint16_t(value); };
    auto i8 = [](uint32_t value) { return int8_t(uint8_t(value)); };
    auto i32 = [](uint32_t value) { return int32_t(value); };
    auto result = [&](int32_t value) { runtime.setHostResult(uint32_t(value)); };
    switch (index) {
    case 151: // prg32_audio_set_bus_volume(bus, volume)
        prg32_audio_set_bus_volume(u8(a[0]), u8(a[1]));
        break;
    case 152: // prg32_audio_set_channel_bus(channel, bus)
        prg32_audio_set_channel_bus(u8(a[0]), u8(a[1]));
        break;
    case 153: // prg32_audio_loss_count(kind)
        runtime.setHostResult(prg32_audio_loss_count(u8(a[0])));
        break;
    case 154: // prg32_audio_free_voices()
        runtime.setHostResult(prg32_audio_free_voices());
        break;
    case 155: // prg32_audio_clock_ms()
        runtime.setHostResult(prg32_audio_clock_ms());
        break;
    case 156: // prg32_audio_note_at(at_ms, channel, instrument, note, volume, duration_ms)
        result(prg32_audio_note_at(a[0], u8(a[1]), u8(a[2]), u8(a[3]), u8(a[4]), a[5]));
        break;
    case 157: // prg32_audio_note_off_at(at_ms, channel)
        result(prg32_audio_note_off_at(a[0], u8(a[1])));
        break;
    case 158: // prg32_audio_play_sample_at(at_ms, sample_id, volume, pitch, pan)
        result(prg32_audio_play_sample_at(a[0], u16(a[1]), u8(a[2]), u16(a[3]), i8(a[4])));
        break;
    case 159: // prg32_audio_voice_count()
        runtime.setHostResult(prg32_audio_voice_count());
        break;
    case 160: // prg32_audio_reserve_voices(bus, count)
        result(prg32_audio_reserve_voices(u8(a[0]), u8(a[1])));
        break;
    case 161: // prg32_audio_bus_voices(bus)
        runtime.setHostResult(prg32_audio_bus_voices(u8(a[0])));
        break;
    case 162: {
        // prg32_audio_mod_play(mod, size, flags). As on the console, the player reads the module where the
        // cartridge keeps it while it plays, so it gets a pointer into guest memory. That memory stays put
        // until the next Runtime::load, and attach() restarts the engine (stopping the module) before then.
        const uint8_t* module = runtime.guestBytes(a[0], a[1]);
        result(module ? prg32_audio_mod_play(module, a[1], u8(a[2])) : PRG32_AUDIO_MOD_ERR_ARGS);
        break;
    }
    case 163: // prg32_audio_mod_stop()
        prg32_audio_mod_stop();
        break;
    case 164: // prg32_audio_mod_position()
        runtime.setHostResult(prg32_audio_mod_position());
        break;
    case 165: // prg32_audio_set_mix_mode(mode)
        result(prg32_audio_set_mix_mode(u8(a[0])));
        break;
    case 166: // prg32_audio_set_channel_volume_at(at_ms, channel, volume)
        result(prg32_audio_set_channel_volume_at(a[0], u8(a[1]), u8(a[2])));
        break;
    case 167: // prg32_audio_set_channel_pan_at(at_ms, channel, pan)
        result(prg32_audio_set_channel_pan_at(a[0], u8(a[1]), i8(a[2])));
        break;
    case 168: // prg32_audio_set_bus_volume_at(at_ms, bus, volume)
        result(prg32_audio_set_bus_volume_at(a[0], u8(a[1]), u8(a[2])));
        break;
    case 169: // prg32_audio_set_tempo_at(at_ms, bpm)
        result(prg32_audio_set_tempo_at(a[0], u16(a[1])));
        break;
    case 170: // prg32_audio_play_sample_handle(sample_id, volume, pitch, pan)
        result(prg32_audio_play_sample_handle(u16(a[0]), u8(a[1]), u16(a[2]), i8(a[3])));
        break;
    case 171: // prg32_audio_note_handle(channel, instrument, note, volume, duration_ms)
        result(prg32_audio_note_handle(u8(a[0]), u8(a[1]), u8(a[2]), u8(a[3]), a[4]));
        break;
    case 172: // prg32_audio_voice_playing(handle)
        result(prg32_audio_voice_playing(i32(a[0])));
        break;
    case 173: // prg32_audio_voice_stop(handle)
        result(prg32_audio_voice_stop(i32(a[0])));
        break;
    case 174: // prg32_audio_voice_release(handle)
        result(prg32_audio_voice_release(i32(a[0])));
        break;
    case 175: // prg32_audio_voice_set_volume(handle, volume)
        result(prg32_audio_voice_set_volume(i32(a[0]), u8(a[1])));
        break;
    case 176: // prg32_audio_voice_set_pan(handle, pan)
        result(prg32_audio_voice_set_pan(i32(a[0]), i8(a[1])));
        break;
    case 177: // prg32_audio_voice_set_pitch(handle, pitch)
        result(prg32_audio_voice_set_pitch(i32(a[0]), u16(a[1])));
        break;
    case 178: // prg32_audio_release_sample(sample_id)
        result(prg32_audio_release_sample(u16(a[0])));
        break;
    default:
        break;
    }
}
} // namespace prg32
