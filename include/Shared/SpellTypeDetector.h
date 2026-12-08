#pragma once

#include "PCH.h"
#include "Shared/SpellLevel.h"
#include "Shared/SpellType.h"

namespace IntegratedMagic {
    [[nodiscard]] SpellType DetectSpellType(const RE::TESForm* form);
    // The skill level of the spell's costliest effect; Novice when there is none (spec 012, research R3).
    [[nodiscard]] SpellLevel DetectSpellLevel(const RE::MagicItem* spell);
    // True when `weapon` is the weapon a bound weapon effect of `spell` summons (spec 017, research R11).
    [[nodiscard]] bool SummonsWeapon(const RE::MagicItem* spell, RE::FormID weapon);
}
