# Implementation Plan: Separate cooldowns per shout

**Branch**: `feat/separate-shout-cooldowns` | **Date**: 2026-12-07 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `specs/013-separate-shout-cooldowns/spec.md`

## Summary

A new opt-in patch gives each player shout its own cooldown, for shouts used from slots and with the game's shout key
alike. Off, the game keeps its single timer.

**Approach** (research R1): the plugin keeps one running cooldown per shout. Each frame it writes into the game's
single voice recovery timer the remaining time of the shout in the voice slot. The game then judges every shout by
that shout's own time, with its own check, refusal sound and meter. There is no new hook and no new address.

1. **Detection** (R2): a rise of the game's timer above what the plugin wrote is a shout use. The shout is
   `high->currentShout` (else the voice slot), and the length is the game's own value (words × Shout Recovery).
2. **The clock** (R3): the frame delta while the game is not paused, as for spell cooldowns.
3. **The write** (R4): every frame at the end of `OnFrame`, and at once after each plugin equip or restore of the voice
   slot. With a power or nothing in the voice slot, it writes the "game-equivalent" time (what the single timer would
   hold), so powers are untouched.
4. **The gate** (R5): `OnSlotPressed` ignores a press on a shout slot whose shout is on cooldown, in every mode, at
   the same place as the spell gate. The old voice-timer early exit is skipped while the patch is effective.
5. **The look** (R6): shout slots take their HUD cooldown from the new store. `SlotCooldownTracker` skips its shout
   path (its power path stays). The popup shows a shout slot's cooldown through a new `SlotView::onShoutCooldown`
   flag, so power slots look as today.
6. **Edges** (R7): load and new game clear the store and seed it from the game's timer, giving it to the shout that
   started it (`currentShout`, else the voice slot). Turning the patch on seeds the same way; turning it off writes the
   game-equivalent time back.
7. **Coexistence** (R8): if a known per-shout cooldown DLL is loaded, the patch stays off, with an always-on warning
   and a greyed toggle.

## Technical Context

**Language/Version**: C++23, MSVC (Visual Studio 2022+), `/W4 /permissive- /Zc:preprocessor`, CMake presets with
Ninja.

**Primary Dependencies**:
- **CommonLibSSE-NG** (`extern/CommonLibVR-ng`):
  - `HighProcessData::voiceRecoveryTime`, `currentShout` and `currentShoutVariation`, through
    `Actor::GetActorRuntimeData().currentProcess->high`;
  - `Actor::GetVoiceRecoveryTime`;
  - `TESShout::variations`;
  - `ActorValue::kShoutRecoveryMult`;
  - `UI::GameIsPaused`.
- **Win32 `GetModuleHandleW`**, for the conflict check.
- **SKSE Menu Framework** (`ImGuiMCP::`), for the Patches tab.
- **SimpleIni**, through `MagicConfig`.

No new dependency.

**Storage**:
- **`IntegratedMagic.ini`**: one new key, `[Patches] SeparateShoutCooldownsPatch`.
- **Not saved**: the running shout cooldowns (R7).
- **Unchanged**: `SpellSettingsDB`, `SaveSpellDB`, `styles.ini`.

**Testing**: no automated harness. Both presets build with 0 warnings, then in-game validation following
[quickstart.md](quickstart.md). `Domain/ShoutCooldowns` carries no `RE::` type, so a future harness can cover it.

**Target Platform**: Windows x64, Skyrim SE / AE (one DLL). The game function used (`GetVoiceRecoveryTime`) is
already mapped by CommonLib with SE and AE IDs. The written field is a CommonLib struct member with one layout.

**Project Type**: SKSE plugin (`IntegratedMagic.dll`).

**Performance Goals**:
- **Each frame, patch effective**: one field read, one tick over the running shout cooldowns (a few at most), one
  field write when the value changes, and one map lookup per shout slot for the HUD.
- **Patch off**: one flag read.
- **At `kDataLoaded`**: a few `GetModuleHandleW` calls.

**Constraints**:
- **Main thread only**: `PollInputDevicesHook` → `SpellSystemController::OnFrame` / `HudController::OnFrame`, and the
  SKSE messages and `TESLoadGameEvent`. No lock is needed.
- **Order inside `OnFrame`** (R1, R4):
  1. `UpdateShoutCooldowns` (edges, seed, detect, tick), next to `UpdateSpellCooldowns`;
  2. `ConsumeInputExitRequests`, then `DispatchSlotEvents`, which reads the store for the gate and writes at once after
     a plugin equip;
  3. the rest of `OnFrame`;
  4. `WriteVoiceTimer` last.
  All of this runs before the frame's events reach the game.
- **The cast flow**: `PumpAutomatic`, `PumpCastPhase`, `OnCasterInterrupt`, `SyntheticInput` and the shout dispatch
  are unchanged.
- **Patch off**: every new path returns before any read or write (FR-001).

**Scale/Scope**: about 15 files.
- **New**:
  - `Domain/ShoutCooldowns` (`.h` / `.cpp`);
  - `Adapters/Outbound/VoiceTimer` (`.h` / `.cpp`).
- **Edited**:
  - the config: `Config.h/.cpp`, `PatchSettings.h`, `ConfigAdapter` (`.h` / `.cpp`);
  - the domain: `State.h`, `MagicStateSlot.cpp` (gate), `MagicStatePump.cpp` (`SlotShoutCooldown`),
    `SlotCooldownTracker` (skip the shout path);
  - the controllers: `SpellSystemController`, `HudController`;
  - the UI: `HudView.h`, `Popupdrawer.cpp`, `MENU.cpp`;
  - the start-up: `plugin.cpp` (conflict check, clears);
  - the files: the strings file and `CLAUDE.md`. New `.cpp` files are picked up by `cmake/sourcelist.cmake`
    (`collect_project_files`), so the build files are not edited.

## Constitution Check

*GATE: Must pass before Phase 0 research. Re-check after Phase 1 design.*

| Principle | Status | Notes |
|---|---|---|
| I. Layered Architecture | PASS | The store is Domain, with no game type. The gate and `SlotShoutCooldown` are Domain reads of it. Reading and writing the game's timer is an Outbound adapter (`VoiceTimer`), called only by `SpellSystemController` (Application). The domain never writes game state. Config goes through the `IPatchSettings` port (`SeparateShoutCooldowns()`, `ShoutCooldownsActive()`, `ShoutCooldownConflict()`) with `Config.h`, the port and `ConfigAdapter.cpp` in the same change; only `plugin.cpp`, the composition root, calls the adapter-only setter `SetShoutCooldownConflict`. The UI only reads the `HudView` and the port. |
| II. Main-Thread State Machine | PASS | Every call runs on the main thread. No session state is added: the store and the sync state describe the game's timer, not an activation, like `SpellCooldowns` and `SlotCooldownTracker`. They are reset on load, new game and patch off. The gate returns before any `_inSlotSetup` work. New state and invariants go to `CLAUDE.md`. |
| III. Never Strand the Player | PASS | A refused press changes nothing. No new wait state, no new synthetic input. The plugin only changes a timer value, which the game already counts down. Turning the patch off hands the game a value no longer than the longest running cooldown (R7). |
| IV. Dual-Cast Sync | PASS | `PumpAutomatic`, `PumpCastPhase`, `OnCasterInterrupt` and `SyntheticInput` are not changed. The quickstart keeps one dual-cast regression case (§1.4). |
| V. Opt-In & Backward Compatibility | PASS | A patch flag, default `false`, in the Patches tab. With it off, nothing reads or writes the timer and every existing path (the early exit, `SlotCooldownTracker`, the popup) is as today. One new INI key only. Persisted formats are untouched. Coexistence: known per-shout cooldown mods are detected and the patch stands aside (R8), never assuming they are absent. |
| VI. Observable & Verified In-Game | PLANNED | `[Cooldown] shout ...` debug lines for each start, end, refusal, write target change, seed, clear and off edge. One always-on warning for a conflict. The quickstart lists every case with its log lines. |
| Technical Constraints | PASS | No new hook, no new address, no hook space. No file I/O. Per-frame work bounded (above). |
| Merge gates | PLANNED | 0 warnings on both presets, quickstart §1–§9 on the debug build (baseline §1 included), `CLAUDE.md` updated, and the conflict list complete (the TISC and Remake DLL names from task T002, research R8). |

**Post-design re-check (after Phase 1)**: PASS.
- **What the contract adds**: one INI key, one menu toggle with a conflict line, three strings, the `[Cooldown]
  shout` log lines, and the interfaces in [shout-cooldown-behavior.md](contracts/shout-cooldown-behavior.md) §6.
- **The one game mutation**: the voice timer write, through the adapter, from the controller.
- **Open points**: three need the game to answer them, and each has a fallback that stays inside the constitution:
  - the save behavior of the timer (R7, quickstart §6.1);
  - the meter's fill (R9, §5.3);
  - Slow Time's clock (R3, §4.3).
  The equip hook fallback of R1 (§3.4) would add hooks: it would bump `kCallHookCount` per the hook space policy and
  be recorded here.

## Project Structure

### Documentation (this feature)

```text
specs/013-separate-shout-cooldowns/
├── spec.md
├── plan.md                  # This file
├── research.md              # R1–R10
├── data-model.md
├── quickstart.md            # §0–§9, the acceptance suite
├── contracts/
│   └── shout-cooldown-behavior.md
├── checklists/
│   └── requirements.md
└── tasks.md                 # /speckit-tasks (not created here)
```

### Source Code (repository root)

```text
include/
├── Adapters/Outbound/VoiceTimer.h          # NEW: read/write the player's voice timer, current shout, voice form
├── Config/Config.h                         # + separateShoutCooldownsPatch
├── Config/ConfigAdapter.h                  # implements the 3 port functions; + SetShoutCooldownConflict (adapter only)
├── Config/Ports/PatchSettings.h            # + SeparateShoutCooldowns(), ShoutCooldownsActive(), ShoutCooldownConflict()
├── Domain/ShoutCooldowns.h                 # NEW: per-shout store (no RE:: types)
├── Domain/State.h                          # + SlotShoutCooldown(slot)
├── Domain/SlotCooldownTracker.h            # Update() told whether to skip the shout path
├── UI/HudView.h                            # + SlotView::onShoutCooldown
└── Application/SpellSystemController.h     # + ShoutSyncReason, UpdateShoutCooldowns, WriteVoiceTimer, ClearShoutCooldowns
src/
├── Adapters/Outbound/VoiceTimer.cpp        # NEW
├── Domain/ShoutCooldowns.cpp               # NEW
├── Domain/MagicStateSlot.cpp               # shout gate; old early exit only while the patch is not effective
├── Domain/MagicStatePump.cpp               # SlotShoutCooldown
├── Domain/SlotCooldownTracker.cpp          # skip shout path while effective
├── Application/SpellSystemController.cpp   # sync, immediate writes after plugin voice equips, clears
├── Application/HudController.cpp           # shout slot fill + pulse from the store
├── Config/Config.cpp, ConfigAdapter.cpp    # INI key, effective flag
├── UI/MENU.cpp                             # toggle + conflict warning
├── UI/Popupdrawer.cpp                      # also show a shout slot's cooldown (onShoutCooldown)
└── plugin.cpp                              # conflict check at kDataLoaded; clears at kPostLoadGame / kNewGame
SKSE/Plugins/IntegratedMagic_Strings.txt    # 3 keys
.claude/CLAUDE.md                           # new section, hooks unchanged, new invariants
```

**Structure Decision**: the existing single-project layout. The new code follows the spec 012 pattern: a Domain store,
an Application frame step and a controller clear. Game access is in a new Outbound adapter.

## Complexity Tracking

No violation to justify.
