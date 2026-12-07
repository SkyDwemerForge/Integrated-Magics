# Implementation Plan: Use icons made for Wheeler

**Branch**: `feat/wheeler-icon-compat` (from `main` `070983d`; feature dir `specs/016-wheeler-icon-compat`) |
**Date**: 2026-12-07 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `specs/016-wheeler-icon-compat/spec.md`

## Summary

Slots show a spell's, shout's or power's icon from, in order: the plugin's own `unique/` icons, the icons made for
Wheeler in `SKSE/Plugins/wheeler/resources/icons_custom/` (`FID_<plugin>_0X<local ID>.svg`), and the plugin's built-in
type icons. Always on, no setting.

Approach:

1. **Name parser** (R1): `ParseWheelerIconName`, a pure function with no game types, tolerant of case, leading zeros
   and `_` in plugin names.
2. **Index at `kDataLoaded`** (R2, R7): `TextureManager::IndexWheelerIcons()` lists the folder once, resolves each
   file to a runtime `FormID` through the loaded plugins and `LookupForm` (Wheeler's own semantics, ESL included), keeps
   spells and shouts only, first file per form in sorted order. No image is read.
3. **Decode on demand** (R3, R4, R9): the first lookup of an indexed form queues it; a detached worker thread reads
   and rasterizes the SVG at 256 px; `PumpIconUploads()` creates at most 4 textures per frame on the main thread.
   Until then the slot shows its built-in icon.
4. **One lookup order** (R5): `FindFormIcon` (unique stable → unique legacy → Wheeler) behind `GetSpellIcon` and
   `GetIconForForm`, so the HUD and the popup, hand and voice slots, all follow it.
5. **Color grading** (R6): new uploads are graded with the current settings; setting changes re-grade Wheeler icons.
6. **Prefetch** (R8): at `kPostLoadGame`, every assigned form is queued.
7. **Logs** (contract §4), **docs and version** (R10).

## Technical Context

**Language/Version**: C++23, MSVC (Visual Studio 2022+), `/W4 /permissive- /Zc:preprocessor`

**Primary Dependencies**: CommonLibSSE-NG (`TESDataHandler`, `TESFile`, `TESForm`), nanosvg / nanosvgrast (already
vendored in `extern/lib`), D3D11, ImGui, spdlog. No new dependency.

**Storage**: N/A. Reads SVG files from the data folder; nothing written, no INI key, no persisted data.

**Testing**: no automated harness (Constitution VI). Build checks plus the in-game cases of
[quickstart.md](quickstart.md). `ParseWheelerIconName` has no `RE::` type, ready for a unit test if a harness appears.

**Target Platform**: Skyrim SE and AE, one SKSE DLL.

**Project Type**: SKSE plugin (desktop game mod).

**Performance Goals**: index of 1,000 files in under 1 s at `kDataLoaded` (SC-003; expected a few ms). Per frame: one
hash lookup per drawn form; at most 4 texture creations (256×256) and their grading. No file I/O and no SVG work on the
main thread.

**Constraints**: textures created on the main thread only; the worker touches no `RE::`, D3D or `MagicState` state;
memory bounded by the forms shown (256 KB of texture + 256 KB of source pixels each); `release` and `debug` build with
0 warnings; values used only by debug logs are `[[maybe_unused]]` or inside `#ifdef MAGIC_DEBUG_LOGGING`.

**Scale/Scope**: packs of tens to thousands of files; at most a few hundred forms shown per session. About 7 files
changed, 5 added.

## Constitution Check

*GATE: Must pass before Phase 0 research. Re-checked after Phase 1 design: still passing.*

| Principle | Check | Result |
| --- | --- | --- |
| I. Layered architecture | All new code is in `UI/` (`TextureManager`, the parser, the worker); `plugin.cpp` only calls it at `kDataLoaded` / `kPostLoadGame`, as it calls `MENU::Register`; `HudController` pumps the uploads; no game write, no `MagicState` access | Pass |
| II. Main-thread state machine | The worker thread reads files and rasterizes only; it shares a mutex-guarded queue and result list with the main thread and never touches `MagicState`, `RE::` objects or D3D; no session state added | Pass |
| III. Never strand the player | No cast, equip or restore path changes; a missing or broken icon falls back to the built-in one | Pass |
| IV. Dual-cast sync | `PumpAutomatic`, `PumpCastPhase`, `OnCasterInterrupt`, `SyntheticInput` untouched; no dual-cast case needed (stated in quickstart) | Pass |
| V. Opt-in and compatibility | The feature changes no native cast, equip or input flow, so it is not a patch flag (spec Assumptions). Baseline: with no Wheeler folder, icons and logs are as before (quickstart §6). No INI or persisted change. Coexists with Wheeler: reads its folder, never writes it | Pass |
| VI. Observable and verified | `[TextureManager]` lines for index, ignore reasons, queue, ready, failure and icon source (contract §4); quickstart lists every case with its lines; the parser is game-free | Pass |
| Frame budget | Folder listing at `kDataLoaded`; file reads and SVG work on the worker; per-frame uploads capped at 4 | Pass |

## Project Structure

### Documentation (this feature)

```text
specs/016-wheeler-icon-compat/
├── spec.md
├── plan.md               # this file
├── research.md           # R1-R10
├── data-model.md         # parser result, index, entry states, worker
├── quickstart.md         # in-game acceptance suite
├── contracts/
│   └── wheeler-icons.md  # file name, order, lifetime, logs
├── checklists/
│   └── requirements.md
└── tasks.md              # /speckit-tasks
```

### Source Code (repository root)

```text
include/UI/WheelerIconName.h       # NEW: WheelerIconName, ParseWheelerIconName (pure) (R1)
src/UI/WheelerIconName.cpp         # NEW
include/UI/SvgDecode.h             # NEW: DecodedSvg, DecodeSvgFile (CPU half of LoadSVG, no RE::/D3D) (R3)
include/UI/IconDecodeWorker.h      # NEW: Request/Result, Submit, Take (R3, R9)
src/UI/IconDecodeWorker.cpp        # NEW: detached worker; mutex + condition variable in a never-freed heap object
include/UI/TextureManager.h        # + CreateTextureFromPixels (D3D half of LoadSVG), IndexWheelerIcons,
                                   #   RequestFormIcons, PumpIconUploads, FindFormIcon, wheeler_index_,
                                   #   wheeler_icons_, constants
src/UI/TextureManager.cpp          # DecodeSvgFile; LoadSVG = DecodeSvgFile + CreateTextureFromPixels; index;
                                   #   lookup order; uploads; grading (R2-R7)
src/Application/HudController.cpp  # RenderFrame -> TextureManager::PumpIconUploads() before DrawHudFrame (R3)
src/plugin.cpp                     # kDataLoaded -> IndexWheelerIcons(); kPostLoadGame -> RequestFormIcons(slots) (R2, R8)
.claude/CLAUDE.md                  # HUD / UI "Icon sources" + Common tasks row (R10)
CMakeLists.txt                     # VERSION 1.7.0 (R10)
```

Sources are collected by `GLOB_RECURSE` (`cmake/sourcelist.cmake`), so the new `.cpp` files need no CMake edit.

Not changed: `Slotdrawer.cpp`, `Popupdrawer.cpp` (they call `GetSpellIcon` / `GetIconForForm`), the `unique/` loader,
the built-in icons, `Config/`, persistence, the cast pipeline.

**Structure Decision**: the existing layered layout; the feature extends `TextureManager` in the UI layer, with two
small helpers beside it.

## Complexity Tracking

No violations. The one new mechanism, a background decode thread, is required by the frame budget (R3); the
alternatives are recorded there.
