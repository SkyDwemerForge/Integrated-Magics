#pragma once
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// The mod's text in the active language (spec 023). The languages are the JSON files of
// SKSE/Plugins/IntegratedMagics/resources/languages/, read once at kDataLoaded (contracts/language-file.md).
namespace IntegratedMagic::Strings {
    struct LanguageInfo {
        std::string id;    // the file stem, lower-cased; the INI's [General] Language
        std::string name;  // the language's own name (UTF-8)
        std::string font;  // a font file name, or empty
        std::size_t textCount{0};
    };

    // Reads every language file and activates wantedId (empty = no saved choice: "en").
    void LoadLanguages(std::string_view wantedId);

    // The valid languages: "en" first, then by id.
    const std::vector<LanguageInfo>& Languages();

    // The active language, or nullptr for the built-in English text.
    const LanguageInfo* Active();

    // Activates a listed language; false when the id is not listed. Bumps Version() on a change.
    bool SetActive(std::string_view id);

    // Incremented on every activation; text caches compare it.
    std::uint32_t Version();

    // The active language's name and every value, for the HUD glyph ranges (empty for built-in English).
    std::string_view ActiveGlyphText();

    // Up to 4 first non-ASCII code points of the active language's name, for the settings page glyph check.
    std::span<const char32_t> ActiveSampleGlyphs();

    // The active language's text for key, else fallback (the built-in English).
    std::string Get(std::string_view key, std::string_view fallback);
}
