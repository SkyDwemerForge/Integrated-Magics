# Contract: bound weapon slots after spec 017

Amends [spec 012](../../012-spell-cooldowns/spec.md) "The hand rule" and the session safety timeout. Everything not
listed here is unchanged.

## 1. When the hand rule ends a hand

With spell cooldowns on, when a slot's spell is released with a cooldown above 0 and the session is still on that
spell in that hand:

| Case | Action |
| --- | --- |
| The spell is a bound weapon (`SpellType::Bound`), any mode | **None.** The hand and the slot stay; the summoned weapon stays in the hand. *(new)* |
| Hold without auto-attack, Press | `FinishAndFinalize(hand)`; both hands in dual cast |
| Automatic, Hold with auto-attack | None: they already end after this cast |
| A skipped charge still owed (either dual hand) | None at the release: `OnSpellFired`'s `pressActive` branch applies the rule after the drain, **except for a bound weapon** *(new)* |

The order of the checks is: session and spell match → Automatic / Hold with auto-attack → **bound weapon** → owed
drain → finish.

## 2. How a slot holding its summoned weapon ends

- **Its mode**: a second press (Press), the hotkey release (Hold).
- **The dismissal** *(new)*: the game unequips the weapon summoned by a bound weapon spell of the active slot (its
  duration ended). The hand(s) that cast it finish, and the slot ends with the restore once no hand is left. Ignored
  while the slot is being set up, after the slot ended, for a finished hand, while the player still holds that weapon,
  and while that hand still holds its spell.
- **Forced exits**: game load, a foreign equip (`ForceExitNoRestore`), sheathing (`ShouldForceInterrupt` →
  `ForceExit`), the hand-button cancel, death and the others the plugin has.
- **The safety timeout** *(changed)*: when 30 s have passed since the slot started (or since the last restart), the
  slot ends with `ForceExit` unless a hand of the session holds the weapon summoned by its bound weapon spell; then
  the counter restarts. So it still ends a slot within 30 s of its weapon being gone.

In all cases the cooldown keeps running, the slot cooldown of a two-spell slot (spec 015) has started at the first
release, the other hand of a two-spell slot follows the rule for its own spell, and after the slot ends its hotkey is
refused while the cooldown runs (the spec 012 gate). Attacks with the summoned weapon reach the game: the hand is not
"plugin-cast" once the weapon is summoned.

## 3. Diagnostic lines

Debug build only (`MAGIC_DEBUG_LOG`):

| When | Line |
| --- | --- |
| Hand rule, at the release | `[Cooldown] hand=<L\|R> mode=<Press\|Hold> spell=<0x........> bound weapon -> hand rule skipped (weapon stays)` |
| Hand rule, after the fire (Press with auto-attack) | `[Cooldown] hand=<L\|R> mode=Press spell=<0x........> bound weapon -> hand rule skipped (after fire)` |
| Timeout reached with the weapon in hand | `[State] PumpAutomatic: TIMEOUT skipped, bound weapon in hand slot=<n> -> timer restarted` |
| The sink sees the slot's weapon unequipped | `[EquipSink] bound weapon <0x........> of the active slot unequipped -> dismissal check` |
| The dismissal ends hands | `[State] OnBoundWeaponDismissed: weapon=<0x........> hand=<L\|R\|both> -> finish + finalize` |
| The dismissal ends nothing | `[State] OnBoundWeaponDismissed: weapon=<0x........> ignored (<not active\|still held\|no hand>)` |

Unchanged lines that still appear around them: `[Cooldown] start: spell=... from=table Bound/<level>` (or `from=file`),
`[Cooldown] slot start: ...` for a two-spell slot, `[State] TryFinalizeExit: ...` and `[State] ExitAllNow: ...` at the
end, and later `[Cooldown] end: ...`. The line `... released with cooldown -> finish + finalize` must **not** appear for
a bound weapon, nor `[State] PumpAutomatic: TIMEOUT -> ForceExit` while the weapon is in hand.
