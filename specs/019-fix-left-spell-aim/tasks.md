---

description: "Task list for spec 019: a left-hand slot cast with weapons sheathed fires where the player aims"
---

# Tasks: A left-hand slot cast with weapons sheathed fires where the player aims

**Input**: design documents in `specs/019-fix-left-spell-aim/`: [plan.md](plan.md), [spec.md](spec.md),
[research.md](research.md), [data-model.md](data-model.md),
[contracts/sheathed-left-cast.md](contracts/sheathed-left-cast.md), [quickstart.md](quickstart.md).

**Tests**: there is no automated harness (Constitution VI), and the spec asks for none. Validation is by build checks,
plus in-game runs by the user, marked **(in-game, user)** and run through the quickstart.

**Organization**:

- **Foundational** (Phase 2): the diagnostic lines and the in-game diagnosis (research R2, R4, R5). They decide
  whether US1 keeps the fix of research R3 or switches to the fallback F2.
- **US1** (the left-hand spell fires where the player aims, P1, MVP): `SlotPressAction::raiseHands`.
- **US2** (the cases that already work keep working, P2): regression runs; no code of its own.
- **Polish**: `.claude/CLAUDE.md`, format, final builds and the spec status.

## Format: `[ID] [P?] [Story] Description`

- **[P]**: can run in parallel (different files, no dependency on an unfinished task)
- **[Story]**: the user story a task belongs to (US1, US2, see spec.md)

## Conventions for every code task

- **Style**: identifiers, comments and log messages in English; `.clang-format` (Google-based, 4-space indent, 120
  columns, indented namespaces); keep each file's CRLF line endings.
- **Logs**: the exact texts of [contract §5](contracts/sheathed-left-cast.md#5-diagnostic-lines-debug-build), through
  `MAGIC_DEBUG_LOG`. A value used only by a debug log is computed inside `#ifdef MAGIC_DEBUG_LOGGING` or marked
  `[[maybe_unused]]`, so `release` builds with 0 warnings (spec 010).
- **State** (Constitution II): no new `MagicState` field and no static. The only new data is the intent field
  `SlotPressAction::raiseHands`.
- **Threads**: everything runs on the main thread.
- **Untouched**: `EnsureActiveWithSnapshot`, `ShouldForceInterrupt` (`leftOnlyFromSheathed`), `ExitAllNow` and the
  restore, `SetSkipEquipVars`, the shout branch of `OnSlotPressed`, the cast pump (`PumpAutomatic`, `PumpCastPhase`,
  `OnCasterInterrupt`), `SyntheticInput`, `Config/`. `CMakeLists.txt` has an uncommitted change by the user: leave it
  out of every commit unless the user says otherwise.

---

## Phase 1: Setup

- [X] T001 Create the branch `fix/left-spell-aim` from `main` (`309062f`), carrying the working tree as it is
  (the uncommitted `CMakeLists.txt` change stays uncommitted).

---

## Phase 2: Foundational (diagnosis, blocking)

**Purpose**: confirm the cause before the fix (research R2, R4). The lines added here stay in the final code.

- [X] T002 Add the release line in `SpellSystemController::OnCastStarted`, `src/Application/SpellSystemController.cpp`
  (research R5, contract §5): after the existing `OnCastStarted` log, when `IntegratedMagic::MagicState::Get().IsActive()`,
  log `[SpellSystem] Release hands: hand=<L|R> spell=<id> {}` with `IntegratedMagic::DescribeHandsForLog(
  RE::PlayerCharacter::GetSingleton())` (`include/Shared/HandDiagnostics.h`, already used in this file). Wrap the
  whole block in `#ifdef MAGIC_DEBUG_LOGGING` so the description is never built in release. Format the spell as
  `{:#010x}` (`0` when null), the hand as `L` / `R`.
- [X] T003 Build `release` then `debug` (`cmake --build build/release`, `cmake --build build/debug`, debug last so its
  DLL is the one in MO2); 0 new warnings in both.
- [X] T004 **(in-game, user)** *(Answered by T009's run: its `Release hands:` lines refuted H1, so the run on the
  diagnostics-only build was not needed.)* Run [quickstart §0](quickstart.md#0-diagnosis-before-the-fix-r2-r4) on this build (the
  behavior is still `main`'s): the three right-hand cases (Flames, empty, sword) with slot L1. Record, for each, the
  `Release hands:` weapon state and `eq=` value, and where Firebolt went. Append the result to
  [research.md](research.md) R2 as "Evidence (2026-12-xx)": H1 confirmed, or H3 (released drawn and still wrong).

**Checkpoint**: the cause is recorded. If H1 holds, Phase 3 applies R3 as written. If not, Phase 3 still applies R3
(it is cheap), and T009 decides whether F2 is needed.

---

## Phase 3: User Story 1 - The left-hand spell fires where the player aims (Priority: P1) 🎯 MVP

**Goal**: with weapons sheathed and a spell in the right hand, a left-only slot raises the hands itself before the
left cast, so the spell fires toward the crosshair.

**Independent Test**: weapons sheathed, Flames in the right hand, aim at a fixed target, press a slot with Firebolt in
its left entry only, in each mode. The projectile hits under the crosshair, and the gear comes back (quickstart §1).

### Implementation for User Story 1

- [X] T005 [P] [US1] Add the intent field in `include/Shared/SlotPressAction.h` (data-model): in `struct
  SlotPressAction`, right after `bool needsSkipEquipVars{false};`, add `bool raiseHands{false};` with a one-line
  comment: "The controller raises the hands (DrawWeaponMagicHands) after the instant variable. Set only when
  needsSkipEquipVars is true (spec 019)."
- [X] T006 [US1] Decide `raiseHands` in `MagicState::OnSlotPressed`, spell branch, `src/Domain/MagicStateSlot.cpp`
  (research R3, data-model rule, contract §2), after T005. Right after `action.needsSkipEquipVars =
  e.needsSkipEquipVars;` (the spell branch, not the shout branch):
  - `const bool rightHandHoldsSpell = (_restore.snapshot.rightSpell != nullptr);`
  - `action.raiseHands = action.needsSkipEquipVars && (e.hasRight || (e.hasLeft && rightHandHoldsSpell));`
    — the rule verbatim from data-model: `raiseHands = needsSkipEquipVars && (hasRight || (hasLeft &&
    snapshot.rightSpell != nullptr))`.
  - When `action.needsSkipEquipVars`, log once: `[State] OnSlotPressed: sheathed activation raiseHands={} ({})`, with
    `raiseHands` as `0` / `1` and the reason: `right spell in slot` when `e.hasRight`; else `right hand holds spell`
    when `rightHandHoldsSpell`; else `left-only, right hand weapon` when `_restore.snapshot.rightObj.base != nullptr`;
    else `left-only, right hand empty`. Build the reason only under `#ifdef MAGIC_DEBUG_LOGGING`.
  - Add a short comment above the rule: a left-only slot leaves the draw to the game (#71, so a right weapon is not
    drawn); with a spell already in the right hand that magic draw fires the left spell off-aim, so the plugin raises
    the hands itself as for a right-hand slot (spec 019).
  - Do not change anything else in the function (the dual-cast decision, the disable / equip intents, `EnterHand`).
- [X] T007 [US1] Execute `raiseHands` in `SpellSystemController::DispatchSlotEvents`,
  `src/Application/SpellSystemController.cpp` (contract §1, §3), after T005 and T006: in the `if
  (action.needsSkipEquipVars)` block, delete the `hasRightSpell` `std::any_of` over `spellsToEquip` and replace `if
  (hasRightSpell) player->DrawWeaponMagicHands(true);` with `if (action.raiseHands) { MAGIC_DEBUG_LOG("[SpellSystem]
  DispatchSlotEvents: DrawWeaponMagicHands(true) (raiseHands)"); player->DrawWeaponMagicHands(true); }`. Keep the
  order of contract §3: `ResetSkipEquipToken`, `SetSkipEquipVars`, the draw, then the equips. Remove `<algorithm>`
  only if nothing else in the file uses it.
- [X] T008 [US1] Build `release` then `debug`; 0 new warnings in both (FR-010).
- [X] T009 [US1] **(in-game, user)** First run of quickstart §1 on the T008 build (2026-12-08, Flames left only,
  Healing right, Hold). **Result**: the angle stayed wrong; R3 refuted. The log showed the release drawn (`ws=3`) in
  both the correct and the wrong case, and a different draw: weapon draw (`WeapEquip_Out`, `tailCombatState`) with an
  empty right hand, magic draw (`Magic_Equip_Out`, no `tailCombatState`) with a spell in it. Recorded in research.md
  (Evidence); the user chose F2.

### F2: empty the right hand for the cast (added 2026-12-08, after T009)

- [X] T016 [US1] In `include/Shared/SlotPressAction.h`, add `RE::SpellItem* clearRightSpell{nullptr};` after `raiseHands`, with a
  comment: the controller clears the right hand's spell before the equips; a left-only slot activated sheathed while
  the right hand holds a spell; the right hand is marked dirty, so the restore re-equips it (spec 019). Reword the
  `raiseHands` comment: set only when `needsSkipEquipVars` and the slot equips a right-hand spell.
- [X] T017 [US1] In `MagicState::OnSlotPressed`, spell branch, `src/Domain/MagicStateSlot.cpp` (data-model rules,
  contract §2): replace T006's rule with `action.raiseHands = action.needsSkipEquipVars && e.hasRight;` and
  `if (action.needsSkipEquipVars && e.hasLeft && !e.hasRight && _restore.snapshot.rightSpell) action.clearRightSpell =
  _restore.snapshot.rightSpell->As<RE::SpellItem>();`. After the `if (e.hasRight) { ... MarkDirty(Right); }` block, add `if (action.clearRightSpell)
  MarkDirty(Right);`. The debug line becomes `[State] OnSlotPressed: sheathed activation raiseHands={} clearRight={}
  ({})` with the reasons `right spell in slot`, `left-only, right spell cleared`, `left-only, right hand weapon`,
  `left-only, right hand empty` (under `#ifdef MAGIC_DEBUG_LOGGING`). The comment explains the magic draw and why the
  right hand is emptied.
- [X] T018 [US1] In `SpellSystemController::DispatchSlotEvents`, `src/Application/SpellSystemController.cpp`
  (contract §3): before the `needsSkipEquipVars` block, `if (action.clearRightSpell) { MAGIC_DEBUG_LOG("[SpellSystem]
  DispatchSlotEvents: right spell <id> cleared for the cast");
  IntegratedMagic::MagicAction::ClearHandSpell(player, action.clearRightSpell, IntegratedMagic::Hand::Right);
  MAGIC_DEBUG_LOG("[SpellSystem] Clear hands (after): {}", DescribeHandsForLog(player)); }`. By reference: the first
  version cleared through the caster (`ClearHandSpell(player, Right)`), which does nothing while sheathed (in-game run
  2: `caster has no spell, skipping`, the magic draw stayed).
- [X] T019 [US1] `clang-format` check on the three files, then build `release` then `debug`; 0 new warnings. *(Done
  2026-12-08 16:03, debug installed in MO2.)*
- [X] T020 [US1] **(in-game, user)** *(2026-12-08 run 3: left-only slot aimed, Healing back after the sheathe,
  confirmed by the user. §1b and §5 not run yet.)* Run [quickstart §1](quickstart.md#1-spell-in-the-right-hand-aimed-us1-fr-001-to-fr-003-sc-001-sc-002)
  (SC-001, SC-002, SC-004, SC-005, FR-003), [§1b](quickstart.md#1b-edge-cases-with-a-spell-in-the-right-hand-spec-edge-cases)
  (spec Edge Cases) and [§5](quickstart.md#5-patches-fr-007) (FR-007; with Skip Equip Animation off, no `cast did not
  start` and no `EquipAnimGrace` line). Expected: the spell hits; `raiseHands=0 clearRight=<Healing id> (left-only, right spell
  cleared)`, `right spell <id> cleared for the cast`, the weapon draw events; at the end `dirtyRight=true`
  and the right spell back in `Restore hands (after)`. If the angle is still wrong, record it in research.md and stop.

### Two-spell slots: the deferred right spell (added 2026-12-08, after in-game run 3)

- [X] T021 [US1] `include/Domain/State.h`: `SessionState::deferredRightSpell`, `deferredRightWaitSecs`,
  `ClearDeferredRight()`; `kMaxDeferredRightEquipSecs = 1.5f`; `ResetSessionState` calls `ClearDeferredRight()`.
  `include/Shared/PumpResults.h`: `PumpAutomaticResult::equipDeferredRight`. `include/Shared/SlotPressAction.h`:
  `raiseHandsAfterEquip` (data-model, research R7).
- [X] T022 [US1] `src/Domain/MagicStateSlot.cpp`: in `OnSlotPressed`, `deferRight = needsSkipEquipVars && hasLeft &&
  hasRight`; `raiseHands` excludes it, `raiseHandsAfterEquip = deferRight`, `clearRightSpell` for any left-casting
  slot; a deferred right spell goes to `_session.deferredRightSpell` instead of `spellsToEquip` (still `MarkDirty`).
  `OnEquipComplete` dispatches nothing while it is set. `src/Domain/MagicStateLifecycle.cpp`: `ClearDeferredRight()`
  in `EnsureActiveWithSnapshot` and `PrepareForOverwriteToSlot`.
- [X] T023 [US1] `src/Domain/MagicStatePump.cpp`: in `PumpAutomatic`, before the retry bound, the wait of research
  R7 (drop when both hands finished; `kDrawn` or 1.5 s → `equipDeferredRight`; `ShouldForceInterrupt` while waiting).
  `src/Application/SpellSystemController.cpp`: `DrawWeaponMagicHands(true)` after the equips when
  `raiseHandsAfterEquip`; after `PumpAutomatic`, equip `equipDeferredRight` with `skipAnim = true`, run
  `OnEquipComplete` and press the returned hands in the same frame.
- [X] T024 [US1] `clang-format` check (new lines clean), build `release` then `debug`: 0 warnings (16:12).
- [X] T025 [US1] **(in-game, user)** *(2026-12-08: confirmed, "Funcionou!")* Run [quickstart §1c](quickstart.md#1c-two-spell-slot-with-weapons-sheathed-fr-012-sc-008)
  and [§4](quickstart.md#4-dual-cast-regression-constitution-iv-sc-006) step 1, then repeat §1 step 1 (left-only
  still aimed).

### Weapons drawn: the same remedy (added 2026-12-08, after T025)

- [X] T026 [US1] First try (16:24 build): the left-only remedy and a deferred right spell waiting for the replayed
  draw's event. In game: left-only aimed; two-spell slot refuted (research R8), the draw-event wait removed.
- [X] T027 [US1] `src/Domain/MagicStateSlot.cpp`: `drawnLeftCast` in `OnSlotPressed` (new session, not sheathed, Skip
  Equip Animation on, left entry, snapshot right spell and no left spell). Left-only (`drawnSwap`): `clearRightSpell`.
  Two spells: `skipAnim = false`, `fullEquipAnim`. Log `drawn activation`. `include/Shared/SlotPressAction.h`:
  `fullEquipAnim`. `src/Application/SpellSystemController.cpp`: `SetSkipEquipVars(false)` before the equips.
- [X] T028 [US1] Build `release` then `debug`: 0 warnings (16:36).
- [X] T029 [US1] **(in-game, user)** *(2026-12-08: confirmed, "Esta funcionando")* Run [quickstart §1d](quickstart.md#1d-weapons-drawn-spell-in-the-right-hand-fr-013-sc-009).
  If the replayed draw is still `Magic_Equip_Out`, apply the fallback of research R8.

**Checkpoint**: User Story 1 works: the reported case fires aimed.

---

## Phase 4: User Story 2 - The cases that already work keep working (Priority: P2)

**Goal**: every other weapon state and right-hand content behaves as before.

**Independent Test**: quickstart §2, §3 and §4.

- [ ] T010 [US2] **(in-game, user)** Run [quickstart §2](quickstart.md#2-right-hand-empty-or-with-a-weapon-unchanged-us2-fr-005-sc-003)
  and [§3](quickstart.md#3-other-activations-unchanged-us2-fr-005) (FR-005, SC-003): right hand empty or holding the
  sword logs `raiseHands=0 clearRight=0x00000000 (left-only, right hand <empty|weapon>)`, no draw or clear line, and still hits;
  weapons drawn and shout slots log no `sheathed activation` line; a right-hand slot logs `raiseHands=1 clearRight=0x00000000
  (right spell in slot)`.
- [ ] T011 [US2] **(in-game, user)** Run [quickstart §4](quickstart.md#4-dual-cast-regression-constitution-iv-sc-006),
  the dual-cast regression (Constitution IV, SC-006): both hands DOWN together, a restart releases and presses both,
  one dual cast fires, sheathed and drawn.

**Checkpoint**: no regression.

---

## Phase 5: Polish & cross-cutting concerns

- [X] T012 [P] Update `.claude/CLAUDE.md` (redone for F2 after T020's build) (research R6, Constitution workflow gate 4):
  - "Per-frame data flow": replace "Optionally calls MagicAction::SetSkipEquipVars + DrawWeaponMagicHands" with: the
    instant variable when `needsSkipEquipVars`, and `DrawWeaponMagicHands(true)` when `SlotPressAction::raiseHands`
    (a right-hand spell in the slot, or a left-only slot while the right hand holds a spell, spec 019).
  - "Hand diagnostics": add `[SpellSystem] Release hands: hand=<L|R> spell=<id> ...`, at each cast start during a
    session, and `[State] OnSlotPressed: sheathed activation raiseHands=<0|1> (<reason>)`.
  - "Common tasks → files": a row "A left-hand slot cast with weapons sheathed fires at a wrong angle" →
    `src/Domain/MagicStateSlot.cpp` (`OnSlotPressed` `raiseHands`), `src/Application/SpellSystemController.cpp`
    (`DispatchSlotEvents` draw, `OnCastStarted` release line); check the `sheathed activation` and `Release hands:`
    lines first (`specs/019-fix-left-spell-aim/`).
- [X] T013 [P] Run `clang-format` (the repository's `.clang-format`) on the changed source files only:
  `include/Shared/SlotPressAction.h`, `src/Domain/MagicStateSlot.cpp`, `src/Application/SpellSystemController.cpp`;
  revert any change outside the lines this spec touched.
- [X] T014 Final builds: `release`, then `debug` last; 0 warnings in both (FR-010, SC-007).
- [X] T015 Update the **Status** line of [spec.md](spec.md) (implemented on `fix/left-spell-aim`, builds clean,
  in-game validation state: T020, T010, T011) and the notes of
  [checklists/requirements.md](checklists/requirements.md).

---

## Dependencies & Execution Order

### Phase Dependencies

- **Setup (T001)**: none.
- **Foundational (T002 → T003 → T004)**: after Setup. T004 is the user's in-game run; Phase 3 code can be written
  meanwhile, but T009's decision reads T004's evidence.
- **US1 (T005 → T006 → T007 → T008 → T009 → T016 → T017 → T018 → T019 → T020)**: after T002 (same file as T007).
  T016–T020 are the F2 fix added after T009 refuted R3.
- **US2 (T010, T011)**: after T008, on the same build as T009; can run in the same game session.
- **Polish (T012 to T015)**: after T009's decision (F2 would change the docs).

### Within User Story 1

- T005 (header) first; T006 (domain) and T007 (controller) read the field.
- T006 and T007 are in different files but T007 relies on T006's rule; do them in order.

### Parallel Opportunities

- T005 can be written in parallel with T002 (different files).
- T012 and T013 in parallel.
- T020, T025, T010 and T011 are one in-game session on the same build.

---

## Parallel Example: User Story 1

```text
Task: "T002 Release hands line in src/Application/SpellSystemController.cpp"
Task: "T005 raiseHands field in include/Shared/SlotPressAction.h"
```

---

## Implementation Strategy

### MVP First (User Story 1)

1. T001 branch.
2. T002–T004: diagnostics, build, diagnosis in game.
3. T005–T009: the fix, build, validation in game. **Stop and validate**: the reported case fires aimed.

### Incremental Delivery

1. MVP (US1) → the reported bug is fixed.
2. US2 regression runs → no other activation changed.
3. Polish → docs, format, final builds, status.

---

## Notes

- [P] tasks = different files, no dependency on an unfinished task.
- Commit per phase with Conventional Commits, for example `fix(Spell): :bug: raise the hands for a sheathed left-only
  slot when the right hand holds a spell`, ending with the attribution line from the session.
- Never commit `CMakeLists.txt` unless the user asks.
