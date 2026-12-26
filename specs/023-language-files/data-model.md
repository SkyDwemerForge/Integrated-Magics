# Data Model: Language Files (spec 023)

## LanguagePack (in memory, `UI/Strings`)

One valid language file, kept for the whole session.

| Field | Type | Source | Rules |
| --- | --- | --- | --- |
| `id` | string | file stem, lower-cased | unique (stems are unique in one folder; case clashes: the first by sorted name wins, warning) |
| `name` | string (UTF-8) | `language` | trimmed; empty or missing → the file stem |
| `font` | string | `font` | a file name only (no `/`, `\`, `..`); empty or missing → no font |
| `strings` | map key → value | `strings` | string values only; other types skipped (debug log); empty keys skipped |
| `glyphText` | string (UTF-8) | built at load | `name` + every value, for the HUD glyph ranges (research R2) |
| `sampleGlyphs` | up to 4 code points | built at load | the first non-ASCII code points of `name`, for the page glyph check (R1) |

## LanguageRegistry (in memory, `UI/Strings`)

| Field | Type | Rules |
| --- | --- | --- |
| `packs` | `std::vector<LanguagePack>` | built once at `kDataLoaded`; order: `en` first, then by `id` |
| `active` | index or none | none = built-in English (no file loaded or `en` missing and the saved one missing) |
| `version` | `std::uint32_t` | +1 on every activation, read by text caches |
| `wantedId` | string | the saved choice, kept even when not found (FR-010) |

### States of the active language

```text
            kDataLoaded
                │
   ┌────────────┴─────────────────────────┐
   ▼                                      ▼
 wanted id found → Active(wanted)      not found → Active(en) or BuiltIn, warning, wantedId kept
                         │
         menu pick (id)  │  SetActive(id): active = id, wantedId = id, version++, SaveLanguage(),
                         ▼  FontLoader::SetLanguageFont(...), RenameSection(...)
                    Active(id)
```

## MagicConfig addition (`Config/Config.h`)

| Field | INI | Default | Port |
| --- | --- | --- | --- |
| `std::string language` | `IntegratedMagic.ini` `[General] Language` | `en` | `IHudSettings::Language()` |

Load: trimmed, lower-cased; empty → `en`. Save: `Save()` writes it with the other `[General]` keys;
`SaveLanguage()` writes only this key (reads the file, sets the key, writes it back).

## FontLoader additions (`UI/FontLoader`)

| State | Meaning |
| --- | --- |
| `g_fontData` | the bytes of the font in use: the language's font, else `[Font] Path`, else the bundled one |
| `g_glyphRanges` (`ImVector<ImWchar>`) | built from default + language `glyphText` + the characters of the game's spell, power and shout names (`AddNameGlyphs`, `kDataLoaded`) + `[Font] Range*` options; lives as long as the atlas |
| `g_baseFontData` | the `[Font] Path` (or bundled) bytes read at init, kept to switch back without a read |
| `g_wantedFontPath` | the font file the active language wants; a worker result for another path is dropped |
| `g_pendingFontData` + `g_languageFontPending` | bytes delivered by `OnFontBytes` (or read at `kDataLoaded`), swapped in by the next `RebuildIfNeeded`, no settle time |

## Text caches keyed by the language version

| Cache | Where | Rule |
| --- | --- | --- |
| `AtlasIconLabel` | `src/UI/MENU.cpp` | cleared when `Strings::Version()` differs from the version it was built with |
