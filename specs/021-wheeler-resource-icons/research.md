# Research: Use Wheeler's resource icons instead of the plugin's own pack

**Feature**: [spec.md](spec.md) | **Plan**: [plan.md](plan.md) | **Date**: 2026-12-12

Source: `main` at `392158d` (`include/UI/TextureManager.h`, `src/UI/TextureManager.cpp`, `src/UI/Slotdrawer.cpp`,
`src/UI/Popupdrawer.cpp`, `CMakeLists.txt`) and the Wheeler mods in the developer's MO2 profile.

## R1. Where the plugin reads its pack today

**Finding**: only `TextureManager` reads the pack. The paths are static members in `include/UI/TextureManager.h`:

| Member | Path today | Read by | When |
| --- | --- | --- | --- |
| `icon_dir_` | `IntegratedMagics\resources\icons` | `Init()` | once, at graphics init (`HudController::InitializeGraphics`) |
| `spell_icon_dir_` | `IntegratedMagics\resources\icons\unique` | `LoadUniqueSpellIcons()` | once, from `Init()` |
| `wheeler_icon_dir_` | `wheeler\resources\icons_custom` | `IndexWheelerIcons()` | once, at `kDataLoaded` |
| `ui_icon_dir_` | `IntegratedMagics\resources\ui` | `Init()` | once |
| `xbox_icon_dir_` / `ps_icon_dir_` | `IntegratedMagics\resources\buttons\xbox` / `\ps` | `LoadGamepadIconOnDemand` | lazily, at first draw, and again when the hint size changes |
| `kb_icon_dir_` | `IntegratedMagics\resources\buttons\keyboard` | `LoadKeyboardIconOnDemand` | lazily, same |

No other file (drawers, MENU, config) builds a path to these folders. The HUD font is read by `FontLoader` from
`StyleConfig::font.path`, a separate setting.

**Decision**: change only the three folder roles of the pack: `icon_dir_` → `wheeler\resources\icons`, and the three
button folders → one `key_icon_dir_` = `wheeler\resources\key`. `spell_icon_dir_` (`unique/`), `wheeler_icon_dir_` and
`ui_icon_dir_` keep their paths (FR-013).

**Rationale**: the smallest change that meets FR-001, FR-002 and FR-007: once the members point elsewhere, nothing
reads the old folders, even if they stay on disk.

**Alternatives considered**: keep the plugin folders as a fallback after Wheeler. Rejected: the request is to stop using
the plugin's pack, and a fallback would keep the old files alive in the package (FR-007, FR-008).

## R2. Type icons: same names, case and size

**Finding**:

- Wheeler's base `icons/` has all 11 names the plugin maps (`filename_map_`). The 11 files are the same images as the
  plugin's copies; only whitespace and line endings differ (`diff -w` is empty). WIO restyles 8 of them (the schools).
- `Init()` iterates the folder and looks the file name up **case-sensitively** in `filename_map_`. A pack that ships
  `Destruction_Fire.svg` would be missed today.
- Type icons are rasterized at the SVG's **native size** (`LoadSVG(path, img)` with `targetSize = 0`): 512 × 512 for the
  base files and for WIO (WIO has only a `viewBox`, which nanosvg uses as the size). A pack with a 24 px canvas would
  give a blurry 24 px texture; one with a 4096 px canvas a 64 MB texture.
- Wheeler's `icons/` also holds about 50 non-magic icons and, from Wheeler Refined, 14 indicator icons. `Init()` loads
  only mapped names, so they are skipped without cost beyond listing.

**Decision**:

1. Match type icon names case-insensitively: lower-case the listed file name and the map keys.
2. Rasterize type icons at a fixed `kTypeIconPx` = 256, the size spec 016 chose for Wheeler custom icons
   (`kWheelerIconPx`). Both per-form and type icons then have the same resolution whatever the pack's canvas.
3. Add `icon_default.svg` as the last fallback (FR-004 step 4), loaded with the type icons and graded with them.

**Rationale**: the folder is now owned by other mods, so the plugin must accept what those mods ship (name case, canvas
size). 256 px is above any slot's drawn size and keeps memory bounded (256 KB texture + 256 KB source pixels per icon).

**Alternatives considered**: keep native size. Rejected: the canvas is chosen by third-party packs. A separate
`SpellIconType::icon_default` enum value was considered; a separate `Image` member (`fallback_icon_`) is used instead,
so `SpellIconType` and every switch over it are unchanged (data-model §2).

## R3. Hint icons: one folder, the RT typo

**Finding**:

- Wheeler's `key/` holds the same 117 files as the plugin's `buttons/keyboard` (85), `buttons/xbox` (16) and
  `buttons/ps` (16), one flat folder. Wheeler Refined ships the same 117 files.
- The only name difference: Wheeler's Xbox right trigger is `XboxSeriesX_RTsvg.svg`; its content is byte-identical to
  the plugin's `XboxSeriesX_RT.svg`.
- `xbox_filename_map_` / `ps_filename_map_` / `kb_named_map_` map **one** name to each index, and the lazy loaders
  stop at the first failure (they cache an empty sentinel). A second name for the same index would never be tried.
- `LoadKeyboardIconOnDemand` also tries a hex file name (`2a.svg`) for scancodes with no named file. No shipped file uses
  it; it is a hook for players' own files.

**Decision**:

1. One `key_icon_dir_` for the three hint sets.
2. Each gamepad index maps to an ordered list of candidate names; the loader tries them in order and stops at the
   first that loads. Index 15 of the Xbox set: `XboxSeriesX_RT.svg`, then `XboxSeriesX_RTsvg.svg` (FR-003). The fixed
   name goes first so a later Wheeler release or a key replacer that fixes the typo wins.
3. The keyboard map keeps one name per scancode (no alias needed); the hex fallback stays, now in Wheeler's `key/`.
4. Hint icons keep their current size (`modifierWidgetRadius × 4`, clamped 16–1024) and stay ungraded (FR-006).

**Rationale**: a candidate list handles the typo without a special case in the loader, and covers future aliases.

**Alternatives considered**: renaming or copying Wheeler's file. Rejected: the plugin never writes to Wheeler's folder
(FR-012). A single `if (index == 15)` special case. Rejected: harder to read than a data table.

## R4. Missing folders and files

**Finding**: today a missing `icons/` folder logs one warning (`Icon directory not found`); a missing hint file caches
an empty sentinel and logs nothing. The drawers skip any `!valid()` image (`Slotdrawer.cpp`, `Popupdrawer.cpp`), so a
missing image never breaks the HUD.

**Decision**:

- `Init()` checks both Wheeler folders once and logs one always-on warning per missing folder, naming it and Wheeler
  (contract §3). `icons/` missing: no type icons; `key/` missing: no hints. Nothing else changes (FR-009).
- A missing type icon file: debug line once at `Init()`. A missing hint file: debug line once per index and size, when
  the loader caches its sentinel (FR-015). An unreadable SVG: always-on error with the path (today's behavior, FR-010).
- The slot logic, casting, cooldowns and the popup never read textures, so they are unaffected (verified: no
  `TextureManager` call outside `UI/` and `HudController`).

**Rationale**: the warning is what a player's bug report will show first; one line per folder keeps the log readable.

## R5. Case and the mod manager

**Finding**: the plugin opens files through the game's working directory (`.\Data\...`). Under MO2 that is the usvfs
virtual folder, which merges the three Wheeler mods by priority and, like NTFS, opens paths case-insensitively. Only
directory listings return the stored case.

**Decision**: lazy loads open paths directly (case-insensitive already); the one listing (`Init()` over `icons/`)
compares lower-cased names (R2). No other change is needed for FR-011.

## R6. Package and old installs

**Finding**: the release package is the repo's tracked `SKSE/` folder plus the DLL the build copies
(`CMakeLists.txt`, `OUTPUT_FOLDER/SKSE/Plugins`). The 128 pack files are tracked under
`SKSE/Plugins/IntegratedMagics/resources/icons/*.svg` (11) and `.../resources/buttons/**` (117). The developer's MO2
install already holds only `resources/fonts` and `resources/ui`.

**Decision**: `git rm` the 128 files (FR-008). `resources/fonts/` stays. The `resources/icons/` folder disappears from
the repo; the code still reads the player's `resources/icons/unique/` if it exists. Old files left by a manual install
are harmless: no path points at them (R1).

## R7. Dependency on Wheeler (constitution V)

**Finding**: the constitution asks that a new third-party dependency be justified in Complexity Tracking, and that
existing users keep working after an update. Wheeler is a runtime data dependency (files only, no code, no load order,
no hook). Without it the plugin works, minus type icons and hints.

**Decision**: record it in the plan's Complexity Tracking; state it in the README ("Mod requirements") and in
`.claude/CLAUDE.md`; the missing-folder warning (R4) makes the cause visible. Version 1.8.0 → **1.9.0**.

**Alternatives considered**: keep shipping the pack as a fallback (rejected in R1); add a setting to choose the source.
Rejected: the request removes the plugin's pack, so there would be nothing to choose.

## R8. Performance

**Finding**: today `Init()` decodes 11 type icons at 512 px; hints decode lazily at their small size.

**Decision**: `Init()` now decodes up to 12 icons at 256 px (11 types + `icon_default`): less work than today. Listing
Wheeler's `icons/` adds ~75 entries to iterate, negligible. Hint loading is unchanged in count and size. No new
per-frame work (FR-014, SC-006).
