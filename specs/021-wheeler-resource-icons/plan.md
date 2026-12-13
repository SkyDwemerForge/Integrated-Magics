# Implementation Plan: Use Wheeler's resource icons instead of the plugin's own pack

**Branch**: `feat/wheeler-resource-icons` (from `main` `392158d`; feature dir `specs/021-wheeler-resource-icons`) |
**Date**: 2026-12-12 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `specs/021-wheeler-resource-icons/spec.md`

## Summary

The plugin stops shipping and reading its own type icons and button icons. Type icons come from
`SKSE/Plugins/wheeler/resources/icons/`, hotkey hints from `SKSE/Plugins/wheeler/resources/key/`. The per-form order of
spec 016 is kept (`unique/` → Wheeler `icons_custom/` → type icon), with Wheeler's `icon_default.svg` as a new last
fallback. Always on, no setting.

Approach:

1. **Paths** (R1): in `TextureManager`, `icon_dir_` points at Wheeler's `icons/`; the three button folders become one
   `key_icon_dir_` at Wheeler's `key/`. `unique/`, `ui/` and `icons_custom/` keep their paths.
2. **Type icons** (R2): names matched without regard to case; rasterized at a fixed 256 px; `icon_default.svg` loaded
   into `fallback_icon_` and used after `spell_default`; graded like the others.
3. **Hints** (R3): gamepad tables become index → candidate names; Xbox `RT` tries `XboxSeriesX_RT.svg`, then Wheeler's
   `XboxSeriesX_RTsvg.svg`. The loaders try every candidate before caching the empty sentinel.
4. **Missing resources** (R4): one always-on warning per missing Wheeler folder; debug lines for missing files and a
   load count (contract §3).
5. **Package** (R6): `git rm` the 128 pack files; `resources/fonts/` stays.
6. **Docs and version** (R7): README "Mod requirements" (Wheeler), `.claude/CLAUDE.md` icon section, version 1.9.0.

## Technical Context

**Language/Version**: C++23, MSVC (Visual Studio 2022+), `/W4 /permissive- /Zc:preprocessor`

**Primary Dependencies**: CommonLibSSE-NG, nanosvg / nanosvgrast (vendored), D3D11, ImGui, spdlog. No new code
dependency. New **runtime data** dependency: Wheeler's `resources/icons/` and `resources/key/` files (see Complexity
Tracking).

**Storage**: N/A. Reads SVG files from the data folder; nothing written; no INI key; no persisted data.

**Testing**: no automated harness (constitution VI). Build checks plus the in-game cases of
[quickstart.md](quickstart.md).

**Target Platform**: Skyrim SE and AE, one SKSE DLL.

**Project Type**: SKSE plugin (desktop game mod).

**Performance Goals**: `Init()` decodes at most 12 SVGs at 256 px (today 11 at 512 px). Hints unchanged (lazy, small).
No new per-frame work.

**Constraints**: textures created on the main thread only (unchanged: `Init()` and the lazy loaders run on the render
path); `release` and `debug` build with 0 warnings; values used only by debug logs are `[[maybe_unused]]` or inside
`#ifdef MAGIC_DEBUG_LOGGING`.

**Scale/Scope**: 2 source files changed (`include/UI/TextureManager.h`, `src/UI/TextureManager.cpp`), 128 data files
removed, `README.md`, `.claude/CLAUDE.md`, `CMakeLists.txt` (version).

## Constitution Check

*GATE: Must pass before Phase 0 research. Re-checked after Phase 1 design: still passing.*

| Principle | Check | Result |
| --- | --- | --- |
| I. Layered architecture | All changes in `UI/TextureManager`; no game write; no `MagicState` access; no config port touched | Pass |
| II. Main-thread state machine | No new thread; textures still created where they are today (render path); no session state | Pass |
| III. Never strand the player | No cast, equip or restore path changes; a missing image is only not drawn (R4) | Pass |
| IV. Dual-cast sync | `PumpAutomatic`, `PumpCastPhase`, `OnCasterInterrupt`, `SyntheticInput` untouched; no dual-cast case needed (stated in quickstart) | Pass |
| V. Opt-in and compatibility | Not a game-flow change, so no patch flag. No INI key renamed or removed; no persisted format change. Coexists with Wheeler: reads its folders, never writes them. **Visual regression for players without Wheeler** (no type icons, no hints): justified in Complexity Tracking | Pass, with justification |
| VI. Observable and verified | Always-on warning per missing folder; debug load count and missing-file lines (contract §3); quickstart lists every case with its lines | Pass |
| Frame budget | Less `Init()` work than today; no per-frame file I/O added | Pass |

## Project Structure

### Documentation (this feature)

```text
specs/021-wheeler-resource-icons/
├── spec.md
├── plan.md               # this file
├── research.md           # R1-R8
├── data-model.md         # folders, type icons, hint tables, form icon order
├── quickstart.md         # in-game validation
├── contracts/
│   └── icon-sources.md   # expected files in Wheeler's folders, logs, guarantees
├── checklists/
│   └── requirements.md
└── tasks.md              # /speckit-tasks
```

### Source Code (repository root)

```text
include/UI/TextureManager.h      # paths (icon_dir_, key_icon_dir_), kTypeIconPx, fallback_icon_,
                                 # lower-cased filename_map_, gamepad tables as candidate lists
src/UI/TextureManager.cpp        # Init (folder checks, case-insensitive match, 256 px, icon_default, report),
                                 # UpdateIconColorGrading (fallback_icon_), GetIcon (fallback chain),
                                 # LoadGamepadIconOnDemand / LoadKeyboardIconOnDemand (one folder, candidates, logs)
SKSE/Plugins/IntegratedMagics/resources/icons/*.svg     # removed (11)
SKSE/Plugins/IntegratedMagics/resources/buttons/**      # removed (117)
README.md                        # "Mod requirements": Wheeler
.claude/CLAUDE.md                # HUD / UI → icon sources (spec 021)
CMakeLists.txt                   # version 1.9.0
```

**Structure Decision**: single SKSE plugin project; the change stays inside the existing `UI/TextureManager` unit, which
is already the only reader of icon files.

## Complexity Tracking

| Violation | Why Needed | Simpler Alternative Rejected Because |
| --- | --- | --- |
| New runtime data dependency on Wheeler (`resources/icons/`, `resources/key/`) | The request removes the plugin's own pack; Wheeler's folders hold the same images (R2, R3) and let Wheeler icon overhauls restyle the HUD | Keeping the plugin's pack as a fallback contradicts the request and keeps the 128 files in the package (R1, R7) |
| Players updating without Wheeler lose type icons and hints (constitution V, "existing users keep working") | Same cause; only the look changes, slots and casting keep working | A setting to choose the source has nothing to choose once the pack is gone; the always-on warning (R4) and the README requirement make the cause visible |
