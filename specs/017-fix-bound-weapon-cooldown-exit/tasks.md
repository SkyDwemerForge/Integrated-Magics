---

description: "Task list for spec 017: bound weapon stays summoned when its cooldown starts"
---

# Tasks: Bound weapon stays summoned when its cooldown starts

**Input**: design documents in `specs/017-fix-bound-weapon-cooldown-exit/`: [plan.md](plan.md), [spec.md](spec.md),
[research.md](research.md), [data-model.md](data-model.md), [contracts/hand-rule.md](contracts/hand-rule.md),
[quickstart.md](quickstart.md).

**Tests**: there is no automated harness (Constitution VI), and the spec asks for none. Validation is by build checks,
plus in-game runs by the user, marked **(in-game, user)** and run through the quickstart.

**Organization**:

- **Foundational** (Phase 2): the shared `SummonsWeapon` helper and the two new `MagicState` declarations.
- **US1** (the summoned weapon stays until the player ends the slot, P1, MVP): the hand rule exception, the timeout
  exemption and the dismissal exit.
- **US2** (Hold keeps the weapon while held, P2): covered by the US1 code; a path review and its validation.
- **US3** (nothing else changes, P3): a review of the unchanged paths and the regression validation.
- **Polish**: `.claude/CLAUDE.md`, format, final builds and the spec status.

## Format: `[ID] [P?] [Story] Description`

- **[P]**: can run in parallel (different files, no dependency on an unfinished task)
- **[Story]**: the user story a task belongs to (US1 to US3, see spec.md)

## Conventions for every code task

- **Style**: identifiers, comments and log messages in English; `.clang-format` (Google-based, 4-space indent, 120
  columns, indented namespaces); keep each file's CRLF line endings.
- **Logs**: the exact texts of [contract §3](contracts/hand-rule.md#3-diagnostic-lines), through `MAGIC_DEBUG_LOG`. A
  value used only by a debug log is computed inside `#ifdef MAGIC_DEBUG_LOGGING` or marked `[[maybe_unused]]`, so
  `release` builds with 0 warnings (spec 010).
- **No new state** (Constitution II, research R3, R9, R10): no field in `HandMode`, `SessionState` or
  `RestoreContext`, no flag, no static; every decision reads the session and the player's hands when it runs.
- **Threads**: `MagicState` is called only on the main thread; the equip sink defers through
  `SKSE::GetTaskInterface()->AddTask`.
- **Untouched**: `OnSpellReleased`, `StartSpellCooldown`, `StartSlotCooldown`, the gate in `OnSlotPressed`,
  `ShouldForceInterrupt`, the restore, the hand-button gate, `IsAssociatedBoundWeaponOfSlot`'s body, `Config/`,
  persistence, `CMakeLists.txt` (its version `1.7.0.1` is the user's uncommitted change: leave it and the
  `.claude/tasks/` changes out of every commit unless the user says otherwise).

---

## Phase 1: Setup

- [X] T001 Create the branch `fix/bound-weapon-cooldown-exit` from `main` (`edb6acd`), carrying the working tree as it
  is, and name it in the "Feature Branch" line of `specs/017-fix-bound-weapon-cooldown-exit/spec.md` and the "Branch"
  line of `specs/017-fix-bound-weapon-cooldown-exit/plan.md`. *(Done 2026-12-08 at the user's request.)*

---

## Phase 2: Foundational (blocking prerequisites)

**Purpose**: the helper and declarations US1 builds on.

- [X] T002 [P] Add `[[nodiscard]] bool SummonsWeapon(const RE::MagicItem* spell, RE::FormID weapon);` to
  `include/Shared/SpellTypeDetector.h` (namespace `IntegratedMagic`, next to `DetectSpellType`) and define it in
  `src/Shared/SpellTypeDetector.cpp` (research R11): false for a null spell or `weapon == 0`; true when an effect
  `entry` with a non-null `entry->baseEffect` has `GetArchetype() == RE::EffectArchetypes::ArchetypeID::kBoundWeapon`
  and a non-null `entry->baseEffect->data.associatedForm` whose `GetFormID() == weapon`.
- [X] T003 [P] In `include/Domain/State.h`, declare in `MagicState` (public, next to `OnSpellReleased` /
  `OnCooldownStreamEnded`): `StateExitResult OnBoundWeaponDismissed(RE::FormID weapon);` and, in the private
  helpers, `[[nodiscard]] bool IsBoundWeaponHeld() const;`, each with a one-line comment naming spec 017 (R9, R10).

---

## Phase 3: User Story 1 - The summoned weapon stays until the player ends the slot (Priority: P1) 🎯 MVP

**Goal**: with spell cooldowns on, a bound weapon in Press mode (with or without auto-attack) stays summoned, past
30 s, until the player presses the hotkey again or the game dismisses it, while its cooldown counts down from the
summon.

**Independent Test**: quickstart §1, §1b and §2.

- [X] T004 [US1] In `MagicState::ApplyCooldownHandRule` in `src/Domain/MagicStatePump.cpp` (research R3, contract §1),
  add the bound weapon exception **after** the early return for `ActivationMode::Automatic` / Hold with
  `wantAutoAttack`, and **before** the `owed` Skip Channeling check:
  - `if (DetectSpellType(sessionSpell) == SpellType::Bound) { MAGIC_DEBUG_LOG(...); return result; }`
    (`sessionSpell` is already matched to `spellID` above, so it is non-null here.)
  - Log text, exactly: `[Cooldown] hand={} mode={} spell={:#010x} bound weapon -> hand rule skipped (weapon stays)`,
    with `L`/`R`, `Press`/`Hold` (as the existing `finish + finalize` line computes them) and `spellID`.
  - A short comment: a bound weapon spell is released at the summon; ending the hand would restore the previous gear
    and dismiss the weapon, so the cooldown runs while the weapon stays (spec 017).
  - Nothing else in the function changes.
- [X] T005 [US1] In `MagicState::OnSpellFired`'s `if (hm.pressActive)` branch in `src/Domain/MagicStatePump.cpp`
  (research R4, contract §1):
  - add `DetectSpellType(sessionSpell) != SpellType::Bound` to the condition that already tests
    `SpellCooldownsEnabled() && sessionSpell && SpellCooldowns::Get().Get(sessionSpell->GetFormID())`, so neither the
    single-hand nor the dual case calls `FinishHand` for a bound weapon;
  - when the cooldown is on and running but the spell is a bound weapon, log exactly
    `[Cooldown] hand={} mode=Press spell={:#010x} bound weapon -> hand rule skipped (after fire)` (`L`/`R`, the
    session spell's form ID), e.g. through an `else if` on the same cooldown test;
  - keep the branch's other effects: `autoActive = false`, `chargeComplete = false`, `waitingChargeComplete = false`,
    `autoCastPhase = Done`, and the `magickaToDrain` computed before the branch.
- [X] T006 [US1] In `src/Domain/MagicStatePump.cpp` (research R9, R11, data-model §2):
  - define `bool MagicState::IsBoundWeaponHeld() const`: false if `!_session.active` or no player (`GetPlayer()`);
    read the player's `GetEquippedObject(true)` and `GetEquippedObject(false)`; for each hand `h` whose session spell
    (`_session.modeSpellLeft/Right`) is non-null, `!ModeFor(h).finished` and `DetectSpellType(spell) ==
    SpellType::Bound`, return true if either equipped object is a weapon (`->Is(RE::FormType::Weapon)`) and
    `SummonsWeapon(spell, obj->GetFormID())`; else false;
  - in `PumpAutomatic`, change the timeout block (`if (_session.activeTimeoutSecs > kMaxActiveTimeoutSecs)`): if
    `IsBoundWeaponHeld()`, log exactly `[State] PumpAutomatic: TIMEOUT skipped, bound weapon in hand slot={} -> timer
    restarted` (`_session.activeSlot`), set `_session.activeTimeoutSecs = 0.f` and continue the function; otherwise
    keep the existing `TIMEOUT -> ForceExit` lines as they are. Add a comment naming spec 017 (clarification option A)
    and that the timeout stays the fallback once the weapon is gone.
- [X] T007 [US1] In `src/Domain/MagicStatePump.cpp`, define `StateExitResult MagicState::OnBoundWeaponDismissed(
  RE::FormID weapon)` (research R10, data-model §3, contract §2):
  - `!_session.active` → log `[State] OnBoundWeaponDismissed: weapon={:#010x} ignored (not active)`, return `{}`;
  - the player (`GetPlayer()`; none → return `{}`); `heldNow` = either `GetEquippedObject(true/false)` has
    `GetFormID() == weapon`;
  - for each hand `h`: it matches when its session spell is non-null, `!ModeFor(h).finished` and
    `SummonsWeapon(spell, weapon)`. If `heldNow`, or `GetEquippedObject(IsLeft(h)) == spell` for a matching hand, that
    hand is skipped;
  - no matching hand at all → log `... ignored (no hand)`; matching but all skipped → log `... ignored (still held)`;
    return `{}` in both cases;
  - otherwise, with `CastInterruptResult cr{}`: `FinishAndFinalize(h, cr)` for each remaining hand; if
    `_session.isDualCasting`, finish the other hand too when it is not finished, and set `_session.isDualCasting =
    false` (as `ApplyCooldownHandRule` does); fill `result.leftAttack` / `result.rightAttack` from
    `cr.finishedLeft` / `cr.finishedRight` (`!= -1.f`) exactly as `ApplyCooldownHandRule` does;
  - log `[State] OnBoundWeaponDismissed: weapon={:#010x} hand={} -> finish + finalize` with `L`, `R` or `both`.
- [X] T008 [P] [US1] Add `void NotifyBoundWeaponDismissed(RE::FormID weapon) const;` to
  `include/Application/SpellSystemController.h` (public, next to `NotifyForeignEquip`) and define it in
  `src/Application/SpellSystemController.cpp` next to `NotifyForeignEquip`:
  `HandleExitAllResult(IntegratedMagic::MagicState::Get().OnBoundWeaponDismissed(weapon));` (research R10).
- [X] T009 [US1] In `src/Adapters/Inbound/EquipEventAdapter.cpp`, unequip branch (`if (!a_event->equipped)`), after
  the existing slot-setup block and before its `return kContinue;` (research R10): when `form->As<RE::TESObjectWEAP>()`,
  `ctrl.ActiveSlot() >= 0`, `!ctrl.IsInSlotSetup()` and `IsAssociatedBoundWeaponOfSlot(formID,
  ctrl.GetActiveSlotContents())`: log exactly `[EquipSink] bound weapon {:#010x} of the active slot unequipped ->
  dismissal check` and queue `task->AddTask([formID]() { Application::SpellSystemController::Get()
  .NotifyBoundWeaponDismissed(formID); });` through `SKSE::GetTaskInterface()` (null-checked, as
  `ScheduleForceExitNoRestore`). Depends on T008.
- [X] T010 [US1] Build the `debug` preset (`cmake --build build/debug` inside the VS 2022+ x64 developer environment)
  with 0 warnings; check the DLL and PDB reached `D:\ModdingSkyrim\MO2\mods\IntegratedMagic\SKSE\Plugins` (copy them
  by hand if ninja did not relink).
- [X] T011 [US1] **(in-game, user)** Run quickstart §0, §1, §1b and §2. Pass: SC-001, SC-003, SC-007, SC-008; the lines
  of contract §3 appear, and `finish + finalize` and `TIMEOUT -> ForceExit` do not, for the kept weapon. If §1b shows
  no `[EquipSink] bound weapon` line, record it in research R10 before going on.

**Checkpoint**: the reported bug is fixed for the default bound weapon setup (Press).

---

## Phase 4: User Story 2 - Hold keeps the weapon while held (Priority: P2)

**Goal**: with spell cooldowns on, a bound weapon in Hold mode without auto-attack stays while the hotkey is held.

**Independent Test**: quickstart §3.

- [X] T012 [US2] Review, no code expected, in `src/Domain/MagicStatePump.cpp`, `src/Domain/MagicStateSlot.cpp`,
  `include/Domain/State.h` and `src/Application/InputController.cpp` (research R7):
  - a Hold hand without auto-attack reaches the T004 exception (mode `Hold`, `wantAutoAttack == false`), and releasing
    the hotkey still ends the slot and restores through `OnSlotReleased`;
  - after the summon, `IsHandPluginCast` is false for the bound weapon hand in Press without auto-attack, Hold without
    auto-attack, and Press with auto-attack once `autoActive` is cleared, so `BuildHandGateFlags` neither holds back
    attacks nor sets `mayCancel` (US1 scenario 8).
  If a path breaks either, record it in research R7 and fix it in this task.
- [X] T013 [US2] **(in-game, user)** Run quickstart §3. Pass: 5 of 5 activations keep the sword until the release
  (SC-002), with the `mode=Hold ... bound weapon -> hand rule skipped` line.

---

## Phase 5: User Story 3 - Nothing else changes (Priority: P3)

**Goal**: Cast and Concentration spells, two-spell, two-handed and dual-cast slots, Automatic, Hold with auto-attack,
and the patch off behave as in 1.7.0, apart from FR-011 / FR-012.

**Independent Test**: quickstart §4, §5 and §6.

- [X] T014 [US3] Review, no code expected, against research R5, R6, R9, R10, in `src/Domain/MagicStatePump.cpp`,
  `src/Domain/MagicStateLifecycle.cpp` and `src/Adapters/Inbound/EquipEventAdapter.cpp`:
  - with the patch off, `OnSpellReleased` returns before `ApplyCooldownHandRule`, and `OnSpellFired`'s cooldown test is
    false (FR-008);
  - in a two-spell slot (bound weapon + Cast), the Cast hand still ends and `AllRelevantHandsFinished` keeps the
    session while the bound weapon hand is unfinished (FR-007); `StartSlotCooldown` still runs first (FR-009);
  - in the skipped dual case of `OnSpellFired`, no `StopHandDispatchIntent` and no `finalize*` flag; in
    `OnBoundWeaponDismissed`'s dual case, both hands finish in the same call (Constitution IV);
  - `IsBoundWeaponHeld` is false for a session with no summoned weapon, so the timeout still ends hung casts (US3
    scenario 4);
  - the restore at the exit (session inactive or hands finished by the time the task runs) and the setup drop of an
    earlier summon (`IsInSlotSetup`, or the hand still holding its spell) do not end anything (FR-012).
  Record any surprise in research and fix it here.
- [X] T015 [US3] **(in-game, user)** Run quickstart §4, §5 and §6, including the dual-cast cases (Constitution IV).
  Pass: SC-004, SC-005; in §5 the bug is absent with the patch off.

---

## Phase 6: Polish & Cross-Cutting Concerns

- [X] T016 [P] Update `.claude/CLAUDE.md` (Constitution II, merge gate 4; research R8):
  - "Spell cooldowns (spec 012)": add a first row to "The hand rule" table: `A bound weapon spell (spec 017)` →
    `none: the weapon stays summoned and the cooldown runs while it does; the slot ends by its mode, the dismissal, or
    a forced exit`; add the two `bound weapon -> hand rule skipped` lines to the `Logs` list;
  - in "Key structs inside MagicState", `activeTimeoutSecs`: the safety timeout restarts instead of ending the session
    while a hand holds the weapon summoned by its session spell (`IsBoundWeaponHeld`, spec 017);
  - a short "Bound weapons (spec 017)" paragraph after "Spell cooldowns": the dismissal exit (`EquipEventAdapter`
    unequip branch → `NotifyBoundWeaponDismissed` → `OnBoundWeaponDismissed`, its guards), the timeout exemption,
    `SummonsWeapon`, and the log lines of contract §3;
  - a "Common tasks" row: "A bound weapon slot ends right after the summon, after 30 s, or stays after the weapon is
    gone" → `src/Domain/MagicStatePump.cpp` (`ApplyCooldownHandRule`, `OnSpellFired`, `PumpAutomatic` timeout,
    `OnBoundWeaponDismissed`), `src/Adapters/Inbound/EquipEventAdapter.cpp`; check the `bound weapon` lines first
    (`specs/017-fix-bound-weapon-cooldown-exit/`).
- [X] T017 Run clang-format (x64 binary, `D:\Program Files\Microsoft Visual Studio\18\Community\VC\Tools\Llvm\x64\bin\clang-format.exe`)
  on every changed source file and keep only the changes in the lines this spec touched; check CRLF is kept.
- [X] T018 Build `release`, then `debug` last, both with 0 warnings (SC-006); the debug DLL is the installed one for
  the in-game runs.
- [X] T019 After T011, T013 and T015 pass, set the "Status" line of
  `specs/017-fix-bound-weapon-cooldown-exit/spec.md` to "Implemented on `fix/bound-weapon-cooldown-exit`; validated in
  game by the user on YYYY-MM-DD (T011, T013, T015)", and mark the tasks `[X]`.

---

## Dependencies & Execution Order

- **T001** done.
- **Foundational**: T002 and T003 in parallel; both before US1.
- **US1**: T004 → T005 → T006 → T007 (same file, in order; T006 and T007 need T002 and T003); T008 [P] after T003;
  T009 after T008; T010 after T004–T009; T011 after T010.
- **US2**: T012 after T005; T013 after T010.
- **US3**: T014 after T009; T015 after T010.
- **Polish**: T016 [P] any time after T009; T017 after T009; T018 after T017; T019 last.
- The in-game runs (T011, T013, T015) can be done in one session on the same debug build.

## Parallel Opportunities

- T002 (`SpellTypeDetector`) and T003 (`State.h`) touch different files.
- T008 (`SpellSystemController`) runs in parallel with T004–T007 (`MagicStatePump.cpp`).
- T016 (`.claude/CLAUDE.md`) runs in parallel with the reviews T012 and T014.

## Implementation Strategy

1. **MVP**: T002–T011. This fixes the reported bug for the default setup (Press), with no 30 s cut and an exit when
   the weapon's duration ends.
2. **Then**: T012–T013 (Hold) and T014–T015 (regressions), validated in the same in-game session.
3. **Finish**: T016–T019.
