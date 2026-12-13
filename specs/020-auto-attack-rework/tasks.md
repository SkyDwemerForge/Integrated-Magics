---

description: "Task list for spec 020: auto attack rework, with direct delivery and start confirmed by the game"
---

# Tasks: Auto attack rework, with direct delivery and start confirmed by the game

**Input**: design documents in `specs/020-auto-attack-rework/`: [plan.md](plan.md), [spec.md](spec.md),
[research.md](research.md), [data-model.md](data-model.md), [contracts/attack-pipeline.md](contracts/attack-pipeline.md),
[contracts/debug-trace.md](contracts/debug-trace.md), [quickstart.md](quickstart.md).

**Tests**: there is no automated harness (Constitution VI), and the spec asks for none. Validation is by build checks,
plus in-game runs by the user, marked **(in-game, user)** and run through the quickstart.

**Organization** (research R14: one branch, three stages, each validated in game before the next, and **one pull
request at the end**: no stage is merged alone, so the dual-cast regression of US3 (T049, Constitution IV) and the
`.claude/CLAUDE.md` update (T052, Constitution II) both land in the same change as every `SyntheticInput` and state
change):

- **Foundational** (Phase 2): the observation types every stage uses.
- **US1** (observe, P1, MVP): observers, command ids, the trace, then scenario 0. **No behavior change** (FR-007).
- **US2** (deliver, P2): checks, reusable events, outcomes to the domain, owed releases, FR-016a.
- **US3** (start by signal, P3): the start waits, the signals and the two safety limits replace the timed retries.
  **Blocked by the scenario 0 gate (T019).**
- **Polish**: `.claude/CLAUDE.md`, version, format, final builds, coexistence and cost runs.

## Format: `[ID] [P?] [Story] Description`

- **[P]**: can run in parallel (different files, no dependency on an unfinished task)
- **[Story]**: the user story a task belongs to (US1, US2, US3, see spec.md)

## Conventions for every code task

- **Style**: identifiers, comments and log messages in English; `.clang-format` (Google-based, 4-space indent, 120
  columns, indented namespaces); **CRLF line endings** in every source file and in `.claude/CLAUDE.md` (new files too).
- **Logs**: the exact `[Trace]` formats of [contracts/debug-trace.md](contracts/debug-trace.md), through
  `MAGIC_DEBUG_LOG`. A value used only by a debug log is computed inside `#ifdef MAGIC_DEBUG_LOGGING` or marked
  `[[maybe_unused]]`, so `release` builds with 0 warnings (spec 010). Always-on lines (`spdlog::info`) only for hook
  installation.
- **Static objects** (spec 010, R7): no `RE::BSFixedString`, `REL::Relocation` or `GetSingleton()` in a namespace-scope
  or static-member initializer; use function-local statics.
- **Threads** (G6, research R13): observer thunks only push into the `ObservationQueue`; `MagicState` is called only from
  `SpellSystemController::OnFrame`, `SpellSystemController::OnDeliveryOutcomes` and the existing hook callbacks.
- **Guarantees**: every hook calls the previous function with the same arguments and returns its result (G4); other
  actors pay one comparison (G5).
- **Builds**: `cmake --build --preset release` then `cmake --build --preset debug` (debug last, so its DLL is the one
  installed in the MO2 mod folder).

---

## Phase 1: Setup

- [X] T001 Create the branch `feat/auto-attack-rework` from `main` (`49bea6e`).
- [X] T002 Build both presets on the untouched branch and record the warning count of each (expected 0), as the
  baseline for FR-023 / SC-011.

---

## Phase 2: Foundational (blocking)

**Purpose**: the observation types and the frame clock that the observers (US1), the delivery (US1, US2) and the
signal tracker (US1, US3) share.

- [X] T003 Create `include/Adapters/Inbound/Observation.h` and `src/Adapters/Inbound/Observation.cpp`, namespace
  `IntegratedMagic::Observe`, after the bow mod's `include/input/Observation.h` / `src/input/Observation.cpp`
  (`D:\repositorios\Integrated-bow-like-Zelda-BOTW`, commit `6adf4aa`), with the fields of
  [data-model.md §3](data-model.md#3-actionresult-and-observation-adaptersinboundobservationh):
  - `FrameClock`: `BeginFrame()` (atomic frame counter + the calling thread id), `Frame()`, `IsPollThread()`.
  - `FixedText` (64 chars, `Assign`, `View`, never allocates).
  - `ActionKind { None, Refused, Accepted }`, `ActionLink { InScope, LinkedLate, Unlinked }`, `ActionResult`
    (`kind`, `const RE::BGSAction* action`, `animEvent`, `result`, `link`).
  - `ObservationKind { Action, GraphNotify, Clip, Annotation }`, `ObservationSource { Mod, Real, Other }`, `ClipPhase`,
    `Observation` (common `frame`, `threadId`, `threadIsPoll`; `commandId`; `source`; `action`; `accepted`;
    `clipPhase`; `duplicate`; `text`).
  - `ObservationQueue`: singleton, capacity **256**, mutex, `Push` drops the oldest and counts it when full,
    `Drain(std::vector<Observation>&)` returns the dropped count; static `SetAcceptingPlayerObservations` /
    `IsAcceptingPlayerObservations` (atomic; always true in the debug build, research R13).
  - `DeliveryScope` (RAII, `thread_local` pointer to the active scope, up to 4 `ActionResult`s; a scope opened inside
    another is invalid and leaves the outer one, contract G3); static `CurrentCommandId`, `IsActive`, `RecordAction`.
  - `ActionName(const RE::BGSAction*)`: compares with `BGSDefaultObjectManager` entries `kActionRightAttack`,
    `kActionRightRelease`, `kActionLeftAttack`, `kActionLeftRelease`, `kActionRightPowerAttack`,
    `kActionLeftPowerAttack`, `kActionDualAttack` → `RightAttack` … `DualAttack`, else empty (undef `GetObject` after
    `Windows.h`, as the bow mod does).
  - `TraceObservation(const Observation&)`: the `action`, `notify`, `clip`, `anno` lines of
    [debug-trace.md](contracts/debug-trace.md); compiled out in release.
- [X] T004 In `src/Adapters/Inbound/PollInputDevicesHook.cpp`, call `Observe::FrameClock::BeginFrame()` first in
  `Impl::thunk`, before `InputController::ProcessAndFilter`.

**Checkpoint**: both presets build; nothing calls the new types yet except the frame clock.

---

## Phase 3: User Story 1 - Observe what the game does with every plugin attack input (Priority: P1) 🎯 MVP

**Goal**: every plugin attack command has an id, its game action and what followed in the trace; the plugin behaves
exactly as on `main`.

**Independent Test**: [quickstart §0](quickstart.md#0-scenario-0-observation-only-us1).

- [X] T005 [P] [US1] Create `include/Adapters/Inbound/EngineObservers.h` and `src/Adapters/Inbound/EngineObservers.cpp`
  (namespace `IntegratedMagic::Inbound::EngineObservers`), after the bow mod's `src/input/EngineObservers.cpp`
  (research R5, R7, R8):
  - `ActionPerformDetour` on `RELOCATION_ID(40551, 41557)` with `Hook::stl::write_detour` (`extern/Detours/HookUtil.hpp`):
    non-player → call the original and return (G5); player → call the original, build an `ActionResult`
    (`InScope` inside a `DeliveryScope`, else `Unlinked`), `DeliveryScope::RecordAction` when in scope, push an
    `Action` observation (`Mod` in scope, `Real` inside a `RealInputDispatchScope`, else `Other`) when in scope or
    accepting. **No suppression, ever** (G4, clarification Q1). Track `thread_local` player action depth.
  - `NotifyAnimationGraphHook`: `VTABLE_PlayerCharacter[3]`, vfunc `0x01`; source `Mod` in scope, `Real` while a player
    action runs, else `Other` (traced `external`).
  - `ClipActivateHook` / `ClipDeactivateHook`: `VTABLE_hkbClipGenerator[0]`, vfuncs `0x04` / `0x07`, actor from the
    context (`BShkbAnimationGraph` at `character - 0xC0`, `holder`); no `Update` hook.
  - `RecordAnnotation(std::string_view tag)` with the per-frame duplicate check (16 recent entries).
  - `RealInputDispatchScope` (RAII, `thread_local` flag).
  - `Install()`: the four hooks, then `spdlog::info("[Hooks] EngineObservers installed action={} graph={} clip={}")`
    with whether each slot held a function.
- [X] T006 [US1] In `src/Hooks.cpp`, call `Inbound::EngineObservers::Install()` from `Install_Hooks()` after
  `MagicCasterStartCastHook::Install()`, with the breadcrumb `MAGIC_DEBUG_LOG("[Hooks] installing EngineObservers")`.
  `kCallHookCount` stays 4 (detour and vtable writes use 0 B, plan Constitution Check).
- [X] T007 [P] [US1] In `src/Adapters/Inbound/AnimEventAdapter.cpp`, call `EngineObservers::RecordAnnotation(tag)` in
  `AnimListener::HandleAnimEvent` for the player, before `NotifyAnimEvent`.
- [X] T008 [US1] Create `include/Adapters/Outbound/AttackDelivery.h` and `src/Adapters/Outbound/AttackDelivery.cpp`
  (namespace `IntegratedMagic::AttackDelivery`) with **today's behavior** ([data-model §1](data-model.md#1-attackcommand-adaptersoutboundattackdeliveryh)):
  - `enum class AttackPhase { Press, Hold, Release }`, `enum class AttackOrigin { Start, Retry, Hold, Restart, Stop,
    Exit, Takeover }`, `struct AttackCommand` (id "session counter, never 0 (0 = no command)", hand, phase, origin,
    heldSecs, enqueuedFrame, frame, delivery, action).
  - `MakeCommand(Hand, float value, float heldSecs, AttackOrigin)` → `AttackCommand` with a new id (phase from value
    and held time: value 0 → `Release`, value 1 and held 0 → `Press`, else `Hold`). The queue stays in
    `SyntheticInput` (T009), so attack and shout inputs keep their relative order.
  - `BeginDelivery()` (once per poll, before the queue is walked) and `Deliver(AttackCommand&)` (one command):
    **only the two checks of today** (`attackBlockHandler` present and `IsInputEventHandlingEnabled`, then
    `CanProcess`), a **new** `ButtonEvent::Create` per command as today, and `ProcessButton` inside a
    `DeliveryScope(cmd.id)`; take the expected action (`ExpectedAction`: Press → `RightAttack`/`LeftAttack`, Release →
    `RightRelease`/`LeftRelease`, Hold → none) from the scope; keep the last 32 press/release records for late links.
  - `OnObservations(std::span<const Observation>)`: late link (`LinkedLate`, an unlinked player action of the expected
    kind within the delivery frame + 1), then `action none` for records older than the previous frame.
  - `HasCommandsWaitingForAction()`: true while a press or release record still waits for its action.
  - Trace: the `deliver` line, `action none`, `linked ... late`. Held repeats: a run of a hand starts with its first
    Hold after a Press and ends at the Hold before a Release of the same hand, or at the first poll with no Hold for
    that hand; only the first (`phase=Hold first`) and the last (`phase=Hold last n=<frames>`) are traced.
- [X] T009 [US1] In `include/Adapters/Outbound/SyntheticInput.h` / `src/Adapters/Outbound/SyntheticInput.cpp`: give
  `DispatchAttack` a fourth parameter `AttackDelivery::AttackOrigin origin`; the attack entries of the existing ordered
  `DirectAction` list now carry the `AttackCommand` built by `AttackDelivery::MakeCommand`; remove `FireAttackDirect`.
  `FlushSyntheticInput` calls `AttackDelivery::BeginDelivery()`, then walks the list **in enqueue order** as today:
  an attack entry → `AttackDelivery::Deliver(cmd)`, a shout entry → `FireShoutDirect` (unchanged); then `DrainStream`.
  The relative order of attack and shout inputs, and of plugin input versus real events, is unchanged (FR-007,
  research R1).
- [X] T010 [US1] Pass the origin at every `DispatchAttack` call site in `src/Application/SpellSystemController.cpp`
  (data-model §1 mapping): `PumpAutoAttack` repeats `Hold`; `DispatchAttackPress` press `Start` and its takeover
  releases `Takeover`; `releaseLeft/RightAttack`, `NotifyAttackEnabled` and `OnCastInterrupted` releases `Restart`;
  `stopLeft/RightAttack` and `OnSpellFired` stops `Stop`; `HandleExitAllResult`, `HandleForceExitResult`,
  `DispatchSlotEvents` (`action.leftAttack/rightAttack`) and `OnCastInterrupted` `finished*` releases `Exit`.
- [X] T011 [US1] In `PollInputDevicesHook.cpp`, wrap the call to the game's dispatch (`reinterpret_cast<Fn*>(func)(...)`)
  in an `EngineObservers::RealInputDispatchScope`.
- [X] T012 [US1] Create `include/Application/CastSignalTracker.h` and `src/Application/CastSignalTracker.cpp`
  (`Application::CastSignalTracker`, singleton built on first use) with `OnFrame()`: drain the `ObservationQueue` into a
  member vector (reserved once, 256), trace `queue dropped=<n>` when non-zero, call
  `AttackDelivery::OnObservations`, `TraceObservation` each entry, and poll both hand casters (`kLeftHand`,
  `kRightHand`) for the `caster hand=<L|R> <state> -> <state> spell=<id>` line on a change. No signals yet (US3).
- [X] T013 [US1] Call `CastSignalTracker::Get().OnFrame()` first in `SpellSystemController::OnFrame`
  (`src/Application/SpellSystemController.cpp`), before `UpdateSpellCooldowns`; set
  `ObservationQueue::SetAcceptingPlayerObservations(state.IsActive() && (IsHandPluginCast(Left) ||
  IsHandPluginCast(Right)) || AttackDelivery::HasCommandsWaitingForAction())` there in release builds.
- [X] T014 [US1] Build both presets: 0 warnings (compare with T002).
- [X] T015 [US1] **(in-game, user)** [quickstart §0.1, §0.2, §0.5, §0.8](quickstart.md#0-scenario-0-observation-only-us1):
  every command traced with an outcome; real casts marked `real`; no `[Trace]` in release.
- [X] T016 [US1] **(in-game, user)** Quickstart §0.3, §0.4, §0.6: dual cast, the spec 007 blocked case, post-cast
  interruptions.
- [X] T017 [US1] **(in-game, user)** Quickstart §0.7: three existing cases of each of specs 005, 007, 012, 014, 015,
  017, 019 behave as on `main` (SC-003).
- [X] T018 [US1] Fix in `EngineObservers.cpp` / `AttackDelivery.cpp` anything T015 to T017 showed wrong in the
  observation (for example an action never seen: try the alternatives of research R5), and repeat the failing case.
  Result: the observation was right (every press, release and action was seen); the failures were domain behavior,
  fixed in T018a to T018c.
- [X] T018a [US1] FR-024 (found in T015): remove the spell cooldown hand rule. `MagicState::ApplyCooldownHandRule` and
  the cooldown branch of `OnSpellFired`'s `pressActive` path are gone; `OnSpellReleased` / `OnCooldownStreamEnded`
  only start cooldowns and return nothing (`src/Domain/MagicStatePump.cpp`, `include/Domain/State.h`,
  `src/Application/SpellSystemController.cpp`); `.claude/CLAUDE.md` updated. Repeat quickstart §5.5.
- [X] T018b [US2] Lost release (found in the 2026-12-12 run, same-spell slot without the dual-cast perk, Skip
  Channeling on): the game's `MagicForceEquip`, about 0.1 s after a two-hand spell equip, interrupts the first hand's
  release (caster `Unk04 -> None`) before the spell fires, and the hand was finished as "cast ended". Now
  `OnCasterInterrupt` marks the hand (`releaseInterrupted`) in `WaitingChargeRelease`, `PumpCastPhase` retries the
  attempt once (`releaseRetried`) when the caster is idle without a fire (not in dual cast), and `OnSpellFired` ignores
  the lost release's late fire event (`staleFireExpected`, caster below `kUnk04`) (`include/Domain/State.h`,
  `src/Domain/MagicStatePump.cpp`, `src/Domain/MagicStateSlot.cpp`). Repeat the same-spell no-perk rows of §0.1.
- [X] T018c [US2] Paired hands (found in the second 2026-12-12 run, Bound Sword in both hands without the perk, Skip
  Channeling on): the retried left release came about 0.07 s after the right summon, whose `MagicWeap_ForceEquip`
  killed or overran it (left not cast, or its sword not shown). `SessionState::pairedHands` marks a same-spell
  two-hand slot without the perk; `PumpAutomatic` forces both charges in the same frame or neither, as for two
  charging dual-cast casters, so both release together, as they do with Skip Channeling off. The T018b fire-event
  guard now reads the hand's phase, not the caster state (a real fire event also arrives with the caster in `kNone`,
  so the retry's own fire was ignored and its magicka never charged).
- [X] T019 [US1] **Gate**: write the answers to Q0.1 to Q0.7 into `specs/020-auto-attack-rework/research.md` (R5, R9,
  R10, with the log excerpts), and revise R9 (what confirms a start, the fate of `kSpuriousInterruptWindowSecs`) and
  R10 (the signal list) from them; update [data-model §5](data-model.md#5-handmode-changes-domainstateh) if they
  change. US3 does not start before this task.

**Checkpoint**: US1 complete and validated (observation and trace, no behavior change). Commit on the branch; not
merged alone (one pull request at the end).

---

## Phase 4: User Story 2 - The plugin knows the outcome of every attack input it sends (Priority: P2)

**Goal**: one delivery path with the game's checks, one event per hand, owed releases, outcomes in the domain, and
FR-016a.

**Independent Test**: [quickstart §1 and §2](quickstart.md#1-delivery-us2).

- [X] T020 [P] [US2] Create `include/Shared/CastSignals.h` (no game types, data-model §4): `enum class
  DeliveryClass { Delivered, NotDeliveredPermanent, NotDeliveredPaused }`, `enum class OutcomeAction { None, Refused,
  Accepted }`, `struct AttackOutcome { Hand hand; AttackPhase phase; DeliveryClass delivery; OutcomeAction action; bool
  expectedAction; }` (move `AttackPhase` here so the domain can use it; `AttackDelivery` includes this header).
- [X] T021 [US2] In `AttackDelivery.cpp`, replace today's checks with research R2, in this order, the first failure being
  the reason: `handler-unavailable` (controls, handler or player null), `handler-disabled`, `fighting-disabled`
  (`ControlMap::GetSingleton()->IsFightingControlsEnabled()`), `menu` (a `bool menuBlocked` parameter of
  `BeginDelivery`, kept for the poll), `paused` (`UI::GetSingleton()->GameIsPaused()`), `cannot-process`. Contract G2.
- [X] T022 [US2] In `AttackDelivery.cpp`, one reusable `ButtonEvent` per hand, created on first use (mouse idCode 0 =
  "Right Attack/Block", 1 = "Left Attack/Block", the strings of `RightAttackEvent()` / `LeftAttackEvent()`), with
  `value` and `heldDownSecs` rewritten before `CanProcess`; a `Press` has held time 0 and a `Release` at least
  0.001 s (research R3); trace `input event created for=<L|R>` once per event. Never `new` per delivery (FR-012).
- [X] T023 [US2] In `AttackDelivery.cpp`, owed releases (research R6): a `Release` not delivered becomes the hand's
  owed release (at most one per hand), traced `owed`; `BeginDelivery` delivers each owed release first (new id, origin
  `Exit`) when every check passes, traced `owed-release delivered ... after=<frames>`. While a hand's owed release
  is still refused, `Deliver` does not call the handler for that hand's other commands: each gets
  `NotDelivered(<the owed release's reason>)`, so a press behind it ends the slot at once or pauses it, as FR-016a
  says. Add `OnGameLoad()`: drop every record, keep the owed releases (the queued entries are dropped by
  `SyntheticInput`, T027).
- [X] T024 [US2] In `AttackDelivery.cpp`, collect outcomes (research R5, revised): a member
  `std::vector<AttackOutcome>` (reserved once). `Deliver` adds a Press or Hold not delivered, and a Press with an
  action inside the delivery; `OnObservations` adds each press or held repeat linked late, and each press closed as
  `None`. Links per revised R5: press → the hand's `Attack` / `PowerAttack`, or `DualAttack` (every waiting press of
  its frame); release → the hand's `Release`; while the plugin holds the hand and no press waits, an unlinked `Attack`
  of that hand links to its latest held repeat. `DeliveryClass` from the reason (`menu`/`paused` →
  `NotDeliveredPaused`, others → `NotDeliveredPermanent`). Expose `std::span<const AttackOutcome> Outcomes()` and
  `ClearOutcomes()`.
- [X] T025 [P] [US2] In `SyntheticInput.cpp`, make `FireShoutDirect` reuse one `ButtonEvent` (created on first use,
  traced `input event created for=shout`), with its checks unchanged (FR-012, shouts otherwise out of scope).
- [X] T026 [US2] In `PollInputDevicesHook.cpp`, pass the frame's `blocked` flag to `FlushSyntheticInput` →
  `AttackDelivery::BeginDelivery(blocked)`, then call `Application::SpellSystemController::Get().OnDeliveryOutcomes()`
  right after the flush and before the game's dispatch. `OnFrame` calls it too, right after
  `CastSignalTracker::OnFrame()`, for the outcomes linked late.
- [X] T027 [US2] Add `OnDeliveryOutcomes()` to `include/Application/SpellSystemController.h` /
  `src/Application/SpellSystemController.cpp`: pass `AttackDelivery::Outcomes()` (then `ClearOutcomes()`) to
  `MagicState::OnAttackOutcomes(std::span<const AttackOutcome>)` and execute its `StateExitResult` with
  `HandleForceExitResult`. In `NotifyLoadGame` and in the `kNewGame` path (`src/plugin.cpp`), drop the queued attack entries of `SyntheticInput`
  (new `detail::DropQueuedAttacks()`) and call
  `AttackDelivery::OnGameLoad()`.
- [X] T028 [US2] Add `MagicState::OnAttackOutcomes` to `include/Domain/State.h` / `src/Domain/MagicStatePump.cpp`: for a
  plugin-cast hand of the active session, a `Press` or `Hold` with `NotDeliveredPermanent` → `ForceExit()` once
  (FR-016a), log `[Trace] ... start not-delivered hand=<L|R> reason=<...> -> ForceExit`; `Accepted` and expected →
  set the hand's `actionAccepted` (new `HandMode` field, `bool`, reset by `ResetHandMode` and
  `RequestAutoAttackStart`). `NotDeliveredPaused` does nothing yet (the timed path still runs; US3 adds `Paused`).
- [X] T029 [US2] Remove the `[Action] synthetic attack dropped:` lines (now the `deliver ... not-delivered` trace) and
  build both presets: 0 warnings.
- [X] T030 [US2] **(in-game, user)** [Quickstart §1](quickstart.md#1-delivery-us2) (1.1: every press with an action
  has its late link in the delivery frame, research R5).
- [X] T031 [US2] **(in-game, user)** [Quickstart §2](quickstart.md#2-not-delivered-us2-fr-016a) and §0.7 again (no
  regression from the new checks).

**Checkpoint**: US1 + US2 complete and validated: same casting behavior, outcomes known, no leak, slots end at once
when the game refuses fighting input. Commit on the branch; not merged alone.

---

## Phase 5: User Story 3 - Retries happen only after the game's state changed (Priority: P3)

**Goal**: research R10 and R12: the timed retries are gone; a refused start is retried only after a signal; two safety
limits.

**Independent Test**: [quickstart §3 and §4](quickstart.md#3-signal-driven-start-us3).

**Prerequisite**: T019 (the scenario 0 answers). Where T019 revised research R9 / R10, follow the revised text.

- [X] T032 [P] [US3] In `include/Shared/CastSignals.h`, add `enum class CastSignalKind { ClipEnd, Annotation,
  GraphNotify, WeaponState, Caster, EquipEnd, GameHoldEnd, Interrupt, MenuClosed }` and `struct CastSignal {
  CastSignalKind kind; std::optional<Hand> hand; bool equip; }` (`equip`: the signal ends the game's own equip,
  research R10 revised decision), with a `ToString` for the trace (`clip-end`, `anno`, `notify`,
  `weapon-state`, `caster`, `equip-end`, `game-hold-end`, `interrupt`, `menu-closed`).
- [X] T033 [US3] In `CastSignalTracker.cpp`, build the frame's signals into a member vector (reserved once): `ClipEnd`
  for each `Clip` `Deactivate`; `Annotation` for each non-duplicate `Annotation`; `GraphNotify` for each accepted
  `GraphNotify`; from last-frame values, `WeaponState` on a `GetWeaponState()` change, `Caster` (with hand) on a caster
  state change, `EquipEnd` on `IsEquipAnimationPlaying` (`include/Shared/HandDiagnostics.h`) 1 → 0, `GameHoldEnd` when
  "held by the game" (research R11: `IsInKillMove()`, `AsActorState()->IsStaggered()`,
  `AsActorState()->actorState2.recoil`, `GetKnockState() != KNOCK_STATE_ENUM::kNormal`) goes 1 → 0, `MenuClosed` when
  the frame's `inputBlocked` goes 1 → 0 (pass it to `OnFrame`) **or** `UI::GetSingleton()->GameIsPaused()` goes
  1 → 0 (a pause without a menu also resumes a `Paused` hand). `AddSignal(CastSignal)` appends to a pending list
  (signals raised by hook callbacks between frames) that `OnFrame` merges into the frame's list. Expose
  `IsPlayerHeldByGame()` and `IsEquipOrDrawPlaying()` of this frame: `IsEquipAnimationPlaying(player)` or
  `GetWeaponState()` in `kWantToDraw` / `kDrawing` (spec FR-018: "equip or draw animation"). Set `equip` on the
  `ClipEnd` of a clip whose name contains `Equip`, on the `Magic_Equip_Out` annotation and on `EquipEnd`; expose
  `IsGameEquipRunning()` (a `MagicForceEquip*` action accepted since the last press of a hand, or an `*Equip*.hkx`
  player clip active; research R9 final decision). Reset the last-frame values and the pending list on
  load.
- [X] T034 [US3] In `SpellSystemController::OnCastInterrupted` (`src/Application/SpellSystemController.cpp`), add an
  `Interrupt` signal for the hand to the tracker's frame list (`CastSignalTracker::AddSignal`) before calling
  `MagicState::OnCasterInterrupt`.
- [X] T035 [US3] In `include/Domain/State.h`, per [data-model §5](data-model.md#5-handmode-changes-domainstateh): add
  `enum class StartWait { Pressed, Blocked, Paused }` and the `HandMode` fields `startWait`, `startRefusedFrame`
  (`uint64`, "a signal frees a retry only if observed after it"), `startQuietSecs` ("reset by every signal; not
  advanced while held by the game, the equip or draw animation plays, or `Paused`"), `startTotalSecs` ("never reset during the
  attempt"), `lastStartSignal`; remove `startRequestSecs`, `startFailSecs`, `equipAnimGraceSecs`,
  `equipAnimGraceActive`; add `equipHold` and `startRetryFrame` (data-model §5, T019); constants: keep
  `kMaxCastStartSecs = 1.0f` (comment: quiet time), add `kMaxCastStartTotalSecs = 3.0f`, remove
  `kMaxEquipAnimGraceSecs` and `kSpuriousInterruptWindowSecs` (research R9, Q0.6 answer).
  Declare `CastSignalResult OnCastSignals(std::span<const CastSignal>, std::uint64_t frame, bool heldByGame, bool
  equipOrDraw)`.
- [X] T036 [US3] In `include/Shared/PumpResults.h`, add `retryLeftAttack` / `retryRightAttack` to
  `PumpAutomaticResult`, and `struct CastSignalResult { bool releaseLeft, releaseRight; std::optional<StateExitResult>
  exit; }`; remove `AttackEnabledResult` (`include/Shared/AttackEnabledResult.h`) and its uses.
- [X] T037 [US3] In `src/Domain/MagicStatePump.cpp`, `RequestAutoAttackStart`: set `startWait = Pressed`, reset
  `startQuietSecs`, `startTotalSecs`, `startRefusedFrame`, `actionAccepted`, `lastStartSignal`, `chargeSkipped`,
  `skipMagickaOwed`.
- [X] T038 [US3] In `MagicState::OnAttackOutcomes`, the transitions of
  [data-model §5](data-model.md#transitions-of-a-plugin-cast-hands-start) for a hand in `StartRequested`: `Refused`, or
  `None` with the caster below `kUnk02`, → `Blocked` (`startRefusedFrame` = the outcome's frame, `equipHold` =
  `IsGameEquipRunning()`); a Hold `Accepted` and
  expected while `Blocked` → `Pressed`; `NotDeliveredPaused` → `Paused`. Trace `start hand=<L|R> <from> -> <to>
  why=<...>`.
- [X] T039 [US3] Implement `MagicState::OnCastSignals` (`src/Domain/MagicStatePump.cpp`): every signal resets the
  `startQuietSecs` of each plugin-cast hand in `StartRequested` and sets `lastStartSignal`; an `Interrupt` signal for a
  hand in `Pressed` moves it to `Blocked` (`startRefusedFrame` = frame); then, for a hand in `Blocked` with a signal of
  this frame and frame > `startRefusedFrame` (an `equip` signal when `equipHold`), set `startRetryFrame` = frame + 1;
  for a hand in `Blocked` with a non-zero `startRetryFrame` <= frame (no held repeat accepted meanwhile, research R10
  revised decision), or `Paused` with `MenuClosed`: retry = `_aa.Held(hand) = false`,
  `pendingRestartNextFrame = true`, `startWait = Pressed`, release flag in the result; in dual cast, the partner too when
  it is in `StartRequested` and held, in the same frame (Constitution IV, G9). Trace `start retry hand=<L|R>
  signal=<kind> dual=<0|1>`.
- [X] T040 [US3] In `SpellSystemController::OnFrame`, after `CastSignalTracker::OnFrame`, call
  `MagicState::OnCastSignals(tracker signals, Frame(), IsPlayerHeldByGame(), IsEquipOrDrawPlaying())` and dispatch its
  releases with origin `Restart` and its `exit` with `HandleForceExitResult`.
- [X] T041 [US3] Rework `MagicState::PumpCastPhase` (`src/Domain/MagicStatePump.cpp`): delete the
  `kRedispatchInterval` block and the equip-animation grace block; while `StartRequested`, advance `startTotalSecs`
  every call and `startQuietSecs` only when not held by the game, no equip or draw animation and not `Paused` (store the two
  frame flags passed by `OnCastSignals`); the `pendingRestartNextFrame` DOWN returns `result.startAttack` marked as a
  retry; confirmation per research R9 (as revised by T019): `ConfirmAutoCastStarted` once the expected action was
  accepted (`actionAccepted`, or not required when T019 found no magic action) and the caster is `>= kUnk02`, trace
  `start hand=<L|R> Pressed -> Casting why=confirm:caster`; keep the dual-cast `pendingRestartNextFrame` branch and
  Skip Channeling untouched.
- [X] T042 [US3] In `MagicState::OnCasterStartCast` (`src/Domain/MagicStatePump.cpp`): a cast start for the slot's
  spell in a hand still in `StartRequested` confirms it (`why=confirm:startcast`), per research R9.
- [X] T043 [US3] In `MagicState::PumpAutomatic`, replace the retry bound: a plugin-cast hand in `StartRequested` with
  `startQuietSecs >= kMaxCastStartSecs` or `startTotalSecs >= kMaxCastStartTotalSecs`, and not
  `PartnerCarriesDualCast(h)`, → `mergeForceExit(ForceExit())`, trace `start safety-limit hand=<L|R>
  limit=<quiet|total> quiet=<s> total=<s> last=<signal|-> caster=<state> ws=<n>`; merge `retryLeft/RightAttack` from
  the phase results.
- [X] T044 [US3] In `MagicState::OnCasterInterrupt`: the pre-cast branch no longer releases and restarts by itself (the
  `Interrupt` signal of T034 and T039 does it); keep the `chargeSkipped` failure branch and the real-interrupt branch;
  the post-cast spurious branch is removed (research R9 final decision): an interruption of a confirmed hand while
  `IsGameEquipRunning()` moves it back to `StartRequested` / `Blocked` with `equipHold`, `chargeSkipped` or not
  (reset `chargeSkipped`, `skipMagickaOwed`); any other interruption of a confirmed hand is real. Keep the T018b
  lost-release retry for `WaitingChargeRelease`.
- [X] T045 [US3] Remove `MagicState::NotifyAttackEnabled` and the `EnableBumper` block of
  `SpellSystemController::NotifyAnimEvent` (`EnableBumper` arrives as an `Annotation` signal).
- [X] T046 [US3] In `SpellSystemController::OnFrame`, dispatch `retryLeft/RightAttack` with `DispatchAttackPress` and
  origin `Retry` (first presses keep `Start`); `AttackOrigin` reaches `DispatchAttackPress` as a parameter.
- [X] T047 [US3] Build both presets: 0 warnings; grep that `kRedispatchInterval`, `startRequestSecs`, `startFailSecs`,
  `equipAnimGrace`, `kMaxEquipAnimGraceSecs`, `NotifyAttackEnabled` no longer appear in `src/` and `include/`.
  - **Done, with these changes from the text above**:
    - `OnCastSignals` also takes `gameEquip` (`IsGameEquipRunning()`); the domain keeps the frame's flags
      (`FrameFacts`) for `PumpCastPhase`, `OnAttackOutcomes` and `OnCasterInterrupt`.
    - `OnFrame` order: tracker, then the late outcomes, then `OnCastSignals`, so a held repeat accepted in the last
      frame wins over a retry.
    - New `HandMode::restartReleaseFrame`: the retry's press waits for a later frame than its release
      (`OnCastSignals` runs before `PumpAutomatic` in the same frame).
    - A refused or `None` outcome blocks only a hand whose attempt has no accepted action yet: once the action was
      accepted, a refused repeat means the game is busy with that cast.
    - Dual cast: a blocked hand is not retried while its partner's start runs (accepted action, or past
      `StartRequested`), as the old timer skipped it.
    - `OnEquipComplete` returns `EquipCompleteResult` (it used `AttackEnabledResult`); `CastInterruptResult` lost its
      release fields; `PumpAutomaticResult` lost `releaseLeft/RightAttack` (only the removed timer set them).
    - The observation filter (research R13) is also updated at the end of `OnFrame`, so the release build records
      the equip of a session that just started.
    - `IsGameEquipRunning()`: the `MagicForceEquip*` flag is cleared by a plugin press and by any equip signal.
- [X] T048 [US3] **(in-game, user)** [Quickstart §3](quickstart.md#3-signal-driven-start-us3).
- [X] T049 [US3] **(in-game, user)** [Quickstart §4](quickstart.md#4-dual-cast-constitution-iv-sc-008) (dual-cast
  regression, Constitution IV merge gate).
- [X] T050 [US3] **(in-game, user)** [Quickstart §5](quickstart.md#5-regressions) with Skip Channeling and Skip Equip
  Animation on, and §2 again.
- [X] T051 [US3] Fix what T048 to T050 showed and repeat the failing cases; a missing signal (Q0.7) goes into
  `CastSignalTracker` and research R10.
  - Run of 2026-12-12 23:00 (after the stale-object rebuild): every start signal-driven, no `safety-limit`, no
    `not-delivered`, no `Retry`/`Restart` after a `confirm`, dual cast presses in the same frame. One defect: the
    shield sheathe/draw activates `1hm_shd_(un)equip.hkx` in two graphs and deactivates it once, so the name-keyed
    clip list held `game-equip` on for good, and a stagger during a confirmed concentration cast was taken for the
    game's equip (`interrupt:game-equip`) instead of a real interrupt. Fix: clips keyed by generator
    (`Observation::clipId`) and an entry expires after 2.0 s (`kMaxEquipClipSecs`, trace `equip clip expired`, which
    also raises an equip `ClipEnd`). The zero-magicka case never reaches the start: the affordability gate refuses
    the press, now with `press REFUSED: cannot pay`. To repeat: a stagger during a cast after a shield draw.
  - Repeated 2026-12-12 23:22: a stagger during a confirmed Sparks concentration (3.77 s) -> `gameEquip=false`,
    `real interrupt -> finish + finalize session`, gear restored; every `game-equip on` has its `off`.

**Checkpoint**: all three stories done.

---

## Phase 6: Polish & cross-cutting

- [X] T052 [P] Update `.claude/CLAUDE.md`:
  - Hooks table: rows for `EngineObservers` action detour (`RELOCATION_ID(40551, 41557)`, detour, 0 B),
    `NotifyAnimationGraph` (`VTABLE_PlayerCharacter[3]` slot 1, vtable, 0 B), clip `Activate` / `Deactivate`
    (`VTABLE_hkbClipGenerator[0]` slots 4 and 7, vtable, 0 B), and the `[Hooks] EngineObservers installed` line.
  - Per-frame data flow: `FrameClock::BeginFrame`, `CastSignalTracker::OnFrame` + `OnCastSignals` first in `OnFrame`,
    `AttackDelivery::BeginDelivery(blocked)` + the ordered walk of the `SyntheticInput` queue + `OnDeliveryOutcomes` in the
    poll thunk, `RealInputDispatchScope`.
  - MagicState: the new `HandMode` fields and the removed ones; the start waits; the safety limits replacing the retry
    bound and the equip-animation pause (specs 005 and 007 text revised); `NotifyAttackEnabled` gone.
  - Outbound adapters: `AttackDelivery` (commands, checks, reusable events, owed releases); `SyntheticInput` keeps the
    shout path and the retained-event stream only.
  - Invariants: G4 (observers never change the result), G6 (`MagicState` only on the frame path), G7, G8 (owed release).
  - Common tasks row: "A slot cast does not start, starts late, or retries in a loop" → the new files, "check the
    `[Trace] start` and `deliver` lines first (specs/020-auto-attack-rework/)".
- [X] T053 [P] Set `project(IntegratedMagic VERSION 1.8.0 ...)` in `CMakeLists.txt` (research R15).
- [X] T054 Run `clang-format` on every changed and new source file; check CRLF on every one.
  - New files formatted whole; in files that `main` already had unformatted (`MagicStateLifecycle.cpp`,
    `MagicStatePump.cpp`, `MagicStateSlot.cpp`) only the lines this branch changed (`clang-format --lines`), so the PR
    carries no unrelated reformatting. Every source file is CRLF in the working tree.
- [X] T055 Build `release`, then `debug` (installed last): 0 warnings in both (SC-011).
- [X] T056 **(in-game, user)** [Quickstart §6](quickstart.md#6-with-the-bow-mod-sc-009): with the bow mod, both load
  orders.
  - Run of 2026-12-12 23:18: bow mod loaded first (SKSE loads `INTEGRATEDBOW.dll` before `IntegratedMagic.dll`,
    alphabetical), bow and slots both work; the bow's actions are `src=other` in this plugin's trace. The other order
    is not reachable as shipped: this plugin installs its observers in `SKSEPluginLoad`, the bow mod at
    `kDataLoaded`, so the bow's thunks are always the outer ones whatever the DLL order.
- [X] T057 **(in-game, user)** [Quickstart §7](quickstart.md#7-cost-spec-edge-cases): FPS in a battle (release), no
  `queue dropped`, at most three `input event created` lines.
- [X] T058 Update the spec status line in `specs/020-auto-attack-rework/spec.md` and mark the tasks done.

---

## Dependencies & execution order

- **Setup (T001–T002)** → **Foundational (T003–T004)** → **US1 (T005–T019)** → **US2 (T020–T031)** → **US3
  (T032–T051)** → **Polish (T052–T058)**.
- The stories are sequential, not independent: US2 extends the `AttackDelivery` module US1 creates, and US3 needs both
  the outcomes of US2 and the scenario 0 answers (T019). Each story still ends in a validated build, committed on the
  branch; the branch is merged once, after Polish.
- Inside US1: T005, T007 in parallel; T008 → T009 → T010; T011 after T009; T012 → T013; then T014 → T015–T017 → T018
  → T019.
- Inside US2: T020 and T025 in parallel; T021 → T022 → T023 → T024 (same file); T026 → T027 → T028; T029 → T030–T031.
- Inside US3: T032 in parallel with T035–T036; T033 → T034; T035 → T036 → T037 → T038 → T039 → T040; T041 → T042 →
  T043 → T044 → T045 → T046 (same files); T047 → T048–T050 → T051.
- Polish: T052 and T053 in parallel; T054 → T055 → T056–T057 → T058.

## Parallel examples

```text
US1:   T005 EngineObservers.cpp   |  T007 AnimEventAdapter.cpp
US2:   T020 Shared/CastSignals.h  |  T025 SyntheticInput.cpp (shout event)
US3:   T032 Shared/CastSignals.h  |  T035 Domain/State.h  |  T036 Shared/PumpResults.h
Polish: T052 .claude/CLAUDE.md    |  T053 CMakeLists.txt
```

## Implementation strategy

1. **MVP = US1** (T001–T019): observation and trace only. It changes nothing the player sees, but it answers the open
   questions (research R5) and is the safety net for every later change. It is validated alone, not merged alone.
2. **US2**: the delivery rework, validated against the same cases plus the refusal cases; the casting behavior is the
   same as `main` apart from FR-016a.
3. **US3**: the state machine change, written only after T019, from the observed signals.
4. Commit at the end of each story (Conventional Commits, scope `Input` / `Spell`). **One pull request** for the whole
   branch, after Polish: the dual-cast regression (T049) and `.claude/CLAUDE.md` (T052) are merge gates for every
   stage's changes (Constitution II and IV). The user decides when to push and open it.
