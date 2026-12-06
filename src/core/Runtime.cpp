// PRG32 ABI dispatch and portable runtime services for the architecture's guest/host boundary.
#include "Runtime.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
namespace prg32 {
namespace {
// Byte offsets in the packed actor record exposed by ABI calls #100-#103.
constexpr uint32_t ActorXOffset = 0;
constexpr uint32_t ActorYOffset = 4;
constexpr uint32_t ActorVelocityXOffset = 8;
constexpr uint32_t ActorVelocityYOffset = 12;
constexpr uint32_t ActorWidthOffset = 16;
constexpr uint32_t ActorHeightOffset = 18;
constexpr uint32_t ActorStatusOffset = 20;
constexpr uint32_t ActorLayerOffset = 22;
constexpr uint32_t ActorReservedOffset = 23;
// Full scale of an axis, and the mid-scale reading of ABI #142 without an analog stick.
constexpr int32_t AxisFullScale = 127;
constexpr uint32_t AnalogRawCenter = 2048;
// Largest 12-bit ADC reading of ABI #142.
constexpr int32_t AnalogRawMaximum = 4095;
// PRG32_JOYSTICK_AXIS_DEADZONE in the firmware's prg32_config.h: tilts this small read 0.
constexpr int32_t AxisDeadzone = 12;
// PRG32_INPUT_BUTTONS_MASK: every button of the firmware's input register (ABI #2 and #3 read only these).
constexpr uint32_t InputButtonsMask = 0x7ffu;
// PRG32_TILE_FLAG_* and PRG32_PLATFORM_* bits from the firmware's prg32.h.
constexpr uint8_t TileFlagSolid = 1u << 0, TileFlagPlatform = 1u << 1, TileFlagHazard = 1u << 2,
                  TileFlagCollect = 1u << 3;
constexpr uint16_t PlatformOnGround = 1u << 0, PlatformHitLeft = 1u << 1, PlatformHitRight = 1u << 2,
                   PlatformHitHead = 1u << 3, PlatformHazard = 1u << 4, PlatformCollect = 1u << 5;
// PRG32_BTN_* input bits used by actor_step.
constexpr uint32_t ButtonLeft = 1u << 0, ButtonRight = 1u << 1, ButtonUp = 1u << 2, ButtonDown = 1u << 3,
                   ButtonA = 1u << 4;
/** The firmware's digital axis: both directions together cancel, and neither is 0. */
int32_t digitalAxis(uint32_t input, uint32_t negativeButton, uint32_t positiveButton) {
    int32_t axis = 0;
    if (input & negativeButton)
        axis -= AxisFullScale;
    if (input & positiveButton)
        axis += AxisFullScale;
    return axis;
}
/** A -127..127 tilt as the 12-bit ADC reading a centred stick would give (ABI #142). */
uint32_t rawFromTilt(int tilt) {
    const int32_t span = AnalogRawMaximum - int32_t(AnalogRawCenter);
    return uint32_t(int32_t(AnalogRawCenter) +
                    std::clamp(tilt, -AxisFullScale, AxisFullScale) * span / AxisFullScale);
}
} // namespace

// Port of map_axis() in the firmware's prg32_joystick_analog.c, after the ADC reading became a tilt.
int32_t Runtime::stickAxis(int tilt) {
    const int32_t clamped = std::clamp(tilt, -AxisFullScale, AxisFullScale);
    int32_t magnitude = clamped < 0 ? -clamped : clamped;
    if (magnitude <= AxisDeadzone)
        return 0;
    magnitude = (magnitude - AxisDeadzone) * AxisFullScale / (AxisFullScale - AxisDeadzone);
    return clamped < 0 ? -magnitude : magnitude;
}
void Runtime::setAnalogStick(bool available, int tiltX, int tiltY) {
    analogAvailable_ = available;
    analogTiltX_ = available ? std::clamp(tiltX, -AxisFullScale, AxisFullScale) : 0;
    analogTiltY_ = available ? std::clamp(tiltY, -AxisFullScale, AxisFullScale) : 0;
}

static void wr16(std::vector<uint8_t>& m, size_t o, uint16_t v) {
    m[o] = v;
    m[o + 1] = v >> 8;
}
static void wr32(std::vector<uint8_t>& m, size_t o, uint32_t v) {
    for (int i = 0; i < 4; i++)
        m[o + i] = v >> (i * 8);
}
static int si(uint32_t v) {
    return int(int32_t(v));
}
// Port of the firmware's draw_tile_pixels: the whole 8x8 cell gets the tile background, then the set
// bits are drawn in the foreground colour. Undefined tiles are all zero, so they paint black. Only tile
// 0 is skipped when transparentZero is set; any other tile still paints its background.
void Runtime::drawTile(int px, int py, uint8_t id, bool transparentZero) {
    if (transparentZero && id == 0)
        return;
    const TileDef& tile = tiles_[id];
    fb_.rect(px, py, 8, 8, tile.bg);
    if (tile.fg == tile.bg)
        return;
    fb_.draw1BPP(px, py, 8, 8, tile.bits, tile.fg, nullptr);
}
void Runtime::drawPlayfield(uint8_t layer, bool transparentZero) {
    if (layer > 1 || !playfieldReady_)
        return;
    int originX = scrollX_[layer] + int(int64_t(cameraX_) * parallaxX_[layer] / 256);
    int originY = scrollY_[layer] + int(int64_t(cameraY_) * parallaxY_[layer] / 256);
    int startX = originX >= 0 ? originX / 8 : -((-originX + 7) / 8);
    int startY = originY >= 0 ? originY / 8 : -((-originY + 7) / 8);
    int offsetX = originX - startX * 8;
    int offsetY = originY - startY * 8;
    for (int screenY = -offsetY, row = 0; screenY < Framebuffer::Height; screenY += 8, ++row) {
        int mapY = (startY + row) % 32;
        if (mapY < 0)
            mapY += 32;
        for (int screenX = -offsetX, column = 0; screenX < Framebuffer::Width; screenX += 8, ++column) {
            int mapX = (startX + column) % 64;
            if (mapX < 0)
                mapX += 64;
            drawTile(screenX, screenY, playfield_[layer][mapY * 64 + mapX], transparentZero);
        }
    }
}
uint8_t Runtime::tileAt(uint8_t layer, int x, int y) const {
    if (x < 0 || y < 0 || layer > 1)
        return 0;
    int tx = x / 8, ty = y / 8;
    if (tx >= 64 || ty >= 32)
        return 0;
    return playfield_[layer][ty * 64 + tx];
}
uint8_t Runtime::tileFlagsAt(uint8_t layer, int x, int y) const {
    return tileFlags_[tileAt(layer, x, y)];
}
bool Runtime::load(const Cartridge& c, std::string& e) {
    if (!c.isPortable()) {
        e = "PRG32-QT accepts portable ABI-table PRG32 cartridges only";
        return false;
    }
    // Like prg32_cart.c, a portable (v2-header) cartridge must name a compatible hash; 0 is not one.
    if (!abiHashCompatible(c.abiHash())) {
        e = "incompatible PRG32 ABI hash";
        return false;
    }
    if (c.requiredFeatures() & ~ProvidedFeatures) {
        char b[96];
        std::snprintf(b,
                      sizeof b,
                      "cartridge requires unavailable features 0x%08x",
                      c.requiredFeatures() & ~ProvidedFeatures);
        e = b;
        return false;
    }
    cart_ = c;
    perf_ = {};
    activePerfCase_ = -1;
    base_ = c.header().loadAddr ? c.header().loadAddr : 0x40800000u;
    uint64_t guest =
        std::max<uint64_t>(uint64_t(c.header().codeSize) + c.header().memSize + 128u * 1024u, 256u * 1024u);
    abiOffset_ = uint32_t((guest + 15) & ~15ull);
    scratchOffset_ = abiOffset_ + 4096;
    mem_.assign(size_t(scratchOffset_) + 4096, 0);
    if (c.payload().size() > mem_.size()) {
        e = "payload exceeds memory";
        return false;
    }
    std::copy(c.payload().begin(), c.payload().end(), mem_.begin());
    cpu_.reset(base_, &mem_);
    cpu_.setPerformanceMode(performanceMode_);
    cpu_.setHostRange(HostBase, AbiFunctionCount);
    cpu_.setHostCall([this](uint32_t i) { hostCall(i); });
    writeAbiTable();
    loaded_ = true;
    started_ = std::chrono::steady_clock::now();
    nextFrameCycles_ = VirtualClock::FramePeriodCycles;
    lateFrames_ = 0;
    debugPhase_ = DebugPhase::Idle;
    channelVolumes_.fill(255);
    channelPans_.fill(0);
    applicationIdentity_ = c.applicationIdentity();
    // As prg32_cart.c does when it loads a cartridge: keys typed and mouse movement before it are dropped.
    keys_.clear();
    mouseDx_ = 0;
    mouseDy_ = 0;
    mouseWheel_ = 0;
    return true;
}
const uint8_t* Runtime::guestBytes(uint32_t address, uint32_t length) const {
    const uint64_t offset = uint64_t(address) - base_;
    if (address < base_ || offset + length > mem_.size())
        return nullptr;
    return mem_.data() + offset;
}
bool Runtime::pushKey(uint16_t key) {
    if (key == 0)
        return true;
    if (keys_.size() >= KeyQueueCapacity)
        return false;
    keys_.push_back(key);
    return true;
}
uint16_t Runtime::keyForCharacter(uint8_t character) {
    constexpr uint8_t FirstPrintable = 32;
    constexpr uint8_t LastPrintable = 126;
    if (character >= FirstPrintable && character <= LastPrintable)
        return character;
    switch (character) {
    case '\n':
        return KeyEnter;
    case KeyBackspace:
        return KeyBackspace;
    case '\t':
        return KeyTab;
    case KeyEscape:
        return KeyEscape;
    case KeyDelete:
        return KeyDelete;
    default:
        return 0;
    }
}
std::string Runtime::typeText(const std::string& text, unsigned& typed, unsigned& pending) {
    if (text.empty())
        return "missing text";
    if (text.size() > TypeMaxCharacters)
        return "text too long";
    std::vector<uint16_t> keys;
    for (char character : text) {
        const uint16_t key = keyForCharacter(uint8_t(character));
        if (key == 0) {
            char reason[40];
            std::snprintf(
                reason, sizeof reason, "cannot type character 0x%02x", unsigned(uint8_t(character)));
            return reason;
        }
        keys.push_back(key);
    }
    if (keys.size() > KeyQueueCapacity - keys_.size())
        return "typed keys not read yet";
    for (uint16_t key : keys)
        keys_.push_back(key);
    typed = unsigned(keys.size());
    pending = unsigned(keys_.size());
    return {};
}
void Runtime::setMouse(bool present, uint8_t buttons) {
    mousePresent_ = present;
    mouseButtons_ = present ? buttons : 0;
}
namespace {
/** prg32_input_common.c PRG32_INPUT_MOUSE_LIMIT: pending movement saturates here. */
constexpr int32_t MouseMotionLimit = 1'000'000;
/** prg32_mouse_t's int16_t dx/dy and int8_t wheel ranges. */
constexpr int32_t MouseAxisLimit = 32767;
constexpr int32_t MouseWheelLimit = 127;
// prg32_mouse_t layout: int16_t dx at 0, int16_t dy at 2, int8_t wheel at 4, uint8_t buttons at 5.
constexpr uint32_t MouseOffsetDx = 0;
constexpr uint32_t MouseOffsetDy = 2;
constexpr uint32_t MouseOffsetWheel = 4;
constexpr uint32_t MouseOffsetButtons = 5;

int32_t mouseSum(int32_t total, int32_t delta) {
    return int32_t(std::clamp<int64_t>(int64_t(total) + delta, -MouseMotionLimit, MouseMotionLimit));
}
/** Up to `limit` counts of `total`, leaving the rest for the next read (prg32_input_mouse_take). */
int32_t mousePart(int32_t& total, int32_t limit) {
    const int32_t part = std::clamp(total, -limit, limit);
    total -= part;
    return part;
}
} // namespace
void Runtime::moveMouse(int32_t dx, int32_t dy, int32_t wheel) {
    mouseDx_ = mouseSum(mouseDx_, dx);
    mouseDy_ = mouseSum(mouseDy_, dy);
    mouseWheel_ = mouseSum(mouseWheel_, wheel);
}
uint32_t Runtime::readMouse(uint32_t mouseAddress) {
    // prg32_controller.c prg32_read_mouse: NULL only tests for a mouse; without one the movement left
    // behind is dropped and *mouse is zeroed.
    if (mouseAddress == 0)
        return mousePresent_ ? 1 : 0;
    int32_t dx = 0;
    int32_t dy = 0;
    int32_t wheel = 0;
    if (mousePresent_) {
        dx = mousePart(mouseDx_, MouseAxisLimit);
        dy = mousePart(mouseDy_, MouseAxisLimit);
        wheel = mousePart(mouseWheel_, MouseWheelLimit);
    } else {
        mouseDx_ = 0;
        mouseDy_ = 0;
        mouseWheel_ = 0;
    }
    bool ok = true;
    cpu_.store16(mouseAddress + MouseOffsetDx, uint16_t(int16_t(dx)), ok);
    cpu_.store16(mouseAddress + MouseOffsetDy, uint16_t(int16_t(dy)), ok);
    cpu_.store8(mouseAddress + MouseOffsetWheel, uint8_t(int8_t(wheel)), ok);
    cpu_.store8(mouseAddress + MouseOffsetButtons, mousePresent_ ? mouseButtons_ : 0, ok);
    return mousePresent_ ? 1 : 0;
}
int32_t Runtime::saveCall(uint32_t index, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3) {
    // Guest pointers are checked against guest memory where the console checks only for NULL and for a
    // range that wraps: on the host a range outside guest memory is PRG32_SAVE_ERR_INVALID.
    const uint32_t slot = a0;
    bool ok = true;
    switch (index) {
    case 144: {
        // prg32_save_write(slot, schema, data, size)
        const uint32_t size = a3;
        if (size > SaveStore::MaxSize)
            return SaveStore::ErrInvalid;
        const uint8_t* data = size ? guestBytes(a2, size) : nullptr;
        if (size && !data)
            return SaveStore::ErrInvalid;
        return saves_.write(applicationIdentity_, slot, a1, std::span<const uint8_t>(data, size));
    }
    case 145: {
        // prg32_save_read(slot, buffer, capacity)
        const uint32_t capacity = a2;
        if (capacity && !guestBytes(a1, capacity))
            return SaveStore::ErrInvalid;
        std::vector<uint8_t> payload;
        const int result = saves_.read(applicationIdentity_, slot, capacity, payload);
        for (size_t offset = 0; result > 0 && offset < payload.size(); ++offset)
            cpu_.store8(a1 + uint32_t(offset), payload[offset], ok);
        return result;
    }
    case 146:
        // prg32_save_exists(slot)
        return saves_.exists(applicationIdentity_, slot);
    case 147:
        // prg32_save_size(slot)
        return saves_.size(applicationIdentity_, slot);
    case 148:
        // prg32_save_delete(slot)
        return saves_.remove(applicationIdentity_, slot);
    case 149: {
        // prg32_save_info(slot, prg32_save_info_t*): size, schema, sequence, timestamp as uint32_t.
        constexpr uint32_t InfoBytes = 16;
        if (!a1 || !guestBytes(a1, InfoBytes))
            return SaveStore::ErrInvalid;
        SaveStore::Info info;
        const int result = saves_.info(applicationIdentity_, slot, info);
        if (result == 0) {
            cpu_.store32(a1, info.size, ok);
            cpu_.store32(a1 + 4, info.schema, ok);
            cpu_.store32(a1 + 8, info.sequence, ok);
            cpu_.store32(a1 + 12, info.timestamp, ok);
        }
        return result;
    }
    case 150: {
        // prg32_save_caps(prg32_save_caps_t*): slot_count, max_size, app_quota, app_used, free_bytes.
        constexpr uint32_t CapsBytes = 20;
        const uint32_t capsAddress = a0;
        if (!capsAddress || !guestBytes(capsAddress, CapsBytes))
            return SaveStore::ErrInvalid;
        SaveStore::Caps caps;
        const int result = saves_.caps(applicationIdentity_, caps);
        if (result == 0) {
            cpu_.store32(capsAddress, caps.slotCount, ok);
            cpu_.store32(capsAddress + 4, caps.maxSize, ok);
            cpu_.store32(capsAddress + 8, caps.appQuota, ok);
            cpu_.store32(capsAddress + 12, caps.appUsed, ok);
            cpu_.store32(capsAddress + 16, caps.freeBytes, ok);
        }
        return result;
    }
    default:
        return SaveStore::ErrInvalid;
    }
}
void Runtime::writeAbiTable() {
    size_t o = abiOffset_;
    wr32(mem_, o, 0x49424150u);
    wr16(mem_, o + 4, 1);
    wr16(mem_, o + 6, AbiMinorVersion);
    wr16(mem_, o + 8, uint16_t(20 + AbiFunctionCount * 4));
    wr16(mem_, o + 10, uint16_t(AbiFunctionCount));
    wr32(mem_, o + 12, CurrentAbiHash);
    wr32(mem_, o + 16, ProvidedFeatures);
    for (uint32_t i = 0; i < AbiFunctionCount; i++)
        wr32(mem_, o + 20 + i * 4, HostBase + i * 4);
}
bool Runtime::init(std::string& e) {
    return loaded_ && cpu_.call(base_ + cart_.header().initOffset, guestPtr(abiOffset_), 20'000'000, e);
}
bool Runtime::frame(uint32_t in, std::string& e) {
    if (!loaded_)
        return false;
    if (debugPhase_ != DebugPhase::Idle) {
        uint64_t budget = 20'000'000;
        while (debugPhase_ != DebugPhase::Idle && budget--) {
            if (!debugStep(in, e))
                return false;
        }
        if (debugPhase_ != DebugPhase::Idle) {
            e = "instruction budget exhausted while resuming debugger";
            return false;
        }
        return true;
    }
    input_ = in;
    auto n = nowUs();
    if (lastAudioUs_)
        advanceAudio(double(n - lastAudioUs_) / 1000.0);
    lastAudioUs_ = n;
    if (!cpu_.call(base_ + cart_.header().updateOffset, guestPtr(abiOffset_), 10'000'000, e))
        return false;
    if (!cpu_.call(base_ + cart_.header().drawOffset, guestPtr(abiOffset_), 10'000'000, e))
        return false;
    if (performanceMode_ == PerformanceMode::Esp32C6Accurate) {
        if (cpu_.virtualCycles() > nextFrameCycles_)
            ++lateFrames_;
        cpu_.advanceVirtualClockTo(nextFrameCycles_);
        nextFrameCycles_ += VirtualClock::FramePeriodCycles;
    }
    return true;
}
bool Runtime::debugStep(uint32_t in, std::string& e) {
    if (!loaded_)
        return false;
    input_ = in;
    if (debugPhase_ == DebugPhase::Idle) {
        if (!cpu_.beginCall(base_ + cart_.header().updateOffset, guestPtr(abiOffset_), e))
            return false;
        debugPhase_ = DebugPhase::Update;
    }
    if (!cpu_.step(e))
        return false;
    if (cpu_.callActive())
        return true;
    if (debugPhase_ == DebugPhase::Update) {
        debugPhase_ = DebugPhase::Draw;
        return cpu_.beginCall(base_ + cart_.header().drawOffset, guestPtr(abiOffset_), e);
    }
    debugPhase_ = DebugPhase::Idle;
    if (performanceMode_ == PerformanceMode::Esp32C6Accurate) {
        if (cpu_.virtualCycles() > nextFrameCycles_)
            ++lateFrames_;
        cpu_.advanceVirtualClockTo(nextFrameCycles_);
        nextFrameCycles_ += VirtualClock::FramePeriodCycles;
    }
    return true;
}
std::vector<uint8_t> Runtime::debugMemory(uint32_t address, size_t length) const {
    std::vector<uint8_t> bytes;
    bytes.reserve(length);
    bool ok = false;
    for (size_t index = 0; index < length; ++index) {
        const uint64_t candidate = uint64_t(address) + index;
        if (candidate > UINT32_MAX)
            break;
        const uint8_t value = cpu_.load8(uint32_t(candidate), ok);
        if (!ok)
            break;
        bytes.push_back(value);
    }
    return bytes;
}
std::string Runtime::debugPhase() const {
    switch (debugPhase_) {
    case DebugPhase::Update:
        return "update";
    case DebugPhase::Draw:
        return "draw";
    default:
        return "idle";
    }
}
void Runtime::stop() {
    track_.reset();
    if (multiplayer_)
        multiplayer_->leave();
    if (audio_) {
        audio_->stopAll();
        audio_->shutdown();
    }
}
std::string Runtime::guestString(uint32_t p, size_t max) const {
    std::string s;
    bool ok;
    for (size_t i = 0; i < max; i++) {
        auto c = cpu_.load8(p + i, ok);
        if (!ok || !c)
            break;
        s.push_back(char(c));
    }
    return s;
}
bool Runtime::writeCString(uint32_t p, const std::string& s, size_t cap) {
    if (!cap)
        return false;
    bool ok = true;
    size_t n = std::min(cap - 1, s.size());
    for (size_t i = 0; i < n && ok; i++)
        cpu_.store8(p + i, uint8_t(s[i]), ok);
    if (ok)
        cpu_.store8(p + n, 0, ok);
    return ok;
}
uint64_t Runtime::nowUs() const {
    if (performanceMode_ == PerformanceMode::Esp32C6Accurate)
        return cpu_.virtualNanoseconds() / 1000;
    return uint64_t(
        std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - started_)
            .count());
}
void Runtime::pulseLED(int note, uint8_t velocity) {
    double hue = double((note * 37) % 360) / 360.0, x = hue * 6;
    int sector = int(x);
    double f = x - sector;
    uint8_t q = uint8_t(255 * (1 - f)), t = uint8_t(255 * f);
    switch (sector % 6) {
    case 0:
        led_ = {255, t, 0, double(velocity) / 255 * .42};
        break;
    case 1:
        led_ = {q, 255, 0, double(velocity) / 255 * .42};
        break;
    case 2:
        led_ = {0, 255, t, double(velocity) / 255 * .42};
        break;
    case 3:
        led_ = {0, q, 255, double(velocity) / 255 * .42};
        break;
    case 4:
        led_ = {t, 0, 255, double(velocity) / 255 * .42};
        break;
    default:
        led_ = {255, 0, q, double(velocity) / 255 * .42};
    }
    if (ledCallback_)
        ledCallback_(led_);
}
void Runtime::playSample(int id, uint8_t vol, uint16_t pitch, int8_t pan) {
    if (!cart_.audio() || id < 0 || size_t(id) >= cart_.audio()->samples.size())
        return;
    auto& s = cart_.audio()->samples[id];
    std::vector<float> pcm(s.bytes.size());
    for (size_t i = 0; i < s.bytes.size(); i++)
        pcm[i] = (float(s.bytes[i]) - 128.f) / 128.f;
    if (audio_)
        audio_->playPCM(0,
                        pcm,
                        22050.,
                        double(std::max<uint16_t>(1, pitch)) / 1024.,
                        vol,
                        pan,
                        s.loop ? s.loopStart : -1,
                        s.loop ? s.loopEnd : -1);
    pulseLED(69, vol);
}
void Runtime::noteOn(int ch, int inst, int note, uint8_t vol, int8_t pan) {
    if (cart_.audio() && inst >= 0 && size_t(inst) < cart_.audio()->instruments.size()) {
        auto& i = cart_.audio()->instruments[inst];
        if (!(i.sampleId & 0x8000) && i.sampleId < cart_.audio()->samples.size()) {
            auto& s = cart_.audio()->samples[i.sampleId];
            std::vector<float> pcm(s.bytes.size());
            for (size_t k = 0; k < s.bytes.size(); k++)
                pcm[k] = (float(s.bytes[k]) - 128.f) / 128.f;
            double pitch = std::pow(2.0, double(note - (s.baseNote ? s.baseNote : 69)) / 12.0);
            if (audio_)
                audio_->playPCM(
                    ch, pcm, 22050., pitch, vol, pan, s.loop ? s.loopStart : -1, s.loop ? s.loopEnd : -1);
            pulseLED(note, vol);
            return;
        }
        if (i.sampleId & 0x8000) {
            if (audio_)
                audio_->synthNoteOn(ch, note, vol, pan, decodeSynthId(i.sampleId));
            pulseLED(note, vol);
            return;
        }
    }
    if (audio_)
        audio_->noteOn(ch, note, vol, pan);
    pulseLED(note, vol);
}
void Runtime::playTrack(int id) {
    if (!cart_.audio() || id < 0 || size_t(id) >= cart_.audio()->tracks.size())
        return;
    track_ = TrackState{id, 0, 0};
    trackElapsedMs_ = 0;
    lastAudioUs_ = nowUs();
    processTrack();
}
void Runtime::advanceAudio(double ms) {
    if (!track_)
        return;
    trackElapsedMs_ += std::clamp(ms, 0.0, 1000.0);
    for (int steps = 0; track_ && steps < 1000; steps++) {
        double mpt = 60000.0 / (std::clamp(tempo_, 30, 300) * 4.0);
        if (trackElapsedMs_ < mpt)
            break;
        trackElapsedMs_ -= mpt;
        if (track_->ticks > 0)
            --track_->ticks;
        processTrack();
    }
}
void Runtime::processTrack() {
    if (!track_ || !cart_.audio()) {
        track_.reset();
        return;
    }
    // Match the firmware guard for malformed delta-0 JUMP loops.
    constexpr int MaximumEventsPerStep = 256;
    for (int n = 0; track_ && track_->ticks == 0 && n < MaximumEventsPerStep; n++) {
        auto& events = cart_.audio()->tracks[track_->id].events;
        if (track_->index < 0 || size_t(track_->index) >= events.size()) {
            track_.reset();
            break;
        }
        auto ev = events[track_->index++];
        track_->ticks = ev.deltaTicks;
        switch (ev.command) {
        case 1: {
            int ch = ev.arg0 & 7;
            int8_t pan = cart_.audio()->instruments.size() > size_t(ch)
                             ? cart_.audio()->instruments[ch].defaultPan
                             : 0;
            noteOn(ch, ch, ev.arg1, 255, pan);
            break;
        }
        case 2:
            if (audio_)
                audio_->noteOff(ev.arg0);
            break;
        case 3:
            channelVolumes_[ev.arg0 & 7] = ev.arg1;
            if (audio_)
                audio_->setChannelVolume(ev.arg0 & 7, ev.arg1);
            break;
        case 4:
            channelPans_[ev.arg0 & 7] = int8_t(ev.arg1);
            if (audio_)
                audio_->setChannelPan(ev.arg0 & 7, int8_t(ev.arg1));
            break;
        case 5:
            tempo_ = std::clamp(int(ev.arg0 ? ev.arg0 : 120), 30, 300);
            break;
        case 6:
            playSample(ev.arg0, ev.arg1, 1024, 0);
            break;
        case 7: {
            int t = (int(ev.arg1) << 8) | ev.arg0;
            if (t >= 0 && size_t(t) < events.size()) {
                track_->index = t;
                track_->ticks = ev.deltaTicks;
            } else
                track_.reset();
            break;
        }
        case 255:
            track_.reset();
            break;
        default:
            break;
        }
    }
}
void Runtime::drawRGBSprite(int x, int y, int w, int h, uint32_t p, std::optional<uint16_t> tr) {
    if (w <= 0 || h <= 0 || int64_t(w) * h >= 1000000)
        return;
    bool ok = true;
    std::vector<uint16_t> px(size_t(w) * h);
    for (size_t n = 0; n < px.size(); n++) {
        px[n] = cpu_.load16(p + uint32_t(n * 2), ok);
        if (!ok)
            return;
    }
    if (tr)
        fb_.drawRGB565(x, y, w, h, px, &*tr);
    else
        fb_.drawRGB565(x, y, w, h, px);
}
void Runtime::drawIndexedSprite(int x, int y, uint32_t p, uint32_t frame, bool bitplanes) {
    bool ok = true;
    uint32_t pix = cpu_.load32(p, ok), pal = cpu_.load32(p + 4, ok);
    uint16_t w = cpu_.load16(p + 8, ok), h = cpu_.load16(p + 10, ok), fc = cpu_.load16(p + 12, ok),
             pc = cpu_.load16(p + 14, ok);
    uint8_t bpp = cpu_.load8(p + 16, ok);
    int tr = int(int16_t(cpu_.load16(p + 18, ok)));
    if (!ok || !w || !h || !pc || pc > 256 || !(bpp == 1 || bpp == 2 || bpp == 4 || bpp == 8))
        return;
    fc = std::max<uint16_t>(1, fc);
    std::vector<uint16_t> pv(pc);
    for (unsigned i = 0; i < pc; i++)
        pv[i] = cpu_.load16(pal + i * 2, ok);
    uint32_t fi = frame % fc;
    if (bitplanes) {
        size_t planeBytes = (size_t(w) * h + 7) / 8, frameBytes = planeBytes * bpp;
        std::vector<std::vector<uint8_t>> planes(bpp, std::vector<uint8_t>(planeBytes));
        for (unsigned pn = 0; pn < bpp; pn++)
            for (size_t i = 0; i < planeBytes; i++)
                planes[pn][i] = cpu_.load8(pix + uint32_t(fi * frameBytes + pn * planeBytes + i), ok);
        fb_.drawBitplanes(x, y, w, h, planes, pv.data(), pc, tr < 0 ? -1 : tr);
    } else {
        size_t bytes = (size_t(w) * h * bpp + 7) / 8;
        std::vector<uint8_t> packed(bytes);
        for (size_t i = 0; i < bytes; i++)
            packed[i] = cpu_.load8(pix + uint32_t(fi * bytes + i), ok);
        fb_.drawIndexed(x, y, w, h, packed.data(), bpp, pv.data(), pc, tr < 0 ? -1 : tr);
    }
}
// The platform helpers below are ports of the firmware's components/prg32/prg32_platform.c.
Runtime::Actor Runtime::loadActor(uint32_t p) {
    bool ok = true;
    Actor actor;
    actor.x = si(cpu_.load32(p + ActorXOffset, ok));
    actor.y = si(cpu_.load32(p + ActorYOffset, ok));
    actor.vx = si(cpu_.load32(p + ActorVelocityXOffset, ok));
    actor.vy = si(cpu_.load32(p + ActorVelocityYOffset, ok));
    actor.w = cpu_.load16(p + ActorWidthOffset, ok);
    actor.h = cpu_.load16(p + ActorHeightOffset, ok);
    actor.state = cpu_.load16(p + ActorStatusOffset, ok);
    actor.layer = cpu_.load8(p + ActorLayerOffset, ok);
    return actor;
}
void Runtime::storeActor(uint32_t p, const Actor& actor) {
    bool ok = true;
    cpu_.store32(p + ActorXOffset, uint32_t(actor.x), ok);
    cpu_.store32(p + ActorYOffset, uint32_t(actor.y), ok);
    cpu_.store32(p + ActorVelocityXOffset, uint32_t(actor.vx), ok);
    cpu_.store32(p + ActorVelocityYOffset, uint32_t(actor.vy), ok);
    cpu_.store16(p + ActorWidthOffset, actor.w, ok);
    cpu_.store16(p + ActorHeightOffset, actor.h, ok);
    cpu_.store16(p + ActorStatusOffset, actor.state, ok);
    cpu_.store8(p + ActorLayerOffset, actor.layer, ok);
}
// OR of the flags of every tile the actor's box overlaps.
uint8_t Runtime::actorFlagsOverlapping(const Actor& actor) const {
    uint8_t flags = 0;
    int x0 = actor.x, y0 = actor.y;
    int x1 = actor.x + int(actor.w) - 1, y1 = actor.y + int(actor.h) - 1;
    for (int y = y0; y <= y1; y += 8) {
        for (int x = x0; x <= x1; x += 8)
            flags |= tileFlagsAt(actor.layer, x, y);
        flags |= tileFlagsAt(actor.layer, x1, y);
    }
    for (int x = x0; x <= x1; x += 8)
        flags |= tileFlagsAt(actor.layer, x, y1);
    flags |= tileFlagsAt(actor.layer, x1, y1);
    return flags;
}
// True when the actor's bottom edge has just crossed into a one-way platform tile from above.
bool Runtime::actorHitsPlatformFloor(const Actor& actor, int previousY) const {
    int oldBottom = previousY + int(actor.h) - 1;
    int newBottom = actor.y + int(actor.h) - 1;
    if (newBottom < oldBottom)
        return false;
    int x0 = actor.x, x1 = actor.x + int(actor.w) - 1;
    int tileY = (newBottom / 8) * 8;
    if (oldBottom >= tileY)
        return false;
    for (int x = x0; x <= x1; x += 8)
        if (tileFlagsAt(actor.layer, x, newBottom) & TileFlagPlatform)
            return true;
    return (tileFlagsAt(actor.layer, x1, newBottom) & TileFlagPlatform) != 0;
}
static uint16_t actorStateFromFlags(uint8_t flags) {
    uint16_t state = 0;
    if (flags & TileFlagHazard)
        state |= PlatformHazard;
    if (flags & TileFlagCollect)
        state |= PlatformCollect;
    return state;
}
uint16_t Runtime::actorMove(Actor& actor, int dx, int dy) {
    uint16_t state = actor.state & (PlatformHazard | PlatformCollect);
    int stepX = dx < 0 ? -1 : 1;
    int stepY = dy < 0 ? -1 : 1;
    for (int i = 0; i < (dx < 0 ? -dx : dx); ++i) {
        actor.x += stepX;
        uint8_t flags = actorFlagsOverlapping(actor);
        state |= actorStateFromFlags(flags);
        if (flags & TileFlagSolid) {
            actor.x -= stepX;
            actor.vx = 0;
            state |= stepX < 0 ? PlatformHitLeft : PlatformHitRight;
            break;
        }
    }
    for (int i = 0; i < (dy < 0 ? -dy : dy); ++i) {
        int previousY = actor.y;
        actor.y += stepY;
        uint8_t flags = actorFlagsOverlapping(actor);
        state |= actorStateFromFlags(flags);
        if ((flags & TileFlagSolid) || (stepY > 0 && actorHitsPlatformFloor(actor, previousY))) {
            actor.y -= stepY;
            actor.vy = 0;
            state |= stepY < 0 ? PlatformHitHead : PlatformOnGround;
            break;
        }
    }
    state |= actorStateFromFlags(actorFlagsOverlapping(actor));
    actor.state = state;
    return state;
}
uint16_t Runtime::actorStep(uint32_t p, uint32_t in, int move, int jump, int gravity, int maxFall) {
    if (!p)
        return 0;
    Actor actor = loadActor(p);
    actor.vx = 0;
    if (in & ButtonLeft)
        actor.vx -= move;
    if (in & ButtonRight)
        actor.vx += move;
    if ((in & (ButtonA | ButtonUp)) && (actor.state & PlatformOnGround))
        actor.vy = jump;
    if (maxFall < 0)
        maxFall = -maxFall;
    actor.vy += gravity;
    actor.vy = std::clamp(actor.vy, -maxFall, maxFall);
    actor.state = 0;
    uint16_t state = actorMove(actor, actor.vx, actor.vy);
    storeActor(p, actor);
    return state;
}
void Runtime::cameraFollow(uint32_t p, int deadzoneX, int deadzoneY) {
    if (!p)
        return;
    const Actor actor = loadActor(p);
    const int gameW = Framebuffer::Width, gameH = Framebuffer::Height;
    int cameraX = cameraX_, cameraY = cameraY_;
    int maxX = 64 * 8 - gameW, maxY = 32 * 8 - gameH;
    deadzoneX = std::clamp(deadzoneX, 0, gameW / 2);
    deadzoneY = std::clamp(deadzoneY, 0, gameH / 2);
    int actorLeft = actor.x - cameraX;
    int actorRight = actorLeft + int(actor.w);
    int actorTop = actor.y - cameraY;
    int actorBottom = actorTop + int(actor.h);
    if (actorLeft < deadzoneX)
        cameraX = actor.x - deadzoneX;
    else if (actorRight > gameW - deadzoneX)
        cameraX = actor.x + int(actor.w) - (gameW - deadzoneX);
    if (actorTop < deadzoneY)
        cameraY = actor.y - deadzoneY;
    else if (actorBottom > gameH - deadzoneY)
        cameraY = actor.y + int(actor.h) - (gameH - deadzoneY);
    cameraX_ = std::clamp(cameraX, 0, maxX);
    cameraY_ = std::clamp(cameraY, 0, maxY);
}
int Runtime::scoreGet(const std::string& g, int idx, uint32_t out) {
    std::vector<Score> s;
    for (auto& x : scores_)
        if (x.game == g)
            s.push_back(x);
    std::sort(s.begin(), s.end(), [](auto& a, auto& b) { return a.score > b.score; });
    if (idx < 0 || size_t(idx) >= s.size())
        return -1;
    bool ok = true;
    writeCString(out, s[idx].game, 24);
    writeCString(out + 24, s[idx].player, 24);
    cpu_.store32(out + 48, s[idx].score, ok);
    return ok ? 0 : -1;
}
uint32_t Runtime::performanceCall(uint32_t i, uint32_t p, uint32_t arg) {
    bool ok = true;
    auto u16 = [&](uint32_t o) { return cpu_.load16(p + o, ok); };
    auto u32 = [&](uint32_t o) { return cpu_.load32(p + o, ok); };
    auto put = [&](uint32_t o, uint32_t v) { cpu_.store32(p + o, v, ok); };
    if (i == 125) {
        if (!p || u16(0) != 1 || u16(2) < 12 || perf_.state == 1)
            return uint32_t(-1);
        uint32_t version = u32(4), name = u32(8);
        if (!ok || !name)
            return uint32_t(-1);
        uint32_t seq = perf_.sequence + 1;
        perf_ = {};
        perf_.sequence = seq;
        perf_.state = 1;
        perf_.suiteVersion = version;
        perf_.name = guestString(name, 31);
        perf_.started = nowUs();
        activePerfCase_ = -1;
        return 0;
    }
    if (i == 126) {
        if (perf_.state != 1 || activePerfCase_ >= 0 || perf_.cases.size() >= 12 || !p || !arg ||
            arg > 100000 || u16(0) != 1 || u16(2) < 20)
            return uint32_t(-1);
        PerfCase c;
        c.index = u32(4);
        c.mode = u32(8);
        auto name = u32(12), goal = u32(16);
        if (!ok || !name)
            return uint32_t(-1);
        c.name = guestString(name, 31);
        c.goal = goal ? guestString(goal, 63) : "";
        c.samples.reserve(arg);
        perf_.cases.push_back(std::move(c));
        activePerfCase_ = int(perf_.cases.size() - 1);
        return 0;
    }
    if (i == 127) {
        if (activePerfCase_ < 0 || !p || u16(0) != 1 || u16(2) < 28)
            return uint32_t(-1);
        auto& c = perf_.cases[size_t(activePerfCase_)];
        if (c.samples.size() >= c.samples.capacity())
            return uint32_t(-2);
        uint32_t update = u32(8), draw = u32(12), present = u32(16), total = u32(20);
        if (!ok)
            return uint32_t(-1);
        if (!total)
            total = update + draw + present;
        c.samples.push_back(total);
        c.updateTotal += update;
        c.drawTotal += draw;
        c.presentTotal += present;
        c.frameTotal += total;
        if (total > 33333)
            ++c.missed;
        return 0;
    }
    if (i == 128) {
        if (activePerfCase_ < 0)
            return uint32_t(-1);
        auto& c = perf_.cases[size_t(activePerfCase_)];
        if (c.samples.empty()) {
            activePerfCase_ = -1;
            perf_.cases.pop_back();
            return uint32_t(-2);
        }
        auto sorted = c.samples;
        std::sort(sorted.begin(), sorted.end());
        auto pct = [&](size_t n) {
            return sorted[std::min(sorted.size() - 1, (sorted.size() * n + 99) / 100 - 1)];
        };
        c.frames = uint32_t(sorted.size());
        c.first = 0;
        for (size_t j = 0; j < size_t(activePerfCase_); ++j)
            c.first += perf_.cases[j].frames;
        c.min = sorted.front();
        c.max = sorted.back();
        c.mean = uint32_t(c.frameTotal / c.frames);
        c.p50 = pct(50);
        c.p95 = pct(95);
        c.p99 = pct(99);
        c.update = uint32_t(c.updateTotal / c.frames);
        c.draw = uint32_t(c.drawTotal / c.frames);
        c.present = uint32_t(c.presentTotal / c.frames);
        c.samples.clear();
        activePerfCase_ = -1;
        return 0;
    }
    if (i == 129) {
        if (perf_.state != 1 || activePerfCase_ >= 0)
            return uint32_t(-1);
        perf_.state = 2;
        perf_.ended = nowUs();
        return 0;
    }
    if (i == 130) {
        if (perf_.state != 1)
            return uint32_t(-1);
        perf_.state = 3;
        perf_.ended = nowUs();
        activePerfCase_ = -1;
        return 0;
    }
    if (i == 131) {
        if (!p || u16(0) != 1 || u16(2) < 40)
            return uint32_t(-1);
        put(4, perf_.state);
        put(8, uint32_t(perf_.cases.size()));
        put(12, activePerfCase_ < 0 ? uint32_t(-1) : uint32_t(activePerfCase_));
        for (uint32_t o = 16; o < 40; o += 4)
            put(o, 0);
        return ok ? 0 : uint32_t(-1);
    }
    if (i == 132) {
        if (perf_.state != 2 || !p)
            return uint32_t(-1); // summary is a fixed public ABI struct
        auto str = [&](uint32_t off, const std::string& s, size_t cap) {
            for (size_t j = 0; j < cap; ++j)
                cpu_.store8(p + off + uint32_t(j), j < s.size() ? uint8_t(s[j]) : 0, ok);
        };
        str(0, "prg32-qt-" + std::to_string(perf_.sequence), 72);
        str(72, "qt-host", 40);
        str(112, "qt", 24);
        str(136, "qt-quick", 24);
        str(216, perf_.name, 40);
        str(256, "release", 12);
        str(268, "network", 20);
        uint32_t frames = 0, min = UINT32_MAX, max = 0, missed = 0, screenCount = 0;
        uint64_t total = 0, update = 0, draw = 0, present = 0;
        for (const auto& c : perf_.cases) {
            frames += c.frames;
            total += c.frameTotal;
            update += c.updateTotal;
            draw += c.drawTotal;
            present += c.presentTotal;
            min = std::min(min, c.min);
            max = std::max(max, c.max);
            missed += c.missed;
            screenCount = std::max(screenCount, c.index + 1);
        }
        cpu_.store32(p + 296, uint32_t(perf_.started), ok);
        cpu_.store32(p + 300, uint32_t(perf_.started >> 32), ok);
        put(304, uint32_t(perf_.ended - perf_.started));
        put(308, frames);
        put(320, screenCount);
        put(324, total ? uint32_t(100000000ull * frames / total) : 0);
        put(328, min == UINT32_MAX ? 0 : min);
        put(332, frames ? uint32_t(total / frames) : 0);
        put(348, max);
        put(352, missed);
        put(356, frames ? uint32_t(update / frames) : 0);
        put(360, frames ? uint32_t(draw / frames) : 0);
        put(364, frames ? uint32_t(present / frames) : 0);
        return ok ? 0 : uint32_t(-1);
    }
    return uint32_t(-1);
}
void Runtime::hostCall(uint32_t i) {
    if (hostBefore_)
        hostBefore_(i);
    hostCallCore(i);
    if (hostAfter_)
        hostAfter_(i);
}
void Runtime::hostCallCore(uint32_t i) {
    // PRG32 ABI arguments follow the RISC-V integer calling convention: a0-a7 are x10-x17 and the
    // scalar result is returned in a0. Every numeric case below is a stable public table index.
    auto a = [&](int n) { return cpu_.reg(10 + n); };
    uint32_t timingArguments[8];
    for (int argument = 0; argument < 8; ++argument)
        timingArguments[argument] = a(argument);
    auto ret = [&](uint32_t v) { cpu_.setReg(10, v); };
    bool ok = true;
    auto i8 = [&](uint32_t v) { return int8_t(uint8_t(v)); };
    switch (i) {
    case 0:
        // ABI #0 time_ms(): monotonic milliseconds since this runtime was loaded.
        ret(uint32_t(nowUs() / 1000));
        break;
    case 1:
    case 4:
        // ABI #1 input_read() and #4 controller_read(): the merged controller mask.
        ret(input_);
        break;
    case 3:
        // ABI #3 input_read_menu(): like prg32_input.c, only the PRG32_INPUT_BUTTONS_MASK bits.
        ret(input_ & InputButtonsMask);
        break;
    case 2:
        // ABI #2 input_read_player(player): player 2 reads nothing, as in prg32_input.c; remote players use
        // the multiplayer API. Every other value reads the local buttons, C, D, L and R included.
        ret(a(0) == 2 ? 0 : input_ & InputButtonsMask);
        break;
    case 5: {
        // ABI #5 tone(frequency_hz, duration_ms, amplitude_10bit).
        uint8_t v = uint8_t(std::min<uint32_t>(255, a(2) * 255 / 1023));
        if (audio_)
            audio_->tone(a(0), int(a(1)), v);
        pulseLED(a(0) % 128, v);
        break;
    }
    case 6:
        noteOn(a(0), a(1), a(2), uint8_t(a(3)), 0);
        break;
    case 7: {
        for (uint32_t n = 0; n < a(1); n++) {
            auto hz = cpu_.load16(a(0) + n * 4, ok), ms = cpu_.load16(a(0) + n * 4 + 2, ok);
            if (audio_)
                audio_->tone(hz, ms, 180);
        }
        break;
    }
    case 8: {
        std::vector<float> p(a(1));
        for (uint32_t n = 0; n < a(1); n++)
            p[n] = (float(cpu_.load8(a(0) + n, ok)) - 128) / 128;
        if (audio_)
            audio_->playPCM(0, p, a(2), 1, 255, 0, -1, -1);
        pulseLED();
        break;
    }
    case 9:
        if (audio_)
            audio_->configure(2);
        ret(1);
        break;
    case 10:
        if (audio_)
            audio_->shutdown();
        break;
    case 11:
        ret(2);
        break;
    case 12:
        playSample(a(0), uint8_t(a(1)), uint16_t(a(2)), 0);
        ret(cart_.audio() && a(0) < cart_.audio()->samples.size() ? 0 : uint32_t(-1));
        break;
    case 13:
        playSample(a(0), uint8_t(a(1)), uint16_t(a(2)), i8(a(3)));
        ret(cart_.audio() && a(0) < cart_.audio()->samples.size() ? 0 : uint32_t(-1));
        break;
    case 14:
        if (audio_)
            audio_->stop(si(a(0)));
        break;
    case 15:
        if (audio_)
            audio_->stopAll();
        break;
    case 16:
        noteOn(a(0), a(1), a(2), uint8_t(a(3)), channelPans_[a(0) & 7]);
        break;
    case 17:
        noteOn(a(0), a(1), a(2), uint8_t(a(3)), i8(a(4)));
        break;
    case 18:
        if (audio_)
            audio_->noteOff(a(0));
        break;
    case 19:
        if (a(4) > 0)
            noteOn(a(0), a(1), cpu_.load8(a(3), ok), uint8_t(a(2)), 0);
        break;
    case 20:
        playTrack(a(0));
        break;
    case 21:
        track_.reset();
        break;
    case 22:
        tempo_ = std::clamp(si(a(0)), 30, 300);
        break;
    case 23:
        masterVolume_ = uint8_t(a(0));
        if (audio_)
            audio_->setMasterVolume(masterVolume_);
        break;
    case 24:
        channelVolumes_[a(0) & 7] = uint8_t(a(1));
        if (audio_)
            audio_->setChannelVolume(a(0) & 7, uint8_t(a(1)));
        break;
    case 25:
        channelPans_[a(0) & 7] = i8(a(1));
        if (audio_)
            audio_->setChannelPan(a(0) & 7, i8(a(1)));
        break;
    case 26:
    case 31:
        ret(uint32_t(-1));
        break;
    case 27:
    case 28:
    case 29:
    case 30:
        ret(0);
        break;
    case 32:
        // ABI #32 multiplayer_init(): initialize the shared Store WebSocket transport.
        if (multiplayer_)
            multiplayer_->initialize();
        break;
    case 33:
        // ABI #33 multiplayer_available(): the transport is compiled into every Qt target.
        ret(multiplayer_ && multiplayer_->available() ? 1 : 0);
        break;
    case 34:
        // ABI #34 multiplayer_join(signature, flags): signatures use [A-Za-z0-9_.:-]{1,47}.
        ret(multiplayer_ ? uint32_t(multiplayer_->join(guestString(a(0), 48), a(1))) : uint32_t(-1));
        break;
    case 35:
        ret(multiplayer_ ? uint32_t(multiplayer_->leave()) : uint32_t(-1));
        break;
    case 36:
        if (multiplayer_)
            multiplayer_->tick(uint32_t(nowUs() / 1000));
        break;
    case 37:
        ret(multiplayer_ ? uint32_t(multiplayer_->setLocalState(
                               int16_t(a(0)), int16_t(a(1)), uint16_t(a(2)), uint16_t(a(3))))
                         : uint32_t(-1));
        break;
    case 38:
        ret(multiplayer_ ? uint32_t(multiplayer_->setInput(a(0))) : uint32_t(-1));
        break;
    case 39:
        ret(multiplayer_ ? uint32_t(multiplayer_->peerCount(uint32_t(nowUs() / 1000))) : 0);
        break;
    case 40: {
        // ABI #40 multiplayer_get_peer(index, out): write the public 24-byte player snapshot field by field.
        MultiplayerPeer peer;
        if (!multiplayer_ || multiplayer_->peer(si(a(0)), uint32_t(nowUs() / 1000), peer) != 0) {
            ret(uint32_t(-1));
            break;
        }
        cpu_.store32(a(1), peer.playerId, ok);
        cpu_.store16(a(1) + 4, uint16_t(peer.x), ok);
        cpu_.store16(a(1) + 6, uint16_t(peer.y), ok);
        cpu_.store16(a(1) + 8, peer.sprite, ok);
        cpu_.store16(a(1) + 10, peer.flags, ok);
        cpu_.store32(a(1) + 12, peer.input, ok);
        cpu_.store32(a(1) + 16, peer.frame, ok);
        cpu_.store32(a(1) + 20, peer.lastSeenMs, ok);
        ret(ok ? 0 : uint32_t(-1));
        break;
    }
    case 41:
        ret(1);
        break;
    case 42:
        ret(uint32_t(-1));
        break;
    case 43:
    case 45:
    case 46:
        ret(0);
        break;
    case 44:
        ret(0);
        break;
    case 47:
        // ABI #47 log_clear().
        log_.clear();
        break;
    case 48:
        log_.push_back(char(a(0) & 255));
        break;
    case 49:
        log_ += guestString(a(0));
        break;
    case 50: {
        char b[16];
        std::snprintf(b, sizeof b, "%08X", a(0));
        log_ += b;
        break;
    }
    case 51:
        // ABI #51 screen_clear(color565).
        fb_.clear(uint16_t(a(0)));
        break;
    case 52:
        if (present_)
            present_();
        break;
    case 53:
        fullscreen_ = a(0) != 0;
        break;
    case 54:
        ret(fullscreen_ ? 1 : 0);
        break;
    case 55:
        // ABI #55 draw_pixel(x, y, color565).
        fb_.pixel(si(a(0)), si(a(1)), uint16_t(a(2)));
        break;
    case 56:
        // ABI #56 draw_rect(x, y, width, height, color565).
        fb_.rect(si(a(0)), si(a(1)), si(a(2)), si(a(3)), uint16_t(a(4)));
        break;
    case 57:
        // ABI #57 draw_text(x, y, utf8, foreground565, background565).
        fb_.text8(si(a(0)), si(a(1)), guestString(a(2)), uint16_t(a(3)), uint16_t(a(4)));
        break;
    case 58: {
        auto row = fb_.snapshotRow(si(a(0)));
        size_t n = std::min<size_t>(row.size(), a(2));
        for (size_t j = 0; j < n; j++)
            cpu_.store16(a(1) + uint32_t(j * 2), row[j], ok);
        ret(uint32_t(n));
        break;
    }
    case 59:
    case 62:
    case 63:
    case 64:
    case 65:
    case 66:
    case 67:
    case 68:
        break;
    case 60:
        ret(0);
        break;
    case 61:
        writeCString(guestPtr(scratchOffset_), "NONE", 16);
        ret(guestPtr(scratchOffset_));
        break;
    case 69:
    case 71:
        fb_.clear(uint16_t(a(2)));
        fb_.text8(8, 72, guestString(a(0)), uint16_t(a(3)), uint16_t(a(2)));
        fb_.text8(8, 88, guestString(a(1)), uint16_t(a(4)), uint16_t(a(2)));
        break;
    case 70:
    case 72:
        fb_.clear(uint16_t(a(3)));
        fb_.text8(8, 72, guestString(a(0)), uint16_t(a(4)), uint16_t(a(3)));
        if (present_)
            present_();
        break;
    case 73:
        fb_.clear(0);
        fb_.text8(80, 96, "PRG32", 0xffff, 0);
        if (present_)
            present_();
        break;
    case 74:
        if (a(0))
            fb_.text8(
                si(a(1)), si(a(2)), "IN:" + std::to_string(a(3)) + " F:" + std::to_string(a(4)), 0xffff, 0);
        break;
    case 75:
        break;
    case 76:
    case 78:
        break;
    case 77:
    case 79:
        ret(0);
        break;
    case 80:
        // ABI #80 tile_clear(color565): like the firmware, reset the map to tile 0, make tile 0 a solid
        // block of `color`, and mark every cell dirty. The framebuffer is untouched until tile_present.
        tileScreen_.fill(0);
        tileDirty_.fill(1);
        tiles_[0] = TileDef{{}, uint16_t(a(0)), uint16_t(a(0))};
        break;
    case 81: {
        // ABI #81 tile_define(id, bitmap8x8, fg, bg); ids are 8-bit like the firmware's uint8_t.
        const uint8_t id = uint8_t(a(0));
        TileDef t{};
        if (a(1))
            for (int y = 0; y < 8; y++)
                t.bits[y] = cpu_.load8(a(1) + y, ok);
        t.fg = uint16_t(a(2));
        t.bg = uint16_t(a(3));
        tiles_[id] = t;
        for (size_t n = 0; n < tileScreen_.size(); n++)
            if (tileScreen_[n] == id)
                tileDirty_[n] = 1;
        break;
    }
    case 82: {
        // ABI #82 tile_put(tx, ty, id) with uint8_t arguments.
        const uint8_t x = uint8_t(a(0)), y = uint8_t(a(1)), id = uint8_t(a(2));
        if (x < 40 && y < 25 && tileScreen_[y * 40 + x] != id) {
            tileScreen_[y * 40 + x] = id;
            tileDirty_[y * 40 + x] = 1;
        }
        break;
    }
    case 83:
        // ABI #83 tile_present(): repaint only the dirty cells, then publish the frame.
        for (int y = 0; y < 25; y++)
            for (int x = 0; x < 40; x++)
                if (tileDirty_[y * 40 + x]) {
                    tileDirty_[y * 40 + x] = 0;
                    drawTile(x * 8, y * 8, tileScreen_[y * 40 + x]);
                }
        if (present_)
            present_();
        break;
    case 84: {
        // ABI #84 playfield_clear(layer, id) also resets the layer's scroll and parallax.
        const uint8_t l = uint8_t(a(0));
        if (l < 2) {
            playfieldReady_ = true;
            playfield_[l].fill(uint8_t(a(1)));
            scrollX_[l] = scrollY_[l] = 0;
            parallaxX_[l] = parallaxY_[l] = 256;
        }
        break;
    }
    case 85: {
        const uint8_t l = uint8_t(a(0)), x = uint8_t(a(1)), y = uint8_t(a(2));
        if (l < 2 && x < 64 && y < 32) {
            playfieldReady_ = true;
            playfield_[l][y * 64 + x] = uint8_t(a(3));
        }
        break;
    }
    case 86: {
        const uint8_t l = uint8_t(a(0)), x = uint8_t(a(1)), y = uint8_t(a(2));
        ret(l < 2 && x < 64 && y < 32 ? playfield_[l][y * 64 + x] : 0);
        break;
    }
    case 87: {
        const uint8_t l = uint8_t(a(0));
        if (l < 2) {
            scrollX_[l] = si(a(1));
            scrollY_[l] = si(a(2));
        }
        break;
    }
    case 88: {
        const uint8_t l = uint8_t(a(0));
        if (l < 2) {
            scrollX_[l] += si(a(1));
            scrollY_[l] += si(a(2));
        }
        break;
    }
    case 89: {
        const uint8_t l = uint8_t(a(0));
        if (l < 2) {
            parallaxX_[l] = si(a(1));
            parallaxY_[l] = si(a(2));
        }
        break;
    }
    case 90:
        cameraX_ = si(a(0));
        cameraY_ = si(a(1));
        break;
    case 91:
        ret(uint32_t(cameraX_));
        break;
    case 92:
        ret(uint32_t(cameraY_));
        break;
    case 93:
        // ABI #93 playfield_draw(layer, transparent_zero).
        drawPlayfield(uint8_t(a(0)), a(1) != 0);
        break;
    case 94:
        drawPlayfield(0);
        drawPlayfield(1, true);
        break;
    case 95:
        drawPlayfield(0);
        drawPlayfield(1, true);
        if (present_)
            present_();
        break;
    case 96:
        tileFlags_[uint8_t(a(0))] = uint8_t(a(1));
        break;
    case 97:
        ret(tileFlags_[uint8_t(a(0))]);
        break;
    case 98:
        ret(tileAt(uint8_t(a(0)), si(a(1)), si(a(2))));
        break;
    case 99:
        ret((tileFlagsAt(uint8_t(a(0)), si(a(1)), si(a(2))) & TileFlagSolid) ? 1 : 0);
        break;
    case 100: {
        // ABI #100 actor_init(actor, layer, x, y, width, height); offsets use the Actor* constants above.
        uint32_t p = a(0);
        if (!p)
            break;
        Actor actor;
        actor.x = si(a(2));
        actor.y = si(a(3));
        actor.w = uint16_t(si(a(4)) > 0 ? si(a(4)) : 1);
        actor.h = uint16_t(si(a(5)) > 0 ? si(a(5)) : 1);
        actor.layer = uint8_t(a(1));
        storeActor(p, actor);
        cpu_.store8(p + ActorReservedOffset, 0, ok);
        break;
    }
    case 101: {
        uint32_t p = a(0);
        if (!p) {
            ret(0);
            break;
        }
        Actor actor = loadActor(p);
        uint16_t state = actorMove(actor, si(a(1)), si(a(2)));
        storeActor(p, actor);
        ret(state);
        break;
    }
    case 102:
        ret(actorStep(a(0), a(1), si(a(2)), si(a(3)), si(a(4)), si(a(5))));
        break;
    case 103:
        cameraFollow(a(0), si(a(1)), si(a(2)));
        break;
    case 104: {
        int ax = si(a(0)), ay = si(a(1)), aw = si(a(2)), ah = si(a(3)), bx = si(a(4)), by = si(a(5)),
            bw = si(a(6)), bh = si(a(7));
        ret(aw > 0 && ah > 0 && bw > 0 && bh > 0 && ax < bx + bw && ax + aw > bx && ay < by + bh &&
            ay + ah > by);
        break;
    }
    case 105: {
        // ABI #105 sprite_draw_8x8(x, y, bits, fg, bg); a NULL bitmap draws nothing.
        if (!a(2))
            break;
        std::array<uint8_t, 8> b{};
        for (int n = 0; n < 8; n++)
            b[n] = cpu_.load8(a(2) + n, ok);
        uint16_t bg = uint16_t(a(4));
        fb_.draw1BPP(si(a(0)), si(a(1)), 8, 8, b, uint16_t(a(3)), &bg);
        break;
    }
    case 106:
        drawRGBSprite(si(a(0)), si(a(1)), 16, 16, a(2), {});
        break;
    case 107:
        ret(!a(1) || !a(2) ? 0 : (a(0) / a(2)) % a(1));
        break;
    case 108:
        drawRGBSprite(si(a(0)),
                      si(a(1)),
                      si(a(2)),
                      si(a(3)),
                      a(4) + a(5) * uint32_t(std::max(0, si(a(2)) * si(a(3)) * 2)),
                      uint16_t(a(6)));
        break;
    case 109: {
        uint32_t p = a(0);
        cpu_.store32(p, a(1), ok);
        cpu_.store16(p + 4, uint16_t(a(2)), ok);
        cpu_.store16(p + 6, uint16_t(a(3)), ok);
        cpu_.store16(p + 8, uint16_t(a(4)), ok);
        cpu_.store16(p + 10, uint16_t(a(5)), ok);
        cpu_.store32(p + 12, 0, ok);
        cpu_.store32(p + 16, 0, ok);
        cpu_.store16(p + 20, uint16_t(a(6)), ok);
        break;
    }
    case 110: {
        uint32_t p = a(0), ms = cpu_.load16(p + 10, ok), count = cpu_.load16(p + 8, ok);
        if (ms && count) {
            cpu_.store32(p + 12, (a(1) / ms) % count, ok);
            cpu_.store32(p + 16, a(1), ok);
        }
        break;
    }
    case 111: {
        uint32_t p = a(0), frames = cpu_.load32(p, ok), fr = cpu_.load32(p + 12, ok);
        int w = cpu_.load16(p + 4, ok), h = cpu_.load16(p + 6, ok);
        uint16_t tr = cpu_.load16(p + 20, ok);
        drawRGBSprite(si(a(1)), si(a(2)), w, h, frames + fr * uint32_t(w * h * 2), tr);
        break;
    }
    case 112:
        scores_.push_back({guestString(a(0)), guestString(a(1)), a(2)});
        ret(0);
        break;
    case 113:
        drawRGBSprite(si(a(0)), si(a(1)), 24, 24, a(2), {});
        break;
    case 114:
        writeCString(a(0), currentPlayer_, a(1));
        ret(0);
        break;
    case 115:
        currentPlayer_ = guestString(a(0));
        ret(0);
        break;
    case 116:
        ret(0);
        break;
    case 117:
        scores_.push_back({guestString(a(0)), currentPlayer_, a(1)});
        ret(0);
        break;
    case 118:
        ret(uint32_t(-1));
        break;
    case 119: {
        auto g = guestString(a(0));
        ret(uint32_t(std::count_if(scores_.begin(), scores_.end(), [&](auto& s) { return s.game == g; })));
        break;
    }
    case 120:
        ret(uint32_t(scoreGet(guestString(a(0)), si(a(1)), a(2))));
        break;
    case 121:
        ret(0);
        break;
    case 122:
        drawIndexedSprite(si(a(0)), si(a(1)), a(2), a(3), false);
        break;
    case 123:
        drawIndexedSprite(si(a(0)), si(a(1)), a(2), a(3), true);
        break;
    case 124: {
        // ABI #124 performance_time_us(): return a 64-bit monotonic timestamp in a0:a1.
        auto n = nowUs();
        ret(uint32_t(n));
        cpu_.setReg(11, uint32_t(n >> 32));
        break;
    }
    case 125:
        // ABI #125-#132: version-1 performance-suite lifecycle and result broker.
    case 126:
    case 127:
    case 128:
    case 129:
    case 130:
    case 131:
    case 132:
        ret(performanceCall(i, a(0), a(1)));
        break;
    case 133:
        // ABI #133 palette_set(index, color565).
        fb_.setPalette(a(0), uint16_t(a(1)));
        break;
    case 134:
        ret(fb_.palette(a(0)));
        break;
    case 135:
        fb_.pixelIndexed(si(a(0)), si(a(1)), uint8_t(a(2)));
        break;
    case 136:
        fb_.rectIndexed(si(a(0)), si(a(1)), si(a(2)), si(a(3)), uint8_t(a(4)));
        break;
    case 137:
        fb_.clearIndexed(uint8_t(a(0)));
        break;
    case 138: {
        // ABI #138 random_range_inclusive(lower, upper), using the runtime's xorshift32 state.
        uint32_t lo = a(0), hi = a(1);
        if (hi <= lo) {
            ret(lo);
            break;
        }
        rng_ ^= rng_ << 13;
        rng_ ^= rng_ >> 17;
        rng_ ^= rng_ << 5;
        ret(lo + rng_ % ((hi - lo) + 1));
        break;
    }
    case 139:
        // ABI #139 multiplayer_local_player_id(): the server-confirmed ID, or 0 before welcome.
        ret(multiplayer_ ? multiplayer_->localPlayerId() : 0);
        break;
    case 140: {
        // ABI #140 input_axis_x(): the stick, or LEFT/RIGHT as -127/127 while it rests (prg32_input.c).
        const int32_t x = analogAvailable_ ? stickAxis(analogTiltX_) : 0;
        ret(uint32_t(x ? x : digitalAxis(input_, ButtonLeft, ButtonRight)));
        break;
    }
    case 141: {
        // ABI #141 input_axis_y(): UP is -127 and DOWN is 127, matching the firmware's screen-down axis.
        const int32_t y = analogAvailable_ ? stickAxis(analogTiltY_) : 0;
        ret(uint32_t(y ? y : digitalAxis(input_, ButtonUp, ButtonDown)));
        break;
    }
    case 142: {
        // ABI #142 input_axes_raw(int* x, int* y): 12-bit readings and 0, or mid-scale 2048 and -1 without
        // a stick.
        const uint32_t rawX = analogAvailable_ ? rawFromTilt(analogTiltX_) : AnalogRawCenter;
        const uint32_t rawY = analogAvailable_ ? rawFromTilt(analogTiltY_) : AnalogRawCenter;
        if (a(0))
            cpu_.store32(a(0), rawX, ok);
        if (a(1))
            cpu_.store32(a(1), rawY, ok);
        ret(analogAvailable_ ? 0 : uint32_t(-1));
        break;
    }
    case 143:
        // ABI #143 input_has_analog(): 1 while the host reports a controller stick.
        ret(analogAvailable_ ? 1 : 0);
        break;
    case 144:
    case 145:
    case 146:
    case 147:
    case 148:
    case 149:
    case 150:
        // ABI #144-#150 (ABI 1.9): save_write, save_read, save_exists, save_size, save_delete, save_info,
        // save_caps.
        ret(uint32_t(saveCall(i, a(0), a(1), a(2), a(3))));
        break;
    case 179: {
        // ABI #179 read_key() (ABI 1.16): the oldest typed key, or 0.
        uint16_t key = 0;
        if (!keys_.empty()) {
            key = keys_.front();
            keys_.pop_front();
        }
        ret(key);
        break;
    }
    case 180:
        // ABI #180 read_mouse(prg32_mouse_t*) (ABI 1.16).
        ret(readMouse(a(0)));
        break;
    default:
        // ABI #151-#178 (audio buses, scheduling, voices, MOD, mix, handles) return here first; with
        // PRG32QT_FIRMWARE_AUDIO, FirmwareAudio's after-hook replaces the result with the engine's.
        ret(uint32_t(-1));
        break;
    }
    // All synthetic ABI #0-#180 operations consume deterministic local ESP32-C6 profile time.
    cpu_.chargeAbi(i, timingArguments);
}
} // namespace prg32
