# Contract: Language file (spec 023)

**Location**: `Data/SKSE/Plugins/IntegratedMagics/resources/languages/<id>.json`, one language per file. `<id>` is the
file stem, lower-cased; it identifies the language in `IntegratedMagic.ini` `[General] Language`.

**Encoding**: UTF-8, with or without BOM (a BOM is skipped).

## Shape

```json
{
  "formatVersion": 1,
  "language": "简体中文",
  "font": "NotoSansSC-Regular.ttf",
  "strings": {
    "SectionName": "Integrated Magic",
    "Tab_General": "常规",
    "Tooltip_InheritedModifier": "修饰键{}（范围{}）作用于此栏位。"
  }
}
```

| Field | Required | Type | Meaning |
| --- | --- | --- | --- |
| `formatVersion` | no (default 1) | integer | above 1: loaded, unknown fields ignored, debug log |
| `language` | no | string | the language's own name, shown in the list; missing or empty → `<id>` |
| `font` | no | string | a font **file name** (`.ttf` / `.otf`), looked up in `Data/SKSE/Plugins/IntegratedMagics/resources/fonts/`, then in `Data/SKSE/Plugins/Fonts/`; merged into the HUD font for the glyphs it lacks; empty → none |
| `strings` | yes | object | key → text; the keys of today's `IntegratedMagic_Strings.txt` |

Writers put `formatVersion`, `language` and `font` before `strings`.

## Values

- A line break is the JSON escape `\n`, a tab `\t`; nothing else is unescaped by the mod.
- `{}` placeholders are filled in order by the code (`FormatLabel` in `MENU.cpp`, `std::vformat`); a translation keeps
  the same number in the same order. A broken one falls back to the English text (already the case today).
- A `##<id>` suffix is an ImGui ID: keep it exactly.
- Key names shown as key names (`Shift`, `LT`, `M4`) are not translated.

## Validation at load

| Case | Result | Log |
| --- | --- | --- |
| not valid JSON, root not an object, `strings` missing or not an object | file skipped | always: `[Strings] language file skipped: <file> (<reason>)` |
| a `strings` value not a string, or an empty key | that entry skipped | debug: `[Strings] <id>: key '<key>' skipped (not a string)` |
| `font` with a path separator or `..` | font ignored | always: `[Strings] <id>: font '<font>' ignored (file name only)` |
| two files whose stems differ only in case | the first by sorted name kept | always: `[Strings] language file skipped: <file> (same id as <other>)` |
| no valid file | built-in English | always: `[Strings] no language file in <folder>: built-in English text` |

## Startup and switch logs

- debug: `[Strings] language '<id>' name='<name>' font='<font>' texts=<n>` (one per file),
  `[Strings] languages loaded: <n> file(s), <m> skipped in <ms> ms` (once, for SC-004),
  `[Strings] active language: <id> (<reason: saved|default|fallback>)`, `[Strings] language switch: <old> -> <new>`.
- always: `[Strings] language '<id>' not found, using '<en|built-in>' (saved choice kept)`,
  `[Strings] IntegratedMagic_Strings.txt is no longer read (spec 023): convert it with tools/strings_to_language_json.py`.

## Conversion script

`python tools/strings_to_language_json.py <in.txt> <out.json> --name <self-name> [--font <file>]`

- Same parsing as the old loader: `#` comment lines, `key=value` split at the first `=`, both trimmed, escapes `\n`,
  `\t`, `\\` turned into characters; later duplicates win.
- Output as above, keys in file order, `ensure_ascii=False`, 2-space indent, UTF-8 without BOM, LF.

`python tools/strings_to_language_json.py --check <ref.json> <lang.json>`: reports keys missing or extra, and values
whose `{}` count or `##` suffix differs from the reference; exit code 1 when any is found.
