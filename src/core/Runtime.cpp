// PRG32 ABI dispatch and portable runtime services for the architecture's guest/host boundary.
#include "Runtime.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <utility>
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
// ABI 1.9 save calls (prg32_abi.json indices 144-150).
constexpr uint32_t SaveCallWrite = 144;
constexpr uint32_t SaveCallRead = 145;
constexpr uint32_t SaveCallExists = 146;
constexpr uint32_t SaveCallSize = 147;
constexpr uint32_t SaveCallDelete = 148;
constexpr uint32_t SaveCallInfo = 149;
constexpr uint32_t SaveCallCaps = 150;
// ABI #164 audio_mod_position() when no module plays.
constexpr uint32_t NoModulePlaying = 0xffffffffu;
// Where the strings that ABI #61, #28 and #29 return stay in the scratch page, each with its own room.
constexpr uint32_t ScratchBandModeOffset = 0, ScratchAddressOffset = 64, ScratchNetworkNameOffset = 128;
constexpr uint32_t ScratchTextBytes = 64;
// sizeof(prg32_mouse_t): int16_t dx, int16_t dy, int8_t wheel, uint8_t buttons (ABI #180).
constexpr uint32_t MouseRecordBytes = 6;
constexpr uint32_t MouseYOffset = 2, MouseWheelOffset = 4, MouseButtonsOffset = 5;
// PRG32_INPUT_MOUSE_LIMIT in the firmware's prg32_input_common.h: counts kept for the next reads.
constexpr int64_t MouseMovementLimit = 1000000;
// Largest movement one prg32_mouse_t carries: int16_t for dx and dy, int8_t for the wheel, symmetric.
constexpr int32_t MouseReadLimit = 32767, MouseWheelReadLimit = 127;
// prg32_cart_info_t (ABI #42), 68 bytes: char slot_name[8], char name[32], five uint32_t, uint16_t flags,
// then the bytes slot, loaded, stored and audio, and two bytes of padding.
constexpr uint32_t CartInfoBytes = 68, CartInfoSlotNameBytes = 8, CartInfoNameBytes = 32;
constexpr uint32_t CartInfoNameOffset = 8, CartInfoLoadAddressOffset = 40, CartInfoCodeSizeOffset = 44,
                   CartInfoMemSizeOffset = 48, CartInfoAudioSizeOffset = 52, CartInfoGenerationOffset = 56,
                   CartInfoFlagsOffset = 60, CartInfoSlotOffset = 62, CartInfoLoadedOffset = 63,
                   CartInfoStoredOffset = 64, CartInfoAudioOffset = 65;
/** mouse_sum() of prg32_input_common.c: add movement without passing the kept limit. */
int32_t mouseSum(int32_t total, int32_t delta) {
    return int32_t(std::clamp(int64_t(total) + delta, -MouseMovementLimit, MouseMovementLimit));
}
/** mouse_part() of prg32_input_common.c: take up to `limit` counts and leave the rest. */
int32_t takeMousePart(int32_t& total, int32_t limit) {
    const int32_t part = std::clamp(total, -limit, limit);
    total -= part;
    return part;
}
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
uint16_t Runtime::typeCharacter(uint8_t character) {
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
const uint8_t* Runtime::guestBytes(uint32_t address, uint32_t length) const {
    const uint64_t offset = uint64_t(address) - base_;
    if (address < base_ || offset + length > mem_.size())
        return nullptr;
    return mem_.data() + offset;
}
uint32_t Runtime::cancelOpposing(uint32_t input) {
    if ((input & ButtonLeft) && (input & ButtonRight))
        input &= ~(ButtonLeft | ButtonRight);
    if ((input & ButtonUp) && (input & ButtonDown))
        input &= ~(ButtonUp | ButtonDown);
    return input;
}
bool Runtime::typeKeys(const std::vector<uint16_t>& keys, size_t& pending) {
    // Whole or refused, never cut: the firmware checks for room for every key first.
    if (keys.size() > TypedKeyQueueSize - typedKeys_.size()) {
        pending = typedKeys_.size();
        return false;
    }
    typedKeys_.insert(typedKeys_.end(), keys.begin(), keys.end());
    pending = typedKeys_.size();
    return true;
}
void Runtime::saveCall(uint32_t index) {
    // Save ABI 1.9 (prg32_save.c): a0-a3 are the arguments, the result is an int in a0.
    auto argument = [&](int number) { return cpu_.reg(10 + number); };
    auto result = [&](int value) { cpu_.setReg(10, uint32_t(value)); };
    // range_ok() in prg32_save.c, plus the guest-memory bound this interpreter can check.
    auto guestRange = [&](uint32_t address, uint32_t size) {
        if (size == 0)
            return true;
        const uint64_t start = uint64_t(address);
        return address != 0 && start >= base_ && start + size <= uint64_t(base_) + mem_.size();
    };
    const uint32_t slot = argument(0);
    if (slot >= SaveStore::SlotCount && index != SaveCallCaps) {
        result(SaveErrorInvalid);
        return;
    }
    bool ok = true;
    switch (index) {
    case SaveCallWrite: {
        // prg32_save_write(slot, schema, data, size)
        const uint32_t address = argument(2);
        const uint32_t size = argument(3);
        if (size > SaveStore::MaxSize || !guestRange(address, size)) {
            result(SaveErrorInvalid);
            return;
        }
        if (!saves_ || appId_.empty()) {
            result(SaveErrorUnavailable);
            return;
        }
        // size 0 may come with a NULL pointer: the save then holds no payload.
        std::span<const uint8_t> payload;
        if (size)
            payload = std::span<const uint8_t>(mem_.data() + (address - base_), size);
        result(saves_->write(appId_, slot, argument(1), payload));
        return;
    }
    case SaveCallRead: {
        // prg32_save_read(slot, buffer, capacity): TOO_SMALL copies nothing.
        const uint32_t address = argument(1);
        const uint32_t capacity = argument(2);
        if (!guestRange(address, capacity)) {
            result(SaveErrorInvalid);
            return;
        }
        if (!saves_ || appId_.empty()) {
            result(SaveErrorUnavailable);
            return;
        }
        const std::vector<uint8_t>* stored = saves_->container(appId_, slot);
        if (!stored) {
            result(SaveErrorNotFound);
            return;
        }
        const size_t length = stored->size() - SaveStore::HeaderSize;
        if (length > capacity) {
            result(SaveErrorTooSmall);
            return;
        }
        std::copy(stored->begin() + SaveStore::HeaderSize, stored->end(), mem_.begin() + (address - base_));
        result(int(length));
        return;
    }
    default:
        // #146-#150 share the checks below.
        break;
    }
    if (index == SaveCallInfo && argument(1) == 0) {
        result(SaveErrorInvalid);
        return;
    }
    if (index == SaveCallCaps && argument(0) == 0) {
        result(SaveErrorInvalid);
        return;
    }
    if (!saves_ || appId_.empty()) {
        result(SaveErrorUnavailable);
        return;
    }
    if (index == SaveCallCaps) {
        // prg32_save_caps_t: slot_count, max_size, app_quota, app_used, free_bytes (5 x uint32_t).
        const uint32_t address = argument(0);
        const uint32_t used = saves_->used();
        const uint32_t fields[] = {SaveStore::SlotCount,
                                   SaveStore::MaxSize,
                                   SaveStore::AppQuota,
                                   saves_->used(&appId_),
                                   used < SaveStore::Capacity ? SaveStore::Capacity - used : 0u};
        for (size_t field = 0; field < std::size(fields); ++field)
            cpu_.store32(address + uint32_t(field * 4), fields[field], ok);
        result(ok ? 0 : SaveErrorInvalid);
        return;
    }
    if (index == SaveCallDelete) {
        // prg32_save_delete(): 0, also when the slot was empty.
        const int deleted = saves_->remove(appId_, slot);
        result(deleted < 0 ? deleted : 0);
        return;
    }
    const std::optional<SaveEntry> saved = saves_->entry(appId_, slot);
    if (index == SaveCallExists) {
        result(saved ? 1 : 0);
        return;
    }
    if (!saved) {
        result(SaveErrorNotFound);
        return;
    }
    if (index == SaveCallSize) {
        result(int(saved->size));
        return;
    }
    // prg32_save_info_t: size, schema, sequence, timestamp (4 x uint32_t).
    const uint32_t address = argument(1);
    const uint32_t fields[] = {saved->size, saved->schema, saved->sequence, saved->timestamp};
    for (size_t field = 0; field < std::size(fields); ++field)
        cpu_.store32(address + uint32_t(field * 4), fields[field], ok);
    result(ok ? 0 : SaveErrorInvalid);
}
int Runtime::copyToGuest(
    const std::vector<uint8_t>& source, uint32_t offset, uint32_t address, uint32_t size, int refused) {
    if (address == 0)
        return refused;
    if (offset >= source.size())
        return 0;
    const uint32_t count = std::min(size, uint32_t(source.size() - offset));
    if (count == 0)
        return 0;
    if (!guestBytes(address, count))
        return refused;
    bool ok = true;
    for (uint32_t byte = 0; byte < count; ++byte)
        cpu_.store8(address + byte, source[offset + byte], ok);
    return ok ? int(count) : refused;
}
void Runtime::consoleCall(uint32_t index) {
    // Web ABI 1.21 (prg32_web.c) and icon ABI 1.22 (prg32_cart.c): a0-a3 are the arguments, a0 the result.
    constexpr int ArgumentRegister0 = 10;
    auto argument = [&](int number) { return cpu_.reg(ArgumentRegister0 + number); };
    auto result = [&](int value) { cpu_.setReg(ArgumentRegister0, uint32_t(value)); };
    switch (index) {
    case 194:
        // ABI #194 prg32_web_get(url). One byte more than the limit is read, so a long address is refused.
        result(console_->webGet(guestString(argument(0), ConsoleService::WebUrlMax)));
        break;
    case 195:
        // ABI #195 prg32_web_status().
        result(console_->webStatus());
        break;
    case 196: {
        // ABI #196 prg32_web_size().
        const std::vector<uint8_t>* body = console_->webBody();
        result(body ? int(body->size()) : int(WebErrorIdle));
        break;
    }
    case 197: {
        // ABI #197 prg32_web_read(offset, buffer, size).
        const std::vector<uint8_t>* body = console_->webBody();
        result(body ? copyToGuest(*body, argument(0), argument(1), argument(2), WebErrorIdle)
                    : int(WebErrorIdle));
        break;
    }
    case 198: {
        // ABI #198 prg32_web_url(url, capacity): capacity counts the NUL.
        const std::optional<std::string> url = console_->webUrl();
        const uint32_t address = argument(0);
        const uint32_t capacity = argument(1);
        if (!url || address == 0)
            result(WebErrorIdle);
        else if (url->size() + 1 > capacity)
            result(WebErrorTooLarge);
        else
            result(writeCString(address, *url, capacity) ? int(url->size()) : int(WebErrorIdle));
        break;
    }
    case 199:
        // ABI #199 prg32_web_close() returns void.
        console_->webClose();
        break;
    case 200:
        // ABI #200 prg32_store_install(id, version, slot).
        result(console_->storeInstall(guestString(argument(0), ConsoleService::StoreIdMax),
                                      guestString(argument(1), ConsoleService::StoreVersionMax),
                                      int32_t(argument(2))));
        break;
    case 201: {
        // ABI #201 prg32_cart_icon_read(uint8_t slot, offset, buffer, size).
        constexpr int NoIcon = -1;
        const std::vector<uint8_t>* icon = console_->storedIcon(uint8_t(argument(0)));
        result(icon ? copyToGuest(*icon, argument(1), argument(2), argument(3), NoIcon) : NoIcon);
        break;
    }
    default:
        break;
    }
}
void Runtime::slotCall(uint32_t index) {
    // Slot calls #41-#46 (prg32_cart.c): a0 is the only or first argument, and the result.
    constexpr int ArgumentRegister0 = 10;
    const uint32_t argument = cpu_.reg(ArgumentRegister0);
    int result = -1;
    switch (index) {
    case 41:
        // ABI #41 prg32_cart_stored_count().
        result = console_->storedCount();
        break;
    case 42:
        // ABI #42 prg32_cart_get_slot_info(uint8_t slot, prg32_cart_info_t *info).
        result = writeSlotInfo(uint8_t(argument), cpu_.reg(ArgumentRegister0 + 1));
        break;
    case 43:
        // ABI #43 prg32_cart_select_slot(uint8_t slot).
        result = requestSlot(uint8_t(argument));
        break;
    case 44:
        // ABI #44 prg32_cart_default_slot().
        result = console_->defaultSlot();
        break;
    case 45:
        // ABI #45 prg32_cart_set_default_slot(int slot).
        result = console_->setDefaultSlot(int32_t(argument));
        break;
    case 46: {
        // ABI #46 prg32_cart_select_default().
        const int slot = console_->defaultSlot();
        result = slot < 0 ? -1 : requestSlot(slot);
        break;
    }
    default:
        break;
    }
    cpu_.setReg(ArgumentRegister0, uint32_t(result));
}
int Runtime::writeSlotInfo(int slot, uint32_t address) {
    if (slot >= ConsoleService::SlotCount || address == 0 || !guestBytes(address, CartInfoBytes))
        return -1;
    bool ok = true;
    for (uint32_t byte = 0; byte < CartInfoBytes; ++byte)
        cpu_.store8(address + byte, 0, ok);
    writeCString(address, "cart" + std::to_string(slot), CartInfoSlotNameBytes);
    cpu_.store32(address + CartInfoLoadAddressOffset, base_, ok);
    cpu_.store32(address + CartInfoGenerationOffset, generation_, ok);
    cpu_.store8(address + CartInfoSlotOffset, uint8_t(slot), ok);
    cpu_.store8(address + CartInfoLoadedOffset, console_->loadedSlot() == slot ? 1 : 0, ok);
    if (const std::optional<StoredCartridge> stored = console_->storedCartridge(slot)) {
        writeCString(address + CartInfoNameOffset, stored->name, CartInfoNameBytes);
        cpu_.store32(address + CartInfoCodeSizeOffset, stored->codeSize, ok);
        cpu_.store32(address + CartInfoMemSizeOffset, stored->memSize, ok);
        cpu_.store32(address + CartInfoAudioSizeOffset, stored->audioSize, ok);
        cpu_.store16(address + CartInfoFlagsOffset, stored->flags, ok);
        cpu_.store8(address + CartInfoStoredOffset, 1, ok);
        cpu_.store8(address + CartInfoAudioOffset, stored->audioSize > 0 ? 1 : 0, ok);
    }
    return ok ? 0 : -1;
}
int Runtime::requestSlot(int slot) {
    // The caller is the running cartridge: loading now would replace the code that made this call.
    if (slot >= ConsoleService::SlotCount || !console_->storedCartridge(slot))
        return -1;
    slotRequest_ = slot;
    return 0;
}
std::optional<int> Runtime::takeSlotRequest() {
    return std::exchange(slotRequest_, std::nullopt);
}
void Runtime::setMousePresent(bool present) {
    mousePresent_ = present;
    if (!present) {
        mouseX_ = mouseY_ = mouseWheel_ = 0;
        mouseButtons_ = mousePressed_ = 0;
    }
}
void Runtime::moveMouse(int dx, int dy, int wheel) {
    if (!mousePresent_)
        return;
    mouseX_ = mouseSum(mouseX_, dx);
    mouseY_ = mouseSum(mouseY_, dy);
    mouseWheel_ = mouseSum(mouseWheel_, wheel);
}
void Runtime::setMouseButtons(uint8_t buttons) {
    if (!mousePresent_)
        return;
    mouseButtons_ = buttons;
    mousePressed_ |= buttons;
}
void Runtime::mouseCall() {
    // ABI #180 prg32_read_mouse(prg32_mouse_t *mouse): a0 is the record and the result. NULL only asks
    // whether there is a mouse and takes nothing.
    constexpr int ArgumentRegister0 = 10;
    const uint32_t address = cpu_.reg(ArgumentRegister0);
    if (address != 0 && guestBytes(address, MouseRecordBytes)) {
        bool ok = true;
        mouseUsed_ = true;
        cpu_.store16(address, uint16_t(takeMousePart(mouseX_, MouseReadLimit)), ok);
        cpu_.store16(address + MouseYOffset, uint16_t(takeMousePart(mouseY_, MouseReadLimit)), ok);
        cpu_.store8(address + MouseWheelOffset, uint8_t(takeMousePart(mouseWheel_, MouseWheelReadLimit)), ok);
        cpu_.store8(address + MouseButtonsOffset, uint8_t(mouseButtons_ | mousePressed_), ok);
        mousePressed_ = 0;
    }
    cpu_.setReg(ArgumentRegister0, mousePresent_ ? 1 : 0);
}
std::string Runtime::refusal(const Cartridge& c) {
    if (!c.isPortable())
        return "PRG32-QT accepts portable ABI-table PRG32 cartridges only";
    // Like prg32_cart.c, a portable (v2-header) cartridge must name a compatible hash; 0 is not one.
    if (!abiHashCompatible(c.abiHash()))
        return "incompatible PRG32 ABI hash";
    if (const uint32_t missing = c.requiredFeatures() & ~ProvidedFeatures) {
        char text[96];
        std::snprintf(text, sizeof text, "cartridge requires unavailable features 0x%08x", missing);
        return text;
    }
    return {};
}
bool Runtime::load(const Cartridge& c, std::string& e) {
    if (std::string reason = refusal(c); !reason.empty()) {
        e = std::move(reason);
        return false;
    }
    cart_ = c;
    // prg32_cart.c names the application at load; keys typed for the previous cartridge are dropped.
    appId_ = SaveStore::applicationIdentity(c);
    typedKeys_.clear();
    // So is mouse movement (prg32_mouse_clear()); a button still held stays down.
    mouseX_ = mouseY_ = mouseWheel_ = 0;
    mousePressed_ = 0;
    mouseUsed_ = false;
    slotRequest_.reset();
    ++generation_;
    // A web request ends with the cartridge that made it (prg32_web_cancel() in load_image_locked()).
    console_->webClose();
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
    return true;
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
    return loaded_ &&
           cpu_.call(base_ + cart_.header().initOffset, guestPtr(abiOffset_), InitInstructionBudget, e);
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
    // One snapshot per frame, after the firmware's input rules: opposing directions cancel.
    input_ = cancelOpposing(in);
    auto n = nowUs();
    if (lastAudioUs_)
        advanceAudio(double(n - lastAudioUs_) / 1000.0);
    lastAudioUs_ = n;
    if (!cpu_.call(base_ + cart_.header().updateOffset, guestPtr(abiOffset_), CallInstructionBudget, e))
        return false;
    // call_entry() in prg32_cart.c switches cartridges when update returns: this one draws no more.
    if (slotRequest_)
        return true;
    if (!cpu_.call(base_ + cart_.header().drawOffset, guestPtr(abiOffset_), CallInstructionBudget, e))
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
    // One snapshot per frame, after the firmware's input rules: opposing directions cancel.
    input_ = cancelOpposing(in);
    if (debugPhase_ == DebugPhase::Idle) {
        if (!cpu_.beginCall(base_ + cart_.header().updateOffset, guestPtr(abiOffset_), e))
            return false;
        debugPhase_ = DebugPhase::Update;
    }
    if (!cpu_.step(e))
        return false;
    if (cpu_.callActive())
        return true;
    // As in frame(): a cartridge that asked for another slot in its update draws no more.
    if (debugPhase_ == DebugPhase::Update && !slotRequest_) {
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
    console_->webClose();
    if (multiplayer_)
        multiplayer_->leave();
    if (audio_) {
        audio_->stopAll();
        audio_->shutdown();
    }
}
void Runtime::debugCall() {
    // RISC-V ILP32: the format is in a0 (x10); variadic words follow in a1-a7 (x11-x17) and then at the
    // caller's stack pointer (x2), one 32-bit word per slot. prg32_debug(NULL) prints nothing.
    constexpr unsigned ArgumentRegister0 = 10;
    constexpr uint32_t RegisterSlots = 8;
    constexpr unsigned StackPointer = 2;
    constexpr uint32_t WordBytes = 4;
    constexpr size_t FormatReadLimit = 4096;
    const uint32_t format = cpu_.reg(ArgumentRegister0);
    if (!format)
        return;
    const uint32_t stack = cpu_.reg(StackPointer);
    GuestVarArgs args;
    args.word = [&](uint32_t slot) -> uint32_t {
        if (slot < RegisterSlots)
            return cpu_.reg(ArgumentRegister0 + slot);
        bool ok = true;
        const uint32_t value = cpu_.load32(stack + (slot - RegisterSlots) * WordBytes, ok);
        return ok ? value : 0;
    };
    args.text = [&](uint32_t address, size_t limit) { return guestString(address, limit); };
    args.bytes = [&](uint32_t address, size_t length) {
        std::string bytes;
        for (size_t index = 0; index < length; ++index) {
            bool ok = true;
            const uint8_t byte = cpu_.load8(address + uint32_t(index), ok);
            if (!ok)
                return std::string();
            bytes.push_back(char(byte));
        }
        return bytes;
    };
    args.store = [&](uint32_t address, uint64_t value, uint32_t width) {
        // Little-endian, as every RISC-V guest store; an out-of-range byte is skipped.
        for (uint32_t index = 0; index < width; ++index) {
            bool ok = true;
            cpu_.store8(address + index, uint8_t(value >> (8 * index)), ok);
        }
    };
    const std::string line = formatDebugLine(guestString(format, FormatReadLimit), args);
    if (debugLine_) {
        debugLine_(line);
        return;
    }
    std::fprintf(stderr, "%s: %s\n", DebugLineTag, line.c_str());
    std::fflush(stderr);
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
uint32_t Runtime::hostText(uint32_t offset, const std::string& text) {
    const uint32_t address = guestPtr(scratchOffset_ + offset);
    writeCString(address, text, ScratchTextBytes);
    return address;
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
    case 5:
    case 7:
    case 8:
        // ABI #5 prg32_buzzer_tone, #7 prg32_buzzer_play_notes and #8 prg32_buzzer_sample_u8 were retired by
        // ABI 1.18: the firmware points the three slots at prg32_abi_retired_silent, which returns at once
        // with no sound, no delay and no LED pulse. Cartridges built for ABI 1.17 or earlier still call them.
        break;
    case 6:
        noteOn(a(0), a(1), a(2), uint8_t(a(3)), 0);
        break;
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
    case 30:
        ret(0);
        break;
    case 28:
        // ABI #28 prg32_wifi_current_ip(): text owned by the host, never NULL.
        ret(hostText(ScratchAddressOffset, console_->networkAddress()));
        break;
    case 29:
        // ABI #29 prg32_wifi_current_ssid(): this host does not know the network's name.
        ret(hostText(ScratchNetworkNameOffset, {}));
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
    case 42:
    case 43:
    case 44:
    case 45:
    case 46:
        slotCall(i);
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
        ret(hostText(ScratchBandModeOffset, "NONE"));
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
        saveCall(i);
        break;
    case 151:
    case 152:
    case 163:
        // ABI #151 audio_set_bus_volume, #152 audio_set_channel_bus and #163 audio_mod_stop return void.
        // Without the firmware audio engine their features (audio_buses, audio_mod) are not provided, so
        // nothing calls them; they do nothing. With it, FirmwareAudio's after-hook performs #151-#178.
        break;
    case 153:
    case 154:
    case 155:
    case 159:
    case 161:
    case 172:
        // Counts and the engine clock of features this host does not provide (audio_buses,
        // audio_schedule, audio_voices, audio_handles): no voices, nothing lost, nothing playing.
        ret(0);
        break;
    case 164:
        // ABI #164 audio_mod_position(): 0xffffffff means that no module plays.
        ret(NoModulePlaying);
        break;
    case 156:
    case 157:
    case 158:
    case 160:
    case 162:
    case 165:
    case 166:
    case 167:
    case 168:
    case 169:
    case 170:
    case 171:
    case 173:
    case 174:
    case 175:
    case 176:
    case 177:
    case 178:
        // ABI 1.11-1.15 audio calls whose features are not provided: each refuses with -1, the value those
        // calls give for a full queue, a stale handle or a voice that did not start.
        ret(uint32_t(-1));
        break;
    case 179: {
        // ABI #179 read_key(): the oldest typed character, or PRG32_KEY_NONE (0); it never blocks.
        uint16_t key = 0;
        if (!typedKeys_.empty()) {
            key = typedKeys_.front();
            typedKeys_.pop_front();
        }
        ret(key);
        break;
    }
    case 180:
        mouseCall();
        break;
    case 181:
        // ABI #181 prg32_debug(const char *format, ...) (ABI 1.17, `core`): returns void.
        debugCall();
        break;
    case 182:
        // ABI #182 prg32_sd_available() (ABI 1.19, sd_files): 0, no card is mounted. Like the firmware's
        // build without a card slot (ESP32-C6, QEMU), this host has no card.
        ret(0);
        break;
    case 183:
    case 184:
    case 185:
    case 186:
    case 187:
    case 188:
    case 189:
    case 190:
    case 191:
    case 192:
    case 193:
        // ABI #183-#190 prg32_sd_open, _read, _write, _seek, _close, _size, _delete and _list, #191
        // prg32_sd_eof, #192 prg32_cart_card_list and #193 prg32_cart_card_run: the firmware's build without
        // a card slot returns PRG32_SD_ERR_UNAVAILABLE for every argument and touches no guest memory, so no
        // file is opened and no name buffer is written.
        ret(uint32_t(SdErrorUnavailable));
        break;
    case 194:
    case 195:
    case 196:
    case 197:
    case 198:
    case 199:
    case 200:
    case 201:
        consoleCall(i);
        break;
    default:
        ret(uint32_t(-1));
        break;
    }
    // All synthetic ABI #0-#201 operations consume deterministic local ESP32-C6 profile time.
    cpu_.chargeAbi(i, timingArguments);
}
} // namespace prg32
