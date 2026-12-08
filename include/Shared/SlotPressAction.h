#pragma once

#include <optional>
#include <vector>

#include "PCH.h"
#include "Shared/DispatchIntents.h"
#include "Shared/Hand.h"
#include "Shared/RestoreSnapshotPlan.h"
#include "Shared/SlotPressResult.h"

namespace IntegratedMagic {

    struct EquipIntent {
        RE::SpellItem* spell{nullptr};
        Hand hand{Hand::Right};
    };

    struct SlotPressAction {
        SlotPressResult result{SlotPressResult::None};

        std::vector<EquipIntent> spellsToEquip;
        RE::TESForm* shoutToEquip{nullptr};
        bool startShoutDispatch{false};
        bool skipAnim{false};
        bool fullEquipAnim{false};  // spec 019: hands drawn, two-spell slot: instant-equip variable off, no skip

        std::optional<StopDispatchIntent> leftAttack;
        std::optional<StopDispatchIntent> rightAttack;
        std::optional<StopDispatchIntent> shout;

        std::optional<RestoreSnapshotPlan> restorePlan;
        bool finalizeAfterController{false};
        bool resetShoutAfterController{false};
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