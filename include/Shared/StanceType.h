#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace IntegratedMagic {

    // The 19 auto-switch conditions of a preset (spec 022, data-model §9): 8 weapon stances, the same 8 while
    // sneaking (base + 8), weapons sheathed, werewolf, vampire lord. No game types: detection is in
    // Application/StanceDetector.
    enum class StanceCondition : std::uint8_t {
        Fist = 0,
        DualWield = 1,
        SwordShield = 2,
        SpellSword = 3,
        DualSpell = 4,
        Bow = 5,
        TwoHanded = 6,
        Staff = 7,
        FistSneak = 8,
        DualWieldSneak = 9,
        SwordShieldSneak = 10,
        SpellSwordSneak = 11,
        DualSpellSneak = 12,
        BowSneak = 13,
        TwoHandedSneak = 14,
        StaffSneak = 15,
        Sheathed = 16,
        Werewolf = 17,
        VampireLord = 18,
    };

    inline constexpr std::size_t kStanceCount = 19;
    inline constexpr std::uint8_t kSneakOffset = 8;

    // The preset file names (config-files.md §5), indexed by the enum value.
    inline constexpr std::array<std::string_view, kStanceCount> kStanceNames{
        "Fist",          "DualWield",      "SwordShield",      "SpellSword",      "DualSpell",
        "Bow",           "TwoHanded",      "Staff",            "FistSneak",       "DualWieldSneak",
        "SwordShieldSneak", "SpellSwordSneak", "DualSpellSneak", "BowSneak",       "TwoHandedSneak",
        "StaffSneak",    "Sheathed",       "Werewolf",         "VampireLord"};

    [[nodiscard]] constexpr bool IsSneakCondition(StanceCondition c) noexcept {
        const auto v = static_cast<std::uint8_t>(c);
        return v >= kSneakOffset && v < 2 * kSneakOffset;
    }

    // The weapon stance without sneaking; Sheathed, Werewolf and VampireLord are returned as they are.
    [[nodiscard]] constexpr StanceCondition ToBaseStance(StanceCondition c) noexcept {
        if (!IsSneakCondition(c)) return c;
        return static_cast<StanceCondition>(static_cast<std::uint8_t>(c) - kSneakOffset);
    }

    // A weapon stance (0-7) while sneaking; other conditions are returned as they are.
    [[nodiscard]] constexpr StanceCondition WithSneak(StanceCondition base) noexcept {
        const auto v = static_cast<std::uint8_t>(base);
        if (v >= kSneakOffset) return base;
        return static_cast<StanceCondition>(v + kSneakOffset);
    }

    [[nodiscard]] constexpr std::string_view ToString(StanceCondition c) noexcept {
        const auto v = static_cast<std::size_t>(c);
        return v < kStanceCount ? kStanceNames[v] : std::string_view{};
    }

    // Exact names of §5, any case.
    [[nodiscard]] inline std::optional<StanceCondition> StanceFromString(std::string_view s) noexcept {
        for (std::size_t i = 0; i < kStanceCount; ++i) {
            const auto name = kStanceNames[i];
            if (name.size() != s.size()) continue;
            bool same = true;
            for (std::size_t k = 0; k < s.size() && same; ++k) {
                auto a = s[k];
                auto b = name[k];
                if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
                if (b >= 'A' && b <= 'Z') b = static_cast<char>(b - 'A' + 'a');
                same = a == b;
            }
            if (same) return static_cast<StanceCondition>(i);
        }
        return std::nullopt;
    }
}
