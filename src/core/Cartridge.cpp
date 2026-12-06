#include "Cartridge.h"
#include <algorithm>
#include <cstring>
namespace prg32 {
static uint16_t rd16(const uint8_t* p) {
    return uint16_t(p[0]) | uint16_t(p[1]) << 8;
}
static uint32_t rd32(const uint8_t* p) {
    return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
}
uint32_t crc32(std::span<const uint8_t> d) {
    uint32_t c = ~0u;
    for (uint8_t b : d) {
        c ^= b;
        for (int i = 0; i < 8; i++)
            c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}
std::string Cartridge::name() const {
    size_t n = 0;
    while (n < sizeof(h_.name) && h_.name[n])
        ++n;
    return n ? std::string(h_.name, n) : "cartridge";
}
std::string Cartridge::metadataJson() const {
    for (auto& m : metadata_)
        if (m.type == "META")
            return {m.data.begin(), m.data.end()};
    return {};
}
namespace {
/**
 * The top-level "id" string of a prg32-metadata-1.0 META JSON document, or nothing.
 *
 * A statement-for-statement port of meta_json_id() in the PRG32 SDK's components/prg32/prg32_cart.c (SDK
 * development 41769e3), so the host names an application exactly as the console does: nesting is tracked
 * so "id" keys of nested objects do not count, an "id" key written with an escape does not match, and an
 * id that is empty, holds an escape or a non-printable byte, or is 64 bytes or longer is not usable.
 */
std::optional<std::string> metadataId(const std::string& json) {
    // The console reads the id into a 64-byte buffer that keeps a terminating NUL.
    constexpr size_t IdCapacity = 64;
    // A key is compared only up to four bytes ("id" needs two).
    constexpr size_t KeyCapacity = 4;
    enum class State { ExpectKey, InKey, ExpectColon, ExpectValue, InId, Other };
    State state = State::Other;
    int depth = 0;
    bool inString = false;
    bool escape = false;
    char key[KeyCapacity] = {};
    size_t keyLength = 0;
    bool keyIsId = false;
    std::string id;
    for (char character : json) {
        if (state == State::InId) {
            if (character == '"') {
                if (id.empty())
                    return std::nullopt;
                return id;
            }
            if (character == '\\' || character < 0x20 || character > 0x7e || id.size() + 1 >= IdCapacity)
                return std::nullopt;
            id.push_back(character);
            continue;
        }
        if (state == State::InKey) {
            if (escape) {
                escape = false;
                keyIsId = false;
            } else if (character == '\\') {
                escape = true;
            } else if (character == '"') {
                keyIsId = keyIsId && keyLength == 2 && key[0] == 'i' && key[1] == 'd';
                state = State::ExpectColon;
            } else if (keyLength < KeyCapacity) {
                key[keyLength++] = character;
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
            keyLength = 0;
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
                id.clear();
                continue;
            }
            state = State::Other;
        }
        if (character == '"') {
            inString = true;
        } else if (character == '{' || character == '[') {
            depth++;
            if (depth == 1 && character == '{')
                state = State::ExpectKey;
        } else if (character == '}' || character == ']') {
            if (--depth <= 0)
                return std::nullopt;
        } else if (character == ',' && depth == 1) {
            state = State::ExpectKey;
        }
    }
    return std::nullopt;
}
} // namespace
std::string Cartridge::applicationIdentity() const {
    // The id of the first META block, as set_app_id_locked() reads the trailer; otherwise "name:" and
    // the header name, which a rebuild keeps.
    for (const auto& block : metadata_) {
        if (block.type != "META")
            continue;
        if (auto id = metadataId(std::string(block.data.begin(), block.data.end())))
            return *id;
        break;
    }
    size_t nameLength = 0;
    while (nameLength < sizeof(h_.name) && h_.name[nameLength] != '\0')
        ++nameLength;
    return "name:" + std::string(h_.name, nameLength);
}
std::optional<Cartridge> Cartridge::parse(std::span<const uint8_t> b, std::string& e, bool validateCRC) {
    if (b.size() < 72 || std::memcmp(b.data(), "PRG2", 4)) {
        e = "not a PRG2 cartridge";
        return std::nullopt;
    }
    Cartridge c;
    std::memcpy(&c.h_, b.data(), sizeof(c.h_));
    if (c.h_.abiMajor != 1) {
        e = "unsupported cartridge ABI major";
        return std::nullopt;
    }
    if (c.h_.headerSize < 72 || c.h_.headerSize > b.size() || c.h_.codeSize == 0 ||
        c.h_.codeSize > b.size() - c.h_.headerSize) {
        e = "invalid PRG2 header or code size";
        return std::nullopt;
    }
    if (c.h_.memSize > MaximumGuestBytes ||
        uint64_t(c.h_.codeSize) + c.h_.memSize + 128u * 1024u > MaximumGuestBytes) {
        e = "invalid PRG2 guest memory size";
        return std::nullopt;
    }
    uint64_t guestBytes =
        std::max<uint64_t>(uint64_t(c.h_.codeSize) + c.h_.memSize + 128u * 1024u, 256u * 1024u);
    if (uint64_t(c.h_.loadAddr) + guestBytes > 0x100000000ull) {
        e = "PRG2 guest memory wraps address space";
        return std::nullopt;
    }
    for (uint32_t o : {c.h_.initOffset, c.h_.updateOffset, c.h_.drawOffset})
        if (o >= c.h_.codeSize) {
            e = "PRG2 entry point outside code payload";
            return std::nullopt;
        }
    if (c.h_.headerSize >= 100) {
        CartHeaderV2 v{};
        std::memcpy(&v, b.data(), sizeof(v));
        c.abiHash_ = v.abiHash;
        c.requiredFeatures_ = v.requiredFeatures;
        c.optionalFeatures_ = v.optionalFeatures;
        c.isaFlags_ = v.isaFlags;
        c.relocationOffset_ = v.relocationOffset;
        c.relocationCount_ = v.relocationCount;
        c.importModel_ = v.importModel;
    }
    c.payload_.assign(b.begin() + c.h_.headerSize, b.begin() + c.h_.headerSize + c.h_.codeSize);
    if (validateCRC && c.h_.payloadCrc32 && crc32(c.payload_) != c.h_.payloadCrc32) {
        e = "PRG2 payload CRC32 mismatch";
        return std::nullopt;
    }
    size_t trailing = c.h_.headerSize + c.h_.codeSize;
    if ((c.h_.flags & FlagAudioBlock) && trailing + 40 <= b.size() &&
        !std::memcmp(b.data() + trailing, "AUD0", 4)) {
        uint32_t size = rd32(b.data() + trailing + 36);
        if (size < 40 || trailing + size > b.size()) {
            e = "invalid trailing AUD0 block";
            return std::nullopt;
        }
        auto a = AudioBlock::parse(b.subspan(trailing, size), e);
        if (!a)
            return std::nullopt;
        c.audio_ = std::move(*a);
        trailing += size;
    }
    for (size_t i = trailing; i + 16 <= b.size(); ++i) {
        if (std::memcmp(b.data() + i, "PRG32META", 9))
            continue;
        if (b[i + 9] != 1)
            continue;
        uint16_t count = rd16(b.data() + i + 10);
        uint32_t size = rd32(b.data() + i + 12);
        if (size < 16 || i + size > b.size())
            continue;
        size_t p = i + 16, end = i + size;
        bool ok = true;
        for (uint16_t n = 0; n < count; n++) {
            if (p + 8 > end) {
                ok = false;
                break;
            }
            std::string type((const char*)b.data() + p, 4);
            uint32_t len = rd32(b.data() + p + 4);
            p += 8;
            if (p + len > end) {
                ok = false;
                break;
            }
            c.metadata_.push_back({type, {b.begin() + p, b.begin() + p + len}});
            p += len;
        }
        if (ok)
            break;
        c.metadata_.clear();
    }
    return c;
}
} // namespace prg32
