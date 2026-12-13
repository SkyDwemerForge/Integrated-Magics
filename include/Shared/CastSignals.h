#pragma once
#include <cstdint>
#include <optional>
#include <string_view>

#include "Shared/Hand.h"

// What the Application layer hands to the domain about the plugin's attack inputs (spec 020, data-model §4). No game
// types (Constitution I).
namespace IntegratedMagic {

    enum class AttackPhase : std::uint8_t { Press, Hold, Release };

    // Why a command was not handed to the game (research R2, in check order).
    enum class NotDeliveredReason : std::uint8_t {
        None,
        HandlerUnavailable,
        HandlerDisabled,
        FightingDisabled,
        Menu,
        Paused,
        CannotProcess,
    };

    // Delivered; not delivered and the slot ends (FR-016a); not delivered while a menu or the pause holds the game.
    enum class DeliveryClass : std::uint8_t { Delivered, NotDeliveredPermanent, NotDeliveredPaused };

    // The action the game ran for the command: none attempted, refused, accepted.
    enum class OutcomeAction : std::uint8_t { None, Refused, Accepted };

    struct AttackOutcome {
        std::uint32_t commandId = 0;
        // Frame of the delivery (the plugin's frame clock), for the trace.
        std::uint64_t frame = 0;
        Hand hand = Hand::Right;
        AttackPhase phase = AttackPhase::Press;
        DeliveryClass delivery = DeliveryClass::Delivered;
        NotDeliveredReason reason = NotDeliveredReason::None;
        OutcomeAction action = OutcomeAction::None;
        // The action is the kind the hand's press expects (research R5): the hand's attack, power attack, or a dual
        // attack.
        bool expectedAction = false;
    };

    // A change of the game's state that may free a refused start (research R10, data-model §4). Built once per frame by
    // CastSignalTracker.
    enum class CastSignalKind : std::uint8_t {
        ClipEnd,
        Annotation,
        GraphNotify,
        WeaponState,
        Caster,
        EquipEnd,
        GameHoldEnd,
        Interrupt,
        MenuClosed,
    };

    struct CastSignal {
        CastSignalKind kind = CastSignalKind::ClipEnd;
        // Caster and Interrupt: the hand they belong to.
        std::optional<Hand> hand;
        // The signal ends the game's own equip: the end of an *Equip*.hkx clip, the Magic_Equip_Out annotation, or
        // EquipEnd (research R10, revised decision).
        bool equip = false;
    };

    [[nodiscard]] constexpr std::string_view ToString(CastSignalKind kind) noexcept {
        switch (kind) {
            case CastSignalKind::ClipEnd:
                return "clip-end";
            case CastSignalKind::Annotation:
                return "anno";
            case CastSignalKind::GraphNotify:
                return "notify";
            case CastSignalKind::WeaponState:
                return "weapon-state";
            case CastSignalKind::Caster:
                return "caster";
            case CastSignalKind::EquipEnd:
                return "equip-end";
            case CastSignalKind::GameHoldEnd:
                return "game-hold-end";
            case CastSignalKind::Interrupt:
                return "interrupt";
            case CastSignalKind::MenuClosed:
                return "menu-closed";
            default:
                return "?";
        }
    }

    [[nodiscard]] constexpr DeliveryClass ClassOf(NotDeliveredReason reason) noexcept {
        switch (reason) {
            case NotDeliveredReason::None:
                return DeliveryClass::Delivered;
            case NotDeliveredReason::Menu:
            case NotDeliveredReason::Paused:
                return DeliveryClass::NotDeliveredPaused;
            default:
                return DeliveryClass::NotDeliveredPermanent;
        }
    }

    [[nodiscard]] constexpr std::string_view ReasonName(NotDeliveredReason reason) noexcept {
        switch (reason) {
            case NotDeliveredReason::HandlerUnavailable:
                return "handler-unavailable";
            case NotDeliveredReason::HandlerDisabled:
                return "handler-disabled";
            case NotDeliveredReason::FightingDisabled:
                return "fighting-disabled";
            case NotDeliveredReason::Menu:
                return "menu";
            case NotDeliveredReason::Paused:
                return "paused";
            case NotDeliveredReason::CannotProcess:
                return "cannot-process";
            case NotDeliveredReason::None:
            default:
                return "-";
        }
    }

}
