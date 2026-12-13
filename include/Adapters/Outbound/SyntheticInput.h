#pragma once

#include "Adapters/Outbound/AttackDelivery.h"
#include "PCH.h"
#include "Shared/Hand.h"

namespace IntegratedMagic::detail {
    constexpr std::uint32_t kRightAttackMouseId = 0;
    constexpr std::uint32_t kLeftAttackMouseId = 1;

    const RE::BSFixedString& RightAttackEvent();
    const RE::BSFixedString& LeftAttackEvent();

    void EnqueueRetainedEvent(RE::INPUT_DEVICE dev, std::uint32_t idCode, const RE::BSFixedString& userEvent,
                              float value, float heldSecs);

    // Walks the direct-action queue (attacks through AttackDelivery, shouts), then prepends the retained events.
    // `menuBlocked` is the poll's menu block (spec 020, research R2).
    RE::InputEvent* FlushSyntheticInput(RE::InputEvent* head, bool menuBlocked);

    // Game load or new game (spec 020, research R6): drops the queued attack presses and held repeats. Queued releases
    // stay, so a press already delivered is still released (contract G8).
    void DropQueuedAttacks();

    // Queues an attack input for the next poll, in order with the shout inputs (spec 020, research R1). Every plugin
    // attack input goes through here and is handed to the game by AttackDelivery (contract G1).
    void DispatchAttack(Hand hand, float value, float heldSecs, AttackDelivery::AttackOrigin origin);
    void DispatchShout(float value, float heldSecs);
}