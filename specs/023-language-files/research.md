# Research: Language Files (spec 023)

## R1. Drawing the mod's settings page with the language's font

**Facts found** (SKSE Menu Framework 3, the build installed in MO2, and `extern/SKSEMenuFramework/SKSEMenuFramework.h`):

- The framework uses Dear ImGui **1.90.8** with a classic, static font atlas: fonts are added and the atlas built
  before `NewFrame`; between `NewFrame` and `Render` the atlas is locked. Our page callback runs inside the frame.
- It loads fonts from `Data/SKSE/Plugins/Fonts/` (`FontManager.cpp`, strings `Data/SKSE/Plugins/Fonts/`,
  `Fonts##Selector`, `Font '{}' is not loaded for the selected size.`) and from the game's SWF fonts.
- **In-game result (2026-12-19)**: with `NotoSansSC-Regular.ttf` in that folder, `PushFont` took neither the file name
  nor the stem (`[UI] page font ... pushed=0`). The page shows Chinese once `EnableChinese = true` (`glyphs=ok`).
- **In-game result (2026-12-25)**: with `EnableChinese = true` but the font moved to the mod's own fonts folder, the page
  showed "?" (`glyphs=missing`): the framework had only the game's font (`DFMing-B5`, Traditional). So the page needs the
  file in `Data/SKSE/Plugins/Fonts/`, where the HUD finds it too. A refused `PushFont` logs two warnings per call in the
  framework's log, so it is not repeated every frame.
- **In-game result (2026-12-26)**: with the file back in `Data/SKSE/Plugins/Fonts/`, the framework logged no refusal and
  the first page frame had `glyphs=ok`, yet `pushed=0`: `PushFont` takes the font by name, and `FontStack.Size`, read
  through the header's `ImGuiContext`, does not show it. So the 2026-12-19 reading above ("took neither") was wrong, and
  each such push was left without a pop. The test is now `GetFont()` before and after the push.
- It exports `PushFont(const char* name)` (wrapper `SKSEMenuFramework::PushFont(std::string)`) to push one of *its*
  fonts by name, plus the raw `ImGuiMCP::PushFont(ImFont*)` / `PopFont()`.
- Glyph ranges are global framework settings (`[Fonts] EnableChinese`, `EnableJapanese`, ... in
  `SKSEMenuFramework.ini`, `Settings.GlyphLanguage` in its menu). A folder font is built with those ranges.
- The header defines `ImGuiContext` with `FontStack` (`ImGuiMCP::GetCurrentContext()`), and
  `ImGuiMCP::ImFont_FindGlyphNoFallback` is exported.

**Decision**: the page calls `SKSEMenuFramework::PushFont(<language font>)` at the start of `DrawSettings` and pops it
at the end, only if the push happened. "Pushed" is decided by comparing `GetCurrentContext()->FontStack.Size` before
and after the call (a `const` local, so the pop is the SKSE menu pair rule of spec 006). Whether the framework's name
for a folder font is the file name or its stem is checked once in game (quickstart §0); the code tries the file name,
then the stem, each with the stack check, so a wrong guess never leaves an unbalanced stack.

The glyph check: with a font pushed (or not), the page tests `FindGlyphNoFallback` on the current font for the first
non-ASCII characters of the language's self-name (up to 4). A missing glyph shows the FR-011a notice, built-in English
text, never from the language file (the font cannot draw it).

**Rationale**: it is the only supported way to change the font inside another mod's ImGui context. The page never
touches the framework's atlas.

**Alternatives considered**:
- *Add our font to the framework's atlas* (`ImFontAtlas_AddFontFromMemoryTTF` on the shared `io.Fonts`): the atlas is
  locked during our callback, and the framework builds and uploads its atlas itself ("Could not upload the {} x {}
  font atlas", "Kept the previous font atlas"); changing another mod's atlas risks breaking every page. Rejected.
- *Draw the page's text with our own ImGui context*: two contexts in one window is not possible. Rejected.
- *Keep the framework's font for the page* (Q1 option A): the user chose B.

**Consequence for the spec**: Chinese on the page needs the framework's Chinese glyph language on; the spec's FR-011a,
FR-013 and SC-007 were updated (Clarifications).

## R2. HUD glyphs from the language's texts

**Decision**: the HUD font (our own ImGui 1.89.1 context, `FontLoader`) gets glyph ranges built with
`ImFontGlyphRangesBuilder`: the default range, every character of the active language's values and self-name, plus the
ranges of the `[Font] Range*` options that are on. The built `ImVector<ImWchar>` lives in `FontLoader` as long as the
atlas. `TexDesiredWidth = 4096` when the built ranges hold more than 256 code points above U+2E80 (CJK), else 0, so the
spec 022 rule keeps its meaning.

**Rationale**: `zh.json` uses 1,161 distinct characters at or above U+2E80; the full `ChineseSimplifiedCommon` range is about
2,500 plus punctuation. Building from the text keeps the atlas small (the spec 011 size guard stays) and needs no option.

**Alternatives**: turning `RangeChineseSimplified` on automatically when a language "is Chinese" (needs a script field
and builds glyphs never shown); a `ranges` field in the file (one more thing for translators to get wrong). Rejected.

## R3. Where the font file lives

**Amended 2026-12-19**: every font of the mod lives in `Data/SKSE/Plugins/IntegratedMagics/resources/fonts/`, looked
up first, then `Data/SKSE/Plugins/Fonts/`. The language font is **merged** into the `[Font] Path` font (ImGui
`MergeMode`, same glyph range): the HUD font keeps Latin letters and digits, the language font fills only what it
lacks (the Chinese characters). The first design replaced the HUD font, so Latin text changed too.

**Original decision**: a language's `font` is a file name. The HUD looks for it in `Data/SKSE/Plugins/Fonts/` first, then in
`Data/SKSE/Plugins/IntegratedMagics/resources/fonts/`; the page can only use it from the first folder (R1). Fallback:
`[Font] Path`, then the bundled `FuturaStd-Book.otf`, then ImGui's font (the spec 022 chain and warnings).

`en.json` and `pt.json` name no font: the HUD keeps `[Font] Path`, the page keeps the framework's font. Portuguese needs
only Latin-1, which FuturaStd and the framework's Futura have.

## R4. The Chinese font

**Decision**: `zh.json` names `NotoSansSC-Regular.ttf` (Google Noto Sans SC, SIL Open Font License 1.1). It is **not**
bundled in the repository or the main archive (about 10 MB for one weight); the language README and the Nexus page say
where to download it and to put it in `Data/SKSE/Plugins/IntegratedMagics/resources/fonts/` (amended 2026-12-19). Without it, Chinese falls back per R3 (boxes on the
HUD) and the log names the missing file.

**Alternatives**: bundling it (archive grows from a few MB to 15+ MB for a minority of players; can be revisited, the
OFL allows it); `msyh.ttc` from Windows (not redistributable, a `.ttc` the framework's folder scan may not list).

## R5. The language file format

**Decision**: UTF-8 JSON, one object:

```json
{
  "formatVersion": 1,
  "language": "English",
  "font": "",
  "strings": { "SectionName": "Integrated Magic", "Tab_General": "General" }
}
```

`language` and `font` first (the converter writes them first), then `strings`. JSON escapes replace the old `\n` /
`\t` / `\\` handling: a value's `\n` is a JSON escape for a line break, so FR-004 holds with no extra processing.
Format details and validation: [contracts/language-file.md](contracts/language-file.md).

**Rationale**: `nlohmann::json` is already a dependency (presets). Keys stay the same as today, so `Strings::Get(key,
fallback)` call sites do not change.

## R6. Loading, memory and switching

**Decision**:
- `Strings::LoadLanguages()` at `kDataLoaded` lists `resources/languages/*.json` (not recursive), parses each, keeps
  every valid one in memory (`LanguagePack {id, name, font, strings}`), then activates the saved choice. Ten files of
  today's size are about 1 MB of text; nothing is read again while playing.
- `Strings::Get` reads the active pack; a missing key returns the built-in English fallback (as today).
- A switch (`Strings::SetActive(id)`, menu click, main thread) swaps the active pack and bumps `Strings::Version()`.
  Caches of translated text (`AtlasIconLabel` in `MENU.cpp`) are rebuilt when the version changes.
- `kDataLoaded` order: `GetMagicConfig().Load()` moves before `Strings::LoadLanguages()`, so the saved choice is known.
  `MagicConfig::Load` reads no string.
- The old `IntegratedMagic_Strings.txt` next to the DLL is not read; if it exists, one always-on warning names it and
  `tools/strings_to_language_json.py`.

**Thread**: `Strings::Get` runs on the Present / menu thread (the main thread); the switch runs in the menu callback on
the same thread. No lock.

## R7. The HUD font switch

`FontLoader` reads the font file once at D3D init (`LoadFontsFromConfig`), which happens before `kDataLoaded`.

**Decision**: `FontLoader::SetLanguageFont(fontFile, glyphText, async)`:

- **At `kDataLoaded`** (`async = false`, a load event, not the frame path): resolves and reads the font file at once, so
  the first frame of the main menu already has the language's font.
- **On a switch** (`async = true`, a menu click inside the Present frame): resolves the path and submits an
  `IconDecodeWorker` request of a new kind `RequestKind::FontFile` (bytes only, like `RawFile`); the click does no file
  I/O. `TextureManager::PumpIconUploads`, the single consumer of the worker's results, hands a `FontFile` result to
  `FontLoader::OnFontBytes(path, bytes)`, which stores it as pending; the next `RebuildIfNeeded` (Present thunk, before
  `NewFrame`, spec 011) swaps it into `g_fontData` and rebuilds, no settle time. A failed read logs the missing-font
  warning and keeps the `[Font] Path` chain. A newer switch supersedes an older read still in flight (the result's path
  is compared with the wanted one).
- A language with no font (`en`, `pt`) needs no read: the `[Font] Path` buffer loaded at init is kept in memory and
  reused; only the glyph ranges change, and the rebuild is immediate.

Size stays `[Font] Size`. A preset theme or a `styles.ini` change of `[Font] Path` keeps working when the active
language names no font.

**Rationale**: constitution technical constraint "Frame budget": no file I/O on the frame path. Spec 022 read a preset
on the Import click and justified it; a 10 MB font is a visible hitch, and the worker already reads files for the atlas
DDS (spec 022), so no new thread or dependency.

**Alternatives**: a synchronous read on the click with a Complexity Tracking entry (a hitch of tens of ms); preloading
every language's font at `kDataLoaded` (memory for fonts never used). Rejected.

## R8. The saved choice

**Decision**: `IntegratedMagic.ini` `[General] Language = <id>` (the file stem, lower-cased; default `en`), in
`MagicConfig::language`, read through `IHudSettings::Language()`, loaded and saved by `MagicConfig` like the other
`[General]` keys (constitution I). A switch saves at once with `MagicConfig::SaveLanguage()`, which writes only that key
(so other unsaved menu edits are not written by a language click). A missing language keeps the saved value (FR-010).
Presets do not carry it.

## R9. The SKSE section name

**Decision**: on a switch, `SKSEMenuFramework::RenameSection(<old SectionName>, <new SectionName>)`; if it returns
false, the new name shows at the next launch (spec edge case). The item name `SectionItem_Settings` is only renamed at
the next launch (no API for items).

## R10. The list order and labels

**Decision**: English (`en`) first, then by id. Label: `<language> (<id>)`, so a name the page font cannot draw is
still identified. The built-in entry "English (built-in)" appears only when no valid file was found.

## R11. The conversion script and the shipped files

**Decision**: `tools/strings_to_language_json.py <in.txt> <out.json> --name <self-name> [--font <file>]`: reads the
`key=value` format with the same rules as the old loader (comments, trim, escapes), writes `formatVersion`,
`language`, `font`, `strings` in file order, UTF-8 without BOM, `ensure_ascii=False`, 2-space indent. It produces
`en.json` from `SKSE/Plugins/IntegratedMagic_Strings.txt` and `zh.json` from the spec 022 Chinese file. `pt.json` is
`en.json` translated (Portuguese, Brazil), checked by `--check <ref.json> <lang.json>` (same keys, same `{}` count and
order, same `##` suffix).

`SKSE/Plugins/IntegratedMagic_Strings.txt` and `packaging/optional/chinese-simplified/` leave the repository; the files
ship in the repository's mod tree, `SKSE/Plugins/IntegratedMagics/resources/languages/` (the release archive is that tree).

## R12. Version

MINOR bump to **1.9.0**: a feature; no INI key or persisted format removed (the strings file is a resource, see
Complexity Tracking in the plan).
