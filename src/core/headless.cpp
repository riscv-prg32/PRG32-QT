#include "Cartridge.h"
#include "Runtime.h"
#include <cstdio>
#ifdef PRG32QT_FIRMWARE_AUDIO
#include "FirmwareAudio.h"
#endif
#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <set>

namespace {
class AuditAudioSink final : public prg32::AudioSink {
  public:
    void configure(int) override {
        ++events;
    }
    void shutdown() override {
    }
    void tone(double, int, uint8_t) override {
        ++events;
    }
    void noteOn(int, int, uint8_t, int8_t) override {
        ++events;
    }
    void synthNoteOn(int, int, uint8_t, int8_t, prg32::SynthParameters) override {
        ++events;
    }
    void noteOff(int) override {
        ++events;
    }
    void playPCM(int, const std::vector<float>& samples, double, double, uint8_t, int8_t, int, int) override {
        ++events;
        pcmSamples += samples.size();
    }
    void stop(int) override {
        ++events;
    }
    void stopAll() override {
        ++events;
    }
    void setMasterVolume(uint8_t) override {
        ++events;
    }
    void setChannelVolume(int, uint8_t) override {
        ++events;
    }
    void setChannelPan(int, int8_t) override {
        ++events;
    }
    uint64_t events = 0;
    uint64_t pcmSamples = 0;
};

uint64_t framebufferHash(const std::vector<uint16_t>& pixels) {
    uint64_t hash = 1469598103934665603ull;
    for (uint16_t pixel : pixels) {
        hash ^= pixel;
        hash *= 1099511628211ull;
    }
    return hash;
}
} // namespace

/**
 * Keep `saves` in `directory` as the app keeps them in PRG32Saves/: one `.prg32sav` container per save, named
 * `<application identity in hexadecimal>-<slot>.prg32sav`. Containers already there are read first; damaged
 * ones are reported and skipped.
 */
void useSaveDirectory(prg32::SaveStore& saves, const std::filesystem::path& directory) {
    std::error_code error;
    std::filesystem::create_directories(directory, error);
    for (const auto& file : std::filesystem::directory_iterator(directory, error)) {
        if (file.path().extension() != ".prg32sav")
            continue;
        std::ifstream input(file.path(), std::ios::binary);
        const std::vector<uint8_t> container{std::istreambuf_iterator<char>(input), {}};
        if (const char* reason = saves.restore(container))
            std::cerr << "save " << file.path().filename().string() << " ignored: " << reason << "\n";
    }
    saves.setPersist(
        [directory](const std::string& app, uint32_t slot, const std::vector<uint8_t>* container) {
            std::string name;
            for (const char character : app) {
                constexpr char HexDigits[] = "0123456789abcdef";
                constexpr unsigned NibbleBits = 4;
                constexpr unsigned NibbleMask = 0xf;
                name.push_back(HexDigits[uint8_t(character) >> NibbleBits]);
                name.push_back(HexDigits[uint8_t(character) & NibbleMask]);
            }
            const std::filesystem::path path = directory / (name + "-" + std::to_string(slot) + ".prg32sav");
            std::error_code removeError;
            if (!container)
                return std::filesystem::remove(path, removeError) || !removeError;
            // Written whole to a temporary file next to it, then renamed over it, so an interrupted run
            // leaves the old or the new save. The temporary name does not end in .prg32sav, so it is never
            // loaded. (The app's SaveFiles also flushes the file to the disk before the rename; this test
            // runner relies on the operating system's buffers.)
            std::filesystem::path temporary = path;
            temporary += ".tmp";
            {
                std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
                output.write(reinterpret_cast<const char*>(container->data()),
                             std::streamsize(container->size()));
                output.flush();
                if (!output)
                    return false;
            }
            std::error_code renameError;
            std::filesystem::rename(temporary, path, renameError);
            return !renameError;
        });
}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr
            << "usage: prg32qt-headless file.prg32 [frames] [--require-performance] [--verify-media] "
               "[--unlimited] [--input frame:mask] [--dump-ppm path] [--audio-wav path] [--save-dir path] "
               "[--type text] [--mouse frame:dx,dy,wheel,buttons]\n";
        return 2;
    }
    std::ifstream f(argv[1], std::ios::binary);
    std::vector<uint8_t> b((std::istreambuf_iterator<char>(f)), {});
    std::string e;
    auto c = prg32::Cartridge::parse(b, e);
    if (!c) {
        std::cerr << e << "\n";
        return 3;
    }
    prg32::Runtime r;
    AuditAudioSink audio;
    r.setAudioSink(&audio);
    // An empty save store in memory, as a console with nothing saved yet: a cartridge's saves work during
    // the run and are gone after it, unless --save-dir keeps them in a folder.
    prg32::SaveStore saves;
    r.setSaveStore(&saves);
#ifdef PRG32QT_FIRMWARE_AUDIO
    // The PRG32 firmware's audio engine makes the sound (AuditAudioSink only counts).
    prg32::FirmwareAudio firmwareAudio;
    if (!firmwareAudio.attach(r, *c, b, e)) {
        std::cerr << e << "\n";
        return 4;
    }
    std::vector<int16_t> pcm;
#endif
    int frames = argc > 2 ? std::stoi(argv[2]) : 300;
    bool verifyMedia = false;
    bool requirePerformance = false;
    bool unlimited = false;
    std::map<int, uint32_t> scriptedInput;
    // --mouse: movement for prg32_read_mouse() (ABI #180) and the buttons held from that frame on.
    struct MouseStep {
        int dx = 0, dy = 0, wheel = 0;
        unsigned buttons = 0;
    };
    std::map<int, MouseStep> scriptedMouse;
    std::string dumpPath;
    std::string audioPath;
    std::string typedText;
    for (int argument = 3; argument < argc; ++argument) {
        std::string option = argv[argument];
        verifyMedia |= option == "--verify-media";
        requirePerformance |= option == "--require-performance";
        unlimited |= option == "--unlimited";
        if (option == "--input" && argument + 1 < argc) {
            std::string value = argv[++argument];
            size_t separator = value.find(':');
            if (separator == std::string::npos) {
                std::cerr << "invalid --input value; expected frame:mask\n";
                return 2;
            }
            scriptedInput[std::stoi(value.substr(0, separator))] =
                uint32_t(std::stoul(value.substr(separator + 1), nullptr, 0));
        }
        if (option == "--mouse" && argument + 1 < argc) {
            int frame = 0;
            MouseStep step;
            constexpr int StepFields = 5;
            if (std::sscanf(argv[++argument],
                            "%d:%d,%d,%d,%u",
                            &frame,
                            &step.dx,
                            &step.dy,
                            &step.wheel,
                            &step.buttons) != StepFields) {
                std::cerr << "invalid --mouse value; expected frame:dx,dy,wheel,buttons\n";
                return 2;
            }
            scriptedMouse[frame] = step;
        }
        if (option == "--dump-ppm" && argument + 1 < argc)
            dumpPath = argv[++argument];
        if (option == "--audio-wav" && argument + 1 < argc)
            audioPath = argv[++argument];
        if (option == "--save-dir" && argument + 1 < argc)
            useSaveDirectory(saves, argv[++argument]);
        if (option == "--type" && argument + 1 < argc)
            typedText = argv[++argument];
    }
    // Without --mouse the run has no mouse, as an ESP32-C6 or QEMU.
    r.setMousePresent(!scriptedMouse.empty());
    // Saves (ABI #144-#150) are read from --save-dir from init on; without it they live in memory only.
    if (!r.load(*c, e)) {
        std::cerr << e << "\n";
        return 4;
    }
    // Text for prg32_read_key (ABI #179), typed after the load (which drops earlier keys) and before init;
    // a newline is PRG32_KEY_ENTER.
    std::vector<uint16_t> typedKeys;
    for (const char character : typedText) {
        const uint16_t key = prg32::Runtime::typeCharacter(uint8_t(character));
        if (key == 0) {
            std::cerr << "--type: cannot type character " << int(uint8_t(character)) << "\n";
            return 2;
        }
        typedKeys.push_back(key);
    }
    size_t pendingKeys = 0;
    if (!r.typeKeys(typedKeys, pendingKeys)) {
        std::cerr << "--type: more than " << prg32::Runtime::TypedKeyQueueSize << " keys\n";
        return 2;
    }
    if (!r.init(e)) {
        std::cerr << e << "\n";
        return 4;
    }
    if (unlimited)
        r.setPerformanceMode(prg32::PerformanceMode::Unlimited);
    constexpr std::array<uint32_t, 10> inputSequence = {0, 1, 2, 4, 8, 16, 32, 64, 17, 34};
    std::set<uint64_t> frameHashes;
    size_t maximumNonBlackPixels = 0;
    // Host cost of each update/draw cycle, for the PERF line: the 33 ms frame period is the budget a
    // real-time host has for one frame.
    uint64_t hostFrameMicrosecondsTotal = 0;
    uint64_t hostFrameMicrosecondsMaximum = 0;
    const uint64_t instructionsBefore = r.retiredInstructions();
    for (int i = 0; i < frames; i++) {
        uint32_t input = verifyMedia ? inputSequence[size_t(i / 30) % inputSequence.size()] : 0;
        if (auto scripted = scriptedInput.find(i); scripted != scriptedInput.end())
            input = scripted->second;
        if (auto scripted = scriptedMouse.find(i); scripted != scriptedMouse.end()) {
            r.moveMouse(scripted->second.dx, scripted->second.dy, scripted->second.wheel);
            r.setMouseButtons(uint8_t(scripted->second.buttons));
        }
        const auto frameStart = std::chrono::steady_clock::now();
        if (!r.frame(input, e)) {
            std::cerr << "frame " << i << ": " << e << "\n";
            return 5;
        }
        const auto frameMicroseconds = uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
                                                    std::chrono::steady_clock::now() - frameStart)
                                                    .count());
        hostFrameMicrosecondsTotal += frameMicroseconds;
        hostFrameMicrosecondsMaximum = std::max(hostFrameMicrosecondsMaximum, frameMicroseconds);
#ifdef PRG32QT_FIRMWARE_AUDIO
        firmwareAudio.frameDone();
        auto mixed = firmwareAudio.take();
        if (!audioPath.empty())
            pcm.insert(pcm.end(), mixed.begin(), mixed.end());
#endif
        if (verifyMedia && i % 15 == 0) {
            const auto& pixels = r.framebuffer().rgb565Pixels();
            frameHashes.insert(framebufferHash(pixels));
            maximumNonBlackPixels = std::max(
                maximumNonBlackPixels, size_t(std::count_if(pixels.begin(), pixels.end(), [](uint16_t pixel) {
                    return pixel != 0;
                })));
        }
    }
    if (!dumpPath.empty()) {
        std::ofstream output(dumpPath, std::ios::binary);
        output << "P6\n" << prg32::Framebuffer::Width << " " << prg32::Framebuffer::Height << "\n255\n";
        for (uint16_t pixel : r.framebuffer().rgb565Pixels()) {
            const std::array<char, 3> rgb = {char(((pixel >> 11) & 31) * 255 / 31),
                                             char(((pixel >> 5) & 63) * 255 / 63),
                                             char((pixel & 31) * 255 / 31)};
            output.write(rgb.data(), rgb.size());
        }
    }
    if (requirePerformance && r.performance().state != 2) {
        std::cerr << "performance suite did not complete (state " << r.performance().state << ")\n";
        return 6;
    }
    std::cout << c->name() << ": OK (" << frames << " frames)\n";
    if (frames > 0) {
        const uint64_t frameCount = uint64_t(frames);
        std::cout << "PERF instructions_per_frame="
                  << (r.retiredInstructions() - instructionsBefore) / frameCount
                  << " host_us_per_frame=" << hostFrameMicrosecondsTotal / frameCount
                  << " host_us_max=" << hostFrameMicrosecondsMaximum << " late_frames=" << r.lateFrames()
                  << "\n";
    }
#ifdef PRG32QT_FIRMWARE_AUDIO
    {
        char hash[17];
        std::snprintf(hash, sizeof hash, "%016llx", static_cast<unsigned long long>(firmwareAudio.pcmHash()));
        std::cout << "AUDIO engine=prg32-firmware pcm_fnv1a=" << hash
                  << " obsolete_buzzer_calls=" << firmwareAudio.obsoleteBuzzerCalls() << "\n";
    }
    if (!audioPath.empty()) {
        // 22050 Hz, signed 16-bit, stereo WAV.
        std::ofstream output(audioPath, std::ios::binary);
        const uint32_t bytes = uint32_t(pcm.size() * 2);
        auto u32 = [&](uint32_t v) { output.write(reinterpret_cast<const char*>(&v), 4); };
        auto u16 = [&](uint16_t v) { output.write(reinterpret_cast<const char*>(&v), 2); };
        output.write("RIFF", 4);
        u32(36 + bytes);
        output.write("WAVEfmt ", 8);
        u32(16);
        u16(1);
        u16(2);
        u32(prg32::FirmwareAudio::SampleRate);
        u32(prg32::FirmwareAudio::SampleRate * 4);
        u16(4);
        u16(16);
        output.write("data", 4);
        u32(bytes);
        output.write(reinterpret_cast<const char*>(pcm.data()), std::streamsize(bytes));
    }
#else
    if (!audioPath.empty())
        std::cerr << "--audio-wav needs a build with PRG32QT_FIRMWARE_AUDIO=ON\n";
#endif
    if (verifyMedia) {
        std::cout << "MEDIA graphics_non_black=" << maximumNonBlackPixels
                  << " unique_frame_hashes=" << frameHashes.size() << " audio_declared=" << bool(c->audio())
                  << " audio_events=" << audio.events << " pcm_samples=" << audio.pcmSamples << "\n";
        if (maximumNonBlackPixels == 0) {
            std::cerr << "media verification found no rendered pixels\n";
            return 7;
        }
    }
    return 0;
}
