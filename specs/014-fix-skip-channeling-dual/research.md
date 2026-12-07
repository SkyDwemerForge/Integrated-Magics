# Research: Fix Skip Channeling not applying to dual cast

Evidence: the user's plugin log of 2026-12-07 (`C:\Users\igora\OneDrive\Documentos\My Games\Skyrim Special
Edition\SKSE\IntegratedMagic.log`) and the code on `feat/separate-shout-cooldowns` (`27c3797`). The blocks this fix touches are identical on `main`
(`e20b17c`), where the `fix/skip-channeling-dual` branch starts.

## R1. Why the skip never happens in dual cast

**Decision**: the cause is the pairing rule from spec 002 (R11). It assumes that both hands' casters charge in a dual
cast, and with the dual-cast perk they do not.

**Evidence** (dual sessions at 16:43:02, 16:45:32, 16:46:05, 16:46:28; Fireball `0x0001c789` and Icy Spear
`0x0010f7ec`, both hands, Automatic):

- Both hands go DOWN in the same frame (`Press hands: hand=L ...`, then `hand=R ...`, same timestamp).
- Only the left hand reaches the charging state: `AnimEvent: BeginCastLeft`, then
  `PumpCastPhase: hand=Left StartRequested → Casting (state=2)`. The animation events are only `MLh_*`
  (`MLh_PreChargeOut`, `MLh_WinStart`, `MLh_SpellFire_Event`).
- The right hand's caster stays idle. Every `Press hands:` line shows `R=... cast=0:0x00000000`, and the right hand
  never logs `StartRequested → Casting`. It stays in `StartRequested` with the attack held until `FinishHand`
  (`StopAutoAttack: hand=Right heldSecs=0.734`).
- `PumpCastPhase(Left)` reports `chargeSkipEligible`, `PumpCastPhase(Right)` never does, so the condition in
  `PumpAutomatic` (`leftPhase.chargeSkipEligible && rightPhase.chargeSkipEligible`) is never true.
- The left charge then completes on its own: `hand=Left charge complete (skipCh=true) → WaitingChargeRelease`, about
  0.55 s after `Casting`, which is Fireball's 0.5 s charge time.
- `OnSpellFired: hand=Left ... isDual=true` finishes both hands. The cast is a real dual cast, and the session ends
  and restores normally.
- No `SkipChanneling` line is written in the dual sessions. The "skipped" reasons are logged only for the type and
  charge-time checks, and the pairing failure writes nothing.

**Comparison**: in the same log, single-hand Fireball and Icy Spear sessions log `SkipChanneling: applied hand=R ...
castingTimer=0.500` in the same frame as `StartRequested → Casting`, about 0.2 s after the key press. They fire
0.38–0.42 s after the key press, about 0.22 s after `Casting`. The dual sessions fire about 0.72 s after `Casting`
(`33.175 → 33.891`).

**Timing measure**: the time before `Casting` (equip, draw, restarts) is the game's and does not depend on the patch.
In dual cast it was 0.20–0.40 s. SC-001 is therefore measured from `StartRequested → Casting` to the
`SpellFire_Event`.

**Why the right hand never restarts**: in `PumpCastPhase`, the redispatch timer of a hand in `StartRequested` is
suppressed while the dual partner is past `StartRequested` (`otherIsCharging`). That is why the right hand waits
quietly instead of looping.

## R2. How to recognize a dual cast charged by one caster

**Decision**: in a dual-cast session, a hand that meets the patch's usual conditions (contract §1) is forced **alone**
when its partner's caster is idle (`State::kNone`) and the hand's caster is marked as dual casting
(`ActorMagicCaster::flags` has `kDualCasting`, the flag `GetIsDualCasting()` reads). The domain only reads the
flag. The game write is still `MagicAction::ForceChargeComplete` (Constitution I).

**Rationale**:

- The plugin cannot know in advance which caster the game uses. The log shows the left one. The plugin always
  presses the left hand first (`OnEquipComplete`: `dispatchLeft`, then `dispatchRight`), so the order cannot be
  reversed in a test. The rule names no hand, so it still holds if the game, a runtime or another mod charges the
  dual cast through the right caster.
- The dual-casting flag tells a dual cast charged by one caster apart from two casters that charge separately and
  have not both reached the charging state yet. Forcing one of two charging casters alone would fire one hand before
  the other, which Constitution IV forbids.
- "Partner idle" guards the same thing from the other side: if the partner caster is starting or charging, the
  existing pairing rule decides.

**Gate G1 (quickstart §1)**: the new `applied dual` / `not applied dual` lines log the charging caster's flags and
the partner's state. The first in-game run confirms that `kDualCasting` is set on the charging caster while the
partner is `kNone`.

- **If the flag is set**: keep the rule as designed.
- **If the flag is not set on the charging caster**: drop the flag condition. Require instead that the partner is
  idle in the decision frame and that at least 2 frames have passed since the charging hand reached `Casting`. The
  frames are counted with the hand's existing `castingElapsedSecs` against `2 × frame time`, so no new field is
  needed.
  - **Partner checked once**: the partner is checked only in the decision frame. A partner that started and fell
    back to idle in between is accepted, which is harmless: it is not charging when the skip is forced.
  - **Cost**: the skip comes about 33 ms later, which SC-001 allows.

**Alternatives considered**:

- **Force the eligible hand whenever the partner is not eligible**: rejected. A short delay in two-caster charging
  would desync the hands (Constitution IV).
- **Hard-code the left hand**: rejected. It rests on one log sample, and a right-first press or another setup could
  differ.
- **Use the `BeginCastLeft` / `MLh_*` animation events**: rejected. They arrive through another path
  (`NotifyAnimEvent`) and would need new state to correlate. The caster state is already read each frame where the
  decision is made.

## R3. The magicka owed by a dual cast charged by one caster

**Decision**: the forced hand owes the skipped part of the **whole** dual-cast cost:
`SkippedChargeCost(caster, chargeTime, cost × GetDualCastCostMultiplier)`. The partner owes 0. It is paid by
`OnSpellFired`, which already adds both hands' owed amounts in dual cast.

**One change to `OnSpellFired`**: today it pays only `if (hm.chargeSkipped)`, where `hm` is the hand of the fire
event. The controller picks that hand from the animation tag (`MLh_SpellFire_Event` → Left, `MRh_SpellFire_Event`
→ Right, `SpellSystemController::NotifyAnimEvent`). In the one-caster case only the forced hand has
`chargeSkipped` (R5). If the game ever sent the fire event from the partner's side, the owed amount would be
discarded by `FinishHand` and the cast would cost less than vanilla. The condition becomes
`hm.chargeSkipped || (_session.isDualCasting && <partner>.chargeSkipped)`.

- In the 2026-12-07 log the charging hand and the fire event are both Left, so this is a guard, not today's path.
- Single-hand casts and the two-caster pairing are not affected: there the event hand already has `chargeSkipped`.
- G1 also records the hand of the `SpellFire_Event`.

**Rationale**:

- With one caster charging, that caster drains the dual cast's cost, `cost × multiplier` (2.8 with the perk). The
  half-per-hand split of spec 002 fits two casters, not one.
- `SkippedChargeCost` already subtracts the frame the game still drains.

**Gate G2 (quickstart §2)**: Fireball dual cast, patch OFF then ON, magicka before the press and after the cast. ON
must be within 1 point of OFF (SC-004).

- The `applied dual` line also logs the caster's `currentSpellCost` (`casterCost`). If it differs from
  `cost × multiplier` and G2 fails, the owed amount is computed from `casterCost` instead, and G2 is re-run.
- If G2 shows the game drains a dual cast at release rather than during the charge, the owed amount is 0 and only the
  skip remains.

**Alternatives considered**: half the dual cost per hand, as spec 002 does. Rejected: the idle partner hand never
pays anything, so the half split under-charges by half.

## R4. Dual-cast synchronization (Constitution IV)

**Decision**: the input flow of a dual cast does not change. Only the moment the charge completes moves earlier.

- **Both hands go DOWN together**: unchanged. The skip happens after the DOWN, once the charging caster is in
  `kUnk02`.
- **Restarts**: unchanged. A restart before the skip still releases and presses both hands (`syncForRestart`,
  `OnCasterInterrupt` dual sync). The skip is decided in `PumpAutomatic` after both `PumpCastPhase` calls, as today.
- **The fire**: the input flow is unchanged. Today the left hand's charge completes, `stopLeftAttack` is dispatched, and the game fires
  one dual cast (`MLh_SpellFire_Event`) while the right hand is still held. `OnSpellFired` then finishes both hands in
  the same call. With the skip the same sequence runs, about 0.5 s earlier.
- **No hand fires before the other**: the forced caster is the only caster charging, and the flag condition (R2)
  means it is charging the dual cast itself.

**Rationale**: the spec 002 pairing guards the two-caster case, and it stays as is for that case.

## R5. Once per attempt (FR-006)

**Decision**: in dual cast the skip is spent when **either** hand has `chargeSkipped`. `PumpAutomatic` tries a
dual-cast skip only while both hands have `chargeSkipped == false`. Only the forced hand gets `chargeSkipped = true`.

**Rationale**:

- The partner hand stays in `StartRequested`. Setting its `chargeSkipped` would turn a pre-cast interruption of the
  partner (a normal, spurious one) into a "real failure", which changes the restart path for no gain.
- Every reset of `chargeSkipped` already exists, so no new state is needed: `RequestAutoAttackStart`, the post-cast
  spurious branch, `FinishHand`, and `ResetHandMode`.
- The spell cooldown rule (`ApplyCooldownHandRule`) already looks at either dual hand's `chargeSkipped` /
  `skipMagickaOwed`, so it works unchanged. `OnSpellFired` needs the one-line change in R3 to do the same.

## R6. Failure after the skip

**Decision**: unchanged. `OnCasterInterrupt` on the forced hand with `chargeSkipped` finishes both hands
(`FinishAndFinalize` on the hand, then on the partner), with no retry. The owed amount is discarded with the hand
state, so the player pays nothing extra (FR-005).

## R7. Diagnostics without new state (FR-009)

**Decision**: two new lines, both written at points that occur once per attempt, so no "already logged" flag is
needed.

- `applied dual hand=<L|R> (one caster)`: written when the skip is forced. It logs the flags, the partner's state,
  `castingTimer`, `cost`, `multiplier`, `casterCost`, `owed` and magicka.
- `not applied dual hand=<L|R> reason=<partner busy|no dual flag|never eligible> partnerState=<n> flags=<0xHEX>`:
  written when a dual-cast hand's charge completes **naturally** while the patch is ON and the spell qualifies. A
  charge completes once per attempt.
  - Both values are always logged, so a wrong reason can be checked against them.
  - `never eligible` covers the case where neither the partner nor the flag explains the miss.
  - Type and charge-time reasons are already logged by `ConfirmAutoCastStarted`.
- An attempt interrupted before its charge completes, with no skip, writes neither line. SC-006 is scoped to match.

The spec 002 line `applied dual L+R` stays for the two-caster case.

## R8. Out of scope, noted

- **The right hand's retry bound in dual cast**: the partner hand stays in `StartRequested` for the whole charge, and
  its `startFailSecs` grows (about 0.55 s in the 16:45:32 session). With the patch OFF, a dual cast whose charge
  plus start takes more than 1.0 s could hit `PumpAutomatic: hand=R cast did not start in ... -> ForceExit`. The log
  has no such case, and the patch ON shortens the charge. This is not part of this fix. It is noted for a later spec
  if a long-charge dual cast fails in game.
- **Hold mode with auto-attack**: the patch never acted on Hold (`autoActive` only). Unchanged.

## R9. Documents to update (FR-011)

- `.claude/CLAUDE.md`:
  - "Automatic mode — cast phase loop", `SkipChanneling` bullet, **Dual cast** item: replace "forces both hands in
    the same frame, or neither" with the two cases (R2).
  - The **Magicka** item: dual cast charged by one caster owes the whole `cost × multiplier` (R3).
- `specs/002-fix-skip-channeling-bound/contracts/skip-channeling.md` is a historical record. It is not edited. This
  spec's [contract](contracts/skip-channeling-dual.md) supersedes its dual-cast parts.
