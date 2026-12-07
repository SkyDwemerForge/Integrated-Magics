---

description: "Task list for spec 016: use icons made for Wheeler"
---

# Tasks: Use icons made for Wheeler

**Input**: design documents in `specs/016-wheeler-icon-compat/`: [plan.md](plan.md), [spec.md](spec.md),
[research.md](research.md), [data-model.md](data-model.md), [contracts/wheeler-icons.md](contracts/wheeler-icons.md),
[quickstart.md](quickstart.md).

**Tests**: there is no automated harness (Constitution VI), and the spec asks for none. Validation is by build checks,
plus in-game runs by the user, marked **(in-game, user)** and run through the quickstart.

**Organization**:

- **Foundational** (Phase 2): the name parser, the SVG decode split and the decode worker, which every story uses.
- **US1** (a Wheeler pack icon shows in its slot, P1, MVP): index, lookup, decode, upload, grading, prefetch.
- **US2** (the player's own `unique/` icon still wins, P1): holds by the lookup order of US1; adds the source log and
  its validation.
- **US3** (no Wheeler icons, no change, P2): a review of the no-folder path and its validation.
- **Polish**: `.claude/CLAUDE.md`, version, format, final builds and the spec status.

## Format: `[ID] [P?] [Story] Description`

- **[P]**: can run in parallel (different files, no dependency on an unfinished task)
- **[Story]**: the user story a task belongs to (US1 to US3, see spec.md)

## Conventions for every code task

- **Style**: identifiers, comments and log messages in English; `.clang-format` (Google-based, 4-space indent, 120
  columns, indented namespaces); keep each file's line endings.
- **Namespace**: `IntegratedMagic` (as `TextureManager`).
- **Logs**: the `[TextureManager]` prefix and the exact texts of [contract §4](contracts/wheeler-icons.md#4-diagnostic-lines).
  Debug lines use `MAGIC_DEBUG_LOG`; the only always-on line is `spdlog::error("[TextureManager] Wheeler icon failed
  to load: {}", path)`. A value used only by a debug log (timers, counters) is computed inside
  `#ifdef MAGIC_DEBUG_LOGGING` or marked `[[maybe_unused]]`, so `release` builds with 0 warnings (spec 010).
- **Threads** (Constitution II, research R9): the worker thread touches only the file system, nanosvg and its own
  queue; never `RE::`, D3D, ImGui, `StyleConfig` or `MagicState`. Textures are created only on the main thread.
  "Main thread" is the game's main thread, which also runs the DXGI Present hook (the HUD draw) and the SKSE messages
  (`kDataLoaded`, `kPostLoadGame`); the index and the entry map are read there with no lock (research R9).
- **Frame budget**: no file I/O and no SVG parsing or rasterizing on the main thread for Wheeler icons.
- **Untouched**: the `unique/` loader (`LoadUniqueSpellIcons`), the built-in icons, `Slotdrawer.cpp`,
  `Popupdrawer.cpp`, `Config/`, persistence, INI, strings, the cast pipeline.
- **No setting**: the feature is always on (spec Assumptions); no INI key, no menu control.

---

## Phase 1: Setup

No setup: the new `.cpp` files are picked up by `GLOB_RECURSE` (`cmake/sourcelist.cmake`); no dependency, config
option or address.

---

## Phase 2: Foundational (blocking prerequisites)

**Purpose**: the parser, the CPU decode and the worker that US1 builds on.

- [X] T001 [P] Create `include/UI/WheelerIconName.h` and `src/UI/WheelerIconName.cpp` (data-model "Wheeler icon
  name", contract §1). No `RE::` include; only `<cstdint>`, `<optional>`, `<string>`, `<string_view>`.
  - `struct WheelerIconName { std::string plugin; std::uint32_t localID{0}; };`
  - `[[nodiscard]] std::optional<WheelerIconName> ParseWheelerIconName(std::string_view fileName);` with these rules,
    all comparisons ignoring ASCII case:
    - the name starts with `FID_` and ends with `.svg`, else `std::nullopt`;
    - strip both; in the rest, find the **last** `_0x`; none → `std::nullopt`;
    - `plugin` = the text before it, which must not be empty; it keeps its original case;
    - the ID text after it must be 1–8 characters, all hex digits (`std::isxdigit` on `unsigned char`), else
      `std::nullopt`; parse with `std::from_chars(..., 16)` into `localID` (leading zeros allowed).
  - A comment at the top: the format is Wheeler's custom-icon name (spec 016, research R1); the split at the last
    `_0x` lets a plugin name contain `_0x`.
  - Check by hand against the examples of contract §1 (e.g. `fid_skyrim.esm_0x13e07.SVG` → `skyrim.esm`, `0x13E07`;
    `FID_My_Mod.esp_0X000801.svg` → `My_Mod.esp`, `0x801`; `FID_Skyrim.esm_013E07.svg` and
    `FID_Skyrim.esm_0XGG.svg` → `std::nullopt`).
- [X] T002 [P] Read `extern/lib/nanosvg.h` and `extern/lib/nanosvgrast.h` for mutable `static` or global state used by
  `nsvgParseFromFile`, `nsvgCreateRasterizer`, `nsvgRasterize`, `nsvgDelete`, `nsvgDeleteRasterizer` (research R9).
  Record the result as a "Verified" note at the end of R9 in `specs/016-wheeler-icon-compat/research.md`. If mutable
  shared state exists, stop and report it: the worker design (T004) must then serialize decodes with a mutex shared
  with `LoadSVG`.
- [X] T003 Split the CPU half out of `LoadSVG` in `src/UI/TextureManager.cpp` and `include/UI/TextureManager.h`
  (data-model "Decode worker"):
  - add `include/UI/SvgDecode.h` with `struct DecodedSvg { int width{0}; int height{0}; std::vector<unsigned char>
    rgba; };` and `[[nodiscard]] bool DecodeSvgFile(const char* path, int targetSize, DecodedSvg& out);` (no `RE::`
    or D3D types). Define it in `src/UI/TextureManager.cpp`, where `NANOSVG_IMPLEMENTATION` lives: it is today's
    `LoadSVG` code from `nsvgParseFromFile` to the rasterized buffer (same size rules for `targetSize > 0` and `0`,
    same centering), returning false on a null parse or a non-positive size. Use a `std::vector` instead of `malloc`.
  - add a private `static bool CreateTextureFromPixels(const DecodedSvg& px, Image& out);` holding today's D3D part
    (device check, `CreateTexture2D`, SRV, `sourcePixels`, `width`, `height`).
  - `LoadSVG` becomes `DecodedSvg px; return DecodeSvgFile(path, targetSize, px) && CreateTextureFromPixels(px, out);`.
    Behavior of every existing caller is unchanged (built-in, `unique/`, UI, button icons).
- [X] T004 [P] Create `include/UI/IconDecodeWorker.h` and `src/UI/IconDecodeWorker.cpp` (data-model "Decode worker",
  research R3, R9). Namespace `IntegratedMagic::IconDecodeWorker`; no `RE::`, D3D or ImGui include.
  - `struct Request { std::uint32_t formID{0}; std::string path; int targetPx{0}; };`
  - `struct Result { std::uint32_t formID{0}; std::string path; bool ok{false}; DecodedSvg image; float ms{0.f}; };`
  - `void Submit(Request r);` pushes to a `std::deque<Request>` under a `std::mutex`, notifies a
    `std::condition_variable`, and on the first call starts **one** `std::thread` that is immediately `detach()`ed
    (comment: never a static `std::jthread`, joining under the DLL loader lock can deadlock; the process ends it at
    exit, like the timer thread in `MagicEquip.cpp`).
  - the thread loop: wait for a request, pop it, unlock, time and call `DecodeSvgFile(path, targetPx, image)`, lock and
    push the `Result` to a `std::vector<Result>`.
  - `std::vector<Result> Take(std::size_t max);` moves out at most `max` results, oldest first.
  - All shared state (the mutex, the condition variable, the queue, the results, the "started" flag) in one
    anonymous-namespace `struct State`, reached through a function returning a heap object that is **never freed**:
    `State& GetState() { static auto* s = new State; return *s; }`. Comment: a static object would be destroyed at
    exit while the detached worker may still wait on its condition variable (research R9). No namespace-scope object
    that calls into the game (CLAUDE.md invariant).

**Checkpoint**: the build compiles with the split `LoadSVG`; nothing uses the parser or the worker yet; behavior is
unchanged.

---

## Phase 3: User Story 1 - A Wheeler pack icon shows in its slot (Priority: P1) 🎯 MVP

**Goal**: a spell, shout or power with a file in `wheeler/resources/icons_custom/` and no `unique/` icon shows the
Wheeler icon in the HUD and the popup, graded like every icon.

**Independent Test**: quickstart §1, §2, §3, §5, §7.

- [X] T005 [US1] Declare the Wheeler members in `include/UI/TextureManager.h` (data-model "Wheeler icon index",
  "Wheeler icon entry", "Constants"):
  - public: `static void IndexWheelerIcons();` (comment: once at `kDataLoaded`, spec 016),
    `static void RequestFormIcons(std::span<const RE::FormID> formIDs);`, `static void PumpIconUploads();`;
  - private: `static const Image* FindFormIcon(const RE::TESForm* form);`,
    `static void QueueWheelerIcon(RE::FormID id);`, `static void ApplyCurrentColorGrading(Image& image);`;
  - private: `enum class WheelerIconState : std::uint8_t { Queued, Ready, Failed };`,
    `struct WheelerIcon { WheelerIconState state{WheelerIconState::Queued}; Image image; };`,
    `static inline std::unordered_map<RE::FormID, std::string> wheeler_index_;`,
    `static inline std::map<RE::FormID, WheelerIcon> wheeler_icons_;` (comment: `std::map` keeps node addresses
    stable for the `const Image&` returned to drawers);
  - constants: `static constexpr int kWheelerIconPx = 256;`, `static constexpr std::size_t kMaxIconUploadsPerFrame = 4;`,
    `static inline std::string wheeler_icon_dir_ = R"(.\Data\SKSE\Plugins\wheeler\resources\icons_custom)";`
  - add `#include <span>` and `#include <unordered_map>`.
- [X] T006 [US1] Implement `TextureManager::IndexWheelerIcons()` in `src/UI/TextureManager.cpp` (research R2, R7,
  contract §4):
  - clear `wheeler_index_`; if `wheeler_icon_dir_` does not exist (use the `std::error_code` overloads, no
    exception), `MAGIC_DEBUG_LOG("[TextureManager] Wheeler icons: folder not found ({})", dir)` and return;
  - collect the regular files of the folder (`directory_iterator`, **not** recursive), sort them by lower-cased file
    name;
  - build a `lower-case name → const RE::TESFile*` map of the loaded plugins through the `TESDataHandler` accessors
    `GetLoadedMods()` / `GetLoadedModCount()` and `GetLoadedLightMods()` / `GetLoadedLightModCount()` (they hide the
    `compiledFileCollection` layout); skip null entries;
  - for each file, in order, the first matching reason logs `Wheeler icon ignored: <file> (<reason>)` and skips:
    extension not `.svg` ignoring case → `not svg`; `ParseWheelerIconName` fails → `bad name`; plugin not in the map →
    `plugin not loaded: <plugin>`; `dataHandler->LookupForm(localID, file->GetFilename())` null → `form not found`;
    the form is neither `As<RE::SpellItem>()` nor `As<RE::TESShout>()` → `not a spell, shout or power`; its `FormID`
    already in `wheeler_index_` → `duplicate of <kept file name>` (keep a `FormID → file name` map for this line);
  - otherwise `wheeler_index_.emplace(form->GetFormID(), path.string())`;
  - end with `Wheeler icons: <n> indexed, <m> ignored in <ms> ms (<dir>)` (timer under `#ifdef
    MAGIC_DEBUG_LOGGING`).
- [X] T007 [US1] In `src/plugin.cpp`, `kDataLoaded` case, call `IntegratedMagic::TextureManager::IndexWheelerIcons();`
  right after `IntegratedMagic::SpellCooldownFile::Get().Load();`, with `#include "UI/TextureManager.h"`.
- [X] T008 [US1] Implement the lookup order in `src/UI/TextureManager.cpp` (research R5, data-model "Lookup order"):
  - `FindFormIcon(form)`: return `&` the `stable_form_icons_` match for `MakeStableFormKey(form)`, else the
    `legacy_formid_icons_` match for `form->GetFormID()`, else, if the form is in `wheeler_index_`: call
    `QueueWheelerIcon(id)` and return `&image` when its entry is `Ready`; else `nullptr`.
  - `QueueWheelerIcon(id)`: if no `wheeler_icons_` entry, emplace one `Queued`, call
    `IconDecodeWorker::Submit({id, path, kWheelerIconPx})`, and log `Wheeler icon queued: form=<id:#010x> (<file
    name>)`. Otherwise nothing.
  - `GetSpellIcon(spell)`: `if (const auto* img = FindFormIcon(spell)) return *img;` then today's `ClassifySpell`
    fallback.
  - `GetIconForForm(formID)`: after `LookupByID`, `if (const auto* img = FindFormIcon(form)) return *img;`, then
    today's `TESShout` → `shout`, `SpellItem` → `GetIcon(ClassifySpell(spell))` (not `GetSpellIcon`, which would look
    up again), else `spell_default`.
- [X] T009 [US1] Implement uploads and grading in `src/UI/TextureManager.cpp` (research R3, R6):
  - extract the "wanted grade" computation of `UpdateIconColorGrading` into a local helper returning
    `IconColorGrade` from `StyleConfig::Get()`; `ApplyCurrentColorGrading(image)` calls `UpdateImageColorGrading` with
    it.
  - `UpdateIconColorGrading`: also walk `wheeler_icons_` and grade each `Ready` entry's image.
  - `PumpIconUploads()`: increment a frame counter (a function-local `std::uint64_t`, debug build only, under
    `#ifdef MAGIC_DEBUG_LOGGING`); then `for (auto& r : IconDecodeWorker::Take(kMaxIconUploadsPerFrame))`: find the
    entry (skip if gone); if `r.ok` and `CreateTextureFromPixels(r.image, entry.image)` →
    `ApplyCurrentColorGrading(entry.image)`, state `Ready`, log
    `Wheeler icon ready: frame=<n> form=<id> <file name> <w>x<h>, decoded in <ms> ms`; else state `Failed`
    and `spdlog::error("[TextureManager] Wheeler icon failed to load: {}", r.path)`. A failed entry is never
    resubmitted.
- [X] T010 [US1] In `src/Application/HudController.cpp`, `RenderFrame`, call
  `IntegratedMagic::TextureManager::PumpIconUploads();` before `ImGui::NewFrame()` (textures change only outside
  `NewFrame` … `Render`).
- [X] T011 [US1] Prefetch at load (research R8):
  - `RequestFormIcons(formIDs)` in `src/UI/TextureManager.cpp`: for each non-zero ID, if
    `const auto* form = RE::TESForm::LookupByID(id)`, call `FindFormIcon(form)` and ignore the result. Its side effect
    is exactly the prefetch: it queues the Wheeler icon only when the form has no `unique/` icon and is indexed, and
    only once (T008).
  - `src/plugin.cpp`, `kPostLoadGame`, after each `ApplySlotsToConfig(...)` call that applies found slots: collect
    `slots.left`, `slots.right` and `slots.shout` into one `std::vector<RE::FormID>` and call
    `IntegratedMagic::TextureManager::RequestFormIcons(ids)`.
- [X] T012 [US1] Build `release`, then `debug` last, inside the VS environment (`vcvars64.bat`, then
  `cmake --build build/release`, then `cmake --build build/debug`). Both with 0 warnings; fix any C4189 / C4100 from
  debug-only values.
- [X] T013 [US1] **(in-game, user)** Run quickstart §1, §2, §3, §5 and §7 on the debug build; check the log lines of
  contract §4.

**Checkpoint**: US1 works on its own: Wheeler icons show, are graded, load without stutter; files with bad names are
ignored with their reason.

---

## Phase 4: User Story 2 - The player's own unique icon still wins (Priority: P1)

**Goal**: a `unique/` icon always beats the Wheeler one; with neither, the built-in icon is as before.

**Independent Test**: quickstart §4.

- [X] T014 [US2] Add the source log in `src/UI/TextureManager.cpp` (contract §4), debug build only (whole block under
  `#ifdef MAGIC_DEBUG_LOGGING`): a function-local `std::unordered_map<RE::FormID, const char*>` of the last source
  logged per form; in `GetSpellIcon` and `GetIconForForm`, compute the source (`unique` from the stable map,
  `unique (legacy)` from the legacy map, `wheeler` from a `Ready` Wheeler entry, else `built-in`) and log
  `icon source: form=<id:#010x> -> <source>` when it differs from the last one logged (so a form logs `built-in` then
  `wheeler` once its upload is done, and nothing per frame). To get the source without repeating the lookups, let
  `FindFormIcon` take an optional `const char** source` out-parameter.
- [X] T015 [US2] Review `FindFormIcon` and `RequestFormIcons` against FR-004: a form with any `unique/` icon is never
  queued for Wheeler decoding (no `Wheeler icon queued` line, no memory used).
- [X] T016 [US2] **(in-game, user)** Run quickstart §4.

**Checkpoint**: US1 and US2 both hold; the log shows each form's source.

---

## Phase 5: User Story 3 - A player with no Wheeler icons sees no change (Priority: P2)

**Goal**: with no Wheeler folder or an empty one, icons, logs and start-up are as before.

**Independent Test**: quickstart §6.

- [X] T017 [US3] Review the no-folder path (FR-009): with `wheeler_index_` empty, `FindFormIcon` does one empty-map
  lookup and no queueing; `PumpIconUploads` returns at once (the worker was never started, `Take` on an empty list);
  `IndexWheelerIcons` writes only `folder not found` (debug), or `0 indexed, 0 ignored` for an empty folder; no
  `spdlog::warn` / `error` on either path. Also check FR-010: no code path opens a Wheeler file for writing, renames
  or deletes one (only `directory_iterator` and the worker's read).
- [X] T018 [US3] **(in-game, user)** Run quickstart §6.

**Checkpoint**: all stories hold.

---

## Phase 6: Polish & cross-cutting concerns

- [X] T019 [P] Update `.claude/CLAUDE.md` (research R10, Constitution II and the merge gate):
  - HUD / UI section, after `SlotCooldownTracker`: an **Icon sources (spec 016)** paragraph: the order (`unique/`
    stable and legacy → Wheeler `icons_custom/` → built-in), the file name `FID_<plugin>_0X<local ID>.svg` (last
    `_0x`, any case), the index at `kDataLoaded` (`IndexWheelerIcons`, runtime `FormID`, spells and shouts only,
    sorted, first wins), the decode worker (detached thread, no `RE::`/D3D) and `PumpIconUploads` (4 per frame, from
    `HudController::RenderFrame`, graded at upload), the prefetch at `kPostLoadGame`, and the log lines;
  - Common tasks table: a row "A slot shows the wrong icon, or a Wheeler icon is missing" → `src/UI/TextureManager.cpp`
    (`IndexWheelerIcons`, `FindFormIcon`, `PumpIconUploads`), `src/UI/WheelerIconName.cpp`,
    `src/UI/IconDecodeWorker.cpp`; check the `Wheeler icon ignored:` and `icon source:` lines first
    (`specs/016-wheeler-icon-compat/`).
  - Key singletons / Invariants: add "Textures are created only on the main thread; `IconDecodeWorker` never
    touches `RE::`, D3D or `MagicState`".
- [X] T020 [P] In `CMakeLists.txt`, set `project(IntegratedMagic VERSION 1.7.0 LANGUAGES CXX)` (MINOR: a feature, no
  INI or persisted-format change).
- [X] T021 Run `clang-format -i` on the changed and new files (`include/UI/WheelerIconName.h`,
  `src/UI/WheelerIconName.cpp`, `include/UI/SvgDecode.h`, `include/UI/IconDecodeWorker.h`,
  `src/UI/IconDecodeWorker.cpp`, `include/UI/TextureManager.h`, `src/UI/TextureManager.cpp`,
  `src/Application/HudController.cpp`, `src/plugin.cpp`) and check the diff only touches this feature's lines.
- [X] T022 Final builds: `debug`, then `release` last if the user wants to play or publish (the debug DLL is the one
  for validation). Both with 0 warnings.
- [X] T023 Update `specs/016-wheeler-icon-compat/spec.md` `**Status**`: implemented, the build state, and which
  quickstart sections passed in game.

---

## Dependencies & Execution Order

### Phase dependencies

- **Foundational** (T001–T004): T003 before T004 (the worker calls `DecodeSvgFile`); T001 and T002 independent. T002
  can change T004's design (serialize decodes), so finish it before T004.
- **US1** (T005–T013): needs all of Phase 2. T005 → T006, T008, T009, T011; T006 → T007; T008 → T009 → T010; T011
  after T008. T012 after T005–T011; T013 after T012.
- **US2** (T014–T016): after T008 (it extends `FindFormIcon`).
- **US3** (T017–T018): after US1 code (T005–T011).
- **Polish**: T019, T020 any time after the design is final; T021–T023 last.

### User story dependencies

- **US1**: the MVP; depends only on Phase 2.
- **US2**: its order comes from US1's `FindFormIcon`; it adds the log and the validation.
- **US3**: a review of US1's paths for the no-folder case.

### Parallel opportunities

- T001, T002, T003 in parallel (different files); T004 after T002 and T003.
- T019 and T020 in parallel with anything after T005.
- In-game runs T013, T016, T018 share one debug build and one session.

## Parallel Example: Phase 2

```text
Task: "T001 ParseWheelerIconName in include/UI/WheelerIconName.h, src/UI/WheelerIconName.cpp"
Task: "T002 nanosvg thread-safety check, note in research.md R9"
Task: "T003 DecodeSvgFile / CreateTextureFromPixels split in src/UI/TextureManager.cpp"
```

## Implementation Strategy

### MVP first (US1)

1. Phase 2: T001–T004.
2. US1: T005–T012; the user runs T013.
3. **Stop and validate**: the 29 I4 shout icons show in slots.

### Incremental delivery

1. US1 → Wheeler icons work.
2. US2 → the source log; confirm `unique/` wins (T016).
3. US3 → confirm no change without Wheeler (T018).
4. Polish: T019–T023. Build `release` last to play or publish.

## Notes

- Commit after each phase with Conventional Commits, e.g. `feat(HUD): :sparkles: use icons made for Wheeler`.
- The in-game tasks are the user's; the implementer stops at them and reports what to run.
