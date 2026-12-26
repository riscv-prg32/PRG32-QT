// CI builds this suite as Release, which defines NDEBUG and would compile every assert (and the calls
// inside them) away. Keep the checks active in every configuration.
#undef NDEBUG
#include "Cartridge.h"
#ifdef PRG32QT_FIRMWARE_AUDIO
#include "FirmwareAudio.h"
#include <fstream>
#include <iterator>
#endif
#include "Framebuffer.h"
#include "InputButtons.h"
#include "InputState.h"
#include "PerformanceTiming.h"
#include "RiscVDisassembler.h"
#include "Runtime.h"
#include "Rv32Cpu.h"
#include "TypedKey.h"
#include <array>
#include <cassert>
#include <climits>
#include <cstddef>
#include <cstring>
#include <functional>
#include <iostream>
#include <map>
#include <optional>
using namespace prg32;
static void put16(std::vector<uint8_t>& b, size_t o, uint16_t v) {
    b[o] = v;
    b[o + 1] = v >> 8;
}
static void put32(std::vector<uint8_t>& b, size_t o, uint32_t v) {
    for (int i = 0; i < 4; i++)
        b[o + i] = v >> (8 * i);
}
static uint32_t rvAddi(unsigned rd, unsigned rs1, int32_t imm) {
    return (uint32_t(imm & 0xfff) << 20) | (rs1 << 15) | (rd << 7) | 0x13u;
}
static uint32_t rvLui(unsigned rd, uint32_t imm20) {
    return (imm20 << 12) | (rd << 7) | 0x37u;
}
static uint32_t rvSw(unsigned rs2, unsigned rs1, int32_t imm) {
    return (uint32_t((imm >> 5) & 0x7f) << 25) | (rs2 << 20) | (rs1 << 15) | (2u << 12) |
           (uint32_t(imm & 0x1f) << 7) | 0x23u;
}
static uint32_t rvJalr(unsigned rd, unsigned rs1, int32_t imm) {
    return (uint32_t(imm & 0xfff) << 20) | (rs1 << 15) | (rd << 7) | 0x67u;
}
/** Tiny RV32I emitter for test cartridges whose entry points call PRG32 ABI functions. */
struct TestCode {
    enum { Ra = 1, T0 = 5, S1 = 9, A0 = 10, A1, A2, A3, A4, A5 };
    std::vector<uint32_t> words;
    void li(unsigned rd, uint32_t value) {
        uint32_t upper = (value + 0x800u) >> 12;
        if (upper)
            words.push_back(rvLui(rd, upper & 0xfffffu));
        words.push_back(rvAddi(rd, upper ? rd : 0, int32_t(value << 20) >> 20));
    }
    // Call PRG32 ABI entry `index` with up to six arguments through its synthetic host address.
    void call(uint32_t index, std::initializer_list<uint32_t> args = {}) {
        unsigned reg = A0;
        for (uint32_t value : args)
            li(reg++, value);
        words.push_back(rvLui(T0, Runtime::HostBase >> 12));
        words.push_back(rvJalr(Ra, T0, int32_t(index * 4)));
    }
    // Store the last ABI call's return value at a guest address.
    void keepResult(uint32_t address) {
        li(T0, address);
        words.push_back(rvSw(A0, T0, 0));
    }
    // Start an entry point: keep the return address in s1 across ABI calls.
    uint32_t begin() {
        uint32_t offset = uint32_t(words.size() * 4);
        words.push_back(rvAddi(S1, Ra, 0));
        return offset;
    }
    void end() {
        words.push_back(rvJalr(0, S1, 0));
    }
};
static constexpr uint32_t TestLoadAddress = 0x40800000u, TestActor = TestLoadAddress + 0x800u;
// Build a portable PRG32 cartridge from `code`, whose init entry is at offset 0.
static std::optional<Cartridge>
testCartridge(const TestCode& code, uint32_t updateOffset, uint32_t drawOffset) {
    const size_t header = sizeof(CartHeaderV2), codeBytes = code.words.size() * 4;
    std::vector<uint8_t> b(header + codeBytes);
    memcpy(b.data(), "PRG2", 4);
    put16(b, 4, 1);
    put16(b, 6, 6);
    put16(b, 8, header);
    put16(b, 10, Cartridge::FlagAbiTable);
    put32(b, 12, TestLoadAddress);
    put32(b, 16, uint32_t(codeBytes));
    put32(b, 20, 4096);
    put32(b, 24, 0);
    put32(b, 28, updateOffset);
    put32(b, 32, drawOffset);
    memcpy(b.data() + 40, "abi-test", 8);
    put32(b, offsetof(CartHeaderV2, abiHash), Runtime::CurrentAbiHash);
    put32(b, offsetof(CartHeaderV2, importModel), Cartridge::ImportModelAbiTable);
    memcpy(b.data() + header, code.words.data(), codeBytes);
    std::string e;
    return Cartridge::parse(b, e);
}
// Load a cartridge whose init is `init` and whose update is `update`; draw just returns.
static void runTestCartridge(Runtime& runtime,
                             const std::function<void(TestCode&)>& init,
                             const std::function<void(TestCode&)>& update = {}) {
    TestCode code;
    code.begin();
    init(code);
    code.end();
    const uint32_t updateOffset = code.begin();
    if (update)
        update(code);
    code.end();
    const uint32_t drawOffset = uint32_t(code.words.size() * 4);
    code.words.push_back(rvJalr(0, TestCode::Ra, 0));
    auto cart = testCartridge(code, updateOffset, drawOffset);
    assert(cart && cart->isPortable());
    std::string e;
    assert(runtime.load(*cart, e));
    assert(runtime.init(e));
}
static bool cellIs(const Runtime& runtime, int cellX, int cellY, uint16_t color) {
    const std::vector<uint16_t> pixels = runtime.framebuffer().rgb565Pixels();
    for (int y = cellY * 8; y < cellY * 8 + 8; y++)
        for (int x = cellX * 8; x < cellX * 8 + 8; x++)
            if (pixels[y * Framebuffer::Width + x] != color)
                return false;
    return true;
}
static uint32_t guestWord(const Runtime& runtime, uint32_t address) {
    const std::vector<uint8_t> m = runtime.debugMemory(address, 4);
    return uint32_t(m[0]) | uint32_t(m[1]) << 8 | uint32_t(m[2]) << 16 | uint32_t(m[3]) << 24;
}
// A scripted transport: the runtime must report the server's ID and nothing else.
class ScriptedMultiplayer final : public MultiplayerService {
  public:
    uint32_t admittedId = 0;
    void initialize() override {
    }
    bool available() const override {
        return true;
    }
    int join(const std::string&, uint32_t) override {
        return 0;
    }
    int leave() override {
        return 0;
    }
    void tick(uint32_t) override {
    }
    int setLocalState(int16_t, int16_t, uint16_t, uint16_t) override {
        return 0;
    }
    int setInput(uint32_t) override {
        return 0;
    }
    int peerCount(uint32_t) override {
        return 0;
    }
    int peer(int, uint32_t, MultiplayerPeer&) override {
        return -1;
    }
    uint32_t localPlayerId() const override {
        return admittedId;
    }
};
// ABI 1.8 appended #139 to #143: pinned to prg32_multiplayer.c and prg32_input.c of firmware 82b8925.
static void testAbi18Calls() {
    constexpr uint32_t Results = TestLoadAddress + 0x900u;
    constexpr uint32_t RawX = Results + 0x20u, RawY = Results + 0x24u;
    constexpr uint32_t Left = 1u << 0, Right = 1u << 1, Up = 1u << 2, Down = 1u << 3;
    ScriptedMultiplayer multiplayer;
    Runtime runtime;
    runtime.setMultiplayerService(&multiplayer);
    runTestCartridge(
        runtime,
        [](TestCode&) {},
        [&](TestCode& c) {
            c.call(139);
            c.keepResult(Results);
            c.call(140);
            c.keepResult(Results + 4);
            c.call(141);
            c.keepResult(Results + 8);
            c.call(143);
            c.keepResult(Results + 12);
            c.call(142, {RawX, RawY});
            c.keepResult(Results + 16);
        });
    std::string e;
    assert(runtime.frame(0, e));
    assert(guestWord(runtime, Results) == 0);
    assert(guestWord(runtime, Results + 4) == 0);
    assert(guestWord(runtime, Results + 8) == 0);
    assert(guestWord(runtime, Results + 12) == 0);
    assert(guestWord(runtime, Results + 16) == uint32_t(-1));
    assert(guestWord(runtime, RawX) == 2048);
    assert(guestWord(runtime, RawY) == 2048);
    multiplayer.admittedId = 42;
    assert(runtime.frame(Left | Down, e));
    assert(guestWord(runtime, Results) == 42);
    assert(guestWord(runtime, Results + 4) == uint32_t(-127));
    assert(guestWord(runtime, Results + 8) == 127);
    assert(runtime.frame(Right | Up, e));
    assert(guestWord(runtime, Results + 4) == 127);
    assert(guestWord(runtime, Results + 8) == uint32_t(-127));
    // Both directions together cancel, as digital_axis() does.
    assert(runtime.frame(Left | Right, e));
    assert(guestWord(runtime, Results + 4) == 0);
    // The new buttons reach the cartridge unmasked through ABI #1.
    Runtime buttons;
    runTestCartridge(
        buttons,
        [](TestCode&) {},
        [&](TestCode& c) {
            c.call(1);
            c.keepResult(Results);
        });
    constexpr uint32_t ButtonsCDLR = 0x780u;
    assert(buttons.frame(ButtonsCDLR, e));
    assert(guestWord(buttons, Results) == ButtonsCDLR);
}
// A host stick reaches ABI #140-#143 as prg32_input.c and prg32_joystick_analog.c of SDK 1fa8474 report it.
static void testAnalogStick() {
    constexpr uint32_t Results = TestLoadAddress + 0x900u;
    constexpr uint32_t RawX = Results + 0x20u, RawY = Results + 0x24u;
    constexpr uint32_t Left = 1u << 0, Down = 1u << 3;
    Runtime runtime;
    runTestCartridge(
        runtime,
        [](TestCode&) {},
        [&](TestCode& c) {
            c.call(140);
            c.keepResult(Results);
            c.call(141);
            c.keepResult(Results + 4);
            c.call(143);
            c.keepResult(Results + 8);
            c.call(142, {RawX, RawY});
            c.keepResult(Results + 12);
            c.call(3);
            c.keepResult(Results + 16);
        });
    std::string e;
    // The deadzone (12) is cut out and the rest rescaled, so full tilt still reads 127.
    assert(Runtime::stickAxis(12) == 0);
    assert(Runtime::stickAxis(-12) == 0);
    assert(Runtime::stickAxis(127) == 127);
    assert(Runtime::stickAxis(-127) == -127);
    assert(Runtime::stickAxis(70) == (70 - 12) * 127 / (127 - 12));
    runtime.setAnalogStick(true, 127, -127);
    assert(runtime.frame(0, e));
    assert(guestWord(runtime, Results) == 127);
    assert(guestWord(runtime, Results + 4) == uint32_t(-127));
    assert(guestWord(runtime, Results + 8) == 1);
    assert(guestWord(runtime, Results + 12) == 0);
    assert(guestWord(runtime, RawX) == 4095);
    assert(guestWord(runtime, RawY) == 1);
    // A resting stick still lets the digital directions steer.
    runtime.setAnalogStick(true, 5, 0);
    assert(runtime.frame(Left | Down, e));
    assert(guestWord(runtime, Results) == uint32_t(-127));
    assert(guestWord(runtime, Results + 4) == 127);
    assert(guestWord(runtime, RawX) == 2048 + 5 * 2047 / 127);
    // Unplugging returns to the no-stick answers.
    runtime.setAnalogStick(false, 90, 90);
    assert(runtime.frame(0, e));
    assert(guestWord(runtime, Results) == 0);
    assert(guestWord(runtime, Results + 8) == 0);
    assert(guestWord(runtime, Results + 12) == uint32_t(-1));
    assert(guestWord(runtime, RawX) == 2048);
    // ABI #3 input_read_menu() keeps only PRG32_INPUT_BUTTONS_MASK. RIGHT and DOWN are left out, because
    // with LEFT and UP they would cancel (prg32_input_cancel_opposing()).
    constexpr uint32_t WithoutRightAndDown = 0xfffu & ~((1u << 1) | (1u << 3));
    assert(runtime.frame(WithoutRightAndDown, e));
    assert(guestWord(runtime, Results + 16) == (WithoutRightAndDown & 0x7ffu));
}
// prg32_cart.c refuses a v2 header whose ABI hash is not one of the compatible hashes, 0 included.
static void testAbiHashZeroRefused() {
    TestCode code;
    code.words.push_back(rvJalr(0, TestCode::Ra, 0));
    auto cart = testCartridge(code, 0, 0);
    assert(cart);
    std::vector<uint8_t> image(sizeof(CartHeaderV2) + 4);
    memcpy(image.data(), "PRG2", 4);
    put16(image, 4, 1);
    put16(image, 6, 6);
    put16(image, 8, sizeof(CartHeaderV2));
    put16(image, 10, Cartridge::FlagAbiTable);
    put32(image, 12, TestLoadAddress);
    put32(image, 16, 4);
    put32(image, 20, 4096);
    put32(image, offsetof(CartHeaderV2, abiHash), 0);
    put32(image, offsetof(CartHeaderV2, importModel), Cartridge::ImportModelAbiTable);
    memcpy(image.data() + sizeof(CartHeaderV2), code.words.data(), 4);
    std::string e;
    auto zero = Cartridge::parse(image, e);
    assert(zero && zero->isPortable());
    Runtime runtime;
    assert(!runtime.load(*zero, e));
    assert(e == "incompatible PRG32 ABI hash");
}
// The tile, playfield and platform tests below pin PRG32-QT to the firmware's prg32_tile.c and
// prg32_platform.c behaviour.
static void testFirmwareTileCompatibility() {
    {
        // An undefined tile is all zero on the firmware, so a playfield cell switched back to the
        // never-defined tile 0 clears to black instead of keeping the old pixels.
        Runtime runtime;
        runTestCartridge(
            runtime,
            [](TestCode& c) {
                c.call(81, {1, 0, 0xffff, 0xffff}); // tile_define(1, NULL, white, white)
                c.call(85, {0, 0, 0, 1});           // playfield_put(0, 0, 0, 1)
                c.call(93, {0, 0});                 // playfield_draw(0, 0)
            },
            [](TestCode& c) {
                c.call(85, {0, 0, 0, 0});
                c.call(93, {0, 0});
            });
        assert(cellIs(runtime, 0, 0, 0xffff));
        std::string e;
        assert(runtime.frame(0, e));
        assert(cellIs(runtime, 0, 0, 0));
    }
    {
        // With transparent_zero only tile 0 is skipped; other tiles still paint their background.
        Runtime runtime;
        runTestCartridge(runtime, [](TestCode& c) {
            c.call(81, {2, 0, 0, 0xffff}); // tile_define(2, NULL, black, white)
            c.call(84, {1, 2});            // playfield_clear(1, 2)
            c.call(85, {1, 1, 0, 0});      // playfield_put(1, 1, 0, 0)
            c.call(93, {1, 1});            // playfield_draw(1, transparent_zero)
        });
        assert(cellIs(runtime, 0, 0, 0xffff));
        assert(cellIs(runtime, 1, 0, 0));
    }
    {
        // playfield_draw draws nothing before the playfield exists (first playfield_clear/put).
        Runtime runtime;
        runtime.framebuffer().rect(0, 0, 8, 8, 0xffff);
        runTestCartridge(runtime, [](TestCode& c) { c.call(93, {0, 0}); });
        assert(cellIs(runtime, 0, 0, 0xffff));
    }
    {
        // tile_clear makes tile 0 a solid block of its colour; tile_present repaints dirty cells only,
        // and tile ids, like the firmware's uint8_t arguments, wrap at 256.
        Runtime runtime;
        runTestCartridge(
            runtime,
            [](TestCode& c) {
                c.call(80, {0xffff}); // tile_clear(white)
                c.call(83);           // tile_present()
            },
            [](TestCode& c) {
                c.call(81, {3, 0, 0, 0});    // tile_define(3, NULL, black, black)
                c.call(82, {1, 0, 256 + 3}); // tile_put(1, 0, 259) == tile_put(1, 0, 3)
                c.call(83);
            });
        assert(cellIs(runtime, 0, 0, 0xffff) && cellIs(runtime, 1, 0, 0xffff));
        runtime.framebuffer().rect(0, 0, 8, 8, 0);
        std::string e;
        assert(runtime.frame(0, e));
        assert(cellIs(runtime, 0, 0, 0)); // unchanged cell, not repainted
        assert(cellIs(runtime, 1, 0, 0)); // changed cell, painted with tile 3
    }
    {
        // actor_move scans the whole actor box against solid tiles and reports HIT_RIGHT.
        Runtime runtime;
        runTestCartridge(runtime, [](TestCode& c) {
            c.call(84, {0, 0});                      // playfield_clear(0, 0)
            c.call(96, {1, 1});                      // tile_flags(1, SOLID)
            c.call(85, {0, 2, 1, 1});                // solid tile at pixels x 16..23, y 8..15
            c.call(100, {TestActor, 0, 0, 4, 8, 8}); // actor_init: box x 0..7, y 4..11
            c.call(101, {TestActor, 20, 0});         // actor_move(actor, 20, 0)
        });
        assert(runtime.registerValue(10) == (1u << 2));
        assert(guestWord(runtime, TestActor) == 8);
    }
    {
        // actor_init turns a non-positive size into 1; camera_follow clamps the camera to the map.
        Runtime runtime;
        runTestCartridge(runtime, [](TestCode& c) {
            c.call(100, {TestActor, 0, 1000, 500, 0, uint32_t(-5)});
            c.call(103, {TestActor, 16, 16}); // camera_follow(actor, 16, 16)
            c.call(91);                       // camera_x()
        });
        assert(runtime.registerValue(10) == 64 * 8 - 320);
        assert(guestWord(runtime, TestActor + 16) == (1u | 1u << 16));
    }
    {
        // sprite_hitbox reports no overlap for empty boxes.
        Runtime runtime;
        runTestCartridge(runtime, [](TestCode& c) { c.call(104, {5, 5, 0, 10, 0, 0, 10, 10}); });
        assert(runtime.registerValue(10) == 0);
    }
}
#ifdef PRG32QT_FIRMWARE_AUDIO
// The firmware engine trusts an AUD0 block's layout, and its event capacity is the unsigned
// difference data_offset - events_offset. Only a declared, validated block may reach it.
static void testFirmwareAudioTrustBoundary() {
    // PRG2 header: flags at 10. AUD0 header: tracks_offset at 24, events_offset at 28, data_offset
    // at 32, block_size at 36. A track descriptor is a u32 event offset and a u32 event count.
    static constexpr size_t Prg2Flags = 10, Aud0TracksOffset = 24, Aud0EventsOffset = 28, Aud0DataOffset = 32,
                            Aud0BlockSize = 36, EventCountOffset = 4;
    static constexpr uint32_t DataBeforeEvents = 0x80, FarOutsideBlock = 0x4000000, EventsReadByTracker = 16;
    static constexpr int FramesToPlay = 120;
    std::ifstream file(PRG32QT_TEST_FIXTURES "/Bach.prg32", std::ios::binary);
    std::vector<uint8_t> image((std::istreambuf_iterator<char>(file)), {});
    std::string error;
    {
        auto valid = Cartridge::parse(image, error);
        assert(valid && valid->audio());
        Runtime runtime;
        NullAudioSink silent;
        runtime.setAudioSink(&silent);
        FirmwareAudio firmware;
        assert(firmware.attach(runtime, *valid, image, error));
        assert(firmware.hasAudioBlock());
    }
    auto read32 = [&](size_t offset) {
        return uint32_t(image[offset]) | uint32_t(image[offset + 1]) << 8 |
               uint32_t(image[offset + 2]) << 16 | uint32_t(image[offset + 3]) << 24;
    };
    const auto header = Cartridge::parse(image, error)->header();
    const size_t block = size_t(header.headerSize) + header.codeSize;
    const uint32_t blockSize = read32(block + Aud0BlockSize);
    const size_t track = block + read32(block + Aud0TracksOffset);
    put32(image, block + Aud0EventsOffset, blockSize);
    put32(image, block + Aud0DataOffset, blockSize - DataBeforeEvents);
    put32(image, track, FarOutsideBlock);
    put32(image, track + EventCountOffset, EventsReadByTracker);
    // Declared by the header: the cartridge validator rejects the block.
    assert(!Cartridge::parse(image, error));
    // Not declared: the cartridge is valid, and the malformed bytes must never reach the engine.
    put16(image, Prg2Flags, uint16_t(header.flags & ~Cartridge::FlagAudioBlock));
    auto undeclared = Cartridge::parse(image, error);
    assert(undeclared && !undeclared->audio());
    Runtime runtime;
    NullAudioSink silent;
    runtime.setAudioSink(&silent);
    FirmwareAudio firmware;
    assert(firmware.attach(runtime, *undeclared, image, error));
    assert(!firmware.hasAudioBlock());
    assert(runtime.load(*undeclared, error) && runtime.init(error));
    for (int frame = 0; frame < FramesToPlay; ++frame) {
        assert(runtime.frame(0, error));
        firmware.frameDone();
        firmware.take();
    }
}
// advanceTo(): the live app's real-time clock renders ahead of the frames, in whole milliseconds, never
// twice.
static void testFirmwareAudioAdvanceTo() {
    constexpr uint64_t Millisecond = 1000000ull;
    constexpr size_t StereoValuesPerFrame = 2;
    TestCode code;
    code.begin();
    code.end();
    const uint32_t updateOffset = code.begin();
    code.end();
    auto cart = testCartridge(code, updateOffset, updateOffset);
    assert(cart);
    std::vector<uint8_t> image(sizeof(CartHeaderV2) + code.words.size() * 4);
    Runtime runtime;
    NullAudioSink silent;
    runtime.setAudioSink(&silent);
    FirmwareAudio firmware;
    std::string error;
    assert(firmware.attach(runtime, *cart, image, error));
    assert(runtime.load(*cart, error) && runtime.init(error));
    firmware.advanceTo(120 * Millisecond + Millisecond / 2);
    assert(firmware.audioNanoseconds() == 120 * Millisecond);
    // The engine mixes whole 20 ms buffers: 120 ms is six of them, 2646 frames at 22050 Hz.
    assert(firmware.take().size() == size_t(FirmwareAudio::SampleRate) * 120 / 1000 * StereoValuesPerFrame);
    // An earlier time, and a frame whose start (33 ms) the clock has passed, render nothing more.
    firmware.advanceTo(60 * Millisecond);
    assert(runtime.frame(0, error));
    firmware.frameDone();
    assert(firmware.audioNanoseconds() == 120 * Millisecond);
    assert(firmware.take().empty());
}
// ABI #151-#178 reach the firmware engine (components/prg32_audio of PRG32 SDK development 41769e3).
static void testFirmwareAudioExtendedCalls() {
    constexpr uint32_t Results = TestLoadAddress + 0xa00u;
    constexpr uint32_t Channel = 2, DefaultInstrument = 0, MiddleC = 60, Volume = 200, LongNote = 2000;
    constexpr uint32_t FramesToPlay = 10;
    constexpr uint32_t EngineVoices = 8;
    TestCode code;
    code.begin();
    code.end();
    const uint32_t updateOffset = code.begin();
    code.call(159); // voice_count
    code.keepResult(Results);
    code.call(171, {Channel, DefaultInstrument, MiddleC, Volume, LongNote}); // note_handle
    code.keepResult(Results + 4);
    code.call(155); // clock_ms
    code.keepResult(Results + 8);
    code.call(162, {0, 0, 0}); // mod_play(NULL, 0, 0)
    code.keepResult(Results + 12);
    code.call(164); // mod_position
    code.keepResult(Results + 16);
    code.end();
    const uint32_t drawOffset = uint32_t(code.words.size() * 4);
    code.words.push_back(rvJalr(0, TestCode::Ra, 0));
    auto cart = testCartridge(code, updateOffset, drawOffset);
    assert(cart);
    Runtime runtime;
    NullAudioSink silent;
    runtime.setAudioSink(&silent);
    FirmwareAudio firmware;
    std::string e;
    const std::vector<uint8_t> noImage;
    assert(firmware.attach(runtime, *cart, noImage, e));
    assert(runtime.load(*cart, e) && runtime.init(e));
    for (uint32_t frame = 0; frame < FramesToPlay; ++frame) {
        assert(runtime.frame(0, e));
        firmware.frameDone();
        firmware.take();
    }
    assert(guestWord(runtime, Results) == EngineVoices);
    assert(int32_t(guestWord(runtime, Results + 4)) >= 0);
    // Frame 9 starts at 297 ms; the engine has rendered the whole 20 ms buffers before it.
    assert(guestWord(runtime, Results + 8) == 280);
    assert(int32_t(guestWord(runtime, Results + 12)) < 0);
    assert(guestWord(runtime, Results + 16) == 0xffffffffu);
}
#endif
// ABI 1.22 table: the hashes of prg32_abi_hash.h, the provided features, and the input rules of Phase E.
static void testAbi122Table() {
    static_assert(Runtime::CurrentAbiHash == 0x28080967u);
    static_assert(Runtime::AbiFunctionCount == 202u);
    static_assert(Runtime::AbiMinorVersion == 22u);
    static_assert(Runtime::AbiDebugCall == 181u);
    static_assert((Runtime::ProvidedFeatures & Runtime::FeatureSaves) == (1u << 9));
    // PRG32_FEATURE_SAVE_MIN_INTERVAL: a feature bit without a table entry of its own.
    static_assert((Runtime::ProvidedFeatures & Runtime::FeatureSaveMinInterval) == (1u << 21));
    static_assert(SaveErrorBusy == -8);
    static_assert((Runtime::ProvidedFeatures & Runtime::FeatureReadKey) == (1u << 19));
    // sd_files (bit 23): announced on every firmware target, with or without a card slot.
    static_assert((Runtime::ProvidedFeatures & Runtime::FeatureSdFiles) == (1u << 23));
    // key_modifiers (bit 24, ABI 1.20), sd_carts and web (25 and 26, ABI 1.21), cart_icon (27, ABI 1.22).
    constexpr uint32_t ConsoleFeatures = (1u << 24) | (1u << 25) | (1u << 26) | (1u << 27);
    static_assert((Runtime::ProvidedFeatures & ConsoleFeatures) == ConsoleFeatures);
    static_assert((Runtime::ProvidedFeatures & Runtime::FeatureReadMouse) == (1u << 20));
    // audio_pcm16 (bit 10) to audio_handles (bit 18) are provided exactly when the firmware audio engine
    // performs ABI #151-#178.
    // audio_mod_invert_loop (bit 22) comes with the engine too (PRG32 Phase D increment 19).
    constexpr uint32_t EngineAudio = (1u << 10) | (1u << 11) | (1u << 12) | (1u << 13) | (1u << 14) |
                                     (1u << 15) | (1u << 16) | (1u << 17) | (1u << 18) | (1u << 22);
    static_assert(Runtime::FirmwareEngineAudioFeatures == EngineAudio);
#ifdef PRG32QT_FIRMWARE_AUDIO
    static_assert((Runtime::ProvidedFeatures & EngineAudio) == EngineAudio);
#else
    static_assert((Runtime::ProvidedFeatures & EngineAudio) == 0);
#endif
    for (const uint32_t hash : {0x006427c2u,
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
                                0xe87fa0c4u,
                                0x28080967u})
        assert(Runtime::abiHashCompatible(hash));
    assert(!Runtime::abiHashCompatible(0));
    constexpr uint32_t Left = 1u << 0, Right = 1u << 1, Up = 1u << 2, Down = 1u << 3, A = 1u << 4;
    assert(Runtime::cancelOpposing(Left | Right) == 0);
    assert(Runtime::cancelOpposing(Up | Down | A) == A);
    assert(Runtime::cancelOpposing(Left | Up) == (Left | Up));
    assert(Runtime::cancelOpposing(Left | Right | Up) == Up);
    // A cartridge reads the register after the rule: LEFT+RIGHT is neither, in ABI #1 and #140.
    constexpr uint32_t Results = TestLoadAddress + 0x900u;
    Runtime runtime;
    runTestCartridge(
        runtime,
        [](TestCode&) {},
        [&](TestCode& c) {
            c.call(1);
            c.keepResult(Results);
            c.call(140);
            c.keepResult(Results + 4);
        });
    std::string e;
    assert(runtime.frame(Left | Right | A, e));
    assert(guestWord(runtime, Results) == A);
    assert(guestWord(runtime, Results + 4) == 0);
}
// A GuestVarArgs over a fake guest: the slot words in `words` (slot 1 first) and memory in `memory`.
struct FakeGuest {
    std::vector<uint32_t> words;
    std::vector<uint8_t> memory = std::vector<uint8_t>(64, 0);
    static constexpr uint32_t Base = 0x1000u;
    GuestVarArgs args() {
        GuestVarArgs a;
        a.word = [this](uint32_t slot) { return slot - 1 < words.size() ? words[slot - 1] : 0u; };
        a.text = [this](uint32_t address, size_t limit) {
            std::string text;
            for (size_t i = 0; i < limit && address - Base + i < memory.size(); i++) {
                const char c = char(memory[address - Base + i]);
                if (!c)
                    break;
                text.push_back(c);
            }
            return text;
        };
        a.bytes = [this](uint32_t address, size_t length) {
            return std::string(memory.begin() + (address - Base), memory.begin() + (address - Base + length));
        };
        a.store = [this](uint32_t address, uint64_t value, uint32_t width) {
            for (uint32_t i = 0; i < width; i++)
                memory[address - Base + i] = uint8_t(value >> (8 * i));
        };
        return a;
    }
};
// prg32_debug() (#181, ABI 1.17): printf conversions over ILP32 variadic slots, the 255-byte cut, NULL.
/** Counts every sound request a cartridge's ABI call reaches the host with. */
class CountingAudioSink final : public AudioSink {
  public:
    int requests = 0;
    void configure(int) override {
    }
    void shutdown() override {
    }
    void tone(double, int, uint8_t) override {
        ++requests;
    }
    void noteOn(int, int, uint8_t, int8_t) override {
        ++requests;
    }
    void synthNoteOn(int, int, uint8_t, int8_t, SynthParameters) override {
        ++requests;
    }
    void noteOff(int) override {
    }
    void playPCM(int, const std::vector<float>&, double, double, uint8_t, int8_t, int, int) override {
        ++requests;
    }
    void stop(int) override {
    }
    void stopAll() override {
    }
    void setMasterVolume(uint8_t) override {
    }
    void setChannelVolume(int, uint8_t) override {
    }
    void setChannelPan(int, int8_t) override {
    }
};
// ABI 1.18 retired the buzzer: #5 prg32_buzzer_tone, #7 prg32_buzzer_play_notes and #8 prg32_buzzer_sample_u8
// point at the firmware's prg32_abi_retired_silent, so a cartridge built before 1.18 that calls them runs on
// with no sound and no delay.
static void testRetiredBuzzerSilent() {
    constexpr uint32_t Notes =
        TestLoadAddress + 0x900u; // two prg32_note_t records (hz, ms) as ABI 1.17 had them
    constexpr uint32_t ToneHz = 440u;
    constexpr uint32_t ToneMs = 100u;
    constexpr uint32_t ToneDuty = 512u;
    constexpr uint32_t NoteCount = 2u;
    constexpr uint32_t SampleRate = 8000u;
    CountingAudioSink sink;
    Runtime runtime;
    runtime.setAudioSink(&sink);
    runTestCartridge(
        runtime,
        [](TestCode&) {},
        [&](TestCode& c) {
            c.call(5, {ToneHz, ToneMs, ToneDuty});
            c.call(7, {Notes, NoteCount});
            c.call(8, {Notes, NoteCount, SampleRate});
        });
    std::string e;
    assert(runtime.frame(0, e));
    assert(sink.requests == 0);
}
// ABI 1.19-1.21 microSD calls #182-#193 on a host with no card: prg32_sd_available() is 0 and every other
// call returns PRG32_SD_ERR_UNAVAILABLE (-1), as the firmware's build without a card slot does, and the name
// buffer given to prg32_sd_list() is left as it was.
static void testSdCallsWithoutCard() {
    constexpr uint32_t Name = TestLoadAddress + 0x900u;    // "a.txt" for open, size and delete
    constexpr uint32_t Buffer = TestLoadAddress + 0x980u;  // read, write and list buffer
    constexpr uint32_t Results = TestLoadAddress + 0xa00u; // one word per call, #182 first
    constexpr uint32_t Untouched = 0x5a5a5a5au;            // list must not overwrite this
    constexpr uint32_t BufferBytes = 32u;
    constexpr uint32_t ModeRead = 0u;
    constexpr uint32_t FirstHandle = 0u;
    Runtime runtime;
    runTestCartridge(
        runtime,
        [&](TestCode& c) {
            c.li(TestCode::A0, Untouched);
            c.keepResult(Buffer);
        },
        [&](TestCode& c) {
            c.call(182, {});
            c.keepResult(Results + 0);
            c.call(183, {Name, ModeRead});
            c.keepResult(Results + 4);
            c.call(184, {FirstHandle, Buffer, BufferBytes});
            c.keepResult(Results + 8);
            c.call(185, {FirstHandle, Buffer, BufferBytes});
            c.keepResult(Results + 12);
            c.call(186, {FirstHandle, 0u});
            c.keepResult(Results + 16);
            c.call(187, {FirstHandle});
            c.keepResult(Results + 20);
            c.call(188, {Name});
            c.keepResult(Results + 24);
            c.call(189, {Name});
            c.keepResult(Results + 28);
            c.call(190, {0u, Buffer, BufferBytes});
            c.keepResult(Results + 32);
            c.call(191, {FirstHandle});
            c.keepResult(Results + 36);
            c.call(192, {0u, Buffer, BufferBytes});
            c.keepResult(Results + 40);
            c.call(193, {Name});
            c.keepResult(Results + 44);
        });
    constexpr uint32_t LastCardCall = 193u; // prg32_cart_card_run
    std::string e;
    assert(runtime.frame(0, e));
    assert(guestWord(runtime, Results + 0) == 0u);
    for (uint32_t call = 1; call <= LastCardCall - Runtime::SdCallFirst; ++call)
        assert(guestWord(runtime, Results + call * 4) == uint32_t(Runtime::SdErrorUnavailable));
    assert(guestWord(runtime, Buffer) == Untouched);
}
/** A host whose transfers end when the test says so. */
class ScriptedConsole final : public ConsoleService {
  public:
    std::string started;
    int abandoned = 0;
    std::vector<uint8_t> icon;
    std::map<int, StoredCartridge> stored;
    int running = -1, savedDefault = -1;
    using ConsoleService::finish;
    std::optional<StoredCartridge> storedCartridge(int slot) override {
        const auto found = stored.find(slot);
        return found == stored.end() ? std::nullopt : std::optional(found->second);
    }
    int loadedSlot() const override {
        return running;
    }
    const std::vector<uint8_t>* storedIcon(uint8_t slot) override {
        return slot == 2 ? &icon : nullptr;
    }

  protected:
    void beginGet(const std::string& url) override {
        started = url;
    }
    void beginInstall(const std::string& id, const std::string& version, int slot) override {
        started = id + "@" + version + ">" + std::to_string(slot);
    }
    void abandonGet() override {
        ++abandoned;
    }
    bool slotEmpty(int slot) const override {
        return slot != 0;
    }
    int savedDefaultSlot() const override {
        return savedDefault;
    }
    bool saveDefaultSlot(int slot) override {
        savedDefault = slot;
        return true;
    }
};
// The slot calls #41-#46 (prg32_cart.c): prg32_cart_info_t, the default slot, and a switch that waits for
// the running entry to return.
static void testSlotCalls() {
    constexpr uint32_t Results = TestLoadAddress + 0x900u;
    constexpr uint32_t Info = TestLoadAddress + 0xa00u;
    constexpr uint32_t EmptyInfo = TestLoadAddress + 0xa80u;
    constexpr uint32_t OutsideGuest = 0x10u;
    constexpr uint32_t Untouched = 0x5a5a5a5au;
    ScriptedConsole console;
    console.stored[3] = {"Pong", 0x1234u, 0x5678u, 0x9abu, Cartridge::FlagAudioBlock};
    console.stored[6] = {"Quiet", 4u, 8u, 0u, Cartridge::FlagAbiTable};
    console.running = 3;
    Runtime runtime;
    runtime.setConsoleService(&console);
    const auto load = [&] {
        runTestCartridge(
            runtime,
            [&](TestCode& c) {
                // The word after the 68-byte record must stay as it is.
                c.li(TestCode::A0, Untouched);
                c.keepResult(Info + 68);
            },
            [&](TestCode& c) {
                uint32_t result = Results;
                const auto call = [&](uint32_t index, std::initializer_list<uint32_t> arguments) {
                    c.call(index, arguments);
                    c.keepResult(result);
                    result += 4;
                };
                call(41, {});
                call(42, {3u, Info});
                call(42, {5u, EmptyInfo});
                call(42, {8u, EmptyInfo});
                call(42, {3u, 0u});
                call(42, {3u, OutsideGuest});
                call(44, {});
                call(46, {});
                call(45, {5u});
                call(45, {8u});
                call(45, {6u});
                call(44, {});
                call(43, {5u});
                call(43, {8u});
                call(43, {3u});
                call(46, {});
            });
    };
    load();
    std::string e;
    assert(!runtime.takeSlotRequest());
    assert(runtime.frame(0, e));
    constexpr uint32_t Refused = uint32_t(-1);
    const std::array<uint32_t, 16> expected = {
        2, 0, 0, Refused, Refused, Refused, Refused, Refused, Refused, Refused, 0, 6, Refused, Refused, 0, 0};
    for (uint32_t call = 0; call < expected.size(); ++call)
        assert(guestWord(runtime, Results + call * 4) == expected[call]);
    const auto text = [&](uint32_t address) {
        return std::string(reinterpret_cast<const char*>(runtime.guestBytes(address, 1)));
    };
    assert(text(Info) == "cart3" && text(Info + 8) == "Pong");
    assert(guestWord(runtime, Info + 40) == TestLoadAddress);
    assert(guestWord(runtime, Info + 44) == 0x1234u && guestWord(runtime, Info + 48) == 0x5678u);
    assert(guestWord(runtime, Info + 52) == 0x9abu);
    assert(guestWord(runtime, Info + 56) == 1u); // the first cartridge loaded
    // flags, slot 3, loaded; then stored, audio and padding.
    assert(guestWord(runtime, Info + 60) == (Cartridge::FlagAudioBlock | 3u << 16 | 1u << 24));
    assert(guestWord(runtime, Info + 64) == 0x0101u);
    assert(guestWord(runtime, Info + 68) == Untouched);
    // An empty slot succeeds with only its name, number and the load address.
    assert(text(EmptyInfo) == "cart5" && guestWord(runtime, EmptyInfo + 8) == 0);
    assert(guestWord(runtime, EmptyInfo + 60) == 5u << 16 && guestWord(runtime, EmptyInfo + 64) == 0);
    // The last request of the call wins, and it is taken once.
    assert(runtime.takeSlotRequest() == 6);
    assert(!runtime.takeSlotRequest());
    // A default whose slot was emptied is none; a request does not outlive its cartridge.
    console.stored.erase(6);
    assert(console.defaultSlot() == -1 && console.setDefaultSlot(-1) == 0 && console.savedDefault == -1);
    assert(runtime.frame(0, e));
    load();
    assert(!runtime.takeSlotRequest());

    // After a request the old cartridge's draw does not run, in a whole frame or in the debugger.
    TestCode code;
    code.begin();
    code.end();
    const uint32_t updateOffset = code.begin();
    code.call(43, {3u});
    code.end();
    const uint32_t drawOffset = code.begin();
    code.li(TestCode::A0, Untouched);
    code.keepResult(Results + 0x80u);
    code.end();
    const auto cartridge = testCartridge(code, updateOffset, drawOffset);
    assert(cartridge && runtime.load(*cartridge, e) && runtime.init(e));
    assert(runtime.frame(0, e));
    assert(runtime.takeSlotRequest() == 3);
    assert(guestWord(runtime, Results + 0x80u) == 0);
    do {
        assert(runtime.debugStep(0, e));
    } while (runtime.debugPhase() != "idle");
    assert(runtime.takeSlotRequest() == 3);
    assert(guestWord(runtime, Results + 0x80u) == 0);

    // The console without storage: empty slots that still have names.
    ConsoleService offline;
    assert(offline.storedCount() == 0 && offline.defaultSlot() == -1);
    assert(offline.setDefaultSlot(0) == -1 && offline.setDefaultSlot(-1) == 0);
}
// The network's strings #28 and #29 are never NULL, and each keeps its own memory.
static void testNetworkText() {
    constexpr uint32_t Results = TestLoadAddress + 0x900u;
    ScriptedConsole console;
    Runtime runtime;
    runtime.setConsoleService(&console);
    runTestCartridge(
        runtime,
        [](TestCode&) {},
        [&](TestCode& c) {
            for (uint32_t call = 0; call < 3; ++call) {
                constexpr uint32_t Calls[] = {28u, 29u, 61u};
                c.call(Calls[call], {0u});
                c.keepResult(Results + call * 4);
            }
        });
    const auto text = [&](uint32_t call) {
        const uint32_t address = guestWord(runtime, Results + call * 4);
        assert(runtime.guestBytes(address, 1));
        return std::string(reinterpret_cast<const char*>(runtime.guestBytes(address, 1)));
    };
    std::string e;
    assert(runtime.frame(0, e));
    assert(text(0) == "-" && text(1).empty() && text(2) == "NONE");
    console.setNetworkAddress("192.0.2.7");
    assert(runtime.frame(0, e));
    assert(text(0) == "192.0.2.7" && text(1).empty() && text(2) == "NONE");
    console.setNetworkAddress("");
    assert(console.networkAddress() == "-");
}
// prg32_read_mouse() (#180, ABI 1.16): counts are taken once, kept past a record's range, and a click between
// two reads is seen.
static void testReadMouse() {
    constexpr uint32_t Results = TestLoadAddress + 0x900u;
    constexpr uint32_t Record = Results + 0x20u;
    Runtime runtime;
    const auto load = [&] {
        runTestCartridge(
            runtime,
            [](TestCode&) {},
            [&](TestCode& c) {
                c.call(180, {0u});
                c.keepResult(Results);
                c.call(180, {Record});
                c.keepResult(Results + 4);
            });
    };
    std::string e;
    const auto read = [&](int dx, int dy, int wheel, uint8_t buttons) {
        assert(runtime.frame(0, e));
        const uint32_t movement = guestWord(runtime, Record), rest = guestWord(runtime, Record + 4);
        return int16_t(movement) == dx && int16_t(movement >> 16) == dy && int8_t(rest) == wheel &&
               uint8_t(rest >> 8) == buttons;
    };
    load();
    // No mouse: a zeroed record and 0, whatever the host reports.
    runtime.moveMouse(5, 5, 1);
    runtime.setMouseButtons(Runtime::MouseLeft);
    assert(!runtime.mouseUsed());
    assert(read(0, 0, 0, 0) && guestWord(runtime, Results) == 0 && guestWord(runtime, Results + 4) == 0);
    assert(runtime.mouseUsed());
    // The probe with NULL takes nothing; the read takes everything.
    runtime.setMousePresent(true);
    runtime.moveMouse(5, -7, 2);
    runtime.moveMouse(1, 0, -3);
    assert(read(6, -7, -1, 0) && guestWord(runtime, Results) == 1 && guestWord(runtime, Results + 4) == 1);
    assert(read(0, 0, 0, 0));
    // More than an int16_t or int8_t holds arrives in parts, and the kept total has a limit.
    runtime.moveMouse(40000, -40000, 200);
    assert(read(32767, -32767, 127, 0));
    assert(read(7233, -7233, 73, 0));
    runtime.moveMouse(2000000, 0, 0);
    for (int part = 0; part < 1000000 / 32767; ++part)
        assert(read(32767, 0, 0, 0));
    assert(read(1000000 % 32767, 0, 0, 0));
    // A press and release between two reads is seen once; a held button stays.
    runtime.setMouseButtons(Runtime::MouseLeft);
    runtime.setMouseButtons(0);
    assert(read(0, 0, 0, Runtime::MouseLeft));
    assert(read(0, 0, 0, 0));
    runtime.setMouseButtons(Runtime::MouseRight | Runtime::MouseForward);
    assert(read(0, 0, 0, 0x12) && read(0, 0, 0, 0x12));
    // Movement before a cartridge starts is dropped, and so is that of a mouse taken away.
    runtime.moveMouse(9, 9, 9);
    runtime.setMouseButtons(0);
    load();
    assert(!runtime.mouseUsed());
    assert(read(0, 0, 0, 0));
    runtime.moveMouse(9, 9, 9);
    runtime.setMousePresent(false);
    assert(read(0, 0, 0, 0));
    runtime.setMousePresent(true);
    assert(read(0, 0, 0, 0));
}
// The argument rules and request states of prg32_web.c (ABI 1.21).
static void testConsoleServiceRules() {
    ConsoleService offline;
    assert(offline.webStatus() == WebErrorIdle);
    assert(!offline.webBody() && !offline.webUrl());
    assert(offline.webGet("ftp://example.org/") == WebErrorUrl);
    assert(offline.webGet("store:api") == WebErrorUrl);
    assert(offline.webGet("http://example.org/a b") == WebErrorUrl);
    assert(offline.webGet("http://example.org/\"") == WebErrorUrl);
    const std::string prefix = "http://h/";
    const std::string longest = prefix + std::string(ConsoleService::WebUrlMax - 1 - prefix.size(), 'a');
    assert(offline.webGet(longest + "a") == WebErrorUrl);
    // Without a network an accepted request ends in WebErrorConnect, with an empty body.
    assert(offline.webGet(longest) == 0);
    assert(offline.webStatus() == WebErrorConnect);
    assert(offline.webBody()->empty() && *offline.webUrl() == longest);
    assert(offline.storeInstall("a.game", "1.0.0", ConsoleService::StoreToCard) == WebErrorSlot);
    assert(offline.storeInstall("a.game", "1.0.0", ConsoleService::SlotCount) == WebErrorSlot);
    assert(offline.storeInstall("a/game", "1.0.0", 1) == WebErrorUrl);
    assert(offline.storeInstall("a.game", "", 1) == WebErrorUrl);
    assert(offline.storeInstall("a.game", "1.0.0", 1) == 0);
    assert(offline.webStatus() == WebErrorConnect && !offline.webUrl());

    ScriptedConsole console;
    assert(console.webGet("store:/api/games") == 0 && console.started == "store:/api/games");
    assert(console.webStatus() == 0 && !console.webBody());
    // A new request closes the running one.
    assert(console.webGet("http://b/") == 0 && console.abandoned == 1);
    console.finish(404, {'n', 'o'}, "http://c/");
    assert(console.webStatus() == 404 && console.webBody()->size() == 2 && *console.webUrl() == "http://c/");
    console.webClose();
    assert(console.webStatus() == WebErrorIdle && console.abandoned == 1);
    // A failed GET keeps no body; a failed installation keeps the reason.
    assert(console.webGet("http://b/") == 0);
    console.finish(WebErrorIo, {'x'});
    assert(console.webBody()->empty());
    assert(console.storeInstall("game", "1", 0) == WebErrorSlot);
    assert(console.storeInstall("game", "1", 3) == 0 && console.started == "game@1>3");
    console.finish(WebErrorCartridge, {'w', 'h', 'y'});
    assert(console.webStatus() == WebErrorCartridge && console.webBody()->size() == 3);
    // A started installation runs on after a close, and the next request waits for it.
    assert(console.storeInstall("game", "1", 3) == 0);
    console.webClose();
    assert(console.webGet("http://b/") == WebErrorBusy);
    console.finish(200, {});
    assert(console.webStatus() == WebErrorIdle);
    assert(console.webGet("http://b/") == 0);
}
// A cartridge's calls #194-#201 through the table: arguments, guest copies and their bounds.
static void testConsoleCalls() {
    constexpr uint32_t Url = TestLoadAddress + 0x900u;
    constexpr uint32_t Buffer = TestLoadAddress + 0x940u;
    constexpr uint32_t Results = TestLoadAddress + 0xa00u;
    constexpr uint32_t OutsideGuest = 0x10u;
    constexpr uint32_t IconSlot = 2u;
    ScriptedConsole console;
    console.icon = {0x89, 'P', 'N', 'G', 0x0d, 0x0a};
    Runtime runtime;
    runtime.setConsoleService(&console);
    runTestCartridge(
        runtime,
        [&](TestCode& c) {
            // "http://a/" as little-endian words.
            const char text[12] = "http://a/";
            for (uint32_t word = 0; word < 3; ++word) {
                uint32_t value = 0;
                std::memcpy(&value, text + word * 4, 4);
                c.li(TestCode::A0, value);
                c.keepResult(Url + word * 4);
            }
            c.call(194, {Url});
            c.keepResult(Results);
        },
        [&](TestCode& c) {
            c.call(195);
            c.keepResult(Results + 4);
            c.call(196);
            c.keepResult(Results + 8);
            c.call(197, {1u, Buffer, 2u});
            c.keepResult(Results + 12);
            c.call(197, {4u, Buffer, 8u});
            c.keepResult(Results + 16);
            c.call(197, {0u, OutsideGuest, 2u});
            c.keepResult(Results + 20);
            c.call(198, {Buffer + 16, 9u});
            c.keepResult(Results + 24);
            c.call(198, {Buffer + 16, 10u});
            c.keepResult(Results + 28);
            c.call(201, {IconSlot, 4u, Buffer + 32, 64u});
            c.keepResult(Results + 32);
            c.call(201, {IconSlot, 6u, Buffer + 32, 64u});
            c.keepResult(Results + 36);
            c.call(201, {IconSlot + 1, 0u, Buffer + 32, 64u});
            c.keepResult(Results + 40);
            c.call(200, {Url, Url, 1u});
            c.keepResult(Results + 44);
        });
    assert(console.started == "http://a/");
    assert(guestWord(runtime, Results) == 0);
    std::string e;
    // Running: no status, size or address yet. The refused installation leaves the request alone.
    assert(runtime.frame(0, e));
    assert(guestWord(runtime, Results + 4) == 0);
    assert(int32_t(guestWord(runtime, Results + 8)) == WebErrorIdle);
    assert(int32_t(guestWord(runtime, Results + 28)) == WebErrorIdle);
    assert(int32_t(guestWord(runtime, Results + 44)) == WebErrorUrl);
    console.finish(200, {'a', 'b', 'c', 'd'});
    assert(runtime.frame(0, e));
    assert(guestWord(runtime, Results + 4) == 200);
    assert(guestWord(runtime, Results + 8) == 4);
    assert(guestWord(runtime, Results + 12) == 2);
    assert((guestWord(runtime, Buffer) & 0xffffu) == ('b' | uint32_t('c') << 8));
    assert(guestWord(runtime, Results + 16) == 0);
    assert(int32_t(guestWord(runtime, Results + 20)) == WebErrorIdle);
    assert(int32_t(guestWord(runtime, Results + 24)) == WebErrorTooLarge);
    assert(guestWord(runtime, Results + 28) == 9);
    assert(guestWord(runtime, Buffer + 16) == guestWord(runtime, Url));
    assert(guestWord(runtime, Results + 32) == 2);
    assert((guestWord(runtime, Buffer + 32) & 0xffffu) == 0x0a0du);
    assert(guestWord(runtime, Results + 36) == 0);
    assert(int32_t(guestWord(runtime, Results + 40)) == -1);
    // The request ends with the cartridge.
    runTestCartridge(runtime, [](TestCode&) {});
    assert(console.webStatus() == WebErrorIdle);
}
// Ctrl and Alt in the high byte of a typed key (ABI 1.20), as prg32_hid_keyboard_typed() reports them.
static void testTypedKeyModifiers() {
    constexpr uint16_t Control = Runtime::KeyModifierControl;
    constexpr uint16_t Alt = Runtime::KeyModifierAlt;
    TypedModifiers none;
    assert(typedKeyValue('S', u's', none) == 's');
    assert(typedKeyValue(0xe8, u'\u00e8', none) == 0);
    TypedModifiers control;
    control.control = true;
    // Hosts report Ctrl+S as the control code 0x13 and Ctrl+H as a backspace.
    assert(typedKeyValue('S', u'\x13', control) == (Control | 's'));
    assert(typedKeyValue('H', u'\b', control) == (Control | 'h'));
    assert(typedKeyValue(0x01000004, Runtime::KeyEnter, control) == (Control | Runtime::KeyEnter));
    assert(typedKeyValue(0x01000021, 0, control) == 0); // the Ctrl key alone
    control.shift = true;
    assert(typedKeyValue('C', u'\x03', control) == (Control | 'C'));
    TypedModifiers option;
    option.alt = true;
    option.composesText = true;
    assert(typedKeyValue('S', u'\u00df', option) == (Alt | 's'));
    assert(typedKeyValue('@', u'@', option) == '@');
    TypedModifiers both;
    both.control = true;
    both.alt = true;
    assert(typedKeyValue('1', u'1', both) == (Control | Alt | '1'));
}
static void testDebugFormat() {
    {
        FakeGuest guest;
        guest.words = {uint32_t(-42), 0xbeefu, 'Z', FakeGuest::Base, FakeGuest::Base};
        std::memcpy(guest.memory.data(), "abc", 4);
        assert(formatDebugLine("%d %#x %c [%5s] [%-4.2s] 100%%", guest.args()) ==
               "-42 0xbeef Z [  abc] [ab  ] 100%");
    }
    {
        // %llx after one word in slot 1 (a1): the pair starts at the next even slot, a2/a3.
        FakeGuest guest;
        guest.words = {7u, 0x9abcdef0u, 0x12345678u};
        assert(formatDebugLine("%d %llx", guest.args()) == "7 123456789abcdef0");
        // First argument 64-bit: slot 1 is odd, so the pair is slots 2 and 3 and slot 1 is padding.
        FakeGuest padded;
        padded.words = {0xffffffffu, 5u, 0u};
        assert(formatDebugLine("%lld", padded.args()) == "5");
    }
    {
        // A double is passed as its IEEE 754 bits in an aligned slot pair.
        FakeGuest guest;
        const double value = 2.5;
        uint64_t bits = 0;
        std::memcpy(&bits, &value, sizeof bits);
        guest.words = {0u, uint32_t(bits), uint32_t(bits >> 32)};
        assert(formatDebugLine("%.2f", guest.args()) == "2.50");
    }
    {
        // A long double (binary128) is passed by reference: 1.5 has exponent 16383 and fraction bit 111 set.
        FakeGuest guest;
        guest.words = {FakeGuest::Base};
        guest.memory[14] = 0xffu;
        guest.memory[15] = 0x3fu;
        guest.memory[13] = 0x80u;
        assert(formatDebugLine("%.1Lf", guest.args()) == "1.5");
    }
    {
        // `*` width and precision, %p, NULL %s, %hhd narrowing, %n, an unknown conversion, and a trailing %.
        FakeGuest guest;
        guest.words = {6u, 3u, 0x2au, 0x40801234u, 0u, 0x1ffu, FakeGuest::Base};
        assert(formatDebugLine("[%*.*d] %p %s %hhd%n %k %", guest.args()) ==
               "[   042] 0x40801234 (null) -1 %k %");
        // %n stored the 29 bytes before it as a 32-bit int.
        assert(guest.memory[0] == 29 && guest.memory[1] == 0);
    }
    {
        // Longer than 255 bytes: 252 bytes of text and "...", as the firmware's 256-byte buffer.
        FakeGuest guest;
        const std::string line = formatDebugLine(std::string(300, 'a'), guest.args());
        assert(line.size() == DebugLineMaxBytes);
        assert(line == std::string(252, 'a') + "...");
        assert(formatDebugLine(std::string(255, 'b'), guest.args()) == std::string(255, 'b'));
        // A huge width is capped and then cut with the line.
        guest.words = {1u};
        assert(formatDebugLine("%2000000000d", guest.args()).size() == DebugLineMaxBytes);
    }
    {
        // Slots 8 and above are the caller's stack words.
        FakeGuest guest;
        guest.words = {1, 2, 3, 4, 5, 6, 7, 8, 9};
        assert(formatDebugLine("%d%d%d%d%d%d%d%d%d", guest.args()) == "123456789");
    }
    // Through the runtime: a cartridge writes its format to memory and calls #181 with a1-a3.
    constexpr uint32_t Format = TestLoadAddress + 0x900u;
    std::vector<std::string> lines;
    Runtime runtime;
    runtime.setDebugLineCallback([&](const std::string& line) { lines.push_back(line); });
    runTestCartridge(runtime, [&](TestCode& c) {
        // "n=%d %llx\0" as little-endian words.
        const char text[12] = "n=%d %llx";
        for (uint32_t word = 0; word < 3; word++) {
            uint32_t value = 0;
            std::memcpy(&value, text + word * 4, 4);
            c.li(TestCode::T0, Format + word * 4);
            c.li(TestCode::A0, value);
            c.words.push_back(rvSw(TestCode::A0, TestCode::T0, 0));
        }
        c.call(Runtime::AbiDebugCall, {Format, 42u, 0x89abcdefu, 0x1u});
        // prg32_debug(NULL) prints nothing.
        c.call(Runtime::AbiDebugCall, {0u});
    });
    assert(lines.size() == 1);
    assert(lines[0] == "n=42 189abcdef");
}
// prg32_read_key() (#179): typed keys are queued whole or refused, read oldest first, dropped at load.
static void testReadKey() {
    constexpr uint32_t Results = TestLoadAddress + 0x900u;
    constexpr uint32_t MouseRecord = Results + 0x20u;
    constexpr uint16_t Enter = 10;
    Runtime runtime;
    const auto load = [&] {
        runTestCartridge(
            runtime,
            [](TestCode&) {},
            [&](TestCode& c) {
                for (uint32_t read = 0; read < 4; ++read) {
                    c.call(179);
                    c.keepResult(Results + read * 4);
                }
                c.call(180, {MouseRecord});
                c.keepResult(Results + 16);
            });
    };
    size_t pending = 0;
    assert(runtime.typeKeys({'x'}, pending) && pending == 1);
    load();
    assert(runtime.typedKeysPending() == 0); // typed before the cartridge loaded: dropped
    assert(runtime.typeKeys({'h', 'i', Enter}, pending) && pending == 3);
    std::string e;
    assert(runtime.frame(0, e));
    assert(guestWord(runtime, Results) == 'h');
    assert(guestWord(runtime, Results + 4) == 'i');
    assert(guestWord(runtime, Results + 8) == Enter);
    assert(guestWord(runtime, Results + 12) == 0);
    // No mouse: #180 returns 0.
    assert(guestWord(runtime, Results + 16) == 0);
    const std::vector<uint16_t> full(Runtime::TypedKeyQueueSize, uint16_t('a'));
    assert(runtime.typeKeys(full, pending) && pending == Runtime::TypedKeyQueueSize);
    assert(!runtime.typeKeys({'b'}, pending) && pending == Runtime::TypedKeyQueueSize);
}
// The `.prg32sav` container and store rules of save ABI 1.9 (PRG32 docs/software/save_abi.md).
static void testSaveStore() {
    SaveStore store;
    const std::string app = "name:abi-test";
    const std::vector<uint8_t> payload{'P', 'R', 'G', '3', '2', '!'};
    assert(store.write(app, 2, 7, payload) == 0);
    const std::vector<uint8_t>* container = store.container(app, 2);
    assert(container && container->size() == SaveStore::HeaderSize + payload.size());
    // The same bytes prg32.save.prg32sav.pack() gives for this save (sequence 1).
    const uint32_t crcField = uint32_t((*container)[16]) | uint32_t((*container)[17]) << 8 |
                              uint32_t((*container)[18]) << 16 | uint32_t((*container)[19]) << 24;
    assert(crcField == 0x2b77a2dfu);
    assert(crc32(*container) == 0xfa085edfu);
    assert(!SaveStore::checkHeader(*container));
    // Import keeps app, slot, schema and payload; the store gives its own sequence.
    SaveStore copy;
    assert(copy.write("other", 0, 1, payload) == 0);
    SaveEntry stored;
    const char* reason = nullptr;
    assert(copy.import(*container, stored, reason) == 0 && !reason);
    assert(stored.app == app && stored.slot == 2 && stored.schema == 7 && stored.sequence == 2);
    std::vector<uint8_t> damaged = *container;
    damaged.back() ^= 1u;
    assert(copy.import(damaged, stored, reason) == SaveErrorInvalid);
    assert(std::string(reason) == "save CRC mismatch");
    damaged = *container;
    damaged[20] = 1; // flags
    assert(std::string(SaveStore::checkHeader(damaged)) == "save flags are not zero");
    // Restore keeps the newest sequence and continues after it.
    SaveStore restored;
    assert(!restored.restore(*container));
    assert(restored.write(app, 3, 0, {}) == 0);
    assert(restored.entry(app, 3)->sequence == 2);
    // Quota: three full saves (3 x 16496 stored bytes) fit in 64 KiB, a fourth does not.
    const std::vector<uint8_t> big(SaveStore::MaxSize, 0x5a);
    SaveStore quota;
    for (uint32_t slot = 0; slot < 3; ++slot)
        assert(quota.write(app, slot, 0, big) == 0);
    assert(quota.write(app, 3, 0, big) == SaveErrorQuota);
    // Each changed write of slot 0 below is 1000 ms after the last, so the minimum interval never refuses it.
    uint32_t quotaClockMs = 0;
    quota.setClock([&quotaClockMs] { return quotaClockMs; });
    quotaClockMs += SaveStore::MinIntervalMs;
    std::vector<uint8_t> bigChanged = big;
    bigChanged.back() ^= 1u;
    assert(quota.write(app, 0, 0, bigChanged) == 0); // replacing a save counts its old size out
    quotaClockMs += SaveStore::MinIntervalMs;
    assert(quota.write(app, 9, 0, payload) == SaveErrorInvalid);
    assert(quota.remove(app, 1) == 1 && quota.remove(app, 1) == 0);
    // A refused persistence keeps the previous save.
    quota.setPersist([](const std::string&, uint32_t, const std::vector<uint8_t>*) { return false; });
    assert(quota.write(app, 0, 1, payload) == SaveErrorIo);
    assert(quota.entry(app, 0)->size == SaveStore::MaxSize);
    assert(quota.stats().failures == 1);
    // The META scanner takes the top-level "id" only, as meta_json_id() does.
    const auto id = [](const char* text) {
        return SaveStore::metaJsonId(
            std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(text), strlen(text)));
    };
    assert(id(R"({"authors":[{"id":"no"}],"id":"org.example.game"})") ==
           std::optional<std::string>("org.example.game"));
    assert(!id(R"({"authors":{"id":"no"}})"));
    assert(!id(R"({"id":"a\"b"})"));
    assert(!id(R"({"id":7})"));
}
/** A payload whose every byte depends on a pattern number, as the golden save harness's patterns. */
static std::vector<uint8_t> savePattern(uint32_t pattern, size_t size = 64) {
    std::vector<uint8_t> bytes(size);
    for (size_t index = 0; index < size; ++index)
        bytes[index] = uint8_t(pattern * 31u + index);
    return bytes;
}
/** The counters the golden traces print after each step. */
static bool saveCounters(const SaveStore& store, uint32_t appends, uint32_t skipped, uint32_t busy) {
    return store.stats().appends == appends && store.stats().skipped == skipped && store.stats().busy == busy;
}
/** A container made by another console, as a host import brings it. */
static std::vector<uint8_t> importedContainer(const std::string& app,
                                              uint32_t slot,
                                              uint32_t schema,
                                              uint32_t timestamp,
                                              const std::vector<uint8_t>& payload) {
    SaveStore maker;
    // Write, then patch the timestamp (offset 36) and recompute the CRC (offset 16, over bytes 20 on).
    assert(maker.write(app, slot, schema, payload) == 0);
    std::vector<uint8_t> container = *maker.container(app, slot);
    put32(container, 36, timestamp);
    put32(container, 16, crc32(std::span<const uint8_t>(container.data() + 20, container.size() - 20)));
    assert(!SaveStore::checkHeader(container));
    return container;
}
// PRG32 tests/golden/expected/save_skip.txt (Phase F increment 11): writes and imports equal to the
// stored save store nothing, keep the sequence and count in `skipped`.
static void testSaveSkipTrace() {
    SaveStore store;
    uint32_t clockMs = 0;
    store.setClock([&clockMs] { return clockMs; });
    // Every changed write below is a second after the last one, so the interval rule stays out of the way.
    const auto later = [&clockMs] { clockMs += SaveStore::MinIntervalMs; };
    const std::string app = "name:skip";
    const std::vector<uint8_t> original = savePattern(5, 1000);
    assert(store.write(app, 0, 5, original) == 0 && saveCounters(store, 1, 0, 0));
    assert(store.write(app, 0, 5, original) == 0 && saveCounters(store, 1, 1, 0));
    assert(store.write(app, 0, 5, original) == 0 && saveCounters(store, 1, 2, 0));
    assert(store.entry(app, 0)->sequence == 1);
    // Any difference writes: the last byte, the original again, the schema, the length, the slot.
    std::vector<uint8_t> changed = original;
    changed.back() ^= 0xffu;
    later();
    assert(store.write(app, 0, 5, changed) == 0 && saveCounters(store, 2, 2, 0));
    later();
    assert(store.write(app, 0, 5, original) == 0 && saveCounters(store, 3, 2, 0));
    later();
    assert(store.write(app, 0, 6, original) == 0 && saveCounters(store, 4, 2, 0));
    const std::vector<uint8_t> shorter(original.begin(), original.end() - 1);
    later();
    assert(store.write(app, 0, 6, shorter) == 0 && saveCounters(store, 5, 2, 0));
    assert(store.write(app, 1, 6, shorter) == 0 && saveCounters(store, 6, 2, 0));
    assert(store.write(app, 1, 6, shorter) == 0 && saveCounters(store, 6, 3, 0));
    // An empty save, then a delete: a deleted slot is never equal.
    assert(store.write(app, 2, 1, {}) == 0 && saveCounters(store, 7, 3, 0));
    assert(store.write(app, 2, 1, {}) == 0 && saveCounters(store, 7, 4, 0));
    later();
    assert(store.write(app, 2, 2, {}) == 0 && saveCounters(store, 8, 4, 0));
    assert(store.remove(app, 2) == 1 && saveCounters(store, 9, 4, 0));
    later();
    assert(store.write(app, 2, 2, {}) == 0 && saveCounters(store, 10, 4, 0));
    // The largest save, and one bit changed in its middle.
    std::vector<uint8_t> largest = savePattern(9, SaveStore::MaxSize);
    assert(store.write(app, 3, 1, largest) == 0 && saveCounters(store, 11, 4, 0));
    assert(store.write(app, 3, 1, largest) == 0 && saveCounters(store, 11, 5, 0));
    largest[SaveStore::MaxSize / 2] ^= 1u;
    later();
    assert(store.write(app, 3, 1, largest) == 0 && saveCounters(store, 12, 5, 0));
    // Other applications are told apart.
    assert(store.write("name:other", 0, 5, original) == 0 && saveCounters(store, 13, 5, 0));
    assert(store.write("name:other", 0, 5, original) == 0 && saveCounters(store, 13, 6, 0));
    // Imports compare the timestamp too; an equal import keeps the stored sequence.
    const std::vector<uint8_t> imported = savePattern(4, 100);
    SaveEntry stored;
    const char* reason = nullptr;
    assert(store.import(importedContainer(app, 4, 1, 1234, imported), stored, reason) == 0);
    assert(saveCounters(store, 14, 6, 0));
    const uint32_t importedSequence = stored.sequence;
    assert(store.import(importedContainer(app, 4, 1, 1234, imported), stored, reason) == 0);
    assert(saveCounters(store, 14, 7, 0) && stored.sequence == importedSequence);
    assert(store.import(importedContainer(app, 4, 1, 1235, imported), stored, reason) == 0);
    assert(saveCounters(store, 15, 7, 0) && stored.timestamp == 1235);
    // A cartridge write of that payload has timestamp 0, so it differs.
    assert(store.write(app, 4, 1, imported) == 0 && saveCounters(store, 16, 7, 0));
    // 200 equal writes of 16 KiB store nothing.
    const std::vector<uint8_t> repeated = savePattern(11, SaveStore::MaxSize);
    for (int write = 0; write < 200; ++write)
        assert(store.write("name:repeat", 5, 1, repeated) == 0);
    assert(saveCounters(store, 17, 206, 0));
    // After a restart (the containers restored into a new store) the stored save is still compared.
    SaveStore restarted;
    for (const SaveEntry& entry : store.list())
        assert(!restarted.restore(*store.container(entry.app, entry.slot)));
    assert(restarted.write("name:repeat", 5, 1, repeated) == 0 && saveCounters(restarted, 0, 1, 0));
}
// PRG32 tests/golden/expected/save_interval.txt (Phase F increment 12): PRG32_SAVE_ERR_BUSY and `busy`.
static void testSaveIntervalTrace() {
    SaveStore store;
    uint32_t clockMs = 10000;
    store.setClock([&clockMs] { return clockMs; });
    const std::string app = "name:interval";
    // A changed write within the limit is refused, the old save kept.
    assert(store.write(app, 0, 1, savePattern(1)) == 0 && saveCounters(store, 1, 0, 0));
    clockMs = 10016;
    assert(store.write(app, 0, 1, savePattern(2)) == SaveErrorBusy && saveCounters(store, 1, 0, 1));
    const std::vector<uint8_t>* kept = store.container(app, 0);
    assert(std::equal(kept->begin() + SaveStore::HeaderSize, kept->end(), savePattern(1).begin()));
    clockMs = 10999;
    assert(store.write(app, 0, 1, savePattern(2)) == SaveErrorBusy && saveCounters(store, 1, 0, 2));
    clockMs = 11000;
    assert(store.write(app, 0, 1, savePattern(2)) == 0 && saveCounters(store, 2, 0, 2));
    // A write equal to the stored save is never refused; a refused write does not restart the time.
    clockMs = 11001;
    assert(store.write(app, 0, 1, savePattern(2)) == 0 && saveCounters(store, 2, 1, 2));
    clockMs = 11500;
    assert(store.write(app, 0, 1, savePattern(3)) == SaveErrorBusy && saveCounters(store, 2, 1, 3));
    clockMs = 12000;
    assert(store.write(app, 0, 1, savePattern(3)) == 0 && saveCounters(store, 3, 1, 3));
    // Slots and applications have their own time.
    clockMs = 12001;
    assert(store.write(app, 1, 1, savePattern(4)) == 0 && saveCounters(store, 4, 1, 3));
    assert(store.write(app, 2, 1, savePattern(5)) == 0 && saveCounters(store, 5, 1, 3));
    assert(store.write("name:other", 0, 1, savePattern(6)) == 0 && saveCounters(store, 6, 1, 3));
    assert(store.write(app, 1, 1, savePattern(7)) == SaveErrorBusy && saveCounters(store, 6, 1, 4));
    // A delete is not limited, and keeps the slot's time.
    clockMs = 12100;
    assert(store.remove(app, 1) == 1 && saveCounters(store, 7, 1, 4));
    assert(store.write(app, 1, 1, savePattern(7)) == SaveErrorBusy && saveCounters(store, 7, 1, 5));
    clockMs = 13001;
    assert(store.write(app, 1, 1, savePattern(7)) == 0 && saveCounters(store, 8, 1, 5));
    // Host imports are not limited and do not start the time.
    clockMs = 13002;
    SaveEntry stored;
    const char* reason = nullptr;
    for (uint32_t pattern = 20; pattern < 23; ++pattern)
        assert(store.import(importedContainer(app, 3, 1, 0, savePattern(pattern)), stored, reason) == 0);
    assert(saveCounters(store, 11, 1, 5));
    assert(store.write(app, 3, 1, savePattern(30)) == 0 && saveCounters(store, 12, 1, 5));
    assert(store.write(app, 3, 1, savePattern(31)) == SaveErrorBusy && saveCounters(store, 12, 1, 6));
    // Twenty 16 KiB writes a second apart are all taken; the next at once is refused.
    for (uint32_t write = 0; write < 20; ++write) {
        clockMs = 20000 + write * SaveStore::MinIntervalMs;
        assert(store.write(app, 4, 1, savePattern(40 + write, SaveStore::MaxSize)) == 0);
    }
    assert(saveCounters(store, 32, 1, 6));
    assert(store.write(app, 4, 1, savePattern(99, SaveStore::MaxSize)) == SaveErrorBusy);
    assert(saveCounters(store, 32, 1, 7));
    // The time is lost at a restart: the first write after it is taken.
    SaveStore restarted;
    restarted.setClock([&clockMs] { return clockMs; });
    for (const SaveEntry& entry : store.list())
        assert(!restarted.restore(*store.container(entry.app, entry.slot)));
    clockMs += 1;
    assert(restarted.write(app, 4, 1, savePattern(99, SaveStore::MaxSize)) == 0 &&
           saveCounters(restarted, 1, 0, 0));
    clockMs += 1;
    assert(restarted.write(app, 4, 1, savePattern(100, SaveStore::MaxSize)) == SaveErrorBusy);
    assert(saveCounters(restarted, 1, 0, 1));
    // The clock's 32-bit millisecond wrap.
    SaveStore wrapping;
    wrapping.setClock([&clockMs] { return clockMs; });
    clockMs = 4294966796u;
    assert(wrapping.write(app, 0, 1, savePattern(1)) == 0);
    clockMs = 4294966796u + 999u; // 4294967795
    assert(wrapping.write(app, 0, 1, savePattern(2)) == SaveErrorBusy);
    clockMs = 4294966796u + SaveStore::MinIntervalMs; // wraps to 4294967796 mod 2^32 = 500
    assert(wrapping.write(app, 0, 1, savePattern(2)) == 0 && saveCounters(wrapping, 2, 0, 1));
}
// The save calls #144-#150 name the application from the cartridge header and use the store.
static void testSaveCalls() {
    constexpr uint32_t Results = TestLoadAddress + 0x900u;
    constexpr uint32_t Buffer = Results + 0x40u, Info = Results + 0x60u, Caps = Results + 0x80u;
    constexpr uint32_t PayloadBytes = 8;
    SaveStore store;
    Runtime runtime;
    // Without a store, the calls report PRG32_SAVE_ERR_UNAVAILABLE.
    runTestCartridge(runtime, [&](TestCode& c) {
        c.call(144, {0, 1, TestLoadAddress, PayloadBytes});
        c.keepResult(Results);
    });
    assert(guestWord(runtime, Results) == uint32_t(SaveErrorUnavailable));
    runtime.setSaveStore(&store);
    runTestCartridge(
        runtime,
        [&](TestCode& c) {
            // Save the first 8 code bytes as slot 1, schema 5.
            c.call(144, {1, 5, TestLoadAddress, PayloadBytes});
            c.keepResult(Results);
        },
        [&](TestCode& c) {
            c.call(146, {1});
            c.keepResult(Results + 4);
            c.call(147, {1});
            c.keepResult(Results + 8);
            c.call(145, {1, Buffer, PayloadBytes - 1});
            c.keepResult(Results + 12);
            c.call(145, {1, Buffer, PayloadBytes});
            c.keepResult(Results + 16);
            c.call(149, {1, Info});
            c.keepResult(Results + 20);
            c.call(150, {Caps});
            c.keepResult(Results + 24);
            c.call(148, {1});
            c.keepResult(Results + 28);
            c.call(146, {1});
            c.keepResult(Results + 32);
            c.call(147, {9});
            c.keepResult(Results + 36);
        });
    assert(runtime.applicationId() == "name:abi-test");
    assert(guestWord(runtime, Results) == 0);
    const auto saved = store.entry("name:abi-test", 1);
    assert(saved && saved->size == PayloadBytes && saved->schema == 5);
    std::string e;
    assert(runtime.frame(0, e));
    assert(guestWord(runtime, Results + 4) == 1);
    assert(guestWord(runtime, Results + 8) == PayloadBytes);
    assert(guestWord(runtime, Results + 12) == uint32_t(SaveErrorTooSmall));
    assert(guestWord(runtime, Results + 16) == PayloadBytes);
    assert(guestWord(runtime, Buffer) == guestWord(runtime, TestLoadAddress));
    assert(guestWord(runtime, Buffer + 4) == guestWord(runtime, TestLoadAddress + 4));
    assert(guestWord(runtime, Results + 20) == 0);
    assert(guestWord(runtime, Info) == PayloadBytes);
    assert(guestWord(runtime, Info + 4) == 5);
    assert(guestWord(runtime, Info + 8) == saved->sequence);
    assert(guestWord(runtime, Results + 24) == 0);
    assert(guestWord(runtime, Caps) == SaveStore::SlotCount);
    assert(guestWord(runtime, Caps + 4) == SaveStore::MaxSize);
    assert(guestWord(runtime, Caps + 8) == SaveStore::AppQuota);
    assert(guestWord(runtime, Caps + 12) == SaveStore::storedSize(PayloadBytes));
    assert(guestWord(runtime, Results + 28) == 0);
    assert(guestWord(runtime, Results + 32) == 0);
    assert(guestWord(runtime, Results + 36) == uint32_t(SaveErrorInvalid));
    assert(!store.entry("name:abi-test", 1));
}
/**
 * A guest call longer than the former 10 million instructions (heavy Pompeii frames come close) completes
 * under Runtime::CallInstructionBudget, while a call that never returns still stops with "instruction budget
 * exhausted".
 */
static void testCallInstructionBudget() {
    // Loop counter in t0 (x5); 0x600 << 12 = 6,291,456 iterations of two instructions each.
    const uint32_t loopUpperImmediate = 0x600u;
    const uint32_t luiT0 = (loopUpperImmediate << 12) | (5u << 7) | 0x37u;
    // addi t0, t0, -1: I-type, imm[11:0] = 0xfff.
    const uint32_t decrementT0 = (0xfffu << 20) | (5u << 15) | (5u << 7) | 0x13u;
    // bne t0, x0, -4: B-type with imm[12|10:5] = 0x7f and imm[4:1|11] = 0x1d.
    const uint32_t branchBack = (0x7fu << 25) | (5u << 15) | (1u << 12) | (0x1du << 7) | 0x63u;
    // jalr x0, 0(ra): return to the host.
    const uint32_t returnToHost = (1u << 15) | 0x67u;
    // jal x0, -4 (J-type, imm[20|10:1|11|19:12] = 0xffdff): jump back to the branch forever.
    const uint32_t jumpBackForever = (0xffdffu << 12) | 0x6fu;
    std::vector<uint8_t> memory(64);
    const uint32_t program[] = {luiT0, decrementT0, branchBack, returnToHost};
    memcpy(memory.data(), program, sizeof program);
    std::string error;
    Rv32Cpu cpu;
    cpu.reset(0x1000, &memory);
    assert(cpu.call(0x1000, 0, Runtime::CallInstructionBudget, error));
    assert(cpu.retiredInstructions() > 10'000'000u);
    memcpy(memory.data() + 12, &jumpBackForever, 4);
    cpu.reset(0x1000, &memory);
    const uint64_t smallBudget = 1000u;
    assert(!cpu.call(0x1000, 0, smallBudget, error));
    assert(error == "instruction budget exhausted");
}

int main() {
#ifdef PRG32QT_FIRMWARE_AUDIO
    testFirmwareAudioTrustBoundary();
    testFirmwareAudioExtendedCalls();
    testFirmwareAudioAdvanceTo();
#endif
    testCallInstructionBudget();
    testAbi18Calls();
    testAnalogStick();
    testAbiHashZeroRefused();
    testAbi122Table();
    testSdCallsWithoutCard();
    testConsoleServiceRules();
    testConsoleCalls();
    testSlotCalls();
    testReadMouse();
    testNetworkText();
    testTypedKeyModifiers();
    testRetiredBuzzerSilent();
    testDebugFormat();
    testReadKey();
    // prg32_input_type_char(): printable ASCII and the five control keys type; anything else does not.
    assert(Runtime::typeCharacter('a') == 'a');
    assert(Runtime::typeCharacter('\n') == Runtime::KeyEnter);
    assert(Runtime::typeCharacter('\t') == Runtime::KeyTab);
    assert(Runtime::typeCharacter(Runtime::KeyDelete) == Runtime::KeyDelete);
    assert(Runtime::typeCharacter('\r') == 0);
    assert(Runtime::typeCharacter(0xc3) == 0);
    testSaveStore();
    testSaveSkipTrace();
    testSaveIntervalTrace();
    testSaveCalls();
    VirtualClock virtualClock;
    virtualClock.addCycles(160'000'000);
    assert(virtualClock.nanoseconds() == 1'000'000'000);
    virtualClock.reset();
    virtualClock.addCycles(1);
    assert(virtualClock.nanoseconds() == 6);
    assert(esp32C6InstructionCycles(InstructionTimingClass::BranchTaken) >
           esp32C6InstructionCycles(InstructionTimingClass::BranchNotTaken));
    assert(esp32C6InstructionCycles(InstructionTimingClass::Divide) >
           esp32C6InstructionCycles(InstructionTimingClass::Multiply));
    uint32_t abiArguments[8]{};
    abiArguments[2] = 10;
    abiArguments[3] = 20;
    assert(esp32C6AbiCycles(56, abiArguments) > esp32C6AbiCycles(55, abiArguments));
    static_assert(prg32qt::input::Left == 1);
    static_assert(prg32qt::input::Right == 2);
    static_assert(prg32qt::input::Up == 4);
    static_assert(prg32qt::input::Down == 8);
    static_assert(prg32qt::input::A == 16);
    static_assert(prg32qt::input::B == 32);
    static_assert(prg32qt::input::Select == 64);
    static_assert(prg32qt::input::C == 128);
    static_assert(prg32qt::input::D == 256);
    static_assert(prg32qt::input::L == 512);
    static_assert(prg32qt::input::R == 1024);
    static_assert(Runtime::AbiFunctionCount == 202);
    static_assert(Runtime::AbiMinorVersion == 22);
    static_assert((Runtime::ProvidedFeatures & Runtime::FeatureMultiplayer) != 0);
    static_assert(sizeof(MultiplayerPeer) == 24);
    static_assert(prg32qt::input::RestartMask == (16 | 32 | 8));
    // The firmware's restart hold: 2 s without a break, read at least once a second.
    LongPress press;
    assert(!press.update(true, 100, 2000));
    assert(!press.update(true, 1100, 2000));
    assert(!press.update(true, 2099, 2000));
    assert(press.update(true, 2100, 2000));
    assert(!press.update(true, 2101, 2000)); // counts again
    assert(!press.update(false, 3000, 2000));
    assert(!press.update(true, 3100, 2000)); // letting go started the time again
    assert(!press.update(true, 4100, 2000));
    assert(!press.update(true, 5101, 2000)); // a gap over 1 s did too
    assert(!press.update(true, 6101, 2000));
    assert(press.update(true, 7101, 2000));
    InputState input;
    input.set(InputState::Keyboard, 1, true);
    input.set(InputState::Ui, 16, true);
    assert(input.merged() == 17);
    input.replace(InputState::Controller0, 64 | 2);
    assert(input.merged() == 83);
    input.set(InputState::Keyboard, 1, false);
    assert(input.merged() == 82);
    input.clear(InputState::Ui);
    assert(input.merged() == 66);
    assert(input.takeMerged() == 67);
    input.set(InputState::Keyboard, 1, true);
    input.set(InputState::Keyboard, 1, false);
    assert(input.takeMerged() == 67);
    assert(input.takeMerged() == 66);
    assert(crc32(std::span<const uint8_t>((const uint8_t*)"123456789", 9)) == 0xcbf43926u);
    const SynthParameters synth = decodeSynthId(uint16_t(3u | (12u << 2) | (15u << 6) | (2u << 10)));
    assert(synth.waveform == 3);
    assert(synth.pulseWidth == 12);
    assert(synth.cutoff == 15);
    assert(synth.resonance == 2);
    Framebuffer f;
    f.clear(0);
    f.rect(2, 3, 4, 5, 0xffff);
    assert(f.rgb565Pixels()[3 * 320 + 2] == 0xffff);
    f.rectIndexed(INT_MAX, 0, 1, 1, 7);
    f.rectIndexed(INT_MIN, 0, INT_MAX, 1, 7);
    f.rectIndexed(0, INT_MAX, 1, 1, 7);
    f.rectIndexed(0, INT_MIN, 1, INT_MAX, 7);
    assert(f.rgb565Pixels()[3 * 320 + 2] == 0xffff);
    f.setPalette(7, 0x1234);
    f.pixelIndexed(1, 1, 7);
    assert(f.rgb565Pixels()[321] == 0x1234);
    std::vector<uint8_t> b(sizeof(CartHeaderV2) + 4);
    memcpy(b.data(), "PRG2", 4);
    put16(b, 4, 1);
    put16(b, 6, 1);
    put16(b, 8, sizeof(CartHeaderV2));
    put32(b, 12, 0x40800000);
    put32(b, 16, 4);
    put32(b, 20, 4096);
    put32(b, 24, 0);
    put32(b, 28, 0);
    put32(b, 32, 0);
    memcpy(b.data() + 40, "test", 4);
    b[sizeof(CartHeaderV2) + 0] = 0x13;
    b[sizeof(CartHeaderV2) + 1] = 0;
    b[sizeof(CartHeaderV2) + 2] = 0;
    b[sizeof(CartHeaderV2) + 3] = 0;
    put32(b, 36, crc32(std::span<const uint8_t>(b.data() + sizeof(CartHeaderV2), 4)));
    put32(b, sizeof(CartHeaderV1), Runtime::CurrentAbiHash);
    std::string e;
    auto c = Cartridge::parse(b, e);
    assert(c && c->name() == "test");
    std::vector<uint8_t> m(64); // addi a0,x0,42 ; jalr x0,0(ra)
    uint32_t i1 = (42u << 20) | (10u << 7) | 0x13u, i2 = (1u << 15) | 0x67u;
    memcpy(m.data(), &i1, 4);
    memcpy(m.data() + 4, &i2, 4);
    Rv32Cpu cpu;
    cpu.reset(0x1000, &m);
    assert(cpu.beginCall(0x1000, 0, e));
    assert(cpu.callActive());
    assert(cpu.step(e));
    assert(cpu.reg(10) == 42);
    assert(cpu.lastInstructionAddress() == 0x1000);
    assert(cpu.callActive());
    assert(cpu.step(e));
    assert(cpu.lastInstructionAddress() == 0x1004);
    assert((cpu.recentInstructionAddresses() == std::vector<uint32_t>{0x1000, 0x1004}));
    assert(!cpu.callActive());
    assert(disassembleRv32(0x1000, i1, 4) == "addi a0, zero, 42");
    assert(disassembleRv32(0x1004, i2, 4) == "jalr zero, 0(ra)");
    cpu.reset(0x1000, &m);
    assert(cpu.call(0x1000, 0, 10, e));
    assert(cpu.reg(10) == 42);
    assert(cpu.retiredInstructions() == 2);
    assert(cpu.virtualCycles() == esp32C6InstructionCycles(InstructionTimingClass::Alu) +
                                      esp32C6InstructionCycles(InstructionTimingClass::Jump));
    const uint64_t cyclesBeforeAbi = cpu.virtualCycles();
    cpu.chargeAbi(55, abiArguments);
    assert(cpu.virtualCycles() > cyclesBeforeAbi);
    cpu.reset(0x1000, &m);
    assert(cpu.virtualCycles() == 0);
    cpu.setPerformanceMode(PerformanceMode::Optimal);
    assert(cpu.call(0x1000, 0, 10, e));
    assert(cpu.virtualCycles() == cpu.retiredInstructions());
    cpu.reset(0x1000, &m);
    cpu.setPerformanceMode(PerformanceMode::Unlimited);
    assert(cpu.call(0x1000, 0, 10, e));
    assert(cpu.virtualCycles() == cpu.retiredInstructions());
    bool memoryAccessOk = false;
    m.assign(4, 0xa5);
    cpu.reset(0x1000, &m);
    cpu.store32(0x1000, 0x12345678, memoryAccessOk);
    assert(memoryAccessOk);
    assert((m == std::vector<uint8_t>{0x78, 0x56, 0x34, 0x12}));
    m.assign(4, 0xa5);
    cpu.store16(0x1003, 0x1234, memoryAccessOk);
    assert(!memoryAccessOk);
    assert(m == std::vector<uint8_t>(4, 0xa5));
    cpu.store32(0x1001, 0x12345678, memoryAccessOk);
    assert(!memoryAccessOk);
    assert(m == std::vector<uint8_t>(4, 0xa5));
    cpu.reset(0xfffffffc, &m);
    cpu.store32(0xfffffffe, 0x12345678, memoryAccessOk);
    assert(!memoryAccessOk);
    assert(m == std::vector<uint8_t>(4, 0xa5));
    testFirmwareTileCompatibility();
    std::cout << "PRG32-QT portable core tests passed\n";
}
