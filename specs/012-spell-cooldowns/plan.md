# Implementation Plan: Cooldowns for spells cast from slots

**Branch**: `feat/spell-cooldowns` | **Date**: 2026-12-07 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `specs/012-spell-cooldowns/spec.md`

## Summary

A new opt-in patch makes a spell cast from a slot unusable from slots for a time after it is released. The time comes
from a per-spell file when the spell is listed, or else from a table of cast type × level in the SKSE menu. The HUD
shows the shout and power cooldown look on spell slots.

**Approach**:
1. **The release** (R1, R2):
   - **Fire-and-forget spells** (Cast, Bound weapon): released at `StartCastImpl`, which the existing
     `MagicCasterStartCastHook` already reports.
   - **Concentration spells**: watched from that call until the hand's caster stops streaming. The watch lives in the
     hand's `HandMode`. Every path that ends or resets the hand flushes it, starting the cooldown at once, so it never
     outlives the session (Constitution II).
2. **Which releases count** (R4): only the active slot session's spell in that hand. `MagicState::OnSpellReleased`
   starts the cooldown. In Hold without auto-attack and in Press, it then ends the hand through the spec 005 exit
   (`FinishAndFinalize`), both hands together in dual cast. Automatic and Hold with auto-attack already end after one
   cast and are not touched. A hand with a skipped charge still owed (Skip Channeling, Press with auto-attack) is
   ended in `OnSpellFired` instead, after the drain.
3. **The values** (R3, R5, R6):
   - **The flag and the table**: `[Patches] SpellCooldownsPatch` and `[SpellCooldowns]` (15 keys), through the
     `IPatchSettings` and new `ICooldownSettings` ports.
   - **The level**: the minimum skill of the spell's costliest effect.
   - **The file**: `IntegratedMagics/SpellCooldowns.txt`, `<plugin>|<local ID> = <seconds>`, read at `kDataLoaded`.
     Only an example ships.
4. **The store and the clock** (R7): `Domain/SpellCooldowns`, keyed by spell. It ticks in
   `SpellSystemController::OnFrame` while the game is not paused, and is cleared on load, new game and patch off.
5. **The gate** (R8): `OnSlotPressed` ignores a press on a slot with a spell on cooldown, after the "active slot
   pressed again" branch, so a Press session can still be turned off.
6. **The look** (R9): `HudController` fills the existing cooldown fields of spell slots from the store. With the
   patch on, the popup passes the cooldown to `DrawSlotVisual`, for every slot; with it off, the popup is unchanged.
7. **The menu** (R10): a checkbox and a 3 × 5 table in the Patches tab.

## Technical Context

**Language/Version**: C++23, MSVC (Visual Studio 2022+), `/W4 /permissive- /Zc:preprocessor`, CMake presets with
Ninja.

**Primary Dependencies**:
- **CommonLibSSE-NG** (`extern/CommonLibVR-ng`):
  - `MagicCaster` states and vfuncs;
  - `MagicItem::GetCostliestEffectItem`;
  - `EffectSetting::GetMinimumSkillLevel`;
  - `TESDataHandler::LookupForm`;
  - `UI::GameIsPaused`.
- **SKSE Menu Framework** (`ImGuiMCP::`), for the Patches tab.
- **SimpleIni**, through `MagicConfig`, for `IntegratedMagic.ini`.
- **ImGui 1.89.1**, for the HUD, with no change to its use.

No new dependency.

**Storage**:
- **`IntegratedMagic.ini`**: 16 new keys (`[Patches] SpellCooldownsPatch`, `[SpellCooldowns]` × 15).
- **The cooldown file**: a new optional file, read only.
- **Unchanged**: `SpellSettingsDB` (JSON), `SaveSpellDB` and `styles.ini`.
- **Not saved**: the running cooldowns.

**Testing**: no automated harness. Both presets build with 0 warnings, then in-game validation following
[quickstart.md](quickstart.md). Three parts carry no `RE::` type, so a future harness can cover them:
- `SpellCooldowns`;
- `SpellLevelFromMinimumSkill`;
- `ParseCooldownLine`.

**Target Platform**: Windows x64, Skyrim SE / AE (one DLL, Address Library). No new address; the one new read is a
vfunc already hooked.

**Project Type**: SKSE plugin (`IntegratedMagic.dll`).

**Performance Goals**:
- **Each frame, patch on**: one tick over the running cooldowns (a few dozen at most), up to two caster reads for
  the stream watches (only while a session has one), and one cooldown lookup per HUD slot (≤ 64 × 2 map finds).
- **Patch off**: one flag read.
- **At `kDataLoaded`**: one file read, one `LookupForm` per line.

**Constraints**:
- **Main thread only**: `PollInputDevicesHook` → `SpellSystemController::OnFrame` / `HudController::OnFrame`, and the
  caster hook. No lock is needed (R7).
- **Per-frame rules** (Technical Constraints): no file I/O after `kDataLoaded`, no allocation per frame beyond map
  inserts on a cooldown start.
- **The cast flow**: `PumpAutomatic`, `PumpCastPhase`, `OnCasterInterrupt` and `SyntheticInput` are unchanged (R4).
  The new exit reuses `FinishAndFinalize`. `OnSpellFired` gets one addition, in its `pressActive` branch: the deferred
  hand rule for a skipped charge, after the drain (R4). `FinishHand` and the `HandMode` resets flush the stream watch
  (R2).
- **Patch off**: the code paths return before any change (FR-001).

**Scale/Scope**: about 20 files.
- **New**:
  - `Domain/SpellCooldowns`;
  - `Persistence/SpellCooldownFile`;
  - `Config/Ports/CooldownSettings.h`;
  - `Shared/SpellLevel.h`;
  - the example file.
- **Edited**:
  - the config: `Config.h/.cpp`, `ConfigAdapter`, `PatchSettings.h`;
  - the spell types: `SpellTypeDetector`;
  - the domain: `State.h`, `MagicStateSlot.cpp`, `MagicStatePump.cpp`, `MagicStateLifecycle.cpp`;
  - the controllers: `SpellSystemController`, `HudController`;
  - the UI: `Popupdrawer.cpp`, `MENU.cpp`;
  - the start-up: `plugin.cpp`;
  - the files: the strings file, the shipped INI, `CLAUDE.md`.

## Constitution Check

*GATE: Must pass before Phase 0 research. Re-check after Phase 1 design.*

| Principle | Status | Notes |
|---|---|---|
| I. Layered Architecture | PASS | Hook → `SpellSystemController` (Application) → `MagicState::OnSpellReleased` (Domain), which returns a `StateExitResult` the controller executes. The domain only writes its own `SpellCooldowns` store, no game state. Config through `IPatchSettings` and a new `ICooldownSettings` port, with `Config.h`, the port and `ConfigAdapter.cpp` in the same change. The UI only reads the `HudView`. The file lives in `Persistence/`, next to `SpellSettingsDB`. |
| II. Main-Thread State Machine | PASS | Every call runs on the main thread (R7). The one new session state, the concentration stream watch, is two fields in the existing `HandMode` (`cooldownStreamID`, `cooldownStreamSlot`). It is reset on every exit: `FinishHand` and every value reset of a `HandMode` go through one flush, which starts the pending cooldown and clears the fields (R2), so no watch survives into the next session. Load, new game and patch off drop the watches with no cooldown. The running cooldowns in `SpellCooldowns` are cooldown state, not session state, like `SlotCooldownTracker`. `OnSlotPressed` returns before `_inSlotSetup` work when refusing. New invariants go to `CLAUDE.md`. |
| III. Never Strand the Player | PASS | A refused press changes nothing. The hand rule ends a hand through the existing `FinishAndFinalize` exit, which restores the gear after the caster is idle or 0.7 s, and dispatches UP for any held synthetic attack (`FinishHand`). No new wait state: a stream watch never keeps a session alive, and the hand rule deferred to `OnSpellFired` only leaves a Press session as it is today (the second press still ends it). |
| IV. Dual-Cast Sync | PASS | `PumpAutomatic`, `PumpCastPhase`, `OnCasterInterrupt` and `SyntheticInput` are not changed. In dual cast the hand rule finishes both hands in the same call, so any UP goes out in pairs. The quickstart keeps the dual-cast cases (§1, §6.4). |
| V. Opt-In & Backward Compatibility | PASS | A patch flag, default `false`, in the Patches tab. With it off, every new path returns at once. New INI keys only; the default table (spec.md, Assumptions) only applies once the patch is on. `SpellSettingsDB` and `SaveSpellDB` formats untouched. The popup shows cooldowns (shouts and powers included) only with the patch on (R9), so with it off the HUD and the popup are as today. Skip Channeling keeps the vanilla cost: the hand rule waits for the drain (R4). |
| VI. Observable & Verified In-Game | PLANNED | `[Cooldown]` debug lines for each release, start, end, refusal, hand rule and clear. Always-on lines for the file summary and warnings. The quickstart lists every case with its log lines. |
| Technical Constraints | PASS | No new hook, no new address. File I/O only at `kDataLoaded`. Per-frame work bounded (above). |
| Merge gates | PLANNED | 0 warnings on both presets, quickstart §1–§10 on the debug build (with the baseline §1 and the dual-cast cases), `CLAUDE.md` updated. |

**Post-design re-check (after Phase 1)**: PASS. The two contracts add 16 INI keys, one file format, one settings
block, the `[Cooldown]` log lines and the interfaces in [cooldown-behavior.md](contracts/cooldown-behavior.md) §6.
Only `OnSpellReleased`, the deferred rule in `OnSpellFired` and the stream flush reach the session, through the
existing exit. `spec.md` FR-014 says the popup shows shout and power cooldowns with the patch on (R9).

**Re-check after `/speckit-analyze`** (2026-12-07): the first design kept the stream watches in `SpellCooldowns`,
outliving the session, which broke Principle II (finding C1). They now live in `HandMode` and are flushed on every
exit (R2). The same pass deferred the hand rule for a skipped charge (U1, R4) and gated the popup on the patch (I1,
R9). PASS.

## Project Structure

### Documentation (this feature)

```text
specs/012-spell-cooldowns/
├── spec.md
├── plan.md                  # This file
├── research.md              # R1–R10
├── data-model.md            # Settings, file entries, runtime store, slot view
├── quickstart.md            # In-game validation §0–§11
├── contracts/
│   ├── cooldown-behavior.md # INI keys, menu, behavior, hand rule, logs, interfaces
│   └── cooldown-file.md     # Path, line format, validation, warnings
├── checklists/
│   └── requirements.md
└── tasks.md                 # /speckit-tasks
```

### Source Code (repository root)

```text
include/Shared/SpellLevel.h                 # NEW: SpellLevel enum, SpellLevelFromMinimumSkill (pure)
include/Shared/SpellTypeDetector.h          # + DetectSpellLevel(const RE::MagicItem*)
src/Shared/SpellTypeDetector.cpp            # DetectSpellLevel (costliest effect's minimum skill)

include/Config/Config.h                     # spellCooldownsPatch, spellCooldownSecs[3][5], limits
src/Config/Config.cpp                       # Load/Save [Patches] SpellCooldownsPatch, [SpellCooldowns] x15
include/Config/Ports/PatchSettings.h        # + SpellCooldownsEnabled()
include/Config/Ports/CooldownSettings.h     # NEW: ICooldownSettings
include/Config/ConfigAdapter.h              # implements ICooldownSettings
src/Config/ConfigAdapter.cpp                # SpellCooldownsEnabled(), SpellCooldownSecs(), ResolveCooldown()

include/Persistence/SpellCooldownFile.h     # NEW: SpellCooldownFile, ParseCooldownLine
src/Persistence/SpellCooldownFile.cpp       # read at kDataLoaded, LookupForm, warnings, summary

include/Domain/SpellCooldowns.h             # NEW: running cooldowns, clear count (no RE::)
src/Domain/SpellCooldowns.cpp
include/Domain/State.h                      # HandMode stream watch fields, ResetHandMode, OnSpellReleased,
                                            # AttributeRelease, stream API, SlotSpellCooldown(+Info)
src/Domain/MagicStatePump.cpp               # OnSpellReleased + hand rule (FinishAndFinalize, dual pair);
                                            # OnSpellFired: deferred rule after the drain; stream end
src/Domain/MagicStateSlot.cpp               # OnSlotPressed: cooldown gate; FinishHand / resets flush the watch
src/Domain/MagicStateLifecycle.cpp          # HandMode resets through ResetHandMode

include/Application/SpellSystemController.h
src/Application/SpellSystemController.cpp   # OnCastStarted -> release / stream start; OnFrame: tick, streams,
                                            # patch-off clear; ClearSpellCooldowns(reason)
src/Application/HudController.cpp           # spell slot cooldown view + justFinished edge (no pulse on clear)
src/UI/Popupdrawer.cpp                      # pass cooldown to DrawSlotVisual (patch on only)
src/UI/MENU.cpp                             # Patches: checkbox, table, hint
src/plugin.cpp                              # kDataLoaded: SpellCooldownFile::Load; kPostLoadGame, kNewGame: clear

SKSE/Plugins/IntegratedMagic.ini            # the 16 keys with defaults
SKSE/Plugins/IntegratedMagic_Strings.txt    # Item_SpellCooldowns, Tooltip_SpellCooldowns, SpellLevel_*, Hint_*
SKSE/Plugins/IntegratedMagics/SpellCooldowns.example.txt   # NEW, comments only
.claude/CLAUDE.md                           # spell cooldowns section, invariants, common tasks row
```

New `.cpp` files are picked up by the `GLOB_RECURSE` in `cmake/CollectFiles.cmake` (a CMake reconfigure is enough).

**Structure Decision**: the existing layers. The store sits in `Domain/` next to `SlotCooldownTracker`, the file
next to `SpellSettingsDB` in `Persistence/`, and the release flows through `SpellSystemController`, the path the
caster hooks already use.

## Complexity Tracking

No violation to justify.
