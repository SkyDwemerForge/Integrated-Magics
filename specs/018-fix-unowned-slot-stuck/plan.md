# Implementation Plan: A slot with a shout, power or spell the character does not have no longer gets stuck

**Branch**: `fix/unowned-slot-stuck` (from `main` `87d4fb5`; feature dir `specs/018-fix-unowned-slot-stuck`) |
**Date**: 2026-12-08 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `specs/018-fix-unowned-slot-stuck/spec.md`

## Summary

A slot never checks that the character has what it holds. A shout or power the character does not have never starts,
so the slot waits for a `shoutStop` that never comes and only the 30 s timeout ends it (R1). Separately, a forced exit
never releases a held shout input (R7).

Approach:

1. **Ownership helpers** (R2, R3): `PlayerHasSpell` (spells and powers) and `PlayerCanUseShout` (the shout and its first
   word learned and unlocked), in `Shared/KnownForms`.
2. **The press gate** (R4): `ComputeSlotOwnership(slot)` in `Domain/SlotOwnership`; `OnSlotPressed` refuses an unowned
   slot right after the cooldown gates, before the active slot is touched. A two-spell slot needs both spells (Q1).
3. **The HUD** (R5): `SlotView::owned`; an unowned slot gets the "cannot pay" look, shout slots included.
4. **The start deadline** (R6, Q2): `ShoutState::started` / `startWaitSecs`; a shout or power slot whose voice has not
   started 1.5 s after the activation ends through `ForceExit`, with the restore.
5. **The shout release on forced exits** (R7, FR-015): `ForceExit` releases a held shout input and
   `HandleForceExitResult` dispatches it.
6. **Docs** (R9): `.claude/CLAUDE.md`.

## Technical Context

**Language/Version**: C++23, MSVC (Visual Studio 2022+), `/W4 /permissive- /Zc:preprocessor`

**Primary Dependencies**: CommonLibSSE-NG (`Actor::HasSpell`, `Actor::HasShout`, `TESSpellList::SpellData::GetIndex`,
`TESShout::variations`, `TESForm` record flags, `ActorMagicCaster::state` and `currentSpell`), spdlog.
No new dependency.

**Storage**: N/A. No INI key, no persisted data. Slot assignments are never changed.

**Testing**: no automated harness (Constitution VI). Build checks plus the in-game cases of
[quickstart.md](quickstart.md), with the console to remove and add spells, powers and shouts.

**Target Platform**: Skyrim SE and AE, one SKSE DLL. Both engine functions have SE and AE IDs in CommonLib.

**Project Type**: SKSE plugin (desktop game mod).

**Performance Goals**: one ownership check per slot press; per HUD frame, at most 64 slots × 2 forms (an engine lookup
and two short list scans each); while a shout slot waits to start, one caster read per frame for at most 1.5 s.

**Constraints**: main thread only; new state only in `ShoutState`, reset on every exit (Constitution II); `release` and
`debug` with 0 warnings; values used only by debug logs `[[maybe_unused]]` or inside `#ifdef MAGIC_DEBUG_LOGGING`.

**Scale/Scope**: about 12 files: `KnownForms.h/.cpp` (new), `SlotOwnership.h/.cpp` (new), `MagicStateSlot.cpp`,
`MagicStatePump.cpp`, `MagicStateLifecycle.cpp`, `State.h`, `CasterUtil.h/.cpp`, `SpellSystemController.cpp`,
`HudView.h`, `HudController.cpp`, `Slotdrawer.cpp`, `.claude/CLAUDE.md`. The new sources are picked up by the
glob in `cmake/CollectFiles.cmake`.

## Constitution Check

*GATE: Must pass before Phase 0 research. Re-checked after Phase 1 design: still passing.*

| Principle | Check | Result |
| --- | --- | --- |
| I. Layered architecture | The decisions (refuse, deadline) are in `Domain/`, reading game state through shared helpers (`KnownForms`, `CasterUtil`); the shout release is an intent (`StopDispatchIntent`) executed by the controller; `UI/` only reads `SlotView::owned` | Pass |
| II. Main-thread state machine | All calls on the main thread. New state: `ShoutState::started`, `startWaitSecs`, reset by `ShoutState::Reset()` (every exit) and by `PrepareSlotEntry`. The refusal happens before any state change | Pass |
| III. Never strand the player | A refused press touches nothing. The deadline is a new exit for shout and power slots, with the restore through `ForceExit`. `ForceExit` now releases the shout input too (R7), closing a gap on every forced exit | Pass |
| IV. Dual-cast sync | `PumpCastPhase`, `OnCasterInterrupt`, `SyntheticInput` untouched; `PumpAutomatic` only gains the shout deadline, which never dispatches attack input. A dual-cast slot whose spell the character has is unchanged; quickstart §4 runs the dual-cast regression | Pass |
| V. Opt-in and compatibility | No native cast, equip or input flow changes: the plugin only refuses its own activation of a form the game would not cast anyway, and ends its own wait sooner. No patch flag needed (spec FR-009). No INI or persisted change; assignments are kept | Pass |
| VI. Observable and verified | `[State]` lines for every refusal, start, deadline and shout release ([contracts/slot-ownership.md §6](contracts/slot-ownership.md#6-diagnostic-lines)); quickstart lists every case with its lines | Pass |
| Frame budget | Bounded checks per HUD frame (R5), no allocation, no I/O | Pass |

## Project Structure

### Documentation (this feature)

```text
specs/018-fix-unowned-slot-stuck/
├── spec.md
├── plan.md                  # this file
├── research.md              # R1-R9
├── data-model.md            # SlotOwnership, ShoutState fields, SlotView::owned
├── quickstart.md            # in-game acceptance suite
├── contracts/
│   └── slot-ownership.md    # ownership rules, gate, deadline, forced-exit release, log lines
├── checklists/
│   └── requirements.md
└── tasks.md                 # /speckit-tasks
```

### Source Code (repository root)

```text
include/Shared/KnownForms.h          # new: PlayerHasSpell, PlayerCanUseShout (+ reason) (R2, R3)
src/Shared/KnownForms.cpp
include/Domain/SlotOwnership.h       # new: SlotOwnership, ComputeSlotOwnership(slot) (R4)
src/Domain/SlotOwnership.cpp
include/Domain/CasterUtil.h          # + IsVoiceStarted(player) (R6)
src/Domain/CasterUtil.cpp
include/Domain/State.h               # ShoutState: + started, startWaitSecs; kMaxShoutStartSecs = 1.5f (R6)
src/Domain/MagicStateSlot.cpp        # OnSlotPressed: ownership gate in both branches (R4);
                                     #   PrepareSlotEntry: reset the new shout fields (R6)
src/Domain/MagicStatePump.cpp        # PumpAutomatic: shout start deadline; OnShoutStop: started latch (R6)
src/Domain/MagicStateLifecycle.cpp   # ForceExit: release a held shout input (R7)
src/Application/SpellSystemController.cpp  # HandleForceExitResult: dispatch the shout release (R7)
include/UI/HudView.h                 # SlotView: + owned (R5)
src/Application/HudController.cpp    # fill owned from ComputeSlotOwnership (R5)
src/UI/Slotdrawer.cpp                # castable includes owned (R5)
.claude/CLAUDE.md                    # R9
```

Not changed: the cooldown gates and their order relative to the "active slot pressed again" branches, `PrepareSlotEntry`'s
own refusals, the restore, `Config/`, persistence, the assignment popup, the hand-button gate.

**Structure Decision**: the existing layered layout. A shared read helper for game data, a domain helper per slot next
to `ComputeSlotAffordability`, decisions in `MagicState`, effects through the controller.

## Complexity Tracking

No violations.
