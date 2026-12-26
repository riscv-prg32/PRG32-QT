// Translation of a host key press into the value prg32_read_key() (ABI #179) returns.
#pragma once
#include "Runtime.h"
#include <cstdint>
namespace prg32 {
/** Modifier state of one key press, as the console's USB keyboard would report it. */
struct TypedModifiers {
    bool shift = false;
    bool control = false;
    bool alt = false;
    /** The host's Alt (or AltGr) chose the character, e.g. Option+o-grave for '@' on an Italian Mac keyboard.
     */
    bool composesText = false;
};
/**
 * The typed key of ABI 1.20 (prg32_hid_keyboard_typed()): the character in the low byte, and Ctrl and Alt in
 * the high byte.
 *
 * With Ctrl or Alt held, a host reports a control code or an accented letter as the text, so the character
 * comes from the key itself.
 * @param key the host key code; for a printable ASCII key, the character with letters in upper case
 * (Qt::Key).
 * @param character the first UTF-16 unit of the text the key produced, or 0.
 * @return 0 when the key types nothing.
 */
inline uint16_t typedKeyValue(uint32_t key, char16_t character, const TypedModifiers& modifiers) {
    constexpr uint32_t FirstPrintable = 0x20;
    constexpr uint32_t LastPrintable = 0x7e;
    constexpr char16_t FirstNonAscii = 0x80;
    constexpr uint32_t LowerCaseOffset = 'a' - 'A';
    const bool printableText = character >= FirstPrintable && character <= LastPrintable;
    const bool modified = (modifiers.control || modifiers.alt) && !(modifiers.composesText && printableText);
    uint32_t typed = character < FirstNonAscii ? character : 0;
    if (modified && key >= FirstPrintable && key <= LastPrintable) {
        typed = key;
        if (key >= 'A' && key <= 'Z' && !modifiers.shift)
            typed += LowerCaseOffset;
    }
    uint16_t value = Runtime::typeCharacter(uint8_t(typed));
    if (value == 0 || !modified)
        return value;
    if (modifiers.control)
        value |= Runtime::KeyModifierControl;
    if (modifiers.alt)
        value |= Runtime::KeyModifierAlt;
    return value;
}
} // namespace prg32
