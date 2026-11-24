#pragma once
#include "PCH.h"
#include "Shared/Hand.h"
#include "Shared/StateExitResult.h"

namespace Application {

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
        void NotifyMenuOpen(std::string_view menuName) const;
        void OnConfigChanged() const;
        void NotifyForeignEquip() const;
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

    private:
        SpellSystemController() = default;
        void DispatchSlotEvents() const;
        void HandleExitAllResult(IntegratedMagic::StateExitResult result) const;
        void ExecuteRestoreSnapshotPlan(const IntegratedMagic::RestoreSnapshotPlan& plan) const;
        void HandleForceExitResult(IntegratedMagic::StateExitResult result) const;
        // Exits requested by the input layer: the transform-shout forced exit and the hand-button gate cancel
        // (spec 005, R6).
        void ConsumeInputExitRequests() const;
        // Synthetic press for a hand; first releases any attack/block button the game sees held by the player
        // (spec 005, R5).
        void DispatchAttackPress(IntegratedMagic::Hand hand) const;
        // Spell cooldowns (spec 012, R2, R7): the clock, the concentration stream watches and the patch-off clear.
        void UpdateSpellCooldowns(float dt) const;
        void NoteSpellRelease(IntegratedMagic::Hand hand, RE::MagicItem* spell,
                              RE::MagicSystem::CastingType type) const;
    };

}