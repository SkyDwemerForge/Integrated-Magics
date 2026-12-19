---

description: "Task list for spec 023: language files"
---

# Tasks: Language Files

**Input**: Design documents from `specs/023-language-files/`

**Prerequisites**: [plan.md](plan.md), [spec.md](spec.md), [research.md](research.md), [data-model.md](data-model.md),
[contracts/language-file.md](contracts/language-file.md), [contracts/menu-font.md](contracts/menu-font.md),
[quickstart.md](quickstart.md)

**Tests**: no automated harness (constitution VI). The translation check is the tool's `--check`; acceptance is the
in-game [quickstart.md](quickstart.md), run on the **debug** build (built last).

**Organization**: grouped by user story (spec.md): US1 choose a language (P1), US2 the language's font (P1), US3 add a
language by dropping a file (P2), US4 existing translations keep working (P3).

## Format: `[ID] [P?] [Story] Description`

- **[P]**: can run in parallel (different files, no dependency on an unfinished task)
- **[Story]**: US1-US4

---

## Phase 1: Setup (data files and the tool)

**Purpose**: the conversion tool and the two files converted from today's text, so the plugin has data to load.

- [X] T001 Create `tools/strings_to_language_json.py` per [contracts/language-file.md](contracts/language-file.md) "Conversion script": `python tools/strings_to_language_json.py <in.txt> <out.json> --name <self-name> [--font <file>]` (positional, no subcommand) parses like `src/UI/Strings.cpp` today (`#` comment lines skipped, split at the first `=`, key and value trimmed, `\n` / `\t` / `\\` turned into characters, later duplicates win) and writes `{"formatVersion": 1, "language", "font", "strings"}` in that order, keys in file order, `ensure_ascii=False`, 2-space indent, UTF-8 without BOM, LF; `python tools/strings_to_language_json.py --check <ref.json> <lang.json>` prints keys missing / extra and values whose `{}` count or `##` suffix differs from the reference, exit code 1 when any placeholder or `##` mismatch is found (missing keys alone exit 0 with a report)
- [X] T002 [P] Generate `SKSE/Plugins/IntegratedMagics/resources/languages/en.json` from `SKSE/Plugins/IntegratedMagic_Strings.txt` with `--name "English"` and no font; verify with a short script that every key/value pair equals what the old loader would produce (same count of keys)
- [X] T003 [P] Generate `SKSE/Plugins/IntegratedMagics/resources/languages/zh.json` from `packaging/optional/chinese-simplified/SKSE/Plugins/IntegratedMagic_Strings.txt` with `--name "简体中文" --font NotoSansSC-Regular.ttf`; run `--check en.json zh.json` and fix any placeholder or `##` mismatch it reports in `zh.json`

---

## Phase 2: Foundational (strings registry and the saved choice)

**Purpose**: the plugin reads the language files and knows the saved choice. Blocks every story.

- [X] T004 Rewrite the API in `include/UI/Strings.h`: keep `std::string Get(std::string_view key, std::string_view fallback)`; add `struct LanguageInfo { std::string id, name, font; std::size_t textCount; }`, `void LoadLanguages(std::string_view wantedId)` (replaces `Load()`), `const std::vector<LanguageInfo>& Languages()`, `const LanguageInfo* Active()` (nullptr = built-in English), `bool SetActive(std::string_view id)`, `std::uint32_t Version()`, `std::string_view ActiveGlyphText()` (the active pack's name + every value, data-model `glyphText`), `std::span<const char32_t> ActiveSampleGlyphs()` (up to 4 first non-ASCII code points of the name, data-model `sampleGlyphs`)
- [X] T005 Implement `src/UI/Strings.cpp` per data-model `LanguagePack` / `LanguageRegistry` and [contracts/language-file.md](contracts/language-file.md): folder `GetThisDllDir() / "IntegratedMagics/resources/languages"`, `*.json` only, not recursive, sorted by lower-cased file name; `nlohmann::json::parse(text, nullptr, false)` (skip a UTF-8 BOM); `id` = lower-cased stem; `name` "trimmed; empty or missing → the file stem"; `font` "a file name only (no `/`, `\`, `..`); empty or missing → no font"; `strings` "string values only; other types skipped (debug log); empty keys skipped"; order `en` first then by `id`; `Get` reads the active pack, else returns `fallback`; `SetActive` swaps the active pack, increments `version`, logs `[Strings] language switch: <old> -> <new>`; with no valid file the active pack is none (built-in English). Every log line of the contract's "Validation at load" and "Startup and switch logs" tables, with the exact texts, including the once-per-start `[Strings] languages loaded: <n> file(s), <m> skipped in <ms> ms` (SC-004, timed with `std::chrono::steady_clock` around the folder scan and parse). The old file: if `GetThisDllDir() / "IntegratedMagic_Strings.txt"` exists, log always `[Strings] IntegratedMagic_Strings.txt is no longer read (spec 023): convert it with tools/strings_to_language_json.py`; it is never read
- [X] T006 [P] Add `std::string language{"en"}` to `MagicConfig` in `include/Config/Config.h` and, in `src/Config/Config.cpp`, load `[General] Language` (trimmed, lower-cased, empty → `en`), write it in `Save()` with the other `[General]` keys, and add `void SaveLanguage()` that loads `IniPath()` with SimpleIni, sets only `[General] Language` and saves the file (no other key written)
- [X] T007 [P] Add `[[nodiscard]] virtual std::string Language() const = 0;` to `IHudSettings` in `include/Config/Ports/HudSettings.h` and implement it in `include/Config/ConfigAdapter.h` / `src/Config/ConfigAdapter.cpp` (`return Cfg().language;`)
- [X] T008 In `src/plugin.cpp` `kDataLoaded`: move `GetMagicConfig().Load()` before the strings, replace `Strings::Load()` with `Strings::LoadLanguages(GetMagicConfig().language)`, keep `MENU::Register()` after it (it reads `SectionName`); check that nothing in `MagicConfig::Load` calls `Strings::Get`; grep the repository for other `Strings::Load(` callers and update them

**Checkpoint**: both presets build; in game the menu shows English from `en.json` (quickstart §1).

---

## Phase 3: User Story 1 - Choose the mod's language in game (Priority: P1) 🎯 MVP

**Goal**: the General tab lists the languages and switches at once; the choice is saved.

**Independent Test**: quickstart §2: pick Português, every tab changes on the next frame, `Language = pt` is the only
INI change, a restart keeps it.

- [X] T009 [US1] In `src/UI/MENU.cpp` `DrawGeneralTab`, add at the top a `SeparatorText` `Strings::Get("Language_Label", "Language")` and a combo listing `Strings::Languages()` as `<name> (<id>)` (research R10), the active one marked; with no language listed, one disabled entry `English (built-in)`. On a pick: `Strings::SetActive(id)`, `cfg.language = id`, `cfg.SaveLanguage()` (do **not** set `dirty`, so other unsaved edits stay unsaved), then the US2 font switch (T017). Keep the SKSE menu pair rule (`BeginCombo` / `EndCombo` only when open; `PushID` / `PopID` unconditional)
- [X] T010 [P] [US1] Add the new keys to `en.json` and `zh.json` (and later `pt.json`): `Language_Label`, `Tooltip_Language` ("The language of the mod's menu and HUD text. Files: SKSE/Plugins/IntegratedMagics/resources/languages/"); Chinese values for `zh.json`
- [X] T011 [US1] In `src/UI/MENU.cpp` `AtlasIconLabel`, keep the cache with the `Strings::Version()` it was built with and clear it when the version differs (data-model "Text caches"); grep `src/UI` and `src/Application` for any other `static` holding a `Strings::Get` result and key it the same way
- [X] T012 [US1] On a switch (in the T009 pick handler), call `SKSEMenuFramework::RenameSection(<old SectionName>, <new SectionName>)` when the two differ and log (debug) `[UI] section rename <ok|failed> '<old>' -> '<new>'` ([contracts/menu-font.md](contracts/menu-font.md) "Section name")
- [X] T013 [US1] Read the saved choice at start: `LoadLanguages(wanted)` activates `wanted` if listed (`active language: <id> (saved)`), else `en` (`(default)` when the INI had no key, `(fallback)` with the always-on `language '<id>' not found, using '<en|built-in>' (saved choice kept)` otherwise), and never rewrites the INI (FR-010) in `src/UI/Strings.cpp`

**Checkpoint**: quickstart §2 passes with `en` and `zh` (Chinese may show boxes until US2).

---

## Phase 4: User Story 2 - The language brings its own font (Priority: P1)

**Goal**: the HUD and popup use the language's font with its characters; the mod's page pushes it through the framework.

**Independent Test**: quickstart §0 and §3: Chinese on the HUD with no `RangeChineseSimplified`; the page in Chinese with
the framework's Chinese glyph language on, the notice with it off.

- [X] T014 [US2] In `include/UI/FontLoader.h` / `src/UI/FontLoader.cpp` add `void SetLanguageFont(std::string_view fontFile, std::string_view glyphText, bool async)` and `void OnFontBytes(const std::string& path, std::vector<std::uint8_t> bytes, bool ok)` per [contracts/menu-font.md](contracts/menu-font.md) "HUD and popup" and data-model "FontLoader additions": resolve the file (`GetThisDllDir() / "Fonts" / file`, then `GetThisDllDir() / "IntegratedMagics/resources/fonts" / file`), store `g_wantedFontPath` and the glyph text; empty `fontFile` = reuse `g_baseFontData` (the `[Font] Path` / bundled bytes kept from `LoadFontsFromConfig`) with no read; `async = false` (only at `kDataLoaded`) reads the file at once into `g_pendingFontData`; `async = true` (the menu click) submits `IconDecodeWorker::Submit({.path = <resolved>, .kind = RequestKind::FontFile})` and does no file I/O. `OnFontBytes` drops a result whose path is not `g_wantedFontPath` (a newer switch), else stores the bytes as pending; a missing file (resolution fails, or `ok = false`) logs always `[HUD] FontLoader: language font '<font>' not found, using '<path>'` and falls back to `g_baseFontData`. Size stays `[Font] Size` (FR-015)
- [X] T015 [US2] Add `RequestKind::FontFile` to `include/UI/IconDecodeWorker.h` and handle it in `src/UI/IconDecodeWorker.cpp` exactly like `RawFile` (bytes only, no game / D3D / ImGui state); in `src/UI/TextureManager.cpp` `PumpIconUploads`, hand every `FontFile` result to `FontLoader::OnFontBytes(r.path, std::move(r.bytes), r.ok)` instead of the atlas path (it does not count against `kMaxIconUploadsPerFrame` texture creations)
- [X] T016 [US2] In `src/UI/FontLoader.cpp` `RebuildIfNeeded`: when `g_languageFontPending` is set, move `g_pendingFontData` (or `g_baseFontData`) into `g_fontData` and rebuild at once (no 0.25 s settle), before `ImGui_ImplDX11_NewFrame` as today. `AddFamily` uses one glyph range for the whole family, built with `ImFontGlyphRangesBuilder`: `GetGlyphRangesDefault()` + `AddText(glyphText)` + the ranges of every `[Font] Range*` option that is on (replacing the separate merges), kept in a file-scope `ImVector<ImWchar>` that lives as long as the atlas; `TexDesiredWidth = 4096` when more than 256 built code points are at or above U+2E80, else 0; the spec 011 size guard and name font unchanged. `LoadFontsFromConfig` stores its bytes in `g_baseFontData` too, and if a `SetLanguageFont` came first (D3D init late) uses the pending bytes. Log (debug) `[HUD] FontLoader: language font '<file|none>' from '<path>', <n> glyph code point(s)`
- [X] T017 [US2] Call `FontLoader::SetLanguageFont(active font, Strings::ActiveGlyphText(), false)` after `LoadLanguages` in `src/plugin.cpp` `kDataLoaded`, and `SetLanguageFont(..., true)` after `SetActive` in the T009 pick handler in `src/UI/MENU.cpp`
- [X] T018 [US2] In `src/UI/MENU.cpp` `DrawSettings`, per [contracts/menu-font.md](contracts/menu-font.md) "Settings page": with an active `font`, `const int before = ImGuiMCP::GetCurrentContext()->FontStack.Size;` `SKSEMenuFramework::PushFont(<file>)`, if the size did not grow `PushFont(<stem>)`, `const bool pushed = FontStack.Size > before;` draw the page, `if (pushed) ImGuiMCP::PopFont();` before every return path of `DrawSettings` (restructure so there is exactly one exit after the push). Log (debug, on change only) `[UI] page font '<font>': pushed=<0|1> as '<name>' glyphs=<ok|missing>`
- [X] T019 [US2] In `src/UI/MENU.cpp` `DrawGeneralTab`, under the language combo: test `ImGuiMCP::ImFontManger::FindGlyphNoFallback(ImGuiMCP::GetFont(), c)` (the header's spelling, exported as `ImFont_FindGlyphNoFallback`) for each of `Strings::ActiveSampleGlyphs()`; if any is null, show in gold the built-in English notice of the contract (never from the language file), with the "put `<font>` in Data/SKSE/Plugins/Fonts/" part only when the push failed (share the T018 result through a file-scope variable set each frame)

**Checkpoint**: quickstart §0 and §3 pass; record in [research.md](research.md) R1 whether the framework names folder fonts by file name or stem.

---

## Phase 5: User Story 3 - Add a language by dropping a file (Priority: P2)

**Goal**: any valid file in the folder is listed; broken files never block the others.

**Independent Test**: quickstart §4.

- [X] T020 [US3] Review `src/UI/Strings.cpp` against every row of the [contracts/language-file.md](contracts/language-file.md) "Validation at load" table (broken JSON, root not an object, `strings` missing or not an object, non-string values, empty keys, `font` with a separator or `..`, two stems equal ignoring case, no valid file, `formatVersion` above 1 loaded with a debug log) and make each produce exactly its result and log line
- [X] T021 [P] [US3] Write `SKSE/Plugins/IntegratedMagics/resources/languages/README.md`: how to add a language (copy `en.json`, set `language`, optional `font`, translate values, keep `{}` / `##` / key names, run `--check`), the font folders (research R3), the Chinese font `NotoSansSC-Regular.ttf` (Google Fonts, SIL OFL 1.1, put it in `Data/SKSE/Plugins/Fonts/`) and the SKSE Menu Framework Chinese glyph language for the menu page

**Checkpoint**: quickstart §4 passes.

---

## Phase 6: User Story 4 - Existing translations keep working (Priority: P3)

**Goal**: English unchanged, Chinese available, Portuguese new; the old file retired.

**Independent Test**: quickstart §1, §2 (Portuguese), §5.

- [X] T022 [US4] Write `SKSE/Plugins/IntegratedMagics/resources/languages/pt.json`: `"language": "Português"`, no font, exactly the 378 keys of `en.json` (plus the T010 keys), translated to Brazilian Portuguese (FR-016a: every `{}`, line break and `##` ID kept in the same order; key names such as `Shift`, `LT`, `M4`, `RT` not translated; no `AtlasIcon_*` / `Atlas_*` keys, which show their raw names as in English); work in key order, in chunks, writing the file with the tool's writer conventions (UTF-8, LF, 2-space indent)
- [X] T023 [US4] Run `python tools/strings_to_language_json.py --check SKSE/Plugins/IntegratedMagics/resources/languages/en.json SKSE/Plugins/IntegratedMagics/resources/languages/pt.json` until it reports no missing key and no mismatch (SC-006)
- [X] T024 [US4] Remove `SKSE/Plugins/IntegratedMagic_Strings.txt` and `packaging/optional/chinese-simplified/` with `git rm` (FR-017); grep the repository for `IntegratedMagic_Strings` and `chinese-simplified` and update every remaining reference (code comments, `README.md`, `SKSE/Plugins/README.md`, `.claude/CLAUDE.md`); specs 022 and earlier are history and stay unchanged
- [X] T025 [US4] In the MO2 mod "Integrated Magic" (`D:/ModdingSkyrim/MO2/mods/Integrated Magic/SKSE/Plugins/`): copy `IntegratedMagics/resources/languages/` (three JSON + README) and remove `IntegratedMagic_Strings.txt` after showing the user what is removed; the old test mod "IM - Chinese", if present, is left for the user to disable

**Checkpoint**: quickstart §1, §2 (Portuguese), §5 pass.

---

## Phase 7: Polish & Cross-Cutting Concerns

- [X] T026 [P] Update `.claude/CLAUDE.md`: the "Chinese text and search" block (the optional file is gone; language files, `NotoSansSC`, the framework glyph language), a new "Language files (spec 023)" block (folder, `Strings` registry API, `[General] Language`, `SaveLanguage`, `Version()` caches, page font push with the font stack check, HUD glyph ranges from the text, logs), the Config section (`[General] Language`), and a "Common tasks → files" row ("menu text in the wrong language, a language missing from the list, boxes instead of characters": `src/UI/Strings.cpp`, `src/UI/FontLoader.cpp`, `src/UI/MENU.cpp`; check the `[Strings]`, `language font` and `page font` lines first)
- [X] T027 [P] Update `README.md` (languages section: choosing, adding, the Chinese font) and `SKSE/Plugins/README.md` (the languages folder instead of the strings file)
- [X] T028 [P] Bump `project(IntegratedMagic VERSION 1.8.0 ...)` to `1.9.0` in `CMakeLists.txt` (research R12)
- [X] T029 Build the `release` preset, then the `debug` preset last (0 warnings each; values used only by debug logs `[[maybe_unused]]`); confirm the debug DLL is the one in the MO2 mod folder
- [X] T030 In game, quickstart §0 (framework font name) and §1 (English baseline); review the log (confirmed by the user in game, 2026-12-19)
- [X] T031 In game, quickstart §2 (pick a language) and §3 (Chinese and fonts); review the log (confirmed by the user in game, 2026-12-19)
- [X] T032 In game, quickstart §4 (files dropped and broken), §5 (old strings file) and §6 (section name, edge cases); review the log (confirmed by the user in game, 2026-12-19)
- [X] T033 In game, quickstart §7 (regression); review the log (confirmed by the user in game, 2026-12-19)

---

## Dependencies & Execution Order

### Phase Dependencies

- **Setup (T001-T003)**: none; T002 and T003 need T001.
- **Foundational (T004-T008)**: T005 needs T004; T008 needs T005 and T006. Blocks every story.
- **US1 (T009-T013)**: after Foundational. T012 and the T009 hook point build on T009.
- **US2 (T014-T019)**: after Foundational; T015 with T014; T017 needs T014/T015/T016 and T009; T019 needs T018 and T009.
- **US3 (T020-T021)**: after Foundational; independent of US1/US2.
- **US4 (T022-T025)**: T022 needs T002 (and T010's keys); T023 needs T022 and T001; T024 after T002/T003 exist; T025
  after T022-T024.
- **Polish (T026-T033)**: after the stories; T029 before T030-T033; T030-T033 in order.

### User Story Dependencies

- US1 and US2 are both P1; US2 uses US1's pick handler (T009) as its switch point, so do US1 first.
- US3 and US4 do not depend on each other.

### Parallel Opportunities

- T002 / T003 (different data files).
- T006 / T007 (config field vs. port), after T004-T005 or alongside them.
- T010 with T011-T013 (data file vs. code).
- T021 alongside any code task.
- T026 / T027 / T028 (different files).

---

## Parallel Example: Setup and Foundational

```text
Task: "Generate en.json from SKSE/Plugins/IntegratedMagic_Strings.txt (T002)"
Task: "Generate zh.json from the spec 022 Chinese strings file (T003)"
Task: "Add MagicConfig::language and SaveLanguage in include/Config/Config.h, src/Config/Config.cpp (T006)"
Task: "Add IHudSettings::Language in include/Config/Ports/HudSettings.h and the adapter (T007)"
```

## Parallel Example: User Story 1

```text
Task: "Add Language_Label / Tooltip_Language to en.json and zh.json (T010)"
Task: "Language combo in DrawGeneralTab, src/UI/MENU.cpp (T009)"
```

---

## Implementation Strategy

### MVP First (User Story 1)

1. Phase 1 + Phase 2 → English loads from `en.json` (quickstart §1).
2. Phase 3 (US1) → switch between `en` and `zh` in game (quickstart §2).
3. **Stop and validate** on the debug build.

### Incremental Delivery

1. US2 → fonts (quickstart §0 settles research R1, then §3).
2. US3 → robustness of dropped files (§4).
3. US4 → Portuguese, old file retired (§5).
4. Polish → docs, version, builds, full quickstart.

---

## Notes

- Never commit unless the user asks; when asked, commit with explicit paths (`git commit -- <paths>`).
- Debug build last; validation in game on the debug build.
- The SKSE menu pair rule (spec 006) applies to the combo (T009) and the font push (T018).
