# Contract: configuration and data files

**Feature**: [spec.md](../spec.md) | **Research**: [research.md](../research.md)

What players, mod packs and other tools see on disk. Paths are relative to the game's `Data` folder.

## 1. `SKSE/Plugins/IntegratedMagic.ini`, `[Modifier]`

New keys, `N` = 1..4:

| Key | Type | Default when absent | Meaning |
| --- | --- | --- | --- |
| `KeyboardModifierN` | int | -1 | keyboard/mouse code (scancode, or 256 + mouse id); -1 = unused |
| `KeyboardModifierNStart` | int | -1 | first slot of the range, 0-based; -1 = whole HUD |
| `KeyboardModifierNEnd` | int | -1 | last slot of the range, inclusive; ignored when `Start` is -1 |
| `GamepadModifierN` | int | -1 | gamepad button index; -1 = unused |
| `GamepadModifierNStart` / `End` | int | -1 | as above |

Rules:

- **Migration** (R4): when none of `KeyboardModifier1..4` exists and `KeyboardPosition` is 1-3, keyboard modifier 1 =
  `{slot 1's KeyboardScanCode<Position>, -1, -1}`; same for `GamepadModifier1..4` / `GamepadPosition` /
  `GamepadButton<Position>`. Always-on log: `[Input] Modifier migrated: <kb|gp> position=<p> -> code=<c> whole HUD`.
- **Save** writes all 24 new keys and deletes `KeyboardPosition` and `GamepadPosition`.
- **Validation** on load: keyboard code outside `0..399` or gamepad code outside `0..15` → -1; `Start` < 0 → whole HUD; `Start > End` or `Start ≥ 64` → whole HUD
  and warning `[Input] Modifier <kb|gp><N>: invalid range <s>-<e> -> whole HUD`.
- Slot combos (`[MagicN]`) are unchanged: at most 3 keys per device. A combo key equal to a modifier code counts only as
  the modifier ([input-gating.md](input-gating.md) §1).
- **Shipped INI**: `[Modifier]` = `GamepadModifier1 = 15`, `GamepadModifier1Start = -1`, `GamepadModifier1End = -1` (the
  former `GamepadPosition = 2`).

## 2. `SKSE/Plugins/IntegratedMagic.ini`, `[Patches]`

| Key | Type | Default | Meaning |
| --- | --- | --- | --- |
| `RequireWeaponDrawnPatch` | bool | `false` | when true, no slot fires unless the weapon state is drawn, drawing or want-to-draw |

## 3. `SKSE/Plugins/IntegratedMagics/styles.ini`

| Section | Key | Type | Default | Meaning |
| --- | --- | --- | --- | --- |
| `[HUD]` | `SlotSpacingX` | float 0-200 | 0 | extra horizontal gap (horizontal and grid layouts) |
| `[HUD]` | `SlotSpacingY` | float 0-200 | 0 | extra vertical gap (vertical and grid layouts) |
| `[HUD]` | `TwoSpellGrid` | bool | `false` | draw two-spell slots as a 2×2 grid |
| `[Popup]` | `Layout` | adds `Follow` / `4` | unchanged | popup uses the HUD's layout |

`[Font]` is unchanged; `RangeChineseSimplified` stays `false` by default (FR-032).

## 4. `SKSE/Plugins/IntegratedMagic_Spells.json` (global spell settings)

```json
{
  "version": 4,
  "keyFormat": "plugin|localFormID",
  "spells": {
    "Skyrim.esm|00012FCD": { "mode": "Hold", "autoAttack": true, "icon": "atlas:icons_vanilla/Flames" }
  }
}
```

- `icon`: `""` (or absent) = automatic; `type:<stem>` = the type icon file `<stem>.svg` from Wheeler's `icons/`;
  `atlas:<csvStem>/<iconName>` = an atlas sub-icon. `school:<stem>` (fork files) is read as `type:<stem>`.
- Version 3 files load with every `icon` empty; the next save writes version 4. A version above 4 loads the known
  fields and logs `[Icons] spell settings version <v> is newer than 4; unknown fields ignored`.

## 5. Preset files: `SKSE/Plugins/IntegratedMagics/Presets/<name>.json`

```json
{
  "formatVersion": 1,
  "name": "Mage",
  "slotCount": 8,
  "hotkeys": [ { "kb": [2, -1, -1], "gp": [12, 15, -1] } ],
  "modifiers": {
    "kb": [ { "code": 42, "start": 4, "end": 7 } ],
    "gp": [ { "code": 15, "start": -1, "end": -1 } ]
  },
  "layout": { "hudLayout": "Grid", "gridColumns": 4 },
  "styleIni": "<full text of styles.ini>",
  "slots": [ { "left": "Skyrim.esm|00012FCD", "right": "", "shout": "" } ],
  "spellSettings": { "Skyrim.esm|00012FCD": { "mode": "Hold", "autoAttack": true } },
  "autoSwitch": { "enabled": false, "stance": "Bow" }
}
```

- `hotkeys` and `slots` have `slotCount` entries (missing entries = unbound/empty, extra entries ignored, `slotCount`
  clamped to 1-64). Modifier lists hold at most 4 entries each.
- Forms are stable keys `<plugin>|<8-hex local ID>`; an unresolvable key is skipped and counted.
- `spellSettings` never carries `icon`; import keeps every chosen icon (FR-018).
- `stance` is one of `Fist`, `DualWield`, `SwordShield`, `SpellSword`, `DualSpell`, `Bow`, `TwoHanded`, `Staff`, the same
  with `Sneak` appended, `Sheathed`, `Werewolf`, `VampireLord`.
- `formatVersion` above 1: import refused, message `Preset_Error_NewerVersion`. Unparsable JSON: refused,
  `Preset_Error_Unreadable`, nothing applied.
- Import modes: **Full** applies everything; **Gameplay** (auto-switch) applies all but `styleIni`.

## 6. Files in the release package

| Path | Change |
| --- | --- |
| `SKSE/Plugins/wheeler/resources/key/M4_Key_Dark.svg` | new (FR-005a) |
| `SKSE/Plugins/wheeler/resources/key/M5_Key_Dark.svg` | new (FR-005a) |
| `SKSE/Plugins/IntegratedMagic.ini` | `[Modifier]` new keys (§1) |
| `SKSE/Plugins/IntegratedMagic_Strings.txt` | new English keys |
| `packaging/optional/chinese-simplified/SKSE/Plugins/IntegratedMagic_Strings.txt` | optional download, not in the main package |

Not shipped: the `Presets/` folder (created on first export), the `resources/icons/atlas/` folder (player-installed).
