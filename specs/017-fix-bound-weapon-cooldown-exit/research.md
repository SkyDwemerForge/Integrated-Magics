# Research: Bound weapon stays summoned when its cooldown starts

Source: `main` at `edb6acd` (version 1.7.0). No item was left as NEEDS CLARIFICATION. R9–R11 follow the
clarification of 2026-12-08 (spec Clarifications, option A) and the `/speckit-analyze` findings H1, M1, M2.

## R1. Root cause

**Finding**: the spec 012 hand rule ends the bound weapon hand right after the summon.

- `SpellSystemController::OnCastStarted` → `NoteSpellRelease` → `MagicState::OnSpellReleased(hand, spellID, slot)`
  runs when `StartCastImpl` starts the cast. For a Cast or Bound spell that is the release (spec 012); for a bound
  weapon it is the moment the weapon is summoned.
- `OnSpellReleased` starts the slot cooldown (spec 015), then the spell cooldown, then calls `ApplyCooldownHandRule`
  (`src/Domain/MagicStatePump.cpp`).
- `ApplyCooldownHandRule` returns early only for Automatic and Hold with auto-attack, and for an owed Skip Channeling
  drain. In Press (no auto-attack) and Hold without auto-attack it calls `FinishAndFinalize(hand)` (and the partner in
  dual cast). That is `FinishHand` + `ScheduleSpellFireFinalize`; `PumpSpellFireFinalize` then calls
  `TryFinalizeExit`, and with no relevant hand left, `ExitAllNow` restores the snapshot. The restore puts the previous
  gear back in the hand, which unequips (and so dismisses) the bound weapon.
- In Press **with** auto-attack, when a Skip Channeling drain is owed, the rule waits and `OnSpellFired`'s
  `pressActive` branch ends the hand after the fire whenever the session spell has a running cooldown. Without an owed
  drain the rule ends it at the release. Either way the weapon goes.
- The bound weapon type defaults to Press without auto-attack (`Config.cpp`), and its table row starts at 30 s, so
  every default setup hits the rule once the patch is on.
- With the patch off, `StartSpellCooldown` returns false and the rule is never reached: the slot stays active until
  the player ends it, as the report expects.

**Decision**: fix it at the hand rule. The quickstart confirms in game that the bug needs the patch on (§5).

## R2. Keep the cooldown start at the summon

**Decision**: do not touch `OnSpellReleased`, `StartSpellCooldown` or `StartSlotCooldown`.

**Rationale**: the user wants the cooldown to start when the spell is used and count down while the weapon is in
hand (FR-001, FR-002). That is today's timing; only the immediate exit is wrong.

**Alternatives considered**:

- Start the bound weapon's cooldown at the slot's exit (when the weapon goes away). Rejected: the user asked for the
  opposite, and it would let a long session hold back the cooldown.
- Skip `OnSpellReleased` for bound weapons. Rejected: no cooldown would start at all.

## R3. Where and how to exempt bound weapons

**Decision**: in `ApplyCooldownHandRule`, right after the Automatic / Hold-with-auto-attack early return and before
the owed-drain check, return with no effect when `DetectSpellType(sessionSpell) == SpellType::Bound`, with a
`[Cooldown]` debug line.

**Rationale**:

- `sessionSpell` (the hand's `_session.modeSpellLeft/Right`) is already checked against `spellID` a few lines above,
  so it is the released spell and non-null.
- `DetectSpellType` is the classification every other part of the plugin uses (the type defaults, the cooldown table,
  Skip Channeling), and `MagicStatePump.cpp` already includes it. A spell with a bound weapon effect and no
  concentration casting is `Bound`; that is exactly the set the spec means.
- Before the owed check, so the log says "bound weapon" rather than "hand rule after the fire" for a Skip Channeling
  setup; `OnSpellFired` applies the same exception anyway (R4).

**Alternatives considered**:

- Test what the hand holds (a weapon instead of a spell). Rejected: at `StartCastImpl` the weapon is not in the hand
  yet, and a test on the game's equip state adds timing risk for no gain.
- A new per-hand flag set at the release. Rejected: no state is needed; the session spell already tells (Constitution
  II prefers no new flag).
- A setting to choose the behavior. Rejected: ending the slot is never what a bound weapon user wants, and the change
  is inside an opt-in patch already.

## R4. The after-fire path (Press with auto-attack)

**Decision**: in `OnSpellFired`'s `pressActive` branch, add `DetectSpellType(sessionSpell) != SpellType::Bound` to the
condition that ends the hand(s), and log the skip.

**Rationale**: this is the second place the hand rule ends a hand (spec 012 R4). Without it, a bound weapon in Press
with auto-attack and Skip Channeling on would still lose its weapon after the fire. The branch's other effects
(`autoActive = false`, `AutoCastPhase::Done`, the magicka drain computed above) stay: the hand stays equipped, as
"press-autocast done, staying equipped" already does with the patch off.

**Dual cast**: the branch's dual case finishes both hands only when the session spell has a cooldown. In a dual cast
both hands hold the same spell, so a bound weapon session spell skips both. Nothing is dispatched in the skipped case,
so no UP is left unpaired (Constitution IV).

## R5. Two-spell slots

**Decision**: no special code.

**Rationale**: the rule is per hand and per spell. A bound weapon in one hand and a Cast spell in the other are two
different spells, so the session is not a dual cast. The Cast hand's release ends that hand (`FinishAndFinalize`);
`TryFinalizeExit` then finds the bound weapon hand still relevant and unfinished (`AllRelevantHandsFinished`), so the
slot stays active until the player ends it (FR-007). The slot cooldown (spec 015) still starts at the first release
(FR-009), because `StartSlotCooldown` runs before the hand rule.

## R6. What does not change

- **Patch off**: the rule is only reached after `StartSpellCooldown` returned true, which needs the patch on (FR-008).
- **Automatic and Hold with auto-attack**: the rule already returns early for them; they end after the cast as in
  1.7.0 (FR-008).
- **Cast, Concentration, powers, shouts**: `DetectSpellType` is not `Bound` for them; the rule runs as before (FR-006).
  Powers and shouts never reach it (cooldown 0).
- **A bound weapon with a cooldown of 0**: `StartSpellCooldown` returns false, no rule, as today.

## R7. Exits of a slot that keeps its bound weapon

**Finding**: the slot keeps exactly the exits it has with the patch off (Constitution III, FR-004).

- **Press**: the second press hits the "active slot pressed again" branch of `OnSlotPressed`, which runs before the
  cooldown gate (spec 012), so the player can always leave while the cooldown runs.
- **Hold**: the hotkey release ends the slot.
- **Forced exits**: `EquipEventAdapter` treats the slot's own bound weapon as expected (`IsAssociatedBoundWeaponOfSlot`)
  and any other equip as foreign (`ForceExitNoRestore`); game load, the hand-button cancel and menu paths are
  unchanged.
- **Sheathing**: `ShouldForceInterrupt` (`MagicStateLifecycle.cpp`) returns true when the player sheathes or is
  sheathed (outside the left-only-from-sheathed case, shouts and a pending sheathe restore), and `PumpAutomatic` then
  runs `ForceExit`, which restores. Sheathing a summoned weapon ends the slot with the restore, as for any slot.
- **The restore** equips the snapshot's gear in that hand, which takes the bound weapon away, as with the patch off.
- **The weapon's own duration ending** while the slot is active: a new exit, R10.
- **The safety timeout**: exempted while the weapon is in hand, R9.

**Attacks with the summoned weapon** (spec US1 scenario 8): the hand-button gate (spec 005) only holds back a hand for
which `IsHandPluginCast` is true, that is `!finished && (autoActive || (holdActive && wantAutoAttack))`
(`include/Domain/State.h`). After the summon:

- Press without auto-attack and Hold without auto-attack: `autoActive` is false and `wantAutoAttack` is false, so the
  hand is not plugin-cast; `mayCancel` is false too. Attacks reach the game and cancel nothing.
- Press with auto-attack: `OnSpellFired`'s `pressActive` branch, or `PumpCastPhase`'s "press-autocast done, staying
  equipped" branch once the caster is idle, sets `autoActive = false`. From then on the same holds.

No change is needed; T006 confirms it while reviewing the code.

## R9. The safety timeout (Clarification Q1, option A)

**Finding**: `PumpAutomatic` (`src/Domain/MagicStatePump.cpp`), called every frame by `SpellSystemController::OnFrame`
while input is not blocked, adds the frame time to `_session.activeTimeoutSecs` for **every** active session and calls
`ForceExit` once it passes `kMaxActiveTimeoutSecs` (30 s, `include/Domain/State.h`). The counter is reset only at the
session start. So a slot that keeps its bound weapon loses it 30 s after the slot started, with the patch on or off.

**Decision**: at the timeout check, when `IsBoundWeaponHeld()` (R11) is true, do not `ForceExit`: log and restart the
counter (`_session.activeTimeoutSecs = 0.f`). Otherwise `ForceExit` as today.

**Rationale**:

- The exemption only applies while the weapon is actually in a hand, read from the game each time the timer expires,
  so a hung cast, a missed dismissal (R10) or a weapon taken away still ends within 30 s of the weapon being gone
  (Constitution III: the timeout stays the fallback of the new wait).
- Restarting the counter, rather than freezing it, needs no new state (Constitution II) and gives a log line every
  30 s while the weapon is held, which shows the exemption in a playtest log.
- The check runs once per 30 s per session, not every frame.

**Alternatives considered**:

- Freeze the counter while the weapon is held (test every frame). Rejected: same effect, per-frame game reads, and the
  log needs an edge flag (new state).
- A per-hand "weapon summoned" flag set at the release. Rejected: new state that must be reset on every exit path,
  and it would not notice the weapon leaving the hand.
- Exempt by mode (every Press session). Rejected: it would also remove the fallback for hung Press casts.

**Applies with the patch off too**: the timeout is the plugin's own limit, not a native game flow (Constitution V), so
no patch flag; FR-008 and SC-005 state the difference from 1.7.0.

## R10. Ending the slot when the game dismisses the weapon

**Finding**: when a bound weapon's duration ends, the game unequips it from the player, which `MagicEquipSink`
(`src/Adapters/Inbound/EquipEventAdapter.cpp`) receives as a `TESEquipEvent` with `equipped == false`. Its unequip
branch today only reports side effects during slot setup (`NotifyUnexpectedUnequip`) and otherwise returns. Nothing
ends the slot, so with R9 the hand would stay empty until the player ends the slot. The quickstart (§1b) confirms the
event in game; if it does not arrive, R9 still ends the slot within 30 s.

**Decision**:

1. **The sink**: in the unequip branch, after the slot-setup block, when the form is a `TESObjectWEAP`, a slot is
   active (`ActiveSlot() >= 0`), the slot is not in setup, and `IsAssociatedBoundWeaponOfSlot(formID,
   GetActiveSlotContents())` is true: log and queue a main-thread task (`SKSE::GetTaskInterface()->AddTask`, as
   `ScheduleForceExitNoRestore` does) that calls `SpellSystemController::Get().NotifyBoundWeaponDismissed(formID)`.
2. **The controller**: `NotifyBoundWeaponDismissed(RE::FormID weapon) const` calls
   `HandleExitAllResult(MagicState::Get().OnBoundWeaponDismissed(weapon))`, the same execution path as the cooldown
   hand rule's result (`NoteSpellRelease`).
3. **The domain**: `StateExitResult MagicState::OnBoundWeaponDismissed(RE::FormID weapon)`:
   - return `{}` (log `ignored (not active)`) if `!_session.active`;
   - the matching hands: each hand whose session spell (`_session.modeSpellLeft/Right`) is non-null, not `finished`,
     and `SummonsWeapon(spell, weapon)` (R11);
   - a matching hand is skipped (log `ignored (still held)`) if the player still holds the weapon in either hand, or
     if that hand still holds its session spell (`GetEquippedObject(isLeft) == spell`): that is the weapon dropped
     while the slot equips the spell (spec edge case), not a dismissal;
   - for the remaining matching hands: `FinishAndFinalize(hand, cr)`; in dual cast finish both and clear
     `_session.isDualCasting`, as `ApplyCooldownHandRule` does; build `leftAttack` / `rightAttack` from `cr` the same
     way;
   - log the result, or `ignored (no hand)`.
   `FinishAndFinalize` schedules the finalize, so `PumpSpellFireFinalize` → `TryFinalizeExit` ends the slot and
   restores once no relevant hand is left (`AllRelevantHandsFinished`), as for the cooldown rule.

**Rationale**:

- The task defers the work to the main thread (Constitution II), as the sink's other exits do.
- No new state: the guards read the session and the player's hands at task time.
- The two "still held" guards cover the false triggers: the exit's own restore (the session is already inactive or
  its hands finished by then), and a weapon summoned before the slot started that the game drops when the slot
  equips the spell (the hand then holds the spell).

**Reviewed (T014)**:

- The exit's own restore unequips the weapon too; by the time the task runs, the session is inactive or its hands
  finished, so the call logs `ignored (not active|no hand)`.
- A foreign equip that replaces the summoned weapon queues two tasks in the same frame, the dismissal and
  `ForceExitNoRestore`. Both run in the same task batch before the next `OnFrame`, and `FinishAndFinalize` only
  schedules the finalize (it runs from `PumpSpellFireFinalize` in `OnFrame`), so `ForceExitNoRestore` ends the session
  first and the foreign equipment is not overwritten (Constitution III). If the game spread those two events over
  frames, the dismissal's restore could run first; nothing in the playtests so far suggests it does.
- Hold without auto-attack (T012): `OnCastStop` finishes only Automatic hands and `holdFiredAndWaitingCastStop` hands
  (set only with auto-attack), so the hand stays until `OnSlotReleased` → `FinishHand` on the hotkey release.

**Alternatives considered**:

- Poll each frame whether the weapon is still in hand. Rejected: per-frame game reads, and a weapon not yet summoned
  (before the cast) would look like a dismissed one without extra state.
- `ForceExit` on dismissal. Rejected: `FinishAndFinalize` keeps the other hand of a two-spell slot running and uses the
  normal exit with restore.

## R11. Matching a summoned weapon to its spell

**Decision**: a free function `bool SummonsWeapon(const RE::MagicItem* spell, RE::FormID weapon)` in
`include/Shared/SpellTypeDetector.h` / `src/Shared/SpellTypeDetector.cpp`: true when the spell has an effect with the
`kBoundWeapon` archetype whose `associatedForm` has that form ID (null-safe). And a const member
`bool MagicState::IsBoundWeaponHeld() const`: true when the session is active and, for a hand whose session spell is
non-null, not `finished` and of type `SpellType::Bound`, the player's left or right equipped object
(`GetEquippedObject`) is a weapon for which `SummonsWeapon(spell, id)` is true. Both hands of the player are checked,
since a two-handed bound weapon or a dual cast may sit in either.

**Rationale**: `DetectSpellType` already reads the same archetype; the domain may read game state through shared
helpers (Constitution I). `EquipEventAdapter`'s own `IsAssociatedBoundWeaponOfSlot` stays as it is (it matches any
effect's associated form), so the sink's existing behavior does not change.

## R8. Version and documentation

**Decision**:

- **Version**: `CMakeLists.txt` already reads `1.7.0.1` in the working tree, a change the user made. The plan does not
  edit it; the user picks the release number.
- **`.claude/CLAUDE.md`** (Constitution II, merge gate 4): in "Spell cooldowns (spec 012)", add a hand rule table row
  for bound weapon spells, and the new log lines to the `Logs` list; describe the timeout exemption (R9) and the
  dismissal exit (R10) where the safety timeout and the equip sink are described, and add a Common tasks row.
