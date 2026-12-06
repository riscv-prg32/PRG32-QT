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
#include <cassert>
#include <climits>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <functional>
#include <iostream>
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
// ABI 1.9 saves (#144-#150) as components/prg32/prg32_save.c of PRG32 SDK development 41769e3 answers them.
static void testSaveCalls() {
    constexpr uint32_t Results = TestLoadAddress + 0xa00u;
    constexpr uint32_t Data = TestLoadAddress + 0xb00u;
    constexpr uint32_t Buffer = TestLoadAddress + 0xb40u;
    constexpr uint32_t Info = TestLoadAddress + 0xb80u;
    constexpr uint32_t Caps = TestLoadAddress + 0xbc0u;
    constexpr uint32_t Payload = 0x44434241u; // "ABCD"
    constexpr uint32_t PayloadSize = 4;
    constexpr uint32_t Schema = 7;
    constexpr uint32_t ManualSlot = 1;
    constexpr uint32_t InvalidSlot = SaveStore::SlotCount;
    constexpr uint32_t TooSmallCapacity = 2;
    constexpr uint32_t BigCapacity = 64;
    // One container of a 4-byte payload: the 112-byte header and the payload, padded to 4 bytes.
    constexpr uint32_t StoredContainer = SaveStore::HeaderSize + PayloadSize;
    const auto directory = std::filesystem::temp_directory_path() / "prg32qt-core-tests-saves";
    std::filesystem::remove_all(directory);
    std::string e;
    {
        Runtime runtime;
        runtime.setSaveDirectory(directory);
        runTestCartridge(runtime, [&](TestCode& c) {
            c.li(TestCode::A0, Payload);
            c.keepResult(Data);
            c.call(144, {ManualSlot, Schema, Data, PayloadSize}); // save_write
            c.keepResult(Results);
            c.call(146, {ManualSlot}); // save_exists
            c.keepResult(Results + 4);
            c.call(147, {ManualSlot}); // save_size
            c.keepResult(Results + 8);
            c.call(145, {ManualSlot, Buffer, TooSmallCapacity}); // save_read, buffer too small
            c.keepResult(Results + 12);
            c.call(145, {ManualSlot, Buffer, BigCapacity}); // save_read
            c.keepResult(Results + 16);
            c.call(149, {ManualSlot, Info}); // save_info
            c.keepResult(Results + 20);
            c.call(150, {Caps}); // save_caps
            c.keepResult(Results + 24);
            c.call(146, {InvalidSlot});
            c.keepResult(Results + 28);
            c.call(144, {0, 0, Data, SaveStore::MaxSize + 1}); // over the largest save
            c.keepResult(Results + 32);
            c.call(147, {0}); // empty autosave slot
            c.keepResult(Results + 36);
        });
        assert(runtime.applicationIdentity() == "name:abi-test");
        assert(guestWord(runtime, Results) == 0);
        assert(guestWord(runtime, Results + 4) == 1);
        assert(guestWord(runtime, Results + 8) == PayloadSize);
        assert(guestWord(runtime, Results + 12) == uint32_t(SaveStore::ErrTooSmall));
        assert(guestWord(runtime, Results + 16) == PayloadSize);
        assert(guestWord(runtime, Buffer) == Payload);
        assert(guestWord(runtime, Results + 20) == 0);
        assert(guestWord(runtime, Info) == PayloadSize);
        assert(guestWord(runtime, Info + 4) == Schema);
        assert(guestWord(runtime, Info + 8) >= 1);
        assert(guestWord(runtime, Results + 24) == 0);
        assert(guestWord(runtime, Caps) == SaveStore::SlotCount);
        assert(guestWord(runtime, Caps + 4) == SaveStore::MaxSize);
        assert(guestWord(runtime, Caps + 8) == SaveStore::AppQuota);
        assert(guestWord(runtime, Caps + 12) == StoredContainer);
        assert(guestWord(runtime, Caps + 16) == SaveStore::Capacity - StoredContainer);
        assert(guestWord(runtime, Results + 28) == uint32_t(SaveStore::ErrInvalid));
        assert(guestWord(runtime, Results + 32) == uint32_t(SaveStore::ErrInvalid));
        assert(guestWord(runtime, Results + 36) == uint32_t(SaveStore::ErrNotFound));
    }
    // A new session finds the save on disk, as a power cycle keeps it on flash; delete removes it.
    {
        Runtime runtime;
        runtime.setSaveDirectory(directory);
        runTestCartridge(runtime, [&](TestCode& c) {
            c.call(145, {ManualSlot, Buffer, BigCapacity});
            c.keepResult(Results);
            c.call(148, {ManualSlot}); // save_delete
            c.keepResult(Results + 4);
            c.call(146, {ManualSlot});
            c.keepResult(Results + 8);
            c.call(148, {ManualSlot}); // deleting an empty slot succeeds
            c.keepResult(Results + 12);
        });
        assert(guestWord(runtime, Results) == PayloadSize);
        assert(guestWord(runtime, Buffer) == Payload);
        assert(guestWord(runtime, Results + 4) == 0);
        assert(guestWord(runtime, Results + 8) == 0);
        assert(guestWord(runtime, Results + 12) == 0);
    }
    std::filesystem::remove_all(directory);
    // The container is the console's export format: magic, version 1, a 112-byte header, and a CRC.
    const std::vector<uint8_t> payload = {1, 2, 3};
    const auto container = SaveStore::encodeContainer("name:abi-test", 2, 5, 9, 0, payload);
    assert(container.size() == SaveStore::HeaderSize + payload.size());
    assert(std::memcmp(container.data(), "PRG32SAV", 8) == 0);
    assert(container[8] == 1 && container[10] == SaveStore::HeaderSize);
    assert(std::memcmp(container.data() + 48, "name:abi-test", 13) == 0);
}
// ABI 1.16 typed keys (#179) and mouse (#180), as components/prg32/prg32_controller.c answers them.
static void testKeyAndMouse() {
    constexpr uint32_t Results = TestLoadAddress + 0xa00u;
    constexpr uint32_t Mouse = TestLoadAddress + 0xb00u;
    Runtime runtime;
    runTestCartridge(
        runtime,
        [](TestCode&) {},
        [&](TestCode& c) {
            c.call(179);
            c.keepResult(Results);
            c.call(179);
            c.keepResult(Results + 4);
            c.call(179);
            c.keepResult(Results + 8);
            c.call(180, {Mouse});
            c.keepResult(Results + 12);
            c.call(180, {0}); // NULL only tests for a mouse
            c.keepResult(Results + 16);
        });
    assert(runtime.pushKey('A'));
    assert(runtime.pushKey(Runtime::KeyEnter));
    std::string e;
    assert(runtime.frame(0, e));
    assert(guestWord(runtime, Results) == 'A');
    assert(guestWord(runtime, Results + 4) == Runtime::KeyEnter);
    assert(guestWord(runtime, Results + 8) == 0);
    // No mouse: 0 and a zeroed prg32_mouse_t.
    assert(guestWord(runtime, Results + 12) == 0);
    assert(guestWord(runtime, Mouse) == 0 && guestWord(runtime, Mouse + 4) == 0);
    // Movement beyond int16_t and int8_t is kept for the next read.
    constexpr int32_t FarRight = 40000, Up = -5, Wheel = 300;
    runtime.setMouse(true, Runtime::MouseLeft);
    runtime.moveMouse(FarRight, Up, Wheel);
    assert(runtime.frame(0, e));
    assert(guestWord(runtime, Results + 12) == 1);
    assert(guestWord(runtime, Results + 16) == 1);
    const uint32_t first = guestWord(runtime, Mouse);
    assert(int16_t(first & 0xffff) == 32767 && int16_t(first >> 16) == Up);
    const uint32_t wheelAndButtons = guestWord(runtime, Mouse + 4);
    assert(int8_t(wheelAndButtons & 0xff) == 127 && ((wheelAndButtons >> 8) & 0xff) == Runtime::MouseLeft);
    assert(runtime.frame(0, e));
    const uint32_t second = guestWord(runtime, Mouse);
    assert(int16_t(second & 0xffff) == FarRight - 32767 && int16_t(second >> 16) == 0);
    assert(int8_t(guestWord(runtime, Mouse + 4) & 0xff) == 127);
    // The key queue holds 32 keys, as PRG32_INPUT_KEY_QUEUE.
    for (size_t key = 0; key < Runtime::KeyQueueCapacity; ++key)
        assert(runtime.pushKey('x'));
    assert(!runtime.pushKey('y'));
}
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
    // ABI #3 input_read_menu() keeps only PRG32_INPUT_BUTTONS_MASK.
    assert(runtime.frame(0xfffu, e));
    assert(guestWord(runtime, Results + 16) == 0x7ffu);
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
int main() {
#ifdef PRG32QT_FIRMWARE_AUDIO
    testFirmwareAudioTrustBoundary();
    testFirmwareAudioExtendedCalls();
#endif
    testSaveCalls();
    testKeyAndMouse();
    testAbi18Calls();
    testAnalogStick();
    testAbiHashZeroRefused();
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
    static_assert(Runtime::AbiFunctionCount == 181);
    static_assert(Runtime::AbiMinorVersion == 16);
    static_assert(Runtime::abiHashCompatible(0x71b93e23u) && Runtime::abiHashCompatible(0x61cd4735u));
    static_assert((Runtime::ProvidedFeatures & Runtime::FeatureMultiplayer) != 0);
    static_assert(sizeof(MultiplayerPeer) == 24);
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
