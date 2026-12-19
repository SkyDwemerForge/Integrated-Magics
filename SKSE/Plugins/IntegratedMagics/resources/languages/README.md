# Integrated Magic languages

Each `.json` file in this folder is one language for the mod's settings menu, HUD and popup. The game reads every file
here at start-up, and the **General** tab of the mod's page (SKSE Menu Framework) lists them by the name each language
gives itself. The choice is saved in `IntegratedMagic.ini` as `[General] Language = <file name without .json>`.

Shipped: `en.json` (English), `pt.json` (Português), `zh.json` (简体中文).

## Add a language

1. Copy `en.json` and rename the copy, for example `de.json`. The file name (lower-cased, without `.json`) is the
   language's id.
2. Set `"language"` to the language's own name, for example `"Deutsch"`.
3. Optional: set `"font"` to a font **file name** (no folder), for example `"NotoSansSC-Regular.ttf"`, when the
   language needs characters the default font lacks. Leave it `""` otherwise.
4. Translate the values in `"strings"`. Keep:
   - the keys as they are;
   - every `{}` (the mod fills it with a number or a name), the same number of them, in the same order;
   - every `##something` at the end of a value exactly (it is an ID, not text);
   - key names shown as key names (`Shift`, `LT`, `RT`, `M4`).
   A line break is `\n`. A key you leave out shows in English.
5. Check it: `python tools/strings_to_language_json.py --check en.json de.json` (from the mod's source repository) lists
   missing keys and any `{}` or `##` mismatch.

A broken file is skipped (the log says why) and never stops the others from loading.

## Fonts

All of the mod's fonts live in `Data/SKSE/Plugins/IntegratedMagics/resources/fonts/`. A language's `"font"` is looked
up there first, then in `Data/SKSE/Plugins/Fonts/`.

The HUD keeps its own font (`styles.ini` `[Font] Path`, FuturaStd-Book by default) for every character it has, Latin
letters and digits included. The language's font only adds the characters the HUD font lacks (for Chinese, the Chinese
characters). If the language's font is not found, the HUD uses `[Font] Path` alone.

The HUD and popup build their characters from the language's own text, so no `[Font] Range*` option is needed.

### Chinese (简体中文)

`zh.json` uses `NotoSansSC-Regular.ttf`, which the mod does not ship. Get it from Google Fonts (Noto Sans SC, SIL Open
Font License 1.1) and put it in `Data/SKSE/Plugins/IntegratedMagics/resources/fonts/`.

The settings page is drawn by SKSE Menu Framework with its own fonts. For Chinese there, also turn on the Chinese glyph
language in **SKSE Menu Framework > Settings** (`EnableChinese = true` in `SKSEMenuFramework.ini`). Until then the
General tab shows a notice under the language option.

## Converting an old strings file

`IntegratedMagic_Strings.txt` is no longer read. Convert a translation in that format with:

```text
python tools/strings_to_language_json.py IntegratedMagic_Strings.txt xx.json --name "<language name>" [--font <file>]
```
