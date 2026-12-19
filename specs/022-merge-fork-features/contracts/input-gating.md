# Contract: modifier gating and the weapon-drawn gate

**Feature**: [spec.md](../spec.md) | **Research**: R3, R4, R6 in [research.md](../research.md)

The behavior the input layer guarantees. "Device" is keyboard/mouse (`kb`) or gamepad (`gp`); the rules apply to each
device separately, and a slot fires when either device fires it.

## 1. Effective combo

For slot `s` and a device, with `M` = that device's configured modifiers (code ≥ 0):

- `own(s)` = the slot's bound keys (≤ 3) **minus** every code in `M`;
- `gating(s)` = codes of the modifiers in `M` whose range contains `s` (whole HUD contains every slot; a range past the
  slot count ends at the last slot);
- `effective(s)` = `own(s)` ∪ `gating(s)`, no duplicates, at most 7 codes;
- `foreign(s)` = codes of the modifiers in `M` not in `gating(s)`;
- if `own(s)` is empty, the slot has **no combo** on that device (a slot bound only to a modifier never fires).

## 2. When a slot fires

`SlotComboDownGated(s)` = every code of `effective(s)` is down **and** no code of `foreign(s)` is down. It is the only
"combo down" test at the activation points (exclusive tracker pass 1, quick bind, `SlotComboDown`). Every other input
rule (combo tolerance, hold-back, longest combo wins, identical combos → lower slot, Require exclusive hotkey, Press both
at same, Magic Menu hold) runs on `effective(s)` unchanged.

Consequences (the acceptance cases of US2):

| Setup | Held | Fires |
| --- | --- | --- |
| Shift over 5-8; key 1 on slots 1 and 5 | 1 | slot 1 |
| same | Shift + 1 | slot 5 (slot 1 frozen by Shift) |
| Shift over 5-8, Alt over 7-12; key 3 on slot 7 | Shift + 3 | nothing (Alt not held) |
| same | Shift + Alt + 3 | slot 7 |
| migrated RT whole HUD; slot 1 = A + RT | A + RT | slot 1 (same as before the update) |
| no modifiers | any | identical to the current version |

## 3. Weapon-drawn gate

When `RequireWeaponDrawnPatch` is on, no session is active, and the player's weapon state is not `kDrawn`, `kWantToDraw`
or `kDrawing`, no slot fires and the input layer filters, holds back and consumes nothing for slots: every event reaches
the game. Hold-backs pending when the gate turns on are discarded. The wheel hotkey and Magic Menu quick bind are not
gated, and a running session is never gated (its release and exits are unchanged). With the patch off, nothing changes.

## 4. Logs (debug unless noted)

- `[Input] LoadHotkeyCache: slot=<s> kb=[...] gp=[...] effKb=[...] effGp=[...] frozenKb=[...] frozenGp=[...]`
- `[Input] Modifier migrated: <kb|gp> position=<p> -> code=<c> whole HUD` (always on)
- `[Input] Modifier <kb|gp><N>: invalid range <s>-<e> -> whole HUD` (always on)
- `[Input] Gating: slot=<s> frozen by <label>` (once per press of the slot's own keys while frozen)
- `[Input] WeaponDrawnGate: <on|off> (weaponState=<n>)` (on change)
