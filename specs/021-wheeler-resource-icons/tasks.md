---

description: "Task list for spec 021: use Wheeler's resource icons instead of the plugin's own pack"
---

# Tasks: Use Wheeler's resource icons instead of the plugin's own pack

**Input**: Design documents from `specs/021-wheeler-resource-icons/`

**Prerequisites**: [plan.md](plan.md), [spec.md](spec.md), [research.md](research.md), [data-model.md](data-model.md),
[contracts/icon-sources.md](contracts/icon-sources.md), [quickstart.md](quickstart.md)

**Tests**: no automated harness (constitution VI). Each story ends with a build check and its in-game cases from
[quickstart.md](quickstart.md), run on the **debug** build (built last, so its DLL is the one in the MO2 mod folder).

**Organization**: tasks are grouped by user story. Almost every code task edits the same two files
(`include/UI/TextureManager.h`, `src/UI/TextureManager.cpp`), so code tasks run in order; `[P]` marks only tasks on other
files.

## Format: `[ID] [P?] [Story] Description`

- **[P]**: can run in parallel (different files, no dependency on an unfinished task)
- **[Story]**: the user story of spec.md the task serves (US1 … US5)

## Path Conventions

Single SKSE plugin project: `include/`, `src/` at the repository root; shipped data under `SKSE/Plugins/`.

---

## Phase 1: Setup

**Purpose**: a baseline to compare against.

- [X] T001 On `feat/wheeler-resource-icons` (from `main` `392158d`), build the `release` and `debug` presets and confirm
  0 warnings. With the 1.8.0 debug DLL installed, note in `specs/021-wheeler-resource-icons/quickstart.md` §7 the time
  from the plugin's first log line to the first `[HUD]` line, as the start-up baseline for SC-006

---

## Phase 2: Foundational (Blocking Prerequisites)

**Purpose**: point the pack's folders at Wheeler. US1 and US2 both build on it.

- [X] T002 In `include/UI/TextureManager.h` (research R1, data-model §1): set
  `icon_dir_ = R"(.\Data\SKSE\Plugins\wheeler\resources\icons)"`; replace `xbox_icon_dir_`, `ps_icon_dir_` and
  `kb_icon_dir_` with one `static inline std::string key_icon_dir_ = R"(.\Data\SKSE\Plugins\wheeler\resources\key)";`.
  Keep `spell_icon_dir_` (`IntegratedMagics\resources\icons\unique`), `wheeler_icon_dir_` (`icons_custom`) and
  `ui_icon_dir_` (`IntegratedMagics\resources\ui`) unchanged (FR-013). In `src/UI/TextureManager.cpp`,
  `LoadGamepadIconOnDemand` and `LoadKeyboardIconOnDemand` build their paths from `key_icon_dir_` (the `dir` selection
  between Xbox and PS goes away). The project builds

**Checkpoint**: the plugin reads type icons and hints from Wheeler's folders with today's logic.

---

## Phase 3: User Story 1 - Slot icons come from Wheeler's icon set (Priority: P1) 🎯 MVP

**Goal**: every type icon comes from Wheeler's `icons/`, whatever the pack's name case or canvas size, with
`icon_default.svg` as the last fallback, graded like every icon.

**Independent Test**: quickstart §2: assign one spell per school, a power and a shout with no unique or custom icon; each
slot shows the matching file of Wheeler's `icons/`, and WIO's when WIO is enabled.

- [X] T003 [US1] In `include/UI/TextureManager.h` (research R2, data-model §2): add
  `static constexpr int kTypeIconPx = 256;` next to `kWheelerIconPx`, and `static inline Image fallback_icon_;` (from
  `icon_default.svg`) next to `icons_`. Keep `filename_map_` keys all lower-case (they already are; add a comment that
  `Init()` looks them up with the lower-cased file name). `SpellIconType` is not changed
- [X] T004 [US1] Rewrite the type icon block of `TextureManager::Init()` in `src/UI/TextureManager.cpp` (research R2,
  R5, R8): iterate `icon_dir_` with a `std::error_code` (no throw); skip non-regular files and files without
  `HasSvgExtension`; look up `ToLowerAscii(filename)` in `filename_map_`, or match `"icon_default.svg"` for
  `fallback_icon_`; decode with `LoadSVG(path, img, kTypeIconPx)` (fixed 256 px, not the SVG's native size). Clear
  `icons_` and `fallback_icon_` first. An SVG that fails keeps the always-on
  `spdlog::error("[TextureManager] Failed to load: {}", path)` with the full path (FR-010). After the loop, in
  `#ifdef MAGIC_DEBUG_LOGGING`: `[TextureManager] type icons: <n>/12 loaded from <icon_dir_>` and one
  `[TextureManager] type icon missing: <file>` per name of contract §1 not loaded. Leave the folder-missing branch as it
  is for now (US5 replaces it)
- [X] T005 [US1] In `TextureManager::GetIcon` (`src/UI/TextureManager.cpp`, data-model §2 lookup): return
  `icons_[type]` if valid, else `icons_[spell_default]` if valid, else `fallback_icon_` if valid, else the static empty
  image
- [X] T006 [US1] In `TextureManager::UpdateIconColorGrading` (`src/UI/TextureManager.cpp`, FR-006): grade
  `fallback_icon_` with the same `wanted` values as `icons_`
- [X] T007 [US1] Build `release` and `debug`, 0 warnings (values only used by debug logs `[[maybe_unused]]` or inside
  `#ifdef MAGIC_DEBUG_LOGGING`)
- [ ] T008 [US1] In game, debug build: run quickstart §2 (steps 1–5). Expected log: `type icons: 12/12 loaded from
  .\Data\SKSE\Plugins\wheeler\resources\icons`

**Checkpoint**: US1 works with the plugin's old `icons/*.svg` gone from the MO2 mod folder.

---

## Phase 4: User Story 2 - Hotkey hints come from Wheeler's key icons (Priority: P1)

**Goal**: every keyboard, mouse, Xbox and PlayStation hint comes from Wheeler's flat `key/` folder, `RT` included.

**Independent Test**: quickstart §3: bind keyboard, mouse and gamepad combos (Xbox `RT`, then PlayStation); every hint
is drawn in the HUD and the popup.

- [X] T009 [US2] In `include/UI/TextureManager.h` (research R3, data-model §3): change `xbox_filename_map_` and
  `ps_filename_map_` from name → index to index → ordered candidate names (for example
  `static inline const std::array<std::vector<std::string_view>, kGamepadButtonCount>`, indexed 0–15 in today's order:
  Dpad Up, Down, Left, Right, Menu/Options, View/Share, LS, RS, LB/L1, RB/R1, A/Cross, B/Circle, X/Square, Y/Triangle,
  LT/L2, RT/R2). One name per index, except Xbox index 15: `"XboxSeriesX_RT.svg"`, then `"XboxSeriesX_RTsvg.svg"`
  (FR-003). `kb_named_map_` stays as it is
- [X] T010 [US2] Rewrite `TextureManager::LoadGamepadIconOnDemand` in `src/UI/TextureManager.cpp` (research R3,
  contract §3): keep the size check (`modifierWidgetRadius × 4`, clamped 16–1024) and the cache reuse; try each
  candidate of the index in order as `key_icon_dir_ + "\\" + name`; on the first that loads, release the previous
  texture of that index, store it with `loadedSize`, log the existing `Lazy loaded button icon: <file> (<px>px)`, and
  return it. If none loads, cache the empty sentinel with `loadedSize` and log once (debug)
  `[TextureManager] hint icon missing: <xbox|ps> index=<n> tried=<file>[,<file>]`
- [X] T011 [US2] In `TextureManager::LoadKeyboardIconOnDemand` (`src/UI/TextureManager.cpp`): keep the named file
  and the hex fallback (`{:02x}.svg`) logic as is, now under `key_icon_dir_`; where it caches the empty sentinel, log
  once (debug) `[TextureManager] hint icon missing: kb index=<n> tried=<file>` (the named file, or the hex name)
- [X] T012 [US2] Build `release` and `debug`, 0 warnings
- [ ] T013 [US2] In game, debug build: run quickstart §3 (steps 1–6). Expected: `Lazy loaded button icon:
  XboxSeriesX_RTsvg.svg (<px>px)` and no `hint icon missing` line for a button Wheeler has

**Checkpoint**: US1 and US2 together replace the whole pack.

---

## Phase 5: User Story 3 - Per-form icons keep their priority (Priority: P1)

**Goal**: `unique/` → Wheeler custom icon → Wheeler type icon → `spell_default` → `icon_default`.

**Independent Test**: quickstart §4: one form with a `unique/` icon and a custom icon, then each removed in turn.

- [X] T014 [US3] Review `FindFormIcon`, `GetSpellIcon` and `GetIconForForm` in `src/UI/TextureManager.cpp`: confirm
  their order is unchanged and that every type-icon return goes through `GetIcon` (so T005's chain applies to shouts
  and to forms that fail `LookupByID`). Update the comment above `FindFormIcon` in `include/UI/TextureManager.h`: the
  caller's "built-in" icon is now the type icon from Wheeler's `icons/` (spec 021). No logic change expected; if one is
  needed, keep the spec 016 order
- [ ] T015 [US3] In game, debug build: run quickstart §4 (steps 1–3), with the `icon source: form=... -> unique |
  wheeler | built-in` lines

---

## Phase 6: User Story 4 - The plugin no longer ships its own icon pack (Priority: P2)

**Goal**: the 128 pack files leave the repository and the package; old copies on disk are never read.

**Independent Test**: quickstart §0 (steps 2–3) and §6.

- [X] T016 [P] [US4] Remove the pack from the repository (research R6, FR-008):
  `git rm SKSE/Plugins/IntegratedMagics/resources/icons/*.svg` (11 files) and
  `git rm -r SKSE/Plugins/IntegratedMagics/resources/buttons` (117 files: `keyboard/` 85, `xbox/` 16, `ps/` 16). Keep
  `SKSE/Plugins/IntegratedMagics/resources/fonts/FuturaStd-Book.otf`. Check: `git ls-files
  SKSE/Plugins/IntegratedMagics/resources` lists only the font
- [X] T017 [US4] Check that no source path still points at the old pack (FR-007): `grep -rn "resources\\\\buttons"
  include src` finds nothing, and the only `IntegratedMagics\resources` paths in `include/UI/TextureManager.h` are
  `icons\unique` and `ui` (quickstart §0 step 3)
- [ ] T018 [US4] In game, debug build: run quickstart §6 (old files put back with a visibly edited `shout.svg`; the slot
  shows Wheeler's), then delete the old files from the MO2 mod folder `Integrated Magic`

---

## Phase 7: User Story 5 - Missing Wheeler resources are reported, never a crash (Priority: P2)

**Goal**: one always-on warning per missing Wheeler folder; the plugin keeps working without images.

**Independent Test**: quickstart §5: Wheeler disabled in MO2, then single files hidden.

- [X] T019 [US5] In `TextureManager::Init()` (`src/UI/TextureManager.cpp`, research R4, contract §3), check both
  folders once with `std::filesystem::is_directory(path, ec)`:
  - `icon_dir_` missing: replace today's `Icon directory not found` warning with the always-on
    `spdlog::warn("[TextureManager] Wheeler icons folder not found: {} (slots without a unique or custom icon show no icon; install Wheeler)", icon_dir_)`
    and skip the type icon loop;
  - `key_icon_dir_` missing: always-on
    `spdlog::warn("[TextureManager] Wheeler key icons folder not found: {} (hotkey hints are not drawn; install Wheeler)", key_icon_dir_)`.
  The lazy hint loaders keep working unchanged (they cache sentinels, T010 / T011)
- [ ] T020 [US5] Build `release` and `debug`, 0 warnings; in game, debug build: run quickstart §5 (steps 1–4): both
  warnings, slots without icons or hints, the popup still assigning, a slot still casting, restoring gear and going on
  cooldown; `type icon missing: power.svg` → `spell_default.svg`, then `icon_default.svg`

---

## Phase 8: Polish & Cross-Cutting Concerns

- [X] T021 [P] In `README.md`, add a `## Mod requirements` section before the build `## Requirements` (rename that one
  `## Build requirements`): SKSE64, Address Library for SKSE Plugins, SKSE Menu Framework (the settings page), and **Wheeler**
  (its `SKSE/Plugins/wheeler/resources/icons/` and `key/` provide the slot type icons and hotkey hints; without it the
  plugin works but draws no type icons and no hints). Mention that Wheeler icon overhauls (WIO) and custom packs
  restyle the plugin's HUD too
- [X] T022 [P] In `.claude/CLAUDE.md`, section "HUD / UI" → "Icon sources": the built-in type icons (source 3) now come
  from `SKSE/Plugins/wheeler/resources/icons/` (names case-insensitive, rasterized at `kTypeIconPx` = 256), then
  `spell_default`, then `icon_default.svg` (`fallback_icon_`); add a "Hint icons" line: `key_icon_dir_` =
  `wheeler/resources/key/`, gamepad candidates per index, Xbox `RT` tries `XboxSeriesX_RT.svg` then
  `XboxSeriesX_RTsvg.svg`; the always-on `Wheeler icons folder not found` / `Wheeler key icons folder not found` warnings
  and the debug `type icons:` / `type icon missing:` / `hint icon missing:` lines; the plugin ships no type or button
  icons (spec 021). In "Common tasks → files", extend the "A slot shows the wrong icon" row with hints and a missing
  Wheeler (check the `Wheeler ... folder not found` and `missing:` lines first, `specs/021-wheeler-resource-icons/`)
- [X] T023 [P] In `CMakeLists.txt`, bump `project(IntegratedMagic VERSION 1.8.0 ...)` to `1.9.0` (research R7)
- [ ] T024 Final builds: `release`, then `debug` last (its DLL is the one installed for validation), both with
  0 warnings; run quickstart §7 against the T001 baseline (SC-006)
- [ ] T025 Update the `**Status**:` line of `specs/021-wheeler-resource-icons/spec.md` with the implementation state,
  version 1.9.0, build result and the in-game validation date and tasks (T008, T013, T015, T018, T020)

---

## Dependencies & Execution Order

### Phase Dependencies

- **Setup (T001)**: none.
- **Foundational (T002)**: after T001; blocks US1 and US2 (they load from the new folders).
- **US1 (T003–T008)**: after T002.
- **US2 (T009–T013)**: after T002. Same files as US1: run after US1 when one person works, or merge carefully.
- **US3 (T014–T015)**: after T005 (the fallback chain).
- **US4 (T016–T018)**: T016 only needs the code to stop reading the old folders (T002) to be meaningful, but is a pure
  file removal and can be done any time; T018 needs US1 and US2.
- **US5 (T019–T020)**: after T004 (same block of `Init()`).
- **Polish (T021–T025)**: T021–T023 any time; T024 after every code task; T025 last.

### User Story Dependencies

- US1, US2: independent of each other in behavior; both need T002.
- US3: uses US1's fallback chain.
- US4: validation needs US1 + US2 (otherwise removing the pack shows nothing).
- US5: extends US1's `Init()` block.

### Parallel Opportunities

- T016 (repository data), T021 (`README.md`), T022 (`.claude/CLAUDE.md`), T023 (`CMakeLists.txt`) touch no file of the
  code tasks and can run alongside them.
- Code tasks T002–T014 and T019 share `TextureManager.h` / `.cpp`: sequential.

---

## Parallel Example: alongside User Story 1

```text
Task: "T016 [US4] git rm the 128 pack files under SKSE/Plugins/IntegratedMagics/resources"
Task: "T021 README.md: Mod requirements section with Wheeler"
Task: "T022 .claude/CLAUDE.md: icon sources (spec 021)"
Task: "T023 CMakeLists.txt: version 1.9.0"
```

---

## Implementation Strategy

### MVP First (User Story 1)

1. T001, T002.
2. T003–T008: type icons from Wheeler. **Stop and validate** (quickstart §2).

### Incremental Delivery

1. Add US2 (T009–T013): hints from Wheeler; the pack is no longer needed at run time.
1. Add US3 (T014–T015): order confirmed.
1. Add US4 (T016–T018): pack removed from the repository and package.
1. Add US5 (T019–T020): missing Wheeler reported.
1. Polish (T021–T025).

---

## Notes

- Commit with explicit paths (`git commit -- <paths>`): the index is often pre-staged.
- After changing `include/UI/TextureManager.h`, rebuild every object that includes it (stale ninja dependencies have
  corrupted builds before); a clean rebuild of `src/` objects is the safe default.
- No dual-cast validation needed: no cast path is touched (constitution IV).
