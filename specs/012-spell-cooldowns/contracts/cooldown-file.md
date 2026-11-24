# Contract: the spell cooldown file

**Spec**: FR-019 to FR-022 | **Research**: R6

## §1. Location

| File | Shipped | Read |
|---|---|---|
| `SKSE/Plugins/IntegratedMagics/SpellCooldowns.txt` | no | yes, at `kDataLoaded` |
| `SKSE/Plugins/IntegratedMagics/SpellCooldowns.example.txt` | yes | never |

- **The path** is taken from the DLL's folder (`GetThisDllDir() / "IntegratedMagics" / "SpellCooldowns.txt"`), like
  the other plugin files.
- **No file** means no entries, and no warning.
- **Reading**: once per game start. The plugin never writes the file.

## §2. Line format

```text
<plugin>|<local form ID> = <seconds>     ; optional comment
```

| Token | Rule |
|---|---|
| `<plugin>` | the plugin file name with its extension (`Skyrim.esm`, `MyMod.esp`, `Light.esl`), any case, may contain spaces |
| separator | `\|`, or `__` as in the flat unique icon names. The line is split at the **last** separator before `=` |
| `<local form ID>` | hexadecimal, 1 to 8 digits, an optional `0x` prefix, without the load-order prefix (`0001C789`, `1C789`, `0x1C789`). For a light plugin, its 3-digit ID (`0x801` and `00000801` are the same) |
| `=` | required |
| `<seconds>` | a decimal number (`.` as decimal mark), 0 to 600. 0 = never on cooldown |
| comments | `;` or `#` start a comment, at the start of a line or after the value |
| whitespace | ignored around every token; blank lines are skipped |

**Example** (the content of `SpellCooldowns.example.txt` after its header, every line commented out):

```text
; Skyrim.esm|0001C789 = 20      ; 20 seconds for this spell
; Skyrim.esm|00012FCD = 0       ; 0 = this spell is never on cooldown
; Dawnguard.esm__0000A26F = 45  ; the flat icon-name separator works too
```

The IDs above only show the syntax. The example file must not name the spells they belong to unless they were
checked in game (console `help`), so a wrong name never misleads a player.

## §3. Validation

Each line is checked in this order. The first failure skips the line with an always-on `spdlog::warn`, and the other
lines still apply.

| # | Check | Warning text after `[Cooldown] file line <n>: ` |
|---|---|---|
| 1 | has `=` | `no '=' -> skipped` |
| 2 | has a separator before `=` | `no 'plugin\|ID' key -> skipped` |
| 3 | the ID is hex and fits in 32 bits | `bad form ID '<text>' -> skipped` |
| 4 | the value is a number | `bad value '<text>' -> skipped` |
| 5 | the plugin is loaded | `plugin '<name>' not loaded -> skipped` |
| 6 | the form exists and is a spell | `<plugin>\|<ID> is not a spell -> skipped` |
| 7 | the spell is Concentration, Cast or Bound | `<plugin>\|<ID> is a power or shout -> skipped` |
| 8 | the value is within 0–600 | `value <v> out of range -> <clamped>` (the line is kept, clamped) |
| 9 | the spell has no earlier line | `<plugin>\|<ID> repeated (line <m>) -> last value kept` (kept) |

Checks 1 to 4 are done by `ParseCooldownLine` (no game types). Checks 5 to 9 need the loaded game data.

**Summary**: one always-on `spdlog::info` after reading:
`[Cooldown] file: <k> spell cooldown(s) loaded, <s> line(s) skipped (<path>)`. When the file is missing, only a debug
line: `[Cooldown] file: none at <path>`.

## §4. Example header text (shipped)

The example opens with a comment block that explains:

- the use: per-spell cooldowns that win over the table in the SKSE menu (Patches → Spell cooldowns);
- that the patch must be on for any cooldown to apply;
- to copy the file to `SpellCooldowns.txt` in the same folder, then edit that copy, which mod updates do not overwrite;
- the line format of §2, and how to find a spell's plugin and local form ID: the console's `help "<name>" 4` gives
  the full form ID, whose first 2 digits (or `FE` plus 3 digits for a light plugin) are the load-order prefix to
  drop;
- that changes apply at the next game start.
