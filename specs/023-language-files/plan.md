# Implementation Plan: Language Files

**Branch**: `023-language-files` (feature dir `specs/023-language-files`; to be cut from `main` after spec 022 merges,
or stacked on `feat/fork-features-merge`) | **Date**: 2026-12-19 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `specs/023-language-files/spec.md`

## Summary

Replace the single `IntegratedMagic_Strings.txt` with one JSON file per language in
`SKSE/Plugins/IntegratedMagics/resources/languages/`, all read at `kDataLoaded`, chosen in the General tab and saved in
`IntegratedMagic.ini` `[General] Language`. Each file names itself and, optionally, a font. Ship `en.json`, `zh.json`
(spec 022 translation) and a new `pt.json`.

Approach (research):

1. **Strings** (R5, R6): `Strings` keeps every valid `LanguagePack` in memory; `Get(key, fallback)` reads the active one;
   `SetActive(id)` swaps it and bumps a version that text caches watch. The old file is no longer read (one warning).
2. **HUD font** (R2, R3, R7): `FontLoader::SetLanguageFont` reads the language's font at load, and on a switch asks
   `IconDecodeWorker` to read it in the background; glyph ranges come from the language's own text; `RebuildIfNeeded`
   rebuilds once the bytes are there.
3. **Page font** (R1): `DrawSettings` pushes the language's font through the framework's `PushFont(name)` (fonts the
   framework loads from `SKSE/Plugins/Fonts/`), pops it only if the font stack grew, and shows a plain-English notice
   when the page font lacks the language's characters.
4. **Setting** (R8): `MagicConfig::language`, `IHudSettings::Language()`, `SaveLanguage()` writes only that key.
5. **Content** (R4, R11): conversion script `tools/strings_to_language_json.py` (convert + `--check`), the three JSON
   files, the Chinese font named but not bundled, docs, version 1.9.0 (R12).

## Technical Context

**Language/Version**: C++23, MSVC (Visual Studio 2022+), `/W4 /permissive- /Zc:preprocessor`; Python 3 for the tool.

**Primary Dependencies**: CommonLibSSE-NG, ImGui 1.89.1 (HUD, `FontLoader`), SKSE Menu Framework 3 (`ImGuiMCP`, ImGui
1.90.8 inside it; `PushFont(name)`, `RenameSection`, `FontStack`, `ImFont_FindGlyphNoFallback`), nlohmann-json,
SimpleIni, spdlog. No new dependency.

**Storage**: `resources/languages/*.json` (read only, [contracts/language-file.md](contracts/language-file.md));
`IntegratedMagic.ini` one new key `[General] Language` (default `en`).

**Testing**: no automated harness (constitution VI); the tool's `--check` for the translations; in-game cases in
[quickstart.md](quickstart.md), §0 first (framework font name).

**Target Platform**: Skyrim SE and AE, one SKSE DLL.

**Project Type**: SKSE plugin (desktop game mod).

**Performance Goals**: start-up ≤ 100 ms more with 10 files (SC-004); no file I/O on the frame path; `Strings::Get`
stays a hash lookup; a switch costs one HUD atlas rebuild.

**Constraints**: SKSE menu pair rule (spec 006) for the font push; the spec 011 rebuild point and size guard; the
framework's atlas is never touched; values used only by debug logs `[[maybe_unused]]`; English identifiers and logs
(translations are data files).

**Scale/Scope**: about 6 source files changed (`Strings`, `FontLoader`, `MENU.cpp`, `Config.h` / `Config.cpp`,
`HudSettings.h` port + adapter, `plugin.cpp`), 1 tool, 3 data files (`en` 378 keys, `pt` 378, `zh` 2,622 of which 2,207 atlas icon names), docs. `pt.json` is the largest
single task (translation).

## Constitution Check

*GATE: Must pass before Phase 0 research. Re-checked after Phase 1 design: still passing.*

| Principle | Check | Result |
| --- | --- | --- |
| I. Layered architecture | New option through `Config.h` + `IHudSettings` + `MagicConfig` load/save in the same change. Strings and fonts stay in `UI/`; no `MagicState` access | Pass |
| II. Main-thread state machine | No `MagicState` change. `Strings` and `FontLoader` are used on the main (Present / menu) thread only; the switch runs in the menu callback | Pass |
| III. Never strand the player | No cast, equip or input path touched | Pass |
| IV. Dual-cast sync | `PumpAutomatic`, `PumpCastPhase`, `OnCasterInterrupt`, `SyntheticInput` untouched; no dual-cast case needed | Pass (n/a) |
| V. Opt-in and compatibility | New INI key with a safe default (`en` = today's English text). No INI key or persisted data removed. The old strings resource file is no longer read: decided by the user (Q2), with a warning and a conversion tool (Complexity Tracking) | Pass, with justification |
| VI. Observable and verified | `[Strings]` / `[HUD] FontLoader` / `[UI] page font` lines (debug) and always-on lines for every fallback; quickstart cases with log lines | Pass |
| Frame budget | Language files read at `kDataLoaded` only; the font file read synchronously only at `kDataLoaded` (a load event), and on a switch in the background by `IconDecodeWorker` (`RequestKind::FontFile`), so the menu click does no file I/O; the HUD rebuild happens at the existing spec 011 point; per-frame work is the same lookups plus one font-stack push | Pass |
| Coexistence | The page font is pushed and popped inside the mod's page only, checked by the font stack size; the framework's atlas and other pages are untouched | Pass |

## Project Structure

### Documentation (this feature)

```text
specs/023-language-files/
├── plan.md              # This file
├── research.md          # Phase 0: R1-R12
├── data-model.md        # Phase 1: LanguagePack, registry, config field, font state
├── quickstart.md        # Phase 1: in-game acceptance cases
├── contracts/
│   ├── language-file.md # file format, validation, logs, conversion script
│   └── menu-font.md     # HUD font chain, page font push, glyph notice
├── checklists/requirements.md
└── tasks.md             # Phase 2 (/speckit-tasks)
```

### Source Code (repository root)

```text
include/UI/Strings.h                 # LanguagePack view, LoadLanguages, SetActive, Languages(), Active(), Version()
src/UI/Strings.cpp                   # JSON loading, registry, fallback, old-file warning
include/UI/FontLoader.h              # SetLanguageFont
src/UI/FontLoader.cpp                # font chain, glyph ranges from text, rebuild trigger, OnFontBytes
include/UI/IconDecodeWorker.h        # RequestKind::FontFile
src/UI/IconDecodeWorker.cpp          # FontFile read (bytes only, like RawFile)
src/UI/TextureManager.cpp            # PumpIconUploads hands FontFile results to FontLoader::OnFontBytes
src/UI/MENU.cpp                      # General tab language combo + notice; DrawSettings page font push/pop;
                                     # AtlasIconLabel cache keyed by Strings::Version(); RenameSection on switch
include/Config/Config.h              # MagicConfig::language, SaveLanguage()
src/Config/Config.cpp                # [General] Language load/save, SaveLanguage
include/Config/Ports/HudSettings.h   # IHudSettings::Language()
src/Config/ConfigAdapter.cpp         # Language() (the adapter implements IHudSettings)
src/plugin.cpp                       # kDataLoaded: config before LoadLanguages, then SetLanguageFont
tools/strings_to_language_json.py    # convert + --check
SKSE/Plugins/IntegratedMagics/resources/languages/{en,pt,zh}.json   # new
SKSE/Plugins/IntegratedMagic_Strings.txt                             # removed
packaging/optional/chinese-simplified/                               # removed
SKSE/Plugins/IntegratedMagics/resources/languages/README.md          # how to add a language, the Chinese font
README.md, SKSE/Plugins/README.md, .claude/CLAUDE.md, CMakeLists.txt (1.9.0)
```

**Structure Decision**: the existing single-project layout; all runtime changes in `UI/` and `Config/`, as in spec 011
(fonts) and spec 022 (strings).

## Complexity Tracking

| Violation | Why Needed | Simpler Alternative Rejected Because |
| --- | --- | --- |
| The old `IntegratedMagic_Strings.txt` is no longer read (constitution V spirit: existing user files keep working) | The user chose one format (Q2 A); reading both means two loaders and an ambiguous "which wins" rule | Showing it as an extra language (Q2 B) or auto-converting it with a file write at start (Q2 C) were offered and declined. Mitigation: an always-on warning naming the file and the conversion script; it is a text resource, not an INI key or persisted save data |
