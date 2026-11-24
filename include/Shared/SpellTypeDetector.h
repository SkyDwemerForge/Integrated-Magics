#pragma once

#include "PCH.h"
#include "Shared/SpellLevel.h"
#include "Shared/SpellType.h"

namespace IntegratedMagic {
    [[nodiscard]] SpellType DetectSpellType(const RE::TESForm* form);
    // The skill level of the spell's costliest effect; Novice when there is none (spec 012, research R3).
    [[nodiscard]] SpellLevel DetectSpellLevel(const RE::MagicItem* spell);
}
