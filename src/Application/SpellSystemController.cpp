#include "Application/SpellSystemController.h"

#include "Application/PresetController.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <string>
#include <utility>

#include "Adapters/Inbound/Observation.h"
#include "Adapters/Outbound/AttackDelivery.h"
#include "Adapters/Outbound/EquipSlots.h"
#include "Adapters/Outbound/MagicEquip.h"
#include "Adapters/Outbound/RestoreEquip.h"
#include "Adapters/Outbound/SyntheticInput.h"
#include "Adapters/Outbound/VoiceTimer.h"
#include "Application/CastSignalTracker.h"
#include "Application/InputController.h"
#include "Config/ConfigAdapter.h"
#include "Config/Slots.h"
#include "Domain/ShoutCooldowns.h"
#include "Domain/SlotCooldownTracker.h"
#include "Domain/SpellCooldowns.h"
#include "Domain/State.h"
#include "PCH.h"
#include "Shared/HandDiagnostics.h"
#include "Shared/InventoryUtil.h"
#include "Shared/SpellClassify.h"
#include "Shared/SpellTypeDetector.h"

namespace Application {

    namespace {
        // Producer of a plugin attack input, for the trace (spec 020, data-model §1).
        using Origin = IntegratedMagic::AttackDelivery::AttackOrigin;

        std::optional<IntegratedMagic::Hand> SourceToHand(RE::MagicSystem::CastingSource src) {
            using enum RE::MagicSystem::CastingSource;
            switch (src) {
                case kLeftHand:
                    return IntegratedMagic::Hand::Left;
                case kRightHand:
                    return IntegratedMagic::Hand::Right;
                default:
                    return std::nullopt;
            }
        }

        // Gear owed by a slot that was active when the loaded save was made; applied on the first frame in the game.
        std::optional<IntegratedMagic::OwedHandGear>& GearAfterLoad() {
            static std::optional<IntegratedMagic::OwedHandGear> gear;
            return gear;
        }

        [[maybe_unused]] const char* HandTag(IntegratedMagic::Hand h) {
            return h == IntegratedMagic::Hand::Left ? "L" : "R";
        }

        // Debug: one line whenever the hands, the game's equip queue or the one-hand items it remembers change.
        void TraceHands() {
#ifdef MAGIC_DEBUG_LOGGING
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player || !player->Is3DLoaded()) return;
            const auto idOf = [](const RE::TESForm* form) { return form ? form->GetFormID() : RE::FormID{0}; };
            const auto& remembered = player->GetInfoRuntimeData().lastOneHandItems;
            const std::array<RE::FormID, 5> now = {
                idOf(player->GetEquippedObject(true)), idOf(player->GetEquippedObject(false)), idOf(remembered[0]),
                idOf(remembered[1]), IntegratedMagic::HasQueuedEquips(player) ? 1u : 0u};
            static std::array<RE::FormID, 5> last{};
            if (now == last) return;
            last = now;
            MAGIC_DEBUG_LOG("[Hands] f={} L={:#010x} R={:#010x} remembered=[{:#010x}, {:#010x}] queued={} ws={}",
                            IntegratedMagic::Observe::FrameClock::Frame(), now[0], now[1], now[2], now[3], now[4],
                            static_cast<int>(std::to_underlying(player->AsActorState()->GetWeaponState())));
#endif
        }

        // Separate shout cooldowns (spec 013, data-model section 4): what the plugin last left in the game's single
        // voice timer. Not session state: it describes the game's timer, and is reset by ClearShoutCooldowns.
        struct VoiceSync {
            float lastWritten{-1.f};        // -1 = nothing written yet (seed pending)
            float gameEquivalentSecs{0.f};  // what the single timer would hold without the feature (R4)
            RE::FormID lastVoiceFormID{0};  // to log a target change once
            bool wasActive{false};          // the effective flag last frame (on/off edges, R7)
            ShoutSyncReason seedReason{ShoutSyncReason::PatchOn};
            // The voice form a plugin equip left in this frame, preferred by the end-of-frame write (R4).
            std::optional<RE::TESForm*> pluginVoiceThisFrame;
        };

        // Built on first use, never at DLL load (spec 010, research R7).
        VoiceSync& Sync() {
            static VoiceSync sync;
            return sync;
        }

        // A game timer above what the plugin wrote by more than this is a shout use (R2).
        constexpr float kShoutRiseSecs = 0.05f;
        constexpr float kVoiceWriteEpsilonSecs = 0.001f;

        [[maybe_unused]] RE::FormID FormIDOf(const RE::TESForm* form) { return form ? form->GetFormID() : 0; }

        // The voice slot in the [Cooldown] lines: its form ID, or "none" when empty (contract section 5).
        [[maybe_unused]] std::string VoiceLabel(RE::FormID id) {
            return id ? std::format("{:#010x}", id) : std::string{"none"};
        }
    }

    SpellSystemController& SpellSystemController::Get() {
        static SpellSystemController inst;
        return inst;
    }

    void SpellSystemController::OnFrame(float dt, bool inputBlocked) const {
        // Spec 020: the frame's observations and signals first (contract G6), then the release build filter for the
        // next ones (research R13; the debug build always records).
        auto& tracker = CastSignalTracker::Get();
        tracker.OnFrame(inputBlocked);
        // Actions the game ran after last frame's deliveries, linked late (research R5). Before the signals: a held
        // repeat that started the cast wins over a retry (research R10, revised decision).
        OnDeliveryOutcomes();
        if (!inputBlocked) {
            // Research R10: the signals block, free and send the retries of the starting hands.
            auto r = IntegratedMagic::MagicState::Get().OnCastSignals(
                tracker.Signals(), IntegratedMagic::Observe::FrameClock::Frame(), tracker.IsPlayerHeldByGame(),
                tracker.IsEquipOrDrawPlaying(), tracker.IsGameEquipRunning());
            if (r.releaseLeft)
                IntegratedMagic::detail::DispatchAttack(IntegratedMagic::Hand::Left, 0.0f, 0.1f, Origin::Restart);
            if (r.releaseRight)
                IntegratedMagic::detail::DispatchAttack(IntegratedMagic::Hand::Right, 0.0f, 0.1f, Origin::Restart);
            if (r.exit) HandleForceExitResult(std::move(*r.exit));
        }
        UpdateObservationFilter();

        UpdateSpellCooldowns(dt);
        UpdateShoutCooldowns(dt);
        ConsumeInputExitRequests();
        // Spec 022 (research R9): a queued preset applies here, after its forced exit and restore; auto-switch samples
        // the stance. Before the slot events, so a slot pressed this frame reads the new setup.
        PresetController::Get().OnFrame(dt);
        // The first frame in the loaded game, once the loading screen is gone.
        if (!inputBlocked) RestoreGearAfterLoad();
        DispatchSlotEvents();

        if (!inputBlocked) {
            const auto aaResult = IntegratedMagic::MagicState::Get().PumpAutoAttack(dt);

            if (aaResult.leftAttack) {
#ifdef MAGIC_DEBUG_LOGGING
                static float s_lastLeftDispatchLog = -2.f;
                const float leftHeld = aaResult.leftAttack->secsHeld;
                if ((leftHeld < s_lastLeftDispatchLog) || (leftHeld - s_lastLeftDispatchLog >= 1.0f)) {
                    s_lastLeftDispatchLog = leftHeld;
                    MAGIC_DEBUG_LOG("[FLOW] OnFrame: dispatching aa.leftAttack power={:.2f} held={:.3f}",
                                    aaResult.leftAttack->power, leftHeld);
                }
#endif
                IntegratedMagic::detail::DispatchAttack(aaResult.leftAttack->hand, aaResult.leftAttack->power,
                                                        aaResult.leftAttack->secsHeld, Origin::Hold);
            }
            if (aaResult.rightAttack) {
#ifdef MAGIC_DEBUG_LOGGING
                static float s_lastRightDispatchLog = -2.f;
                const float rightHeld = aaResult.rightAttack->secsHeld;
                if ((rightHeld < s_lastRightDispatchLog) || (rightHeld - s_lastRightDispatchLog >= 1.0f)) {
                    s_lastRightDispatchLog = rightHeld;
                    MAGIC_DEBUG_LOG("[FLOW] OnFrame: dispatching aa.rightAttack power={:.2f} held={:.3f}",
                                    aaResult.rightAttack->power, rightHeld);
                }
#endif
                IntegratedMagic::detail::DispatchAttack(aaResult.rightAttack->hand, aaResult.rightAttack->power,
                                                        aaResult.rightAttack->secsHeld, Origin::Hold);
            }

            if (aaResult.shout) {
                MAGIC_DEBUG_LOG("[FLOW] OnFrame: dispatching aa.shout power={:.2f} held={:.3f}", aaResult.shout->power,
                                aaResult.shout->secsHeld);
                IntegratedMagic::detail::DispatchShout(aaResult.shout->power, aaResult.shout->secsHeld);
            }

            const auto autoResult = IntegratedMagic::MagicState::Get().PumpAutomatic(dt);

            if (autoResult.equipSlot) ExecuteSlotEquip(*autoResult.equipSlot);

            // Spec 019: the hands are drawn; equip the deferred right spell without its equip animation, then press
            // the hands OnEquipComplete returns, in the same frame (Constitution IV).
            if (autoResult.equipDeferredRight) {
                if (auto* pc = RE::PlayerCharacter::GetSingleton()) {
                    IntegratedMagic::MagicAction::EquipSpellInHand(pc, autoResult.equipDeferredRight,
                                                                   IntegratedMagic::Hand::Right, true);
                    const auto eqResult = IntegratedMagic::MagicState::Get().OnEquipComplete();
                    MAGIC_DEBUG_LOG("[SpellSystem] DeferredRight: equipped -> dispatchL={} dispatchR={}",
                                    eqResult.dispatchLeft, eqResult.dispatchRight);
                    if (eqResult.dispatchLeft) DispatchAttackPress(IntegratedMagic::Hand::Left, Origin::Start);
                    if (eqResult.dispatchRight) DispatchAttackPress(IntegratedMagic::Hand::Right, Origin::Start);
                }
            }

            if (autoResult.forceChargeLeft || autoResult.forceChargeRight) {
                if (auto* pc = RE::PlayerCharacter::GetSingleton()) {
                    if (autoResult.forceChargeLeft)
                        IntegratedMagic::MagicAction::ForceChargeComplete(pc, IntegratedMagic::Hand::Left);
                    if (autoResult.forceChargeRight)
                        IntegratedMagic::MagicAction::ForceChargeComplete(pc, IntegratedMagic::Hand::Right);
                }
            }

            if (autoResult.startLeftAttack) {
                MAGIC_DEBUG_LOG("[FLOW] OnFrame: start Left (DOWN only, rising edge)");
                DispatchAttackPress(IntegratedMagic::Hand::Left, Origin::Start);
            }
            if (autoResult.startRightAttack) {
                MAGIC_DEBUG_LOG("[FLOW] OnFrame: start Right (DOWN only, rising edge)");
                DispatchAttackPress(IntegratedMagic::Hand::Right, Origin::Start);
            }
            // Spec 020: the press of a retry (its release went out on an earlier frame).
            if (autoResult.retryLeftAttack) DispatchAttackPress(IntegratedMagic::Hand::Left, Origin::Retry);
            if (autoResult.retryRightAttack) DispatchAttackPress(IntegratedMagic::Hand::Right, Origin::Retry);

            if (autoResult.stopLeftAttack) {
                MAGIC_DEBUG_LOG("[FLOW] OnFrame: dispatching stopLeftAttack value=0.0 held={:.3f}",
                                autoResult.stopLeftAttack->heldSecs);
                IntegratedMagic::detail::DispatchAttack(IntegratedMagic::Hand::Left, 0.0f,
                                                        autoResult.stopLeftAttack->heldSecs, Origin::Stop);
            }

            if (autoResult.stopRightAttack) {
                MAGIC_DEBUG_LOG("[FLOW] OnFrame: dispatching stopRightAttack value=0.0 held={:.3f}",
                                autoResult.stopRightAttack->heldSecs);
                IntegratedMagic::detail::DispatchAttack(IntegratedMagic::Hand::Right, 0.0f,
                                                        autoResult.stopRightAttack->heldSecs, Origin::Stop);
            }

            if (autoResult.stopShout) {
                MAGIC_DEBUG_LOG("[FLOW] OnFrame: dispatching stopShout value=0.0 held={:.3f}",
                                autoResult.stopShout->heldSecs);
                IntegratedMagic::detail::DispatchShout(0.0f, autoResult.stopShout->heldSecs);
            }

            if (autoResult.restorePlan) ExecuteRestoreSnapshotPlan(*autoResult.restorePlan);

            if (autoResult.finalizeAfterExecution)
                IntegratedMagic::MagicState::Get().FinalizeRestoreSnapshotPlan(autoResult.resetShoutAfterExecution);
        }

        // Spec 020: again after this frame's slot events, so the observations of a session that just started (its
        // equip) are recorded by the release build too.
        UpdateObservationFilter();

        TraceHands();

        // Separate shout cooldowns (spec 013, R4): last, also in menus, before this frame's events reach the game.
        WriteVoiceTimer(std::nullopt);
    }

    void SpellSystemController::UpdateObservationFilter() const {
        using IntegratedMagic::Hand;
        const auto& state = IntegratedMagic::MagicState::Get();
        const bool pluginCast =
            state.IsActive() && (state.IsHandPluginCast(Hand::Left) || state.IsHandPluginCast(Hand::Right));
        IntegratedMagic::Observe::ObservationQueue::SetAcceptingPlayerObservations(
            pluginCast || IntegratedMagic::AttackDelivery::HasCommandsWaitingForAction());
    }

    void SpellSystemController::ExecuteSlotEquip(const IntegratedMagic::SlotEquipPlan& plan) const {
        auto& state = IntegratedMagic::MagicState::Get();
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) return;

        // Spec 019: first, before the draw and the equips.
        if (plan.clearRightSpell) {
            MAGIC_DEBUG_LOG("[SpellSystem] ExecuteSlotEquip: right spell {:#010x} cleared for the cast",
                            plan.clearRightSpell->GetFormID());
            IntegratedMagic::MagicAction::ClearHandSpell(player, plan.clearRightSpell,
                                                         IntegratedMagic::Hand::Right);
            MAGIC_DEBUG_LOG("[SpellSystem] Clear hands (after): {}", IntegratedMagic::DescribeHandsForLog(player));
        }

        if (plan.needsSkipEquipVars) {
            IntegratedMagic::MagicAction::ResetSkipEquipToken();
            IntegratedMagic::MagicAction::SetSkipEquipVars(player, true);
            if (plan.raiseHands) {
                MAGIC_DEBUG_LOG("[SpellSystem] ExecuteSlotEquip: DrawWeaponMagicHands(true) (raiseHands)");
                player->DrawWeaponMagicHands(true);
            }
        }

        // Spec 019: hands drawn, two-spell slot: the full equip animation raises both arms (the instant one
        // leaves the left arm down), so the instant-equip variable is turned off before the equips.
        if (plan.fullEquipAnim) {
            MAGIC_DEBUG_LOG("[SpellSystem] ExecuteSlotEquip: InstantEquipAnim off (full equip animation)");
            IntegratedMagic::MagicAction::SetSkipEquipVars(player, false);
        }

        for (const auto& intent : plan.spellsToEquip) {
            IntegratedMagic::MagicAction::EquipSpellInHand(player, intent.spell, intent.hand, plan.skipAnim);
        }

        // Spec 019: a two-spell slot draws with its left spell only; the right spell follows once drawn.
        if (plan.raiseHandsAfterEquip) {
            MAGIC_DEBUG_LOG("[SpellSystem] ExecuteSlotEquip: DrawWeaponMagicHands(true) after the left equip");
            player->DrawWeaponMagicHands(true);
        }

        const auto eqResult = state.OnEquipComplete();
        MAGIC_DEBUG_LOG("[SpellSystem] ExecuteSlotEquip: OnEquipComplete → dispatchL={} dispatchR={}",
                        eqResult.dispatchLeft, eqResult.dispatchRight);
        if (eqResult.dispatchLeft) {
            MAGIC_DEBUG_LOG("[SpellSystem] ExecuteSlotEquip: → DispatchAttack Left 1.0 (equip)");
            DispatchAttackPress(IntegratedMagic::Hand::Left, Origin::Start);
        }
        if (eqResult.dispatchRight) {
            MAGIC_DEBUG_LOG("[SpellSystem] ExecuteSlotEquip: → DispatchAttack Right 1.0 (equip)");
            DispatchAttackPress(IntegratedMagic::Hand::Right, Origin::Start);
        }
    }

    void SpellSystemController::DispatchSlotEvents() const {
        auto& input = InputController::Get();
        auto& state = IntegratedMagic::MagicState::Get();
        auto* player = RE::PlayerCharacter::GetSingleton();

        for (auto s = input.ConsumePressedSlot(); s.has_value(); s = input.ConsumePressedSlot()) {
            if (!RE::PlayerCharacter::GetSingleton()) continue;
            MAGIC_DEBUG_LOG("[SpellSystem] HandleSlotPressed: slot={}", *s);

            auto action = state.OnSlotPressed(*s);

            if (action.result == IntegratedMagic::SlotPressResult::Deactivated) input.SetSlotDeactivatedThisPress(*s);

            if (action.restorePlan) ExecuteRestoreSnapshotPlan(*action.restorePlan);

            if (action.finalizeAfterController) state.FinalizeRestoreSnapshotPlan(action.resetShoutAfterController);

            // The slot's spells follow once the hands are settled (PumpAutomaticResult::equipSlot).
            if (action.removeTwoHanded) {
                IntegratedMagic::MagicAction::UnequipTwoHanded(
                    player, action.removeTwoHanded,
                    IntegratedMagic::Config::MagicConfigAdapter::Get().SkipEquipAnimation());
                MAGIC_DEBUG_LOG("[SpellSystem] Two-handed weapon out (after): {}",
                                IntegratedMagic::DescribeHandsForLog(player));
            }

            if (action.shoutToEquip) {
                IntegratedMagic::MagicAction::EquipShoutInVoice(player, action.shoutToEquip);
                // Before the dispatch: the game judges the new shout by its own time (spec 013, R4).
                WriteVoiceTimer(action.shoutToEquip);
            }

            if (action.startShoutDispatch) IntegratedMagic::detail::DispatchShout(1.0f, 0.0f);

            if (!action.equip.spellsToEquip.empty()) ExecuteSlotEquip(action.equip);

            if (action.leftAttack)
                IntegratedMagic::detail::DispatchAttack(IntegratedMagic::Hand::Left, 0.0f, action.leftAttack->heldSecs,
                                                        Origin::Exit);

            if (action.rightAttack)
                IntegratedMagic::detail::DispatchAttack(IntegratedMagic::Hand::Right, 0.0f,
                                                        action.rightAttack->heldSecs, Origin::Exit);

            if (action.shout) IntegratedMagic::detail::DispatchShout(0.0f, action.shout->heldSecs);
        }

        for (auto s = input.ConsumeReleasedSlot(); s.has_value(); s = input.ConsumeReleasedSlot()) {
            MAGIC_DEBUG_LOG("[SpellSystem] HandleSlotReleased: slot={}", *s);
            HandleExitAllResult(state.OnSlotReleased(*s));
        }
    }

    void SpellSystemController::ConsumeInputExitRequests() const {
        auto& input = InputController::Get();
        auto& state = IntegratedMagic::MagicState::Get();

        // Transform-shout forced exit: computed by the input layer but, before spec 005, never executed (R6).
        if (auto fx = input.ConsumeForceExit()) HandleForceExitResult(std::move(*fx));

        // A fresh attack/block press asked to end the session; same rule as the game's blockStart (R6).
        if (input.ConsumeHandCancelRequest() && state.IsActive() && !state.IsPressMode()) {
            MAGIC_DEBUG_LOG("[SpellSystem] HandGate cancel -> ForceExit");
            HandleForceExitResult(state.ForceExit());
        }
    }

    void SpellSystemController::DispatchAttackPress(IntegratedMagic::Hand hand, Origin origin) const {
        MAGIC_DEBUG_LOG("[SpellSystem] Press hands: hand={} {}", hand == IntegratedMagic::Hand::Left ? "L" : "R",
                        IntegratedMagic::DescribeHandsForLog(RE::PlayerCharacter::GetSingleton()));
        // The game must not see the player's own attack/block button held when the plugin presses: release it first,
        // in the same queue, so the handler gets the release before the press (R5, contract §3).
        const auto taken = InputController::Get().TakeHeldHandButtons();
        if (taken.left)
            IntegratedMagic::detail::DispatchAttack(IntegratedMagic::Hand::Left, 0.0f, *taken.left, Origin::Takeover);
        if (taken.right)
            IntegratedMagic::detail::DispatchAttack(IntegratedMagic::Hand::Right, 0.0f, *taken.right, Origin::Takeover);
        // A MagicForceEquip before this press no longer makes the game's equip "running" (research R9).
        CastSignalTracker::Get().NotePluginPress();
        IntegratedMagic::detail::DispatchAttack(hand, 1.0f, 0.0f, origin);
    }

    void SpellSystemController::NotifyAnimEvent(std::string_view tag) const {
        MAGIC_DEBUG_LOG("[SpellSystem] AnimEvent: {}", tag);
        using enum IntegratedMagic::Hand;
        auto& state = IntegratedMagic::MagicState::Get();

        if (tag == "CastStop"sv || tag == "RitualSpellOut"sv) {
            HandleExitAllResult(state.OnCastStop());
        }
        if (tag == "shoutStop"sv) {
            HandleExitAllResult(state.OnShoutStop());
        }
        if (tag == "blockStart"sv || tag == "BashExit"sv) {
            if (!state.IsPressMode()) {
                HandleForceExitResult(state.ForceExit());
            }
        }

        if (tag == "staggerStart"sv || tag == "KnockDown"sv) {
            if (!state.IsPressMode()) {
                MAGIC_DEBUG_LOG("[SpellSystem] AnimEvent: {} → ForceExit", tag);
                HandleForceExitResult(state.ForceExit());
            }
        }
        if (tag == "tailMTIdle"sv || tag == "IdleStop"sv) {
            if (state.IsWaitingSheatheRestore()) state.NotifySheatheComplete();
        }
        if (tag == "MRh_SpellFire_Event"sv) {
            const auto r = state.OnSpellFired(Right);

            if (r.magickaToDrain > 0.f)
                IntegratedMagic::MagicAction::DrainMagicka(RE::PlayerCharacter::GetSingleton(), r.magickaToDrain);
            if (r.leftAttack)
                IntegratedMagic::detail::DispatchAttack(IntegratedMagic::Hand::Left, 0.0f, r.leftAttack->heldSecs,
                                                        Origin::Stop);
            if (r.rightAttack)
                IntegratedMagic::detail::DispatchAttack(IntegratedMagic::Hand::Right, 0.0f, r.rightAttack->heldSecs,
                                                        Origin::Stop);

            if (r.finalizeLeft) state.ScheduleSpellFireFinalize(Left);
            if (r.finalizeRight) state.ScheduleSpellFireFinalize(Right);
        }

        if (tag == "MLh_SpellFire_Event"sv) {
            const auto r = state.OnSpellFired(Left);

            if (r.magickaToDrain > 0.f)
                IntegratedMagic::MagicAction::DrainMagicka(RE::PlayerCharacter::GetSingleton(), r.magickaToDrain);
            if (r.leftAttack)
                IntegratedMagic::detail::DispatchAttack(IntegratedMagic::Hand::Left, 0.0f, r.leftAttack->heldSecs,
                                                        Origin::Stop);
            if (r.rightAttack)
                IntegratedMagic::detail::DispatchAttack(IntegratedMagic::Hand::Right, 0.0f, r.rightAttack->heldSecs,
                                                        Origin::Stop);

            if (r.finalizeLeft) state.ScheduleSpellFireFinalize(Left);
            if (r.finalizeRight) state.ScheduleSpellFireFinalize(Right);
        }
    }

    void SpellSystemController::NotifyPlayerDeath() const {
        auto& state = IntegratedMagic::MagicState::Get();
        HandleForceExitResult(state.ForceExit());
    }

    void SpellSystemController::NotifyLoadGame() const {
        DropSession();
        // Spec 020 (research R6): the old game's queued presses never reach the new one; releases and owed releases
        // stay, so nothing is left held.
        IntegratedMagic::detail::DropQueuedAttacks();
        IntegratedMagic::AttackDelivery::OnGameLoad();
        CastSignalTracker::Get().OnGameLoad();
        ClearSpellCooldowns("load");
        ClearShoutCooldowns(ShoutSyncReason::Load);
        InputController::Get().ResetInputState();
    }

    void SpellSystemController::OnDeliveryOutcomes() const {
        const auto outcomes = IntegratedMagic::AttackDelivery::Outcomes();
        if (outcomes.empty()) return;
        auto result = IntegratedMagic::MagicState::Get().OnAttackOutcomes(outcomes);
        IntegratedMagic::AttackDelivery::ClearOutcomes();
        if (result) HandleForceExitResult(std::move(*result));
    }

    void SpellSystemController::NotifyMenuOpen(std::string_view menuName) const {
        static constexpr std::array kInterruptMenus = {
            "ContainerMenu"sv, "InventoryMenu"sv, "MagicMenu"sv, "MapMenu"sv, "Journal Menu"sv, "Dialogue Menu"sv,
        };
        auto& state = IntegratedMagic::MagicState::Get();
        // Quit to the main menu: that game is over, so nothing goes back to its hands.
        if (menuName == "Main Menu"sv) {
            if (state.IsActive()) DropSession();
            return;
        }
        for (auto m : kInterruptMenus) {
            if (menuName == m) {
                if (state.StaysActiveInMenus()) {
                    MAGIC_DEBUG_LOG("[SpellSystem] NotifyMenuOpen: '{}' opened, bound weapon in hand -> slot={} kept",
                                    menuName, state.ActiveSlot());
                    break;
                }
                HandleForceExitResult(state.ForceExit());
                break;
            }
        }
    }

    void SpellSystemController::DropSession() const {
        auto& state = IntegratedMagic::MagicState::Get();
        // Drop the stream watches first, so the exit below cannot start a cooldown that outlives the game (spec 012).
        state.DropCooldownStreams();
        // No restore: the snapshot belongs to the game that ended, not to the one being loaded or started.
        HandleForceExitResult(state.ForceExitNoRestore());
        state.FinalizeRestoreSnapshotPlan(true);
    }

    void SpellSystemController::QueueGearAfterLoad(std::optional<IntegratedMagic::OwedHandGear> gear) const {
        GearAfterLoad() = gear;
    }

    void SpellSystemController::RestoreGearAfterLoad() const {
        const auto gear = std::exchange(GearAfterLoad(), std::nullopt);
        if (!gear) return;
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) return;
        MAGIC_DEBUG_LOG("[SaveLoad] gear owed by a slot active at the save: R={}:{:#010x} L={}:{:#010x} -> restored",
                        gear->right, gear->rightID, gear->left, gear->leftID);

        IntegratedMagic::RestoreSnapshotPlan plan{};
        plan.valid = true;
        plan.applySkipEquipAnimReturn = true;
        plan.skipEquipAnimReturn = IntegratedMagic::Config::MagicConfigAdapter::Get().SkipEquipAnimationOnReturn();
        plan.inventoryIndex = IntegratedMagic::BuildInventoryIndex(player);

        const auto fill = [](std::uint32_t id, IntegratedMagic::ObjSnapshot& obj, RE::SpellItem*& spell) {
            auto* form = id ? RE::TESForm::LookupByID(id) : nullptr;
            if (!form) return;
            spell = form->As<RE::SpellItem>();
            if (spell) return;
            obj.base = form->As<RE::TESBoundObject>();
            obj.formID = id;
        };
        plan.restoreRightHand = gear->right;
        plan.restoreLeftHand = gear->left;
        fill(gear->rightID, plan.rightObj, plan.equipRightSpell);
        fill(gear->leftID, plan.leftObj, plan.equipLeftSpell);
        IntegratedMagic::DropUnownedHands(plan.inventoryIndex, plan.rightObj, plan.leftObj);
        plan.clearRightHand = gear->right && !plan.rightObj.base && !plan.equipRightSpell;
        plan.clearLeftHand = gear->left && !plan.leftObj.base && !plan.equipLeftSpell;
        ExecuteRestoreSnapshotPlan(plan);
    }

    void SpellSystemController::OnConfigChanged() const { InputController::Get().OnConfigChanged(); }
    void SpellSystemController::NotifyForeignEquip() const {
        auto& state = IntegratedMagic::MagicState::Get();
        HandleForceExitResult(state.ForceExitNoRestore());
    }
    void SpellSystemController::NotifyBoundWeaponDismissed(RE::FormID weapon) const {
        HandleExitAllResult(IntegratedMagic::MagicState::Get().OnBoundWeaponDismissed(weapon));
    }
    bool SpellSystemController::IsSpellSystemActive() const { return IntegratedMagic::MagicState::Get().IsActive(); }
    int SpellSystemController::ActiveSlot() const { return IntegratedMagic::MagicState::Get().ActiveSlot(); }
    bool SpellSystemController::IsInSlotSetup() const { return IntegratedMagic::MagicState::Get().IsInSlotSetup(); }
    bool SpellSystemController::IsShoutActive() const { return IntegratedMagic::MagicState::Get().IsShoutActive(); }

    SpellSystemController::ActiveSlotContents SpellSystemController::GetActiveSlotContents() const {
        auto& s = IntegratedMagic::MagicState::Get();
        if (!s.IsActive()) return {};
        return {s.ActiveLeftID(), s.ActiveRightID(), s.ActiveShoutID()};
    }

    void SpellSystemController::ExecuteRestoreSnapshotPlan(const IntegratedMagic::RestoreSnapshotPlan& plan) const {
        MAGIC_DEBUG_LOG(
            "[SpellSystem] ExecuteRestoreSnapshotPlan: valid={} restoreR={} restoreL={} clearVoice={} prevExtra={}",
            plan.valid, plan.restoreRightHand, plan.restoreLeftHand, plan.clearVoiceShout,
            plan.prevExtraEquipped.size());
        using enum IntegratedMagic::Hand;

        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* mgr = RE::ActorEquipManager::GetSingleton();
        if (!player || !mgr || !plan.valid) return;

        MAGIC_DEBUG_LOG("[SpellSystem] Restore hands (before): {}", IntegratedMagic::DescribeHandsForLog(player));

        if (plan.applySkipEquipAnimReturn) {
            IntegratedMagic::MagicAction::ApplySkipEquipAnimReturn(player, plan.skipEquipAnimReturn);
        }

        const auto* rightSlot = IntegratedMagic::EquipUtil::GetHandEquipSlot(Right);
        const auto* leftSlot = IntegratedMagic::EquipUtil::GetHandEquipSlot(Left);

        if (plan.restoreRightHand) {
            if (plan.clearRightHandByRef) {
                IntegratedMagic::MagicAction::ClearHandSpell(player, plan.clearRightHandByRef, Right);
            } else if (plan.clearRightHand) {
                IntegratedMagic::MagicAction::ClearHandSpell(player, Right);
            }

            IntegratedMagic::Outbound::RestoreOneHand(player, mgr, plan.inventoryIndex, false, plan.rightObj,
                                                      rightSlot);

            if (plan.equipRightSpell) {
                IntegratedMagic::MagicAction::EquipSpellInHand(player, plan.equipRightSpell, Right,
                                                               plan.skipEquipAnimReturn);
            }
        }

        if (plan.restoreLeftHand) {
            if (plan.clearLeftHandByRef) {
                IntegratedMagic::MagicAction::ClearHandSpell(player, plan.clearLeftHandByRef, Left);
            } else if (plan.clearLeftHand) {
                IntegratedMagic::MagicAction::ClearHandSpell(player, Left);
            }

            IntegratedMagic::Outbound::RestoreOneHand(player, mgr, plan.inventoryIndex, true, plan.leftObj, leftSlot);

            if (plan.equipLeftSpell) {
                IntegratedMagic::MagicAction::EquipSpellInHand(player, plan.equipLeftSpell, Left,
                                                               plan.skipEquipAnimReturn);
            }

            if (plan.restoreRightAfterLeftOnly) {
                IntegratedMagic::Outbound::RestoreOneHand(player, mgr, plan.inventoryIndex, false, plan.rightObj,
                                                          rightSlot);
            }
        }

        if (plan.clearVoiceShout) {
            {
                const auto& rd = player->GetActorRuntimeData();
                if (rd.selectedPower) {
                    if (auto* power = rd.selectedPower->As<RE::SpellItem>()) {
                        if (power->GetSpellType() == RE::MagicSystem::SpellType::kPower) {
                            const RE::FormID formID = power->GetFormID();
                            float timescale = 20.0f;
                            if (auto* cal = RE::Calendar::GetSingleton()) {
                                const float ts = cal->GetTimescale();
                                if (ts >= 1.0f) timescale = ts;
                            }
                            const float totalCooldown = 86400.0f / timescale;
                            const int n = static_cast<int>(IntegratedMagic::Slots::GetSlotCount());
                            for (int i = 0; i < n; ++i) {
                                if (IntegratedMagic::Slots::GetSlotShout(i) == formID) {
                                    IntegratedMagic::SlotCooldownTracker::Get().StartPowerCooldown(i, formID,
                                                                                                   totalCooldown);
                                    MAGIC_DEBUG_LOG(
                                        "[SpellSystem] StartPowerCooldown: slot={} formID={:#010x} "
                                        "totalCooldown={:.1f}s (timescale={:.1f})",
                                        i, formID, totalCooldown, timescale);
                                    break;
                                }
                            }
                        }
                    }
                }
            }
            IntegratedMagic::MagicAction::ClearVoiceShout(player);
            if (plan.equipVoiceForm) {
                IntegratedMagic::MagicAction::EquipShoutInVoice(player, plan.equipVoiceForm);
            }
            // The restored voice slot gets its own time at once (spec 013, R4); nullptr = left empty.
            WriteVoiceTimer(plan.equipVoiceForm);
        }

        if (!plan.prevExtraEquipped.empty()) {
            IntegratedMagic::Outbound::ReequipPrevExtraEquipped(
                player, mgr, plan.inventoryIndex,
                const_cast<std::vector<IntegratedMagic::ExtraEquippedItem>&>(plan.prevExtraEquipped));
        }

        MAGIC_DEBUG_LOG("[SpellSystem] Restore hands (after): {}", IntegratedMagic::DescribeHandsForLog(player));
    }

    void SpellSystemController::HandleExitAllResult(IntegratedMagic::StateExitResult result) const {
        MAGIC_DEBUG_LOG(
            "[SpellSystem] HandleExitAllResult: L={} R={} shout={} restore={} finalize={} waitSheathe={} waitPower={}",
            result.leftAttack.has_value(), result.rightAttack.has_value(), result.shout.has_value(),
            result.restorePlan.has_value(), result.finalizeAfterController, result.waitForSheatheRestore,
            result.waitForPowerRestore);
        using enum IntegratedMagic::Hand;
        auto& state = IntegratedMagic::MagicState::Get();

        if (result.leftAttack) {
            IntegratedMagic::detail::DispatchAttack(Left, 0.0f, result.leftAttack->heldSecs, Origin::Exit);
        }

        if (result.rightAttack) {
            IntegratedMagic::detail::DispatchAttack(Right, 0.0f, result.rightAttack->heldSecs, Origin::Exit);
        }

        if (result.shout) {
            IntegratedMagic::detail::DispatchShout(0.0f, result.shout->heldSecs);
        }

        if (result.restorePlan) {
            ExecuteRestoreSnapshotPlan(*result.restorePlan);
        }

        if (result.finalizeAfterController) {
            state.FinalizeRestoreSnapshotPlan();
        }
    }

    void SpellSystemController::ForceExitSession() const {
        HandleForceExitResult(IntegratedMagic::MagicState::Get().ForceExit());
    }

    void SpellSystemController::HandleForceExitResult(IntegratedMagic::StateExitResult result) const {
        MAGIC_DEBUG_LOG("[SpellSystem] HandleForceExitResult: L={} R={} shout={} restore={} finalize={} resetShout={}",
                        result.leftAttack.has_value(), result.rightAttack.has_value(), result.shout.has_value(),
                        result.restorePlan.has_value(), result.finalizeAfterController,
                        result.resetShoutAfterController);
        using enum IntegratedMagic::Hand;
        auto& state = IntegratedMagic::MagicState::Get();

        if (result.leftAttack) {
            IntegratedMagic::detail::DispatchAttack(Left, 0.0f, result.leftAttack->heldSecs, Origin::Exit);
        }

        if (result.rightAttack) {
            IntegratedMagic::detail::DispatchAttack(Right, 0.0f, result.rightAttack->heldSecs, Origin::Exit);
        }

        // Spec 018 (FR-015): the shout input a forced exit released.
        if (result.shout) IntegratedMagic::detail::DispatchShout(0.0f, result.shout->heldSecs);

        if (result.restorePlan) {
            ExecuteRestoreSnapshotPlan(*result.restorePlan);
        }

        if (result.finalizeAfterController) {
            state.FinalizeRestoreSnapshotPlan();
            if (result.resetShoutAfterController) {
                state.ResetShoutState();
            }
        }
    }

    void SpellSystemController::NotifyUnexpectedUnequip(RE::TESBoundObject* base) const {
        IntegratedMagic::MagicState::Get().NotifyUnexpectedUnequip(base);
    }

    void SpellSystemController::ConsumeForceExitResult(IntegratedMagic::StateExitResult result) const {
        HandleForceExitResult(std::move(result));
    }

    void SpellSystemController::OnCastStarted(RE::MagicSystem::CastingSource src, RE::MagicItem* spell,
                                              RE::MagicSystem::CastingType type) const {
        const auto hand = SourceToHand(src);
        if (!hand) return;

        MAGIC_DEBUG_LOG("[SpellSystem] OnCastStarted: hand={} spell={:#010x} type={}",
                        *hand == IntegratedMagic::Hand::Left ? "Left" : "Right", spell ? spell->GetFormID() : 0u,
                        static_cast<int>(type));

#ifdef MAGIC_DEBUG_LOGGING
        // Spec 019 (R5): the hands at the release, to trace a cast that leaves off the aim.
        if (IntegratedMagic::MagicState::Get().IsActive()) {
            MAGIC_DEBUG_LOG("[SpellSystem] Release hands: hand={} spell={:#010x} {}",
                            *hand == IntegratedMagic::Hand::Left ? "L" : "R", spell ? spell->GetFormID() : 0u,
                            IntegratedMagic::DescribeHandsForLog(RE::PlayerCharacter::GetSingleton()));
        }
#endif

        IntegratedMagic::MagicState::Get().OnCasterStartCast(*hand, spell, type);

        if (spell && IntegratedMagic::Config::MagicConfigAdapter::Get().SpellCooldownsEnabled())
            NoteSpellRelease(*hand, spell, type);
    }

    void SpellSystemController::NoteSpellRelease(IntegratedMagic::Hand hand, RE::MagicItem* spell,
                                                 RE::MagicSystem::CastingType type) const {
        auto& state = IntegratedMagic::MagicState::Get();
        const std::uint32_t id = spell->GetFormID();

        auto slot = state.AttributeRelease(hand, spell);
        // A two-handed spell sits in the slot's left entry; the game may report it on the other caster (spec 012).
        if (!slot) {
            const auto* si = spell->As<RE::SpellItem>();
            if (si && IntegratedMagic::SpellClassify::IsTwoHandedSpell(si)) {
                const auto other =
                    hand == IntegratedMagic::Hand::Left ? IntegratedMagic::Hand::Right : IntegratedMagic::Hand::Left;
                if (auto s = state.AttributeRelease(other, spell)) {
                    MAGIC_DEBUG_LOG("[Cooldown] two-handed spell={:#010x} reported on hand={} -> counted on hand={}",
                                    id, HandTag(hand), HandTag(other));
                    hand = other;
                    slot = s;
                }
            }
        }
        if (!slot) {
            MAGIC_DEBUG_LOG("[Cooldown] release ignored: hand={} spell={:#010x} ({})", HandTag(hand), id,
                            state.IsActive() ? "not the slot spell" : "no session");
            return;
        }

        if (type == RE::MagicSystem::CastingType::kConcentration) {
            state.BeginCooldownStream(hand, id, *slot);
            MAGIC_DEBUG_LOG("[Cooldown] stream start: hand={} spell={:#010x} slot={}", HandTag(hand), id, *slot);
            return;
        }

        MAGIC_DEBUG_LOG("[Cooldown] release: hand={} spell={:#010x} type={} slot={}", HandTag(hand), id,
                        IntegratedMagic::DetectSpellType(spell) == IntegratedMagic::SpellType::Bound ? "Bound" : "Cast",
                        *slot);
        state.OnSpellReleased(id, *slot);
    }

    void SpellSystemController::ClearSpellCooldowns([[maybe_unused]] std::string_view reason) const {
        const int watches = IntegratedMagic::MagicState::Get().DropCooldownStreams();
        auto& store = IntegratedMagic::SpellCooldowns::Get();
        [[maybe_unused]] const std::size_t slots = store.SlotCount();
        const std::size_t n = store.Clear();
        if (n + static_cast<std::size_t>(watches) > 0) {
            MAGIC_DEBUG_LOG("[Cooldown] cleared ({}): {} cooldown(s), {} slot cooldown(s), {} stream watch(es) dropped",
                            reason, n - slots, slots, watches);
        }
    }

    void SpellSystemController::UpdateSpellCooldowns(float dt) const {
        using enum IntegratedMagic::Hand;
        auto& state = IntegratedMagic::MagicState::Get();
        auto& store = IntegratedMagic::SpellCooldowns::Get();

        if (!IntegratedMagic::Config::MagicConfigAdapter::Get().SpellCooldownsEnabled()) {
            if (!store.Empty() || state.CooldownStream(Left) || state.CooldownStream(Right))
                ClearSpellCooldowns("patch off");
            return;
        }

        // The clock runs only while the game is not paused (FR-013).
        auto* ui = RE::UI::GetSingleton();
        if (!(ui && ui->GameIsPaused())) {
            for ([[maybe_unused]] const auto& e : store.Tick(dt)) {
                MAGIC_DEBUG_LOG("[Cooldown] end: spell={:#010x} after {:.1f}s", e.spellID, e.totalSecs);
            }
            // Two-spell slot cooldowns (spec 015), on the same clock.
            for ([[maybe_unused]] const auto& e : store.TickSlots(dt)) {
                MAGIC_DEBUG_LOG("[Cooldown] slot end: slot={} after {:.1f}s", e.slot, e.totalSecs);
            }
        }

        // The concentration stream watches (R2): a watched stream that stopped is the spell's release.
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) return;
        for (const auto hand : {Left, Right}) {
            const auto id = state.CooldownStream(hand);
            if (!id) continue;
            const auto* caster =
                IntegratedMagic::GetMagicCaster(player, hand == Left ? RE::MagicSystem::CastingSource::kLeftHand
                                                                     : RE::MagicSystem::CastingSource::kRightHand);
            // StartCastImpl reports the cast while the caster is still in kUnk04 (pre-start), before kCharging and
            // kCasting: all three are the stream. Testing kCasting alone ended every stream on the next frame, which
            // started the cooldown at the cast start (spec 015, in-game run of 2026-12-07).
            using CasterState = RE::MagicCaster::State;
            const auto cs = caster ? std::to_underlying(caster->state.get()) : 0;
            const bool streaming = caster && cs >= std::to_underlying(CasterState::kUnk04) &&
                                   cs <= std::to_underlying(CasterState::kCasting) && caster->currentSpell &&
                                   caster->currentSpell->GetFormID() == *id;
            if (streaming) continue;

            MAGIC_DEBUG_LOG("[Cooldown] stream end: hand={} spell={:#010x} caster={}", HandTag(hand), *id,
                            caster ? static_cast<int>(caster->state.get()) : -1);
            state.OnCooldownStreamEnded(hand);
        }
    }

    void SpellSystemController::ClearShoutCooldowns(ShoutSyncReason reason) const {
        auto& sync = Sync();
        const std::size_t n = IntegratedMagic::ShoutCooldowns::Get().Clear();
        sync.lastWritten = -1.f;
        sync.gameEquivalentSecs = 0.f;
        sync.lastVoiceFormID = 0;
        sync.seedReason = reason;
        sync.pluginVoiceThisFrame.reset();
        if (n > 0) MAGIC_DEBUG_LOG("[Cooldown] shout cooldowns cleared ({}): {}", ToString(reason), n);
    }

    void SpellSystemController::UpdateShoutCooldowns(float dt) const {
        using namespace IntegratedMagic;
        auto& sync = Sync();
        auto* player = RE::PlayerCharacter::GetSingleton();

        // Off: no read, no write. The off edge hands the game the time its single timer would hold (FR-012). Nothing
        // is written if the plugin never took the timer over (the seed was still pending).
        if (!Config::MagicConfigAdapter::Get().ShoutCooldownsActive()) {
            if (sync.wasActive) {
                sync.wasActive = false;
                if (player && sync.lastWritten >= 0.f) {
                    VoiceTimer::Write(player, sync.gameEquivalentSecs);
                    MAGIC_DEBUG_LOG("[Cooldown] patch off -> voice timer={:.1f}s (game-equivalent)",
                                    sync.gameEquivalentSecs);
                }
                ClearShoutCooldowns(ShoutSyncReason::PatchOff);
            }
            return;
        }

        if (!sync.wasActive) {
            sync.wasActive = true;
            sync.lastWritten = -1.f;
            sync.seedReason = ShoutSyncReason::PatchOn;
            sync.pluginVoiceThisFrame.reset();
        }
        if (!player) return;

        auto* ui = RE::UI::GetSingleton();
        const bool paused = ui && ui->GameIsPaused();
        const float game = VoiceTimer::Read(player);
        auto& store = ShoutCooldowns::Get();

        // The seed (R7): the running single timer goes to the shout that started it, on the first unpaused frame.
        if (sync.lastWritten < 0.f) {
            if (paused) return;
            const auto used = game > kShoutRiseSecs ? VoiceTimer::CurrentShout(player) : std::nullopt;
            if (used) {
                const float total = VoiceTimer::InferTotal(used->shoutID, game);
                const int words = used->words > 0 ? used->words : VoiceTimer::InferWords(used->shoutID, total);
                store.Seed(used->shoutID, game, total, words);
                MAGIC_DEBUG_LOG(
                    "[Cooldown] shout seeded ({}): shout={:#010x} remaining={:.1f}s total={:.1f}s source={}",
                    ToString(sync.seedReason), used->shoutID, game, total,
                    used->fromCurrentShout ? "currentShout" : "voice");
            } else {
                MAGIC_DEBUG_LOG("[Cooldown] shout seed: nothing (timer={:.1f}s voice={})", game,
                                VoiceLabel(FormIDOf(VoiceTimer::VoiceForm(player))));
            }
            sync.gameEquivalentSecs = game;
            sync.lastWritten = game;
            sync.lastVoiceFormID = 0;
            return;
        }

        // A rise above what the plugin wrote is a use (R2). A power in the voice slot is never a shout: the slot
        // tracker's power path gets it (R6, FR-010).
        if (game > sync.lastWritten + kShoutRiseSecs) {
            auto* voice = VoiceTimer::VoiceForm(player);
            const bool powerInVoice = voice && voice->As<RE::SpellItem>();
            const auto used = powerInVoice ? std::nullopt : VoiceTimer::CurrentShout(player);
            if (used) {
                const int words = used->words > 0 ? used->words : VoiceTimer::InferWords(used->shoutID, game);
                store.Start(used->shoutID, game, words);
                MAGIC_DEBUG_LOG("[Cooldown] shout start: shout={:#010x} words={} total={:.1f}s source={}",
                                used->shoutID, words > 0 ? std::to_string(words) : std::string{"?"}, game,
                                used->fromCurrentShout ? "currentShout" : "voice");
            } else {
                MAGIC_DEBUG_LOG("[Cooldown] shout rise ignored: value={:.1f}s voice={} (no shout)", game,
                                VoiceLabel(FormIDOf(voice)));
                SlotCooldownTracker::Get().NoteVoiceRise(game);
            }
            sync.gameEquivalentSecs = game;
            sync.lastWritten = game;
        }

        // The clock (R3): the frame delta, only while the game is not paused.
        if (!paused) {
            for ([[maybe_unused]] const auto& e : store.Tick(dt)) {
                MAGIC_DEBUG_LOG("[Cooldown] shout end: shout={:#010x} after {:.1f}s", e.shoutID, e.totalSecs);
            }
            sync.gameEquivalentSecs = std::max(0.f, sync.gameEquivalentSecs - dt);
        }
    }

    void SpellSystemController::WriteVoiceTimer(std::optional<RE::TESForm*> voice) const {
        using namespace IntegratedMagic;
        auto& sync = Sync();
        if (!Config::MagicConfigAdapter::Get().ShoutCooldownsActive() || sync.lastWritten < 0.f) return;
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) return;

        const bool pluginEquip = voice.has_value();
        if (pluginEquip) {
            sync.pluginVoiceThisFrame = voice;
        } else if (sync.pluginVoiceThisFrame) {
            voice = sync.pluginVoiceThisFrame;
            sync.pluginVoiceThisFrame.reset();
        }
        RE::TESForm* form = voice ? *voice : VoiceTimer::VoiceForm(player);

        // Never hide a rise the next frame has to detect (R2).
        const float current = VoiceTimer::Read(player);
        if (current > sync.lastWritten + kShoutRiseSecs) return;

        // A shout gets its own time; a power or nothing gets what the single timer would hold (R4).
        const auto* shout = form ? form->As<RE::TESShout>() : nullptr;
        float target = sync.gameEquivalentSecs;
        if (shout) {
            const auto e = ShoutCooldowns::Get().Get(shout->GetFormID());
            target = e ? e->remainingSecs : 0.f;
        }
        if (std::abs(current - target) > kVoiceWriteEpsilonSecs) VoiceTimer::Write(player, target);
        sync.lastWritten = target;

        const RE::FormID formID = FormIDOf(form);
        if (pluginEquip) {
            MAGIC_DEBUG_LOG("[Cooldown] voice timer: plugin equip voice={} -> {:.1f}s", VoiceLabel(formID), target);
        } else if (formID != sync.lastVoiceFormID) {
            MAGIC_DEBUG_LOG("[Cooldown] voice timer: voice={} -> {:.1f}s ({})", VoiceLabel(formID), target,
                            shout ? "shout" : "game-equivalent");
        }
        sync.lastVoiceFormID = formID;
    }

    void SpellSystemController::OnCastInterrupted(RE::MagicSystem::CastingSource src, RE::MagicItem* spell,
                                                  bool depleteEnergy) const {
        const auto hand = SourceToHand(src);
        if (!hand) return;

        MAGIC_DEBUG_LOG("[SpellSystem] OnCastInterrupted: hand={} spell={:#010x} depleteEnergy={}",
                        *hand == IntegratedMagic::Hand::Left ? "Left" : "Right", spell ? spell->GetFormID() : 0u,
                        depleteEnergy);

        // Spec 020 (research R10): the interruption is a signal of the next frame; before the confirmation it blocks
        // the hand's start, and a later signal retries it.
        CastSignalTracker::Get().AddSignal({IntegratedMagic::CastSignalKind::Interrupt, *hand, false});

        const auto r = IntegratedMagic::MagicState::Get().OnCasterInterrupt(*hand, spell, depleteEnergy);
        if (r.finishedLeft != -1.f)
            IntegratedMagic::detail::DispatchAttack(IntegratedMagic::Hand::Left, 0.0f, r.finishedLeft, Origin::Exit);
        if (r.finishedRight != -1.f)
            IntegratedMagic::detail::DispatchAttack(IntegratedMagic::Hand::Right, 0.0f, r.finishedRight, Origin::Exit);
    }

}