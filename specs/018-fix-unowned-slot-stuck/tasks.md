---

description: "Task list for spec 018: a slot with a shout, power or spell the character does not have no longer gets stuck"
---

# Tasks: A slot with a shout, power or spell the character does not have no longer gets stuck

**Input**: design documents in `specs/018-fix-unowned-slot-stuck/`: [plan.md](plan.md), [spec.md](spec.md),
[research.md](research.md), [data-model.md](data-model.md), [contracts/slot-ownership.md](contracts/slot-ownership.md),
[quickstart.md](quickstart.md).

**Tests**: there is no automated harness (Constitution VI), and the spec asks for none. Validation is by build checks,
plus in-game runs by the user, marked **(in-game, user)** and run through the quickstart.

**Organization**:

- **Foundational** (Phase 2): the ownership helpers and `ComputeSlotOwnership`, used by US1, US2 and US3.
- **US1** (shout or power slot the character does not have does nothing, P1, MVP): the shout-branch gate.
- **US2** (spell slot the character does not have does nothing, P2): the spell-branch gate.
- **US3** (the HUD shows unusable slots, P3): `SlotView::owned` and the drawer.
- **US4** (a shout or power slot that never starts ends by itself, P3): the 1.5 s deadline and the forced-exit shout
  release.
- **Polish**: `.claude/CLAUDE.md`, format, final builds and the spec status.

## Format: `[ID] [P?] [Story] Description`

- **[P]**: can run in parallel (different files, no dependency on an unfinished task)
- **[Story]**: the user story a task belongs to (US1 to US4, see spec.md)

## Conventions for every code task

- **Style**: identifiers, comments and log messages in English; `.clang-format` (Google-based, 4-space indent, 120
  columns, indented namespaces); keep each file's CRLF line endings. New files: CRLF, `#pragma once` in headers,
  `#include "PCH.h"`, namespace `IntegratedMagic`.
- **Logs**: the exact texts of [contract §6](contracts/slot-ownership.md#6-diagnostic-lines), through
  `MAGIC_DEBUG_LOG`. A value used only by a debug log is computed inside `#ifdef MAGIC_DEBUG_LOGGING` or marked
  `[[maybe_unused]]`, so `release` builds with 0 warnings (spec 010).
- **State** (Constitution II): the only new state is `ShoutState::started` and `ShoutState::startWaitSecs`. No new
  static, no other field.
- **Threads**: everything runs on the main thread.
- **Untouched**: the cooldown gates and the "active slot pressed again" branches (their order stays), the restore,
  `Config/`, persistence, the assignment popup, the hand-button gate, `CMakeLists.txt` (its version `1.7.0.2` is the
  user's uncommitted change: leave it out of every commit unless the user says otherwise). New sources are picked up by
  the glob in `cmake/CollectFiles.cmake`; re-run the CMake configure if the build does not see them.

---

## Phase 1: Setup

- [X] T001 Create the branch `fix/unowned-slot-stuck` from `main` (`87d4fb5`), carrying the working tree as it is.
  *(Done 2026-12-08 at the user's request.)*

---

## Phase 2: Foundational (blocking prerequisites)

**Purpose**: the ownership test every story reads.

- [X] T002 [P] Create `include/Shared/KnownForms.h` and `src/Shared/KnownForms.cpp` (research R2, R3, data-model §1):
  - `enum class OwnershipReason { Owned, NotKnown, NoFirstWord, WordNotLearned, WordNotUnlocked };` and
    `[[nodiscard]] const char* ToString(OwnershipReason)` returning `owned`, `not known`, `no first word`,
    `word not learned`, `word not unlocked`.
  - `[[nodiscard]] OwnershipReason PlayerHasSpell(const RE::PlayerCharacter* player, const RE::SpellItem* spell);`:
    `Owned` when `player->HasSpell(const_cast<RE::SpellItem*>(spell))`, or the spell is in
    `player->GetActorBase()->actorEffects` (`GetIndex(spell).has_value()`), or in `player->GetRace()->actorEffects`;
    every pointer null-checked; else `NotKnown`. A null player or spell returns `NotKnown`.
  - `[[nodiscard]] OwnershipReason PlayerCanUseShout(const RE::PlayerCharacter* player, const RE::TESShout* shout);`:
    `NotKnown` unless `player->HasShout(const_cast<RE::TESShout*>(shout))` or the shout is in the base's or race's
    `actorEffects` (`GetIndex(shout)`); then `const auto* word = shout->variations[0].word;` (index
    `RE::TESShout::VariationIDs::kOne`): null → `NoFirstWord`; `!word->GetKnown()` → `WordNotLearned`;
    `(word->GetFormFlags() & RE::TESForm::RecordFlags::kUnlocked) == 0` → `WordNotUnlocked`; else `Owned`.
  - No `MagicState` include; no log in these helpers.
- [X] T003 Create `include/Domain/SlotOwnership.h` and `src/Domain/SlotOwnership.cpp` (research R4, data-model §2),
  after T002:
  - `enum class OwnershipKind { Spell, Shout, Power };` and `[[nodiscard]] const char* ToString(OwnershipKind)`
    (`spell`, `shout`, `power`).
  - `struct SlotOwnership { bool assigned = false; bool owned = true; RE::FormID missingID = 0; OwnershipKind kind =
    OwnershipKind::Spell; OwnershipReason reason = OwnershipReason::Owned; };`
  - `[[nodiscard]] SlotOwnership ComputeSlotOwnership(int slot);`, modeled on `ComputeSlotAffordability`
    (`src/Domain/SlotCostUtil.cpp`): no player or invalid slot → default (owned).
    - Shout slot (`Slots::IsShoutSlot`): `form = LookupByID(Slots::GetSlotShout(slot))`; none → default. A
      `TESShout` → `PlayerCanUseShout`, kind `Shout`; a `SpellItem` → `PlayerHasSpell`, kind `Power`. Any other form →
      default.
    - Spell slot: resolve right then left with `LookupByID<RE::SpellItem>(Slots::GetSlotSpell(slot, hand))`; none
      resolves → default. `assigned = true`. Check the right spell, then the left one only if its ID differs; the
      first one not `Owned` sets `owned = false`, `missingID`, `kind = Spell`, `reason`, and stops ("every assigned
      form is owned", spec Q1).
  - It reads game state only (Constitution I); no log.

**Checkpoint**: `debug` builds with the two new files.

---

## Phase 3: User Story 1 - A shout or power slot the character does not have does nothing (Priority: P1) 🎯 MVP

**Goal**: a press of a shout slot whose shout or power the character does not have changes nothing (FR-001 to FR-003,
FR-006 to FR-008, FR-011).

**Independent Test**: quickstart §1, §1b and §2.

- [X] T004 [US1] In `src/Domain/MagicStateSlot.cpp`, `OnSlotPressed`, shout branch: right after the separate shout
  cooldown gate (`SlotShoutCooldown(slot)`) and before `if (_session.active && slot != _session.activeSlot)`, add the
  gate of [contract §2](contracts/slot-ownership.md#2-the-press-gate-onslotpressed):
  `if (const auto own = ComputeSlotOwnership(slot); own.assigned && !own.owned) { MAGIC_DEBUG_LOG("[State]
  OnSlotPressed: slot={} press REFUSED: {}={:#010x} not owned ({})", slot, ToString(own.kind), own.missingID,
  ToString(own.reason)); return action; }`. Include `Domain/SlotOwnership.h`.
- [X] T005 [US1] Build `debug` with 0 warnings.
- [ ] T006 [US1] **(in-game, user)** Run quickstart §1, §1b and §2. Pass: SC-001 and SC-004; the `press REFUSED` lines
  with `shout` / `power` and the right reason.

**Checkpoint**: the reported bug is fixed for shouts and powers.

---

## Phase 4: User Story 2 - A spell slot the character does not have does nothing (Priority: P2)

**Goal**: the same for spell slots, a partly owned two-spell slot included (FR-004, FR-005).

**Independent Test**: quickstart §2b.

- [X] T007 [US2] In `src/Domain/MagicStateSlot.cpp`, `OnSlotPressed`, spell branch: right after the spell cooldown gate
  (`SlotSpellCooldown(slot)`) and before `if (_session.active && slot != _session.activeSlot)`, add the same gate and
  log as T004 (`kind` is `spell`). It must stay before the affordability check, which ends an active session.
- [ ] T008 [US2] **(in-game, user)** Run quickstart §2b. Pass: SC-002; slot H refused as a whole.

---

## Phase 5: User Story 3 - The HUD shows which slots the character cannot use (Priority: P3)

**Goal**: unowned slots get the "cannot pay" look (FR-010).

**Independent Test**: quickstart §3.

- [X] T009 [P] [US3] In `include/UI/HudView.h`, add `bool owned{true};` to `SlotView` next to `canCast`, with a comment
  `// spec 018: false when the character does not have the slot's shout, power or spell`.
- [X] T010 [US3] In `src/Application/HudController.cpp`, in the per-slot loop next to `ComputeSlotAffordability(i)`, set
  `v.slots[i].owned = IntegratedMagic::ComputeSlotOwnership(i).owned;` (after T003, T009). Include
  `Domain/SlotOwnership.h`.
- [X] T011 [US3] In `src/UI/Slotdrawer.cpp`, where `castable` is computed (`const bool castable = !sv.hasSpells ||
  sv.canCast;`), change it to `const bool castable = sv.owned && (!sv.hasSpells || sv.canCast);` (after T009). Check
  that no other place derives the castable look from `canCast` alone; if one does, apply the same rule.
- [ ] T012 [US3] **(in-game, user)** Run quickstart §3.

---

## Phase 6: User Story 4 - A shout or power slot whose shout never starts ends by itself (Priority: P3)

**Goal**: the 1.5 s start deadline, and the shout input released on every forced exit (FR-013, FR-014; research R6,
R7).

**Independent Test**: quickstart §0 and §4.

- [X] T013 [P] [US4] In `include/Domain/State.h`, `ShoutState`: add `bool started{false};` and
  `float startWaitSecs{0.f};` (reset by the existing `Reset()`), and in `MagicState` next to `kMaxActiveTimeoutSecs`:
  `static constexpr float kMaxShoutStartSecs = 1.5f;`.
- [X] T014 [P] [US4] In `include/Domain/CasterUtil.h` / `src/Domain/CasterUtil.cpp`, add
  `[[nodiscard]] bool IsVoiceStarted(RE::PlayerCharacter* player, const RE::TESForm* form);`: true when
  `player->GetMagicCaster(RE::MagicSystem::CastingSource::kOther)` exists, its `state.get()` is not
  `RE::MagicCaster::State::kNone`, and its `currentSpell` is `form` (a power `SpellItem`) or, when `form` is a
  `TESShout`, one of `shout->variations[i].spell` for `i` in `kOne..kThree`. Do **not** read
  `HighProcessData::currentShout`: it stays set after a shout ends (research R6, analysis U1). Null-safe.
- [X] T015 [US4] In `src/Domain/MagicStateSlot.cpp`, `PrepareSlotEntry`, shout branch, next to `_shout.powerAutoSecs =
  0.f;`: `_shout.started = false; _shout.startWaitSecs = 0.f;` (after T013).
- [X] T016 [US4] In `src/Domain/MagicStatePump.cpp`, `OnShoutStop`: right after the early returns, set
  `_shout.started = true;` (after T013). The power early return (`if (_shout.isPower) return result;`) stays before it.
- [X] T017 [US4] In `src/Domain/MagicStatePump.cpp`, `PumpAutomatic`, after the safety timeout block and before the
  power Automatic block, add the deadline of [contract §3](contracts/slot-ownership.md#3-the-shout-start-deadline-pumpautomatic)
  (after T013, T014):
  - Condition: `_shout.modeShoutID != 0 && !_shout.finished && !_shout.started`.
  - `IsVoiceStarted(GetPlayer(), RE::TESForm::LookupByID(_shout.modeShoutID))` → `_shout.started = true;` and log
    `[State] ShoutStart: slot={} form={:#010x} started after {:.2f}s (caster={} spell={:#010x})` (state and spell read
    inside `#ifdef MAGIC_DEBUG_LOGGING`).
  - Debug only: on the session's first pumped frame (`startWaitSecs == 0.f` before the add), when the voice caster
    is out of `kNone` with another spell, log `[State] ShoutStart: slot={} form={:#010x} voice busy with
    spell={:#010x} -> not this slot's start`. No new field or static for it.
  - Else `_shout.startWaitSecs += dt > 0.f ? dt : 0.f;`; at `>= kMaxShoutStartSecs`: log `[State] ShoutStart: slot={}
    form={:#010x} did not start in {:.2f}s -> ForceExit`; if `_shout.held`, set `result.stopShout =
    StopDispatchIntent{held}` (held = `heldSecs`, or 0.1 s when 0) and clear `held` / `heldSecs`;
    `_shout.finished = true;` `mergeForceExit(ForceExit()); return result;`.
- [X] T018 [US4] (FR-015) In `src/Domain/MagicStateLifecycle.cpp`, `ForceExit`: after `result.rightAttack = stopAttack(Right);`,
  if `_shout.held`, set `result.shout = StopDispatchIntent{held}` (held as in T017), clear `_shout.held` and
  `_shout.heldSecs`, and log `[State] ForceExit: shout input released held={:.3f}s` ([contract §4](contracts/slot-ownership.md#4-forced-exit-shout-release-forceexit-handleforceexitresult)).
  `ForceExitNoRestore` calls `ForceExit`, so it gets it too.
- [X] T019 [US4] In `src/Application/SpellSystemController.cpp`, `HandleForceExitResult`: after the `rightAttack`
  dispatch and before the restore, `if (result.shout) IntegratedMagic::detail::DispatchShout(0.0f,
  result.shout->heldSecs);`, and add `shout={}` to its existing log line. In `PumpAutomatic`'s `mergeForceExit` the
  `src.shout` is already copied to `result.stopShout`, which `OnFrame` dispatches; check that the T017 path does not
  dispatch the release twice (T017 clears `held` before `ForceExit`, so `ForceExit` adds none).
- [X] T020 [US4] Review, no code expected: every `ForceExit` caller (`ConsumeInputExitRequests`, `NotifyAnimEvent`
  `blockStart`/`BashExit`/stagger/knockdown, `ShouldForceInterrupt`, the safety timeout, the cast-start retry bound,
  `NotifyLoadGame`, `ConsumeForceExitResult`) goes through `HandleForceExitResult` or `PumpAutomatic`'s
  `mergeForceExit`, so the shout release reaches the game once. Note any caller that drops `result.shout` in
  `research.md` R7 and fix it. *(Reviewed: all controller callers, including the deferred `ForceExitNoRestore` of the
  input layer and the equip sink, go through `HandleForceExitResult`; the pump callers through `mergeForceExit`. None
  drops it.)*
- [X] T021 [US4] Build `release`, then `debug`, both with 0 warnings.
- [ ] T022 [US4] **(in-game, user)** Run quickstart §0 and §4, including the dual-cast regression (Constitution IV).
  Pass: SC-005, SC-007, SC-008; the `ShoutStart` and `ForceExit: shout input released` lines. If §0 shows a working shout or power with `did not start`, stop and
  revisit research R6.

---

## Phase 7: Polish & Cross-Cutting Concerns

- [X] T023 [P] Update `.claude/CLAUDE.md` (research R9): `ShoutState` fields (`started`, `startWaitSecs`); a
  "Slot ownership (spec 018)" section (the helpers, the gate's place in `OnSlotPressed`, the HUD look, the start
  deadline, the `ForceExit` shout release, the logs); `SlotView::owned` in the HUD section; a Common tasks row ("A slot
  does nothing when pressed, or a shout or power slot ends after 1.5 s").
- [X] T024 Run clang-format (x64 binary, `D:\Program Files\Microsoft Visual Studio\18\Community\VC\Tools\Llvm\x64\bin\clang-format.exe`)
  on every changed and new source file; keep only the changes in lines this spec touched; check CRLF.
- [X] T025 Build `release`, then `debug` last, both with 0 warnings (SC-006); the debug DLL is the installed one for
  the in-game runs.
- [ ] T026 After T006, T008, T012 and T022 pass, set the "Status" line of `specs/018-fix-unowned-slot-stuck/spec.md` to
  "Implemented on `fix/unowned-slot-stuck`; validated in game by the user on YYYY-MM-DD (T006, T008, T012, T022)", and
  mark the tasks `[X]`.

---

## Dependencies & Execution Order

- **Foundational**: T002 → T003.
- **US1**: T004 after T003; T005 after T004; T006 after T005.
- **US2**: T007 after T004 (same file, same pattern); T008 after T025 or any debug build with T007.
- **US3**: T009 any time; T010 after T003 and T009; T011 after T009; T012 after a debug build with T010–T011.
- **US4**: T013, T014 any time; T015 after T013; T016, T017 after T013 (T017 also after T014), T016 and T017 sequential
  (same file); T018 after T013; T019 after T018; T020 after T019; T021 after T015–T020; T022 after T021.
- **Polish**: T023 any time after T019; T024 after all code tasks; T025 after T024; T026 last.
- The in-game runs (T006, T008, T012, T022) can be done in one session on the final debug build (T025).

## Parallel Opportunities

- T002 with T009, T013 and T014 (different new or untouched files).
- After T003: T004/T007 (`MagicStateSlot.cpp`), T010 (`HudController.cpp`) and T011 (`Slotdrawer.cpp`) touch different
  files.
- T018 (`MagicStateLifecycle.cpp`) alongside T016–T017 (`MagicStatePump.cpp`).
- T023 alongside any code task after T019.

## Implementation Strategy

1. **MVP**: T002–T006. Fixes the reported case: a shout or power slot the character does not have no longer activates.
2. **Then**: US2 (T007–T008), US3 (T009–T012), US4 (T013–T022), validated in one in-game session.
3. **Finish**: T023–T026.
