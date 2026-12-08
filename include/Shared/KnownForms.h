#pragma once

#include "PCH.h"

namespace IntegratedMagic {

    // Why the character can or cannot use a spell, power or shout (spec 018, data-model section 1).
    enum class OwnershipReason { Owned, NotKnown, NoFirstWord, WordNotLearned, WordNotUnlocked };

    [[nodiscard]] const char* ToString(OwnershipReason reason);

    // A spell or power: the actor has it, or its base or race lists it (spec 018, research R2).
    [[nodiscard]] OwnershipReason PlayerHasSpell(const RE::PlayerCharacter* player, const RE::SpellItem* spell);

    // A shout: the character has it and its first word is learned and unlocked (spec 018, research R3).
    [[nodiscard]] OwnershipReason PlayerCanUseShout(const RE::PlayerCharacter* player, const RE::TESShout* shout);
}
