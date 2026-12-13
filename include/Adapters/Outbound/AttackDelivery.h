#pragma once
#include <cstdint>
#include <span>
#include <string_view>

#include "Adapters/Inbound/Observation.h"
#include "PCH.h"
#include "Shared/CastSignals.h"
#include "Shared/Hand.h"

// The attack inputs the plugin hands to the game's attack/block handler, and what became of them
// (specs/020-auto-attack-rework/data-model.md §1-§3, contracts/attack-pipeline.md G1-G3).
namespace IntegratedMagic::AttackDelivery {

    // Shared with the domain (Shared/CastSignals.h).
    using IntegratedMagic::AttackOutcome;
    using IntegratedMagic::AttackPhase;
    using IntegratedMagic::NotDeliveredReason;
    using IntegratedMagic::ReasonName;

    // Trace only: which producer sent the command (data-model §1 mapping).
    enum class AttackOrigin : std::uint8_t { Start, Retry, Hold, Restart, Stop, Exit, Takeover };

    struct DeliveryOutcome {
        bool delivered = false;
        NotDeliveredReason reason = NotDeliveredReason::None;
    };

    struct AttackCommand {
        // Session counter, never 0 (0 = no command).
        std::uint32_t id = 0;
        // Right = "Right Attack/Block" (mouse 0), Left = "Left Attack/Block" (mouse 1).
        Hand hand = Hand::Right;
        AttackPhase phase = AttackPhase::Press;
        AttackOrigin origin = AttackOrigin::Start;
        // Value the producer asked for (1 = down, 0 = up) and its held time.
        float value = 1.0f;
        float heldSecs = 0.0f;
        // Frame clock at enqueue and at delivery.
        std::uint64_t enqueuedFrame = 0;
        std::uint64_t frame = 0;
        DeliveryOutcome delivery;
        // Filled inside the delivery (in-scope) or late (linked-late).
        Observe::ActionResult action;
    };

    // Builds a command with a new id. Phase: value 0 -> Release; value 1 and held 0 -> Press (except origin Hold);
    // otherwise Hold.
    [[nodiscard]] AttackCommand MakeCommand(Hand hand, float value, float heldSecs, AttackOrigin origin) noexcept;

    // Once per input poll, before the SyntheticInput queue is walked. `menuBlocked` is the poll's menu block
    // (research R2). Closes finished held-repeat runs, then delivers each hand's owed release first (research R6).
    void BeginDelivery(bool menuBlocked);

    // Checks (research R2, contract G2), then hands one command to the attack/block handler inside a DeliveryScope
    // (G3) with the hand's reusable event (R3). Fills frame, delivery and, when the game ran the expected action inside
    // the delivery, action. A release not delivered becomes the hand's owed release; while one is owed, the hand's
    // other commands are not delivered (its reason). Returns whether it was delivered.
    bool Deliver(AttackCommand& cmd);

    // Links the frame's observations to delivered commands still waiting for their action (research R5, revised): a
    // press's action normally runs after the delivery, in the player's update. Then closes, as "action none", every
    // record delivered before the previous frame.
    void OnObservations(std::span<const Observe::Observation> observations);

    // Outcomes for the domain since the last ClearOutcomes: presses and held repeats not delivered, and press or held
    // repeat actions (inside the delivery, linked late, or none).
    [[nodiscard]] std::span<const AttackOutcome> Outcomes() noexcept;
    void ClearOutcomes() noexcept;

    // Game load or new game: drops every record and outcome; owed releases stay (research R6).
    void OnGameLoad();

    // True while a command waits for its action or the plugin holds a hand's button.
    [[nodiscard]] bool HasCommandsWaitingForAction() noexcept;

    [[nodiscard]] constexpr std::string_view HandName(Hand hand) noexcept { return hand == Hand::Left ? "L" : "R"; }

    [[nodiscard]] constexpr std::string_view PhaseName(AttackPhase phase) noexcept {
        switch (phase) {
            case AttackPhase::Hold:
                return "Hold";
            case AttackPhase::Release:
                return "Release";
            case AttackPhase::Press:
            default:
                return "Press";
        }
    }

    [[nodiscard]] constexpr std::string_view OriginName(AttackOrigin origin) noexcept {
        switch (origin) {
            case AttackOrigin::Retry:
                return "Retry";
            case AttackOrigin::Hold:
                return "Hold";
            case AttackOrigin::Restart:
                return "Restart";
            case AttackOrigin::Stop:
                return "Stop";
            case AttackOrigin::Exit:
                return "Exit";
            case AttackOrigin::Takeover:
                return "Takeover";
            case AttackOrigin::Start:
            default:
                return "Start";
        }
    }

}
