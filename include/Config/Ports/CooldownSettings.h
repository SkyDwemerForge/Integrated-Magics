#pragma once

#include "Shared/SpellCooldownLimits.h"
#include "Shared/SpellLevel.h"
#include "Shared/SpellType.h"

namespace RE {
    class MagicItem;
}

namespace IntegratedMagic::Config {

    // Spell cooldown values (spec 012, research R5).
    class ICooldownSettings {
    public:
        virtual ~ICooldownSettings() = default;

        // The table cell of a cast type and level; 0 for a type with no spell cooldown.
        [[nodiscard]] virtual float SpellCooldownSecs(SpellType type, SpellLevel level) const = 0;
        // The cooldown file entry for the spell, else its table cell, else 0 (power, shout, unknown form).
        [[nodiscard]] virtual CooldownValue ResolveCooldown(const RE::MagicItem* spell) const = 0;
    };
}
