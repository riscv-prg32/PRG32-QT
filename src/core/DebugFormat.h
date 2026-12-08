// printf-style formatting of the PRG32 ABI 1.17 call prg32_debug(const char *format, ...) (#181), reading
// the variadic arguments the way an RV32 ILP32 caller passes them.
#pragma once
#include <cstdint>
#include <functional>
#include <string>

namespace prg32 {

/**
 * Access to the variadic arguments of one guest call and to the guest memory they point at.
 *
 * The RISC-V ILP32 calling convention passes the variadic words of `prg32_debug(format, ...)` in a1-a7 and
 * then on the stack, from the stack pointer upwards. Argument slot 0 is a0 (the format), slots 1-7 are
 * a1-a7, and slot 8 and above are the words at sp, sp + 4, and so on.
 */
struct GuestVarArgs {
    /** The 32-bit word of argument slot `slot` (slot 1 is a1). */
    std::function<uint32_t(uint32_t slot)> word;
    /** The NUL-terminated guest text at `address`, at most `limit` bytes; empty when it is not readable. */
    std::function<std::string(uint32_t address, size_t limit)> text;
    /** `length` guest bytes at `address`, or an empty string when not all are readable. */
    std::function<std::string(uint32_t address, size_t length)> bytes;
    /** Store the low `width` bytes (1, 2, 4, or 8) of `value` at `address`; used by %n. */
    std::function<void(uint32_t address, uint64_t value, uint32_t width)> store;
};

/**
 * Bytes of formatted text one debug line keeps: the firmware's 256-byte line buffer less its NUL
 * (PRG32_DEBUG_LINE_BYTES - 1 in components/prg32/prg32_debug.c).
 */
inline constexpr size_t DebugLineMaxBytes = 255;

/**
 * Format `format` with the C printf() conversions, taking each argument from `args`, and cut the result as
 * the firmware does: text longer than DebugLineMaxBytes keeps its first DebugLineMaxBytes - 3 bytes and
 * ends with "...".
 *
 * Supported: the flags `-+ #0`, a width and a precision (numbers or `*`), the length modifiers hh, h, l, ll,
 * j, z, t, and L, and the conversions d i u o x X c s p n % f F e E g G a A. 64-bit arguments (ll, j, and
 * doubles) take an even-aligned slot pair; a long double, wider than two words, is passed by reference.
 * A conversion this list does not name is copied to the line as written.
 */
std::string formatDebugLine(const std::string& format, const GuestVarArgs& args);

} // namespace prg32
