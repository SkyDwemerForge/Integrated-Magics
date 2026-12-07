---

description: "Task list for spec 015: slot cooldown bonus for two-spell slots"
---

# Tasks: Slot cooldown bonus for two-spell slots

**Input**: design documents in `specs/015-two-spell-slot-cooldown/`: [plan.md](plan.md), [spec.md](spec.md),
[research.md](research.md), [data-model.md](data-model.md), [contracts/slot-cooldown.md](contracts/slot-cooldown.md),
[quickstart.md](quickstart.md).

**Tests**: there is no automated harness (Constitution VI), and the spec asks for none. Validation is by build
checks, plus in-game runs by the user, marked **(in-game, user)** and run through the quickstart.

**Organization**:

- **Foundational** (Phase 2): the formula and the slot map in the store, which every story uses.
- **US1** (two-spell slot waits longer, P1, MVP): start the slot cooldown, report it to the gate, HUD and popup, tick
  it.
- **US2** (swaps do not cut it, P1): holds by construction (slot-keyed); adds the "kept" log and its validation.
- **US3** (nothing else changes, P2): a review and the unchanged cases.
- **Polish**: `.claude/CLAUDE.md`, the final builds and the spec status.

## Format: `[ID] [P?] [Story] Description`

- **[P]**: can run in parallel (different files, no dependency on an unfinished task)
- **[Story]**: the user story a task belongs to (US1 to US3, see spec.md)

## Conventions for every code task

- **Style**: identifiers, comments and log messages in English; `.clang-format` (Google-based, 4-space indent, 120
  columns, indented namespaces); keep each file's line endings (LF in this repository).
- **Debug logs**: `MAGIC_DEBUG_LOG` with the `[Cooldown]` prefix and the exact texts of
  [contract §4](contracts/slot-cooldown.md). A value used only by a debug log is computed inside
  `#ifdef MAGIC_DEBUG_LOGGING` or marked `[[maybe_unused]]`, so `release` builds with 0 warnings (spec 010).
- **Layers** (Constitution I): `Domain/` decides; `Application/` only ticks and clears; `UI/` only reads the store.
  No game write is added anywhere.
- **No new session state**: nothing is added to `SessionState`, `HandMode` or the result structs.
- **Untouched**: `ApplyCooldownHandRule`, `StartSpellCooldown`, the cast pipeline (`PumpAutomatic`, `PumpCastPhase`,
  `OnCasterInterrupt`, `SyntheticInput`), `HudController.cpp`, `Popupdrawer.cpp`, `Config/`, persistence, INI and
  strings.
- **Patch OFF = today**: every new path runs only when `Config::MagicConfigAdapter::Get().SpellCooldownsEnabled()` is
  true (FR-010).

---

## Phase 1: Setup

No setup: no new file, dependency, config option or address.

---

## Phase 2: Foundational (blocking prerequisites)

**Purpose**: the formula and the slot map that US1 and US2 use.

- [X] T001 [P] In `include/Shared/SpellCooldownLimits.h`, after `ClampSpellCooldownSecs`, add (research R3):
  - `inline constexpr float kTwoSpellSlotBonusFraction = 0.5f;`
  - `[[nodiscard]] constexpr float TwoSpellSlotCooldownSecs(float a, float b)` returning
    `std::max(a, b) + kTwoSpellSlotBonusFraction * std::min(a, b)`;
  - a comment citing spec 015: a slot with two different spells waits for the longer spell plus half of the other.
    Inputs are already clamped to 0–600 s, so the result is at most 900 s and needs no clamp.
- [X] T002 [P] In `include/Domain/SpellCooldowns.h` (data-model):
  - add `struct SlotCooldownEntry { float totalSecs{0.f}; float remainingSecs{0.f}; std::uint32_t leftID{0};
    std::uint32_t rightID{0}; };` with a comment that `leftID` / `rightID` are for the logs only;
  - add `struct EndedSlotCooldown { int slot{-1}; float totalSecs{0.f}; };`;
  - add `bool fromSlot{false};` to `SlotSpellCooldownInfo`, commented "the slot cooldown (spec 015) ends last;
    spellID is 0";
  - in `SpellCooldowns`, declare `bool StartSlot(int slot, float secs, std::uint32_t leftID, std::uint32_t rightID);`
    (comment: `secs <= 0` or already running: nothing), `std::vector<EndedSlotCooldown> TickSlots(float dt);`,
    `[[nodiscard]] std::optional<SlotCooldownEntry> GetSlot(int slot) const;`, and the member
    `std::unordered_map<int, SlotCooldownEntry> _slots;`;
  - add `[[nodiscard]] std::size_t SlotCount() const noexcept { return _slots.size(); }` (used by the cleared log,
    T009);
  - change `Empty()` to `return _running.empty() && _slots.empty();`;
  - update the `Clear()` comment: removes every spell and slot cooldown, returns how many there were.
- [X] T003 In `src/Domain/SpellCooldowns.cpp`, implement the T002 declarations:
  - `StartSlot`: return false when `secs <= 0.f` or `_slots.contains(slot)`; otherwise
    `_slots.emplace(slot, SlotCooldownEntry{secs, secs, leftID, rightID})` and return true;
  - `TickSlots`: the same loop as `Tick`, over `_slots`, pushing `{slot, totalSecs}` for each ended entry;
  - `GetSlot`: like `Get`;
  - `Clear`: `const std::size_t n = _running.size() + _slots.size();` clear both maps, `++_clearCount`, return `n`.

**Checkpoint**: the project builds; nothing starts a slot cooldown yet.

---

## Phase 3: User Story 1 - A two-spell slot waits longer than its longer spell (Priority: P1) 🎯 MVP

**Goal**: with the patch ON, a slot with two different spells goes on `max + 50% × min` at its first release; the
gate refuses it, the HUD ring and the popup show it, and it ends on time.

**Independent Test**: [quickstart.md §1–§3](quickstart.md): slot A (Firebolt 4 s + Fireball 10 s) is blocked 12 s;
slot C (two 10 s spells) 15 s; one hand only (slot G) still 12 s.

### Implementation for User Story 1

- [X] T004 [US1] In `include/Domain/State.h`, in the `private:` section next to `StartSpellCooldown` (line ~273),
  declare `void StartSlotCooldown(int slot);` with the comment "Spec 015: a two-spell slot's own cooldown, started at
  its first release (research R2)".
- [X] T005 [US1] In `src/Domain/MagicStatePump.cpp`, in the "Spell cooldowns (spec 012)" block, implement
  `MagicState::StartSlotCooldown(int slot)` (research R2, R4, contract §1):
  - return when `!cfg.SpellCooldownsEnabled()`, `slot < 0` or `Slots::IsShoutSlot(slot)`;
  - take the activation's spells: `const bool fromSession = _session.active && _session.activeSlot == slot;`
    `l = fromSession ? _session.activeLeftID : Slots::GetSlotSpell(slot, Hand::Left)`, and `r` the same with
    `activeRightID` / `Hand::Right`. Comment: the session IDs are what this activation equipped, even if the
    assignment changed during the session; the assignment is the fallback for a flush outside that session (R2);
  - return unless `l != 0 && r != 0` (a single spell is not a two-spell slot). The first version also required
    `l != r`; T022 removed it (dual cast gets the bonus, clarification of 2026-12-07);
  - look both up with `RE::TESForm::LookupByID<RE::SpellItem>`; return if either is null;
  - `a = cfg.ResolveCooldown(spellL).secs`, `b = cfg.ResolveCooldown(spellR).secs`,
    `secs = TwoSpellSlotCooldownSecs(a, b)`; return when `secs <= 0.f`;
  - `auto& store = SpellCooldowns::Get();` if `store.StartSlot(slot, secs, l, r)` log
    `[Cooldown] slot start: slot={} L={:#010x} ({:.1f}s) R={:#010x} ({:.1f}s) -> {:.1f}s`; otherwise log
    `[Cooldown] slot already running: slot={} remaining={:.1f}s` with `store.GetSlot(slot)->remainingSecs` (guard the
    optional; compute it inside `#ifdef MAGIC_DEBUG_LOGGING` or inline in the macro arguments).
- [X] T006 [US1] In `src/Domain/MagicStatePump.cpp`, call `StartSlotCooldown` from both release paths (research R2):
  - `MagicState::OnSpellReleased`: `StartSlotCooldown(slot);` as its **first** statement, before
    `if (!StartSpellCooldown(spellID, slot)) return {};`. Comment: the slot cooldown does not depend on the released
    spell's own cooldown, and the spec 012 hand rule below is unchanged (research R8);
  - `MagicState::FlushCooldownStream`: `StartSlotCooldown(slot);` right before its `StartSpellCooldown(id, slot);`.
    Comment: a flushed concentration stream is a release too, and this path does not go through `OnSpellReleased`.

  Do not change `StartSpellCooldown` or `ApplyCooldownHandRule`.
- [X] T007 [US1] In `src/Domain/MagicStatePump.cpp`, extend `MagicState::SlotSpellCooldown(int slot) const`
  (research R5, FR-006):
  - keep the early return for patch OFF and shout slots, so a slot cooldown never blocks a shout or a power;
  - keep the `store.Empty()` early return (it now covers both maps, T002);
  - after the per-hand loop, `if (const auto s = store.GetSlot(slot); s && (!info.onCooldown || s->remainingSecs >
    info.remainingSecs))` set `onCooldown = true`, `fromSlot = true`, `spellID = 0`, `remainingSecs` and `totalSecs`
    from the slot entry;
  - update the function's comment: "the cooldown that ends last among the slot's own cooldown (spec 015) and its
    spells' cooldowns (spec 012)". The `progress` computation is unchanged.
- [X] T008 [US1] In `src/Domain/MagicStateSlot.cpp`, in the spell cooldown gate of `OnSlotPressed` (the
  `SlotSpellCooldown(slot)` refusal, line ~346), log the contract §4 form by source: when `cd.fromSlot`,
  `[Cooldown] slot={} press REFUSED: slot cooldown remaining={:.1f}s/{:.1f}s`; otherwise the existing line unchanged.
  The refusal itself (return `action`) is unchanged.
- [X] T009 [US1] In `src/Application/SpellSystemController.cpp`:
  - in `UpdateSpellCooldowns`, inside the existing "not paused" block, right after the `store.Tick(dt)` loop, add a
    loop over `store.TickSlots(dt)` logging `[Cooldown] slot end: slot={} after {:.1f}s` (`[[maybe_unused]]` loop
    variable, as the existing one);
  - in `ClearSpellCooldowns`, count the slot entries before the clear with `store.SlotCount()` (T002), and log
    `[Cooldown] cleared ({}): {} cooldown(s), {} slot cooldown(s), {} stream watch(es) dropped` with the spell count
    `n - slots`. The "patch off" clear in `UpdateSpellCooldowns` needs no change (`Empty()` covers both maps).
- [X] T010 [US1] Build `release`, then `debug` last, inside the VS environment
  (`vcvars64.bat` then `cmake --build build/release`, then `build/debug`). Both must have 0 warnings; fix any C4189 /
  C4100 from debug-only values.
- [X] T011 [US1] **(in-game, user)** [quickstart.md §1](quickstart.md): slot A blocked 12 s (±0.5 s) 10 times, slot B
  10 times; logs `slot start ... -> 12.0s`, `slot already running`, `press REFUSED: slot cooldown`, `slot end`; the
  HUD ring reaches full exactly when A works again (SC-001, SC-005).
- [ ] T012 [US1] **(in-game, user)** [quickstart.md §2–§3](quickstart.md): slot C blocked 15 s (SC-002); slot G
  (Press without auto-attack) with only one hand cast by hand is still blocked 12 s (FR-003); §3b: slot H's
  concentration stream ended by releasing the hotkey logs `stream flushed` then `slot start` (flush path, R2).

**Checkpoint**: two-spell slots carry the bonus. US1 is done and shippable.

---

## Phase 4: User Story 2 - Swapping the spells does not cut the slot cooldown (Priority: P1)

**Goal**: reassigning, removing or swapping a slot's spells during its slot cooldown leaves it running.

**Independent Test**: [quickstart.md §4](quickstart.md).

### Implementation for User Story 2

The rule holds by construction: the entry is keyed by slot number and no assignment path touches it (research R6).
Only the diagnostic line is added.

- [X] T013 [P] [US2] In `src/UI/HudFrameLogic.cpp`, in `ApplySlotMutation`, after the three `Slots::Set*` calls,
  add (inside `#ifdef MAGIC_DEBUG_LOGGING`) a read of `SpellCooldowns::Get().GetSlot(m.slot)`; when it has a value,
  log `[Cooldown] slot={} spells changed -> slot cooldown kept remaining={:.1f}s/{:.1f}s`. Include
  `Domain/SpellCooldowns.h`. Read only (Constitution I).
- [X] T014 [US2] Rebuild as in T010.
- [ ] T015 [US2] **(in-game, user)** [quickstart.md §4](quickstart.md), cases 4a–4e: the slot stays blocked until 12 s
  after the first cast; 4d blocks until the later end (Bound Sword's); 4e (only if the popup allows a shout on a spell
  slot) lets the shout work at once. Each change logs `spells changed -> slot cooldown kept`. Five tries of 4a
  (SC-003).

**Checkpoint**: the bonus cannot be skipped by reassigning the slot.

---

## Phase 5: User Story 3 - Everything else stays as it is (Priority: P2)

**Goal**: single-spell, dual-cast, shout and power slots, and the patch OFF, behave as today.

**Independent Test**: [quickstart.md §5–§6](quickstart.md).

### Implementation for User Story 3

- [X] T016 [US3] Review the diff (`git diff main`) and confirm:
  - `StartSlotCooldown` returns before any write for patch OFF, a shout slot or an empty hand (the first version also
    for the same spell in both hands, removed by T022), and is called from both `OnSpellReleased` and `FlushCooldownStream`;
  - `SlotSpellCooldown` reports nothing new for a slot without a slot entry, and nothing for a shout slot;
  - `StartSpellCooldown`, `ApplyCooldownHandRule` and the cast pipeline are unchanged;
  - `Clear()` empties both maps and bumps `ClearCount()` once.

  Fix anything that breaks these rules.
- [ ] T017 [US3] **(in-game, user)** [quickstart.md §5](quickstart.md): slot D 10 s with no `slot start`; slot F shout as today; patch OFF: no cooldown; a cast outside the plugin
  starts nothing (SC-004, FR-008, FR-010).
- [ ] T018 [US3] **(in-game, user)** [quickstart.md §6](quickstart.md): a save load and turning the patch OFF clear
  the slot cooldown (`cleared ... 1 slot cooldown(s)`); the ring does not move while paused (FR-009).

**Checkpoint**: no regression outside two-spell slots.

---

## Phase 6: Polish & Cross-Cutting Concerns

- [X] T019 [P] Update `.claude/CLAUDE.md`, section "Spell cooldowns (spec 012)" (FR-012, research R10). Add a
  **Slot cooldown (spec 015)** item:
  - a slot with two different spells goes on `max(a, b) + 50% × min(a, b)` (`TwoSpellSlotCooldownSecs`,
    `Shared/SpellCooldownLimits.h`) at its first counted release, from `MagicState::OnSpellReleased` and
    `FlushCooldownStream` → `StartSlotCooldown`; the spells are the session's `activeLeftID` / `activeRightID` while
    the session is on that slot, else the slot assignment at the release;
  - it lives in `SpellCooldowns`' slot map (`StartSlot`, `GetSlot`, `TickSlots`), is keyed by slot number, survives
    reassignments, and is cleared with the spell cooldowns;
  - `SlotSpellCooldown` reports the later of the slot cooldown and the slot's spells' cooldowns (`fromSlot`), which
    the gate, the HUD and the popup read; shout slots ignore it;
  - the hand rule is unchanged;
  - add the new log lines to the **Logs** item, and `specs/015-two-spell-slot-cooldown/` to the references.

  Also add `SpellCooldowns` slot map to the "A spell goes on cooldown wrongly..." row of "Common tasks → files" if it
  names the store's files.
- [ ] T020 Final builds: `debug`, then **`release` last** to play or publish, both with 0 warnings (merge gate 1).
- [X] T021 Set `**Status**` in `specs/015-two-spell-slot-cooldown/spec.md` to the outcome: implemented, which in-game
  tasks passed and which are pending.

---

## Phase 7: Clarification of 2026-12-07 (dual cast gets the bonus)

After the first in-game run the user decided that a slot with the same spell in both hands also gets the slot
cooldown (spec.md, Clarifications): Fireball + Fireball = 10 + 5 = 15 s.

- [X] T022 In `src/Domain/MagicStatePump.cpp`, `StartSlotCooldown`: drop the `l == r` exclusion (keep `l == 0 ||
  r == 0`, which still excludes a single spell and a two-handed spell); update its comment and the
  `TwoSpellSlotCooldownSecs` comment in `include/Shared/SpellCooldownLimits.h`.
- [X] T023 [P] Update spec.md (Clarifications, US1 scenario 6, US3, FR-001, FR-008, SC-004, entity, assumption),
  research R2, data-model, plan, contract §1, quickstart §2b and §5, and the CLAUDE.md slot cooldown item.
- [X] T024 Rebuild `release`, then `debug` last, 0 warnings.
- [X] T025 **(in-game, user)** [quickstart.md §2b](quickstart.md): the dual-cast slot logs `slot start ... -> 15.0s`
  and is blocked 15 s, while a Fireball-only slot is blocked 10 s; the dual cast itself is unchanged.

---

## Dependencies & Execution Order

### Phase dependencies

- **Phase 2**: T001 and T002 in parallel (different files); T003 after T002.
- **US1**: T004 → T005 → T006 → T007 (same file, in order); T008 and T009 after T003; T010 after T004–T009; T011 and T012 after T010.
- **US2**: T013 after T003; T014 after T013 (can be merged with T010 when T013 is done first); T015 after T014.
- **US3**: T016 after T013; T017 and T018 after T014.
- **Polish**: T019 any time after T009; T020 and T021 last.

### User story dependencies

- **US1**: Phase 2 only. MVP.
- **US2**: Phase 2 for the code; its in-game check needs US1's start (a slot cooldown to keep).
- **US3**: reviews US1 and US2 code.

### Parallel opportunities

- T001 ∥ T002 (different headers).
- T013 (`src/UI/HudFrameLogic.cpp`) ∥ T005–T009 once T003 is done.
- T019 (`.claude/CLAUDE.md`) ∥ any code task.
- The in-game tasks T011, T012, T015, T017 and T018 can run in one game session ([quickstart.md §0](quickstart.md)).

## Parallel Example: User Story 1

```text
# Phase 2:
Task: "T001 formula in include/Shared/SpellCooldownLimits.h"
Task: "T002 slot map declarations in include/Domain/SpellCooldowns.h"

# After T003:
Task: "T005-T007 MagicStatePump.cpp (sequential, same file)"
Task: "T013 [US2] kept log in src/UI/HudFrameLogic.cpp"
Task: "T019 CLAUDE.md"
```

## Implementation Strategy

### MVP first (User Story 1 only)

1. T001–T003, then T004–T010.
2. T011–T012 in game. Stop here: two-spell slots now cost more time.

### Incremental delivery

1. US2: T013–T015 (one log line, plus the swap checks).
2. US3: T016–T018.
3. Polish: T019–T021. Build `release` last.

## Notes

- **Commit after T010**, after T014, and after T019, with Conventional Commits, for example
  `feat(Cooldown): :sparkles: cooldown extra para slots com duas spells`.
- **Out of scope**: a setting for the 50% fraction; saving slot cooldowns across loads.

---

## Phase 8: Concentration fixes found in game (2026-12-07)

The in-game run showed concentration casts cut short (spec.md, Clarifications; FR-013, FR-014). Fixed in this spec
at the user's request.

- [X] T026 In `src/Domain/MagicStatePump.cpp` and `include/Domain/State.h`: add `PartnerCarriesDualCast(hand)`
  (dual cast, partner past `StartRequested` and not finished, partner caster flagged `kDualCasting` and not idle); the
  `PumpAutomatic` retry bound skips a hand for which it is true, and `PumpCastPhase` logs
  `[FLOW] PumpAutomatic: hand=<L|R> idle, partner carries the dual cast -> retry bound skipped` once, when its
  `startFailSecs` crosses `kMaxCastStartSecs` (FR-013).
- [X] T027 In `src/Application/SpellSystemController.cpp`, `UpdateSpellCooldowns`: a watched stream is still
  streaming while the caster holds the spell in `kUnk04`, `kCharging` or `kCasting` (was `kCasting` alone) (FR-014).
- [X] T028 Rebuild `release`, then `debug` last, 0 warnings. Update quickstart §0 (`0x012FCD` is Flames, not
  Firebolt) and add §3c; update `.claude/CLAUDE.md` (retry bound, stream watch).
- [X] T029 **(in-game, user)** [quickstart.md §3c](quickstart.md): a dual-cast Flames slot in Hold lasts while held,
  with `retry bound skipped` and no `ForceExit`; `stream end` and the cooldowns only at the release; a Frostbite slot in
  Hold without auto-attack is not cut.
