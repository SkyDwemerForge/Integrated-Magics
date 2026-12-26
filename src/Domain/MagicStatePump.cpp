#include <algorithm>
#include <array>
#include <format>
#include <utility>

#include "Config/ConfigAdapter.h"
#include "Config/Slots.h"
#include "Domain/CasterUtil.h"
#include "Domain/State.h"
#include "PCH.h"
#include "Shared/Hand.h"
#include "Shared/HandDiagnostics.h"
#include "Shared/InventoryUtil.h"
#include "Shared/SpellClassify.h"
#include "Shared/SpellCooldownLimits.h"
#include "Shared/SpellTypeDetector.h"

namespace IntegratedMagic {
    namespace {
        // Skip Channeling applies to spells the plugin classifies as Cast or Bound (research R12).
        bool IsSkipChannelingType(SpellType type) { return type == SpellType::Cast || type == SpellType::Bound; }

        // The game drains a charging spell's cost progressively (cost × frame / chargeTime) and still drains the frame
        // in which the timer is zeroed. What a skipped charge leaves unpaid is the rest of the timer (gate T015, R2).
        float SkippedChargeCost(const RE::MagicCaster* caster, float chargeTime, float cost) {
            if (!caster || chargeTime <= 0.f || cost <= 0.f) return 0.f;
            const float unpaid = std::clamp(caster->castingTimer - RE::GetSecondsSinceLastFrame(), 0.f, chargeTime);
            return cost * unpaid / chargeTime;
        }

        // With the dual-cast perk the game charges a dual cast through one caster, flagged kDualCasting, while the
        // other caster stays idle (spec 014, research R2).
        bool IsDualCastingCaster(const RE::ActorMagicCaster* c) {
            return c && c->flags.any(RE::ActorMagicCaster::Flags::kDualCasting);
        }

        bool IsCasterIdle(const RE::MagicCaster* c) { return c && c->state.get() == RE::MagicCaster::State::kNone; }

        RE::MagicSystem::CastingSource SourceOf(Hand hand) {
            return hand == Hand::Left ? RE::MagicSystem::CastingSource::kLeftHand
                                      : RE::MagicSystem::CastingSource::kRightHand;
        }

        // The hand's caster state as an integer, -1 without a caster (traces and the R9 tests).
        int CasterStateOf(RE::PlayerCharacter* player, Hand hand) {
            const auto* c = player ? GetMagicCaster(player, SourceOf(hand)) : nullptr;
            return c ? static_cast<int>(std::to_underlying(c->state.get())) : -1;
        }

        [[maybe_unused]] std::string_view StartWaitName(StartWait wait) {
            switch (wait) {
                case StartWait::Blocked:
                    return "Blocked";
                case StartWait::Paused:
                    return "Paused";
                case StartWait::Pressed:
                default:
                    return "Pressed";
            }
        }

        [[maybe_unused]] const char* HandTag(Hand hand) { return hand == Hand::Left ? "L" : "R"; }

        [[maybe_unused]] const char* SpellTypeName(SpellType type) {
            using enum SpellType;
            switch (type) {
                case Concentration:
                    return "Concentration";
                case Cast:
                    return "Cast";
                case Bound:
                    return "Bound";
                case Power:
                    return "Power";
                case Shout:
                    return "Shout";
                default:
                    return "Unknown";
            }
        }
    }

    PumpResult MagicState::PumpAutoAttack(float dt) {
        using enum Hand;
        const float add = dt > 0.f ? dt : 0.f;
        PumpResult result;

        // A starting hand without its spell would punch or swing instead of casting.
        const auto mayAttack = [&](Hand h) {
            return ModeFor(h).autoCastPhase != AutoCastPhase::StartRequested || HandHoldsSlotSpell(h);
        };

        if (_aa.heldLeft) {
            _aa.secsLeft += add;
            if (mayAttack(Left)) result.leftAttack = {Left, 1.0f, _aa.secsLeft};
            static int leftTick = 0;
            if ((++leftTick % 30) == 0)
                MAGIC_DEBUG_LOG("[FLOW] PumpAutoAttack: continuous press Left heldSecs={:.2f}", _aa.secsLeft);
        }
        if (_aa.heldRight) {
            _aa.secsRight += add;
            if (mayAttack(Right)) result.rightAttack = {Right, 1.0f, _aa.secsRight};
            static int rightTick = 0;
            if ((++rightTick % 30) == 0)
                MAGIC_DEBUG_LOG("[FLOW] PumpAutoAttack: continuous press Right heldSecs={:.2f}", _aa.secsRight);
        }
        if (_shout.held) {
            _shout.heldSecs += add;
            result.shout = {1.0f, _shout.heldSecs};
        }

        return result;
    }

    void MagicState::ConfirmAutoCastStarted(Hand hand) {
        auto& hm = ModeFor(hand);

        if (!_aa.Held(hand)) {
            MAGIC_DEBUG_LOG("[State] ConfirmAutoCastStarted: hand={} ignored - aaHeld=false",
                            IsLeft(hand) ? "Left" : "Right");
            return;
        }

        hm.autoCastPhase = AutoCastPhase::Casting;
        hm.waitingChargeComplete = true;
        hm.castingElapsedSecs = 0.f;
        hm.startWait = StartWait::Pressed;
        hm.startRetryFrame = 0;
        hm.equipHold = false;

        MAGIC_DEBUG_LOG("[State] ConfirmAutoCastStarted: hand={}", IsLeft(hand) ? "Left" : "Right");

        if (hm.autoActive && Config::MagicConfigAdapter::Get().SkipChanneling()) {
            const auto id = (_session.activeSlot >= 0) ? Slots::GetSlotSpell(_session.activeSlot, hand) : 0;
            if (const auto* spell = id ? RE::TESForm::LookupByID<RE::SpellItem>(id) : nullptr) {
                const auto type = DetectSpellType(spell);
                if (spell->GetChargeTime() <= 0.f) {
                    MAGIC_DEBUG_LOG("[FLOW] SkipChanneling: skipped hand={} spell={:#010x} reason=chargeTime=0",
                                    IsLeft(hand) ? "L" : "R", spell->GetFormID());
                } else if (!IsSkipChannelingType(type)) {
                    MAGIC_DEBUG_LOG("[FLOW] SkipChanneling: skipped hand={} spell={:#010x} reason=type={}",
                                    IsLeft(hand) ? "L" : "R", spell->GetFormID(), SpellTypeName(type));
                }
            }
        }
    }

    bool MagicState::RequestAutoAttackStart(Hand hand, bool /*clearWaitAfterEquip*/) {
        auto& hm = ModeFor(hand);
#ifdef MAGIC_DEBUG_LOGGING
        const char* handStr = IsLeft(hand) ? "Left" : "Right";
#endif

        if (!(hm.autoActive || (hm.holdActive && hm.wantAutoAttack)) || hm.finished) {
            MAGIC_DEBUG_LOG("[FLOW] RequestAutoAttackStart: hand={} REJECT - not eligible or finished", handStr);
            return false;
        }

        if (_aa.Held(hand)) {
            MAGIC_DEBUG_LOG("[FLOW] RequestAutoAttackStart: hand={} REJECT - aaHeld already true", handStr);
            return false;
        }

        hm.pendingRestartNextFrame = false;
        _aa.Held(hand) = true;
        _aa.Secs(hand) = 0.f;
        hm.autoCastPhase = AutoCastPhase::StartRequested;
        // Spec 020 (data-model §5): a new attempt starts Pressed with both safety limits at zero.
        hm.startWait = StartWait::Pressed;
        hm.startRefusedFrame = 0;
        hm.equipHold = false;
        hm.startRetryFrame = 0;
        hm.restartReleaseFrame = 0;
        hm.startQuietSecs = 0.f;
        hm.startTotalSecs = 0.f;
        hm.lastStartSignal.reset();
        hm.actionAccepted = false;
        hm.chargeSkipped = false;
        hm.skipMagickaOwed = 0.f;
        hm.releaseInterrupted = false;
        hm.releaseRetried = false;
        hm.staleFireExpected = false;

        MAGIC_DEBUG_LOG("[FLOW] RequestAutoAttackStart: hand={} ACCEPTED - aaHeld=true phase=StartRequested", handStr);
        return true;
    }

    StateExitResult MagicState::OnCastStop() {
        using enum Hand;

        StateExitResult result{};
        if (!_session.active) {
            MAGIC_DEBUG_LOG("[State] OnCastStop: ignored - not active");
            return result;
        }

        MAGIC_DEBUG_LOG(
            "[State] OnCastStop: isDualCasting={} "
            "left.autoActive={} left.chargeComplete={} left.finished={} "
            "right.autoActive={} right.chargeComplete={} right.finished={} "
            "left.holdFired={} right.holdFired={}",
            _session.isDualCasting, _left.autoActive, _left.chargeComplete, _left.finished, _right.autoActive,
            _right.chargeComplete, _right.finished, _left.holdFiredAndWaitingCastStop,
            _right.holdFiredAndWaitingCastStop);

        auto merge = [&](StateExitResult&& src) {
            if (!result.leftAttack) result.leftAttack = src.leftAttack;
            if (!result.rightAttack) result.rightAttack = src.rightAttack;
            if (!result.shout) result.shout = src.shout;

            if (!result.restorePlan && src.restorePlan) {
                result.restorePlan = std::move(src.restorePlan);
            }

            result.waitForSheatheRestore = result.waitForSheatheRestore || src.waitForSheatheRestore;
            result.waitForPendingRestore = result.waitForPendingRestore || src.waitForPendingRestore;
            result.waitForPowerRestore = result.waitForPowerRestore || src.waitForPowerRestore;
            result.finalizeAfterController = result.finalizeAfterController || src.finalizeAfterController;
            result.resetShoutAfterController = result.resetShoutAfterController || src.resetShoutAfterController;
        };

        auto handlePressAutocast = [&](Hand h) {
            auto& hm = ModeFor(h);
            if (hm.autoActive && !hm.finished && hm.chargeComplete && hm.pressActive &&
                hm.autoCastPhase != AutoCastPhase::Done) {
                hm.autoActive = false;
                hm.chargeComplete = false;
                hm.waitingChargeComplete = false;
                hm.autoCastPhase = AutoCastPhase::Done;
            }
        };

        auto handleAutoComplete = [&](Hand h) {
            auto& hm = ModeFor(h);
            if (hm.autoActive && !hm.finished && hm.chargeComplete && !hm.pressActive &&
                hm.autoCastPhase != AutoCastPhase::Done) {
                const float finished = FinishHand(h);
                if (finished != -1.f) {
                    if (IsLeft(h))
                        result.leftAttack = StopDispatchIntent{finished};
                    else
                        result.rightAttack = StopDispatchIntent{finished};
                }
            }
        };

        handlePressAutocast(Left);
        handlePressAutocast(Right);
        handleAutoComplete(Left);
        handleAutoComplete(Right);

        if (_left.holdFiredAndWaitingCastStop && !_left.finished) {
            const float finishedL = FinishHand(Left);
            if (finishedL != -1.f) result.leftAttack = StopDispatchIntent{finishedL};
        }

        if (_right.holdFiredAndWaitingCastStop && !_right.finished) {
            const float finishedR = FinishHand(Right);
            if (finishedR != -1.f) result.rightAttack = StopDispatchIntent{finishedR};
        }

        merge(TryFinalizeExit());
        return result;
    }

    StateExitResult MagicState::OnShoutStop() {
        StateExitResult result{};

        if (!_session.active || _shout.modeShoutID == 0 || _shout.finished) return result;
        if (_shout.isPower) return result;

        // A stop proves a start: the spec 018 deadline no longer applies (research R6).
        _shout.started = true;

        MAGIC_DEBUG_LOG("[State] OnShoutStop: modeShoutID={:#010x} waitingStopEvent={}", _shout.modeShoutID,
                        _shout.waitingStopEvent);

        const auto ss = Config::MagicConfigAdapter::Get().GetSpellSettings(_shout.modeShoutID);
        if (!ss) return result;

        const bool isHold = (ss->mode == ActivationMode::Hold);
        const bool isAuto = (ss->mode == ActivationMode::Automatic);

        auto merge = [&](StateExitResult&& src) {
            if (!result.leftAttack) result.leftAttack = src.leftAttack;
            if (!result.rightAttack) result.rightAttack = src.rightAttack;
            if (!result.shout) result.shout = src.shout;

            if (!result.restorePlan && src.restorePlan) {
                result.restorePlan = std::move(src.restorePlan);
            }

            result.waitForSheatheRestore = result.waitForSheatheRestore || src.waitForSheatheRestore;
            result.waitForPendingRestore = result.waitForPendingRestore || src.waitForPendingRestore;
            result.waitForPowerRestore = result.waitForPowerRestore || src.waitForPowerRestore;
            result.finalizeAfterController = result.finalizeAfterController || src.finalizeAfterController;
            result.resetShoutAfterController = result.resetShoutAfterController || src.resetShoutAfterController;
        };

        if (isAuto || _shout.waitingStopEvent || isHold) {
            if (isHold && !_shout.waitingStopEvent) {
                if (_shout.held) {
                    const float held = (_shout.heldSecs > 0.f) ? _shout.heldSecs : 0.1f;
                    result.shout = StopDispatchIntent{held};
                    _shout.held = false;
                    _shout.heldSecs = 0.f;
                }
            }

            _shout.waitingStopEvent = false;
            _shout.finished = true;

            merge(TryFinalizeExit());
        }

        return result;
    }

    bool MagicState::PartnerCarriesDualCast(Hand hand) const {
        if (!_session.isDualCasting) return false;
        const Hand other = IsLeft(hand) ? Hand::Right : Hand::Left;
        const auto& partner = ModeFor(other);
        if (partner.finished || partner.autoCastPhase <= AutoCastPhase::StartRequested) return false;

        auto* player = GetPlayer();
        if (!player) return false;
        const auto* c = GetMagicCaster(player, IsLeft(other) ? RE::MagicSystem::CastingSource::kLeftHand
                                                             : RE::MagicSystem::CastingSource::kRightHand);
        return IsDualCastingCaster(c) && !IsCasterIdle(c);
    }

    PumpCastPhaseResult MagicState::PumpCastPhase(Hand hand, float dt) {
        PumpCastPhaseResult result{};
        auto& hm = ModeFor(hand);

        if (!_session.active || hm.finished) {
            hm.pendingRestartNextFrame = false;
            return result;
        }

        // Spec 020 (research R12): the two safety limits of a start. The total counts every pumped frame; the quiet
        // time skips frames in which the game holds the player, an equip or draw animation plays, or the hand waits
        // for a menu (Paused). Signals reset the quiet time (OnCastSignals); retries reset neither.
        if (IsPluginCast(hm) && hm.autoCastPhase == AutoCastPhase::StartRequested) {
            const float step = dt > 0.f ? dt : 0.f;
            hm.startTotalSecs += step;
            const bool noCount = _frameFacts.heldByGame || _frameFacts.equipOrDraw || hm.startWait == StartWait::Paused;
            if (!noCount) {
                [[maybe_unused]] const float prev = hm.startQuietSecs;
                hm.startQuietSecs += step;
#ifdef MAGIC_DEBUG_LOGGING
                if (prev < kMaxCastStartSecs && hm.startQuietSecs >= kMaxCastStartSecs &&
                    PartnerCarriesDualCast(hand)) {
                    MAGIC_DEBUG_LOG(
                        "[FLOW] PumpAutomatic: hand={} idle, partner carries the dual cast -> safety limit "
                        "skipped",
                        HandTag(hand));
                }
#endif
            }
        }

        // The press of a retry, on a later frame than its release.
        if (hm.pendingRestartNextFrame && _frameFacts.frame > hm.restartReleaseFrame) {
            if (_session.isDualCasting) {
                auto* p = GetPlayer();
                const auto* c = p ? GetMagicCaster(p, SourceOf(hand)) : nullptr;
                if (c && std::to_underlying(c->state.get()) >= std::to_underlying(RE::MagicCaster::State::kUnk02)) {
                    hm.pendingRestartNextFrame = false;
                    hm.autoCastPhase = AutoCastPhase::Casting;
                    hm.waitingChargeComplete = true;
                    hm.castingElapsedSecs = 0.f;
                    hm.needsManualFireInKReady = true;
                    hm.startWait = StartWait::Pressed;
                    hm.startRetryFrame = 0;
                    MAGIC_DEBUG_LOG("[FLOW] PumpCastPhase: hand={} restart skipped — caster in kUnk02, confirming cast",
                                    HandTag(hand));
                    return result;
                }
            }
            if (!HandHoldsSlotSpell(hand)) {
                if (_frameFacts.frame == hm.restartReleaseFrame + 1) {
                    MAGIC_DEBUG_LOG("[FLOW] PumpCastPhase: hand={} retry held back, the slot's spell is not in the hand",
                                    HandTag(hand));
                }
                return result;
            }
            hm.pendingRestartNextFrame = false;
            _aa.Held(hand) = true;
            _aa.Secs(hand) = 0.f;
            MAGIC_DEBUG_LOG("[FLOW] PumpCastPhase: hand={} deferred restart → DOWN", IsLeft(hand) ? "Left" : "Right");
            result.retryAttack = true;
            return result;
        }
        if (hm.pendingRestartNextFrame) return result;

        const bool isAutoOrHold = hm.autoActive || (hm.holdActive && hm.wantAutoAttack);
        if (!isAutoOrHold && !hm.holdFiredAndWaitingCastStop) {
            if (hm.autoCastPhase != AutoCastPhase::Idle && hm.autoCastPhase != AutoCastPhase::Done) {
                MAGIC_DEBUG_LOG(
                    "[FLOW] PumpCastPhase: hand={} UNEXPECTED SKIP phase={} autoActive={} holdActive={} wantAuto={} "
                    "holdFired={}",
                    IsLeft(hand) ? "Left" : "Right", static_cast<int>(hm.autoCastPhase), hm.autoActive, hm.holdActive,
                    hm.wantAutoAttack, hm.holdFiredAndWaitingCastStop);
            }
            return result;
        }

        if (hm.autoCastPhase == AutoCastPhase::Idle || hm.autoCastPhase == AutoCastPhase::Done) return result;

        auto* player = GetPlayer();
        if (!player) return result;

        const auto src =
            IsLeft(hand) ? RE::MagicSystem::CastingSource::kLeftHand : RE::MagicSystem::CastingSource::kRightHand;
        const auto* caster = GetMagicCaster(player, src);
        if (!caster) return result;

        const auto castStateEnum = caster->state.get();
        const auto casterState = std::to_underlying(castStateEnum);

#ifdef MAGIC_DEBUG_LOGGING
        const char* handStr = IsLeft(hand) ? "Left" : "Right";
        static float s_lastPumpLog[2] = {-2.f, -2.f};
        const int hi = IsLeft(hand) ? 0 : 1;
        const float secs = _aa.Secs(hand);
        const bool shouldLog = (secs < s_lastPumpLog[hi]) || (secs - s_lastPumpLog[hi] >= 1.0f);
        if (shouldLog) s_lastPumpLog[hi] = secs;
        if (shouldLog) {
            MAGIC_DEBUG_LOG(
                "[FLOW] PumpCastPhase: hand={} phase={} casterState={} aaHeld={} secs={:.2f} chargeComplete={}",
                handStr, static_cast<int>(hm.autoCastPhase), casterState, _aa.Held(hand), secs, hm.chargeComplete);
        }
#endif

        // Spec 020 (research R9): the start is confirmed once the hand's press or a held repeat ran the expected
        // action, accepted, and the caster reached kUnk02 or later. The cast start notification confirms on its own
        // (OnCasterStartCast).
        const bool castIsStable =
            std::to_underlying(castStateEnum) >= std::to_underlying(RE::MagicCaster::State::kUnk02);
        if (hm.autoCastPhase == AutoCastPhase::StartRequested && castIsStable && hm.actionAccepted) {
            MAGIC_DEBUG_LOG("[Trace] f={} start hand={} {} -> Casting why=confirm:caster state={}", _frameFacts.frame,
                            HandTag(hand), StartWaitName(hm.startWait), casterState);
            ConfirmAutoCastStarted(hand);
        }

        if (hm.autoCastPhase == AutoCastPhase::Casting) hm.castingElapsedSecs += dt > 0.f ? dt : 0.f;

        if (hm.autoActive && hm.autoCastPhase == AutoCastPhase::Casting && hm.waitingChargeComplete) {
            const auto id = (_session.activeSlot >= 0) ? Slots::GetSlotSpell(_session.activeSlot, hand) : 0;
            const auto* spell = id ? RE::TESForm::LookupByID<RE::SpellItem>(id) : nullptr;

            const bool skipCh = Config::MagicConfigAdapter::Get().SkipChanneling();
            bool chargeComplete = false;
            if (spell) {
                // Skip Channeling: the domain only decides; MagicAction::ForceChargeComplete performs the game write
                // (Constitution I). The cost the skipped charge leaves unpaid is recorded and charged only after the
                // spell fires (OnSpellFired): draining it during the charge makes the game cancel the cast (R1, R2).
                const bool eligible = skipCh && !hm.chargeSkipped && castStateEnum == RE::MagicCaster::State::kUnk02 &&
                                      spell->GetChargeTime() > 0.f && IsSkipChannelingType(DetectSpellType(spell));
                if (eligible && (_session.isDualCasting || _session.pairedHands)) {
                    // Dual cast, or the same spell in both hands without the perk (spec 020): PumpAutomatic forces
                    // both hands in the same frame, or neither (R11, FR-012).
                    result.chargeSkipEligible = true;
                } else if (eligible) {
                    hm.chargeSkipped = true;
                    hm.skipMagickaOwed =
                        SkippedChargeCost(caster, spell->GetChargeTime(), GetSpellMagickaCost(player, spell));
                    result.forceChargeComplete = true;
                    MAGIC_DEBUG_LOG(
                        "[FLOW] SkipChanneling: applied hand={} spell={:#010x} '{}' chargeTime={:.2f} "
                        "castingTimer={:.3f} cost={:.1f} casterCost={:.1f} owed={:.1f} magicka={:.1f}",
                        IsLeft(hand) ? "L" : "R", spell->GetFormID(), spell->GetName(), spell->GetChargeTime(),
                        caster->castingTimer, GetSpellMagickaCost(player, spell), caster->currentSpellCost,
                        hm.skipMagickaOwed, GetPlayerMagicka(player));
                } else {
                    chargeComplete = IsChargeComplete(caster, spell);
                }
            }

            if (chargeComplete) {
                MAGIC_DEBUG_LOG("[FLOW] PumpCastPhase: hand={} charge complete (skipCh={}) → WaitingChargeRelease",
                                handStr, skipCh);
#ifdef MAGIC_DEBUG_LOGGING
                // A dual-cast charge that completed without the skip, with the patch ON and a qualifying spell: say why
                // (spec 014, R7). The charge completes once per attempt, so this is written once.
                const Hand other = IsLeft(hand) ? Hand::Right : Hand::Left;
                if (_session.isDualCasting && skipCh && spell && spell->GetChargeTime() > 0.f &&
                    IsSkipChannelingType(DetectSpellType(spell)) && !hm.chargeSkipped &&
                    !ModeFor(other).chargeSkipped) {
                    const auto* partner = GetMagicCaster(player, IsLeft(hand)
                                                                     ? RE::MagicSystem::CastingSource::kRightHand
                                                                     : RE::MagicSystem::CastingSource::kLeftHand);
                    const char* reason = !IsCasterIdle(partner)          ? "partner busy"
                                         : !IsDualCastingCaster(caster) ? "no dual flag"
                                                                        : "never eligible";
                    MAGIC_DEBUG_LOG(
                        "[FLOW] SkipChanneling: not applied dual hand={} spell={:#010x} reason={} partnerState={} "
                        "flags={:#x}",
                        IsLeft(hand) ? "L" : "R", spell->GetFormID(), reason,
                        partner ? static_cast<int>(std::to_underlying(partner->state.get())) : -1,
                        caster->flags.underlying());
                }
#endif
                hm.autoCastPhase = AutoCastPhase::WaitingChargeRelease;
                hm.waitingChargeComplete = false;
                hm.chargeComplete = true;

                if (_aa.Held(hand)) {
                    const float held = (_aa.Secs(hand) > 0.f) ? _aa.Secs(hand) : 0.1f;
                    result.stopAttack = StopDispatchIntent{held};
                    _aa.Held(hand) = false;
                    _aa.Secs(hand) = 0.f;
                } else if (hm.needsManualFireInKReady) {
                    hm.needsManualFireInKReady = false;
                    result.stopAttack = StopDispatchIntent{0.1f};
                    MAGIC_DEBUG_LOG(
                        "[FLOW] PumpCastPhase: hand={} needsManualFireInKReady → stopAttack to fire from kReady",
                        handStr);
                }
            }
        }

        const bool autoModeEnded =
            hm.autoActive &&
            (hm.autoCastPhase == AutoCastPhase::Casting || hm.autoCastPhase == AutoCastPhase::WaitingChargeRelease) &&
            casterState == 0;
        const bool holdModeEnded = hm.holdFiredAndWaitingCastStop && casterState == 0;

        // Spec 020: the release was interrupted before the spell fired, and the caster is idle: the spell never left
        // the hand. Seen in every same-spell two-hand slot without the dual-cast perk: the game's MagicForceEquip,
        // about 0.1 s after the equip, interrupts the first hand's release when Skip Channeling made it that fast.
        // Retry the attempt once instead of finishing the hand; the safety limits still apply. Not in dual cast, where
        // both hands must restart together.
        if (autoModeEnded && hm.autoCastPhase == AutoCastPhase::WaitingChargeRelease && hm.releaseInterrupted &&
            !_session.isDualCasting) {
            hm.releaseInterrupted = false;
            if (!hm.releaseRetried) {
                hm.releaseRetried = true;
                hm.staleFireExpected = true;
                hm.autoCastPhase = AutoCastPhase::StartRequested;
                hm.waitingChargeComplete = false;
                hm.chargeComplete = false;
                hm.castingElapsedSecs = 0.f;
                hm.chargeSkipped = false;
                hm.skipMagickaOwed = 0.f;
                hm.actionAccepted = false;
                hm.startWait = StartWait::Pressed;
                hm.startRefusedFrame = 0;
                hm.equipHold = false;
                hm.startRetryFrame = 0;
                hm.restartReleaseFrame = _frameFacts.frame;
                _aa.Held(hand) = false;
                _aa.Secs(hand) = 0.f;
                hm.pendingRestartNextFrame = true;
                MAGIC_DEBUG_LOG(
                    "[FLOW] PumpCastPhase: hand={} release lost (interrupted before the fire) -> retry (DOWN next "
                    "frame)",
                    handStr);
                return result;
            }
            MAGIC_DEBUG_LOG("[FLOW] PumpCastPhase: hand={} release lost again -> finish (retry already used)", handStr);
        }

        if (autoModeEnded || holdModeEnded) {
            MAGIC_DEBUG_LOG("[FLOW] PumpCastPhase: hand={} cast ended (state=0 phase={} holdFired={})", handStr,
                            static_cast<int>(hm.autoCastPhase), hm.holdFiredAndWaitingCastStop);

            if (hm.pressActive) {
                hm.autoActive = false;
                hm.chargeComplete = false;
                hm.waitingChargeComplete = false;
                hm.autoCastPhase = AutoCastPhase::Done;
                MAGIC_DEBUG_LOG("[FLOW] PumpCastPhase: hand={} press-autocast done, staying equipped", handStr);
            } else {
                const float finished = FinishHand(hand);
                if (finished != -1.f) result.stopAttack = StopDispatchIntent{finished};
            }
        }

        return result;
    }

    StateExitResult MagicState::PumpSpellFireFinalize(float dt) {
        StateExitResult result{};

        if (!_session.active) {
            _left.waitingSpellFireFinalize = false;
            _left.spellFireFinalizeSecs = 0.f;
            _right.waitingSpellFireFinalize = false;
            _right.spellFireFinalizeSecs = 0.f;
            return result;
        }

        auto merge = [&](StateExitResult&& src) {
            if (!result.leftAttack) result.leftAttack = src.leftAttack;
            if (!result.rightAttack) result.rightAttack = src.rightAttack;
            if (!result.shout) result.shout = src.shout;

            if (!result.restorePlan && src.restorePlan) {
                result.restorePlan = std::move(src.restorePlan);
            }

            result.waitForSheatheRestore = result.waitForSheatheRestore || src.waitForSheatheRestore;
            result.waitForPendingRestore = result.waitForPendingRestore || src.waitForPendingRestore;
            result.waitForPowerRestore = result.waitForPowerRestore || src.waitForPowerRestore;
            result.finalizeAfterController = result.finalizeAfterController || src.finalizeAfterController;
            result.resetShoutAfterController = result.resetShoutAfterController || src.resetShoutAfterController;
        };

        constexpr float kSpellFireFinalizeDelay = 0.7f;

        auto pumpOne = [&](Hand hand) {
            auto& hm = ModeFor(hand);
            if (!hm.waitingSpellFireFinalize) return;

            hm.spellFireFinalizeSecs += dt > 0.f ? dt : 0.f;

            bool casterIdle = true;
            if (auto* player = GetPlayer()) {
                const auto src = IsLeft(hand) ? RE::MagicSystem::CastingSource::kLeftHand
                                              : RE::MagicSystem::CastingSource::kRightHand;
                if (const auto* caster = GetMagicCaster(player, src)) {
                    casterIdle = caster->state.get() == RE::MagicCaster::State::kNone;
                }
            }

            MAGIC_DEBUG_LOG("[FLOW] PumpSpellFireFinalize: hand={} timer={:.3f}/{:.3f} casterIdle={}",
                            IsLeft(hand) ? "Left" : "Right", hm.spellFireFinalizeSecs, kSpellFireFinalizeDelay,
                            casterIdle);

            if (!casterIdle && hm.spellFireFinalizeSecs < kSpellFireFinalizeDelay) return;

            MAGIC_DEBUG_LOG("[FLOW] PumpSpellFireFinalize: hand={} → TryFinalizeExit (casterIdle={} timer={:.3f})",
                            IsLeft(hand) ? "Left" : "Right", casterIdle, hm.spellFireFinalizeSecs);
            hm.waitingSpellFireFinalize = false;
            hm.spellFireFinalizeSecs = 0.f;

            merge(TryFinalizeExit());
        };

        using enum Hand;
        pumpOne(Left);
        pumpOne(Right);

        return result;
    }

    std::optional<StateExitResult> MagicState::OnAttackOutcomes(std::span<const AttackOutcome> outcomes) {
        for (const auto& o : outcomes) {
            if (!_session.active) break;
            if (o.phase == AttackPhase::Release) continue;
            auto& hm = ModeFor(o.hand);
            if (!IsPluginCast(hm)) continue;

            if (o.delivery == DeliveryClass::NotDeliveredPermanent) {
                MAGIC_DEBUG_LOG("[Trace] f={} start not-delivered hand={} reason={} -> ForceExit", o.frame,
                                HandTag(o.hand), ReasonName(o.reason));
                return ForceExit();
            }

            const bool starting = hm.autoCastPhase == AutoCastPhase::StartRequested && !hm.pendingRestartNextFrame;

            // Spec 020 (research R10): a menu or the pause kept the input from the game; MenuClosed retries it.
            if (o.delivery == DeliveryClass::NotDeliveredPaused) {
                if (starting && hm.startWait != StartWait::Paused) {
                    MAGIC_DEBUG_LOG("[Trace] f={} start hand={} {} -> Paused why=not-delivered:{}", o.frame,
                                    HandTag(o.hand), StartWaitName(hm.startWait), ReasonName(o.reason));
                    hm.startWait = StartWait::Paused;
                    hm.startRetryFrame = 0;
                }
                continue;
            }

            if (o.action == OutcomeAction::Accepted && o.expectedAction) {
                if (!hm.actionAccepted) {
                    MAGIC_DEBUG_LOG("[State] OnAttackOutcomes: hand={} cmd={} expected action accepted ({})",
                                    HandTag(o.hand), o.commandId,
                                    o.phase == AttackPhase::Press ? "press" : "held repeat");
                }
                hm.actionAccepted = true;
                // A held repeat started the cast while the hand waited: no retry (held repeats first, R10).
                if (starting && hm.startWait != StartWait::Pressed) {
                    MAGIC_DEBUG_LOG("[Trace] f={} start hand={} {} -> Pressed why=accepted cmd={}", o.frame,
                                    HandTag(o.hand), StartWaitName(hm.startWait), o.commandId);
                    hm.startWait = StartWait::Pressed;
                    hm.startRetryFrame = 0;
                    hm.equipHold = false;
                }
                continue;
            }

            // A refused action, or none and no caster progress: the game cannot start the cast now. Once the attempt's
            // action was accepted, a refused repeat only means the game is busy with that cast.
            if (!starting || hm.startWait != StartWait::Pressed || hm.actionAccepted) continue;
            const bool refused = o.action == OutcomeAction::Refused;
            if (!refused) {
                if (o.action != OutcomeAction::None) continue;
                if (CasterStateOf(GetPlayer(), o.hand) >= static_cast<int>(RE::MagicCaster::State::kUnk02)) continue;
            }
            BlockStart(o.hand, o.frame, _frameFacts.gameEquip, refused ? "refused" : "action-none");
        }
        return std::nullopt;
    }

    void MagicState::BlockStart(Hand hand, std::uint64_t frame, bool equipHold, [[maybe_unused]] std::string_view why) {
        auto& hm = ModeFor(hand);
        MAGIC_DEBUG_LOG("[Trace] f={} start hand={} {} -> Blocked why={} equip-hold={} caster={}", frame, HandTag(hand),
                        StartWaitName(hm.startWait), why, equipHold ? 1 : 0, CasterStateOf(GetPlayer(), hand));
        hm.startWait = StartWait::Blocked;
        hm.startRefusedFrame = frame;
        hm.equipHold = equipHold;
        hm.startRetryFrame = 0;
    }

    void MagicState::RetryStart(Hand hand, bool& release) {
        auto& hm = ModeFor(hand);
        hm.startWait = StartWait::Pressed;
        hm.startRefusedFrame = 0;
        hm.equipHold = false;
        hm.startRetryFrame = 0;
        hm.actionAccepted = false;
        hm.restartReleaseFrame = _frameFacts.frame;
        hm.pendingRestartNextFrame = true;
        if (_aa.Held(hand)) {
            _aa.Held(hand) = false;
            _aa.Secs(hand) = 0.f;
            release = true;
        }
    }

    CastSignalResult MagicState::OnCastSignals(std::span<const CastSignal> signals, std::uint64_t frame,
                                               bool heldByGame, bool equipOrDraw, bool gameEquip) {
        _frameFacts = {frame, heldByGame, equipOrDraw, gameEquip};

        CastSignalResult result;
        if (!_session.active) return result;

        bool menuClosed = false;
        std::array<bool, 2> interrupted{};
        for (const auto& sig : signals) {
            menuClosed = menuClosed || sig.kind == CastSignalKind::MenuClosed;
            if (sig.kind == CastSignalKind::Interrupt && sig.hand) interrupted[IsLeft(*sig.hand) ? 0 : 1] = true;
        }

        const auto isStarting = [&](Hand h) {
            const auto& hm = ModeFor(h);
            return !_session.handSwap.waiting && IsPluginCast(hm) && hm.autoCastPhase == AutoCastPhase::StartRequested &&
                   !hm.pendingRestartNextFrame;
        };

        // Dual cast (Constitution IV, G9): a hand is not retried while its partner's start already runs (its action
        // was accepted, or it is past StartRequested). With the dual-cast perk the game casts through one caster, and
        // the other hand never starts by design (spec 014, 015).
        const auto partnerBusy = [&](Hand h) {
            if (!_session.isDualCasting) return false;
            const Hand other = IsLeft(h) ? Hand::Right : Hand::Left;
            const auto& p = ModeFor(other);
            if (p.finished) return false;
            if (p.autoCastPhase > AutoCastPhase::StartRequested) return true;
            return p.autoCastPhase == AutoCastPhase::StartRequested && p.startWait == StartWait::Pressed &&
                   p.actionAccepted;
        };

        std::array<std::optional<CastSignalKind>, 2> retryWhy{};
        for (const Hand h : {Hand::Left, Hand::Right}) {
            if (!isStarting(h)) continue;
            auto& hm = ModeFor(h);
            const int i = IsLeft(h) ? 0 : 1;

            if (!signals.empty()) {
                hm.startQuietSecs = 0.f;
                hm.lastStartSignal = signals.back().kind;
            }

            if (interrupted[i] && hm.startWait == StartWait::Pressed) BlockStart(h, frame, gameEquip, "interrupt");

            if (hm.startWait == StartWait::Paused) {
                if (menuClosed) retryWhy[i] = CastSignalKind::MenuClosed;
                continue;
            }
            if (hm.startWait != StartWait::Blocked) continue;

            if (hm.startRetryFrame != 0 && frame >= hm.startRetryFrame) {
                if (partnerBusy(h)) {
                    hm.startRetryFrame = 0;
                } else {
                    retryWhy[i] = hm.lastStartSignal.value_or(CastSignalKind::ClipEnd);
                }
                continue;
            }

            // The first signal after the refusal frees the retry from the next frame on, so a held repeat can start the
            // cast first. A refusal during the game's own equip waits for the end of that equip.
            if (hm.startRetryFrame == 0 && frame > hm.startRefusedFrame && !partnerBusy(h)) {
                const CastSignal* freeing = nullptr;
                for (const auto& sig : signals) {
                    if (!hm.equipHold || sig.equip) {
                        freeing = &sig;
                        break;
                    }
                }
                if (freeing) {
                    hm.startRetryFrame = frame + 1;
                    hm.lastStartSignal = freeing->kind;
                    MAGIC_DEBUG_LOG("[Trace] f={} start hand={} retry freed signal={} equip-hold={} -> retry at f={}",
                                    frame, HandTag(h), ToString(freeing->kind), hm.equipHold ? 1 : 0,
                                    hm.startRetryFrame);
                }
            }
        }

        for (const Hand h : {Hand::Left, Hand::Right}) {
            const int i = IsLeft(h) ? 0 : 1;
            if (!retryWhy[i]) continue;
            RetryStart(h, IsLeft(h) ? result.releaseLeft : result.releaseRight);

            // Dual cast: the partner goes UP in the same frame and DOWN with this hand (Constitution IV).
            bool dual = false;
            const Hand other = IsLeft(h) ? Hand::Right : Hand::Left;
            if (_session.isDualCasting && !retryWhy[IsLeft(other) ? 0 : 1] && isStarting(other) && _aa.Held(other)) {
                RetryStart(other, IsLeft(other) ? result.releaseLeft : result.releaseRight);
                dual = true;
            }
            MAGIC_DEBUG_LOG("[Trace] f={} start retry hand={} signal={} dual={}", frame, HandTag(h),
                            ToString(*retryWhy[i]), dual ? 1 : 0);
        }
        return result;
    }

    SpellFiredResult MagicState::OnSpellFired(Hand hand) {
        SpellFiredResult result{};

        if (!_session.active) return result;

        auto& hm = ModeFor(hand);

        // Spec 020: after a lost release the game may still send that release's fire event, a few frames late. While
        // the retry is starting or charging it must not finish the hand or drain the owed magicka (draining during a
        // charge cancels it). The caster state cannot tell: a real fire event also arrives with the caster back in
        // kNone. So the hand's phase decides: once the retry has released (WaitingChargeRelease), the event counts.
        // The same holds before the retry, while the lost release is only marked (releaseInterrupted).
        if (hm.releaseInterrupted ||
            (hm.staleFireExpected && hm.autoCastPhase != AutoCastPhase::WaitingChargeRelease)) {
            hm.staleFireExpected = false;
            MAGIC_DEBUG_LOG("[State] OnSpellFired: hand={} late fire event of the lost release -> ignored (phase={})",
                            IsLeft(hand) ? "Left" : "Right", static_cast<int>(hm.autoCastPhase));
            return result;
        }
        hm.staleFireExpected = false;

        if (hm.chargeSkipped ||
            (_session.isDualCasting && ModeFor(IsLeft(hand) ? Hand::Right : Hand::Left).chargeSkipped)) {
            // The spell fired: charge the cost the skipped charge left unpaid (R2). In dual cast the first fire event
            // pays for both hands, because FinishHand below clears the other hand before its own event arrives. The
            // event's hand comes from the animation tag and need not be the forced hand: with one caster charging the
            // dual cast only that hand has chargeSkipped (spec 014, R3).
            float owed = std::exchange(hm.skipMagickaOwed, 0.f);
            if (_session.isDualCasting) {
                owed += std::exchange(ModeFor(IsLeft(hand) ? Hand::Right : Hand::Left).skipMagickaOwed, 0.f);
            }
            result.magickaToDrain = owed;
            MAGIC_DEBUG_LOG("[FLOW] SkipChanneling: fired hand={} magicka={:.1f} owed={:.1f}", IsLeft(hand) ? "L" : "R",
                            GetPlayerMagicka(GetPlayer()), owed);
        }

        MAGIC_DEBUG_LOG(
            "[State] OnSpellFired: hand={} autoActive={} chargeComplete={} pressActive={} finished={} isDual={}",
            IsLeft(hand) ? "Left" : "Right", hm.autoActive, hm.chargeComplete, hm.pressActive, hm.finished,
            _session.isDualCasting);

        if (!(hm.autoActive && !hm.finished && hm.chargeComplete)) return result;

        if (hm.pressActive) {
            hm.autoActive = false;
            hm.chargeComplete = false;
            hm.waitingChargeComplete = false;
            hm.autoCastPhase = AutoCastPhase::Done;

            // Spec 020: the hand stays after the fire, with or without a cooldown running; the second press ends it.
            return result;
        }

        if (_session.isDualCasting) {
            using enum IntegratedMagic::Hand;

            const float finishedL = FinishHand(Left);
            if (finishedL != -1.f) {
                result.leftAttack = SpellFiredResult::StopHandDispatchIntent{Left, finishedL};
            }

            const float finishedR = FinishHand(Right);
            if (finishedR != -1.f) {
                result.rightAttack = SpellFiredResult::StopHandDispatchIntent{Right, finishedR};
            }

            _session.isDualCasting = false;

            result.finalizeLeft = true;
            result.finalizeRight = true;
        } else {
            const float finished = FinishHand(hand);
            if (finished != -1.f) {
                if (IsLeft(hand))
                    result.leftAttack = SpellFiredResult::StopHandDispatchIntent{hand, finished};
                else
                    result.rightAttack = SpellFiredResult::StopHandDispatchIntent{hand, finished};
            }

            if (IsLeft(hand))
                result.finalizeLeft = true;
            else
                result.finalizeRight = true;
        }

        return result;
    }

    void MagicState::ScheduleSpellFireFinalize(Hand hand) {
        auto& hm = ModeFor(hand);
        hm.waitingSpellFireFinalize = true;
        hm.spellFireFinalizeSecs = 0.f;
    }

    bool MagicState::HandHoldsSlotSpell(Hand hand) const {
        const auto* spell = IsLeft(hand) ? _session.modeSpellLeft : _session.modeSpellRight;
        auto* player = GetPlayer();
        if (!spell || !player) return true;
        const auto* held = player->GetEquippedObject(IsLeft(hand));
        if (held == spell) return !CasterSpellMismatch(GetMagicCaster(player, SourceOf(hand)), spell);
        if (SpellClassify::IsTwoHandedSpell(spell) && player->GetEquippedObject(!IsLeft(hand)) == spell) return true;
        return held && held->Is(RE::FormType::Weapon) && SummonsWeapon(spell, held->GetFormID());
    }

    bool MagicState::IsHandSwapWatched() const {
        const auto& hs = _session.handSwap;
        if (!_session.active || !hs.active || hs.waiting) return false;
        bool starting = false;
        for (const Hand hand : {Hand::Left, Hand::Right}) {
            if (!HandIsRelevant(hand)) continue;
            const auto& hm = ModeFor(hand);
            if (hm.finished || hm.autoCastPhase > AutoCastPhase::StartRequested) return false;
            starting = starting || IsPluginCast(hm);
        }
        return starting || hs.watchSecs < kHandSwapWatchSecs;
    }

    void MagicState::PumpHandSwapWait(float dt, PumpAutomaticResult& result) {
        auto* player = GetPlayer();
        if (!player) return;
        auto& hs = _session.handSwap;
        const float step = dt > 0.f ? dt : 0.f;
        hs.waitSecs += step;

        const auto idOf = [](const RE::TESForm* form) { return form ? form->GetFormID() : RE::FormID{0}; };
        const auto left = idOf(player->GetEquippedObject(true));
        const auto right = idOf(player->GetEquippedObject(false));
        const bool queued = HasQueuedEquips(player);
        const bool changed = left != hs.left || right != hs.right || queued != hs.queued;
        hs.left = left;
        hs.right = right;
        hs.queued = queued;
        if (changed || queued || GetEquippedTwoHandedWeapon(player)) {
            hs.stableSecs = 0.f;
            hs.stableFrames = 0;
        } else {
            hs.stableSecs += step;
            ++hs.stableFrames;
        }

        const bool settled = hs.stableSecs >= kHandSwapStableSecs && hs.stableFrames >= kHandSwapStableFrames;
        if (!settled && hs.waitSecs < kMaxHandSwapWaitSecs) return;

        MAGIC_DEBUG_LOG("[State] HandSwap: {} after {:.2f}s queued={} reequip={} {}", settled ? "settled" : "timeout",
                        hs.waitSecs, queued ? 1 : 0, hs.reequip ? 1 : 0, DescribeHandsForLog(player));
        hs.waiting = false;
        hs.watchSecs = 0.f;

        if (hs.reequip) {
            SlotEquipPlan plan{};
            plan.skipAnim = Config::MagicConfigAdapter::Get().SkipEquipAnimation();
            for (const Hand hand : {Hand::Right, Hand::Left}) {
                if (HandHoldsSlotSpell(hand)) continue;
                plan.spellsToEquip.push_back({IsLeft(hand) ? _session.modeSpellLeft : _session.modeSpellRight, hand});
            }
            result.equipSlot = std::move(plan);
            return;
        }

        // What the game gave back to the hands counts as what they held before the slot (spec 019).
        const auto spellIn = [&](bool leftHand) -> RE::MagicItem* {
            auto* form = player->GetEquippedObject(leftHand);
            return form ? form->As<RE::SpellItem>() : nullptr;
        };
        result.equipSlot = PlanSlotEquip(hs.sheathed, true, spellIn(false), spellIn(true));
    }

    bool MagicState::RepairHandSwap(PumpAutomaticResult& result) {
        auto& hs = _session.handSwap;
        MAGIC_DEBUG_LOG("[State] HandSwap: slot spell lost {:.2f}s after the equip, repair {}/{} {}", hs.watchSecs,
                        hs.repairs + 1, kMaxHandSwapRepairs, DescribeHandsForLog(GetPlayer()));
        if (hs.repairs >= kMaxHandSwapRepairs) {
            MAGIC_DEBUG_LOG("[State] HandSwap: repairs used up -> ForceExit");
            return false;
        }
        ++hs.repairs;

        for (const Hand hand : {Hand::Left, Hand::Right}) {
            ModeFor(hand).pendingRestartNextFrame = false;
            if (!_aa.Held(hand)) continue;
            const StopDispatchIntent stop{(_aa.Secs(hand) > 0.f) ? _aa.Secs(hand) : 0.1f};
            (IsLeft(hand) ? result.stopLeftAttack : result.stopRightAttack) = stop;
            _aa.Held(hand) = false;
            _aa.Secs(hand) = 0.f;
        }
        StartHandSwapWait(true);
        return true;
    }

    PumpAutomaticResult MagicState::PumpAutomatic(float dt) {
        PumpAutomaticResult result{};

        auto mergeExit = [&](StateExitResult&& src) {
            if (src.leftAttack && !result.stopLeftAttack)
                result.stopLeftAttack = StopDispatchIntent{src.leftAttack->heldSecs};

            if (src.rightAttack && !result.stopRightAttack)
                result.stopRightAttack = StopDispatchIntent{src.rightAttack->heldSecs};

            if (src.shout && !result.stopShout) result.stopShout = StopDispatchIntent{src.shout->heldSecs};

            if (!result.restorePlan && src.restorePlan) result.restorePlan = std::move(src.restorePlan);

            result.finalizeAfterExecution = result.finalizeAfterExecution || src.finalizeAfterController;

            result.resetShoutAfterExecution = result.resetShoutAfterExecution || src.resetShoutAfterController;
        };

        auto mergeForceExit = [&](StateExitResult&& src) {
            if (src.leftAttack && !result.stopLeftAttack)
                result.stopLeftAttack = StopDispatchIntent{src.leftAttack->heldSecs};

            if (src.rightAttack && !result.stopRightAttack)
                result.stopRightAttack = StopDispatchIntent{src.rightAttack->heldSecs};

            if (src.shout && !result.stopShout) result.stopShout = StopDispatchIntent{src.shout->heldSecs};

            if (!result.restorePlan && src.restorePlan) result.restorePlan = std::move(src.restorePlan);

            result.finalizeAfterExecution = result.finalizeAfterExecution || src.finalizeAfterController;

            result.resetShoutAfterExecution = result.resetShoutAfterExecution || src.resetShoutAfterController;
        };

        auto mergePumpPhase = [&](Hand hand, const PumpCastPhaseResult& src) {
            if (src.startAttack) {
                if (IsLeft(hand))
                    result.startLeftAttack = true;
                else
                    result.startRightAttack = true;
            }
            if (src.retryAttack) {
                if (IsLeft(hand))
                    result.retryLeftAttack = true;
                else
                    result.retryRightAttack = true;
            }
            if (src.forceChargeComplete) {
                if (IsLeft(hand))
                    result.forceChargeLeft = true;
                else
                    result.forceChargeRight = true;
            }
            if (src.stopAttack) {
                if (IsLeft(hand)) {
                    if (!result.stopLeftAttack) result.stopLeftAttack = StopDispatchIntent{src.stopAttack->heldSecs};
                } else {
                    if (!result.stopRightAttack) result.stopRightAttack = StopDispatchIntent{src.stopAttack->heldSecs};
                }
            }
        };

        if (_restore.pendingPowerRestore) {
            if (_restore.pendingPowerRestoreDelaySecs > 0.f) {
                _restore.pendingPowerRestoreDelaySecs -= dt > 0.f ? dt : 0.f;
                return result;
            }

            MAGIC_DEBUG_LOG("[State] PumpAutomatic: pendingPowerRestore -> RestoreSnapshot");

            _restore.pendingPowerRestore = false;
            _restore.pendingPowerRestoreDelaySecs = 0.f;

            if (auto* player = GetPlayer()) {
                auto plan = BuildRestoreSnapshotPlan(player);
                if (plan.valid) {
                    result.restorePlan = std::move(plan);
                    result.finalizeAfterExecution = true;
                }
            }

            return result;
        }

        if (_restore.pendingRestoreAfterSheathe) {
            if (auto* player = GetPlayer()) {
                _restore.sheatheWaitSecs += dt > 0.f ? dt : 0.f;

                const auto ws = player->AsActorState()->GetWeaponState();
                const bool sheatheInProgress =
                    ws == RE::WEAPON_STATE::kWantToSheathe || ws == RE::WEAPON_STATE::kSheathing;
                const bool timedOut =
                    _restore.sheatheWaitSecs >= RestoreContext::kSheatheWaitTimeoutSec && !sheatheInProgress;
                const bool giveUp =
                    player->IsInCombat() || ws == RE::WEAPON_STATE::kWantToDraw || timedOut;

                if (_restore.sheatheAnimComplete || giveUp) {
                    _restore.sheatheWaitSecs = 0.f;

                    MAGIC_DEBUG_LOG(
                        "[State] PumpAutomatic: pendingRestoreAfterSheathe -> restore (giveUp={} ws={})", giveUp,
                        static_cast<int>(std::to_underlying(ws)));

                    _restore.pendingRestoreAfterSheathe = false;
                    _restore.sheatheAnimComplete = false;

                    auto plan = BuildRestoreSnapshotPlan(player);
                    if (plan.valid) {
                        result.restorePlan = std::move(plan);
                        result.finalizeAfterExecution = true;
                    }

                    ResetSessionState();
                }
            }

            return result;
        }

        if (_restore.pendingRestore) {
            MAGIC_DEBUG_LOG("[State] PumpAutomatic: pendingRestore -> RestoreSnapshot + deactivate");

            _restore.pendingRestore = false;

            if (auto* player = GetPlayer()) {
                if (_shout.held) {
                    const float held = (_shout.heldSecs > 0.f) ? _shout.heldSecs : 0.1f;
                    result.stopShout = StopDispatchIntent{held};
                    _shout.held = false;
                    _shout.heldSecs = 0.f;
                }

                auto plan = BuildRestoreSnapshotPlan(player);
                if (plan.valid) {
                    result.restorePlan = std::move(plan);
                    result.finalizeAfterExecution = true;
                }
            }

            ResetSessionState();
            return result;
        }

        using enum Hand;

        // A two-handed weapon left the hands: nothing is equipped or pressed until they are settled.
        if (_session.active && _session.handSwap.waiting) {
            if (AllRelevantHandsFinished()) {
                _session.handSwap = {};
                _inSlotSetup = false;
            } else if (ShouldForceInterrupt()) {
                MAGIC_DEBUG_LOG("[State] HandSwap: ShouldForceInterrupt -> ForceExit");
                mergeForceExit(ForceExit());
                return result;
            } else {
                PumpHandSwapWait(dt, result);
                return result;
            }
        }

        // Spec 019: a two-spell slot activated sheathed waits for the left-hand draw before its right spell is equipped
        // and both hands are pressed. No hand is pressed meanwhile, so the cast phases are not pumped. Bounded by
        // kMaxDeferredRightEquipSecs: the spell is then equipped anyway and the retry bound takes over.
        if (_session.active && _session.deferredRightSpell) {
            if (_left.finished && _right.finished) {
                MAGIC_DEBUG_LOG("[State] DeferredRight: both hands finished -> right spell {:#010x} dropped",
                                _session.deferredRightSpell->GetFormID());
                _session.ClearDeferredRight();
            } else {
                auto* player = GetPlayer();
                _session.deferredRightWaitSecs += dt > 0.f ? dt : 0.f;
                const auto ws = player ? player->AsActorState()->GetWeaponState() : RE::WEAPON_STATE::kDrawn;
                const bool drawn = (ws == RE::WEAPON_STATE::kDrawn);
                if (drawn || _session.deferredRightWaitSecs >= kMaxDeferredRightEquipSecs) {
                    MAGIC_DEBUG_LOG("[State] DeferredRight: spell={:#010x} equip after {:.2f}s ({}, ws={})",
                                    _session.deferredRightSpell->GetFormID(), _session.deferredRightWaitSecs,
                                    drawn ? "drawn" : "timeout", static_cast<int>(std::to_underlying(ws)));
                    result.equipDeferredRight = _session.deferredRightSpell;
                    _session.ClearDeferredRight();
                    return result;
                }
                if (ShouldForceInterrupt()) {
                    MAGIC_DEBUG_LOG("[State] DeferredRight: ShouldForceInterrupt -> ForceExit");
                    mergeForceExit(ForceExit());
                }
                return result;
            }
        }

        if (IsHandSwapWatched()) {
            _session.handSwap.watchSecs += dt > 0.f ? dt : 0.f;
            if (!HandHoldsSlotSpell(Left) || !HandHoldsSlotSpell(Right)) {
                if (!RepairHandSwap(result)) mergeForceExit(ForceExit());
                return result;
            }
        }

        // Safety limits (spec 020, research R12; they replace the spec 005 retry bound and the spec 007 equip pause): a
        // plugin-cast hand whose start is not confirmed after kMaxCastStartSecs of quiet time or kMaxCastStartTotalSecs
        // in all ends the session through the same exit as the safety timeout. ForceExit ends both hands in dual cast.
        // A hand left idle because its partner carries the dual cast (dual-cast perk, spec 014) is not a failed start
        // (spec 015, clarification of 2026-12-07).
        for (const Hand h : {Left, Right}) {
            const auto& hm = ModeFor(h);
            if (!_session.active || !IsPluginCast(hm) || hm.autoCastPhase != AutoCastPhase::StartRequested) continue;
            const bool quiet = hm.startQuietSecs >= kMaxCastStartSecs;
            const bool total = hm.startTotalSecs >= kMaxCastStartTotalSecs;
            if ((!quiet && !total) || PartnerCarriesDualCast(h)) continue;
#ifdef MAGIC_DEBUG_LOGGING
            auto* player = GetPlayer();
            const int ws = player ? static_cast<int>(std::to_underlying(player->AsActorState()->GetWeaponState())) : -1;
            MAGIC_DEBUG_LOG(
                "[Trace] f={} start safety-limit hand={} limit={} quiet={:.2f} total={:.2f} last={} wait={} caster={} "
                "ws={}",
                _frameFacts.frame, HandTag(h), quiet ? "quiet" : "total", hm.startQuietSecs, hm.startTotalSecs,
                hm.lastStartSignal ? ToString(*hm.lastStartSignal) : std::string_view{"-"}, StartWaitName(hm.startWait),
                CasterStateOf(player, h), ws);
#endif
            mergeForceExit(ForceExit());
            return result;
        }

        const auto leftPhase = PumpCastPhase(Left, dt);
        const auto rightPhase = PumpCastPhase(Right, dt);
        mergePumpPhase(Left, leftPhase);
        mergePumpPhase(Right, rightPhase);

        // Skip Channeling in dual cast (Constitution IV): two charging casters are forced together in the same frame,
        // never one of them alone (spec 002 R11, FR-012). With the dual-cast perk the game charges the dual cast through
        // one caster, flagged kDualCasting, while the other stays idle: that hand is forced alone (spec 014, R2). Either
        // hand's chargeSkipped means this attempt already used its skip (R5).
        if (_session.isDualCasting && !_left.chargeSkipped && !_right.chargeSkipped) {
            if (leftPhase.chargeSkipEligible && rightPhase.chargeSkipEligible) {
                // Two casters charging: force both.
                _left.chargeSkipped = true;
                _right.chargeSkipped = true;
                result.forceChargeLeft = true;
                result.forceChargeRight = true;
                if (auto* player = GetPlayer()) {
                    const auto* cL = GetMagicCaster(player, RE::MagicSystem::CastingSource::kLeftHand);
                    const auto* cR = GetMagicCaster(player, RE::MagicSystem::CastingSource::kRightHand);
                    const auto id = (_session.activeSlot >= 0) ? Slots::GetSlotSpell(_session.activeSlot, Left) : 0;
                    const auto* sp = id ? RE::TESForm::LookupByID<RE::SpellItem>(id) : nullptr;
                    if (sp) {
                        // Each hand owes half of the dual-cast cost (cost × dual multiplier, as SlotCostUtil computes
                        // it).
                        const float handCost =
                            GetSpellMagickaCost(player, sp) * GetDualCastCostMultiplier(player, sp) * 0.5f;
                        _left.skipMagickaOwed = SkippedChargeCost(cL, sp->GetChargeTime(), handCost);
                        _right.skipMagickaOwed = SkippedChargeCost(cR, sp->GetChargeTime(), handCost);
                    }
                    MAGIC_DEBUG_LOG(
                        "[FLOW] SkipChanneling: applied dual L+R spell={:#010x} '{}' castingTimerL={:.3f} "
                        "castingTimerR={:.3f} casterCostL={:.1f} casterCostR={:.1f} owedL={:.1f} owedR={:.1f} "
                        "magicka={:.1f}",
                        id, sp ? sp->GetName() : "<null>", cL ? cL->castingTimer : -1.f, cR ? cR->castingTimer : -1.f,
                        cL ? cL->currentSpellCost : -1.f, cR ? cR->currentSpellCost : -1.f, _left.skipMagickaOwed,
                        _right.skipMagickaOwed, GetPlayerMagicka(player));
                }
            } else if (leftPhase.chargeSkipEligible != rightPhase.chargeSkipEligible) {
                // One caster charging the dual cast: force that hand alone, only while the partner caster is idle and
                // this caster carries the dual-cast flag (R2). Otherwise nothing is forced this frame.
                const Hand h = leftPhase.chargeSkipEligible ? Left : Right;
                if (auto* player = GetPlayer()) {
                    const auto* cH = GetMagicCaster(player, IsLeft(h) ? RE::MagicSystem::CastingSource::kLeftHand
                                                                      : RE::MagicSystem::CastingSource::kRightHand);
                    const auto* cP = GetMagicCaster(player, IsLeft(h) ? RE::MagicSystem::CastingSource::kRightHand
                                                                      : RE::MagicSystem::CastingSource::kLeftHand);
                    const auto id = (_session.activeSlot >= 0) ? Slots::GetSlotSpell(_session.activeSlot, h) : 0;
                    const auto* sp = id ? RE::TESForm::LookupByID<RE::SpellItem>(id) : nullptr;
                    if (sp && IsCasterIdle(cP) && IsDualCastingCaster(cH)) {
                        // The forced hand owes the skipped part of the whole dual-cast cost; the partner owes nothing
                        // (R3). OnSpellFired pays it whichever hand the fire event names.
                        const float cost = GetSpellMagickaCost(player, sp);
                        const float mult = GetDualCastCostMultiplier(player, sp);
                        auto& hm = ModeFor(h);
                        hm.chargeSkipped = true;
                        hm.skipMagickaOwed = SkippedChargeCost(cH, sp->GetChargeTime(), cost * mult);
                        if (IsLeft(h)) {
                            result.forceChargeLeft = true;
                        } else {
                            result.forceChargeRight = true;
                        }
                        MAGIC_DEBUG_LOG(
                            "[FLOW] SkipChanneling: applied dual hand={} (one caster) spell={:#010x} '{}' "
                            "chargeTime={:.2f} castingTimer={:.3f} cost={:.1f} mult={:.2f} casterCost={:.1f} "
                            "flags={:#x} partnerState={} owed={:.1f} magicka={:.1f}",
                            IsLeft(h) ? "L" : "R", id, sp->GetName(), sp->GetChargeTime(), cH->castingTimer, cost, mult,
                            cH->currentSpellCost, cH->flags.underlying(), std::to_underlying(cP->state.get()),
                            hm.skipMagickaOwed, GetPlayerMagicka(player));
                    }
                }
            }
        }

        // Spec 020: the same spell in both hands without the dual-cast perk. The two casts are separate, but forced
        // apart the first hand fires alone, and the game's MagicForceEquip (after the two-hand equip) or
        // MagicWeap_ForceEquip (after the first bound weapon summon) kills the other hand's release. So both charges
        // are forced in the same frame, or neither: a hand charging alone charges normally. Each hand owes the skipped
        // part of its own cost and pays it when its own spell fires.
        if (_session.pairedHands && !_left.chargeSkipped && !_right.chargeSkipped && leftPhase.chargeSkipEligible &&
            rightPhase.chargeSkipEligible) {
            if (auto* player = GetPlayer()) {
                const auto* cL = GetMagicCaster(player, RE::MagicSystem::CastingSource::kLeftHand);
                const auto* cR = GetMagicCaster(player, RE::MagicSystem::CastingSource::kRightHand);
                const auto id = (_session.activeSlot >= 0) ? Slots::GetSlotSpell(_session.activeSlot, Left) : 0;
                const auto* sp = id ? RE::TESForm::LookupByID<RE::SpellItem>(id) : nullptr;
                if (sp) {
                    const float cost = GetSpellMagickaCost(player, sp);
                    _left.chargeSkipped = true;
                    _right.chargeSkipped = true;
                    _left.skipMagickaOwed = SkippedChargeCost(cL, sp->GetChargeTime(), cost);
                    _right.skipMagickaOwed = SkippedChargeCost(cR, sp->GetChargeTime(), cost);
                    result.forceChargeLeft = true;
                    result.forceChargeRight = true;
                    MAGIC_DEBUG_LOG(
                        "[FLOW] SkipChanneling: applied paired L+R spell={:#010x} '{}' castingTimerL={:.3f} "
                        "castingTimerR={:.3f} cost={:.1f} owedL={:.1f} owedR={:.1f} magicka={:.1f}",
                        id, sp->GetName(), cL ? cL->castingTimer : -1.f, cR ? cR->castingTimer : -1.f, cost,
                        _left.skipMagickaOwed, _right.skipMagickaOwed, GetPlayerMagicka(player));
                }
            }
        }

        mergeExit(PumpSpellFireFinalize(dt));

        if (!_session.active) return result;

        {
            static float sDumpAccum = 0.f;
            sDumpAccum += dt > 0.f ? dt : 0.f;
            if (sDumpAccum >= 2.0f) {
                sDumpAccum = 0.f;
                if ((_left.autoActive && !_left.finished) || (_right.autoActive && !_right.finished)) {
                    MAGIC_DEBUG_LOG(
                        "[State] PumpAutomatic: HEARTBEAT slot={} "
                        "L(auto={} charge={} charged={} aaHeld={} secs={:.1f} phase={}) "
                        "R(auto={} charge={} charged={} aaHeld={} secs={:.1f} phase={})",
                        _session.activeSlot, _left.autoActive, _left.waitingChargeComplete, _left.chargeComplete,
                        _aa.heldLeft, _aa.secsLeft, static_cast<int>(_left.autoCastPhase), _right.autoActive,
                        _right.waitingChargeComplete, _right.chargeComplete, _aa.heldRight, _aa.secsRight,
                        static_cast<int>(_right.autoCastPhase));
                }
            }
        }

        if (ShouldForceInterrupt()) {
            MAGIC_DEBUG_LOG("[State] PumpAutomatic: ShouldForceInterrupt -> ForceExit");
            mergeForceExit(ForceExit());
            return result;
        }

        _session.activeTimeoutSecs += dt > 0.f ? dt : 0.f;
        if (_session.activeTimeoutSecs > kMaxActiveTimeoutSecs) {
            // Spec 017 (clarification option A, R9): a slot holding its summoned bound weapon is not hung; the timer
            // restarts instead. Once the weapon is gone, the timeout is again the fallback exit.
            if (IsBoundWeaponHeld()) {
                MAGIC_DEBUG_LOG(
                    "[State] PumpAutomatic: TIMEOUT skipped, bound weapon in hand slot={} -> timer restarted",
                    _session.activeSlot);
                _session.activeTimeoutSecs = 0.f;
            } else {
                MAGIC_DEBUG_LOG("[State] PumpAutomatic: TIMEOUT -> ForceExit");
                mergeForceExit(ForceExit());
                return result;
            }
        }

        // Spec 018 (FR-013, contract section 3): a shout or power the voice has not started within 1.5 s of unpaused
        // time ends the slot, instead of waiting for the 30 s timeout.
        if (_shout.modeShoutID != 0 && !_shout.finished && !_shout.started) {
            auto* player = GetPlayer();
            if (IsVoiceStarted(player, RE::TESForm::LookupByID(_shout.modeShoutID))) {
                _shout.started = true;
                MAGIC_DEBUG_LOG(
                    "[State] ShoutStart: slot={} form={:#010x} started after {:.2f}s (caster={} spell={:#010x})",
                    _session.activeSlot, _shout.modeShoutID, _shout.startWaitSecs,
                    static_cast<int>(VoiceCasterState(player)), VoiceCasterSpell(player));
            } else {
#ifdef MAGIC_DEBUG_LOGGING
                if (_shout.startWaitSecs == 0.f && VoiceCasterState(player) != RE::MagicCaster::State::kNone) {
                    MAGIC_DEBUG_LOG(
                        "[State] ShoutStart: slot={} form={:#010x} voice busy with spell={:#010x} -> not this slot's "
                        "start",
                        _session.activeSlot, _shout.modeShoutID, VoiceCasterSpell(player));
                }
#endif
                _shout.startWaitSecs += dt > 0.f ? dt : 0.f;
                if (_shout.startWaitSecs >= kMaxShoutStartSecs) {
                    MAGIC_DEBUG_LOG("[State] ShoutStart: slot={} form={:#010x} did not start in {:.2f}s -> ForceExit",
                                    _session.activeSlot, _shout.modeShoutID, _shout.startWaitSecs);
                    if (_shout.held) {
                        result.stopShout = StopDispatchIntent{(_shout.heldSecs > 0.f) ? _shout.heldSecs : 0.1f};
                        _shout.held = false;
                        _shout.heldSecs = 0.f;
                    }
                    _shout.finished = true;
                    mergeForceExit(ForceExit());
                    return result;
                }
            }
        }

        if (_shout.modeShoutID != 0 && _shout.isPower && _shout.held && !_shout.finished) {
            const auto ss = Config::MagicConfigAdapter::Get().GetSpellSettings(_shout.modeShoutID);
            if (ss && ss->mode == ActivationMode::Automatic) {
                constexpr float kPowerAutoDuration = 0.2f;
                _shout.powerAutoSecs += dt > 0.f ? dt : 0.f;

                MAGIC_DEBUG_LOG("[State] PumpAutomatic: power auto secs={:.3f}/{:.3f}", _shout.powerAutoSecs,
                                kPowerAutoDuration);

                if (_shout.powerAutoSecs >= kPowerAutoDuration) {
                    MAGIC_DEBUG_LOG("[State] PumpAutomatic: power auto duration elapsed -> StopShoutPress + finish");

                    if (_shout.held) {
                        const float held = (_shout.heldSecs > 0.f) ? _shout.heldSecs : 0.1f;
                        result.stopShout = StopDispatchIntent{held};
                        _shout.held = false;
                        _shout.heldSecs = 0.f;
                    }

                    _shout.finished = true;
                    mergeExit(TryFinalizeExit());
                }
            }
        }

        return result;
    }

    void MagicState::OnCasterStartCast(Hand hand, const RE::MagicItem* spell,
                                       RE::MagicSystem::CastingType
#ifdef MAGIC_DEBUG_LOGGING
                                           type
#endif
    ) {
        if (!_session.active) return;

        auto& hm = ModeFor(hand);
        const auto* expected = IsLeft(hand) ? _session.modeSpellLeft : _session.modeSpellRight;
        if (!expected || spell != expected) return;

        if (!(hm.autoActive || (hm.holdActive && hm.wantAutoAttack))) return;
        if (hm.finished) return;

        MAGIC_DEBUG_LOG("[State] OnCasterStartCast: hand={} phase={} type={} spell={:#010x}",
                        IsLeft(hand) ? "Left" : "Right", static_cast<int>(hm.autoCastPhase), static_cast<int>(type),
                        spell ? spell->GetFormID() : 0u);

        // Spec 020 (research R9): the cast start of the slot's spell confirms the start, with or without the action
        // (a concentration cast starts before its held repeat's action is linked).
        if (hm.autoCastPhase == AutoCastPhase::StartRequested) {
            MAGIC_DEBUG_LOG("[Trace] f={} start hand={} {} -> Casting why=confirm:startcast", _frameFacts.frame,
                            HandTag(hand), StartWaitName(hm.startWait));
            ConfirmAutoCastStarted(hand);
        }
    }

    CastInterruptResult MagicState::OnCasterInterrupt(Hand hand, const RE::MagicItem* spell,
                                                      bool
#ifdef MAGIC_DEBUG_LOGGING
                                                          depleteEnergy
#endif
    ) {
        CastInterruptResult result;
        if (!_session.active) return result;

        auto& hm = ModeFor(hand);
        const auto* expected = IsLeft(hand) ? _session.modeSpellLeft : _session.modeSpellRight;
        if (!expected) return result;
        if (spell && spell != expected) return result;

        if (!(hm.autoActive || (hm.holdActive && hm.wantAutoAttack))) return result;
        if (hm.finished) return result;

        // Spec 020: an interruption after the release was sent and before the spell fired. Nothing to send now;
        // PumpCastPhase retries the attempt once the caster is idle without a fire.
        if (hm.autoCastPhase == AutoCastPhase::WaitingChargeRelease && hm.autoActive) {
            if (!hm.releaseInterrupted) {
                hm.releaseInterrupted = true;
                MAGIC_DEBUG_LOG(
                    "[State] OnCasterInterrupt: hand={} release interrupted before the fire depleteEnergy={} -> retry "
                    "once the caster is idle",
                    IsLeft(hand) ? "Left" : "Right", depleteEnergy);
            }
            return result;
        }

        if (hm.autoCastPhase != AutoCastPhase::StartRequested && hm.autoCastPhase != AutoCastPhase::Casting)
            return result;

        MAGIC_DEBUG_LOG(
            "[State] OnCasterInterrupt: hand={} phase={} wait={} depleteEnergy={} castingSecs={:.3f} "
            "gameEquip={}",
            IsLeft(hand) ? "Left" : "Right", static_cast<int>(hm.autoCastPhase), StartWaitName(hm.startWait),
            depleteEnergy, hm.castingElapsedSecs, _frameFacts.gameEquip);

        // Spec 020 (research R10): before the confirmation, the Interrupt signal blocks the start (OnCastSignals) and
        // a later signal retries it. Nothing to send here.
        if (hm.autoCastPhase == AutoCastPhase::StartRequested) return result;

        // Spec 020 (research R9, Q0.6): the game's own equip (MagicForceEquip about 0.1 s after a two-hand equip) kills
        // a cast it just let start. That is not an interruption of a confirmed cast: the hand goes back to Blocked
        // until the equip ends, even after Skip Channeling forced the charge (its cost is paid only after a fire).
        if (_frameFacts.gameEquip) {
            hm.autoCastPhase = AutoCastPhase::StartRequested;
            hm.waitingChargeComplete = false;
            hm.chargeComplete = false;
            hm.castingElapsedSecs = 0.f;
            hm.chargeSkipped = false;
            hm.skipMagickaOwed = 0.f;
            hm.actionAccepted = false;
            hm.needsManualFireInKReady = false;
            hm.pendingRestartNextFrame = false;
            BlockStart(hand, _frameFacts.frame, true, "interrupt:game-equip");
            return result;
        }

        // Skip Channeling forced this charge: an interruption now is a real failure. Retrying would repeat it (the
        // restart loop), so finish the hand(s) and let the finalize path restore (R3).
        if (hm.chargeSkipped) {
            MAGIC_DEBUG_LOG("[FLOW] SkipChanneling: interrupted after skip hand={} magicka={:.1f} -> finish (no retry)",
                            IsLeft(hand) ? "L" : "R", GetPlayerMagicka(GetPlayer()));
            FinishAndFinalize(hand, result);
            if (_session.isDualCasting) {
                const Hand other = IsLeft(hand) ? Hand::Right : Hand::Left;
                if (!ModeFor(other).finished) FinishAndFinalize(other, result);
            }
            return result;
        }

        // A real interruption of a confirmed cast (FR-017: never retried): finish the hand (and its dual-cast partner)
        // and schedule the finalize, so the session ends once nothing is left (spec 005, R12).
        MAGIC_DEBUG_LOG("[State] OnCasterInterrupt: hand={} real interrupt -> finish + finalize session",
                        IsLeft(hand) ? "Left" : "Right");
        FinishAndFinalize(hand, result);
        if (_session.isDualCasting) {
            const Hand other = IsLeft(hand) ? Hand::Right : Hand::Left;
            if (!ModeFor(other).finished) FinishAndFinalize(other, result);
        }
        return result;
    }

    void MagicState::FinishAndFinalize(Hand hand, CastInterruptResult& result) {
        const float finished = FinishHand(hand);
        if (IsLeft(hand))
            result.finishedLeft = finished;
        else
            result.finishedRight = finished;
        ScheduleSpellFireFinalize(hand);
    }

    // ---- Spell cooldowns (spec 012) ----

    std::optional<int> MagicState::AttributeRelease(Hand hand, const RE::MagicItem* spell) const {
        if (!_session.active || !spell) return std::nullopt;
        const auto* expected = IsLeft(hand) ? _session.modeSpellLeft : _session.modeSpellRight;
        if (!expected || expected->GetFormID() != spell->GetFormID()) return std::nullopt;
        return _session.activeSlot;
    }

    bool MagicState::StartSpellCooldown(std::uint32_t spellID, int slot) {
        auto& cfg = Config::MagicConfigAdapter::Get();
        if (!cfg.SpellCooldownsEnabled() || spellID == 0) return false;

        const auto* spell = RE::TESForm::LookupByID<RE::SpellItem>(spellID);
        if (!spell) return false;

        const auto cv = cfg.ResolveCooldown(spell);
#ifdef MAGIC_DEBUG_LOGGING
        const std::string from = cv.fromFile ? std::string("file")
                                             : std::format("table {}/{}", CooldownTypeName(CooldownTypeIndex(cv.type)),
                                                           SpellLevelName(cv.level));
#endif
        if (cv.secs <= 0.f) {
            MAGIC_DEBUG_LOG("[Cooldown] none: spell={:#010x} '{}' secs=0 from={}", spellID, spell->GetName(), from);
            return false;
        }

        auto& store = SpellCooldowns::Get();
        if (store.Start(spellID, cv.secs, slot)) {
            MAGIC_DEBUG_LOG("[Cooldown] start: spell={:#010x} '{}' slot={} secs={:.1f} from={}", spellID,
                            spell->GetName(), slot, cv.secs, from);
        } else {
            MAGIC_DEBUG_LOG("[Cooldown] already running: spell={:#010x} remaining={:.1f}s", spellID,
                            store.Get(spellID) ? store.Get(spellID)->remainingSecs : 0.f);
        }
        return true;
    }

    void MagicState::StartSlotCooldown(int slot) {
        auto& cfg = Config::MagicConfigAdapter::Get();
        if (!cfg.SpellCooldownsEnabled() || slot < 0 || Slots::IsShoutSlot(slot)) return;

        // The spells this activation equipped, even if the assignment changed during the session; the assignment is
        // the fallback for a flush outside that session (research R2).
        const bool fromSession = _session.active && _session.activeSlot == slot;
        const std::uint32_t l = fromSession ? _session.activeLeftID : Slots::GetSlotSpell(slot, Hand::Left);
        const std::uint32_t r = fromSession ? _session.activeRightID : Slots::GetSlotSpell(slot, Hand::Right);
        // Both hands must hold a spell. The same spell in both hands (dual cast) counts too: max(a, a) + 50% × a. A
        // single spell or a two-handed spell (left entry only) is not a two-spell slot.
        if (l == 0 || r == 0) return;

        const auto* spellL = RE::TESForm::LookupByID<RE::SpellItem>(l);
        const auto* spellR = RE::TESForm::LookupByID<RE::SpellItem>(r);
        if (!spellL || !spellR) return;

        const float a = cfg.ResolveCooldown(spellL).secs;
        const float b = cfg.ResolveCooldown(spellR).secs;
        const float secs = TwoSpellSlotCooldownSecs(a, b);
        if (secs <= 0.f) return;

        auto& store = SpellCooldowns::Get();
        if (store.StartSlot(slot, secs, l, r)) {
            MAGIC_DEBUG_LOG("[Cooldown] slot start: slot={} L={:#010x} ({:.1f}s) R={:#010x} ({:.1f}s) -> {:.1f}s", slot,
                            l, a, r, b, secs);
        } else {
            MAGIC_DEBUG_LOG("[Cooldown] slot already running: slot={} remaining={:.1f}s", slot,
                            store.GetSlot(slot) ? store.GetSlot(slot)->remainingSecs : 0.f);
        }
    }

    void MagicState::OnSpellReleased(std::uint32_t spellID, int slot) {
        // The slot cooldown (spec 015) does not depend on the released spell's own cooldown (research R8). Spec 020: a
        // cooldown never ends the hand. Press waits for its second press and Hold for the hotkey release; Automatic
        // and Hold with auto-attack end after the cast by themselves, and a bound weapon stays (spec 017).
        StartSlotCooldown(slot);
        StartSpellCooldown(spellID, slot);
    }

    bool MagicState::IsBoundWeaponHeld() const {
        if (!_session.active) return false;
        const auto* player = GetPlayer();
        if (!player) return false;
        const std::array<const RE::TESForm*, 2> held = {player->GetEquippedObject(true),
                                                        player->GetEquippedObject(false)};
        for (const Hand hand : {Hand::Left, Hand::Right}) {
            const auto* spell = IsLeft(hand) ? _session.modeSpellLeft : _session.modeSpellRight;
            if (!spell || ModeFor(hand).finished || DetectSpellType(spell) != SpellType::Bound) continue;
            for (const auto* obj : held) {
                if (obj && obj->Is(RE::FormType::Weapon) && SummonsWeapon(spell, obj->GetFormID())) return true;
            }
        }
        return false;
    }

    bool MagicState::StaysActiveInMenus() const {
        if (!IsBoundWeaponHeld() || _session.deferredRightSpell || _session.handSwap.waiting) return false;
        const auto* player = GetPlayer();
        for (const Hand hand : {Hand::Left, Hand::Right}) {
            const auto* spell = IsLeft(hand) ? _session.modeSpellLeft : _session.modeSpellRight;
            // Once the spell summoned its weapon, the hand holds the weapon instead of the spell.
            if (spell && IsHandPluginCast(hand) && player->GetEquippedObject(IsLeft(hand)) == spell) return false;
        }
        return true;
    }

    StateExitResult MagicState::OnBoundWeaponDismissed(RE::FormID weapon) {
        StateExitResult result{};
        if (!_session.active) {
            MAGIC_DEBUG_LOG("[State] OnBoundWeaponDismissed: weapon={:#010x} ignored (not active)", weapon);
            return result;
        }
        auto* player = GetPlayer();
        if (!player) return result;

        auto formIDOf = [](const RE::TESForm* f) { return f ? f->GetFormID() : RE::FormID{0}; };
        const bool heldNow =
            formIDOf(player->GetEquippedObject(true)) == weapon || formIDOf(player->GetEquippedObject(false)) == weapon;

        // The hands whose session spell summoned this weapon. Skipped while the weapon is still held, or while the hand
        // still holds its spell: that is a weapon dropped when the slot equipped the spell, not a dismissal (R10).
        [[maybe_unused]] bool matched = false;
        std::array<bool, 2> finish{false, false};  // Left, Right
        for (const Hand hand : {Hand::Left, Hand::Right}) {
            const auto* spell = IsLeft(hand) ? _session.modeSpellLeft : _session.modeSpellRight;
            if (!spell || ModeFor(hand).finished || !SummonsWeapon(spell, weapon)) continue;
            matched = true;
            if (heldNow || player->GetEquippedObject(IsLeft(hand)) == spell) continue;
            finish[IsLeft(hand) ? 0 : 1] = true;
        }
        if (!finish[0] && !finish[1]) {
            MAGIC_DEBUG_LOG("[State] OnBoundWeaponDismissed: weapon={:#010x} ignored ({})", weapon,
                            matched ? "still held" : "no hand");
            return result;
        }

        [[maybe_unused]] const bool wasFinishedL = _left.finished;
        [[maybe_unused]] const bool wasFinishedR = _right.finished;
        CastInterruptResult cr{};
        if (finish[0]) FinishAndFinalize(Hand::Left, cr);
        if (finish[1]) FinishAndFinalize(Hand::Right, cr);
        if (_session.isDualCasting) {
            // Both hands end together in dual cast.
            if (!_left.finished) FinishAndFinalize(Hand::Left, cr);
            if (!_right.finished) FinishAndFinalize(Hand::Right, cr);
            _session.isDualCasting = false;
        }
        if (cr.finishedLeft != -1.f) result.leftAttack = StopDispatchIntent{cr.finishedLeft};
        if (cr.finishedRight != -1.f) result.rightAttack = StopDispatchIntent{cr.finishedRight};

#ifdef MAGIC_DEBUG_LOGGING
        const bool endedL = !wasFinishedL && _left.finished;
        const bool endedR = !wasFinishedR && _right.finished;
        MAGIC_DEBUG_LOG("[State] OnBoundWeaponDismissed: weapon={:#010x} hand={} -> finish + finalize", weapon,
                        endedL && endedR ? "both" : (endedL ? "L" : "R"));
#endif
        return result;
    }

    SlotSpellCooldownInfo MagicState::SlotSpellCooldown(int slot) const {
        SlotSpellCooldownInfo info{};
        if (!Config::MagicConfigAdapter::Get().SpellCooldownsEnabled() || Slots::IsShoutSlot(slot)) return info;

        const auto& store = SpellCooldowns::Get();
        if (store.Empty()) return info;

        for (const Hand h : {Hand::Right, Hand::Left}) {
            const std::uint32_t id = Slots::GetSlotSpell(slot, h);
            if (id == 0) continue;
            const auto e = store.Get(id);
            if (!e) continue;
            if (!info.onCooldown || e->remainingSecs > info.remainingSecs) {
                info.onCooldown = true;
                info.spellID = id;
                info.remainingSecs = e->remainingSecs;
                info.totalSecs = e->totalSecs;
            }
        }
        // The slot's own cooldown (spec 015), kept across reassignments.
        if (const auto s = store.GetSlot(slot); s && (!info.onCooldown || s->remainingSecs > info.remainingSecs)) {
            info.onCooldown = true;
            info.fromSlot = true;
            info.spellID = 0;
            info.remainingSecs = s->remainingSecs;
            info.totalSecs = s->totalSecs;
        }
        if (info.onCooldown) {
            info.progress =
                info.totalSecs > 0.f ? std::clamp(1.f - info.remainingSecs / info.totalSecs, 0.f, 1.f) : 1.f;
        }
        return info;
    }

    SlotShoutCooldownInfo MagicState::SlotShoutCooldown(int slot) const {
        SlotShoutCooldownInfo info{};
        if (!Config::MagicConfigAdapter::Get().ShoutCooldownsActive() || !Slots::IsShoutSlot(slot)) return info;

        const auto& store = ShoutCooldowns::Get();
        if (store.Empty()) return info;

        // Powers never have an entry: only TESShout IDs are started (spec 013, research R2).
        const std::uint32_t id = Slots::GetSlotShout(slot);
        if (id == 0) return info;
        const auto e = store.Get(id);
        if (!e) return info;

        info.onCooldown = true;
        info.shoutID = id;
        info.remainingSecs = e->remainingSecs;
        info.totalSecs = e->totalSecs;
        info.progress = info.totalSecs > 0.f ? std::clamp(1.f - info.remainingSecs / info.totalSecs, 0.f, 1.f) : 1.f;
        return info;
    }

    void MagicState::BeginCooldownStream(Hand hand, std::uint32_t spellID, int slot) {
        FlushCooldownStream(hand);
        auto& hm = ModeFor(hand);
        hm.cooldownStreamID = spellID;
        hm.cooldownStreamSlot = slot;
    }

    std::optional<std::uint32_t> MagicState::CooldownStream(Hand hand) const {
        const auto id = ModeFor(hand).cooldownStreamID;
        if (id == 0) return std::nullopt;
        return id;
    }

    void MagicState::OnCooldownStreamEnded(Hand hand) {
        auto& hm = ModeFor(hand);
        const std::uint32_t id = std::exchange(hm.cooldownStreamID, 0u);
        const int slot = std::exchange(hm.cooldownStreamSlot, -1);
        if (id == 0) return;
        OnSpellReleased(id, slot);
    }

    void MagicState::FlushCooldownStream(Hand hand) {
        auto& hm = ModeFor(hand);
        if (hm.cooldownStreamID == 0) return;
        const std::uint32_t id = std::exchange(hm.cooldownStreamID, 0u);
        const int slot = std::exchange(hm.cooldownStreamSlot, -1);
        MAGIC_DEBUG_LOG("[Cooldown] stream flushed: hand={} spell={:#010x} (hand ended)", IsLeft(hand) ? "L" : "R", id);
        // A flushed concentration stream is a release too, and this path does not go through OnSpellReleased.
        StartSlotCooldown(slot);
        StartSpellCooldown(id, slot);
    }

    int MagicState::DropCooldownStreams() {
        int n = 0;
        for (HandMode* hm : {&_left, &_right}) {
            if (hm->cooldownStreamID != 0) ++n;
            hm->cooldownStreamID = 0;
            hm->cooldownStreamSlot = -1;
        }
        return n;
    }
}
