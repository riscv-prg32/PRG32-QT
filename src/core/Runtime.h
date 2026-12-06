// Portable PRG32 runtime interface joining cartridge execution to graphics, audio, input, and host ABI
// services.
#pragma once
#include "Audio.h"
#include "Cartridge.h"
#include "Framebuffer.h"
#include "Multiplayer.h"
#include "Rv32Cpu.h"
#include "SaveStore.h"
#include <array>
#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>
namespace prg32 {
/** Owns one cartridge execution session and implements all 181 entries of the PRG32 ABI 1.16 table. */
class Runtime {
  public:
    struct PerfCase {
        uint32_t index = 0, mode = 0, first = 0, frames = 0, min = 0, mean = 0, p50 = 0, p95 = 0, p99 = 0,
                 max = 0, missed = 0, update = 0, draw = 0, present = 0;
        std::string name, goal;
        std::vector<uint32_t> samples;
        uint64_t updateTotal = 0, drawTotal = 0, presentTotal = 0, frameTotal = 0;
    };
    struct PerfSnapshot {
        uint32_t state = 0, sequence = 0, suiteVersion = 0;
        uint64_t started = 0, ended = 0;
        std::string name;
        std::vector<PerfCase> cases;
    };
    struct Score {
        std::string game, player;
        uint32_t score;
    };
    /** PRG32_ABI_HASH of components/prg32/include/prg32_abi_hash.h (ABI 1.16, PRG32 SDK development 41769e3).
     */
    static constexpr uint32_t CurrentAbiHash = 0x61cd4735u;
    /** PRG32_ABI_COMPAT_HASH_0 to _11: the hashes of the older tables this one extends (ABI 1.0 to 1.15). */
    static constexpr std::array<uint32_t, 12> CompatibleAbiHashes = {
        0x006427c2u,
        0x6be6e8d0u,
        0x260f6136u,
        0xb3845925u,
        0x71b93e23u,
        0x37657de4u,
        0x0c8e97eau,
        0xa54883e7u,
        0x544d8242u,
        0x22f1daaeu,
        0xe9738f6cu,
        0x202d7587u,
    };
    static constexpr uint32_t HostBase = 0xf0000000u;
    /** Entries in the installed ABI table: PRG32_ABI_FN_COUNT in firmware ABI 1.16. */
    static constexpr uint32_t AbiFunctionCount = 181u;
    /** Minor version of the installed ABI table. */
    static constexpr uint16_t AbiMinorVersion = 16u;
    /** PRG32_FEATURE_* bits of components/prg32/include/prg32_abi.h. */
    static constexpr uint32_t FeatureAudio = 1u << 0, FeatureWifi = 1u << 1, FeatureMultiplayer = 1u << 2,
                              FeatureMetrics = 1u << 3, FeatureAudioPlus = 1u << 4, FeatureKeyboard = 1u << 5,
                              FeatureTilemap = 1u << 6, FeaturePlatformer = 1u << 7, FeatureSprites = 1u << 8,
                              FeatureSaves = 1u << 9, FeatureAudioPcm16 = 1u << 10,
                              FeatureAudioBuses = 1u << 11, FeatureAudioSchedule = 1u << 12,
                              FeatureAudioVoices = 1u << 13, FeatureAudioMod = 1u << 14,
                              FeatureAudioLongSamples = 1u << 15, FeatureAudioModExtended = 1u << 16,
                              FeatureAudioMix = 1u << 17, FeatureAudioHandles = 1u << 18,
                              FeatureReadKey = 1u << 19, FeatureReadMouse = 1u << 20;
    /** Audio features that only the firmware audio engine (PRG32QT_FIRMWARE_AUDIO) implements. */
    static constexpr uint32_t FirmwareEngineAudioFeatures =
        FeatureAudioPcm16 | FeatureAudioBuses | FeatureAudioSchedule | FeatureAudioVoices | FeatureAudioMod |
        FeatureAudioLongSamples | FeatureAudioModExtended | FeatureAudioMix | FeatureAudioHandles;
    static constexpr uint32_t ProvidedFeatures =
        FeatureAudio | FeatureMultiplayer | FeatureMetrics | FeatureAudioPlus | FeatureTilemap |
        FeaturePlatformer | FeatureSprites | FeatureSaves | FeatureReadKey | FeatureReadMouse
#ifdef PRG32QT_FIRMWARE_AUDIO
        | FirmwareEngineAudioFeatures
#endif
        ;
    /** True for the current ABI hash and every older hash the table stays compatible with. */
    static constexpr bool abiHashCompatible(uint32_t hash) {
        if (hash == CurrentAbiHash)
            return true;
        for (uint32_t compatible : CompatibleAbiHashes) {
            if (hash == compatible)
                return true;
        }
        return false;
    }
    /** PRG32_KEY_* values that prg32_read_key returns besides printable ASCII 32..126. */
    static constexpr uint16_t KeyBackspace = 8, KeyTab = 9, KeyEnter = 10, KeyEscape = 27, KeyDelete = 127;
    /** Keys waiting for prg32_read_key at most (PRG32_INPUT_KEY_QUEUE); further keys are dropped. */
    static constexpr size_t KeyQueueCapacity = 32;
    /** PRG32_MOUSE_* button bits of prg32_mouse_t.buttons. */
    static constexpr uint8_t MouseLeft = 0x01, MouseRight = 0x02, MouseMiddle = 0x04;
    /** Validate compatibility, allocate guest memory, and install the synthetic ABI table. */
    bool load(const Cartridge&, std::string&);
    /** Invoke the cartridge initialization entry point. */
    bool init(std::string&);
    /** Execute one update/draw cycle with the supplied PRG32 input bit mask. */
    bool frame(uint32_t, std::string&);
    /** Advance the current update/draw cycle by exactly one RV32IMAC instruction. */
    bool debugStep(uint32_t input, std::string& error);
    /** Return the current guest program counter. */
    uint32_t programCounter() const {
        return cpu_.pc();
    }
    /** Return the address of the most recently executed guest RV32IMAC instruction. */
    uint32_t lastInstructionAddress() const {
        return cpu_.lastInstructionAddress();
    }
    /** Return recently executed guest-instruction addresses in retirement order. */
    std::vector<uint32_t> recentInstructionAddresses() const {
        return cpu_.recentInstructionAddresses();
    }
    /** Return whether an update or draw call is currently between instructions. */
    bool debugCallActive() const {
        return cpu_.callActive();
    }
    /** Read a guest integer register; x0 always reads as zero. */
    uint32_t registerValue(unsigned index) const {
        return index < 32 ? cpu_.reg(index) : 0;
    }
    /** Copy a bounded range from the guest address space for debugger inspection. */
    std::vector<uint8_t> debugMemory(uint32_t address, size_t length) const;
    /** Return the address of guest memory offset zero. */
    uint32_t guestBase() const {
        return base_;
    }
    /** Return the allocated guest address-space size. */
    size_t guestMemorySize() const {
        return mem_.size();
    }
    /** Return the debugger's current frame phase. */
    std::string debugPhase() const;
    /** Stop guest-controlled audio and release runtime-side playback state. */
    void stop();
    void pause() {
        lastAudioUs_ = 0;
        if (audio_)
            audio_->stopAll();
    }
    Framebuffer& framebuffer() {
        return fb_;
    }
    const Framebuffer& framebuffer() const {
        return fb_;
    }
    uint32_t input() const {
        return input_;
    }
    bool fullscreen() const {
        return fullscreen_;
    }
    std::string lastLog() const {
        return log_;
    }
    RGBState rgbLED() const {
        return led_;
    }
    const Cartridge& cartridge() const {
        return cart_;
    }
    bool loaded() const {
        return loaded_;
    }
    const PerfSnapshot& performance() const {
        return perf_;
    }
    const std::vector<Score>& scores() const {
        return scores_;
    }
    void submitScore(std::string game, std::string player, uint32_t score) {
        scores_.push_back({std::move(game), std::move(player), score});
    }
    void setPresentCallback(std::function<void()> cb) {
        present_ = std::move(cb);
    }
    /** Called before and after every host call (the firmware audio engine listens here). */
    void setHostHooks(std::function<void(uint32_t)> before, std::function<void(uint32_t)> after) {
        hostBefore_ = std::move(before);
        hostAfter_ = std::move(after);
    }
    /** The value a host call returns in a0. */
    void setHostResult(uint32_t value) {
        cpu_.setReg(10, value);
    }
    void setLEDCallback(std::function<void(RGBState)> cb) {
        ledCallback_ = std::move(cb);
    }
    void setAudioSink(AudioSink* s) {
        audio_ = s;
    }
    /** Install the platform transport used by multiplayer ABI calls #32 through #40. */
    void setMultiplayerService(MultiplayerService* service) {
        multiplayer_ = service;
    }
    /**
     * Report the host's analog stick for ABI calls #140-#143.
     *
     * @param available true while a controller with a stick is attached; false returns the axes to the
     *        digital directions, as on a board without a stick.
     * @param tiltX horizontal tilt, -127 (left) to 127 (right), before the firmware's deadzone.
     * @param tiltY vertical tilt, -127 (up) to 127 (down), before the firmware's deadzone.
     */
    void setAnalogStick(bool available, int tiltX, int tiltY);
    /**
     * Queue one typed key for ABI #179 prg32_read_key (printable ASCII or a Key* value; 0 is ignored).
     * Returns false when the queue already holds KeyQueueCapacity keys, as the console drops such a key.
     */
    bool pushKey(uint16_t key);
    /** Characters one TYPE request may carry (PRG32_TYPE_MAX_CHARS). */
    static constexpr size_t TypeMaxCharacters = 32;
    /**
     * Type `text` for prg32_read_key as the device protocol's TYPE message does (prg32_type_request_apply
     * in the PRG32 SDK's prg32_key_request.c): 1 to 32 bytes of printable ASCII, '\n' (Enter), '\t',
     * backspace (8), escape (27), and delete (127), typed whole or not at all. Returns an empty string and
     * sets `typed` and `pending` on success, or the firmware's error text.
     */
    std::string typeText(const std::string& text, unsigned& typed, unsigned& pending);
    /** prg32_input_type_char: the key a typed byte gives, or 0 when it cannot be typed. */
    static uint16_t keyForCharacter(uint8_t character);
    /** Report whether a mouse is attached and which PRG32_MOUSE_* buttons are down (ABI #180). */
    void setMouse(bool present, uint8_t buttons);
    /** Add mouse movement in counts (+x right, +y down, +wheel away from the user) for ABI #180. */
    void moveMouse(int32_t dx, int32_t dy, int32_t wheel);
    /** Keep cartridge saves (ABI #144-#150) under `directory`; empty keeps them in memory only. */
    void setSaveDirectory(const std::filesystem::path& directory) {
        saves_.setDirectory(directory);
    }
    /** The application identity the loaded cartridge's saves belong to. */
    const std::string& applicationIdentity() const {
        return applicationIdentity_;
    }
    /**
     * Host pointer to `length` bytes of guest memory at guest address `address`, or nullptr when the range
     * is not wholly inside guest memory. Valid until the next load().
     */
    const uint8_t* guestBytes(uint32_t address, uint32_t length) const;
    /** True while setAnalogStick() reports an attached stick. */
    bool analogAvailable() const {
        return analogAvailable_;
    }
    /** The firmware's axis mapping: cut the deadzone out of a -127..127 tilt and rescale the rest. */
    static int32_t stickAxis(int tilt);
    /** Select the cartridge-visible performance profile. Accurate ESP32-C6 timing is the default. */
    void setPerformanceMode(PerformanceMode mode) {
        performanceMode_ = mode;
        cpu_.setPerformanceMode(mode);
        nextFrameCycles_ = cpu_.virtualCycles() + VirtualClock::FramePeriodCycles;
    }
    PerformanceMode performanceMode() const {
        return performanceMode_;
    }
    uint64_t virtualCycles() const {
        return cpu_.virtualCycles();
    }
    uint64_t virtualNanoseconds() const {
        return cpu_.virtualNanoseconds();
    }
    uint64_t retiredInstructions() const {
        return cpu_.retiredInstructions();
    }
    uint64_t lateFrames() const {
        return lateFrames_;
    }

  private:
    void hostCall(uint32_t);
    void hostCallCore(uint32_t);
    /** ABI #144-#150, the save calls; returns the a0 result. */
    int32_t saveCall(uint32_t index, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3);
    /** ABI #180 prg32_read_mouse(prg32_mouse_t*). */
    uint32_t readMouse(uint32_t mouseAddress);
    uint32_t performanceCall(uint32_t, uint32_t, uint32_t);
    uint32_t guestPtr(uint32_t off) const {
        return base_ + off;
    }
    std::string guestString(uint32_t, size_t = 1024) const;
    bool writeCString(uint32_t, const std::string&, size_t);
    void writeAbiTable();
    uint64_t nowUs() const;
    void pulseLED(int = 69, uint8_t = 180);
    void playSample(int, uint8_t, uint16_t, int8_t);
    void noteOn(int, int, int, uint8_t, int8_t);
    void playTrack(int);
    void advanceAudio(double);
    void processTrack();
    // Tile and playfield state mirrors the firmware (components/prg32/prg32_tile.c and prg32_platform.c):
    // 256 zero-initialised tiles addressed by 8-bit ids, 8-bit maps, and per-cell dirty flags for the
    // 40x25 tile screen so tile_present repaints only cells that changed.
    struct TileDef {
        std::array<uint8_t, 8> bits{};
        uint16_t fg = 0, bg = 0;
    };
    /** Guest prg32_platform_actor_t, loaded from and stored back to guest memory around each call. */
    struct Actor {
        int x = 0, y = 0, vx = 0, vy = 0;
        uint16_t w = 0, h = 0, state = 0;
        uint8_t layer = 0;
    };
    std::array<TileDef, 256> tiles_{};
    std::array<uint8_t, 40 * 25> tileScreen_{};
    std::array<uint8_t, 40 * 25> tileDirty_{};
    std::array<std::array<uint8_t, 64 * 32>, 2> playfield_{};
    // The firmware allocates the playfield on the first playfield_clear/playfield_put; until then
    // playfield_draw draws nothing.
    bool playfieldReady_ = false;
    std::array<uint8_t, 256> tileFlags_{};
    std::array<int, 2> scrollX_{}, scrollY_{}, parallaxX_{256, 256}, parallaxY_{256, 256};
    int cameraX_ = 0, cameraY_ = 0;
    void drawTile(int, int, uint8_t, bool = false);
    void drawPlayfield(uint8_t layer, bool transparentZero = false);
    uint8_t tileAt(uint8_t, int, int) const;
    uint8_t tileFlagsAt(uint8_t, int, int) const;
    Actor loadActor(uint32_t);
    void storeActor(uint32_t, const Actor&);
    uint8_t actorFlagsOverlapping(const Actor&) const;
    bool actorHitsPlatformFloor(const Actor&, int) const;
    uint16_t actorMove(Actor&, int, int);
    uint16_t actorStep(uint32_t, uint32_t, int, int, int, int);
    void cameraFollow(uint32_t, int, int);
    void drawRGBSprite(int, int, int, int, uint32_t, std::optional<uint16_t>);
    void drawIndexedSprite(int, int, uint32_t, uint32_t, bool);
    std::vector<Score> scores_;
    std::string currentPlayer_ = "PLAYER";
    int scoreGet(const std::string&, int, uint32_t);
    Cartridge cart_;
    bool loaded_ = false, fullscreen_ = false;
    uint32_t base_ = 0, input_ = 0, abiOffset_ = 0, scratchOffset_ = 0;
    bool analogAvailable_ = false;
    int analogTiltX_ = 0, analogTiltY_ = 0;
    SaveStore saves_;
    std::string applicationIdentity_;
    std::deque<uint16_t> keys_;
    bool mousePresent_ = false;
    uint8_t mouseButtons_ = 0;
    /** Mouse movement not yet taken by prg32_read_mouse, saturated at +-MouseMotionLimit. */
    int32_t mouseDx_ = 0, mouseDy_ = 0, mouseWheel_ = 0;
    std::vector<uint8_t> mem_;
    Rv32Cpu cpu_;
    Framebuffer fb_;
    std::function<void()> present_;
    std::function<void(RGBState)> ledCallback_;
    std::function<void(uint32_t)> hostBefore_, hostAfter_;
    std::string log_;
    std::chrono::steady_clock::time_point started_;
    uint32_t rng_ = 0x12345678u;
    AudioSink* audio_ = nullptr;
    MultiplayerService* multiplayer_ = nullptr;
    RGBState led_{};
    uint8_t masterVolume_ = 220;
    std::array<uint8_t, 8> channelVolumes_{};
    std::array<int8_t, 8> channelPans_{};
    int tempo_ = 120;
    struct TrackState {
        int id = 0, index = 0, ticks = 0;
    };
    std::optional<TrackState> track_;
    double trackElapsedMs_ = 0;
    uint64_t lastAudioUs_ = 0, perfStart_ = 0;
    uint64_t nextFrameCycles_ = VirtualClock::FramePeriodCycles;
    uint64_t lateFrames_ = 0;
    enum class DebugPhase { Idle, Update, Draw };
    DebugPhase debugPhase_ = DebugPhase::Idle;
    PerformanceMode performanceMode_ = PerformanceMode::Esp32C6Accurate;
    PerfSnapshot perf_;
    int activePerfCase_ = -1;
};
} // namespace prg32
