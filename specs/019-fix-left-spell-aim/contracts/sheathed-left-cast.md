# Contract: a sheathed left-only slot while the right hand holds a spell

Behavior contract for the change; the derivation is in [research.md](../research.md) (Evidence, R3).

## 1. Who decides

- `MagicState::OnSlotPressed` (domain) sets `SlotPressAction::raiseHands` and `SlotPressAction::clearRightSpell`, and
  marks the right hand dirty when it clears it.
- `SpellSystemController::DispatchSlotEvents` (application) executes them. It no longer inspects `spellsToEquip` to
  decide the draw.

## 2. The rule

For a spell slot that starts a new session with weapons sheathed (`needsSkipEquipVars`):

- the slot equips a right-hand spell → raise the hands (unchanged);
- the slot equips only a left-hand spell and the right hand held a spell at the press → clear the right hand's spell
  for the cast and mark the right hand dirty (new); the game then draws as for an empty right hand;
- the slot has a spell in each hand → clear the right hand's spell (if any), equip only the left spell, raise the
  hands after that equip, and defer the slot's right spell until the hands are drawn (research R7, spec FR-012);
- otherwise → nothing; the game draws on the left cast input (unchanged, #71).

Never applied: weapons drawn at the press, an overwrite of an active session (no new snapshot), shout and power slots.

## 3. Order of effects (controller)

1. `ClearHandSpell(player, clearRightSpell, Right)` when `clearRightSpell` (by reference: a sheathed caster has no current spell).
2. `ResetSkipEquipToken`, `SetSkipEquipVars(player, true)` when `needsSkipEquipVars`.
3. `DrawWeaponMagicHands(true)` when `raiseHands`.
4. `EquipSpellInHand` for each intent.
5. `DrawWeaponMagicHands(true)` when `raiseHandsAfterEquip`.
6. `OnEquipComplete` → `DispatchAttackPress` per hand (nothing while a right spell is deferred).
7. Later frame, `PumpAutomatic` returns `equipDeferredRight`: `EquipSpellInHand(Right, skipAnim = true)`, then
   `OnEquipComplete`, then both presses in the same frame.

## 4. What must hold

- The right spell is unequipped first, before the instant variable, the draw and the equips (spec FR-011).
- The right spell is re-equipped only by the restore, after the slot ends, on every exit path that restores (normal
  end, release, second press, forced exits). A sheathed activation sheathes first and restores after the sheathe
  (`pendingRestoreAfterSheathe`), so the spell comes back with the hands down (spec FR-011, Constitution III).
  Exception, as for every slot: in combat (`IsInCombat`) `ExitAllNow` does not sheathe and restores at once.
- The right spell is never cast by the slot.
- Two-spell and dual-cast slots activated sheathed: no hand is pressed before the right spell is equipped; then both
  are pressed in the same frame (Constitution IV). The wait ends at `kDrawn` or after 1.5 s (Constitution III).
- Right-hand-only slots: unchanged (`raiseHands` true).
- With weapons drawn, nothing in this contract runs.

## 5. Diagnostic lines (debug build)

| Line | When |
| --- | --- |
| `[State] OnSlotPressed: sheathed activation raiseHands=<0\|1> clearRight=<id\|0> (right spell in slot\|left-only, right spell cleared\|left-only, right hand <empty\|weapon>)` | each new spell session started sheathed |
| `[SpellSystem] DispatchSlotEvents: right spell <id> cleared for the cast` + `Clear hands (after): ... R=empty` | the controller clears the right hand |
| `[SpellSystem] DispatchSlotEvents: DrawWeaponMagicHands(true) (raiseHands)` | the controller raises the hands |
| `[SpellSystem] DispatchSlotEvents: DrawWeaponMagicHands(true) after the left equip` | two-spell slot |
| `[State] OnEquipComplete: right spell <id> deferred -> presses wait for the draw` | two-spell slot |
| `[State] DeferredRight: spell=<id> equip after <s>s (drawn\|timeout, ws=<n>)` | the wait ends |
| `[SpellSystem] DeferredRight: equipped -> dispatchL=<b> dispatchR=<b>` | right spell equipped, hands pressed |
| `[State] DeferredRight: both hands finished -> right spell <id> dropped` / `ShouldForceInterrupt -> ForceExit` | the slot ended while waiting |
| `[SpellSystem] Release hands: hand=<L\|R> spell=<id> <hand description>` | `OnCastStarted` during an active session (either hand) |

The hand description is `DescribeHandsForLog` (`specs/007-fix-drawn-weapon-cast/contracts/diagnostic-log.md`). The
restore of the right spell shows in `[State] BuildRestoreSnapshotPlan: ... dirtyRight=true` and
`[SpellSystem] Restore hands (after): ... R=spell:<id>`.
