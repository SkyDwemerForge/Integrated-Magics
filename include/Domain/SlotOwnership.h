#pragma once

#include "PCH.h"
#include "Shared/KnownForms.h"

namespace IntegratedMagic {

    enum class OwnershipKind { Spell, Shout, Power };

    [[nodiscard]] const char* ToString(OwnershipKind kind);

    // Whether the character has everything a slot holds (spec 018, data-model section 2).
    struct SlotOwnership {
        bool assigned = false;  // at least one form of the slot resolves
        bool owned = true;      // every assigned form is owned; true when nothing is assigned
        RE::FormID missingID = 0;
        OwnershipKind kind = OwnershipKind::Spell;
        OwnershipReason reason = OwnershipReason::Owned;
    };

    [[nodiscard]] SlotOwnership ComputeSlotOwnership(int slot);
}
