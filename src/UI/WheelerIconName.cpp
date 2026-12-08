#include "UI/WheelerIconName.h"

#include <cctype>
#include <charconv>

namespace IntegratedMagic {
    namespace {
        char ToLowerAscii(char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); }

        bool StartsWithNoCase(std::string_view s, std::string_view prefix) {
            if (s.size() < prefix.size()) return false;
            for (std::size_t i = 0; i < prefix.size(); ++i) {
                if (ToLowerAscii(s[i]) != ToLowerAscii(prefix[i])) return false;
            }
            return true;
        }

        bool EndsWithNoCase(std::string_view s, std::string_view suffix) {
            if (s.size() < suffix.size()) return false;
            return StartsWithNoCase(s.substr(s.size() - suffix.size()), suffix);
        }

        // Position of the last "_0x" (any case) in s, or npos.
        std::size_t FindLastIdSeparator(std::string_view s) {
            if (s.size() < 3) return std::string_view::npos;
            for (std::size_t i = s.size() - 2; i-- > 0;) {
                if (s[i] == '_' && s[i + 1] == '0' && ToLowerAscii(s[i + 2]) == 'x') return i;
            }
            return std::string_view::npos;
        }
    }

    std::optional<WheelerIconName> ParseWheelerIconName(std::string_view fileName) {
        constexpr std::string_view kPrefix = "FID_";
        constexpr std::string_view kExtension = ".svg";
        constexpr std::size_t kMaxHexDigits = 8;

        if (!StartsWithNoCase(fileName, kPrefix) || !EndsWithNoCase(fileName, kExtension)) return std::nullopt;
        if (fileName.size() <= kPrefix.size() + kExtension.size()) return std::nullopt;

        const std::string_view body =
            fileName.substr(kPrefix.size(), fileName.size() - kPrefix.size() - kExtension.size());
        const std::size_t sep = FindLastIdSeparator(body);
        if (sep == std::string_view::npos || sep == 0) return std::nullopt;

        const std::string_view plugin = body.substr(0, sep);
        const std::string_view hex = body.substr(sep + 3);
        if (hex.empty() || hex.size() > kMaxHexDigits) return std::nullopt;
        for (const char c : hex) {
            if (!std::isxdigit(static_cast<unsigned char>(c))) return std::nullopt;
        }

        std::uint32_t id = 0;
        const auto [end, ec] = std::from_chars(hex.data(), hex.data() + hex.size(), id, 16);
        if (ec != std::errc{} || end != hex.data() + hex.size()) return std::nullopt;

        return WheelerIconName{std::string{plugin}, id};
    }
}
