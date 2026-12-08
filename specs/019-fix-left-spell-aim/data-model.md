# Data model: spec 019

No persisted data, no INI key. New: three intent fields, one result field and two `SessionState` fields (R7).

## SlotPressAction (`include/Shared/SlotPressAction.h`)

| Field | Type | Status | Meaning |
| --- | --- | --- | --- |
| `needsSkipEquipVars` | `bool` | existing | A spell slot activated with weapons sheathed: set the instant-animation variable. |
| `raiseHands` | `bool` | **new** | The controller calls `DrawWeaponMagicHands(true)` after the instant variable. Replaces the controller's own `hasRightSpell` test; same value. |
| `clearRightSpell` | `RE::SpellItem*` | **new** | The right spell the controller unequips first, before the draw and the equips (research F2). From the snapshot, because a sheathed caster has no current spell (in-game run 2: clearing through the caster did nothing). `nullptr` = nothing to clear. |

| `raiseHandsAfterEquip` | `bool` | **new** | Two-spell slot, sheathed: the controller raises the hands after the equips (only the left spell is equipped). |

## PumpAutomaticResult (`include/Shared/PumpResults.h`)

| Field | Type | Meaning |
| --- | --- | --- |
| `equipDeferredRight` | `RE::SpellItem*` | **new**: the hands are drawn (or 1.5 s passed); the controller equips this right spell with `skipAnim = true`, runs `OnEquipComplete` and presses the hands it returns. |

## SessionState (`include/Domain/State.h`)

| Field | Type | Meaning |
| --- | --- | --- |
| `deferredRightSpell` | `RE::SpellItem*` | **new**: the two-spell slot's right spell waiting for the draw. While set, `OnEquipComplete` dispatches nothing and `PumpAutomatic` pumps no cast phase. |
| `deferredRightWaitSecs` | `float` | **new**: time waited, bounded by `kMaxDeferredRightEquipSecs` = 1.5 s. |

Both are cleared by `ClearDeferredRight()`: on a new session, an overwrite, `ResetSessionState`, when the right
spell is handed over, and when both hands finish first.

**Rules** (in `MagicState::OnSlotPressed`, spell branch, after `PrepareSlotEntry`), research R3:

```text
deferRight     = needsSkipEquipVars && hasLeft && hasRight
raiseHands     = needsSkipEquipVars && hasRight && !deferRight
raiseHandsAfterEquip = deferRight
clearRightSpell = (needsSkipEquipVars && hasLeft) ? snapshot.rightSpell->As<SpellItem>() : nullptr
```

When `clearRightSpell` is set, the domain also calls `MarkDirty(Right)`, so the restore re-equips the snapshot's right spell
(`BuildRestoreSnapshotPlan`: `dirtyRight` and no right object → `equipRightSpell = snap.rightSpell`).

| Slot content | Right hand at the press | `raiseHands` | `clearRightSpell` | Change |
| --- | --- | --- | --- | --- |
| right spell only | any | true | null | none |
| a spell in each hand (dual cast included) | spell | false (after equip: true) | **the spell** | **deferred right** (R7) |
| a spell in each hand | empty or weapon | false (after equip: true) | null | **deferred right** (R7) |
| left spell only (two-handed included) | spell | false | **the spell** | **the fix** |
| left spell only | empty | false | null | none |
| left spell only | weapon or shield | false | null | none |
| any | weapons drawn | false | null | none (`needsSkipEquipVars` false) |
| shout or power slot | any | false | null | none |

**Lifetime**: values in the returned action, consumed by `SpellSystemController::DispatchSlotEvents` in the same call.
`dirtyRight` lives in `RestoreContext` and is cleared by `ResetSessionState()` as before. Nothing new to reset
(Constitution II).

## Read, not changed

- `RestoreContext::snapshot.rightSpell`: the right hand's spell at the press, captured by `CaptureSnapshot` in
  `EnsureActiveWithSnapshot`. Valid in `OnSlotPressed` right after `PrepareSlotEntry`, because `needsSkipEquipVars`
  is true only on a new session, which captures it.
- `SessionState::wasHandsDown`: unchanged; still drives the sheathe on exit and `ShouldForceInterrupt`'s
  `leftOnlyFromSheathed`.
