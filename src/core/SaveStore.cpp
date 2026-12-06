// Host save store for ABI calls #144-#150; see SaveStore.h and the PRG32 SDK's docs/software/save_abi.md.
#include "SaveStore.h"
#include "Cartridge.h"
#include <algorithm>
#include <chrono>
#include <cstring>
#include <fstream>
#include <iterator>
#include <system_error>

namespace prg32 {
namespace {

// `.prg32sav` container header fields (save_abi.md, "The .prg32sav Container"), all little-endian.
constexpr char ContainerMagic[8] = {'P', 'R', 'G', '3', '2', 'S', 'A', 'V'};
constexpr uint16_t ContainerVersion = 1;
constexpr size_t OffsetVersion = 8;
constexpr size_t OffsetHeaderSize = 10;
constexpr size_t OffsetLength = 12;
constexpr size_t OffsetCrc = 16;
/** The CRC covers the header from this offset (flags onward) and the payload. */
constexpr size_t OffsetCrcStart = 20;
constexpr size_t OffsetFlags = 20;
constexpr size_t OffsetSlot = 24;
constexpr size_t OffsetSchema = 28;
constexpr size_t OffsetSequence = 32;
constexpr size_t OffsetTimestamp = 36;
constexpr size_t OffsetAppId = 48;
constexpr uint32_t FlagDeleted = 1u << 0;
/** Stored container sizes are padded to whole 32-bit words, as on flash. */
constexpr uint32_t StoredAlignment = 4;
constexpr const char* SlotFilePrefix = "slot-";
constexpr const char* SlotFileSuffix = ".prg32sav";

void put16(std::vector<uint8_t>& bytes, size_t offset, uint16_t value) {
    bytes[offset] = uint8_t(value);
    bytes[offset + 1] = uint8_t(value >> 8);
}
void put32(std::vector<uint8_t>& bytes, size_t offset, uint32_t value) {
    for (size_t index = 0; index < sizeof(value); ++index)
        bytes[offset + index] = uint8_t(value >> (8 * index));
}
uint16_t get16(const std::vector<uint8_t>& bytes, size_t offset) {
    return uint16_t(bytes[offset] | bytes[offset + 1] << 8);
}
uint32_t get32(const std::vector<uint8_t>& bytes, size_t offset) {
    uint32_t value = 0;
    for (size_t index = 0; index < sizeof(value); ++index)
        value |= uint32_t(bytes[offset + index]) << (8 * index);
    return value;
}

/** 1 to 63 printable ASCII bytes: the console's rule for an application identity. */
bool validApp(const std::string& app) {
    if (app.empty() || app.size() >= SaveStore::AppIdSize)
        return false;
    for (char character : app) {
        if (character < 0x20 || character > 0x7e)
            return false;
    }
    return true;
}

/**
 * A directory name for an application identity: letters, digits, '.', '-' and '_' are kept; every other
 * byte (':' in "name:..." identities, '/', spaces) becomes %XX, so names never escape the save directory
 * and never collide.
 */
std::string directoryName(const std::string& app) {
    static constexpr char Hex[] = "0123456789ABCDEF";
    std::string name;
    for (unsigned char character : app) {
        const bool plain = (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z') ||
                           (character >= '0' && character <= '9') || character == '.' || character == '-' ||
                           character == '_';
        if (plain && !(name.empty() && character == '.')) {
            name.push_back(char(character));
            continue;
        }
        name.push_back('%');
        name.push_back(Hex[character >> 4]);
        name.push_back(Hex[character & 0xf]);
    }
    return name;
}

uint32_t unixSeconds() {
    const auto now = std::chrono::system_clock::now().time_since_epoch();
    return uint32_t(std::chrono::duration_cast<std::chrono::seconds>(now).count());
}

} // namespace

std::vector<uint8_t> SaveStore::encodeContainer(const std::string& app,
                                                uint32_t slot,
                                                uint32_t schema,
                                                uint32_t sequence,
                                                uint32_t timestamp,
                                                std::span<const uint8_t> payload) {
    std::vector<uint8_t> bytes(HeaderSize + payload.size(), 0);
    std::memcpy(bytes.data(), ContainerMagic, sizeof(ContainerMagic));
    put16(bytes, OffsetVersion, ContainerVersion);
    put16(bytes, OffsetHeaderSize, uint16_t(HeaderSize));
    put32(bytes, OffsetLength, uint32_t(payload.size()));
    put32(bytes, OffsetFlags, 0);
    put32(bytes, OffsetSlot, slot);
    put32(bytes, OffsetSchema, schema);
    put32(bytes, OffsetSequence, sequence);
    put32(bytes, OffsetTimestamp, timestamp);
    std::memcpy(bytes.data() + OffsetAppId, app.data(), std::min(app.size(), AppIdSize - 1));
    std::copy(payload.begin(), payload.end(), bytes.begin() + HeaderSize);
    put32(bytes, OffsetCrc, crc32(std::span<const uint8_t>(bytes).subspan(OffsetCrcStart)));
    return bytes;
}

void SaveStore::setDirectory(std::filesystem::path directory) {
    directory_ = std::move(directory);
    saves_.clear();
    nextSequence_ = 1;
    mounted_ = false;
}

uint32_t SaveStore::storedSize(uint32_t payloadSize) {
    return (HeaderSize + payloadSize + StoredAlignment - 1) & ~(StoredAlignment - 1);
}

std::filesystem::path SaveStore::slotPath(const std::string& app, uint32_t slot) const {
    return directory_ / directoryName(app) / (SlotFilePrefix + std::to_string(slot) + SlotFileSuffix);
}

void SaveStore::mount() {
    if (mounted_)
        return;
    mounted_ = true;
    if (directory_.empty())
        return;
    std::error_code error;
    for (const auto& appDirectory : std::filesystem::directory_iterator(directory_, error)) {
        if (!appDirectory.is_directory(error))
            continue;
        for (const auto& file : std::filesystem::directory_iterator(appDirectory.path(), error)) {
            std::ifstream input(file.path(), std::ios::binary);
            const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(input)), {});
            // Validate like an import of untrusted input: magic, version, sizes, slot, identity, CRC.
            if (bytes.size() < HeaderSize ||
                std::memcmp(bytes.data(), ContainerMagic, sizeof(ContainerMagic)) ||
                get16(bytes, OffsetVersion) != ContainerVersion ||
                get16(bytes, OffsetHeaderSize) != HeaderSize)
                continue;
            const uint32_t length = get32(bytes, OffsetLength);
            const uint32_t slot = get32(bytes, OffsetSlot);
            if (length > MaxSize || bytes.size() != HeaderSize + length || slot >= SlotCount ||
                (get32(bytes, OffsetFlags) & FlagDeleted))
                continue;
            if (crc32(std::span<const uint8_t>(bytes).subspan(OffsetCrcStart)) != get32(bytes, OffsetCrc))
                continue;
            const auto appBegin = bytes.begin() + OffsetAppId;
            const std::string app(appBegin, std::find(appBegin, appBegin + AppIdSize, uint8_t(0)));
            if (!validApp(app) || file.path() != slotPath(app, slot))
                continue;
            Save save;
            save.schema = get32(bytes, OffsetSchema);
            save.sequence = get32(bytes, OffsetSequence);
            save.timestamp = get32(bytes, OffsetTimestamp);
            save.payload.assign(bytes.begin() + HeaderSize, bytes.end());
            nextSequence_ = std::max(nextSequence_, save.sequence + 1);
            saves_[app][slot] = std::move(save);
        }
    }
}

uint32_t SaveStore::liveBytes(const std::string* app) const {
    uint32_t total = 0;
    for (const auto& [owner, slots] : saves_) {
        if (app && owner != *app)
            continue;
        for (const auto& save : slots) {
            if (save)
                total += storedSize(uint32_t(save->payload.size()));
        }
    }
    return total;
}

size_t SaveStore::liveSaves() const {
    size_t count = 0;
    for (const auto& entry : saves_) {
        for (const auto& save : entry.second)
            count += save ? 1 : 0;
    }
    return count;
}

bool SaveStore::persist(const std::string& app, uint32_t slot, const Save& save) const {
    if (directory_.empty())
        return true;
    std::error_code error;
    const auto path = slotPath(app, slot);
    std::filesystem::create_directories(path.parent_path(), error);
    if (error)
        return false;
    // Write a temporary file and rename it over the old save, so a failed write keeps the previous save
    // (the console's commit rule).
    const auto temporary = path.string() + ".tmp";
    const auto bytes = encodeContainer(app, slot, save.schema, save.sequence, save.timestamp, save.payload);
    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        output.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
        if (!output.flush())
            return false;
    }
    std::filesystem::rename(temporary, path, error);
    return !error;
}

int SaveStore::write(const std::string& app, uint32_t slot, uint32_t schema, std::span<const uint8_t> data) {
    if (slot >= SlotCount || data.size() > MaxSize)
        return ErrInvalid;
    if (!validApp(app))
        return ErrUnavailable;
    mount();
    Slots& slots = saves_[app];
    const uint32_t oldStored = slots[slot] ? storedSize(uint32_t(slots[slot]->payload.size())) : 0;
    const uint32_t need = storedSize(uint32_t(data.size()));
    if (liveBytes(&app) - oldStored + need > AppQuota)
        return ErrQuota;
    // On flash the old save stays until the new one is committed, so both must fit the bank.
    if (liveBytes(nullptr) + need > Capacity || (!slots[slot] && liveSaves() >= MaxSaves))
        return ErrFull;
    Save save;
    save.schema = schema;
    save.sequence = nextSequence_;
    save.timestamp = unixSeconds();
    save.payload.assign(data.begin(), data.end());
    if (!persist(app, slot, save))
        return ErrIo;
    ++nextSequence_;
    slots[slot] = std::move(save);
    return 0;
}

int SaveStore::read(const std::string& app, uint32_t slot, uint32_t capacity, std::vector<uint8_t>& payload) {
    if (slot >= SlotCount)
        return ErrInvalid;
    if (!validApp(app))
        return ErrUnavailable;
    mount();
    const auto found = saves_.find(app);
    if (found == saves_.end() || !found->second[slot])
        return ErrNotFound;
    const Save& save = *found->second[slot];
    if (save.payload.size() > capacity)
        return ErrTooSmall; // nothing is copied
    payload = save.payload;
    return int(payload.size());
}

int SaveStore::exists(const std::string& app, uint32_t slot) {
    if (slot >= SlotCount)
        return ErrInvalid;
    if (!validApp(app))
        return ErrUnavailable;
    mount();
    const auto found = saves_.find(app);
    return found != saves_.end() && found->second[slot] ? 1 : 0;
}

int SaveStore::size(const std::string& app, uint32_t slot) {
    Info details;
    const int result = info(app, slot, details);
    return result == 0 ? int(details.size) : result;
}

int SaveStore::remove(const std::string& app, uint32_t slot) {
    if (slot >= SlotCount)
        return ErrInvalid;
    if (!validApp(app))
        return ErrUnavailable;
    mount();
    const auto found = saves_.find(app);
    if (found == saves_.end() || !found->second[slot])
        return 0;
    if (!directory_.empty()) {
        std::error_code error;
        std::filesystem::remove(slotPath(app, slot), error);
        if (error)
            return ErrIo;
    }
    found->second[slot].reset();
    return 0;
}

int SaveStore::info(const std::string& app, uint32_t slot, Info& out) {
    if (slot >= SlotCount)
        return ErrInvalid;
    if (!validApp(app))
        return ErrUnavailable;
    mount();
    const auto found = saves_.find(app);
    if (found == saves_.end() || !found->second[slot])
        return ErrNotFound;
    const Save& save = *found->second[slot];
    out.size = uint32_t(save.payload.size());
    out.schema = save.schema;
    out.sequence = save.sequence;
    out.timestamp = save.timestamp;
    return 0;
}

int SaveStore::caps(const std::string& app, Caps& out) {
    if (!validApp(app))
        return ErrUnavailable;
    mount();
    const uint32_t used = liveBytes(nullptr);
    out = Caps{};
    out.appUsed = liveBytes(&app);
    out.freeBytes = used < Capacity ? Capacity - used : 0;
    return 0;
}

} // namespace prg32
