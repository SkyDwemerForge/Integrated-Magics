# Research: Slot cooldown bonus for two-spell slots

All decisions below come from reading the spec 012 code on `main` (90cc162). Nothing in the Technical Context was
left open.

## R1. Where the slot cooldowns live

**Decision**: add a second map to the existing `SpellCooldowns` store (`include/Domain/SpellCooldowns.h`), keyed by
slot number: `std::unordered_map<int, SlotCooldownEntry> _slots`, next to `_running` (keyed by spell).

**Rationale**:

- A slot cooldown has the same life as a spell cooldown: it counts down in `UpdateSpellCooldowns`, only while the
  game is not paused, and it is cleared by every `ClearSpellCooldowns` call (`kPostLoadGame`, `kNewGame`,
  `NotifyLoadGame`, patch off). One store gives FR-009 with no new clear point.
- `Clear()` already bumps `ClearCount()`, which the HUD uses to tell a clear from an end (no pulse on a clear,
  spec 012 R9). One counter covers both maps.
- The store has no game types, so the formula and the map stay testable (Constitution VI).

**Alternatives considered**:

- A new `SlotSpellCooldowns` singleton: duplicates `Tick`, `Clear`, `ClearCount`, the HUD clear guard and every
  clear call site. Rejected.
- `SessionState`: a slot cooldown must outlive the session that started it. Rejected.
- `SlotCooldownTracker`: it tracks the game's shout and power cooldowns for the HUD (spec 013), a different source.
  Rejected.

## R2. When the slot cooldown starts, and from which spells

**Decision**: a new private helper `StartSlotCooldown(slot)`, called from the **two** places where a release counts:

- `MagicState::OnSpellReleased(hand, spellID, slot)`, before the existing per-spell logic: Cast and Bound spells at
  `StartCastImpl` (`NoteSpellRelease`), and concentration spells whose stream ends (`OnCooldownStreamEnded`);
- `MagicState::FlushCooldownStream(hand)`, before its `StartSpellCooldown(id, slot)`: a concentration stream still
  running when its hand ends (`FinishHand`, `ResetHandMode`). This path calls `StartSpellCooldown` directly and never
  reaches `OnSpellReleased`, so without this call a flushed stream would start no slot cooldown.

The helper:

1. Patch ON (`SpellCooldownsEnabled()`), `slot >= 0`, and not a shout slot.
2. Takes the activation's spells: `_session.activeLeftID` / `activeRightID` when `_session.active &&
   _session.activeSlot == slot`; otherwise the slot assignment at that moment (`Slots::GetSlotSpell(slot, Left)` /
   `Right`). A two-spell slot has both IDs non-zero; they may be the same spell (dual cast, clarification of
   2026-12-07). A two-handed spell is stored in the left entry only, so it is excluded by `r == 0`.
3. Resolves each spell's cooldown with `MagicConfigAdapter::ResolveCooldown` (file entry, else table), the same value
   spec 012 uses (FR-002).
4. `secs = TwoSpellSlotCooldownSecs(a, b)` (R3). If `secs > 0`, `SpellCooldowns::StartSlot(slot, secs, L, R)`.

**Rationale**:

- Only casts attributed to the active slot reach these two paths (spec 012 `AttributeRelease`), so casts outside the
  plugin never start a slot cooldown.
- It runs for the first release of the activation, whichever hand, so the other hand not casting does not matter
  (FR-003, the user's decision).
- **Why the session IDs first**: they are the spells the activation equipped, set by `PrepareSlotEntry`. Nothing in
  the code ends a session when a menu opens, so the slot assignment could in principle change during a session (a
  Press session left on while the player opens the Magic Menu); the session IDs are not affected by that.
- **Why the fallback**: the session IDs stay valid on the flush paths that matter. `ResetSessionState` runs
  `ResetHandStates` (and so the flush) **before** it sets `active = false` and `activeSlot = -1`, and it never clears
  `activeLeftID` / `activeRightID`. The only flush that can see another slot is `PrepareSlotEntry` of a new
  activation, where `activeSlot` is already the new slot; there the assignment of the old slot is read, which matches
  in every normal case.

**Alternatives considered**: starting the slot cooldown in `StartSpellCooldown` (it returns early for a spell whose
own cooldown is 0, which would lose the slot cooldown when the other spell has one); starting it at the session end
(too late for Press mode and for the gate).

## R3. The formula

**Decision**: a pure function in `include/Shared/SpellCooldownLimits.h`:

```text
kTwoSpellSlotBonusFraction = 0.5
TwoSpellSlotCooldownSecs(a, b) = max(a, b) + kTwoSpellSlotBonusFraction × min(a, b)
```

No rounding and no extra clamp: each input is already 0–600 s, so the result is at most 900 s. Examples: (10, 4) →
12 s; (10, 10) → 15 s; (10, 0) → 10 s; (0, 0) → 0 s, no slot cooldown.

**Rationale**: no game dependency (Constitution VI), one place for the fraction. The spec fixes 50%, so it is a
constant, not a setting.

## R4. Once per activation

**Decision**: `StartSlot` does nothing when the slot already has a running entry, like `Start` for spells. The second
release of the same activation logs `slot already running` and changes nothing (FR-003).

**Rationale**: a slot cooldown can only be running during an activation of that slot if this activation started it,
because the gate refuses to start an activation of a slot on cooldown. A Press session is still turned off by a
second press, because that branch runs before the gate (spec 012 R8).

## R5. Gate, HUD and popup: one reader

**Decision**: extend `MagicState::SlotSpellCooldown(slot)` so it also looks at the slot entry and returns the one that
ends **last** among the slot cooldown and the cooldowns of the spells the slot holds now (FR-006). Add
`bool fromSlot` to `SlotSpellCooldownInfo` (and `spellID = 0` when it comes from the slot).

**Rationale**: the gate in `OnSlotPressed` (`MagicStateSlot.cpp`), the HUD ring and its end pulse
(`HudController`), and the popup (which reads the same `HudView` fields) all read `SlotSpellCooldown`. They need no
other change. The function already returns nothing for a shout slot, so a slot cooldown never blocks a shout or a
power (spec edge case), while it keeps counting down. `store.Empty()` must cover both maps.

## R6. Spell swaps do not touch the slot cooldown

**Decision**: nothing in the assignment path changes the slot entry. The entry is keyed by slot number, so FR-004
holds by construction. For FR-011, `HUD::ApplySlotMutation` (`src/UI/HudFrameLogic.cpp`) logs, after it writes the
assignment, `slot=<s> spells changed -> slot cooldown kept` when the slot has a running entry. It only reads the
store (Constitution I).

**Alternatives considered**: logging in `Slots::SetSlotSpell` (`Config/`), which would make the config layer depend
on the domain store. Rejected.

## R7. Tick and clears

**Decision**:

- `SpellCooldowns::TickSlots(dt)` counts the slot entries down and returns the ended ones. `UpdateSpellCooldowns`
  calls it right after `Tick(dt)`, under the same pause check, and logs `slot end`.
- `Clear()` empties both maps, returns the total, and bumps `ClearCount()` once. The `cleared (<reason>)` line reports
  spell and slot cooldowns separately.
- `Empty()` is true only when both maps are empty, so the "patch off" clear also fires for a slot cooldown alone.

## R8. The spec 012 hand rule does not change

**Decision**: `ApplyCooldownHandRule` still runs only when the released spell's own cooldown started
(`StartSpellCooldown` returned true). The slot cooldown starts before that check and does not depend on it.

**Rationale**: the spec keeps "the other hand may still cast in the same activation" (edge case, Press mode). Ending
the other hand because of the slot cooldown would change Press and Hold behavior that spec 012 defines.

## R9. No setting, no persistence

**Decision**: no INI key, no menu option, no save data. The bonus applies whenever the spell cooldowns patch is ON.
With the patch OFF nothing starts (FR-010), and every running entry is cleared by the existing "patch off" path.

**Rationale**: the spec fixes the rule (Assumptions). The patch is already opt-in and OFF by default
(Constitution V), and slot cooldowns, like spell cooldowns, are not saved.

## R10. Documentation

**Decision**: `.claude/CLAUDE.md`, section "Spell cooldowns (spec 012)", gains a "slot cooldown (spec 015)" item:
the formula, the start at the first release, the store map, the one reader (`SlotSpellCooldown`), the survival across
assignments, and the new log lines (FR-012, merge gate 4).
