# Implementation Plan: Slot cooldown bonus for two-spell slots

**Branch**: `feat/two-spell-slot-cooldown` (from `main` 90cc162; feature dir `specs/015-two-spell-slot-cooldown`) |
**Date**: 2026-12-07 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `specs/015-two-spell-slot-cooldown/spec.md`

## Summary

With the spell cooldowns patch (spec 012) ON, a slot holding a spell in each hand (two different spells, or the same one dual cast, per the 2026-12-07
clarification) gets its own **slot cooldown**,
`max(a, b) + 50% × min(a, b)`, where `a` and `b` are the two spells' spec 012 cooldowns. It starts at the first
release from the slot, whatever the other hand does, and it belongs to the slot number, so reassigning the slot's
spells does not touch it. The per-spell cooldowns stay as they are.

Approach:

1. **Store** (R1): a second map in `SpellCooldowns`, keyed by slot, with `StartSlot`, `GetSlot` and `TickSlots`.
   `Clear`, `Empty` and `ClearCount` cover both maps, so every existing clear and the HUD clear guard apply as is.
2. **Formula** (R3): `TwoSpellSlotCooldownSecs(a, b)` in `Shared/SpellCooldownLimits.h`, no game types.
3. **Start** (R2, R4): `MagicState::OnSpellReleased` and `MagicState::FlushCooldownStream` call a new private
   `StartSlotCooldown(slot)` before their per-spell logic. It takes the activation's two spells (the session IDs when
   the session is on that slot, else the assignment) and resolves their cooldowns with `ResolveCooldown`.
4. **One reader** (R5): `SlotSpellCooldown(slot)` returns the cooldown that ends last among the slot entry and the
   slot's current spells, with a new `fromSlot` flag. The gate, the HUD ring and pulse, and the popup read it
   unchanged.
5. **Tick and clears** (R7): `UpdateSpellCooldowns` also calls `TickSlots`; the clear line counts slot entries.
6. **Logs** (contract §4) and **docs** (R10).

The spec 012 hand rule, the cast pipeline and the assignment code do not change (R6, R8).

## Technical Context

**Language/Version**: C++23, MSVC (Visual Studio 2022+), `/W4 /permissive-`

**Primary Dependencies**: CommonLibSSE-NG (`RE::SpellItem`, `TESForm::LookupByID`), spdlog. No new dependency.

**Storage**: N/A. No INI, strings or persistence change; slot cooldowns live in memory and are cleared on load.

**Testing**: no automated harness (Constitution VI). Build checks plus the in-game cases of
[quickstart.md](quickstart.md). The formula is a pure function, ready for a unit test if a harness appears.

**Target Platform**: Skyrim SE and AE, one SKSE DLL.

**Project Type**: SKSE plugin (desktop game mod).

**Performance Goals**: per frame, `SlotSpellCooldown` adds one hash lookup per visible slot; `TickSlots` walks at most
64 entries. No file I/O and no allocation per frame beyond the existing `Tick` pattern.

**Constraints**: main thread only (Constitution II); `release` and `debug` build with 0 warnings; values used only by
debug logs are `[[maybe_unused]]` or inside `#ifdef MAGIC_DEBUG_LOGGING`.

**Scale/Scope**: up to `kMaxSlots = 64` slot entries. Eight files changed, no file added.

## Constitution Check

*GATE: Must pass before Phase 0 research. Re-checked after Phase 1 design: still passing.*

| Principle | Check | Result |
| --- | --- | --- |
| I. Layered architecture | The decision is in `Domain/` (`MagicState`, `SpellCooldowns`); `Application/` only ticks and clears; `UI/` only reads the store for one log line; no game write anywhere; config read through `MagicConfigAdapter` (`ResolveCooldown`) | Pass |
| II. Main-thread state machine | New state lives in the spec 012 store, not in session structs, because it must outlive the session; it is cleared on every existing clear path; nothing new survives into the next session by accident | Pass |
| III. Never strand the player | A refused press changes no gear and opens no session; no new wait state | Pass |
| IV. Dual-cast sync | No change to `PumpAutomatic`, `PumpCastPhase`, `OnCasterInterrupt` or `SyntheticInput`; a dual-cast slot only gets a slot cooldown, its cast is unchanged (quickstart §2b checks it) | Pass |
| V. Opt-in and compatibility | Only active with the existing `spellCooldownsPatch` (default OFF); with it OFF nothing starts (quickstart §5); no INI or persisted format change | Pass |
| VI. Observable and verified | Four new and two changed `[Cooldown]` lines (contract §4); quickstart lists every case with its log lines; the formula has no `RE::` type | Pass |

## Project Structure

### Documentation (this feature)

```text
specs/015-two-spell-slot-cooldown/
├── spec.md
├── plan.md              # this file
├── research.md          # R1-R10
├── data-model.md        # store map, info flag, formula
├── quickstart.md        # in-game acceptance suite
├── contracts/
│   └── slot-cooldown.md # start rule, blocking rule, logs
├── checklists/
│   └── requirements.md
└── tasks.md             # /speckit-tasks
```

### Source Code (repository root)

```text
include/Shared/SpellCooldownLimits.h      # + kTwoSpellSlotBonusFraction, TwoSpellSlotCooldownSecs (R3)
include/Domain/SpellCooldowns.h           # + SlotCooldownEntry, EndedSlotCooldown, _slots, StartSlot/GetSlot/TickSlots;
                                          #   SlotSpellCooldownInfo::fromSlot (R1, R5)
src/Domain/SpellCooldowns.cpp             # slot map; Clear/Empty over both maps (R1, R7)
include/Domain/State.h                    # + private StartSlotCooldown(int slot) (R2)
src/Domain/MagicStatePump.cpp             # OnSpellReleased, FlushCooldownStream -> StartSlotCooldown; SlotSpellCooldown reads the slot entry (R2, R5)
src/Domain/MagicStateSlot.cpp             # gate log: slot cooldown vs spell (contract §4)
src/Application/SpellSystemController.cpp # UpdateSpellCooldowns -> TickSlots + "slot end"; cleared line (R7)
src/UI/HudFrameLogic.cpp                  # "spells changed -> slot cooldown kept" (R6)
.claude/CLAUDE.md                         # Spell cooldowns section (R10)
```

Not changed: `HudController.cpp`, `Popupdrawer.cpp` (they read `SlotSpellCooldown` through `HudView`),
`ApplyCooldownHandRule`, the cast pipeline, `Config/`, persistence.

**Structure Decision**: the existing layered layout; the feature extends the spec 012 store and its one reader.

## Complexity Tracking

No violations.
