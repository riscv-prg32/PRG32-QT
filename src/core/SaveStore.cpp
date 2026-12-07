// Save ABI 1.9 store (with Phase F increments 11 and 12) and `.prg32sav` container handling; see SaveStore.h
// and PRG32 docs/software/save_abi.md for the format and rules ported here.
#include "SaveStore.h"
#include "Cartridge.h"
#include <chrono>
#include <cstring>

namespace prg32 {
namespace {
// Container header fields (little-endian), docs/software/save_abi.md "The .prg32sav Container".
constexpr char Magic[] = {'P', 'R', 'G', '3', '2', 'S', 'A', 'V'};
constexpr size_t MagicSize = sizeof(Magic);
constexpr size_t VersionOffset = 8;
constexpr size_t HeaderSizeOffset = 10;
constexpr size_t LengthOffset = 12;
constexpr size_t CrcOffset = 16;
/** The CRC covers the header from the flags field to its end, then the payload. */
constexpr size_t CrcStart = 20;
constexpr size_t FlagsOffset = 20;
constexpr size_t SlotOffset = 24;
constexpr size_t SchemaOffset = 28;
constexpr size_t SequenceOffset = 32;
constexpr size_t TimestampOffset = 36;
constexpr size_t ReservedOffset = 40;
constexpr size_t ReservedSize = 8;
constexpr size_t AppIdOffset = 48;
constexpr uint16_t ContainerVersion = 1;
constexpr uint8_t FirstPrintable = 0x20;
constexpr uint8_t LastPrintable = 0x7e;
constexpr char NamePrefix[] = "name:";

uint32_t read32(std::span<const uint8_t> bytes, size_t offset) {
    uint32_t value = 0;
    for (size_t byte = 0; byte < 4; ++byte)
        value |= uint32_t(bytes[offset + byte]) << (8 * byte);
    return value;
}
uint16_t read16(std::span<const uint8_t> bytes, size_t offset) {
    return uint16_t(bytes[offset] | (bytes[offset + 1] << 8));
}
void write32(std::vector<uint8_t>& bytes, size_t offset, uint32_t value) {
    for (size_t byte = 0; byte < 4; ++byte)
        bytes[offset + byte] = uint8_t(value >> (8 * byte));
}
void write16(std::vector<uint8_t>& bytes, size_t offset, uint16_t value) {
    bytes[offset] = uint8_t(value);
    bytes[offset + 1] = uint8_t(value >> 8);
}
/** The identity field up to its NUL terminator. */
std::string containerAppId(std::span<const uint8_t> container) {
    const auto* field = reinterpret_cast<const char*>(container.data() + AppIdOffset);
    size_t length = 0;
    while (length < SaveStore::AppIdSize && field[length] != '\0')
        ++length;
    return std::string(field, length);
}
} // namespace

SaveStore::SaveStore() {
    // The firmware takes prg32_port_time_us() / 1000 since boot; here the time since the store was made.
    const auto start = std::chrono::steady_clock::now();
    clock_ = [start] {
        const auto elapsed = std::chrono::steady_clock::now() - start;
        // Truncated to 32 bits as the firmware's now_ms(); the interval test subtracts modulo 2^32.
        return uint32_t(std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count());
    };
}

bool SaveStore::validAppId(const std::string& app) {
    if (app.empty() || app.size() >= AppIdSize)
        return false;
    for (const char character : app) {
        const auto byte = uint8_t(character);
        if (byte < FirstPrintable || byte > LastPrintable)
            return false;
    }
    return true;
}

const char* SaveStore::checkHeader(std::span<const uint8_t> container) {
    if (container.size() < HeaderSize)
        return "shorter than a save header";
    if (std::memcmp(container.data(), Magic, MagicSize) != 0)
        return "not a .prg32sav container";
    if (read16(container, VersionOffset) != ContainerVersion ||
        read16(container, HeaderSizeOffset) != HeaderSize)
        return "unsupported save container version";
    if (read32(container, LengthOffset) > MaxSize)
        return "save is larger than 16 KiB";
    if (read32(container, SlotOffset) >= SlotCount)
        return "save slot out of range";
    if (read32(container, FlagsOffset) != 0u)
        return "save flags are not zero";
    for (size_t index = 0; index < ReservedSize; ++index) {
        if (container[ReservedOffset + index] != 0u)
            return "reserved bytes are not zero";
    }
    // The identity is NUL-terminated and NUL-padded, so the bytes after it cannot hide anything.
    const std::string app = containerAppId(container);
    if (app.size() >= AppIdSize || !validAppId(app))
        return "invalid application identity";
    for (size_t index = app.size(); index < AppIdSize; ++index) {
        if (container[AppIdOffset + index] != 0u)
            return "invalid application identity";
    }
    return nullptr;
}

std::vector<uint8_t> SaveStore::pack(const std::string& app,
                                     uint32_t slot,
                                     uint32_t schema,
                                     uint32_t sequence,
                                     uint32_t timestamp,
                                     std::span<const uint8_t> payload) {
    std::vector<uint8_t> container(HeaderSize + payload.size(), 0);
    std::memcpy(container.data(), Magic, MagicSize);
    write16(container, VersionOffset, ContainerVersion);
    write16(container, HeaderSizeOffset, uint16_t(HeaderSize));
    write32(container, LengthOffset, uint32_t(payload.size()));
    write32(container, SlotOffset, slot);
    write32(container, SchemaOffset, schema);
    write32(container, SequenceOffset, sequence);
    write32(container, TimestampOffset, timestamp);
    std::memcpy(container.data() + AppIdOffset, app.data(), app.size());
    if (!payload.empty())
        std::memcpy(container.data() + HeaderSize, payload.data(), payload.size());
    const std::span<const uint8_t> covered(container.data() + CrcStart, container.size() - CrcStart);
    write32(container, CrcOffset, crc32(covered));
    return container;
}

SaveEntry SaveStore::describe(const std::string& app, const std::vector<uint8_t>& container) {
    SaveEntry entry;
    entry.app = app;
    entry.slot = read32(container, SlotOffset);
    entry.size = read32(container, LengthOffset);
    entry.schema = read32(container, SchemaOffset);
    entry.sequence = read32(container, SequenceOffset);
    entry.timestamp = read32(container, TimestampOffset);
    return entry;
}

const char* SaveStore::restore(std::span<const uint8_t> container) {
    if (const char* reason = checkHeader(container))
        return reason;
    if (container.size() != HeaderSize + read32(container, LengthOffset))
        return "save length does not match the container";
    const std::span<const uint8_t> covered(container.data() + CrcStart, container.size() - CrcStart);
    if (crc32(covered) != read32(container, CrcOffset))
        return "save CRC mismatch";
    const Key key{containerAppId(container), read32(container, SlotOffset)};
    const uint32_t sequence = read32(container, SequenceOffset);
    const auto existing = saves_.find(key);
    // As on flash, the container with the larger sequence is the slot's save.
    if (existing == saves_.end() || read32(existing->second, SequenceOffset) < sequence)
        saves_[key] = std::vector<uint8_t>(container.begin(), container.end());
    if (sequence >= nextSequence_)
        nextSequence_ = sequence + 1u;
    return nullptr;
}

uint32_t SaveStore::used(const std::string* app) const {
    uint32_t total = 0;
    for (const auto& [key, container] : saves_) {
        if (!app || key.first == *app)
            total += storedSize(uint32_t(container.size() - HeaderSize));
    }
    return total;
}

int SaveStore::store(const std::string& app,
                     uint32_t slot,
                     uint32_t schema,
                     uint32_t timestamp,
                     std::span<const uint8_t> payload) {
    const Key key{app, slot};
    const auto old = saves_.find(key);
    const uint32_t oldStored =
        old == saves_.end() ? 0u : storedSize(uint32_t(old->second.size() - HeaderSize));
    const uint32_t need = storedSize(uint32_t(payload.size()));
    if (used(&app) - oldStored + need > AppQuota)
        return SaveErrorQuota;
    // The firmware keeps the old save until the new one is committed, so both must fit.
    if (used() + need > Capacity)
        return SaveErrorFull;
    if (old == saves_.end() && saves_.size() >= MaxSaves)
        return SaveErrorFull;
    std::vector<uint8_t> container = pack(app, slot, schema, nextSequence_, timestamp, payload);
    if (persist_ && !persist_(app, slot, &container)) {
        ++stats_.failures;
        return SaveErrorIo;
    }
    saves_[key] = std::move(container);
    ++nextSequence_;
    ++stats_.appends;
    return 0;
}

bool SaveStore::sameAsStored(const Key& key,
                             uint32_t schema,
                             uint32_t timestamp,
                             std::span<const uint8_t> payload) const {
    // same_as_stored() in prg32_save.c: length, schema and timestamp first, then every payload byte.
    const auto found = saves_.find(key);
    if (found == saves_.end())
        return false;
    const std::vector<uint8_t>& stored = found->second;
    if (read32(stored, LengthOffset) != payload.size() || read32(stored, SchemaOffset) != schema ||
        read32(stored, TimestampOffset) != timestamp)
        return false;
    return payload.empty() || std::memcmp(stored.data() + HeaderSize, payload.data(), payload.size()) == 0;
}

int SaveStore::write(const std::string& app,
                     uint32_t slot,
                     uint32_t schema,
                     std::span<const uint8_t> payload) {
    if (slot >= SlotCount || payload.size() > MaxSize)
        return SaveErrorInvalid;
    if (!validAppId(app))
        return SaveErrorUnavailable;
    const Key key{app, slot};
    // cartridge_write_locked(): PRG32-Qt keeps no wall-clock time in saves, as the firmware: timestamp 0.
    constexpr uint32_t NoTimestamp = 0u;
    // An equal save is already committed, so it is compared before the time and never refused.
    if (sameAsStored(key, schema, NoTimestamp, payload)) {
        ++stats_.skipped;
        return 0;
    }
    const uint32_t now = clock_();
    const auto last = lastWriteMs_.find(key);
    // Unsigned subtraction gives the elapsed time across the clock's 32-bit wrap too.
    if (last != lastWriteMs_.end() && now - last->second < MinIntervalMs) {
        ++stats_.busy;
        return SaveErrorBusy;
    }
    const int result = store(app, slot, schema, NoTimestamp, payload);
    // Only a committed write starts the slot's time; a refused or failed one leaves it as it was.
    if (result == 0)
        lastWriteMs_[key] = now;
    return result;
}

int SaveStore::remove(const std::string& app, uint32_t slot) {
    if (!validAppId(app) || slot >= SlotCount)
        return SaveErrorInvalid;
    const auto found = saves_.find(Key{app, slot});
    if (found == saves_.end())
        return 0;
    if (persist_ && !persist_(app, slot, nullptr)) {
        ++stats_.failures;
        return SaveErrorIo;
    }
    // The slot's last write time stays in lastWriteMs_: a delete is not limited and does not reset it.
    saves_.erase(found);
    ++nextSequence_;
    ++stats_.appends;
    return 1;
}

const std::vector<uint8_t>* SaveStore::container(const std::string& app, uint32_t slot) const {
    const auto found = saves_.find(Key{app, slot});
    return found == saves_.end() ? nullptr : &found->second;
}

std::optional<SaveEntry> SaveStore::entry(const std::string& app, uint32_t slot) const {
    const auto* stored = container(app, slot);
    if (!stored)
        return std::nullopt;
    return describe(app, *stored);
}

std::vector<SaveEntry> SaveStore::list() const {
    std::multimap<uint32_t, SaveEntry> bySequence;
    for (const auto& [key, stored] : saves_) {
        SaveEntry described = describe(key.first, stored);
        bySequence.emplace(described.sequence, std::move(described));
    }
    std::vector<SaveEntry> entries;
    entries.reserve(bySequence.size());
    for (auto& [sequence, described] : bySequence)
        entries.push_back(std::move(described));
    return entries;
}

int SaveStore::import(std::span<const uint8_t> container, SaveEntry& stored, const char*& reason) {
    reason = checkHeader(container);
    if (!reason && container.size() != HeaderSize + read32(container, LengthOffset))
        reason = "save length does not match the container";
    if (!reason) {
        const std::span<const uint8_t> covered(container.data() + CrcStart, container.size() - CrcStart);
        if (crc32(covered) != read32(container, CrcOffset))
            reason = "save CRC mismatch";
    }
    if (reason)
        return SaveErrorInvalid;
    const std::string app = containerAppId(container);
    const uint32_t slot = read32(container, SlotOffset);
    const uint32_t schema = read32(container, SchemaOffset);
    const uint32_t timestamp = read32(container, TimestampOffset);
    // store_locked(): an import equal to the stored save keeps it and its sequence.
    if (sameAsStored(Key{app, slot}, schema, timestamp, container.subspan(HeaderSize))) {
        ++stats_.skipped;
        stored = *entry(app, slot);
        return 0;
    }
    // The stored save keeps the container's schema and timestamp; the store gives it its own sequence.
    const int result = store(app, slot, schema, timestamp, container.subspan(HeaderSize));
    if (result == 0)
        stored = *entry(app, slot);
    return result;
}

std::optional<std::string> SaveStore::metaJsonId(std::span<const uint8_t> text) {
    // A statement-for-statement port of meta_json_id() in the firmware's prg32_cart.c (and of
    // _meta_json_id() in prg32/save/prg32sav.py), so PRG32-Qt names an application as the console does.
    enum class State { ExpectKey, InKey, ExpectColon, ExpectValue, InId, Other };
    constexpr size_t IdKeyLength = 4;
    State state = State::Other;
    int depth = 0;
    bool inString = false;
    bool escape = false;
    std::string key;
    bool keyIsId = false;
    std::string out;
    for (const uint8_t byte : text) {
        const char character = char(byte);
        if (state == State::InId) {
            if (character == '"') {
                if (out.empty())
                    return std::nullopt;
                return out;
            }
            if (character == '\\' || byte < FirstPrintable || byte > LastPrintable ||
                out.size() + 1 >= AppIdSize)
                return std::nullopt;
            out.push_back(character);
            continue;
        }
        if (state == State::InKey) {
            if (escape) {
                escape = false;
                keyIsId = false;
            } else if (character == '\\') {
                escape = true;
            } else if (character == '"') {
                keyIsId = keyIsId && key == "id";
                state = State::ExpectColon;
            } else if (key.size() < IdKeyLength) {
                key.push_back(character);
            } else {
                keyIsId = false;
            }
            continue;
        }
        if (inString) {
            if (escape)
                escape = false;
            else if (character == '\\')
                escape = true;
            else if (character == '"')
                inString = false;
            continue;
        }
        if (character == ' ' || character == '\n' || character == '\r' || character == '\t')
            continue;
        if (depth == 1 && state == State::ExpectKey && character == '"') {
            state = State::InKey;
            key.clear();
            keyIsId = true;
            continue;
        }
        if (depth == 1 && state == State::ExpectColon) {
            state = character == ':' ? State::ExpectValue : State::Other;
            continue;
        }
        if (depth == 1 && state == State::ExpectValue) {
            if (keyIsId) {
                if (character != '"')
                    return std::nullopt;
                state = State::InId;
                out.clear();
                continue;
            }
            state = State::Other;
        }
        if (character == '"') {
            inString = true;
        } else if (character == '{' || character == '[') {
            ++depth;
            if (depth == 1 && character == '{')
                state = State::ExpectKey;
        } else if (character == '}' || character == ']') {
            --depth;
            if (depth <= 0)
                return std::nullopt;
        } else if (character == ',' && depth == 1) {
            state = State::ExpectKey;
        }
    }
    return std::nullopt;
}

std::string SaveStore::applicationIdentity(const Cartridge& cartridge) {
    // set_app_id_locked(): the first META block decides; without a usable id, the header name.
    for (const MetadataBlock& block : cartridge.metadata()) {
        if (block.type != "META")
            continue;
        if (auto id = metaJsonId(block.data))
            return *id;
        break;
    }
    const auto& header = cartridge.header();
    size_t length = 0;
    while (length < sizeof(header.name) && header.name[length] != '\0')
        ++length;
    return std::string(NamePrefix) + std::string(header.name, length);
}
} // namespace prg32
