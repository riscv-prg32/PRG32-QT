// printf-style formatting for PRG32 ABI #181 prg32_debug() (ABI 1.17); see DebugFormat.h.
#include "DebugFormat.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>

namespace prg32 {
namespace {

/** Bytes of %s text read from the guest when the conversion gives no precision. */
constexpr size_t StringReadLimit = 1024;
/**
 * Largest width or precision passed to the host's snprintf(). A conversion wider than one debug line is cut
 * with the line anyway, and the cap keeps a guest's "%2000000000d" from allocating gigabytes.
 */
constexpr int FieldLimit = int(DebugLineMaxBytes) + 1;
/** Text that ends a debug line longer than DebugLineMaxBytes, as in the firmware. */
constexpr char CutMarker[] = "...";
constexpr size_t CutMarkerBytes = sizeof(CutMarker) - 1;
/** Bytes of an IEEE 754 binary128 long double, the RV32 ILP32 `long double`. */
constexpr size_t LongDoubleBytes = 16;
/** binary128: 15 exponent bits with bias 16383 and 112 fraction bits, 48 of them in the high 64-bit half. */
constexpr uint32_t Binary128ExponentMask = 0x7fffu;
constexpr int Binary128ExponentBias = 16383;
constexpr int Binary128HighFractionBits = 48;
constexpr int Binary128FractionBits = 112;
/** Width in bytes of the integer a %n conversion stores, by length modifier. */
constexpr uint32_t CharBytes = 1, ShortBytes = 2, WordBytes = 4, DoubleWordBytes = 8;

/** The length modifier of one conversion. Long, size and ptrdiff are 32 bits wide on ILP32. */
enum class Length { None, Char, Short, Long, LongLong, LongDouble };

/** The parsed parts of one conversion specification, `%[flags][width][.precision][length]conversion`. */
struct Spec {
    std::string flags;
    int width = -1;
    int precision = -1;
    Length length = Length::None;
    char conversion = 0;
};

/** Reads the variadic slots in order; 64-bit values start at an even slot (an aligned pair, ILP32). */
class SlotReader {
  public:
    explicit SlotReader(const GuestVarArgs& args) : args_(args) {
    }
    uint32_t next32() {
        const uint32_t value = args_.word(slot_);
        ++slot_;
        return value;
    }
    uint64_t next64() {
        // Round up to an even slot: a register pair a2/a3, a4/a5, a6/a7, or 8-byte-aligned stack words.
        slot_ = (slot_ + 1u) & ~1u;
        const uint64_t low = next32();
        const uint64_t high = next32();
        return low | (high << 32);
    }

  private:
    const GuestVarArgs& args_;
    /** Slot 0 is the format in a0, so the first variadic word is slot 1 (a1). */
    uint32_t slot_ = 1;
};

/** snprintf() into a std::string; `hostSpec` is built by hostSpec() and holds one conversion. */
template <typename Value> std::string printOne(const std::string& hostSpec, Value value) {
    const int needed = std::snprintf(nullptr, 0, hostSpec.c_str(), value);
    if (needed <= 0)
        return {};
    std::string text(size_t(needed) + 1, '\0');
    std::snprintf(text.data(), text.size(), hostSpec.c_str(), value);
    text.resize(size_t(needed));
    return text;
}

/** The host conversion `%<flags><width>.<precision><hostLength><conversion>` for one guest spec. */
std::string hostSpec(const Spec& spec, const char* hostLength, char conversion) {
    std::string text = "%" + spec.flags;
    if (spec.width >= 0)
        text += std::to_string(std::min(spec.width, FieldLimit));
    if (spec.precision >= 0)
        text += "." + std::to_string(std::min(spec.precision, FieldLimit));
    text += hostLength;
    text.push_back(conversion);
    return text;
}

/** Decode a little-endian IEEE 754 binary128 value to the nearest double. */
double binary128ToDouble(const std::string& bytes) {
    uint64_t low = 0;
    uint64_t high = 0;
    for (size_t index = 0; index < 8; ++index) {
        low |= uint64_t(uint8_t(bytes[index])) << (8 * index);
        high |= uint64_t(uint8_t(bytes[index + 8])) << (8 * index);
    }
    const bool negative = (high >> 63) != 0;
    const uint32_t exponent = uint32_t(high >> Binary128HighFractionBits) & Binary128ExponentMask;
    const uint64_t highFraction = high & ((uint64_t(1) << Binary128HighFractionBits) - 1);
    // The fraction as a value in [0, 1): the high 48 bits, then the 64 bits of the low half.
    const double fraction = std::ldexp(double(highFraction), -Binary128HighFractionBits) +
                            std::ldexp(double(low), -Binary128FractionBits);
    double magnitude = 0.0;
    if (exponent == Binary128ExponentMask) {
        const bool isNan = highFraction != 0 || low != 0;
        magnitude =
            isNan ? std::numeric_limits<double>::quiet_NaN() : std::numeric_limits<double>::infinity();
    } else if (exponent == 0) {
        // Subnormal: far below the double range, so this is 0 unless the fraction is huge (it is not).
        magnitude = std::ldexp(fraction, 1 - Binary128ExponentBias);
    } else {
        magnitude = std::ldexp(1.0 + fraction, int(exponent) - Binary128ExponentBias);
    }
    return negative ? -magnitude : magnitude;
}

/** Parse a decimal number at `format[position]`, advancing `position`; saturates at FieldLimit. */
int parseNumber(const std::string& format, size_t& position) {
    int value = 0;
    while (position < format.size() && format[position] >= '0' && format[position] <= '9') {
        value = std::min(value * 10 + (format[position] - '0'), FieldLimit);
        ++position;
    }
    return value;
}

} // namespace

std::string formatDebugLine(const std::string& format, const GuestVarArgs& args) {
    std::string out;
    SlotReader reader(args);
    size_t position = 0;
    while (position < format.size()) {
        const char character = format[position];
        if (character != '%') {
            out.push_back(character);
            ++position;
            continue;
        }
        const size_t specStart = position;
        ++position;
        Spec spec;
        while (position < format.size() && std::string("-+ #0").find(format[position]) != std::string::npos) {
            spec.flags.push_back(format[position]);
            ++position;
        }
        if (position < format.size() && format[position] == '*') {
            // A negative `*` width means the '-' flag and its magnitude, as in C.
            const int32_t width = int32_t(reader.next32());
            if (width < 0)
                spec.flags.push_back('-');
            spec.width = int(std::min<int64_t>(std::abs(int64_t(width)), FieldLimit));
            ++position;
        } else if (position < format.size() && format[position] >= '0' && format[position] <= '9') {
            spec.width = parseNumber(format, position);
        }
        if (position < format.size() && format[position] == '.') {
            ++position;
            if (position < format.size() && format[position] == '*') {
                // A negative `*` precision is taken as if the precision were omitted.
                const int32_t precision = int32_t(reader.next32());
                spec.precision = precision < 0 ? -1 : std::min<int>(precision, FieldLimit);
                ++position;
            } else {
                spec.precision = parseNumber(format, position);
            }
        }
        if (position < format.size()) {
            const char modifier = format[position];
            const bool doubled = position + 1 < format.size() && format[position + 1] == modifier;
            if (modifier == 'h') {
                spec.length = doubled ? Length::Char : Length::Short;
                position += doubled ? 2 : 1;
            } else if (modifier == 'l') {
                spec.length = doubled ? Length::LongLong : Length::Long;
                position += doubled ? 2 : 1;
            } else if (modifier == 'j') {
                // intmax_t is 64 bits on ILP32.
                spec.length = Length::LongLong;
                ++position;
            } else if (modifier == 'z' || modifier == 't') {
                // size_t and ptrdiff_t are 32 bits on ILP32.
                spec.length = Length::Long;
                ++position;
            } else if (modifier == 'L') {
                spec.length = Length::LongDouble;
                ++position;
            }
        }
        if (position >= format.size()) {
            // An incomplete conversion at the end of the format is copied as written.
            out.append(format, specStart, std::string::npos);
            break;
        }
        spec.conversion = format[position];
        ++position;
        switch (spec.conversion) {
        case '%':
            out.push_back('%');
            break;
        case 'd':
        case 'i':
        case 'u':
        case 'o':
        case 'x':
        case 'X': {
            const bool isSigned = spec.conversion == 'd' || spec.conversion == 'i';
            if (spec.length == Length::LongLong) {
                const uint64_t value = reader.next64();
                const std::string host = hostSpec(spec, "ll", spec.conversion);
                out += isSigned ? printOne(host, (long long)int64_t(value))
                                : printOne(host, (unsigned long long)value);
                break;
            }
            // hh and h are passed to the host, which narrows the promoted int as the guest's printf would.
            const char* hostLength = spec.length == Length::Char    ? "hh"
                                     : spec.length == Length::Short ? "h"
                                                                    : "";
            const uint32_t value = reader.next32();
            const std::string host = hostSpec(spec, hostLength, spec.conversion);
            out += isSigned ? printOne(host, int(int32_t(value))) : printOne(host, unsigned(value));
            break;
        }
        case 'c': {
            // The int argument is converted to unsigned char; a length modifier (%lc) is ignored.
            const uint32_t value = reader.next32();
            out += printOne(hostSpec(spec, "", 'c'), int(uint8_t(value)));
            break;
        }
        case 's': {
            // A length modifier (%ls) is ignored. A NULL pointer prints "(null)", as newlib's printf does.
            const uint32_t address = reader.next32();
            const size_t limit = spec.precision >= 0 ? size_t(spec.precision) : StringReadLimit;
            const std::string text = address ? args.text(address, limit) : std::string("(null)");
            out += printOne(hostSpec(spec, "", 's'), text.c_str());
            break;
        }
        case 'p': {
            // newlib prints a pointer as 0x and lowercase hex digits; the width and '-' flag still apply.
            const uint32_t value = reader.next32();
            char digits[16];
            std::snprintf(digits, sizeof digits, "0x%x", unsigned(value));
            Spec pointer;
            pointer.flags = spec.flags.find('-') != std::string::npos ? "-" : "";
            pointer.width = spec.width;
            out += printOne(hostSpec(pointer, "", 's'), static_cast<const char*>(digits));
            break;
        }
        case 'n': {
            // Store the count of bytes produced so far at the guest pointer, in the modifier's width.
            const uint32_t address = reader.next32();
            uint32_t width = WordBytes;
            if (spec.length == Length::Char)
                width = CharBytes;
            else if (spec.length == Length::Short)
                width = ShortBytes;
            else if (spec.length == Length::LongLong)
                width = DoubleWordBytes;
            if (address)
                args.store(address, uint64_t(out.size()), width);
            break;
        }
        case 'f':
        case 'F':
        case 'e':
        case 'E':
        case 'g':
        case 'G':
        case 'a':
        case 'A': {
            double value = 0.0;
            if (spec.length == Length::LongDouble) {
                // A long double (binary128) is wider than two words, so the caller passes its address.
                const std::string bytes = args.bytes(reader.next32(), LongDoubleBytes);
                value = bytes.size() == LongDoubleBytes ? binary128ToDouble(bytes) : 0.0;
            } else {
                // Variadic floats are promoted to double: an aligned register pair or stack pair.
                const uint64_t bits = reader.next64();
                static_assert(sizeof(double) == sizeof(bits));
                std::memcpy(&value, &bits, sizeof value);
            }
            out += printOne(hostSpec(spec, "", spec.conversion), value);
            break;
        }
        default:
            // Not a conversion this formatter knows: copy it as written and consume no argument.
            out.append(format, specStart, position - specStart);
            break;
        }
    }
    if (out.size() > DebugLineMaxBytes) {
        // The firmware's vsnprintf() keeps 255 bytes and then overwrites the last three with "...".
        out.resize(DebugLineMaxBytes - CutMarkerBytes);
        out += CutMarker;
    }
    return out;
}

} // namespace prg32
