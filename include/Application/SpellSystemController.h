#pragma once
#include <cstdint>
#include <optional>
#include <string_view>

#include "Adapters/Outbound/AttackDelivery.h"
#include "PCH.h"
#include "Shared/Hand.h"
#include "Shared/OwedHandGear.h"
#include "Shared/SlotEquipPlan.h"
#include "Shared/StateExitResult.h"

namespace Application {

    // Separate shout cooldowns (spec 013, data-model section 4): why the store was cleared or will be seeded.
    enum class ShoutSyncReason : std::uint8_t { PatchOn, Load, NewGame, PatchOff };

    [[nodiscard]] constexpr std::string_view ToString(ShoutSyncReason r) noexcept {
        switch (r) {
            case ShoutSyncReason::PatchOn:
                return "patch on";
            case ShoutSyncReason::Load:
                return "load";
            case ShoutSyncReason::NewGame:
                return "new game";
            case ShoutSyncReason::PatchOff:
                return "patch off";
        }
        return "?";
    }

    class SpellSystemController {
    public:
        struct ActiveSlotContents {
            RE::FormID leftSpell{0};
            RE::FormID rightSpell{0};
            RE::FormID shout{0};
        };

        static SpellSystemController& Get();

        void OnFrame(float dt, bool inputBlocked) const;
        void NotifyAnimEvent(std::string_view tag) const;
        void NotifyPlayerDeath() const;
        void NotifyLoadGame() const;
        // Spec 020 (US2): hands the attack outcomes AttackDelivery collected to the domain and runs the forced exit a
        // refused start returns. Called by the poll thunk right after the delivery, and by OnFrame after the drain.
        void OnDeliveryOutcomes() const;
        void NotifyMenuOpen(std::string_view menuName) const;
        void OnConfigChanged() const;
        void NotifyForeignEquip() const;
        // Spec 017 (R10): the active slot's summoned bound weapon was unequipped by the game.
        void NotifyBoundWeaponDismissed(RE::FormID weapon) const;
        [[nodiscard]] bool IsSpellSystemActive() const;
        [[nodiscard]] int ActiveSlot() const;
        [[nodiscard]] bool IsInSlotSetup() const;
        [[nodiscard]] bool IsShoutActive() const;
        [[nodiscard]] ActiveSlotContents GetActiveSlotContents() const;
        void ConsumeForceExitResult(IntegratedMagic::StateExitResult result) const;
        void NotifyUnexpectedUnequip(RE::TESBoundObject* base) const;
        void OnCastStarted(RE::MagicSystem::CastingSource src, RE::MagicItem* spell,
                           RE::MagicSystem::CastingType type) const;
        void OnCastInterrupted(RE::MagicSystem::CastingSource src, RE::MagicItem* spell, bool depleteEnergy) const;
        // Spell cooldowns (spec 012): drops the stream watches and every running cooldown (load, new game, patch off).
        void ClearSpellCooldowns(std::string_view reason) const;
        // Separate shout cooldowns (spec 013, R7): drops every running shout cooldown; the next unpaused frame seeds
        // from the game's timer (load, new game, patch off).
        void ClearShoutCooldowns(ShoutSyncReason reason) const;
        // Ends the active session through the forced exit, gear restored (spec 022: a preset import waits for it).
        void ForceExitSession() const;
        // Ends the session with nothing given back: the game it belongs to is over (load, new game, main menu).
        void DropSession() const;
        // A loaded save was made while a slot was active: its gear goes back on the first frame in the game. nullopt
        // drops what an earlier load queued.
        void QueueGearAfterLoad(std::optional<IntegratedMagic::OwedHandGear> gear) const;

    private:
        SpellSystemController() = default;
        void DispatchSlotEvents() const;
        // Puts a slot's spells in the hands, then presses the hands OnEquipComplete returns.
        void ExecuteSlotEquip(const IntegratedMagic::SlotEquipPlan& plan) const;
        void RestoreGearAfterLoad() const;
        void HandleExitAllResult(IntegratedMagic::StateExitResult result) const;
        void ExecuteRestoreSnapshotPlan(const IntegratedMagic::RestoreSnapshotPlan& plan) const;
        void HandleForceExitResult(IntegratedMagic::StateExitResult result) const;
        // Exits requested by the input layer: the transform-shout forced exit and the hand-button gate cancel
        // (spec 005, R6).
        void ConsumeInputExitRequests() const;
        // Synthetic press for a hand; first releases any attack/block button the game sees held by the player
        // (spec 005, R5).
        void DispatchAttackPress(IntegratedMagic::Hand hand,
                                 IntegratedMagic::AttackDelivery::AttackOrigin origin) const;
        // Spec 020 (research R13): the release build records the player's observations only while a hand is
        // plugin-cast or a command waits for its action.
        void UpdateObservationFilter() const;
        // Spell cooldowns (spec 012, R2, R7): the clock, the concentration stream watches and the patch-off clear.
        void UpdateSpellCooldowns(float dt) const;
        void NoteSpellRelease(IntegratedMagic::Hand hand, RE::MagicItem* spell,
                              RE::MagicSystem::CastingType type) const;
        // Separate shout cooldowns (spec 013, R1-R4, R7): the on/off edges, the seed, the detection of a shout use and
        // the clock. First in OnFrame.
        void UpdateShoutCooldowns(float dt) const;
        // Writes the voice slot's own time into the game's single timer (R4). std::nullopt reads the voice slot from
        // the game (end of OnFrame); a value is what the plugin just left there (nullptr = empty).
        void WriteVoiceTimer(std::optional<RE::TESForm*> voice) const;
    };

}