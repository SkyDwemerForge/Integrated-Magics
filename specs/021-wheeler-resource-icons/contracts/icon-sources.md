# Contract: Icon sources and logs

**Feature**: [spec.md](../spec.md) | **Data model**: [data-model.md](../data-model.md)

What the plugin expects to find in the game's data folder, and what it writes to `IntegratedMagic.log`. This is the
interface with Wheeler's install and with icon packs made for it.

## 1. Type icons — `SKSE/Plugins/wheeler/resources/icons/`

Flat folder, SVG, names compared without regard to case. The plugin reads only these names; every other file is ignored.

| File | Used for |
| --- | --- |
| `alteration.svg` | Alteration spells |
| `conjuration.svg` | Conjuration spells |
| `illusion.svg` | Illusion spells |
| `restoration.svg` | Restoration spells |
| `destruction.svg` | Destruction spells with no fire, frost or shock resistance |
| `destruction_fire.svg` | Destruction, fire |
| `destruction_frost.svg` | Destruction, frost |
| `destruction_shock.svg` | Destruction, shock |
| `power.svg` | Powers and lesser powers |
| `shout.svg` | Shouts |
| `spell_default.svg` | Spells with no school, or any type whose file is missing |
| `icon_default.svg` | Last fallback, when `spell_default.svg` is missing too |

Rasterized at 256 × 256 whatever the SVG canvas, and graded with the HUD icon color settings.

## 2. Hint icons — `SKSE/Plugins/wheeler/resources/key/`

Flat folder, SVG. The names are the ones of the plugin's former `buttons/` folders:

- **Keyboard and mouse**: `<Key>_Key_Dark.svg` (for example `Shift_Key_Dark.svg`, `F1_Key_Dark.svg`,
  `Mouse_Left_Key_Dark.svg`), `Blank_Black_Normal.svg`, and the optional hex fallback `<2 hex digits>.svg` for a
  scancode with no named file.
- **Xbox**: `XboxSeriesX_<Button>.svg`. The right trigger is tried as `XboxSeriesX_RT.svg`, then
  `XboxSeriesX_RTsvg.svg` (Wheeler's file name).
- **PlayStation**: `PS5_<Button>.svg`.

Rasterized at the hint size (`modifierWidgetRadius × 4`, 16–1024 px), not graded, as before.

## 3. Logs

**Always on** (every build):

| Line | When |
| --- | --- |
| `[TextureManager] Wheeler icons folder not found: <path> (slots without a unique or custom icon show no icon; install Wheeler)` | `Init()`, once, `icons/` missing |
| `[TextureManager] Wheeler key icons folder not found: <path> (hotkey hints are not drawn; install Wheeler)` | `Init()`, once, `key/` missing |
| `[TextureManager] Failed to load: <path>` | an SVG that exists and cannot be decoded (type icon or hint) |

Replaces today's `[TextureManager] Icon directory not found: <path>`.

**Debug** (`MAGIC_DEBUG_LOG`, debug build):

| Line | When |
| --- | --- |
| `[TextureManager] type icons: <n>/12 loaded from <path>` | `Init()`, once, folder present |
| `[TextureManager] type icon missing: <file>` | `Init()`, once per missing name of §1 |
| `[TextureManager] Lazy loaded button icon: <file> (<px>px)` / `Lazy loaded keyboard icon: <file> (<px>px)` | unchanged |
| `[TextureManager] hint icon missing: <kb\|xbox\|ps> index=<n> tried=<file>[,<file>]` | a hint with no loadable candidate, once per index and size |

Unchanged lines: every `unique/` and Wheeler custom icon line (spec 016 contract §4), including
`icon source: form=<id> -> unique|unique (legacy)|wheeler|built-in`, where `built-in` now means a type icon from
Wheeler's `icons/`.

## 4. Guarantees

- The plugin never writes, moves or deletes anything under `SKSE/Plugins/wheeler/`.
- No file under `SKSE/Plugins/IntegratedMagics/resources/icons/*.svg` (outside `unique/`) or
  `SKSE/Plugins/IntegratedMagics/resources/buttons/` is read.
- A missing folder or file never stops the plugin: the image is not drawn, everything else works.
