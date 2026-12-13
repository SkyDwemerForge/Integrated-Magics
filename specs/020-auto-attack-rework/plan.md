# Implementation Plan: Auto attack rework, with direct delivery and start confirmed by the game

**Branch**: `feat/auto-attack-rework` (from `main` `49bea6e`; feature dir `specs/020-auto-attack-rework`) |
**Date**: 2026-12-12 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `specs/020-auto-attack-rework/spec.md`

## Summary

The plugin already hands its attack input straight to the game's attack/block handler, but it does not repeat the
game's own input filter, leaks one input event per hand per frame, never learns what the game did with an input, and
decides that a cast started, or must be retried, from the caster state and timers (0.15 s restarts, a 1.0 s bound plus
a 2.0 s equip pause). This plan follows the bow mod's spec 004 (commit `6adf4aa`), adapted to magic, in three stages
(research R14):

1. **Observe** (US1): an `ObservationQueue` fed by a perform-action detour (`RELOCATION_ID(40551, 41557)`), the
   player's `NotifyAnimationGraph`, clip `Activate` / `Deactivate` and the existing annotation sink; command ids and a
   `DeliveryScope` inside today's delivery, so every action is tied to its command or marked as real input. A
   `[Trace]` log answers which action the game runs for magic and which signals mark a start (research R5 Q0.1 to
   Q0.7). Behavior unchanged.
2. **Deliver** (US2): `AttackDelivery` replaces `FireAttackDirect`: checks in the game's order (R2), one reusable event
   per hand (R3), an outcome per command linked to the game's action (R4, R5), owed releases (R6). The domain receives
   outcomes as value types; a command refused for good ends the slot, a menu or pause only pauses it (FR-016a).
3. **Start by signal** (US3): `CastSignalTracker` turns observations and polled game state into `CastSignal`s; the
   hand's start waits `Pressed` / `Blocked` / `Paused` (R10) replace the timed restarts; two safety limits (1.0 s
   quiet, 3.0 s total) replace the retry bound and the equip pause (R12).

## Technical Context

**Language/Version**: C++23, MSVC (Visual Studio 2022+), `/W4 /permissive- /Zc:preprocessor`

**Primary Dependencies**: CommonLibSSE-NG (`PlayerControls::attackBlockHandler`, `ButtonEvent::Create`,
`ControlMap::IsFightingControlsEnabled`, `TESActionData`, `BGSDefaultObjectManager` action entries,
`VTABLE_PlayerCharacter[3]`, `VTABLE_hkbClipGenerator[0]`, `BShkbAnimationGraph`), Microsoft Detours through
`extern/Detours/HookUtil.hpp` (`write_detour`, `write_vfunc`), spdlog. No new dependency.

**Storage**: N/A. No INI key, no persisted data (spec Assumptions).

**Testing**: no automated harness (Constitution VI). Both presets build with 0 warnings; the in-game suite is
[quickstart.md](quickstart.md) read through the [trace](contracts/debug-trace.md).

**Target Platform**: Skyrim SE and AE, one SKSE DLL. One new address, `RELOCATION_ID(40551, 41557)` (SE and AE IDs,
Address Library); vtable IDs from CommonLib.

**Project Type**: SKSE plugin (desktop game mod).

**Performance Goals**: no measurable FPS change in a battle with 10+ casters (quickstart §7.1). Other actors pay one
pointer compare in the action and clip hooks (G5); no `hkbClipGenerator::Update` hook; in release builds the player's
observations are queued only while a session has a plugin-cast hand or a command waits for its action (R13).

**Constraints**: main thread only for `MagicState` (G6); observers never change the result (G4, no exception); no
retry without a signal (G7); nothing stays held (G8); dual-cast pairing (G9); coexistence with the bow mod and
SkipEquipAnimation on the same detour and vtable slots (R8); no file I/O or unbounded allocation per frame (queue of
256 fixed entries, fixed-size text).

**Scale/Scope**: 5 new modules (≈ 1 000 lines, in line with the bow mod's equivalent), changes in the poll hook, the
animation event adapter, `Hooks.cpp`, `SyntheticInput`, `SpellSystemController`, `State.h`, `MagicStatePump.cpp`,
`PumpResults.h`, `.claude/CLAUDE.md`, `CMakeLists.txt`
(version 1.8.0).

## Constitution Check

*GATE: Must pass before Phase 0 research. Re-checked after Phase 1 design: still passing.*

| Principle | Check | Result |
| --- | --- | --- |
| I. Layered architecture | Observers are inbound adapters (`Adapters/Inbound/EngineObservers`, `Observation`); delivery is an outbound adapter (`Adapters/Outbound/AttackDelivery`) that receives the frame's menu flag instead of calling up into `Input/` (R2); interpretation is `Application::CastSignalTracker`; the domain gets `AttackOutcome` / `CastSignal` value types without game types (data-model §4) and returns intents. No new game mutation in `Domain/` | Pass |
| II. Main-thread state machine | Observers only push to the queue; `MagicState` is called from `OnFrame`, `OnDeliveryOutcomes` (poll thunk) and the existing hook callbacks (G6, R13). New `HandMode` fields reset through `ResetHandMode` and `RequestAutoAttackStart`; no flag survives a session (data-model §5). State outside `MagicState` (the delivery records, the owed releases, the
tracker's last-frame values) describes the game's handler and input, not a session; an owed release outlives a session
on purpose (research R6). One pull request for the whole branch, so `.claude/CLAUDE.md` (T052) is updated in the same
change as every stage (tasks Organization) | Pass |
| III. Never strand the player | Every wait ends: confirmation, refusal handling, the 1.0 s / 3.0 s limits, the 30 s timeout (G8, R12). A permanent refusal ends the slot with the restore at once (FR-016a). Every press has a release; an undeliverable release is owed until delivered, across loads (R6) | Pass |
| IV. Dual-cast sync | A retry keeps today's shape: both hands UP in one frame, both DOWN the next (`pendingRestartNextFrame`, G9); both first presses in the same poll. Quickstart §4 runs the required dual-cast cases (together down, a restart of both, one dual cast). US1 and US2 change
`SyntheticInput` but are not merged alone: the branch is merged once, after §4 passed (T049) | Pass |
| V. Opt-in and compatibility | No patch flag: the change is how the plugin drives the game, not what the player sees (spec FR-021, clarification Q3, as spec 019 FR-008). No INI or persisted change. Every new hook calls the previous function (G4); quickstart §6 checks the bow mod in both load orders | Pass |
| VI. Observable and verified | `[Trace]` lines for every command, outcome, observation and start transition (contracts/debug-trace.md), compiled out of release. Scenario 0 answers the open questions before US3 is built (R5, R14) | Pass |
| Frame budget | One queue drain per frame; observers push fixed-size entries under a short lock; caster/weapon polls are field reads | Pass |
| Hook space | `write_detour` and `write_vfunc` use 0 B of trampoline: `kCallHookCount` unchanged. The hooks table in `.claude/CLAUDE.md` gets 4 rows (FR-023) | Pass |

## Project Structure

### Documentation (this feature)

```text
specs/020-auto-attack-rework/
├── spec.md
├── plan.md                    # this file
├── research.md                # R1-R16, scenario 0 questions Q0.1-Q0.7
├── data-model.md              # commands, outcomes, observations, signals, HandMode changes
├── quickstart.md              # in-game acceptance suite (§0 scenario 0 ... §7 cost)
├── contracts/
│   ├── attack-pipeline.md     # guarantees G1-G9
│   └── debug-trace.md         # [Trace] line formats
├── checklists/
│   └── requirements.md
└── tasks.md                   # /speckit-tasks
```

### Source Code (repository root)

```text
include/Adapters/Inbound/Observation.h        # NEW (US1): FrameClock, FixedText, Observation, ObservationQueue,
src/Adapters/Inbound/Observation.cpp          #   DeliveryScope, ActionName, TraceObservation
include/Adapters/Inbound/EngineObservers.h    # NEW (US1): perform-action detour, NotifyAnimationGraph vfunc,
src/Adapters/Inbound/EngineObservers.cpp      #   clip Activate/Deactivate, RecordAnnotation, RealInputDispatchScope
include/Adapters/Outbound/AttackDelivery.h    # NEW (US1, extended in US2): AttackCommand ids, Deliver in a scope,
src/Adapters/Outbound/AttackDelivery.cpp      #   late links; US2: checks, reusable events, outcomes, owed releases
include/Shared/CastSignals.h                  # NEW (US2/US3): AttackOutcome, CastSignal (no game types)
include/Application/CastSignalTracker.h       # NEW (US1: drains and traces observations; US3: polls weapon state /
src/Application/CastSignalTracker.cpp         #   equip or draw animation / game hold / casters, builds signals)

src/Adapters/Inbound/PollInputDevicesHook.cpp # BeginFrame; deliver; OnDeliveryOutcomes; RealInputDispatchScope
src/Adapters/Inbound/AnimEventAdapter.cpp     # RecordAnnotation (US1)
src/Hooks.cpp                                 # EngineObservers::Install, breadcrumbs (US1)
include/Adapters/Outbound/SyntheticInput.h    # DispatchAttack gains an origin and forwards to AttackDelivery (US2);
src/Adapters/Outbound/SyntheticInput.cpp      #   FireAttackDirect removed; shout event reused
include/Application/SpellSystemController.h   # OnDeliveryOutcomes; ProcessCastSignals first in OnFrame;
src/Application/SpellSystemController.cpp     #   origins at every call site; EnableBumper redispatch removed (US3)
include/Domain/State.h                        # HandMode start fields, constants, OnAttackOutcomes, OnCastSignals
src/Domain/MagicStatePump.cpp                 # PumpCastPhase / PumpAutomatic / OnCasterInterrupt rework,
                                              #   NotifyAttackEnabled removed (US3)
include/Shared/PumpResults.h                  # retry flags, CastSignalResult
.claude/CLAUDE.md                             # hooks table, data flow, HandMode fields, logs, invariants
CMakeLists.txt                                # version 1.8.0
```

Not changed: the input layer (`InputFilter`, the hand-button gate, `ReplaySystem`, the Magic Menu hold), the restore
path, Skip Channeling's decision and drain, spell and shout cooldowns, the shout and power flow.

**Structure Decision**: the existing layered layout. New code goes in the layer the constitution assigns: observers
and delivery in `Adapters/`, interpretation in `Application/`, value types in `Shared/`, decisions in `Domain/`.

## Complexity Tracking

No violations.
