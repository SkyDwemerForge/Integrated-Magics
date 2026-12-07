# Data Model: Fix Skip Channeling not applying to dual cast

No new field, struct, config option or persisted data. The fix changes when existing state is set. Constitution II
requires every new flag to be reset on every exit path; this change adds none.

## Existing state used

| State | Where | Role in this fix |
| --- | --- | --- |
| `SessionState::isDualCasting` | `include/Domain/State.h` | Selects the dual-cast decision in `PumpAutomatic` |
| `HandMode::chargeSkipped` | `include/Domain/State.h` | Set on the **forced hand only**. Either hand set means the dual cast has used its skip for this attempt (research R5) |
| `HandMode::skipMagickaOwed` | `include/Domain/State.h` | Forced hand: the skipped part of the whole dual cost. Partner: 0 (R3) |
| `HandMode::autoCastPhase` | `include/Domain/State.h` | Forced hand: `Casting`. Partner: stays `StartRequested` until `FinishHand`, as today |
| `PumpCastPhaseResult::chargeSkipEligible` | `include/Shared/PumpResults.h` | Unchanged meaning: the hand meets contract §1 in a dual cast |
| `PumpAutomaticResult::forceChargeLeft/Right` | `include/Shared/PumpResults.h` | Unchanged. In the one-caster case only one of them is set |

Reset points of `chargeSkipped` / `skipMagickaOwed` (unchanged): `RequestAutoAttackStart`, the post-cast spurious
branch of `OnCasterInterrupt`, `OnSpellFired` (owed only), `FinishHand`, and every `ResetHandMode`.

**Payment rule** (`OnSpellFired`, research R3): the owed amounts of both dual hands are paid at the first fire event
when **either** dual hand has `chargeSkipped`, not only the event's hand. The event's hand comes from the animation
tag and need not be the forced hand.

## Game state read (Domain may read, Constitution I)

| Read | Type | Use |
| --- | --- | --- |
| Hand caster `state` | `RE::MagicCaster::State` | `kUnk02` = charging (eligibility). Partner `kNone` = idle |
| Hand caster `flags` | `RE::ActorMagicCaster::Flags` | `kDualCasting` on the charging caster (R2, gate G1) |
| Hand caster `castingTimer`, `currentSpellCost` | `float` | Owed amount and the `casterCost` diagnostic (R3) |
| `GetDualCastCostMultiplier(player, spell)` | `float` | 2.8 with the perk. The whole dual cost is `cost × multiplier` |

## Decision per frame (dual cast, patch ON)

Evaluated in `PumpAutomatic` after both `PumpCastPhase` calls, only while `!_left.chargeSkipped &&
!_right.chargeSkipped`.

```text
L eligible, R eligible                               -> force L and R (spec 002 pairing, half cost each)
one hand H eligible, partner caster kNone,
  H caster has kDualCasting                          -> force H only, owed = skipped part of cost × multiplier
one hand H eligible, partner caster starting/charging -> force nothing this frame (pairing decides later)
no hand eligible                                     -> nothing
```

## Dual-cast attempt, one caster (state transitions)

```text
Forced hand H:   StartRequested --kUnk02--> Casting --skip (castingTimer=0)--> WaitingChargeRelease
                 --stopAttack--> (game fires the dual cast) --OnSpellFired(L or R: pays H's owed)--> finished
Partner P:       StartRequested (held DOWN) ........................................ --FinishHand--> finished
Failure:         H interrupted while chargeSkipped -> FinishAndFinalize(H), FinishAndFinalize(P), no retry
```

The partner's path is the same as today without the patch. Only H's `Casting` time drops from the charge time to about
one frame.
