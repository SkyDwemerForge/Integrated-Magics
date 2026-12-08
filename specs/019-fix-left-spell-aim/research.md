# Research: a left-hand slot cast with weapons sheathed fires where the player aims

Source: a review of `main` at `309062f` (version 1.7.0.1) and of commit `8fc41d1` (#71). Nothing here was run in game
yet: R2's cause is a hypothesis, and quickstart §0 confirms it before the fix is kept (R4).

## R1. The current flow of a sheathed activation

- `EnsureActiveWithSnapshot` (`src/Domain/MagicStateLifecycle.cpp`) captures the snapshot (both hands' objects and
  spells, `snapshot.rightSpell` / `leftSpell`) and sets `_session.wasHandsDown` from the weapon state. A sheathed
  activation returns `needsSkipEquipVars = true` (spell slots only; shout slots pass `raiseHandsIfSheathed = false`).
- `SpellSystemController::DispatchSlotEvents` (`src/Application/SpellSystemController.cpp:198-204`), when
  `needsSkipEquipVars`:
  1. `ResetSkipEquipToken` + `SetSkipEquipVars(player, true)`: the instant-animation graph variable, on for 500 ms,
     **whatever the Skip Equip Animation patch says**;
  2. `DrawWeaponMagicHands(true)` **only if the slot equips a right-hand spell** (`hasRightSpell`, computed from
     `spellsToEquip`).
- Then the spells are equipped, `OnEquipComplete` returns the hands to press, and `DispatchAttackPress(Left)` sends the
  left cast input. For a left-only slot nothing raised the hands: the game draws them as a reaction to that input.
- `ShouldForceInterrupt` exempts a left-only slot activated from sheathed from the "player sheathing/sheathed" exit
  (`leftOnlyFromSheathed`), because the hands start down.
- The exit (`ExitAllNow`) sheathes again when `wasHandsDown` and restores after the sheathe
  (`pendingRestoreAfterSheathe`). The right hand is not marked dirty in a left-only slot (except a two-handed spell),
  so its spell is never touched.

**Why the draw is conditional**: `8fc41d1` (#71, "Cast de mão esquerda a partir de mãos embainhadas") changed the
unconditional `DrawWeaponMagicHands(true)` to `hasRightSpell` "para não sacar a arma direita desnecessariamente": a
left-only slot must not draw the right-hand **weapon**. That reason does not apply when the right hand holds a spell:
the game raises both magic hands anyway (the user sees it today).

## R2. Why only a spell in the right hand gives a wrong angle (hypothesis)

The three reported cases differ only in what the right hand holds, and therefore in the draw the game plays for the
left cast input:

| Right hand at the press | Draw the game plays on the left input | Angle (user) |
| --- | --- | --- |
| Empty | left spell + fist | correct |
| Weapon | left spell + weapon | correct |
| Spell | both hands magic | **wrong** |

- **H1 (retained)**: with two magic hands, the left cast starts while the game is still in its magic draw (weapon state
  `kWantToDraw` / `kDrawing`, `IsEquipping`), and the spell is released before the character's aim is applied to the
  casting node. The projectile leaves along the hand's direction during the draw, not the crosshair. The other draws
  either finish before the release or do not let the cast start until they end.
- **H2**: the plugin's held left input during a two-magic-hand draw puts the behavior graph in a different cast state
  (for example, a cast animation without the aim layer). Same fix as H1 if it holds (R3 raises the hands before the
  input), so it does not change the decision.
- **H3**: the instant-animation variable (`SetSkipEquipVars`) is on during the left cast and skips the part of the
  magic draw that sets the aim. Raising the hands first (R3) also consumes that variable on the draw instead of the
  cast; if §0 shows the release with weapons already drawn and the angle still wrong, H3 is the lead.

**Evidence to collect** (quickstart §0): the weapon state and `IsEquipping` at the moment the spell is released, for
the three right-hand cases. H1 holds if the wrong case releases during `kWantToDraw` / `kDrawing` and the correct
cases release with weapons drawn. The existing `Activation hands:` and `Press hands:` lines give the state at the
press; a new release line gives it at the release (R5).

### Evidence (2026-12-08, user test on the R3 build, Flames left only, Hold, Skip Equip Animation on)

Log `IntegratedMagic.log` 15:46:30 (right hand empty, aimed) and 15:46:38 (Healing in the right hand, fires down; the
user: "it does not play the arm-raise, it starts casting with the hand where it was"):

| | Right empty (correct) | Right Healing (wrong) |
| --- | --- | --- |
| Draw events | `weaponDraw`, `BeginWeaponDraw`, `WeapEquip_OutMoving`, `WeapEquip_Out`, `tailCombatState`, `attackStop` (twice) | `tailEquip`, `weaponDraw`, `Magic_Equip_OutMoving`, `Magic_Equip_Out`, `tailCombatIdle` (twice); **no `tailCombatState`** |
| Release (`Release hands:`) | `ws=3 eq=1/0`, 0.33 s after the press | `ws=3 eq=1/0`, 0.33 s after the press |
| Cast events | `BeginCastLeft`, `MLh_PreChargeOut`, `MLh_SpellFire_Event` | the same |

- **H1 is refuted**: both cases release with the weapons drawn (`ws=3`) at the same time. R3 ran (`raiseHands=1`,
  `ws=2` at the first press) and changed nothing visible.
- **What differs is the draw the game picks**: with a fist in the right hand it plays the weapon draw, which ends in
  the combat state (`tailCombatState`); with two magic hands it plays the magic draw (`Magic_Equip_*`), which never
  reaches it. Both draws run with the instant-equip variable on (the patch is on, and every sheathed activation sets
  it). The likely cause (H3, refined): the instant magic draw skips the part of `Magic_Equip` that brings the arms to
  the magic ready pose, so the left cast starts from the idle arm.
- **Next discriminating test**: the same case with Skip Equip Animation off. Aimed → the instant variable on the magic
  draw is the cause (F6 below). Still wrong → the magic draw itself is the cause, and F2 (a fist in the right hand
  during the cast, which reproduces the correct case exactly) is the fix.
- **F6 (new alternative)**: for a sheathed activation whose draw is a magic draw, do not set the instant variable
  before the draw, so `Magic_Equip` plays in full. Keeps the right spell, but adds the magic draw time (FR-006 risk).

## R3. The fix: raise the hands first when the right hand holds a spell

**Result**: refuted in game (see Evidence above). **Replaced by F2** (decision 2026-12-08, the user's choice after the
evidence): a left-only slot activated sheathed while the right hand holds a spell clears that spell for the cast
(`SlotPressAction::clearRightSpell`, the right hand marked dirty) and the restore re-equips it. It reproduces the
correct case exactly (an empty right hand: weapon draw, `tailCombatState`), with the patch on or off. `raiseHands`
stays as the domain intent for the draw, with its old value (`hasRight`).

**Run 2 (2026-12-08 15:59)**: the F2 build cleared nothing: `ClearHandSpell(no-spell): hand=Right - caster has no
spell, skipping`. A sheathed caster has no `currentSpell`, so the right spell stayed and the game still played
`Magic_Equip_Out`. Fixed: the domain hands over the snapshot's right spell (`clearRightSpell`) and the controller
unequips it by reference, first, before the instant variable, the draw and the equips. The restore of that run
already re-equipped Healing only after the sheathe (`pendingRestoreAfterSheathe -> restore (ws=0)`), as the user
requires (spec FR-011).

**Run 3 (2026-12-08 16:04)**: the left-only slot works (user confirmed: aimed, Healing back after the sheathe). A
slot with Flames in both entries still fired the left spell off the aim: it equips the right spell, so the game
plays the magic draw (`Magic_Equip_Out`); the right hand aimed (`MRh_PreAimedConcentrationOut`), the left did not.
That path was unchanged by this spec, so the defect predates it. **Decision (the user)**: draw with the left spell
only, then equip the right spell with the equip animation skipped, then cast (R7).

The text below is kept as the record of the first attempt.

**Decision**: a sheathed activation of a slot with a left-hand spell and no right-hand spell raises the hands itself,
as a right-hand slot does, **when the right hand holds a spell at the press** (`snapshot.rightSpell != nullptr`). The
left cast input is then sent with the hands already raised by the plugin's instant draw.

- **The decision moves to the domain** (Constitution I): `OnSlotPressed` sets a new intent field,
  `SlotPressAction::raiseHands`, and the controller only executes it. The rule, for a spell slot activated from
  sheathed (`needsSkipEquipVars`): `raiseHands = hasRight || (hasLeft && snapshot.rightSpell != nullptr)`. The first
  term is today's `hasRightSpell`; the second is the fix.
- **Right hand empty or holding a weapon**: `raiseHands` stays false, so the flow from #71 is unchanged (the weapon is
  not drawn).
- **Nothing else changes**: the equip, the press, `ShouldForceInterrupt` (the slot is still "left-only from
  sheathed"; with the hands raised the exemption simply does not matter), the exit and the restore (the hands are
  sheathed again because `wasHandsDown`; the right spell was never dirty).
- **Two-handed spell in the left entry**: same rule; the right hand is already marked dirty and restored as before.
- **Risk: the left equip after the plugin's draw.** With `raiseHands`, the hands are raised before `EquipSpellInHand`
  swaps the left hand. With Skip Equip Animation off, a left spell equipped while drawn can restart the draw (spec 007,
  R11), and the equip-animation pause of the retry bound only covers drawn activations (`!_session.wasHandsDown`), so
  the 1.0 s bound could end the session. Expected to be covered by the instant-animation variable, which every
  sheathed activation sets for 500 ms before the draw, and by the same order already used by sheathed two-spell
  slots. Checked by quickstart §5 (no `cast did not start`, no `EquipAnimGrace` line).

**Rationale**: it reuses a path that already exists and is known to cast aimed (a right-hand slot from sheathed), it is
a one-condition change in the domain plus a field, and it keeps #71's reason (no weapon drawn for nothing).

**Alternatives considered**:

- **F2, empty the right hand for the cast**: unequip the right spell at activation and mark the right hand dirty, so
  the game plays the "spell + fist" draw that works. Rejected as first choice: it adds an unequip and a restore of a
  hand the slot does not use (more equip events, the `MagicEquipSink` path, Constitution III risk), and the player
  sees the right spell vanish. Kept as the fallback if §0 shows R3 does not fix the angle.
- **F3, hold the left press until the draw ends** (wait for `kDrawn` before `DispatchAttackPress`): needs a new wait
  state with its own timeout (Constitution III), adds draw time to the cast (FR-006 risk without the instant
  variable), and leaves the game's draw in charge. Rejected.
- **Always raise the hands** (revert #71's condition): draws the right weapon for left-only slots, the behavior #71
  removed on purpose. Rejected.
- **A patch flag**: rejected by FR-008; the correct angle is vanilla behavior.

## R7. Two-spell slots: the deferred right spell

- **Rule** (`OnSlotPressed`): a sheathed activation of a slot with both entries (`deferRight`) clears the right
  hand's spell (as the left-only slot), equips only the left spell, sets `raiseHandsAfterEquip` (the controller calls
  `DrawWeaponMagicHands(true)` after the equips, so the draw sees a left spell and an empty right hand: the weapon
  draw) and stores the right spell in `SessionState::deferredRightSpell`. Both hands are entered as usual.
- **No press yet**: `OnEquipComplete` returns no dispatch while a right spell is deferred.
- **The wait** (`PumpAutomatic`, before the retry bound): while deferred, the cast phases are not pumped; once the
  weapon state is `kDrawn`, or after `kMaxDeferredRightEquipSecs` (1.5 s, Constitution III), it returns
  `equipDeferredRight`. `ShouldForceInterrupt` still runs while waiting. If both hands finish first (release, second
  press), the deferral is dropped.
- **The equip** (controller): `EquipSpellInHand(Right, skipAnim = true)`, then `OnEquipComplete`, then the presses it
  returns, in the same frame: both hands go DOWN together (Constitution IV).
- **Resets**: `ClearDeferredRight` in `EnsureActiveWithSnapshot` (new session), `PrepareForOverwriteToSlot` and
  `ResetSessionState` (Constitution II).
- **Safe with the equip sink**: the slot's own right spell is ignored there (`formID == rID`).

## R8. Weapons drawn: the same remedy for a left-only slot, the full equip animation for two spells

- **Evidence** (2026-12-08 16:17:12 and 16:17:20, Flames + Flames slot, hands drawn, Healing in the right hand, left
  empty): both slot spells are equipped with `InstantEquipAnim = true`; the equip replays the draw (`tailEquip`,
  `weaponDraw`) and the game picks the magic draw (`Magic_Equip_Out`), so the left arm stays where it was and the left
  spell fires off the aim. Same cause as R2.
- **Case** (`OnSlotPressed`, `drawnLeftCast`): a new session (an overwrite holds the previous slot's spells), not
  sheathed at the press, Skip Equip Animation on, a spell in the slot's left entry, a spell in the snapshot's right
  hand and none in its left hand.
- **Left-only slot** (`drawnSwap`): the right spell is cleared first (`clearRightSpell`), the left spell is equipped
  with skip anim, and the replayed draw is the weapon draw (`WeapEquip_Out`), which raises the left arm. Works in game.
- **Two-spell slot, first try refuted** (2026-12-08 16:32:51, deferred right as in R7, the wait ended at the replayed
  draw's event): the left equip replayed the weapon draw (`WeapEquip_Out` at :51.249), but the skip-anim right equip at
  :51.252 replayed the draw again (`tailEquip`, `weaponDraw`, `Magic_Equip_Out` at :51.349), the instant magic draw,
  which left the left arm down again. Unlike the sheathed case (R7), every equip while drawn replays the draw. The user:
  it fails only with Skip Equip Animation on.
- **Two-spell slot, the fix** (`fullEquipAnim`): no clear and no deferral; `skipAnim = false`, and the controller turns
  `InstantEquipAnim` off before the equips (a recent restore may have left it on for 500 ms). The full equip animation
  raises both arms. Slower; spec 007's equip-animation pause keeps the retry bound off meanwhile.
- **Restore**: immediate at the slot's end (the hands were up), as before.

## R4. Decision gate in game

1. Build debug with the diagnostics (R5) only, run quickstart §0 on `main`'s behavior, and record the weapon state at
   the release for the three right-hand cases.
2. Apply R3 and run §1. If the angle is correct, keep R3.
3. If R3 does not fix it, record the new release line, then implement F2 behind the same `raiseHands` decision point
   (the domain marks the right hand dirty and emits a clear intent instead) and update this file.

## R5. Diagnostics (Constitution VI, FR-009)

- `[State] OnSlotPressed: sheathed activation raiseHands=<0|1> (<reason>)`, once per sheathed spell activation. Reason:
  `right spell in slot`, `right hand holds spell`, `left-only, right hand <empty|weapon>`.
- `[SpellSystem] DispatchSlotEvents: DrawWeaponMagicHands(true) (raiseHands)` when the controller raises the hands.
- `[SpellSystem] Release hands: hand=<L|R> spell=<id> <DescribeHandsForLog>` in `OnCastStarted`, during an active
  session (either hand): the weapon state (`ws=<n>`), `IsEquipping` / `IsUnequipping` (`eq=<a>/<b>`) and the casters
  at the release. It is the evidence for R2.

All debug only (`MAGIC_DEBUG_LOG`); the reason strings and the hand description are built only under
`MAGIC_DEBUG_LOGGING` or marked `[[maybe_unused]]` (0 warnings in release).

## R6. Docs

`.claude/CLAUDE.md`: the per-frame data flow ("Optionally calls `MagicAction::SetSkipEquipVars` +
`DrawWeaponMagicHands`") names `SlotPressAction::raiseHands`; the hand diagnostics list gains the `Release hands:`
line; a "Common tasks" row for a sheathed left-hand cast that fires at a wrong angle.
