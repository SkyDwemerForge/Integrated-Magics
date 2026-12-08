# Research: Use icons made for Wheeler

Feature: [spec.md](spec.md). Code reviewed at `main` `070983d`.

## R1. How Wheeler names and resolves its custom icons

**Finding** (Wheeler source, `D7ry/wheeler`, `src/bin/Rendering/TextureManager.cpp`, `Texture::load_custom_icon_images`):

- **Folder**: `.\Data\SKSE\Plugins\Wheeler\resources\icons_custom`. The packs in use write it as `wheeler`; Windows
  paths are case-insensitive, so both are the same folder.
- **Name parsing**: no name is ever built. Wheeler reads each file name:
  - it needs the prefix `FID_` at position 0 (`KWD_` is a separate keyword-icon set);
  - it splits at the first `_0x`, or else `_0X`;
  - it parses the hex part as the ID and calls `TESDataHandler::LookupForm(id, pluginName)`;
  - it skips the file silently when no form is found.
- **IDs**: the hex value is the **local** form ID, passed to `LookupForm` with no mask. `LookupForm` applies the
  ESP (`0xFFFFFF`) or ESL (`0xFFF`) mask and the plugin's compile index itself, so ESL forms work by plugin + local ID.
- **Loading**: eager, once, `.svg` only (case-sensitive), rasterized with nanosvg like this plugin.
- **Normalization**: none. The prefix and the plugin name are case-sensitive. Wheeler's hex helper strips only a
  lowercase `0x`, so its handling of the `0X` form used by real packs is unverified (not our concern: we parse both).

**Decision**: follow Wheeler's semantics (plugin + local ID resolved through `LookupForm`), with the tolerances the spec
asks for (FR-002): `FID_`, `_0x` and `.svg` matched without regard to case, the plugin name matched case-insensitively
against the loaded plugins, the split at the **last** `_0x` (a plugin name may contain `_0x`), and the ID compared by
value.

**Alternatives**: building our own key with `MakeStableFormKey` (plugin + masked local ID), as the `unique/` icons do.
It works without the game's data, but it reimplements the ESL mask and would differ from Wheeler for an ID written with
extra high bits. Resolving through the game, once the data is loaded, matches Wheeler by construction.

## R2. When to read the Wheeler folder

**Decision**: build a **Wheeler icon index** once, at `kDataLoaded` (`src/plugin.cpp`, next to
`SpellCooldownFile::Load`), through a new `TextureManager::IndexWheelerIcons()`:

1. List `icons_custom/` (no sub-folders, FR edge case). Missing folder: one debug line, empty index.
2. Sort the entries by lower-cased file name (R7).
3. For each `.svg` file: parse the name (R1, pure parser), find the plugin among the loaded files by lower-cased name,
   resolve the form with `LookupForm(id, <canonical plugin name>)`, keep it only if it is a `SpellItem` or a `TESShout`.
4. Store `FormID → file path`. No image is read here.

**Rationale**:

- The plugin list and the forms exist only after `kDataLoaded`. `TextureManager::Init` runs earlier, at D3D init, so it
  cannot resolve forms.
- The runtime `FormID` is fixed for the session, so lookups at draw time are one hash lookup, with no string building.
- A directory listing plus a name parse and a form lookup per file is a few milliseconds for 1,000 files, during the
  loading screen (SC-003), and no file I/O happens during play.

**Case-insensitive plugin match**: build a `lower-case name → TESFile*` map from
`compiledFileCollection.files` and `.smallFiles` (loaded plugins only). A name not in it is "plugin not loaded" (spec
edge case). `LookupForm` is then called with the file's own `fileName`.

**Alternatives**: indexing lazily at the first lookup (file I/O in the HUD frame, against the frame budget); indexing at
D3D init with `MakeStableFormKey` keys (R1, rejected).

## R3. When to decode the icons

**Decision**: decode on demand, on a background thread; create the texture on the main thread.

- **First lookup** of an indexed form: the form is queued for decoding, and the slot shows its built-in icon until the
  decode is done (one or a few frames).
- **The worker**: one detached `std::thread`, started at the first request, waiting on a condition variable. It reads
  the file and rasterizes it with nanosvg into an RGBA buffer. It touches no `RE::` type, no D3D object and no
  `MagicState` (Constitution II).
- **The upload**: `TextureManager::PumpIconUploads()`, once per frame from `HudController::RenderFrame` before
  `DrawHudFrame`, takes finished buffers, creates at most `kMaxIconUploadsPerFrame` (4) textures, applies the current
  color grading (R6), and marks the entries ready. A failed decode is marked failed once and logged as an error; the
  form keeps its built-in icon and is not retried.
- **Prefetch** (R8): at `kPostLoadGame`, every form assigned to a slot is queued, so the icons are usually ready before
  the HUD first shows them.

**Rationale**:

- **Memory**: eager loading at the SVGs' own size (512×512 in the real pack) costs 1 MB of video memory plus 1 MB of
  kept source pixels per icon: 2 GB for a 1,000-file pack. On demand, the cost is bounded by the forms actually shown
  (FR-011).
- **Frame budget** (Constitution, Technical Constraints): parsing and rasterizing an SVG is milliseconds of CPU and
  file I/O. The popup can show 64 new slots at once; doing that inside `DrawHudFrame` would stutter (SC-003).
- **Texture creation** stays on the thread that renders, as `LoadSVG` does today.

**Alternatives**:

- Eager decode at start (memory, above).
- Decode in the frame with a budget of one icon per frame: simpler, but still file I/O and a 1–5 ms spike per frame
  in the HUD path, which the frame budget forbids. The keyboard and gamepad icons already load in the frame; that is
  existing debt, not a pattern to extend.
- A thread per request (as the skip-equip timer in `MagicEquip.cpp` does): up to 64 threads when the popup opens.

## R4. Raster size

**Decision**: Wheeler icons are rasterized to fit `kWheelerIconPx = 256` px (the longest side), centered, as
`LoadSVG(..., targetSize)` already does for button icons.

**Rationale**: the HUD draws an icon at `slot radius × iconSizeFactor`, around 50–150 px, so 256 px stays sharp with
room for large slots and big screens, at 256 KB of texture plus 256 KB of source pixels per icon, a quarter of the
SVG's own size.

**Alternatives**: the SVG's own size, as the built-in and `unique/` icons load (4× the memory for no visible gain);
rasterizing at the current slot size (needs a re-decode whenever the slot size changes).

## R5. One lookup order for every icon

**Decision**: a private `TextureManager::FindFormIcon(const RE::TESForm*)` returns the first of:

1. the `unique/` stable icon (`plugin|local ID` key);
2. the `unique/` legacy icon (runtime `FormID`);
3. the Wheeler icon, if indexed and ready (queues the decode on the first call, R3);

or `nullptr`. `GetSpellIcon` and `GetIconForForm` both call it and fall back to the built-in type icon as today
(`ClassifySpell`, or `shout` for a `TESShout`). Both legacy and stable `unique/` names count as "the player's own unique
icon" (spec FR-004).

**Rationale**: today the two public functions repeat the `unique/` lookup; one helper keeps the order in one place, and
every caller (HUD hand slots, voice slot, popup through `DrawSlotVisual`) gets it (FR-005).

## R6. Color grading for icons uploaded late

**Finding**: `UpdateIconColorGrading` re-grades all icons only when an icon setting changes. An icon uploaded after
that would show ungraded.

**Decision**: the upload grades the new image with the current settings (the same `IconColorGrade` the last update
applied, read from `StyleConfig`), and `UpdateIconColorGrading` also walks the ready Wheeler icons. A shared helper
computes the wanted grade so both use the same values (FR-006).

## R7. Duplicates and order

**Decision**: the index processes files sorted by lower-cased file name; the first file for a form wins, later ones are
logged `duplicate of <file>` (FR-008).

**Rationale**: `directory_iterator` order is not guaranteed, and under MO2's virtual file system it is not sorted.
Sorting gives the same pick at every start. When two packs ship the **same** file name, MO2 already shows only the one
higher in the mod order; that is the mod manager's choice and needs nothing from us.

## R8. Prefetch at load

**Decision**: after `ApplySlotsToConfig` at `kPostLoadGame`, call `TextureManager::RequestFormIcons(<all assigned
left, right and voice IDs>)`, which queues the indexed ones not yet requested. Forms assigned later are queued at their
first draw (R3).

**Rationale**: loading a save is when the HUD first shows the slots; queueing then hides the built-in-icon flash
behind the loading screen.

## R9. Thread safety

- **nanosvg**: `nsvgParseFromFile`, `nsvgCreateRasterizer`, `nsvgRasterize` work on objects they allocate; the file's
  statics are constant tables and pure helpers. Each decode creates and frees its own parser result and rasterizer.
  To be confirmed during implementation by reading `extern/lib/nanosvg.h` and `nanosvgrast.h` for mutable statics.
- **Logging**: the logger uses `basic_file_sink_mt`, so a log line from the worker is safe; the plan still logs the
  decode result on the main thread, at upload, so lines come out in frame order.
- **Which thread**: the DXGI Present hook, where the HUD draws, runs on the game's main thread, the same thread that
  delivers the SKSE messages (`kDataLoaded`, `kPostLoadGame`). The design relies on it: the index written at
  `kDataLoaded` and the entry map are read by the HUD with no lock. Only the worker is another thread.
- **Shared state**: the request queue and the result list are guarded by one mutex; the index is built before any
  lookup (`kDataLoaded` runs before any save is loaded) and is read-only afterward.
- **Shutdown**: the worker is detached and waits on a condition variable; the process ends it at exit, as with the
  existing detached thread in `MagicEquip.cpp`. It must not be a `std::jthread` with static storage: joining it during
  DLL unload under the loader lock can deadlock.
- **Lifetime of the shared state**: the mutex, the condition variable, the queue and the results live in one object
  allocated with `new` on first use and never freed (`static auto* state = new State;`). As a function-local static
  object, it would be destroyed at exit while the detached worker may still wait on its condition variable, which is
  undefined behavior. Windows normally ends the other threads first, but the leak costs nothing and removes the case.
- **Verified (T002, 2026-12-07)**: `extern/lib/nanosvg.h` and `nanosvgrast.h` have no mutable `static` or global
  state. The only global is the named-color table `nsvg__colors[]` (not `const`, but only read, in
  `nsvg__parseColorName`). The parser and the rasterizer keep all state in the objects they allocate; they call no
  non-reentrant CRT function (`strtok`, `rand`); `sscanf` and `strtod` are thread-safe in the MSVC CRT. Decodes on the
  worker need no lock shared with `LoadSVG`.

## R10. Docs and version

- `.claude/CLAUDE.md`: the HUD / UI section gets an "Icon sources" paragraph (order, Wheeler folder and name, index at
  `kDataLoaded`, worker decode, upload cap, logs), and the Common tasks table a row for "a slot shows the wrong icon".
- `CMakeLists.txt`: MINOR bump (a feature, no INI or persisted-format change), `1.6.0.1` → `1.7.0`.
- No INI key, no menu control, no persisted data (spec Assumptions: always on).
