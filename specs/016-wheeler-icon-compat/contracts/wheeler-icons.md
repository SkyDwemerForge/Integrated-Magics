# Contract: Wheeler custom icons

What players and icon-pack authors can rely on, and the diagnostic lines that show it.

## 1. File name

Folder: `Data\SKSE\Plugins\wheeler\resources\icons_custom\` (no sub-folders; Windows paths ignore case, so Wheeler's
own `Wheeler` spelling is the same folder).

```text
FID_<plugin>_0X<hex>.svg
```

| Part | Rule |
| --- | --- |
| `FID_` | Required at the start; any case |
| `<plugin>` | The plugin's file name with extension, any case; may contain `_` |
| `_0X` | `_0X` or `_0x`; the **last** one in the name ends the plugin part |
| `<hex>` | The form's local ID as the plugin defines it, 1–8 hex digits, any case, leading zeros optional |
| `.svg` | Required; any case. Other formats are ignored |

Examples:

| File | Result |
| --- | --- |
| `FID_Skyrim.esm_0X013E07.svg` | Unrelenting Force (`Skyrim.esm`, local `013E07`) |
| `fid_skyrim.esm_0x13e07.SVG` | The same form |
| `FID_My_Mod.esp_0X000801.svg` | Local `000801` in `My_Mod.esp` |
| `FID_SomeLight.esp_0X801.svg` | Local `801` in an ESL-flagged `SomeLight.esp`, wherever it loads |
| `FID_Skyrim.esm_013E07.svg` | Ignored: no `_0X` |
| `FID_Skyrim.esm_0XGG.svg` | Ignored: not hex |
| `KWD_...svg` | Ignored: keyword icons are not supported |
| `FID_Skyrim.esm_0X013E07.png` | Ignored: not SVG |

A file counts only if its plugin is loaded and the form exists and is a spell, a shout or a power.

## 2. Icon order

For a spell, shout or power shown in a slot (HUD and assignment popup, hand and voice slots):

1. The plugin's own unique icon, `IntegratedMagics\resources\icons\unique\` (any of its three names).
2. The Wheeler icon (§1).
3. The plugin's built-in type icon, as before.

While a Wheeler icon is still being prepared (normally only for a frame or two the first time a form is shown), the
slot shows the built-in icon.

Wheeler icons follow the HUD's icon color settings.

## 3. Lifetime

- The folder is read once, when the game's data is loaded. New files appear at the next game start.
- An icon is prepared the first time its form is shown or when a save with it in a slot is loaded, and kept until the
  game exits.
- The plugin never writes to the folder.
- Two files naming the same form: the first one in case-insensitive file-name order is used.

## 4. Diagnostic lines

Prefix `[TextureManager]`. Debug build only (`MAGIC_DEBUG_LOG`) unless marked **always**.

| Line | When |
| --- | --- |
| `Wheeler icons: folder not found (<dir>)` | `kDataLoaded`, no folder |
| `Wheeler icon ignored: <file> (<reason>)` | `kDataLoaded`, per ignored file; `<reason>` = `bad name`, `not svg`, `plugin not loaded: <plugin>`, `form not found`, `not a spell, shout or power`, `duplicate of <file>` |
| `Wheeler icons: <n> indexed, <m> ignored in <ms> ms (<dir>)` | `kDataLoaded`, folder found |
| `Wheeler icon queued: form=<id> (<file>)` | First request for a form |
| `Wheeler icon ready: frame=<n> form=<id> <file> <w>x<h>, decoded in <ms> ms` | Upload of a successful decode; `<n>` counts `PumpIconUploads` calls, so at most 4 lines share one value |
| **always** (`spdlog::error`) `Wheeler icon failed to load: <path>` | Decode or texture creation failed |
| `icon source: form=<id> -> unique\|unique (legacy)\|wheeler\|built-in` | First draw of a form with that source; again when a form moves from `built-in` to `wheeler` after its upload |

No line at all, debug or not, beyond `folder not found` when the folder is missing (spec FR-009).
