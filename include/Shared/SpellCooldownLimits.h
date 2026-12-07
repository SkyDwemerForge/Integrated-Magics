#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

#include "Shared/SpellLevel.h"
#include "Shared/SpellType.h"

namespace IntegratedMagic {

    // Spell cooldown values, in seconds (spec 012, FR-006).
    inline constexpr float kMaxSpellCooldownSecs = 600.f;
    inline constexpr float kSpellCooldownStepSecs = 0.5f;

    // Rows of the cooldown table: Concentration, Cast, Bound weapon.
    inline constexpr std::size_t kCooldownTypeCount = 3;

    // Default table, in seconds: rows by CooldownTypeIndex, columns Novice .. Master. Used for a missing INI key.
    // Bound weapons last long, so they start high and grow 10% per level (rounded to 0.5).
    inline constexpr std::array<std::array<float, kSpellLevelCount>, kCooldownTypeCount> kDefaultSpellCooldownSecs{{
        {1.f, 3.f, 6.f, 10.f, 15.f},      // Concentration
        {3.f, 6.f, 10.f, 15.f, 30.f},     // Cast
        {30.f, 33.f, 36.5f, 40.f, 44.f},  // Bound
    }};

    // The table row of a spell type, or -1 for a type with no spell cooldown (power, shout, unknown).
    [[nodiscard]] constexpr int CooldownTypeIndex(SpellType t) {
        switch (t) {
            case SpellType::Concentration:
                return 0;
            case SpellType::Cast:
                return 1;
            case SpellType::Bound:
                return 2;
            default:
                return -1;
        }
    }

    // Also the prefix of the [SpellCooldowns] INI keys.
    [[nodiscard]] constexpr const char* CooldownTypeName(int index) {
        switch (index) {
            case 0:
                return "Concentration";
            case 1:
                return "Cast";
            case 2:
                return "Bound";
            default:
                return "Unknown";
        }
    }

    // Table values: clamped to 0-600 and rounded to the nearest 0.5.
    [[nodiscard]] inline float NormalizeSpellCooldownSecs(float s) {
        if (std::isnan(s)) return 0.f;
        s = std::clamp(s, 0.f, kMaxSpellCooldownSecs);
        return std::round(s / kSpellCooldownStepSecs) * kSpellCooldownStepSecs;
    }

    // File values: clamped to 0-600, any decimal kept.
    [[nodiscard]] inline float ClampSpellCooldownSecs(float s) {
        if (std::isnan(s)) return 0.f;
        return std::clamp(s, 0.f, kMaxSpellCooldownSecs);
    }

    // Spec 015: a slot with a spell in each hand (two different spells, or the same one dual cast) waits for the longer
    // spell plus half of the other. The inputs are
    // already clamped to 0-600 s, so the result is at most 900 s and needs no clamp.
    inline constexpr float kTwoSpellSlotBonusFraction = 0.5f;

    [[nodiscard]] constexpr float TwoSpellSlotCooldownSecs(float a, float b) {
        return std::max(a, b) + kTwoSpellSlotBonusFraction * std::min(a, b);
    }

    // A resolved cooldown: its length and where it came from (for the logs).
    struct CooldownValue {
        float secs{0.f};
        bool fromFile{false};
        SpellType type{SpellType::Unknown};
        SpellLevel level{SpellLevel::Novice};
    };
}
