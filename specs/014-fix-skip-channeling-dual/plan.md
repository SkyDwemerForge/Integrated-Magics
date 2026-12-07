# Implementation Plan: Fix Skip Channeling not applying to dual cast

**Branch**: `fix/skip-channeling-dual` (from `main`; feature dir `specs/014-fix-skip-channeling-dual`) |
**Date**: 2026-12-07 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `specs/014-fix-skip-channeling-dual/spec.md`

## Summary

With Skip Channeling ON, a dual cast (same spell in both hands, with the school's dual-cast perk) charges for the full
time. The user's log shows why (research R1). With the perk, the game charges the dual cast through **one** caster
(the left one in the log), and the other caster stays idle. Spec 002 forces the charge in dual cast only when **both**
hands are eligible in the same frame, so the skip never happens and nothing is logged.

The fix, in `PumpAutomatic`'s dual-cast decision, plus one condition in `OnSpellFired`:

1. **Keep the two-caster pairing** for the case where both casters charge.
2. **Add the one-caster case**. A dual-cast hand that is eligible, whose caster carries the game's `kDualCasting`
   flag, and whose partner caster is idle is forced alone (R2). Gate G1 confirms the flag in game, with a
   frame-count fallback.
3. **Charge the right cost**: the forced hand owes the skipped part of the whole dual cost, `cost × multiplier`, and
   the partner owes nothing. It is paid after the fire by `OnSpellFired`. Its guard now pays when **either** dual
   hand has `chargeSkipped`, because the fire event's hand comes from the animation tag and need not be the forced
   hand (R3, gate G2).
4. **Spend the skip once per attempt**: either hand's `chargeSkipped` blocks another dual-cast skip (R5). No new
   state.
5. **Add diagnostics**: `applied dual ... (one caster)` and `not applied dual ... reason=` (R7).
6. **Update the docs**: `.claude/CLAUDE.md` (R9).

DOWN, restart, release and finish of both hands do not change. Only the forced caster's charge completes earlier
(R4).

## Technical Context

**Language/Version**: C++23, MSVC (Visual Studio 2022+), `/W4 /permissive-`

**Primary Dependencies**: CommonLibSSE-NG (`RE::ActorMagicCaster::flags` / `Flags::kDualCasting`,
`RE::MagicCaster::State`, `castingTimer`, `currentSpellCost`), spdlog

**Storage**: N/A. No INI, strings or persistence changes.

**Testing**: no automated harness. `release` + `debug` builds, gates G1 and G2, and the in-game cases in
[quickstart.md](quickstart.md) (Constitution VI).

**Target Platform**: Windows x64, Skyrim SE / AE (one DLL, Address Library). No new address.

**Project Type**: SKSE plugin (`IntegratedMagic.dll`)

**Performance Goals**: only reads two caster fields per frame during a dual cast with the patch ON. Logs only when
the patch acts or the charge completes.

**Constraints**:

- Main thread only (II).
- Dual-cast hands DOWN, restart and fire together (IV).
- Patch OFF means no code path change (V).
- No game write in `Domain/` (I). The flags are read only.

**Scale/Scope**:

- `src/Domain/MagicStatePump.cpp`: the `PumpAutomatic` dual-skip block, one `not applied dual` line in
  `PumpCastPhase`, the `OnSpellFired` payment guard, and two small file-local helpers.
- `.claude/CLAUDE.md`.
- No header change expected. `PumpCastPhaseResult` and `PumpAutomaticResult` already carry what is needed.

All unknowns are resolved in [research.md](research.md). Two facts can only be measured in game, and they have gates
with defined fallbacks: the caster flag (G1) and the cost parity (G2).

## Constitution Check

*GATE: Must pass before Phase 0 research. Re-check after Phase 1 design.*

| Principle / gate | Assessment | Status |
| --- | --- | --- |
| **I. Layered architecture** | The decision stays in `Domain/` and reads caster state and flags, which Domain may read. The game write is still the existing intent → `MagicAction::ForceChargeComplete`, and the drain is still `MagicAction::DrainMagicka` after the fire. No new mutation in `Domain/`. | ✅ Pass |
| **II. Main-thread state machine** | No new state. `chargeSkipped` / `skipMagickaOwed` keep their existing reset points (data-model). Everything runs in `PumpAutomatic` on the main thread. `.claude/CLAUDE.md` is updated for the changed rule. | ✅ Pass |
| **III. Never strand the player** | No new wait state. A failure after the skip uses the existing path: both hands finish, no retry. Every DOWN keeps its UP (`FinishHand`). | ✅ Pass |
| **IV. Dual-cast sync (NON-NEGOTIABLE)** | DOWN, restart and release flows are untouched. The skip is forced on one hand only when that caster is the only one charging and carries the dual-cast flag, so one of two charging casters is never forced (R2, R4). The two-caster pairing is kept. [quickstart.md §5](quickstart.md) has the three required dual-cast cases. | ✅ Pass (gate run planned) |
| **V. Opt-in & compatibility** | Patch flag unchanged (default OFF). The whole block is under `SkipChanneling()`, so with the patch OFF nothing changes ([quickstart.md §8](quickstart.md), baseline). No INI, strings or persisted-format change. | ✅ Pass |
| **VI. Observable & verified** | Two new `[FLOW] SkipChanneling:` lines (contract §4). The quickstart lists every case with steps, the expected result and log lines, validated on the debug build. | ✅ Pass |
| **Tech constraints** | No new dependency or address. No allocation and no I/O per frame. | ✅ Pass |
| **Merge gates** | Both presets with 0 warnings. Quickstart §1–§8, including the IV cases (§5) and the OFF baseline (§8). The CLAUDE.md update. Version bump PATCH at release (fix). | ✅ Planned |

**Pre-design result**: PASS.

**Post-design re-check**:

- The design adds no field or intent. It adds one more branch in the existing dual-cast decision, one wider guard in
  `OnSpellFired`, and two log lines. The
  table above still holds.
- One risk to watch: forcing a hand alone in a dual cast depends on G1. If the flag is absent, the fallback still
  requires the partner to be idle for 2 frames, so Constitution IV holds either way.

**Result**: PASS.

## Project Structure

### Documentation (this feature)

```text
specs/014-fix-skip-channeling-dual/
├── spec.md
├── plan.md                         # This file
├── research.md                     # R1–R9
├── data-model.md                   # State used, decision table, transitions
├── quickstart.md                   # Gates G1, G2 and in-game cases
├── contracts/
│   └── skip-channeling-dual.md     # Supersedes spec 002 contract's dual-cast parts
├── checklists/
│   └── requirements.md
└── tasks.md                        # /speckit-tasks (not created here)
```

### Source Code (repository root)

```text
src/Domain/MagicStatePump.cpp       # PumpAutomatic dual-skip block (one-caster case, once-per-attempt guard,
                                    #   whole-cost owed, "applied dual (one caster)" line);
                                    # PumpCastPhase natural charge-complete in dual -> "not applied dual" line;
                                    # OnSpellFired: pay when either dual hand has chargeSkipped (R3);
                                    # file-local helpers: caster dual flag / caster idle
.claude/CLAUDE.md                   # Automatic mode -> SkipChanneling "Dual cast" and "Magicka" items
```

Unchanged and relied on: `include/Shared/PumpResults.h` (`chargeSkipEligible`, `forceChargeLeft/Right`),
`src/Application/SpellSystemController.cpp` (executes `forceCharge*`, drains `magickaToDrain`),
`src/Adapters/Outbound/MagicEquip.cpp` (`ForceChargeComplete`, `DrainMagicka`), `OnCasterInterrupt`,
`ApplyCooldownHandRule`.

**Structure Decision**: a single-file domain change. It follows the spec 002 design, where `PumpCastPhase` reports
eligibility and `PumpAutomatic` makes the dual-cast decision, and adds one case to that decision.

## Complexity Tracking

No violations. Nothing to justify.
