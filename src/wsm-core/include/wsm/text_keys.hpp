#pragma once
#include <string>
#include <utility>
#include <vector>

#include "wsm/qmp_unix.hpp"

namespace wsm::core {

struct TextStroke {
    bool shift = false;
    bool option = false;
    const char* qcode = nullptr;
};

// The key strokes that type a character on macOS's U.S. layout (the one WSM sets up): printable
// ASCII, and the accents and marks of Western European languages through Option and its dead keys
// (Option+E, A for a-acute). Empty when the layout can't type it (emoji, other scripts).
inline std::vector<TextStroke> text_strokes(char32_t c) {
    if (c == U'\r') c = U'\n';
    if (c < 0x80) {
        QmpKeySpec k{};
        if (!ascii_to_qmp_key(static_cast<char>(c), k)) return {};
        std::vector<TextStroke> out{{k.shift, false, k.qcode}};
        return out;
    }
    switch (c) {
        case 0x00A1: return {{false, true, "1"}};              // inverted !
        case 0x00BF: return {{true, true, "slash"}};           // inverted ?
        case 0x20AC: return {{true, true, "2"}};               // euro
        case 0x00A3: return {{false, true, "3"}};              // pound
        case 0x00E7: return {{false, true, "c"}};              // c cedilla
        case 0x00C7: return {{true, true, "c"}};
        case 0x00AA: return {{false, true, "9"}};              // feminine ordinal
        case 0x00BA: return {{false, true, "0"}};              // masculine ordinal
        case 0x00AB: return {{false, true, "backslash"}};      // guillemets
        case 0x00BB: return {{true, true, "backslash"}};
        case 0x00B7: return {{true, true, "9"}};               // middle dot
        case 0x2013: return {{false, true, "minus"}};          // en dash
        case 0x2014: return {{true, true, "minus"}};           // em dash
        case 0x2026: return {{false, true, "semicolon"}};      // ellipsis
        case 0x201C: return {{false, true, "bracket_left"}};   // curly quotes
        case 0x201D: return {{true, true, "bracket_left"}};
        case 0x2018: return {{false, true, "bracket_right"}};
        case 0x2019: return {{true, true, "bracket_right"}};
        default: break;
    }
    struct Accent { const char* dead; const char* base; const char32_t* lower; const char32_t* upper; };
    static const Accent accents[] = {
        {"e", "aeiou", U"\u00E1\u00E9\u00ED\u00F3\u00FA", U"\u00C1\u00C9\u00CD\u00D3\u00DA"},              // acute
        {"grave_accent", "aeiou", U"\u00E0\u00E8\u00EC\u00F2\u00F9", U"\u00C0\u00C8\u00CC\u00D2\u00D9"},   // grave
        {"i", "aeiou", U"\u00E2\u00EA\u00EE\u00F4\u00FB", U"\u00C2\u00CA\u00CE\u00D4\u00DB"},              // circumflex
        {"u", "aeiouy", U"\u00E4\u00EB\u00EF\u00F6\u00FC\u00FF", U"\u00C4\u00CB\u00CF\u00D6\u00DC\u0178"}, // diaeresis
        {"n", "nao", U"\u00F1\u00E3\u00F5", U"\u00D1\u00C3\u00D5"},                                        // tilde
    };
    for (const Accent& a : accents) {
        for (size_t i = 0; a.base[i]; ++i) {
            if (c != a.lower[i] && c != a.upper[i]) continue;
            QmpKeySpec k{};
            ascii_to_qmp_key(a.base[i], k);
            return {{false, true, a.dead}, {c == a.upper[i], false, k.qcode}};
        }
    }
    return {};
}

// One stroke as QEMU key events: modifiers down, the key, modifiers up.
inline std::vector<std::pair<std::string, bool>> stroke_events(const TextStroke& s) {
    std::vector<std::pair<std::string, bool>> ev;
    if (s.option) ev.emplace_back("alt", true);
    if (s.shift) ev.emplace_back("shift", true);
    ev.emplace_back(s.qcode, true);
    ev.emplace_back(s.qcode, false);
    if (s.shift) ev.emplace_back("shift", false);
    if (s.option) ev.emplace_back("alt", false);
    return ev;
}

} // namespace wsm::core
