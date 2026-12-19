#pragma once
#include <string>
#include <string_view>

#include "UI/PinyinInitials.h"

namespace IntegratedMagic::UI {

    // Search helpers of the Icons tab (spec 022, slice S8, FR-030). No game types, no ImGui.

    namespace detail {
        // Decodes one UTF-8 code point at `i` and advances `i`; a malformed byte is returned as itself.
        inline char32_t NextCodePoint(std::string_view s, std::size_t& i) {
            const auto b0 = static_cast<unsigned char>(s[i]);
            const auto cont = [&](std::size_t k) -> int {
                if (i + k >= s.size()) return -1;
                const auto b = static_cast<unsigned char>(s[i + k]);
                return (b & 0xC0u) == 0x80u ? (b & 0x3F) : -1;
            };
            if (b0 < 0x80u) {
                ++i;
                return b0;
            }
            if ((b0 & 0xE0u) == 0xC0u) {
                if (const int c1 = cont(1); c1 >= 0) {
                    i += 2;
                    return static_cast<char32_t>(((b0 & 0x1Fu) << 6) | static_cast<unsigned>(c1));
                }
            } else if ((b0 & 0xF0u) == 0xE0u) {
                const int c1 = cont(1);
                const int c2 = cont(2);
                if (c1 >= 0 && c2 >= 0) {
                    i += 3;
                    return static_cast<char32_t>(((b0 & 0x0Fu) << 12) | (static_cast<unsigned>(c1) << 6) |
                                                 static_cast<unsigned>(c2));
                }
            } else if ((b0 & 0xF8u) == 0xF0u) {
                const int c1 = cont(1);
                const int c2 = cont(2);
                const int c3 = cont(3);
                if (c1 >= 0 && c2 >= 0 && c3 >= 0) {
                    i += 4;
                    return static_cast<char32_t>(((b0 & 0x07u) << 18) | (static_cast<unsigned>(c1) << 12) |
                                                 (static_cast<unsigned>(c2) << 6) | static_cast<unsigned>(c3));
                }
            }
            ++i;
            return b0;
        }

        inline std::string LowerAscii(std::string_view s) {
            std::string out{s};
            for (auto& c : out)
                if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
            return out;
        }
    }

    // The pinyin initials of the CJK characters of `utf8`, every other character kept (ASCII lower-cased):
    // a Chinese spell name becomes searchable by its initials ("huoqiu" -> "hq").
    inline std::string ToPinyinSearchKey(std::string_view utf8) {
        std::string out;
        out.reserve(utf8.size());
        for (std::size_t i = 0; i < utf8.size();) {
            const std::size_t start = i;
            const char32_t cp = detail::NextCodePoint(utf8, i);
            if (const char initial = PinyinInitial(cp)) {
                out += initial;
            } else if (cp < 0x80) {
                const auto c = static_cast<char>(cp);
                out += (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
            } else {
                out.append(utf8.substr(start, i - start));
            }
        }
        return out;
    }

    // True when the query (ASCII case ignored) is empty or found in the display name, the English fallback name, or
    // the display name's pinyin initials.
    inline bool MatchesSearch(std::string_view query, std::string_view displayName, std::string_view englishName) {
        if (query.empty()) return true;
        const auto q = detail::LowerAscii(query);
        if (detail::LowerAscii(displayName).find(q) != std::string::npos) return true;
        if (!englishName.empty() && detail::LowerAscii(englishName).find(q) != std::string::npos) return true;
        return ToPinyinSearchKey(displayName).find(q) != std::string::npos;
    }
}
