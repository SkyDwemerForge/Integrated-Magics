#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

#include "PCH.h"

namespace IntegratedMagic {

    // Checks 1-4 of the cooldown file contract, with no game types (spec 012, contracts/cooldown-file.md §3).
    enum class CooldownLineError : std::uint8_t { None, Blank, NoEquals, NoKey, BadFormID, BadValue };

    struct CooldownLineResult {
        CooldownLineError error{CooldownLineError::Blank};
        std::string plugin;
        std::uint32_t localID{0};
        float secs{0.f};
        std::string badText;  // the token that failed (BadFormID, BadValue)
    };

    // Parses one line: "<plugin>|<local form ID> = <seconds>", "__" accepted in place of "|", ';' or '#' comments.
    [[nodiscard]] CooldownLineResult ParseCooldownLine(std::string_view line);

    // Per-spell cooldowns from SKSE/Plugins/IntegratedMagics/SpellCooldowns.txt, read once at kDataLoaded.
    // The plugin never writes the file (spec 012, research R6).
    class SpellCooldownFile {
    public:
        static SpellCooldownFile& Get();

        void Load();
        [[nodiscard]] std::optional<float> Find(RE::FormID id) const;
        [[nodiscard]] static std::filesystem::path Path();

    private:
        SpellCooldownFile() = default;

        std::unordered_map<RE::FormID, float> _byForm;
    };
}
