#pragma once

#include <optional>

#include "PCH.h"
#include "Shared/DispatchIntents.h"
#include "Shared/Hand.h"
#include "Shared/RestoreSnapshotPlan.h"
#include "Shared/SlotEquipPlan.h"
#include "Shared/StateExitResult.h"

namespace IntegratedMagic {

    struct SpellFiredResult {
        struct StopHandDispatchIntent {
            Hand hand{Hand::Right};
            float heldSecs{-1.f};
        };

        std::optional<StopHandDispatchIntent> leftAttack;
        std::optional<StopHandDispatchIntent> rightAttack;
        bool finalizeLeft{false};
        bool finalizeRight{false};
        float magickaToDrain{0.f};  // Skip Channeling: skipped charge cost the controller must drain now
    };

    struct PumpCastPhaseResult {
        bool startAttack{false};
        // Spec 020: the press of a retry (origin Retry in the trace).
        bool retryAttack{false};
        bool forceChargeComplete{false};  // single hand: controller must complete this hand's charge now
        bool chargeSkipEligible{false};   // dual cast: hand is eligible; PumpAutomatic pairs both hands
        std::optional<StopDispatchIntent> stopAttack;
    };

    struct PumpResult {
        struct AttackEvent {
            Hand hand{Hand::Right};
            float power{0.f};
            float secsHeld{0.f};
        };

        struct ShoutEvent {
            float power{0.f};
            float secsHeld{0.f};
        };

        std::optional<AttackEvent> leftAttack;
        std::optional<AttackEvent> rightAttack;
        std::optional<ShoutEvent> shout;
    };

    using DisableHandResult = SingleHandStopResult;
    using PrepareOverwriteResult = DualHandStopResult;

    struct CastInterruptResult {
        float finishedLeft{-1.f};
        float finishedRight{-1.f};
    };

    struct PumpAutomaticResult {
        bool startLeftAttack{false};
        bool startRightAttack{false};
        // Spec 020 (data-model §6): the press of a retry, sent with origin Retry so the trace tells it from a first
        // press.
        bool retryLeftAttack{false};
        bool retryRightAttack{false};
        bool forceChargeLeft{false};
        bool forceChargeRight{false};

        std::optional<StopDispatchIntent> stopLeftAttack;
        std::optional<StopDispatchIntent> stopRightAttack;
        std::optional<StopDispatchIntent> stopShout;

        std::optional<RestoreSnapshotPlan> restorePlan;

        bool finalizeAfterExecution{false};
        bool resetShoutAfterExecution{false};

        // Spec 019: the hands are drawn; the controller equips this right spell (skip equip animation), then runs
        // OnEquipComplete and presses the hands it returns, together.
        RE::SpellItem* equipDeferredRight{nullptr};

        // The hands are settled after a two-handed weapon left them: the controller equips these spells, runs
        // OnEquipComplete and presses the hands it returns.
        std::optional<SlotEquipPlan> equipSlot;
    };

    // Spec 020 (data-model §6): a retry releases the hand now (origin Restart); its press goes on the next frame.
    struct CastSignalResult {
        bool releaseLeft{false};
        bool releaseRight{false};
        std::optional<StateExitResult> exit;
    };

    // The hands OnEquipComplete started: the controller presses them in the same frame (Constitution IV).
    struct EquipCompleteResult {
        bool dispatchLeft{false};
        bool dispatchRight{false};
    };

}
