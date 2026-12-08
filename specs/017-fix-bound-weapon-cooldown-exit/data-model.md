# Data Model: Bound weapon stays summoned when its cooldown starts

No new state, field, setting or persisted data. This file records the inputs each decision reads and the outcome it
produces after this spec.

## 1. The hand rule (at the release, and after the fire)

| Input | Source | Use |
| --- | --- | --- |
| Hand | `OnSpellReleased(hand, ...)` / `OnSpellFired(hand)` | The hand to end |
| Released spell | `spellID`, matched against the session spell of that hand (`_session.modeSpellLeft/Right`) | The rule only applies to the session's spell in that hand |
| Spell type | `DetectSpellType(sessionSpell)` (`Shared/SpellTypeDetector.h`) | **New use**: `Bound` skips the rule |
| Mode | `HandMode::mode`, `HandMode::wantAutoAttack` | Automatic and Hold with auto-attack skip the rule (unchanged) |
| Owed drain | `HandMode::chargeSkipped`, `HandMode::skipMagickaOwed` (both hands in dual cast) | Defers the rule to the fire (unchanged) |
| Cooldown running | `SpellCooldowns::Get(spellID)` | The after-fire path only acts with a cooldown (unchanged) |
| Dual cast | `_session.isDualCasting` | Ends both hands together (unchanged) |

| Spell type | Mode | Outcome at the release | Outcome after the fire |
| --- | --- | --- | --- |
| Bound | Press, no auto-attack | **None**: the hand stays, the weapon stays (was: finish + finalize) | — |
| Bound | Press, auto-attack | **None** (was: finish + finalize, at the release or after the fire) | **None** (was: finish + finalize) |
| Bound | Hold, no auto-attack | **None** (was: finish + finalize) | — |
| Bound | Automatic, Hold with auto-attack | None (unchanged) | Unchanged: the hand ends after the cast as in 1.7.0 |
| Cast, Concentration | Press, Hold without auto-attack | Finish + finalize (unchanged) | Finish + finalize after an owed drain (unchanged) |

In every row the cooldown and the slot cooldown start at the release, as before.

## 2. "Bound weapon held" (the timeout exemption)

`IsBoundWeaponHeld()` is true when all of these hold for at least one hand `h` of the session:

- `_session.active`;
- the session spell of `h` is non-null, `ModeFor(h).finished` is false, and `DetectSpellType(spell) == Bound`;
- the player's left or right equipped object is a weapon `w` with `SummonsWeapon(spell, w)`.

Read only when `_session.activeTimeoutSecs` passes `kMaxActiveTimeoutSecs` (30 s). True → the counter restarts at 0;
false → `ForceExit` (unchanged).

## 3. The dismissal

| Input | Source | Use |
| --- | --- | --- |
| Unequipped weapon | `TESEquipEvent` (`equipped == false`, form is a `TESObjectWEAP`) | Candidate |
| Slot match | `IsAssociatedBoundWeaponOfSlot(formID, GetActiveSlotContents())`, `ActiveSlot() >= 0`, not in slot setup | Filter in the sink |
| Matching hands | session spell non-null, not `finished`, `SummonsWeapon(spell, weapon)` | Hands to end |
| Still held | the player holds the weapon in either hand, or the hand holds its session spell | Skip (setup drop, false event) |

Outcome: `FinishAndFinalize` for each remaining matching hand (both in dual cast, `isDualCasting` cleared); the slot
ends with the restore once no relevant hand is left.

## Session lifetime with a kept bound weapon

`Active (weapon summoned, cooldown counting)` → ends by: second press (Press), hotkey release (Hold), the dismissal
(new), sheathing or another forced exit (`ForceExit`, `ForceExitNoRestore`), or the safety timeout once no summoned
weapon is in hand. On exit the restore brings the snapshot gear back, which dismisses the weapon if it is still there.
