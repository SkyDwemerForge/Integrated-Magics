# Implementation Plan: Bring the personal fork's features and fixes into the mod

**Branch**: `feat/fork-features-merge` (from `main` `cc9340a`; feature dir `specs/022-merge-fork-features`; the fork is the
read-only remote `fork`, `fork/main` at `1fb99fd`) | **Date**: 2026-12-18 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `specs/022-merge-fork-features/spec.md`

## Summary

Re-implement every feature and fix of the third-party fork (built on 1.5.1) on top of 1.7.2, using the fork as a
reference through the `fork` remote, in eight slices (research R1): M4/M5 keycaps, range modifiers, the weapon-drawn
patch, HUD extras, custom spell icons, presets, stance auto-switch, opt-in Chinese support. Nothing of the fork's older
cast flow is taken.

Approach:

1. **M4/M5** (R2): blank keycap index 259 → 300; M4/M5 keycaps read from Wheeler's `key/`, shipped by the package at
   `SKSE/Plugins/wheeler/resources/key/`; text fallback for any key without an image.
2. **Modifiers** (R3-R5): up to 4 `ModifierBinding` per device replace the "modifier position"; the hotkey cache holds
   **effective combos** (own keys + gating modifiers) plus a per-slot freeze list, so the five existing input stages stay
   unchanged. One-time INI migration keeps every 1.7.2 setup identical. The fork's confirm-based menu is ported.
3. **Weapon-drawn patch** (R6): opt-in flag; `InputController` gates slot input while sheathed, so keys reach the game.
4. **HUD extras** (R7): X/Y spacing, popup "Follow", opt-in 2×2 two-spell grid, lock mark using the spec 018 test.
5. **Custom icons** (R8): `SpellSettings::icon` (format v4), step 0 of `FindFormIcon`, image UVs, CSV index at
   `kDataLoaded` and lazy DDS loading through `IconDecodeWorker`, a new Icons tab.
6. **Presets and auto-switch** (R9): `PresetDB` (files) and `Application::PresetController` (applies on the frame
   path, ends an active slot first for manual imports, never auto-switches during a session), in-memory auto-switch
   index, HUD-like preview.
7. **Chinese** (R10): pinyin search, new strings in English, optional Chinese strings file, CJK font settings untouched
   by default, FuturaStd fallback for a missing font.
8. **Docs and version** (R12): `.claude/CLAUDE.md`, `README.md` (credit), version 1.8.0.

## Technical Context

**Language/Version**: C++23, MSVC (Visual Studio 2022+), `/W4 /permissive- /Zc:preprocessor`

**Primary Dependencies**: CommonLibSSE-NG, ImGui 1.89.1 (HUD) and SKSE Menu Framework (`ImGuiMCP`, settings page),
nlohmann-json, SimpleIni, nanosvg, D3D11, spdlog. No new dependency: DDS headers are parsed by hand (as the fork does).

**Storage**: `IntegratedMagic.ini` (new `[Modifier]` keys with migration, one patch key), `styles.ini` (3 keys + one
layout value), `IntegratedMagic_Spells.json` v3 → v4, new `IntegratedMagics/Presets/*.json`, `SaveSpells.json`
(written on preset import). Formats: [contracts/config-files.md](contracts/config-files.md).

**Testing**: no automated harness (constitution VI). Build checks plus the in-game cases of [quickstart.md](quickstart.md),
one section per slice. The modifier rules ([contracts/input-gating.md](contracts/input-gating.md)) stay free of `RE::`.

**Target Platform**: Skyrim SE and AE, one SKSE DLL.

**Project Type**: SKSE plugin (desktop game mod).

**Performance Goals**: no new per-frame file I/O; icon choices resolved from a cache rebuilt on change; atlases indexed
at `kDataLoaded` (CSV text only) and uploaded lazily, at most `kMaxIconUploadsPerFrame` per frame; stance sampled every
0.5 s from in-memory presets. Start-up at most 1 s longer with 37 atlases (SC-007).

**Constraints**: textures created on the main thread only; `IconDecodeWorker` touches no `RE::`, D3D or `MagicState`;
the SKSE menu pair rule (spec 006); values used only by debug logs `[[maybe_unused]]`; both presets 0 warnings; English
identifiers, comments and logs (the pinyin table is data).

**Scale/Scope**: about 30 source files changed and 10 added (see Project Structure), 2 SVG assets, 1 tool script, the
shipped INI and strings file, 1 optional strings file. `MENU.cpp` grows the most (Controls tab modifiers, Icons tab,
Presets tab, preview).

## Constitution Check

*GATE: Must pass before Phase 0 research. Re-checked after Phase 1 design: still passing.*

| Principle | Check | Result |
| --- | --- | --- |
| I. Layered architecture | New options go through `Config.h` + Port + `ConfigAdapter` in the same slice (modifiers, weapon gate). Preset apply and auto-switch run in an Application controller; the menu only queues requests. The weapon state is read in `InputController` (Application), not in `Input/`. `UI/` reads `KnownForms` and persistence only; no `MagicState` mutation from UI | Pass |
| II. Main-thread state machine | `PresetController` runs in `SpellSystemController::OnFrame`; the only `MagicState` call is the existing `ForceExit` + `HandleForceExitResult`. No new `MagicState` state. DDS bytes read off-thread by `IconDecodeWorker` (no game types), textures on the main thread | Pass |
| III. Never strand the player | Manual import during a session ends it through `ForceExit` with the restore; auto-switch waits until no session and no pending restore (amended FR-022). Input gating only decides whether a slot starts; exits are unchanged | Pass |
| IV. Dual-cast sync | `PumpAutomatic`, `PumpCastPhase`, `OnCasterInterrupt`, `SyntheticInput` untouched (quickstart §0.2 checks it); dual-cast smoke case in quickstart §11.1 | Pass |
| V. Opt-in and compatibility | Weapon gate is a patch flag, default off. Modifier keys: old keys still read and migrated once to an identical setup (R4, quickstart §2). `SpellSettings` v4 additive. New style keys default to today's look; 2×2 grid and CJK opt-in. Presets and auto-switch do nothing until the player creates them. M4/M5 files only add names Wheeler lacks | Pass |
| VI. Observable and verified | Debug lines for gating, migration (always on), weapon gate, icons, presets, auto-switch; quickstart per slice with log lines; gating logic free of `RE::` | Pass |
| Frame budget | No file read on the frame path: the menu loads a preset on the Import click and queues the data, auto-switch uses the in-memory index, the theme is applied from text (`ApplyIniText`), the preview loads on open. Writes only when data changes (export, import, icon choice, auto-switch apply) | Pass, see Complexity Tracking for the import and auto-switch writes |
| Technical constraints | No new dependency; combos stay ≤ 3 bound keys per device; the cache's effective combo is wider (Complexity Tracking) | Pass, with justification |

## Project Structure

### Documentation (this feature)

```text
specs/022-merge-fork-features/
├── spec.md
├── plan.md               # this file
├── research.md           # R1-R12
├── data-model.md         # modifier binding, cache, HUD view, icons, presets, stance
├── quickstart.md         # in-game validation per slice
├── contracts/
│   ├── config-files.md   # INI, styles.ini, spell settings v4, preset format, package paths
│   └── input-gating.md   # effective combo, freeze, weapon gate, logs
├── checklists/
│   └── requirements.md
└── tasks.md              # /speckit-tasks
```

### Source Code (repository root)

```text
include/
├── Config/
│   ├── ModifierBinding.h          # new (S2)
│   ├── Limits.h                   # kMaxModifiers (S2)
│   ├── Config.h                   # modifiers, requireWeaponDrawnPatch (S2, S3)
│   ├── ConfigAdapter.h
│   ├── StyleConfig.h              # spacing X/Y, twoSpellGrid, Follow, IniPath() (S4)
│   └── Ports/InputBindings.h, Ports/PatchSettings.h
├── Input/
│   ├── HotkeyCacheStore.h         # Combo, effective combos, freeze lists (S2)
│   └── HotkeyMatcher.h            # Combo helpers, SlotComboDownGated (S2)
├── Application/
│   ├── InputController.h          # modifier state, weapon gate (S2, S3)
│   ├── PresetController.h         # new (S6, S7)
│   └── StanceDetector.h           # new (S7)
├── Persistence/
│   ├── PresetDB.h                 # new (S6)
│   ├── CurrentSave.h              # new (S6)
│   └── SpellSettingsDB.h          # icon API, v4 (S5)
├── Shared/
│   ├── SpellSettings.h            # icon (S5)
│   └── StanceType.h               # new, enum only (S7)
└── UI/
    ├── KeyBadge.h                 # new (S1), implemented in src/UI/KeyBadge.cpp
    ├── HudView.h                  # gating, modifierDown, per-form owned (S2, S4)
    ├── SlotLayout.h               # spacing X/Y (S4)
    ├── SlotAnimator.h             # per-slot modifier scale (S2)
    ├── TextureManager.h           # blank index, M4/M5, uv, choices, atlases (S1, S5)
    ├── IconDecodeWorker.h         # DDS byte jobs (S5)
    ├── PinyinInitials.h           # new (S8)
    └── SearchText.h               # new (S8)
src/
├── Config/Config.cpp, ConfigAdapter.cpp, StyleConfig.cpp
├── Input/HotkeyMatcher.cpp, ExclusiveTracker.cpp, QuickBindResolver.cpp
├── Application/InputController.cpp, HudController.cpp, SpellSystemController.cpp,
│   PresetController.cpp (new), StanceDetector.cpp (new)
├── Persistence/PresetDB.cpp (new), SpellSettingsDB.cpp
├── UI/HudFrameLogic.cpp, Slotdrawer.cpp, Popupdrawer.cpp, TextureManager.cpp, IconDecodeWorker.cpp,
│   FontLoader.cpp, HudManager.cpp (debug frame timing), MENU.cpp, KeyBadge.cpp (new)
└── plugin.cpp                     # CurrentSaveKey, IndexAtlases, PresetDB index at kDataLoaded
SKSE/Plugins/
├── IntegratedMagic.ini            # [Modifier] new keys
├── IntegratedMagic_Strings.txt    # new English keys
├── README.md                      # features, credit
└── wheeler/resources/key/M4_Key_Dark.svg, M5_Key_Dark.svg   # new
packaging/optional/chinese-simplified/SKSE/Plugins/IntegratedMagic_Strings.txt   # new, optional download
packaging/optional/chinese-simplified/README.md                                   # install notes
tools/gen_sidekey_svg.py           # from the fork
README.md, .claude/CLAUDE.md, CMakeLists.txt (1.8.0)
```

**Structure Decision**: single SKSE plugin, existing layered layout. New code goes into the layer the constitution
assigns: files and formats in `Persistence/`, effects and timing in `Application/`, pure rules in `Input/` and `Shared/`,
drawing in `UI/`.

### Reading the fork while implementing

```bash
git show fork/main:<path>                       # a fork file
git diff 8fc41d1 fork/main -- <path>            # what the fork changed there (ignore spec finding 2)
git show fork/main:assets/keyboard/M4_Key_Dark.svg > SKSE/Plugins/wheeler/resources/key/M4_Key_Dark.svg
```

Fork references per slice: S1 `13e6455`, `5502fff`, `aa1c2b3`; S2 `HotkeyMatcher.h` `SlotGated`, `MENU.cpp` modifier
functions, `9ceef1e`, `805b993`; S3 `ExclusiveTracker.cpp` `IsPlayerWeaponDrawn`; S4 `SlotLayout.h`, `Popupdrawer.cpp`,
`Slotdrawer.cpp` (2×2, `DrawLockedOverlay`); S5 `TextureManager.cpp` (`LoadDDS`, `ReloadAtlasIcons`, `GetCustomIcon`),
`MENU.cpp` (`DrawIconEditorTab`, `IconSelectButton`, `DrawMagnifyPopup`); S6/S7 `PresetDB.cpp`, `StanceType.h`,
`HudController.cpp`, `MENU.cpp` (`DrawPresetsTab`, preview); S8 `PinyinInitials.h`, `assets/strings/`.

## Complexity Tracking

| Violation | Why Needed | Simpler Alternative Rejected Because |
| --- | --- | --- |
| The package ships 2 key icons, narrowing spec 021 FR-008 | Wheeler has no M4/M5 keycaps; the user chose to ship them in Wheeler's `key/` path (Clarification Q1) | Text only: M4/M5 would never look like keys; the plugin's own folder: against spec 021 FR-007 |
| The input cache's combo type grows from 3 to 7 codes | Effective combos (own keys + up to 4 gating modifiers) let the five input stages run unchanged (R3) | Porting the fork's gating into each stage risks specs 004/005/008; capping at 3 forbids a modifier on a 3-key slot |
| Preset import (manual and auto-switch) writes `IntegratedMagic.ini`, `SaveSpells.json`, `IntegratedMagic_Spells.json` and, for a manual Full import, `styles.ini` from `SpellSystemController::OnFrame` | The imported slots must survive a quit without saving (FR-018), and the apply must run on the frame path after the active session has ended (FR-022, principle III) | Memory only: the next load would restore the old slots silently. Writing from the menu: it would apply while a session may still be active. Writes happen once per import or stance change, never per frame; nothing is read on the frame path |
| Atlas icons follow the tint but not saturation/brightness | Compressed DDS have no CPU pixels to re-grade | Decoding BC formats needs DirectXTex (new dependency) |
