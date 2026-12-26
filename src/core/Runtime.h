// Portable PRG32 runtime interface joining cartridge execution to graphics, audio, input, and host ABI
// services.
#pragma once
#include "Audio.h"
#include "Cartridge.h"
#include "ConsoleService.h"
#include "DebugFormat.h"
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
/**
 * Owns one cartridge execution session and installs all 202 entries of the PRG32 ABI 1.22 table.
 * Entries whose features are not in ProvidedFeatures return a neutral value (see hostCallCore()).
 */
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
    /** Hash of the installed table: PRG32_ABI_HASH of firmware ABI 1.22 (prg32_abi_hash.h). */
    static constexpr uint32_t CurrentAbiHash = 0x28080967u;
    /**
     * Hashes of earlier tables the firmware still accepts, in PRG32_ABI_COMPAT_HASH_0..17 order: 1.5
     * (133 entries), 1.6, 1.6 and 1.7 as void records, 1.8 (0x71b93e23), then 1.9 to 1.21. Each is an
     * unchanged prefix of this table, except that ABI 1.18 retired the buzzer slots #5, #7 and #8, which
     * now do nothing for every cartridge.
     */
    static constexpr std::array<uint32_t, 18> CompatibleAbiHashes = {0x006427c2u,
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
                                                                     0x61cd4735u,
                                                                     0xfe1f7da3u,
                                                                     0x09996dc8u,
                                                                     0x23d9dda4u,
                                                                     0x5aa3dfddu,
                                                                     0xe87fa0c4u};
    static constexpr uint32_t HostBase = 0xf0000000u;
    /**
     * Instructions one guest call (init, update or draw) may retire before the runtime reports a hung
     * cartridge. The ESP32-C6 console and the PRG32 ABI define no such limit, so this is only a hang
     * detector, not a performance gate. Pompeii 2.2.0 retires up to 9.6 million instructions in one update
     * plus draw and, on PRG32-iOS, exceeded the former 10 million per call during play. PRG32-iOS uses the
     * same value.
     */
    static constexpr uint64_t CallInstructionBudget = 100'000'000u;
    /** Budget for the cartridge's init call; the same hang detector as CallInstructionBudget. */
    static constexpr uint64_t InitInstructionBudget = 100'000'000u;
    /** Entries in the installed ABI table: the count of prg32/abi/prg32_abi.json in firmware ABI 1.22. */
    static constexpr uint32_t AbiFunctionCount = 202u;
    /** Minor version of the installed ABI table. */
    static constexpr uint16_t AbiMinorVersion = 22u;
    /**
     * PRG32_ABI_FN_PRG32_DEBUG: prg32_debug(const char *format, ...), appended by ABI 1.17. It is a `core`
     * entry, so no feature bit announces it.
     */
    static constexpr uint32_t AbiDebugCall = 181u;
    /** Tag the firmware prints before each prg32_debug() line (components/prg32/prg32_debug.c). */
    static constexpr const char* DebugLineTag = "prg32_cartridge_debug";
    static constexpr uint32_t FeatureAudio = 1u << 0, FeatureWifi = 1u << 1, FeatureMultiplayer = 1u << 2,
                              FeatureMetrics = 1u << 3, FeatureAudioPlus = 1u << 4, FeatureKeyboard = 1u << 5,
                              FeatureTilemap = 1u << 6, FeaturePlatformer = 1u << 7, FeatureSprites = 1u << 8;
    /** PRG32_FEATURE_SAVES: the save calls #144-#150 (ABI 1.9). */
    static constexpr uint32_t FeatureSaves = 1u << 9;
    /** PRG32_FEATURE_AUDIO_PCM16 to PRG32_FEATURE_AUDIO_HANDLES (ABI 1.10-1.15): the audio calls #151-#178.
     */
    static constexpr uint32_t FeatureAudioPcm16 = 1u << 10, FeatureAudioBuses = 1u << 11,
                              FeatureAudioSchedule = 1u << 12, FeatureAudioVoices = 1u << 13,
                              FeatureAudioMod = 1u << 14, FeatureAudioLongSamples = 1u << 15,
                              FeatureAudioModExtended = 1u << 16, FeatureAudioMix = 1u << 17,
                              FeatureAudioHandles = 1u << 18;
    /** PRG32_FEATURE_READ_KEY: prg32_read_key(), call #179 (ABI 1.16). */
    static constexpr uint32_t FeatureReadKey = 1u << 19;
    /** PRG32_FEATURE_READ_MOUSE: prg32_read_mouse(), call #180 (ABI 1.16). */
    static constexpr uint32_t FeatureReadMouse = 1u << 20;
    /** PRG32_MOUSE_*: the bits of prg32_mouse_t.buttons. */
    static constexpr uint8_t MouseLeft = 0x01, MouseRight = 0x02, MouseMiddle = 0x04, MouseBack = 0x08,
                             MouseForward = 0x10;
    /**
     * PRG32_FEATURE_SAVE_MIN_INTERVAL: the save store refuses a cartridge's changed write of a slot less than
     * 1000 ms after its last one with PRG32_SAVE_ERR_BUSY (Phase F increment 12). It adds no table entry, so
     * the ABI hash does not change for it.
     */
    static constexpr uint32_t FeatureSaveMinInterval = 1u << 21;
    /**
     * PRG32_FEATURE_AUDIO_MOD_INVERT_LOOP: the MOD player performs EFx, which inverts the bytes of a sample's
     * loop in a RAM copy (PRG32 Phase D increment 19). It adds no table entry of its own.
     */
    static constexpr uint32_t FeatureAudioModInvertLoop = 1u << 22;
    /**
     * PRG32_FEATURE_SD_FILES: the microSD file calls #182-#190 (ABI 1.19) and #191 (ABI 1.20). The firmware
     * announces it on every target, with or without a card slot; this host has no card, so every call answers
     * as the firmware's build without a slot does (see SdCallFirst).
     */
    static constexpr uint32_t FeatureSdFiles = 1u << 23;
    /** PRG32_ABI_FN_PRG32_SD_AVAILABLE, the first microSD call: prg32_sd_available() (ABI 1.19). */
    static constexpr uint32_t SdCallFirst = 182u;
    /** PRG32_ABI_FN_PRG32_SD_LIST, the last microSD call: prg32_sd_list(index, name, capacity). */
    static constexpr uint32_t SdCallLast = 190u;
    /** PRG32_SD_ERR_UNAVAILABLE (prg32.h): no card, or no card slot on this target. */
    static constexpr int32_t SdErrorUnavailable = -1;
    /**
     * PRG32_FEATURE_KEY_MODIFIERS (ABI 1.20): Ctrl and Alt in the high byte of a typed key. No table entry.
     */
    static constexpr uint32_t FeatureKeyModifiers = 1u << 24;
    /** PRG32_FEATURE_SD_CARTS (ABI 1.21): #192 prg32_cart_card_list and #193 _run; no card here. */
    static constexpr uint32_t FeatureSdCarts = 1u << 25;
    /** PRG32_FEATURE_WEB (ABI 1.21): #194-#199 prg32_web_* and #200 prg32_store_install. */
    static constexpr uint32_t FeatureWeb = 1u << 26;
    /** PRG32_FEATURE_CART_ICON (ABI 1.22): #201 prg32_cart_icon_read. */
    static constexpr uint32_t FeatureCartIcon = 1u << 27;
    /**
     * The audio features of ABI 1.10-1.15. The firmware's own engine (FirmwareAudio, built with
     * PRG32QT_FIRMWARE_AUDIO) implements their calls #151-#178; without it they are not provided.
     */
    static constexpr uint32_t FirmwareEngineAudioFeatures =
        FeatureAudioPcm16 | FeatureAudioBuses | FeatureAudioSchedule | FeatureAudioVoices | FeatureAudioMod |
        FeatureAudioLongSamples | FeatureAudioModExtended | FeatureAudioMix | FeatureAudioHandles |
        FeatureAudioModInvertLoop;
    /**
     * Features this host implements. The audio entries #151-#178 are provided only with the firmware audio
     * engine; otherwise a cartridge that requires them is refused at load.
     */
    static constexpr uint32_t ProvidedFeatures =
        FeatureAudio | FeatureMultiplayer | FeatureMetrics | FeatureAudioPlus | FeatureTilemap |
        FeaturePlatformer | FeatureSprites | FeatureSaves | FeatureReadKey | FeatureReadMouse |
        FeatureSaveMinInterval | FeatureSdFiles | FeatureKeyModifiers | FeatureSdCarts | FeatureWeb |
        FeatureCartIcon
#ifdef PRG32QT_FIRMWARE_AUDIO
        | FirmwareEngineAudioFeatures
#endif
        ;
    /** Typed keys that can wait for prg32_read_key(): PRG32_INPUT_KEY_QUEUE in the firmware. */
    static constexpr size_t TypedKeyQueueSize = 32;
    /** Characters one TYPE request may carry: PRG32_TYPE_MAX_CHARS in the firmware. */
    static constexpr size_t TypeMaxCharacters = 32;
    /** PRG32_KEY_* values of the keys that type no printable character. */
    static constexpr uint16_t KeyBackspace = 8, KeyTab = 9, KeyEnter = 10, KeyEscape = 27, KeyDelete = 127;
    /** PRG32_KEY_MOD_CTRL and PRG32_KEY_MOD_ALT (ABI 1.20): bits of the high byte of a typed key. */
    static constexpr uint16_t KeyModifierControl = 0x0100, KeyModifierAlt = 0x0200;
    /**
     * The firmware's prg32_input_type_char(): the key a typed byte gives, '\n' giving Enter, or 0 when the
     * byte cannot be typed (anything but printable ASCII, '\n', '\t', backspace, escape, and delete).
     */
    static uint16_t typeCharacter(uint8_t character);
    /** True when a v2 cartridge header names this table or one of its compatible prefixes. */
    static constexpr bool abiHashCompatible(uint32_t hash) {
        if (hash == CurrentAbiHash)
            return true;
        for (const uint32_t compatible : CompatibleAbiHashes) {
            if (hash == compatible)
                return true;
        }
        return false;
    }
    /**
     * The firmware's prg32_input_cancel_opposing(): LEFT with RIGHT reads as neither, UP with DOWN reads
     * as neither, whichever sources pressed them; a diagonal stays.
     */
    static uint32_t cancelOpposing(uint32_t input);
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
    /**
     * Receive each line a cartridge prints with prg32_debug() (ABI #181), already formatted and cut to
     * DebugLineMaxBytes, without the tag or the newline. With no receiver the runtime writes
     * "prg32_cartridge_debug: <line>" to standard error, as the firmware writes it to the serial console.
     */
    void setDebugLineCallback(std::function<void(const std::string&)> receiver) {
        debugLine_ = std::move(receiver);
    }
    void setLEDCallback(std::function<void(RGBState)> cb) {
        ledCallback_ = std::move(cb);
    }
    void setAudioSink(AudioSink* s) {
        audio_ = s;
    }
    /**
     * Use this service for the web, Store and icon calls #194-#201; nullptr restores the built-in console
     * without a network. The service must outlive the runtime or be replaced first.
     */
    void setConsoleService(ConsoleService* service) {
        console_ = service ? service : &offlineConsole_;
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
    /** True while setAnalogStick() reports an attached stick. */
    bool analogAvailable() const {
        return analogAvailable_;
    }
    /** The firmware's axis mapping: cut the deadzone out of a -127..127 tilt and rescale the rest. */
    static int32_t stickAxis(int tilt);
    /**
     * Use this store for the save calls #144-#150. Without one they return PRG32_SAVE_ERR_UNAVAILABLE.
     * The store must outlive the runtime or be replaced with nullptr first.
     */
    void setSaveStore(SaveStore* store) {
        saves_ = store;
    }
    /** The application identity of the loaded cartridge, used to name its saves; empty before a load. */
    const std::string& applicationId() const {
        return appId_;
    }
    /**
     * Queue typed characters for prg32_read_key() #179, all of them or none: the firmware's
     * prg32_key_push_all(). Keys typed before a cartridge loads are dropped by load().
     * @param keys PRG32 key values (32-126, or 8, 9, 10, 27, 127).
     * @param pending receives the keys waiting afterwards.
     * @return false, with nothing queued, when the queue has too little room.
     */
    bool typeKeys(const std::vector<uint16_t>& keys, size_t& pending);
    /** Keys waiting for prg32_read_key(). */
    size_t typedKeysPending() const {
        return typedKeys_.size();
    }
    /**
     * Tell the cartridge whether a mouse is attached (prg32_read_mouse() #180). Detaching one drops its
     * unread movement and its buttons.
     */
    void setMousePresent(bool present);
    /** Add movement for the next prg32_read_mouse(): +x right, +y down, +wheel away from the user. */
    void moveMouse(int dx, int dy, int wheel);
    /**
     * The MouseLeft to MouseForward buttons held now. A button pressed and released between two reads is
     * still reported by the next one, so a quick click is never lost.
     */
    void setMouseButtons(uint8_t buttons);
    /** True once the loaded cartridge has taken the mouse's movement with prg32_read_mouse(). */
    bool mouseUsed() const {
        return mouseUsed_;
    }
    /**
     * Take the slot the cartridge asked to start with prg32_cart_select_slot() (#43) or _select_default()
     * (#46), if any. As in the firmware, the running entry returns first; the host then loads that slot.
     */
    std::optional<int> takeSlotRequest();
    /** Why load() would refuse this cartridge; empty when it can run here. */
    static std::string refusal(const Cartridge& cartridge);
    /** Host view of `length` guest bytes at guest address `address`, or nullptr when not all in guest memory.
     */
    const uint8_t* guestBytes(uint32_t address, uint32_t length) const;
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
    uint32_t performanceCall(uint32_t, uint32_t, uint32_t);
    /** The save calls #144-#150 of ABI 1.9 (PRG32 docs/software/save_abi.md). */
    void saveCall(uint32_t index);
    /** The web, Store and icon calls #194-#201 of ABI 1.21 and 1.22 (PRG32 docs/software/abi.md). */
    void consoleCall(uint32_t index);
    /** The slot calls #41-#46 (prg32_cart.c). */
    void slotCall(uint32_t index);
    /** ABI #42 prg32_cart_get_slot_info(): fill the guest's prg32_cart_info_t; 0 or -1. */
    int writeSlotInfo(int slot, uint32_t address);
    /** ABI #43: ask for a stored slot; 0, or -1 when it is empty. */
    int requestSlot(int slot);
    /** ABI #180 prg32_read_mouse(). */
    void mouseCall();
    /** Copy part of a host buffer into guest memory; bytes copied, 0 past the end, or `refused`. */
    int copyToGuest(
        const std::vector<uint8_t>& source, uint32_t offset, uint32_t address, uint32_t size, int refused);
    uint32_t guestPtr(uint32_t off) const {
        return base_ + off;
    }
    std::string guestString(uint32_t, size_t = 1024) const;
    bool writeCString(uint32_t, const std::string&, size_t);
    /** Keep text the host owns in the guest's scratch page and return its address, for calls that return
     * `const char *`. */
    uint32_t hostText(uint32_t offset, const std::string& text);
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
    std::vector<uint8_t> mem_;
    Rv32Cpu cpu_;
    Framebuffer fb_;
    std::function<void()> present_;
    std::function<void(RGBState)> ledCallback_;
    std::function<void(uint32_t)> hostBefore_, hostAfter_;
    std::function<void(const std::string&)> debugLine_;
    /** ABI #181 prg32_debug(): format the guest's line and hand it to debugLine_ or standard error. */
    void debugCall();
    std::string log_;
    std::chrono::steady_clock::time_point started_;
    uint32_t rng_ = 0x12345678u;
    AudioSink* audio_ = nullptr;
    MultiplayerService* multiplayer_ = nullptr;
    ConsoleService offlineConsole_;
    ConsoleService* console_ = &offlineConsole_;
    SaveStore* saves_ = nullptr;
    /** Identity of the loaded cartridge's application (SaveStore::applicationIdentity()). */
    std::string appId_;
    /** Characters typed for prg32_read_key(), oldest first, at most TypedKeyQueueSize. */
    std::deque<uint16_t> typedKeys_;
    bool mousePresent_ = false, mouseUsed_ = false;
    /** Movement not read yet, kept within PRG32_INPUT_MOUSE_LIMIT. */
    int32_t mouseX_ = 0, mouseY_ = 0, mouseWheel_ = 0;
    /** Buttons down now, and those pressed since the last read. */
    uint8_t mouseButtons_ = 0, mousePressed_ = 0;
    /** The slot asked for by #43 or #46, until takeSlotRequest(). The last request wins. */
    std::optional<int> slotRequest_;
    /** g_generation of prg32_cart.c: cartridges loaded so far. */
    uint32_t generation_ = 0;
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
