# Data Model: Use Wheeler's resource icons instead of the plugin's own pack

**Feature**: [spec.md](spec.md) | **Research**: [research.md](research.md)

No persisted data, no INI key, no `MagicState` field. Everything below lives in `TextureManager` (`UI/`), on the main
thread.

## 1. Icon folders

| Role | Path (relative to the game folder) | Owner | Read |
| --- | --- | --- | --- |
| Type icons | `Data\SKSE\Plugins\wheeler\resources\icons` | Wheeler and add-ons | once, `Init()` |
| Hint icons | `Data\SKSE\Plugins\wheeler\resources\key` | Wheeler and add-ons | lazily, per index and size |
| Per-form icons (Wheeler) | `Data\SKSE\Plugins\wheeler\resources\icons_custom` | Wheeler icon packs | indexed at `kDataLoaded` (spec 016, unchanged) |
| Per-form icons (player) | `Data\SKSE\Plugins\IntegratedMagics\resources\icons\unique` | the player | once, `Init()` (unchanged) |
| Slot backgrounds | `Data\SKSE\Plugins\IntegratedMagics\resources\ui` | the player (optional) | once, `Init()` (unchanged) |

Removed roles: `IntegratedMagics\resources\icons\*.svg` (type icons) and `IntegratedMagics\resources\buttons\{keyboard,
xbox,ps}` (hints). The members `xbox_icon_dir_`, `ps_icon_dir_` and `kb_icon_dir_` become one `key_icon_dir_`.

## 2. Type icons

- `icons_`: `SpellIconType` → `Image`, unchanged type. Filled by `Init()` from the lower-cased file name through
  `filename_map_` (keys lower-cased). Rasterized at `kTypeIconPx` = 256.
- `fallback_icon_`: one `Image`, from `icon_default.svg`, same size. Empty if the file is missing.
- **Lookup** `GetIcon(type)`: `icons_[type]` → `icons_[spell_default]` → `fallback_icon_` → empty image.
- **Grading**: `UpdateIconColorGrading` grades `icons_` and `fallback_icon_` (and, unchanged, the unique and Wheeler
  custom icons).

## 3. Hint icons

- **Gamepad tables**: `xbox_filename_map_` / `ps_filename_map_` become index → ordered list of candidate names. Every
  index has one name, except Xbox index 15: `XboxSeriesX_RT.svg`, then `XboxSeriesX_RTsvg.svg`.
- **Keyboard table**: `kb_named_map_` unchanged (one name per scancode or mouse index), plus the hex fallback
  `<scancode as 2 lower-case hex digits>.svg`.
- **Caches**: `xbox_icons_`, `ps_icons_`, `keyboard_icons_` unchanged (index → `Image` with `loadedSize`).

**Entry states** (per index, per cache), unchanged in shape:

```text
absent ──first draw──▶ loaded (valid, loadedSize = S)
       └─no candidate loads─▶ sentinel (invalid, loadedSize = S)   [debug: "hint icon missing"]
loaded / sentinel ──hint size changes (S' ≠ S)──▶ reload, as from absent
```

## 4. Form icon order (FR-004)

For a spell, shout or power shown in a slot:

1. `unique/` stable key, then `unique/` legacy runtime ID (unchanged);
2. Wheeler custom icon, `icons_custom/` (unchanged, queued on first use);
3. type icon from Wheeler's `icons/` (`ClassifySpell`, or `shout` for a `TESShout`);
4. `spell_default` from Wheeler's `icons/`;
5. `icon_default` from Wheeler's `icons/`;
6. nothing drawn.

## 5. Start-up report

Computed by `Init()`, for the logs only (contract §3): whether each Wheeler folder exists, how many of the 12 type files
(11 + `icon_default`) loaded, and the names of those missing.
