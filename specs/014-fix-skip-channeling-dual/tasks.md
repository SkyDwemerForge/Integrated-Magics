---

description: "Task list for spec 014: Skip Channeling in dual cast"
---

# Tasks: Fix Skip Channeling not applying to dual cast

**Input**: design documents in `specs/014-fix-skip-channeling-dual/`: [plan.md](plan.md), [spec.md](spec.md),
[research.md](research.md), [data-model.md](data-model.md),
[contracts/skip-channeling-dual.md](contracts/skip-channeling-dual.md), [quickstart.md](quickstart.md).

**Tests**: there is no automated harness (Constitution VI), and the spec asks for none. Validation is by build
checks, plus in-game runs by the user, marked **(in-game, user)** and run through the quickstart.

**Organization**:

- **Foundational** (Phase 2): two read-only caster helpers that the decision and the log both use.
- **US1** (dual cast fires instantly, P1, MVP): the one-caster case in `PumpAutomatic`, the `not applied dual` log, the
  two gates and their fallbacks, and the dual-cast validation.
- **US2** (dual-cast bound weapons, P2): delivered by the US1 code, because `Bound` already qualifies. Validation
  only.
- **US3** (nothing else changes, P2): a review of the patch-OFF path, plus the unchanged cases.
- **Polish**: `.claude/CLAUDE.md`, the final builds and the spec status.

## Format: `[ID] [P?] [Story] Description`

- **[P]**: can run in parallel (different files, no dependency on an unfinished task)
- **[Story]**: the user story a task belongs to (US1 to US3, see spec.md)

## Conventions for every code task

- **Style**:
  - identifiers, comments and log messages are in English;
  - `.clang-format` applies (Google-based, 4-space indent, 120 columns, indented namespaces);
  - `src/Domain/MagicStatePump.cpp` and `.claude/CLAUDE.md` use **LF** line endings (checked at T004); keep them.
- **Debug logs**: `MAGIC_DEBUG_LOG` with the `[FLOW] SkipChanneling:` prefix and the exact texts of
  [contract §4](contracts/skip-channeling-dual.md#4-diagnostic-lines-magic_debug_log). A value used only by a debug log
  is computed inside `#ifdef MAGIC_DEBUG_LOGGING` or marked `[[maybe_unused]]`, so the `release` preset builds with 0
  warnings (spec 010).
- **Layers** (Constitution I): `Domain/` only **reads** caster state and flags. The only game writes stay
  `MagicAction::ForceChargeComplete` (through `forceChargeLeft/Right`) and `MagicAction::DrainMagicka` (through
  `magickaToDrain`, after the fire).
- **No new state** (data-model): no new field in `HandMode`, `SessionState` or the result structs. Use
  `chargeSkipped` / `skipMagickaOwed` and their existing reset points.
- **Untouched**:
  - the DOWN, restart and release flows (`syncForRestart`, `OnCasterInterrupt` dual sync, `pendingRestartNextFrame`);
  - `OnCasterInterrupt`, `ApplyCooldownHandRule`, and `OnSpellFired` except the one condition in T002 (R3);
  - `src/Application/SpellSystemController.cpp`, `src/Adapters/Outbound/*`, `include/Shared/PumpResults.h`;
  - config, strings, persistence and hooks.
- **Patch OFF = today**: every new branch runs only when `Config::MagicConfigAdapter::Get().SkipChanneling()` is true
  (FR-007).

---

## Phase 1: Setup

No setup: no new file, dependency, config option or address.

---

## Phase 2: Foundational (blocking prerequisites)

**Purpose**: the read-only caster checks that US1's decision (T002) and its log (T003) share.

- [X] T001 Add two file-local helpers to the anonymous namespace at the top of `src/Domain/MagicStatePump.cpp`, next
  to `SkippedChargeCost`:
  - `bool IsDualCastingCaster(const RE::ActorMagicCaster* c)`: true when `c` is not null and
    `c->flags.any(RE::ActorMagicCaster::Flags::kDualCasting)` (`REX::EnumSet::any`,
    `extern/CommonLibVR-ng/include/REX/REX/EnumSet.h`).
  - `bool IsCasterIdle(const RE::MagicCaster* c)`: true when `c` is not null and
    `c->state.get() == RE::MagicCaster::State::kNone`.

  Add a one-line comment citing research R2: the game charges a dual cast with the perk through one caster.

**Checkpoint**: the file compiles. Nothing calls the helpers yet.

---

## Phase 3: User Story 1 - Dual cast fires instantly with Skip Channeling (Priority: P1) 🎯 MVP

**Goal**: with the patch ON and the dual-cast perk, a dual-cast slot of a `Cast` spell (Automatic, or Press with
auto-attack) fires without the charge. The magicka is the same as with the patch OFF, and the result is one dual cast.

**Independent Test**: [quickstart.md §3](quickstart.md). Slot 1 (Fireball both hands, Automatic) fires at most
0.3 s after `StartRequested → Casting`, with one `applied dual hand=<H> (one caster)` line and one `OnSpellFired ... isDual=true`.

### Implementation for User Story 1

- [X] T002 [US1] In `MagicState::PumpAutomatic` in `src/Domain/MagicStatePump.cpp`, rewrite the dual-cast Skip
  Channeling block that follows `mergePumpPhase(Right, rightPhase)` (today
  `if (_session.isDualCasting && leftPhase.chargeSkipEligible && rightPhase.chargeSkipEligible) { ... }`):
  - **Outer guard**: `_session.isDualCasting && !_left.chargeSkipped && !_right.chargeSkipped`. Either hand's
    `chargeSkipped` means this attempt already used its skip (FR-006, R5).
  - **Both eligible**: keep the existing body unchanged (both `chargeSkipped`, both `forceCharge*`, half of
    `cost × GetDualCastCostMultiplier` per hand, the `applied dual L+R` line).
  - **Exactly one eligible** (hand `H`, partner `P`), new branch. Read both casters with
    `GetMagicCaster(player, kLeftHand/kRightHand)` and the slot spell with `Slots::GetSlotSpell(_session.activeSlot,
    H)`. When `IsCasterIdle(casterP) && IsDualCastingCaster(casterH)`:
    - set `ModeFor(H).chargeSkipped = true` (the partner's `chargeSkipped` stays false, R5);
    - set `ModeFor(H).skipMagickaOwed = SkippedChargeCost(casterH, spell->GetChargeTime(),
      GetSpellMagickaCost(player, spell) * GetDualCastCostMultiplier(player, spell))`. This is the **whole** dual
      cost, not half (R3). The partner's `skipMagickaOwed` stays 0;
    - set only `result.forceChargeLeft` or only `result.forceChargeRight`, for `H`;
    - log, exactly as contract §4: `[FLOW] SkipChanneling: applied dual hand=<L|R> (one caster) spell=<0xFORMID>
      '<name>' chargeTime=<s> castingTimer=<s> cost=<n> mult=<x> casterCost=<n> flags=<0xHEX> partnerState=<n>
      owed=<n> magicka=<n>`. `flags` is `casterH->flags.underlying()` and `partnerState` is
      `std::to_underlying(casterP->state.get())`.
  - **Otherwise** (one eligible, but the partner is not idle or `H` has no dual flag): force nothing this frame. The
    log comes from T003 when the charge completes.

  - **Payment at the fire** (R3, contract §2 "Who pays"): in `MagicState::OnSpellFired` in the same file, change the
    guard of the owed block from `if (hm.chargeSkipped)` to
    `if (hm.chargeSkipped || (_session.isDualCasting && ModeFor(IsLeft(hand) ? Hand::Right : Hand::Left).chargeSkipped))`.
    The body already adds both hands' `skipMagickaOwed` in dual cast; leave it as is. Update its comment: the fire
    event's hand comes from the animation tag and need not be the forced hand. Nothing else in `OnSpellFired` changes.

  Keep the comment that cites Constitution IV, and add R2/R3 to it. Every read is null-checked, as in the existing
  block.
- [X] T003 [US1] In `MagicState::PumpCastPhase` in `src/Domain/MagicStatePump.cpp`, in the `if (chargeComplete)`
  block (`PumpCastPhase: hand=... charge complete (skipCh=...)`), add the `not applied dual` line:
  - **When**: `_session.isDualCasting && skipCh && spell && spell->GetChargeTime() > 0.f &&
    IsSkipChannelingType(DetectSpellType(spell)) && !hm.chargeSkipped && !ModeFor(other).chargeSkipped`.
  - **Reason** (the first that holds, contract §4):
    - `partner busy`: `!IsCasterIdle(partner caster)`;
    - `no dual flag`: `!IsDualCastingCaster(this hand's caster)`;
    - `never eligible`: otherwise.
  - **Text**: `[FLOW] SkipChanneling: not applied dual hand=<L|R> spell=<0xFORMID> reason=<partner busy|no dual
    flag|never eligible> partnerState=<n> flags=<0xHEX>`. `partnerState` and `flags` are always written, read now.
  - Wrap the whole computation in `#ifdef MAGIC_DEBUG_LOGGING` so `release` has no unused values.
  - The charge completes once per attempt, so no "already logged" state is needed (R7).
- [X] T004 [US1] Build `release`, then `debug` last (`cmake --preset release`, `cmake --build build/release`, and the
  same for `debug`). Both must have 0 warnings. Fix any C4189 / C4100 from T002 or T003.
- [ ] T005 [US1] **(in-game, user)** Gate G1, [quickstart.md §1](quickstart.md): the log shows `applied dual
  hand=<H> (one caster) ... flags=0x..` with bit `0x1` set and `partnerState=0`, then `fired ... owed=<o>` with
  `o > 0`. Run it sheathed, drawn, and with slot 3 (Bound Sword). The plugin always presses the left hand first, so
  the hand order cannot be reversed. Record `H`, the `SpellFire_Event` hand (`MLh_` / `MRh_`), `flags` and the runtime
  in this file's notes.
- [ ] T006 [US1] **Only if T005 shows no `0x1` flag** (`not applied dual ... reason=no dual flag`): in the T002
  one-caster branch in `src/Domain/MagicStatePump.cpp`, replace `IsDualCastingCaster(casterH)` with
  `ModeFor(H).castingElapsedSecs >= 2.f * RE::GetSecondsSinceLastFrame()`. The partner must still be idle in the
  decision frame; it is checked once, not across the 2 frames (R2 fallback). In T003, replace the `no dual flag`
  reason with `waiting frames`. Keep `flags=` in both lines, for the record. Rebuild as in T004 and re-run T005.
- [ ] T007 [US1] **(in-game, user)** Gate G2, [quickstart.md §2](quickstart.md), steps 1–4 (Fireball): the magicka
  per dual cast with the patch ON is within 1 point of the patch OFF (SC-004). Record `cost`, `mult`, `casterCost`,
  `owed` and both deltas in this file's notes.
- [ ] T008 [US1] **Only if T007 fails**: in the T002 one-caster branch in `src/Domain/MagicStatePump.cpp`, apply the
  R3 fallback:
  - when `casterCost` (`casterH->currentSpellCost`) matched the OFF delta, compute `owed` from it instead of
    `cost × mult`;
  - when the OFF run showed the dual cost drained at release, set `owed` to 0.

  Rebuild as in T004 and re-run T007.
- [ ] T009 [US1] **(in-game, user)** [quickstart.md §3](quickstart.md): slot 1 10 times and slot 2 10 times,
  sheathed and drawn. Each fires at most 0.3 s after `StartRequested → Casting`, with no held charging pose and
  one dual-cast projectile. No `TIMEOUT` and no `cast did not start` (SC-001, SC-002, SC-003).
- [ ] T010 [US1] **(in-game, user)** Constitution IV regression, [quickstart.md §5](quickstart.md):
  - both hands go DOWN together;
  - a restart releases and presses both hands;
  - one dual cast fires, with `FinishHand` for both hands in the same timestamp.
- [ ] T011 [US1] **(in-game, user)** [quickstart.md §6](quickstart.md): an interruption after the skip logs
  `interrupted after skip ... -> finish (no retry)`, both hands finish, gear is restored, and there is no
  `DrainMagicka` (FR-005).
- [ ] T012 [US1] **(in-game, user)** [quickstart.md §7](quickstart.md), with spell cooldowns ON (slot 2, Press): the
  log shows `charge skipped -> hand rule after the fire`, then `DrainMagicka`, then the `(dual) (after fire)` hand
  rule. Fireball gets one cooldown start.

**Checkpoint**: a dual-cast Fireball fires instantly with the right cost. US1 is done and shippable.

---

## Phase 4: User Story 2 - Dual-cast bound weapons skip their charge too (Priority: P2)

**Goal**: a dual-cast Bound Sword skips the charge, summons once, and does not loop.

**Independent Test**: [quickstart.md §4](quickstart.md) with slot 3 (Bound Sword in both hands, Automatic).

### Implementation for User Story 2

No code. T002 covers `Bound` through `IsSkipChannelingType`.

- [ ] T013 [US2] **(in-game, user)** [quickstart.md §4](quickstart.md): slot 3 shows no held charging pose, the
  weapon-appearing visual, one summon, and no `spurious → UP` loop. The log shows `applied dual hand=<H> (one
  caster)` with the same `H`, `0x1` flag and `partnerState=0` as T005, or `applied dual L+R`.
- [ ] T014 [US2] **(in-game, user)** [quickstart.md §2](quickstart.md), step 5: Bound Sword dual-cast magicka with the
  patch ON is within 1 point of the patch OFF (SC-004).

**Checkpoint**: dual-cast bound weapons behave like single-hand bound weapons under the patch.

---

## Phase 5: User Story 3 - Nothing else changes (Priority: P2)

**Goal**: single-hand slots, two-spell slots, Concentration, Hold, slots without the perk, and the patch OFF behave
as today.

**Independent Test**: [quickstart.md §8](quickstart.md), the table of unchanged cases.

### Implementation for User Story 3

- [X] T015 [US3] Review the T002 and T003 changes in `src/Domain/MagicStatePump.cpp` (`git diff`) and confirm:
  - every new branch is reached only with `SkipChanneling()` true and `_session.isDualCasting` true;
  - the `OnSpellFired` guard changes nothing outside the one-caster dual skip. `chargeSkipped` is set only by the
    patch, and for single-hand casts and the two-caster pairing the event's hand already has it;
  - the single-hand path (`else if (eligible)` in `PumpCastPhase`) and the two-caster pairing body are unchanged;
  - no restart, sync or release line changed.

  Fix anything that breaks these rules.
- [ ] T016 [US3] **(in-game, user)** [quickstart.md §8](quickstart.md): patch OFF baseline (slots 1–3), single hand
  (slot 4), two spells (slot 5), Concentration (slot 6), Hold (slot 7), and no perk. Each matches its expected row
  (FR-007, FR-008, SC-005).

**Checkpoint**: no regression outside dual cast with the patch ON.

---

## Phase 6: Polish & Cross-Cutting Concerns

- [X] T017 [P] Update `.claude/CLAUDE.md`, section "Automatic mode — cast phase loop", `SkipChanneling` bullet (FR-011,
  R9):
  - **Magicka** item: replace "Dual cast uses half of `cost × GetDualCastCostMultiplier` per hand." with: two casters
    charging, each hand owes half of `cost × GetDualCastCostMultiplier`; one caster charging the dual cast (the
    perk's normal case), that hand owes the skipped part of the whole `cost × GetDualCastCostMultiplier`, and the
    partner owes nothing. `OnSpellFired` pays both hands' owed amounts at the first fire event when either dual hand
    has `chargeSkipped`, whichever hand the event names.
  - **Dual cast** item: replace "`PumpAutomatic` forces both hands in the same frame, or neither." with the contract
    §1 table in prose:
    - both eligible: force both;
    - one eligible, partner caster idle, and its caster `kDualCasting`: force that hand only;
    - otherwise: nothing.

    Add that either hand's `chargeSkipped` ends the attempt's skip, the two log lines (`applied dual ... (one
    caster)`, `not applied dual ... reason=`), and `See specs/014-fix-skip-channeling-dual/`.
  - If T006 or T008 applied a fallback, describe the condition and the cost actually used.
- [ ] T018 Final builds: `debug`, then **`release` last** to play or publish, both with 0 warnings (Constitution
  merge gate 1, CLAUDE.md debug logging section).
- [ ] T019 Set `**Status**` in `specs/014-fix-skip-channeling-dual/spec.md` to the outcome: implemented, which gates
  passed, which fallbacks were applied, and the in-game tasks still pending. Add the gate results (T005, T007) to the
  notes of `specs/014-fix-skip-channeling-dual/research.md` R2 and R3.

---

## Dependencies & Execution Order

### Phase dependencies

- **Phase 2 (T001)** blocks T002 and T003.
- **US1 (Phase 3)**:
  - T002 → T003, in the same file, in order;
  - T004 runs after T003;
  - T005 → T006 (conditional) → T007 → T008 (conditional) → T009 to T012.
- **US2 (Phase 4)** needs T004 (the code built). In game it runs after T007, so the cost is settled.
- **US3 (Phase 5)**: T015 needs T003, and T016 needs T004.
- **Polish**: T017 can be written any time after T002, and is finalized after T006 and T008. T018 and T019 come last.

### User story dependencies

- **US1**: none beyond Phase 2. This is the MVP.
- **US2**: depends on US1's code (no code of its own).
- **US3**: depends on US1's code (it checks that code for regressions).

### Parallel opportunities

- T017 (`.claude/CLAUDE.md`) is a different file and can run in parallel with T002–T004.
- The in-game sessions T009–T016 can run in one game session in any order once T005 and T007 have passed. They share
  one setup ([quickstart.md §0](quickstart.md)).
- T002 and T003 touch the same file and do not run in parallel.

## Parallel Example: User Story 1

```text
# After T001:
Task: "T002 [US1] one-caster branch in PumpAutomatic, src/Domain/MagicStatePump.cpp"
Task: "T017 [P] CLAUDE.md SkipChanneling Dual cast + Magicka items"   # different file

# After T004 (one game session, after gates T005 and T007):
Task: "T009 quickstart §3"  Task: "T010 quickstart §5"  Task: "T011 quickstart §6"  Task: "T012 quickstart §7"
```

## Implementation Strategy

### MVP first (User Story 1 only)

1. T001, then T002–T004 (code and builds).
2. Gates T005 and T007, with the fallbacks T006 and T008 only when a gate fails.
3. T009–T012. Stop here: a dual-cast Fireball now fires instantly at the right cost.

### Incremental delivery

1. Add US2 validation (T013, T014). No code.
2. Add US3 review and validation (T015, T016).
3. Polish (T017–T019). Build `release` last.

## Notes

- **The two gates decide the final code**. T006 and T008 change only the condition or the cost inside the T002
  branch. The structure, the logs and the docs stay the same.
- **Commit after T004**, after any fallback, and after T017, with Conventional Commits, for example
  `fix(Spell): :bug: skip channeling em dual cast com um só caster`.
- **Out of scope** (research R8): the partner hand's retry bound for dual casts whose charge takes longer than 1 s
  with the patch OFF.

---

## Phase 7: Convergence

- [ ] T020 With [quickstart.md §6](quickstart.md) (T011), check in the log whether the interruption reaches the partner hand `P` (`OnCasterInterrupt: hand=<P> phase=1`, then `pre-cast spurious → UP`) before the forced hand's `interrupted after skip`. If it does, in `MagicState::OnCasterInterrupt` in `src/Domain/MagicStatePump.cpp` widen the after-skip branch to `hm.chargeSkipped || (_session.isDualCasting && ModeFor(other).chargeSkipped)`, so the partner's interruption also finishes both hands with no retry; rebuild as in T004 and re-run T011 per FR-005 (partial)
