#pragma once

#include <cstddef>
#include <cstdint>

namespace IntegratedMagic {

    // The game's skill level of a spell, from the minimum skill of its costliest effect (spec 012, research R3).
    enum class SpellLevel : std::uint8_t { Novice = 0, Apprentice, Adept, Expert, Master };

    inline constexpr std::size_t kSpellLevelCount = 5;

    // Below 25 Novice, 25-49 Apprentice, 50-74 Adept, 75-99 Expert, 100 and above Master.
    [[nodiscard]] constexpr SpellLevel SpellLevelFromMinimumSkill(int skill) {
        if (skill < 25) return SpellLevel::Novice;
        if (skill < 50) return SpellLevel::Apprentice;
        if (skill < 75) return SpellLevel::Adept;
        if (skill < 100) return SpellLevel::Expert;
        return SpellLevel::Master;
    }

    // Also the suffix of the [SpellCooldowns] INI keys.
    [[nodiscard]] constexpr const char* SpellLevelName(SpellLevel level) {
        switch (level) {
            case SpellLevel::Novice:
                return "Novice";
            case SpellLevel::Apprentice:
                return "Apprentice";
            case SpellLevel::Adept:
                return "Adept";
            case SpellLevel::Expert:
                return "Expert";
            case SpellLevel::Master:
                return "Master";
        }
        return "Novice";
    }
}
