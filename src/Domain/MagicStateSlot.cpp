#include <utility>

#include "Config/ConfigAdapter.h"
#include "Config/Slots.h"
#include "Domain/CasterUtil.h"
#include "Domain/SlotCostUtil.h"
#include "Domain/SlotOwnership.h"
#include "Domain/State.h"
#include "PCH.h"
#include "Shared/Hand.h"
#include "Shared/InventoryType.h"
#include "Shared/InventoryUtil.h"
#include "Shared/SpellClassify.h"

namespace IntegratedMagic {

    namespace {
        // Spec 018 (contract section 2): true when the slot holds a form the character does not have; the press is then
        // refused before any session, gear, input or cooldown change.
        bool RefuseUnownedSlot(int slot) {
            const auto own = ComputeSlotOwnership(slot);
            if (!own.assigned || own.owned) return false;
            MAGIC_DEBUG_LOG("[State] OnSlotPressed: slot={} press REFUSED: {}={:#010x} not owned ({})", slot,
                            ToString(own.kind), own.missingID, ToString(own.reason));
            return true;
        }
    }

    void MagicState::SetModeSpellsFromHand(Hand hand, RE::SpellItem* spell) {
        if (IsLeft(hand))
            _session.modeSpellLeft = spell;
        else
            _session.modeSpellRight = spell;
    }

    DisableHandResult MagicState::DisableHand(Hand hand) {
        MAGIC_DEBUG_LOG("[State] DisableHand: hand={}", IsLeft(hand) ? "Left" : "Right");

        DisableHandResult result{};

        if (_aa.Held(hand)) {
            const float held = (_aa.Secs(hand) > 0.f) ? _aa.Secs(hand) : 0.1f;

            MAGIC_DEBUG_LOG("[State] StopAutoAttack: hand={} heldSecs={:.3f}", IsLeft(hand) ? "Left" : "Right", held);

            result.attack = StopDispatchIntent{held};
            _aa.Held(hand) = false;
            _aa.Secs(hand) = 0.f;
        }

        ResetHandMode(hand);
        ModeFor(hand).finished = true;
        SetModeSpellsFromHand(hand, nullptr);

        return result;
    }

    float MagicState::FinishHand(Hand hand) {
        MAGIC_DEBUG_LOG("[State] FinishHand: hand={}", IsLeft(hand) ? "Left" : "Right");

        // A concentration stream still watched when its hand ends starts its cooldown here (spec 012, R2).
        FlushCooldownStream(hand);

        auto& hm = ModeFor(hand);
        hm.finished = true;
        hm.holdActive = false;
        hm.autoActive = false;
        hm.pressActive = false;
        hm.waitingChargeComplete = false;
        hm.holdFiredAndWaitingCastStop = false;
        hm.pendingRestartNextFrame = false;
        hm.startWait = StartWait::Pressed;
        hm.startRefusedFrame = 0;
        hm.equipHold = false;
        hm.startRetryFrame = 0;
        hm.restartReleaseFrame = 0;
        hm.startQuietSecs = 0.f;
        hm.startTotalSecs = 0.f;
        hm.lastStartSignal.reset();
        hm.castingElapsedSecs = 0.f;
        hm.chargeSkipped = false;
        hm.skipMagickaOwed = 0.f;
        hm.releaseInterrupted = false;
        hm.releaseRetried = false;
        hm.staleFireExpected = false;
        hm.autoCastPhase = AutoCastPhase::Done;
        float held = -1;
        if (_aa.Held(hand)) {
            held = (_aa.Secs(hand) > 0.f) ? _aa.Secs(hand) : 0.1f;

            MAGIC_DEBUG_LOG("[State] StopAutoAttack: hand={} heldSecs={:.3f}", IsLeft(hand) ? "Left" : "Right", held);

            _aa.Held(hand) = false;
            _aa.Secs(hand) = 0.f;
        }
        return held;
    }

    void MagicState::TogglePressHand(Hand hand, const SpellSettings& ss) {
        auto& hm = ModeFor(hand);
        hm.mode = ss.mode;
        hm.wantAutoAttack = ss.autoAttack;
        const bool newPressActive = !hm.pressActive;
        MAGIC_DEBUG_LOG("[State] TogglePressHand: hand={} mode={} wantAuto={} pressActive={} → {}",
                        IsLeft(hand) ? "Left" : "Right", static_cast<int>(ss.mode), ss.autoAttack, hm.pressActive,
                        newPressActive);
        hm.pressActive = newPressActive;
        if (!hm.pressActive) FinishHand(hand);
    }

    void MagicState::EnterHand(Hand hand, const SpellSettings& ss, bool /*skipAnim*/) {
        using enum ActivationMode;
        auto& hm = ModeFor(hand);
#ifdef MAGIC_DEBUG_LOGGING
        const char* handStr = IsLeft(hand) ? "Left" : "Right";
#endif
        hm = {};
        hm.mode = ss.mode;
        hm.wantAutoAttack = ss.autoAttack;

        switch (ss.mode) {
            case Hold:
                hm.holdActive = true;
                if (hm.wantAutoAttack) {
                    hm.autoCastPhase = AutoCastPhase::StartRequested;
                }
                MAGIC_DEBUG_LOG("[State] EnterHand: hand={} mode=Hold wantAutoAttack={}", handStr, hm.wantAutoAttack);
                break;

            case Automatic:
                hm.autoActive = true;
                hm.wantAutoAttack = true;
                hm.autoCastPhase = AutoCastPhase::StartRequested;
                MAGIC_DEBUG_LOG("[State] EnterHand: hand={} mode=Automatic", handStr);
                break;

            case Press:
                hm.pressActive = true;
                if (hm.wantAutoAttack) {
                    hm.autoActive = true;
                    hm.autoCastPhase = AutoCastPhase::StartRequested;
                }
                MAGIC_DEBUG_LOG("[State] EnterHand: hand={} mode=Press wantAutoAttack={}", handStr, hm.wantAutoAttack);
                break;
        }
    }

    bool MagicState::PrepareSlotEntry(int slot, SlotEntry& out) {
        out = {};
        auto* player = GetPlayer();
        if (!player || !Slots::IsValidSlot(slot)) return false;
        out.player = player;

        if (Slots::IsShoutSlot(slot)) {
            out.isShout = true;
            out.shoutID = Slots::GetSlotShout(slot);
            out.shoutForm = out.shoutID ? RE::TESForm::LookupByID(out.shoutID) : nullptr;
            if (!out.shoutForm) return false;
            out.shoutSettings = Config::MagicConfigAdapter::Get().GetOrCreateSpellSettings(out.shoutID, out.shoutForm);

            out.needsSkipEquipVars = EnsureActiveWithSnapshot(player, slot, false);
            _shout.modeShoutID = out.shoutID;
            _shout.finished = false;
            _shout.isPower = (out.shoutForm->As<RE::SpellItem>() != nullptr);
            _shout.powerAutoSecs = 0.f;
            _shout.started = false;
            _shout.startWaitSecs = 0.f;
            ResetHandMode(Hand::Left);
            _left.finished = true;
            ResetHandMode(Hand::Right);
            _right.finished = true;
            _session.modeSpellLeft = nullptr;
            _session.modeSpellRight = nullptr;
            _session.activeShoutID = out.shoutID;
            _session.activeLeftID = 0;
            _session.activeRightID = 0;

            MAGIC_DEBUG_LOG("[State] PrepareSlotEntry: shout slot={} shoutID={:#010x} isPower={} mode={}", slot,
                            out.shoutID, _shout.isPower, static_cast<int>(std::to_underlying(out.shoutSettings.mode)));

            return true;
        }

        using enum Hand;
        out.rightID = Slots::GetSlotSpell(slot, Right);
        out.leftID = Slots::GetSlotSpell(slot, Left);
        out.rightSpell = out.rightID ? RE::TESForm::LookupByID<RE::SpellItem>(out.rightID) : nullptr;
        out.leftSpell = out.leftID ? RE::TESForm::LookupByID<RE::SpellItem>(out.leftID) : nullptr;
        out.hasRight = (out.rightSpell != nullptr);
        out.hasLeft = (out.leftSpell != nullptr);
        if (!out.hasRight && !out.hasLeft) return false;

        if (out.hasRight)
            out.rightSettings = Config::MagicConfigAdapter::Get().GetOrCreateSpellSettings(out.rightID, out.rightSpell);
        if (out.hasLeft)
            out.leftSettings = Config::MagicConfigAdapter::Get().GetOrCreateSpellSettings(out.leftID, out.leftSpell);

        out.needsSkipEquipVars = EnsureActiveWithSnapshot(player, slot);
        _session.modeSpellRight = out.rightSpell;
        _session.modeSpellLeft = out.leftSpell;
        _session.activeLeftID = out.leftID;
        _session.activeRightID = out.rightID;
        _session.activeShoutID = 0;

        if (out.hasRight) {
            _right.mode = out.rightSettings.mode;
            _right.wantAutoAttack = out.rightSettings.autoAttack;
        } else {
            ResetHandMode(Right);
        }
        if (out.hasLeft) {
            _left.mode = out.leftSettings.mode;
            _left.wantAutoAttack = out.leftSettings.autoAttack;
        } else {
            ResetHandMode(Left);
        }
        return true;
    }

    // `handRight` / `handLeft`: the spells in the hands before the equip, from the snapshot (a sheathed caster has none),
    // or read once the hands settled after a two-handed weapon.
    SlotEquipPlan MagicState::PlanSlotEquip(bool handsDown, bool freshSession, RE::MagicItem* handRight,
                                            RE::MagicItem* handLeft) {
        using enum Hand;
        auto* rightSpell = _session.modeSpellRight;
        auto* leftSpell = _session.modeSpellLeft;
        const bool hasRight = rightSpell != nullptr;
        const bool hasLeft = leftSpell != nullptr;

        SlotEquipPlan plan{};
        plan.needsSkipEquipVars = handsDown;
        plan.skipAnim = Config::MagicConfigAdapter::Get().SkipEquipAnimation();

        // Spec 019: with the hands down, a left-hand spell fires off the aim when the game plays the magic draw (two
        // magic hands): with the instant-equip variable it skips the arm raise, and the left spell fires from the idle
        // arm. The weapon draw the game plays for an empty right hand aims. So when the slot casts with the left hand:
        // - the right hand's spell is cleared first (restored with the rest after the slot ends). It comes from the
        //   snapshot: a sheathed caster has none;
        // - a two-spell slot equips only its left spell, raises the hands after that equip, and defers its right
        //   spell until the hands are drawn (PumpAutomatic), then both hands are pressed together.
        // A right-hand-only slot raises the hands itself; a left-only slot leaves the draw to the game (#71, so a right
        // weapon is not drawn).
        // With the hands already drawn, a spell right hand and no spell in the left hand, a skip-anim equip of the
        // left spell replays the magic draw, which skips the left arm raise the same way. In a new session only (an
        // overwrite holds the previous slot's spells):
        // - a left-only slot gets the same remedy: the right spell is cleared, and the replayed draw is the weapon draw;
        // - a two-spell slot cannot: equipping its right spell replays the instant magic draw again, which drops the
        //   left arm (research R8). It equips both spells with the full equip animation, which raises both arms.
        const bool drawnLeftCast = freshSession && !_session.wasHandsDown && plan.skipAnim && hasLeft &&
                                   handRight != nullptr && handLeft == nullptr;
        const bool drawnSwap = drawnLeftCast && !hasRight;
        if (drawnLeftCast && hasRight) {
            plan.skipAnim = false;
            plan.fullEquipAnim = true;
        }
        const bool swap = plan.needsSkipEquipVars || drawnSwap;
        const bool deferRight = swap && hasLeft && hasRight;
        plan.raiseHands = plan.needsSkipEquipVars && hasRight && !deferRight;
        plan.raiseHandsAfterEquip = plan.needsSkipEquipVars && deferRight;
        if (swap && hasLeft && handRight) {
            plan.clearRightSpell = handRight->As<RE::SpellItem>();
        }
#ifdef MAGIC_DEBUG_LOGGING
        if (drawnLeftCast) {
            MAGIC_DEBUG_LOG("[State] OnSlotPressed: drawn activation clearRight={:#010x} ({})",
                            plan.clearRightSpell ? plan.clearRightSpell->GetFormID() : 0u,
                            plan.fullEquipAnim ? "two spells, full equip animation" : "left-only, right spell cleared");
        }
        if (plan.needsSkipEquipVars) {
            const char* reason = deferRight                                     ? "two spells, right deferred"
                                 : hasRight                                     ? "right spell in slot"
                                 : plan.clearRightSpell                         ? "left-only, right spell cleared"
                                 : (_restore.snapshot.rightObj.base != nullptr) ? "left-only, right hand weapon"
                                                                                : "left-only, right hand empty";
            MAGIC_DEBUG_LOG(
                "[State] OnSlotPressed: sheathed activation raiseHands={} raiseAfterEquip={} clearRight={:#010x} ({})",
                plan.raiseHands ? 1 : 0, plan.raiseHandsAfterEquip ? 1 : 0,
                plan.clearRightSpell ? plan.clearRightSpell->GetFormID() : 0u, reason);
        }
#endif

        if (hasRight) {
            if (deferRight) {
                _session.deferredRightSpell = rightSpell;
                _session.deferredRightWaitSecs = 0.f;
            } else {
                plan.spellsToEquip.push_back({rightSpell, Right});
            }
        }
        if (hasLeft) plan.spellsToEquip.push_back({leftSpell, Left});

        // Spec 019: the right spell the controller clears comes back with the restore.
        if (plan.clearRightSpell) MarkDirty(Right);
        return plan;
    }

    void MagicState::StartHandSwapWait(bool reequip) {
        auto& hs = _session.handSwap;
        hs.waiting = true;
        hs.reequip = reequip;
        hs.waitSecs = 0.f;
        hs.stableSecs = 0.f;
        hs.stableFrames = 0;
        _inSlotSetup = true;
    }

    SlotPressAction MagicState::OnSlotPressed(int slot) {
        MAGIC_DEBUG_LOG("[State] OnSlotPressed: slot={} active={} activeSlot={} modeShoutID={:#010x}", slot,
                        _session.active, _session.activeSlot, _shout.modeShoutID);

        SlotPressAction action{};

        using enum Hand;
        using enum ActivationMode;

        auto mergeExitIntoAction = [&](StateExitResult&& src) {
            if (!action.leftAttack) action.leftAttack = src.leftAttack;
            if (!action.rightAttack) action.rightAttack = src.rightAttack;
            if (!action.shout) action.shout = src.shout;

            if (!action.restorePlan && src.restorePlan) {
                action.restorePlan = std::move(src.restorePlan);
            }

            action.finalizeAfterController = action.finalizeAfterController || src.finalizeAfterController;

            action.resetShoutAfterController = action.resetShoutAfterController || src.resetShoutAfterController;
        };

        auto mergeOverwriteIntoAction = [&](const PrepareOverwriteResult& src) {
            if (!action.leftAttack && src.leftAttack) {
                action.leftAttack = StopDispatchIntent{src.leftAttack->heldSecs};
            }
            if (!action.rightAttack && src.rightAttack) {
                action.rightAttack = StopDispatchIntent{src.rightAttack->heldSecs};
            }
        };

        auto mergeDisableIntoAction = [&](Hand hand, const DisableHandResult& src) {
            if (!src.attack) return;

            if (IsLeft(hand)) {
                if (!action.leftAttack) {
                    action.leftAttack = StopDispatchIntent{src.attack->heldSecs};
                }
            } else {
                if (!action.rightAttack) {
                    action.rightAttack = StopDispatchIntent{src.attack->heldSecs};
                }
            }
        };

        if (Slots::IsShoutSlot(slot)) {
            if (_session.active && slot == _session.activeSlot && _shout.modeShoutID != 0) {
                if (_shout.finished) return action;

                const auto ss = Config::MagicConfigAdapter::Get().GetSpellSettings(_shout.modeShoutID);
                if (ss && ss->mode == Press) {
                    MAGIC_DEBUG_LOG("[State] OnSlotPressed: shout Press toggle -> StopShoutPress + finish");

                    if (_shout.held) {
                        const float held = (_shout.heldSecs > 0.f) ? _shout.heldSecs : 0.1f;
                        action.shout = StopDispatchIntent{held};
                        _shout.held = false;
                        _shout.heldSecs = 0.f;
                    }

                    _shout.finished = true;
                    mergeExitIntoAction(TryFinalizeExit());
                }
                return action;
            }

            // Separate shout cooldowns (spec 013, FR-005): a slot whose own shout is on cooldown ignores the press,
            // in every mode, with no gear or session change. The active slot was handled above.
            if (const auto scd = SlotShoutCooldown(slot); scd.onCooldown) {
                MAGIC_DEBUG_LOG("[Cooldown] shout slot={} press REFUSED: shout={:#010x} remaining={:.1f}s/{:.1f}s",
                                slot, scd.shoutID, scd.remainingSecs, scd.totalSecs);
                return action;
            }

            // Spec 018 (FR-001 to FR-003): a shout or power the character does not have changes nothing.
            if (RefuseUnownedSlot(slot)) return action;

            if (_session.active && slot != _session.activeSlot) {
                if (!CanOverwriteNow()) return action;

                mergeOverwriteIntoAction(PrepareForOverwriteToSlot(slot));
            }

            SlotEntry e{};
            if (!PrepareSlotEntry(slot, e)) return action;

            // The game's single timer: only while separate shout cooldowns are not effective (spec 013, research R5).
            if (!Config::MagicConfigAdapter::Get().ShoutCooldownsActive() &&
                (e.shoutSettings.mode == Hold || e.shoutSettings.mode == Automatic) && !_shout.isPower &&
                e.player->GetVoiceRecoveryTime() > 0.f) {
                MAGIC_DEBUG_LOG("[State] OnSlotPressed: shout on cooldown -> early exit");
                _shout.finished = true;
                mergeExitIntoAction(TryFinalizeExit());
                return action;
            }

            MAGIC_DEBUG_LOG("[State] OnSlotPressed: shoutID={:#010x} isPower={} mode={}", e.shoutID, _shout.isPower,
                            static_cast<int>(std::to_underlying(e.shoutSettings.mode)));

            _restore.dirtyShout = true;
            _shout.held = true;
            _shout.heldSecs = 0.f;
            if (e.shoutSettings.mode == Automatic) _shout.powerAutoSecs = 0.f;

            action.shoutToEquip = e.shoutForm;
            action.startShoutDispatch = true;
            return action;
        }

        if (_session.active && slot == _session.activeSlot) {
            const bool needL = (_session.modeSpellLeft != nullptr);
            const bool needR = (_session.modeSpellRight != nullptr);
            const bool pressL = needL && _left.mode == Press && _left.pressActive;
            const bool pressR = needR && _right.mode == Press && _right.pressActive;

            if (!pressL && !pressR) return action;

            MAGIC_DEBUG_LOG("[State] OnSlotPressed: active slot pressed again -> pressL={} pressR={}", pressL, pressR);

            action.result = SlotPressResult::Deactivated;

            if (pressL && pressR) {
                const float finishedL = FinishHand(Left);
                const float finishedR = FinishHand(Right);

                if (finishedL != -1.f) action.leftAttack = StopDispatchIntent{finishedL};
                if (finishedR != -1.f) action.rightAttack = StopDispatchIntent{finishedR};

                mergeExitIntoAction(ExitAllNow());
                return action;
            }

            if (pressL) {
                const float finishedL = FinishHand(Left);
                if (finishedL != -1.f) action.leftAttack = StopDispatchIntent{finishedL};
            }

            if (pressR) {
                const float finishedR = FinishHand(Right);
                if (finishedR != -1.f) action.rightAttack = StopDispatchIntent{finishedR};
            }

            mergeExitIntoAction(TryFinalizeExit());
            return action;
        }

        // Spell cooldowns (spec 012, R8): a slot with a spell on cooldown ignores the press. After the "active slot
        // pressed again" branch, so a Press session can still be turned off.
        // A two-spell slot's own cooldown (spec 015) is reported the same way.
        if (const auto cd = SlotSpellCooldown(slot); cd.onCooldown) {
            if (cd.fromSlot) {
                MAGIC_DEBUG_LOG("[Cooldown] slot={} press REFUSED: slot cooldown remaining={:.1f}s/{:.1f}s", slot,
                                cd.remainingSecs, cd.totalSecs);
            } else {
                MAGIC_DEBUG_LOG("[Cooldown] slot={} press REFUSED: spell={:#010x} remaining={:.1f}s/{:.1f}s", slot,
                                cd.spellID, cd.remainingSecs, cd.totalSecs);
            }
            return action;
        }

        // Spec 018 (FR-004, FR-005): before the affordability check, which ends an active session.
        if (RefuseUnownedSlot(slot)) return action;

        // A slot replaced while its hands were settling leaves them unsettled.
        const bool handsUnsettled = _session.active && _session.handSwap.waiting;
        const bool handsStillDown = handsUnsettled && _session.handSwap.sheathed;
        if (_session.active && slot != _session.activeSlot) {
            if (!CanOverwriteNow()) return action;

            mergeOverwriteIntoAction(PrepareForOverwriteToSlot(slot));
        }

        if (const auto afford = ComputeSlotAffordability(slot); afford.hasSpells && !afford.canCast) {
            MAGIC_DEBUG_LOG("[State] OnSlotPressed: slot={} press REFUSED: cannot pay cost={:.1f} magicka={:.1f}", slot,
                            afford.totalCost, afford.available);
            if (_session.active) {
                mergeExitIntoAction(ExitAllNow());
            }
            return action;
        }

        const bool freshSession = !_session.active;
        SlotEntry e{};
        if (!PrepareSlotEntry(slot, e)) return action;
        _session.isDualCasting = false;
        _session.pairedHands = false;
        if (e.hasRight && e.hasLeft && e.rightID == e.leftID && e.rightSettings.autoAttack &&
            e.leftSettings.autoAttack) {
            if (GetDualCastCostMultiplier(e.player, e.rightSpell) > 2.f)
                _session.isDualCasting = true;
            else
                _session.pairedHands = true;
        }

        if (!e.hasRight) {
            mergeDisableIntoAction(Right, DisableHand(Right));
            SetModeSpellsFromHand(Right, nullptr);
        }

        if (!e.hasLeft) {
            mergeDisableIntoAction(Left, DisableHand(Left));
            SetModeSpellsFromHand(Left, nullptr);
        }

        if (!e.hasLeft && !e.hasRight) {
            mergeExitIntoAction(ExitAllNow());
            return action;
        }

        if (e.hasRight) MarkDirty(Right);
        if (e.hasLeft) {
            MarkDirty(Left);
            if (!e.hasRight && SpellClassify::IsTwoHandedSpell(e.leftSpell)) {
                MarkDirty(Right);
            }
        }

        MAGIC_DEBUG_LOG(
            "[State] OnSlotPressed: preparing equip - hasLeft={} leftID={:#010x} hasRight={} rightID={:#010x} "
            "isDualCasting={} paired={}",
            e.hasLeft, e.leftID, e.hasRight, e.rightID, _session.isDualCasting, _session.pairedHands);

        _inSlotSetup = true;

        SetModeSpellsFromHand(Right, e.rightSpell);
        SetModeSpellsFromHand(Left, e.leftSpell);

        // A two-handed weapon leaves the hands before the spells are equipped (HandSwap).
        action.removeTwoHanded = GetEquippedTwoHandedWeapon(e.player);
        if (action.removeTwoHanded || handsUnsettled) {
            _session.handSwap = {};
            _session.handSwap.active = true;
            _session.handSwap.sheathed = e.needsSkipEquipVars || handsStillDown;
            StartHandSwapWait(false);
        } else {
            action.equip = PlanSlotEquip(e.needsSkipEquipVars, freshSession, _restore.snapshot.rightSpell,
                                         _restore.snapshot.leftSpell);
        }

        const bool skipAnim = action.equip.skipAnim;
        if (e.hasRight) {
            EnterHand(Right, e.rightSettings, skipAnim);
        } else {
            ResetHandMode(Right);
        }

        if (e.hasLeft) {
            EnterHand(Left, e.leftSettings, skipAnim);
        } else {
            ResetHandMode(Left);
        }

        return action;
    }

    EquipCompleteResult MagicState::OnEquipComplete() {
        MAGIC_DEBUG_LOG("[State] OnEquipComplete: left(auto={} phase={}) right(auto={} phase={})", _left.autoActive,
                        static_cast<int>(_left.autoCastPhase), _right.autoActive,
                        static_cast<int>(_right.autoCastPhase));
        _inSlotSetup = false;

        auto* player = GetPlayer();
        if (!player) return {};

        // Spec 019: a two-spell slot whose right spell is deferred presses its hands only once that spell is equipped
        // (PumpAutomatic), so both go DOWN together (Constitution IV).
        if (_session.deferredRightSpell) {
            MAGIC_DEBUG_LOG("[State] OnEquipComplete: right spell {:#010x} deferred -> presses wait for the draw",
                            _session.deferredRightSpell->GetFormID());
            return {};
        }

        EquipCompleteResult result;
        using enum Hand;
        auto tryStart = [&](Hand hand, bool& dispatchFlag) {
            auto& hm = ModeFor(hand);
            if (hm.autoCastPhase == AutoCastPhase::StartRequested) {
                dispatchFlag = RequestAutoAttackStart(hand, false);
            } else {
                MAGIC_DEBUG_LOG("[State] OnEquipComplete: hand={} skip dispatch - phase={}",
                                IsLeft(hand) ? "Left" : "Right", static_cast<int>(hm.autoCastPhase));
            }
        };
        tryStart(Left, result.dispatchLeft);
        tryStart(Right, result.dispatchRight);

        MAGIC_DEBUG_LOG("[State] OnEquipComplete: dispatchLeft={} dispatchRight={}", result.dispatchLeft,
                        result.dispatchRight);
        return result;
    }

    void MagicState::NotifyUnexpectedUnequip(RE::TESBoundObject* base) {
        if (!_inSlotSetup || !base) return;
        const bool exists =
            std::ranges::any_of(_restore.prevExtraEquipped, [&](auto const& e) { return e.base == base; });
        if (!exists) {
            _restore.prevExtraEquipped.push_back({base, nullptr});
            MAGIC_DEBUG_LOG("[State] NotifyUnexpectedUnequip: base={:#010x} (overlay side effect)", base->GetFormID());
        }
    }

    StateExitResult MagicState::OnSlotReleased(int slot) {
        StateExitResult result{};

        MAGIC_DEBUG_LOG(
            "[State] OnSlotReleased: slot={} active={} activeSlot={} modeShoutID={:#010x} isPower={} held={}", slot,
            _session.active, _session.activeSlot, _shout.modeShoutID, _shout.isPower, _shout.held);

        if (!_session.active || slot != _session.activeSlot) return result;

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

        if (_shout.modeShoutID != 0) {
            const auto ss = Config::MagicConfigAdapter::Get().GetSpellSettings(_shout.modeShoutID);
            const auto mode = ss ? ss->mode : ActivationMode::Hold;

            MAGIC_DEBUG_LOG("[State] OnSlotReleased: shout path mode={}", static_cast<int>(std::to_underlying(mode)));

            if (mode == ActivationMode::Hold) {
                MAGIC_DEBUG_LOG("[State] StopShoutPress: held={} heldSecs={:.3f} modeShoutID={:#010x}", _shout.held,
                                _shout.heldSecs, _shout.modeShoutID);

                if (_shout.held) {
                    const float held = (_shout.heldSecs > 0.f) ? _shout.heldSecs : 0.1f;
                    result.shout = StopDispatchIntent{held};
                    _shout.held = false;
                    _shout.heldSecs = 0.f;
                }

                if (_shout.isPower) {
                    MAGIC_DEBUG_LOG("[State] OnSlotReleased: power Hold release -> finishing + TryFinalizeExit");

                    _shout.finished = true;
                    merge(TryFinalizeExit());
                } else {
                    MAGIC_DEBUG_LOG("[State] OnSlotReleased: shout Hold release -> waitingStopEvent");
                    _shout.waitingStopEvent = true;
                }
            }

            return result;
        }

        using enum Hand;
        auto handleHoldRelease = [&](Hand hand) {
            auto& hm = ModeFor(hand);
            if (!hm.holdActive) return;

            hm.holdActive = false;

            const auto id = Slots::GetSlotSpell(_session.activeSlot, hand);
            const auto* spell = id ? RE::TESForm::LookupByID<RE::SpellItem>(id) : nullptr;

            if (!spell || spell->GetChargeTime() <= 0.f) {
                const float finished = FinishHand(hand);
                if (finished != -1.f) {
                    if (IsLeft(hand))
                        result.leftAttack = StopDispatchIntent{finished};
                    else
                        result.rightAttack = StopDispatchIntent{finished};
                }
                return;
            }

            const auto src =
                IsLeft(hand) ? RE::MagicSystem::CastingSource::kLeftHand : RE::MagicSystem::CastingSource::kRightHand;

            if (auto const* caster = GetMagicCaster(GetPlayer(), src); !IsChargeComplete(caster, spell)) {
                const float finished = FinishHand(hand);
                if (finished != -1.f) {
                    if (IsLeft(hand))
                        result.leftAttack = StopDispatchIntent{finished};
                    else
                        result.rightAttack = StopDispatchIntent{finished};
                }
                return;
            }

            if (!hm.wantAutoAttack) {
                const float finished = FinishHand(hand);
                if (finished != -1.f) {
                    if (IsLeft(hand))
                        result.leftAttack = StopDispatchIntent{finished};
                    else
                        result.rightAttack = StopDispatchIntent{finished};
                }
                return;
            }

            if (_aa.Held(hand)) {
                const float held = (_aa.Secs(hand) > 0.f) ? _aa.Secs(hand) : 0.1f;

                MAGIC_DEBUG_LOG("[State] StopAutoAttack: hand={} heldSecs={:.3f}", IsLeft(hand) ? "Left" : "Right",
                                held);

                if (IsLeft(hand))
                    result.leftAttack = StopDispatchIntent{held};
                else
                    result.rightAttack = StopDispatchIntent{held};

                _aa.Held(hand) = false;
                _aa.Secs(hand) = 0.f;
            }

            hm.holdFiredAndWaitingCastStop = true;
        };

        handleHoldRelease(Left);
        handleHoldRelease(Right);

        merge(TryFinalizeExit());
        return result;
    }
}