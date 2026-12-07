# Data Model: Slot cooldown bonus for two-spell slots

No new state in `MagicState` (`SessionState`, `HandMode`, ...). No INI, string or persistence change. The only new
state is a second map in the `SpellCooldowns` store (research R1).

## SlotCooldownEntry (new, `include/Domain/SpellCooldowns.h`)

| Field | Type | Meaning |
| --- | --- | --- |
| `totalSecs` | `float` | Slot cooldown length, `TwoSpellSlotCooldownSecs(a, b)`, > 0 |
| `remainingSecs` | `float` | Counts down from `totalSecs`; the entry is removed at ≤ 0 |
| `leftID` | `std::uint32_t` | Left spell when it started, for the logs only |
| `rightID` | `std::uint32_t` | Right spell when it started, for the logs only |

Key: slot number (`0 .. kMaxSlots - 1`). At most one entry per slot.

`leftID` / `rightID` are never used to decide anything: the slot cooldown does not depend on which spells the slot
holds later (FR-004).

## EndedSlotCooldown (new)

| Field | Type |
| --- | --- |
| `slot` | `int` |
| `totalSecs` | `float` |

Returned by `TickSlots(dt)`, for the `slot end` log.

## SpellCooldowns (existing store, extended)

| Member | Change |
| --- | --- |
| `_slots` | new: `std::unordered_map<int, SlotCooldownEntry>` |
| `StartSlot(slot, secs, leftID, rightID) -> bool` | new: starts when `secs > 0` and the slot has no running entry |
| `GetSlot(slot) -> std::optional<SlotCooldownEntry>` | new |
| `TickSlots(dt) -> std::vector<EndedSlotCooldown>` | new: same rule as `Tick` |
| `Clear()` | empties both maps; returns the total; `ClearCount()` +1 once |
| `Empty()` | true only when both maps are empty |
| `Start`, `Tick`, `Get`, `ClearCount` | unchanged |

## SlotSpellCooldownInfo (existing, extended)

| Field | Change |
| --- | --- |
| `fromSlot` | new `bool`: the reported cooldown is the slot cooldown. `spellID` is then 0 |
| others | unchanged; they describe the cooldown that ends **last** among the slot entry and the spells the slot holds now |

## Shared formula (`include/Shared/SpellCooldownLimits.h`)

| Name | Value |
| --- | --- |
| `kTwoSpellSlotBonusFraction` | `0.5f` |
| `TwoSpellSlotCooldownSecs(a, b)` | `max(a, b) + kTwoSpellSlotBonusFraction × min(a, b)` |

## Two-spell slot (rule, not stored)

A spell slot whose left and right spells are both non-zero at the release, different or the same (dual cast): the
active session's `activeLeftID` / `activeRightID` when the session is on that slot, else
`GetSlotSpell(slot, Left/Right)` (research R2). A single spell, a two-handed spell (left entry only), or a shout or
power slot is not one.

## Lifecycle of a slot entry

```text
(none) --first release from a two-spell slot, patch ON, secs > 0--> running
running --later release in the same activation--> running (unchanged, "slot already running")
running --slot's spells reassigned, removed or swapped--> running (unchanged, "spells changed -> kept")
running --TickSlots reaches 0--> (none) ("slot end")
running --Clear (load, new game, patch off)--> (none) (counted in "cleared")
```

While running, `SlotSpellCooldown(slot)` reports it for a spell slot (gate, HUD, popup), unless a spell the slot holds
ends later. For a shout slot it reports nothing, and the entry keeps counting down.
