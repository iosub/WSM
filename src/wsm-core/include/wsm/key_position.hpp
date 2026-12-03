#pragma once
#include <cstdint>

namespace wsm::core {

// The QEMU key at a sign key's place on the keyboard (PC scan code set 1, main block); null for any
// other key. Windows names these keys (VK_OEM_*) by what they type in its own layout, so one name
// moves about: VK_OEM_3 is the key by the 1 in English and Spanish's n-tilde, right of the L. The
// place doesn't move, and macOS's own layout decides what it types, as with a real keyboard.
inline const char* sign_key_qcode(uint16_t scan) {
    switch (scan) {
        case 0x0C: return "minus";
        case 0x0D: return "equal";
        case 0x1A: return "bracket_left";
        case 0x1B: return "bracket_right";
        case 0x27: return "semicolon";
        case 0x28: return "apostrophe";
        case 0x29: return "grave_accent";
        case 0x2B: return "backslash";
        case 0x33: return "comma";
        case 0x34: return "dot";
        case 0x35: return "slash";
        case 0x56: return "less";
        default:   return nullptr;
    }
}

// Windows' sign keys: VK_OEM_1, _PLUS, _COMMA, _MINUS, _PERIOD, _2, _3 (0xBA-0xC0), VK_OEM_4 to _8
// (0xDB-0xDF) and VK_OEM_102.
inline bool is_sign_key(uint32_t vk) {
    return (vk >= 0xBA && vk <= 0xC0) || (vk >= 0xDB && vk <= 0xDF) || vk == 0xE2;
}

} // namespace wsm::core
