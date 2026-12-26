#pragma once

#include <vector>

#include "PCH.h"
#include "Shared/Hand.h"

namespace IntegratedMagic {

    struct EquipIntent {
        RE::SpellItem* spell{nullptr};
        Hand hand{Hand::Right};
    };

    // How the controller puts a slot's spells in the hands (SpellSystemController::ExecuteSlotEquip). Sent with the
    // slot press, or later by PumpAutomatic when a two-handed weapon had to leave the hands first.
    struct SlotEquipPlan {
        std::vector<EquipIntent> spellsToEquip;
        bool skipAnim{false};
        bool fullEquipAnim{false};  // spec 019: hands drawn, two-spell slot: instant-equip variable off, no skip
        bool needsSkipEquipVars{false};
        // The controller raises the hands (DrawWeaponMagicHands) after the instant variable. Set only when
        // needsSkipEquipVars is true: the slot equips a right-hand spell (spec 019).
        bool raiseHands{false};
        // The right hand's spell the controller unequips first, before the draw and the equips: a left-only slot
        // activated sheathed while the right hand holds a spell. Taken from the snapshot, because a sheathed caster
        // has no current spell. The right hand is marked dirty, so the restore re-equips it (spec 019).
        RE::SpellItem* clearRightSpell{nullptr};
        // Two-spell slot activated sheathed: the controller raises the hands after the equips (only the left spell is
        // equipped now), so the game draws as for an empty right hand. The right spell is deferred (spec 019).
        bool raiseHandsAfterEquip{false};
    };

}
