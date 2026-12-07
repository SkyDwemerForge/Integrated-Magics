# Data Model: Use icons made for Wheeler

All of it lives in `TextureManager` (UI layer), in memory, for the session. Nothing is saved.

## Wheeler icon name (pure, no game types)

`include/UI/WheelerIconName.h`

| Field | Type | Meaning |
| --- | --- | --- |
| `plugin` | `std::string` | The plugin name as written in the file name (`Skyrim.esm`) |
| `localID` | `std::uint32_t` | The hex value after `_0X` |

`ParseWheelerIconName(std::string_view fileName) -> std::optional<WheelerIconName>`. Valid when, ignoring case:

- the name starts with `FID_` and ends with `.svg`;
- it contains `_0x`; the **last** one splits it;
- the plugin part (between `FID_` and that `_0x`) is not empty;
- the ID part (between `_0x` and `.svg`) is 1–8 hex digits.

Anything else returns `std::nullopt` (logged `bad name`). The full grammar and examples are in
[contracts/wheeler-icons.md §1](contracts/wheeler-icons.md#1-file-name).

## Wheeler icon index

Built once by `TextureManager::IndexWheelerIcons()` at `kDataLoaded`; read-only afterward.

| Member | Type | Meaning |
| --- | --- | --- |
| `wheeler_index_` | `std::unordered_map<RE::FormID, std::string>` | Runtime form ID → full file path, spells, shouts and powers only |

Rules: entries processed in lower-cased file name order; first file per form wins (R7). A file is **ignored**, with
its reason, when its name does not parse, it is not `.svg`, its plugin is not loaded, no form has that ID in that
plugin, or the form is not a `SpellItem` / `TESShout`.

## Wheeler icon entry

One per form requested at least once.

| Member | Type | Meaning |
| --- | --- | --- |
| `wheeler_icons_` | `std::map<RE::FormID, WheelerIcon>` | The state and image of each requested Wheeler icon |
| `WheelerIcon::state` | `Queued \| Ready \| Failed` | See the transitions below |
| `WheelerIcon::image` | `Image` | Valid only when `Ready` |

`std::map` keeps node addresses stable, so a `const Image&` returned to a drawer stays valid.

### State transitions

```text
(absent) --first FindFormIcon or RequestFormIcons, form indexed--> Queued
Queued   --upload of a successful decode--------------------------> Ready     (graded with the current settings)
Queued   --decode or texture creation failed----------------------> Failed    (error line, never retried)
```

`Ready` and `Failed` are final for the session. While `Queued` or `Failed`, the lookup falls through to the built-in
icon.

## Decode worker

`include/UI/IconDecodeWorker.h`, `src/UI/IconDecodeWorker.cpp`. No `RE::` or D3D types.

| Member | Type | Meaning |
| --- | --- | --- |
| request | `{ std::uint32_t formID; std::string path; int targetPx; }` | Queued by the main thread |
| result | `{ std::uint32_t formID; std::string path; bool ok; int width; int height; std::vector<unsigned char> rgba; float ms; }` | Produced by the worker |
| queue, results | `std::deque<request>`, `std::vector<result>` | Guarded by one mutex; a condition variable wakes the worker. Held in a heap object that is never freed (research R9) |

API: `Submit(request)` (starts the detached thread on first use), `Take(std::size_t max)` (main thread, at most `max`
results). The decode function `DecodeSvgFile(path, targetPx, out)` (`include/UI/SvgDecode.h`, defined in
`TextureManager.cpp`) is the CPU half of today's `LoadSVG`, which keeps calling it.

**Threads**: "main thread" is the game's main thread, which also runs the DXGI Present hook (the HUD draw) and the
SKSE messages (`kDataLoaded`, `kPostLoadGame`). The index, the entries and every texture are touched only there; the
worker thread only reads files and rasterizes (research R9).

## Constants

| Name | Value | Where |
| --- | --- | --- |
| `kWheelerIconPx` | 256 | `TextureManager.h` (R4) |
| `kMaxIconUploadsPerFrame` | 4 | `TextureManager.h` (R3) |
| `wheeler_icon_dir_` | `.\Data\SKSE\Plugins\wheeler\resources\icons_custom` | `TextureManager.h` |

## Lookup order (FR-004)

`FindFormIcon(form)`:

1. `stable_form_icons_[MakeStableFormKey(form)]` (`unique/`)
2. `legacy_formid_icons_[form->GetFormID()]` (`unique/`, legacy names)
3. `wheeler_icons_[id]` if `Ready`; if the form is indexed and has no entry, queue it
4. `nullptr` → the caller's built-in icon (`ClassifySpell`, or `shout` for a `TESShout`)
