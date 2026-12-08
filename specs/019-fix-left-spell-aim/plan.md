# Implementation Plan: A left-hand slot cast with weapons sheathed fires where the player aims

**Branch**: `fix/left-spell-aim` (from `main` `309062f`; feature dir `specs/019-fix-left-spell-aim`) |
**Date**: 2026-12-08 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `specs/019-fix-left-spell-aim/spec.md`

## Summary

With weapons sheathed, a slot raises the hands itself only when it equips a right-hand spell (#71, so a left-only slot
does not draw the right weapon). A left-only slot leaves the draw to the game's reaction to the left cast input. With a
spell already in the right hand, the game plays the magic draw instead of the weapon draw; with the instant-equip
variable on, that draw skips the arm raise and the left spell fires from the idle arm (research Evidence: H1 refuted
in game, the first fix R3 did not help).

Approach:

1. **Diagnostics first** (R5): a `Release hands:` line at the cast start and a `sheathed activation raiseHands=` line,
   then quickstart §0 confirms the cause (R4).
2. **First attempt, refuted** (R3): raise the hands first for that case. In game the angle stayed wrong.
3. **The fix** (F2, chosen 2026-12-08): two intent fields decided in `OnSlotPressed`. `raiseHands = needsSkipEquipVars
   && hasRight` moves the controller's old `hasRightSpell` test to the domain (same value). `clearRightSpell =
   needsSkipEquipVars && hasLeft && !hasRight && snapshot.rightSpell != nullptr`: the controller clears the right spell
   before the equips, the domain marks the right hand dirty, and the restore re-equips it. The game then plays the
   weapon draw it plays for an empty right hand, which aims. With the right hand empty or holding a weapon, nothing
   changes.
4. **Docs** (R6): `.claude/CLAUDE.md`.

## Technical Context

**Language/Version**: C++23, MSVC (Visual Studio 2022+), `/W4 /permissive- /Zc:preprocessor`

**Primary Dependencies**: CommonLibSSE-NG (`PlayerCharacter::DrawWeaponMagicHands`, `ActorState::GetWeaponState`,
`Actor::GetEquippedObject`), spdlog. No new dependency.

**Storage**: N/A. No INI key, no persisted data.

**Testing**: no automated harness (Constitution VI). Build checks plus the in-game cases of
[quickstart.md](quickstart.md), with a fixed target to judge the angle.

**Target Platform**: Skyrim SE and AE, one SKSE DLL. No new address.

**Project Type**: SKSE plugin (desktop game mod).

**Performance Goals**: no per-frame cost: one condition per slot press; one debug line per cast start.

**Constraints**: main thread only; no new `MagicState` field (the decision reads the snapshot captured at the same
press); `release` and `debug` with 0 warnings, debug-only values `[[maybe_unused]]` or under `#ifdef
MAGIC_DEBUG_LOGGING`.

**Scale/Scope**: 3 source files plus docs: `include/Shared/SlotPressAction.h`, `src/Domain/MagicStateSlot.cpp`,
`src/Application/SpellSystemController.cpp` (draw condition, right-hand clear, `Release hands:` line),
`.claude/CLAUDE.md`. The restore path is reused unchanged (`dirtyRight`).

## Constitution Check

*GATE: Must pass before Phase 0 research. Re-checked after Phase 1 design: still passing.*

| Principle | Check | Result |
| --- | --- | --- |
| I. Layered architecture | The draw decision moves from the controller (`hasRightSpell` over `spellsToEquip`) to the domain (`SlotPressAction::raiseHands`); the controller only executes it through the existing calls. No new game mutation in `Domain/`; the known debt in `MagicStateLifecycle.cpp` is not touched | Pass |
| II. Main-thread state machine | No new state: `raiseHands` is a value in the returned action, consumed in the same call. Reads `snapshot.rightSpell`, captured by the same press | Pass |
| III. Never strand the player | The exit and restore code is unchanged: the hands are sheathed again (`wasHandsDown`). The cleared right spell is marked dirty, so every restoring exit re-equips it from the snapshot (the same path a two-handed spell uses). No new wait state | Pass |
| IV. Dual-cast sync | `PumpAutomatic`, `PumpCastPhase`, `OnCasterInterrupt`, `SyntheticInput` untouched. Dual-cast slots have a right spell, so `raiseHands` is true as before; quickstart §4 runs the dual-cast regression | Pass |
| V. Opt-in and compatibility | It changes the native flow only for the broken case, toward vanilla behavior (an aimed cast); no patch flag (spec FR-008). The weapon is still not drawn for left-only slots with a weapon or nothing in the right hand (#71). No INI or persisted change | Pass |
| VI. Observable and verified | `[State]` and `[SpellSystem]` lines for the decision, the draw and the hands at the release ([contracts §5](contracts/sheathed-left-cast.md#5-diagnostic-lines-debug-build)); quickstart §0 confirms the cause before the fix is kept | Pass |
| Frame budget | Nothing per frame | Pass |

## Project Structure

### Documentation (this feature)

```text
specs/019-fix-left-spell-aim/
├── spec.md
├── plan.md                        # this file
├── research.md                    # R1-R6
├── data-model.md                  # SlotPressAction::raiseHands
├── quickstart.md                  # in-game acceptance suite
├── contracts/
│   └── sheathed-left-cast.md      # the rule, effect order, invariants, log lines
├── checklists/
│   └── requirements.md
└── tasks.md                       # /speckit-tasks
```

### Source Code (repository root)

```text
include/Shared/SlotPressAction.h           # + raiseHands, clearRightSpell (R3, F2)
src/Domain/MagicStateSlot.cpp              # OnSlotPressed: both rules, MarkDirty(Right), sheathed activation line
src/Application/SpellSystemController.cpp  # DispatchSlotEvents: clear the right spell, draw on action.raiseHands;
                                           #   OnCastStarted: Release hands line (R5)
.claude/CLAUDE.md                          # R6
```

Not changed: `EnsureActiveWithSnapshot`, `ShouldForceInterrupt`'s `leftOnlyFromSheathed`, `ExitAllNow` and the
restore, `SetSkipEquipVars`, the shout branch, the cast pump.

**Structure Decision**: the existing layered layout: the decision in `MagicState::OnSlotPressed`, carried by the
`SlotPressAction` intent, executed by `SpellSystemController`.

## Complexity Tracking

No violations.
