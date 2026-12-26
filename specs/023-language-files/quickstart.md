# Quickstart: Language Files (spec 023)

In-game acceptance cases, run on the **debug** build (built last). Log: `Documents\My Games\Skyrim Special
Edition\SKSE\IntegratedMagic.log`. Formats: [contracts/language-file.md](contracts/language-file.md),
[contracts/menu-font.md](contracts/menu-font.md).

## Prerequisites

- The mod tree with `SKSE/Plugins/IntegratedMagics/resources/languages/` holding `en.json`, `pt.json`, `zh.json`, and
  **no** `SKSE/Plugins/IntegratedMagic_Strings.txt` (remove the spec 022 test mod "IM - Chinese" if it exists).
- `NotoSansSC-Regular.ttf` (Google Fonts, OFL) in `SKSE/Plugins/Fonts/` (read by the framework and by the HUD).
- `SKSEMenuFramework.ini` `[Fonts] EnableChinese = false` to start.
- Offline checks before the game:
  - `python tools/strings_to_language_json.py --check SKSE/Plugins/IntegratedMagics/resources/languages/en.json SKSE/Plugins/IntegratedMagics/resources/languages/pt.json` → exit 0 (SC-006).
  - Same with `zh.json` → only "missing" keys (texts the fork did not translate), no placeholder errors.

## 0. Framework font name (research R1, do first)

1. Pick "简体中文", open the mod's page. Log: `[UI] page font 'NotoSansSC-Regular.ttf': pushed=1 as '<name>'`.
   `<name>` tells whether the framework names folder fonts by file name or stem; note it in research R1.
2. If `pushed=0` with the font in `SKSE/Plugins/Fonts/`: the framework does not expose folder fonts to `PushFont`;
   FR-011a applies (notice shown, page in the framework font). Report before going on.
3. Open another mod's page in the SKSE menu: its font is unchanged (FR-011a). No `Recovered from missing PopFont`
   in the framework's log.

## 1. English baseline (US4, FR-018, SC-005)

1. Fresh `IntegratedMagic.ini` without `[General] Language`. Start the game.
   Log: `[Strings] language 'en' ...`, `'pt'`, `'zh'`, `[Strings] active language: en (default)`.
2. Open every tab: the text matches the 1.8.0 English text (same labels, tooltips, confirmations).
3. The HUD font and atlas: the `atlas built` line has the same size as before the change.

## 2. Pick a language (US1)

1. General tab → Language: entries `English (en)`, `Português (pt)`, `简体中文 (zh)` (the Chinese name may show "?" in
   the framework font; the id identifies it). English marked active.
2. Pick `Português (pt)`: on the next frame every tab is in Portuguese (FR-007). Log:
   `[Strings] language switch: en -> pt`. `IntegratedMagic.ini` now has `Language = pt`; nothing else in the file
   changed (check with a diff against a copy taken before).
3. Make an unsaved edit (for example the slot count), pick English, then cancel the edit: the edit was not written.
4. Restart: Portuguese from the start, `active language: pt (saved)`.
5. Atlas picker (Icons tab): with Portuguese the icon names show their raw names, as in English (pt has no atlas
   names); switch to `简体中文` and back: the names follow at once each time (cache rebuilt).

## 3. Chinese and fonts (US2, SC-002, SC-007)

1. With `EnableChinese = false` in the framework, pick `简体中文`:
   - HUD / popup: atlas icon names and translated labels without boxes. Log: `language font 'NotoSansSC-Regular.ttf'
     from '...IntegratedMagics/resources/fonts/...', <n> glyph code point(s)`; Latin text keeps the HUD font
     (FuturaStd-Book), only the Chinese characters come from Noto and an `atlas built` line with width 4096.
   - General tab: the English notice of contracts/menu-font.md is shown (`glyphs=missing`).
2. Set `EnableChinese = true`, restart: the page shows Chinese without "?" and the notice is gone (`glyphs=ok`).
3. Pick English: the HUD rebuilds with the `[Font] Path` font; the `atlas built` size returns to step 1.3. Pick
   `简体中文` again: no frame hitch on the click (the font is read in the background; `[HUD] frame time` max stays
   low), the HUD font follows within a few frames.
4. Rename the Chinese font file, restart with Chinese: always-on `language font 'NotoSansSC-Regular.ttf' not found,
   using '<[Font] Path>'`; the game keeps running; the page notice names the font.
5. Atlas picker search `hm` finds the Destruction icons "毁灭·…" (spec 022 pinyin search still works).

## 4. Files dropped and broken (US3)

1. Copy `en.json` to `test.json`, set `"language": "Test"`, change `Tab_General`; restart: `Test (test)` listed; when
   picked the changed tab name shows.
2. Break `test.json` (remove a brace): always-on `[Strings] language file skipped: test.json (...)`; the other three
   still listed.
3. Remove `"language"` from a valid copy: the entry shows its id.
4. Saved choice `Language = test`, delete `test.json`, restart: always-on `language 'test' not found, using 'en'
   (saved choice kept)`; English active; the INI still says `test`.
5. Start-up time (SC-004): note `[Strings] languages loaded: 3 file(s) ... in <ms> ms`; add 7 copies of `en.json`
   (`t1.json` ... `t7.json`), restart: `10 file(s)` and the time at most 100 ms above the 3-file run (and the whole
   `kDataLoaded` not visibly longer); remove the copies.
6. Remove every file: built-in English text, the list shows only `English (built-in)`, always-on
   `no language file in ...`.

## 5. Old strings file (FR-017)

1. Put an old `SKSE/Plugins/IntegratedMagic_Strings.txt` back: always-on line `IntegratedMagic_Strings.txt is no
   longer read ...`; the menu text does not change.
2. `python tools/strings_to_language_json.py <old.txt> custom.json --name "Custom"`: the result loads and is listed.

## 6. Section name and edge cases

1. Switch to Portuguese with the SKSE menu open: the section name follows at once if `RenameSection` worked, else at
   the next launch (log `[UI] section rename <ok|failed>`).
2. Switch language while a hotkey capture or a modifier confirmation is open: they keep working, text changes.
3. Import a preset (Presets tab): the language does not change.

## 7. Regression

1. Both presets build with 0 warnings.
2. Spec 022 §4 (modifiers) quick check in Portuguese: labels and tooltips filled, `Tooltip_InheritedModifier` shows
   the modifier and range.
3. HUD frame time line (`[HUD] frame time`) unchanged with English vs. before.
