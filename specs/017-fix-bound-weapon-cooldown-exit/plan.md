# Implementation Plan: Bound weapon stays summoned when its cooldown starts

**Branch**: `fix/bound-weapon-cooldown-exit` (from `main` `edb6acd`; feature dir `specs/017-fix-bound-weapon-cooldown-exit`) |
**Date**: 2026-12-08 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `specs/017-fix-bound-weapon-cooldown-exit/spec.md`

## Summary

With the "Spell cooldowns" patch on, the spec 012 hand rule ends a hand as soon as its spell is released with a
cooldown above 0. A bound weapon spell is released when the weapon is summoned, so in Press and in Hold without
auto-attack the slot ends right after the summon, and the restore takes the weapon away (R1). Separately, every slot is
cut by a 30 s safety timeout, so even a kept weapon would go after 30 s (R9).

Approach:

1. **The cooldown is unchanged** (R2): it still starts at the summon, and the slot cooldown of spec 015 still starts at
   the first release.
2. **Bound weapons skip the hand rule** (R3, R4): `ApplyCooldownHandRule` and the `pressActive` branch of
   `OnSpellFired` end nothing when the hand's session spell is a bound weapon (`DetectSpellType(...) ==
   SpellType::Bound`), and log it.
3. **No 30 s cut while the weapon is in hand** (R9, clarification option A): at the safety timeout, if a hand holds
   the weapon summoned by its session spell (`IsBoundWeaponHeld`, R11), the counter restarts instead of `ForceExit`.
4. **The dismissal ends the slot** (R10): the equip sink sees the slot's bound weapon unequipped and queues
   `NotifyBoundWeaponDismissed`; `MagicState::OnBoundWeaponDismissed` finishes the hand(s) that cast it, with guards
   against the setup drop and the exit's own restore; the slot then ends with the restore.
5. **Everything else stays** (R5, R6, R7): Cast and Concentration spells, two-spell slots, dual cast, Automatic and
   Hold with auto-attack, the attack button with the summoned weapon, sheathing.
6. **Docs** (R8): `.claude/CLAUDE.md`; the version is the one already in the working tree.

## Technical Context

**Language/Version**: C++23, MSVC (Visual Studio 2022+), `/W4 /permissive- /Zc:preprocessor`

**Primary Dependencies**: CommonLibSSE-NG (`SpellItem`, effect archetypes, `TESEquipEvent`, `GetEquippedObject`,
the SKSE task interface), spdlog. No new dependency.

**Storage**: N/A. No INI key, no persisted data, no file.

**Testing**: no automated harness (Constitution VI). Build checks plus the in-game cases of
[quickstart.md](quickstart.md).

**Target Platform**: Skyrim SE and AE, one SKSE DLL.

**Project Type**: SKSE plugin (desktop game mod).

**Performance Goals**: one spell type check per release with a cooldown; one equipped-object read per 30 s of an
active session (the timeout check); one task per unequip of a slot's bound weapon. No new per-frame work.

**Constraints**: main thread only (the sink defers to a task); no new state field or flag (Constitution II);
`release` and `debug` build with 0 warnings; values used only by debug logs are `[[maybe_unused]]` or inside
`#ifdef MAGIC_DEBUG_LOGGING`.

**Scale/Scope**: about 7 files changed: `MagicStatePump.cpp`, `State.h`, `SpellTypeDetector.h/.cpp`,
`EquipEventAdapter.cpp`, `SpellSystemController.h/.cpp`, plus `.claude/CLAUDE.md`.

## Constitution Check

*GATE: Must pass before Phase 0 research. Re-checked after Phase 1 design: still passing.*

| Principle | Check | Result |
| --- | --- | --- |
| I. Layered architecture | Decisions in `Domain/` (`MagicState`), reading spell data and the player's hands through shared helpers (`DetectSpellType`, `SummonsWeapon`); the inbound sink only forwards an event; the controller executes the exit result; no new game mutation in `Domain/` | Pass |
| II. Main-thread state machine | No new state field or flag; the sink queues a main-thread task; every new decision reads the session and the player's hands when it runs | Pass |
| III. Never strand the player | The slot keeps its exits (second press, hotkey release, sheathing, `ForceExit` paths) and gains one (the dismissal, R10). The timeout stays the fallback: it only skips while the weapon is in hand, so a missed dismissal still ends the slot within 30 s (R9). The restore brings the gear back | Pass |
| IV. Dual-cast sync | `PumpCastPhase`, `OnCasterInterrupt`, `SyntheticInput` untouched; `PumpAutomatic` only changes its timeout branch. The dismissal finishes both hands of a dual cast together, as the cooldown rule does; `OnSpellFired`'s skipped dual case dispatches nothing. Quickstart §4 and §6 run dual-cast cases | Pass |
| V. Opt-in and compatibility | The hand rule change is inside the opt-in `spellCooldownsPatch`. The timeout exemption and the dismissal exit apply always: they change the plugin's own limit, not a native cast, equip or input flow (R9), and are stated in FR-008 / SC-005; the baseline case is quickstart §5. No INI or persisted change | Pass |
| VI. Observable and verified | `[Cooldown]`, `[State]` and `[EquipSink]` lines for every new decision ([contracts/hand-rule.md §3](contracts/hand-rule.md#3-diagnostic-lines)); quickstart lists every case with its lines | Pass |
| Frame budget | No per-frame work added | Pass |

## Project Structure

### Documentation (this feature)

```text
specs/017-fix-bound-weapon-cooldown-exit/
├── spec.md
├── plan.md               # this file
├── research.md           # R1-R11
├── data-model.md         # no new state; the decisions' inputs and outcomes
├── quickstart.md         # in-game acceptance suite
├── contracts/
│   └── hand-rule.md      # hand rule, timeout, dismissal, log lines
├── checklists/
│   └── requirements.md
└── tasks.md              # /speckit-tasks
```

### Source Code (repository root)

```text
include/Shared/SpellTypeDetector.h       # + SummonsWeapon(spell, weaponID) (R11)
src/Shared/SpellTypeDetector.cpp         # SummonsWeapon
include/Domain/State.h                   # + IsBoundWeaponHeld() const, OnBoundWeaponDismissed(RE::FormID) (R9-R11)
src/Domain/MagicStatePump.cpp            # ApplyCooldownHandRule + OnSpellFired: bound weapon exception (R3, R4);
                                         #   PumpAutomatic timeout branch (R9); IsBoundWeaponHeld,
                                         #   OnBoundWeaponDismissed (R10, R11)
src/Adapters/Inbound/EquipEventAdapter.cpp  # unequip branch: slot's bound weapon -> task (R10)
include/Application/SpellSystemController.h # + NotifyBoundWeaponDismissed(RE::FormID) const (R10)
src/Application/SpellSystemController.cpp   # NotifyBoundWeaponDismissed -> HandleExitAllResult (R10)
.claude/CLAUDE.md                        # spell cooldowns, timeout, equip sink, logs, common tasks (R8)
```

Not changed: `OnSpellReleased`, `StartSpellCooldown`, `StartSlotCooldown`, the gate in `OnSlotPressed`,
`ShouldForceInterrupt`, the restore, the hand-button gate, `Config/`, persistence, `CMakeLists.txt` (R8).

**Structure Decision**: the existing layered layout: a domain decision per case, one inbound event forwarded through
the controller, one shared helper.

## Complexity Tracking

No violations.
