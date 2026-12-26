#pragma once

#include <optional>

#include "PCH.h"
#include "Shared/DispatchIntents.h"
#include "Shared/Hand.h"
#include "Shared/RestoreSnapshotPlan.h"
#include "Shared/SlotEquipPlan.h"
#include "Shared/SlotPressResult.h"

namespace IntegratedMagic {

    struct SlotPressAction {
        SlotPressResult result{SlotPressResult::None};

        SlotEquipPlan equip;
        // A two-handed weapon the controller unequips now; the slot's spells follow once the hands are settled
        // (PumpAutomaticResult::equipSlot), and `equip` is empty.
        RE::TESObjectWEAP* removeTwoHanded{nullptr};
        RE::TESForm* shoutToEquip{nullptr};
        bool startShoutDispatch{false};

        std::optional<StopDispatchIntent> leftAttack;
        std::optional<StopDispatchIntent> rightAttack;
        std::optional<StopDispatchIntent> shout;

        std::optional<RestoreSnapshotPlan> restorePlan;
        bool finalizeAfterController{false};
        bool resetShoutAfterController{false};
    };

}