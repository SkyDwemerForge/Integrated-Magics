# Data Model: Bring the personal fork's features and fixes into the mod

**Feature**: [spec.md](spec.md) | **Research**: [research.md](research.md)

On-disk formats are in [contracts/config-files.md](contracts/config-files.md); this file describes the in-memory
entities, their rules and who owns them.

## 1. ModifierBinding (`include/Config/ModifierBinding.h`, new)

| Field | Type | Rule |
| --- | --- | --- |
| `code` | int | -1 unused; keyboard 0-399 (mouse 256+), gamepad 0-15 |
| `rangeStart` | int | -1 = whole HUD; else 0..63 |
| `rangeEnd` | int | ≥ `rangeStart`; ignored when `rangeStart` is -1 |

- Owned by `MagicConfig::modifierKeyboard[4]` / `modifierGamepad[4]` (`Config::kMaxModifiers = 4`, `Config/Limits.h`).
- Read through `IInputBindings::ModifierKb()` / `ModifierGp()` (replace `ModifierKbPosition()` / `ModifierGpPosition()`).
- Two entries may share a code (one key over two ranges); ranges may overlap.
- `InRange(slot)` = `rangeStart < 0 || (rangeStart ≤ slot ≤ min(rangeEnd, slotCount - 1))`.

## 2. Hotkey cache (`include/Input/HotkeyCacheStore.h`, changed)

| Field | Change |
| --- | --- |
| `SlotHotkeys::kb`, `gp` | type `Combo = std::array<int, kComboCapacity>`, `kComboCapacity = 7`; hold the **effective** combo ([input-gating.md](contracts/input-gating.md) §1) |
| `SlotHotkeys::frozenByKb`, `frozenByGp` | new, `std::array<int, kMaxModifiers>`: foreign modifier codes, -1 padded |
| `HotkeyCacheStore::hud` | unchanged content (the wheel combo has no modifiers), same `Combo` type |

Built only by `LoadHotkeyCache_FromConfig` (hotkey reload, config change, game load). Read by every input stage.

## 3. HUD view (`include/UI/HudView.h`, changed)

`SlotView` additions:

| Field | Meaning |
| --- | --- |
| `gatingKbCodes[4]`, `gatingKbCount`, `gatingGpCodes[4]`, `gatingGpCount` | modifiers drawn as gold keycaps for this slot (range modifiers, and whole-HUD ones not shown by the widget) |
| `modifierDown` | every gating modifier of the displayed device held and no foreign one |
| `leftOwned`, `rightOwned`, `shoutOwned` | per-form ownership (spec 018 test), for the lock mark |

`HudView` changes: `modifierKbPos`, `modifierGpPos` removed; `modifierKbCode`, `modifierGpCode` = the widget's modifier
(first whole-HUD one, -1 if none); new `modifierKbCodes[4]`, `modifierGpCodes[4]` (all modifier codes, to keep them out
of a slot's own keys). `modifierHeld` = any modifier held.

Filled in `HudFrameLogic::FillHudViewFromConfig(v, keys)`; read only by the drawers (constitution I).

## 4. Style additions (`include/Config/StyleConfig.h`)

| Field | Default | Notes |
| --- | --- | --- |
| `slotSpacingX`, `slotSpacingY` | 0 | clamped 0-200 on load and edit |
| `twoSpellGrid` | false | |
| `HudLayoutType::Follow = 4` | — | valid for `popupLayout` only; `hudLayout = Follow` read from a file is treated as `Circular` |

`StyleConfig::IniPath()` (new, static) is the single `styles.ini` path for `Load`, `Save` and preset capture/apply.
`StyleConfig::ApplyIniText(text)` (new, static) applies a `styles.ini` text from memory; `Load` = read the file +
`ApplyIniText`.

## 5. Patch flag

`MagicConfig::requireWeaponDrawnPatch` (bool, false), `IPatchSettings::RequireWeaponDrawn()`.

## 6. SpellSettings and the icon choice (`include/Shared/SpellSettings.h`, `Persistence/SpellSettingsDB`)

| Field | Type | Rule |
| --- | --- | --- |
| `mode`, `autoAttack` | unchanged | |
| `icon` | `std::string` | `""` automatic, `type:<stem>`, `atlas:<csvStem>/<iconName>`; `school:` read as `type:` |

`SpellSettingsDB` additions: `SetIcon(form, key)`, `GetIcon(formID)`, `IconVersion()` (atomic, bumped on every icon
change and on `Load`), `GetAllEntries()`, `SetByStableKey(key, settings, keepIcon)`. Format version 4.

`TextureManager` cache: `icon_choices_` (`FormID → key`) rebuilt when `IconVersion()` differs from the version it was
built at, or after `kPostLoadGame`.

## 7. Icon atlas (`UI/TextureManager`)

| Entity | Fields |
| --- | --- |
| `AtlasGroup` | `stem`, `ddsPath`, `state` (`Indexed → Queued → Ready | Failed`), `Image atlas` (SRV, size) |
| `AtlasIcon` | `group stem`, `name`, `uv0`, `uv1` |

- Index (`stem/name → AtlasIcon`) built once at `kDataLoaded` from the CSVs; groups `icons_cooldown`,
  `icons_spellproc_overlay` skipped; duplicate UV rects in a group keep the first name.
- A group's DDS is requested on first use; bytes read by `IconDecodeWorker`, texture created on the main thread by
  `PumpIconUploads`; `Failed` is never retried in the session.
- `TextureManager::Image` gains `uv0 {0,0}`, `uv1 {1,1}`; an atlas icon's `Image` shares the group's SRV.

## 8. Presets (`Persistence/PresetDB`, `Application/PresetController`)

`PresetData`: `formatVersion`, `name`, `slotCount`, `hotkeys[slotCount]` (kb[3], gp[3]), `modKb[≤4]`, `modGp[≤4]`
(`ModifierBinding`), `hudLayout`, `gridColumns`, `styleIni` (text), `slots[slotCount]` (left/right/shout stable keys),
`spellSettings` (stable key → mode, autoAttack), `autoSwitch {enabled, stance}`.

`PresetDB` (file I/O only, main thread): `List()`, `Load(name)`, `Save(data)`, `Delete(name)`, `CaptureCurrent(name)`,
`AutoSwitchFor(stance)` (in-memory index, rebuilt at `kDataLoaded` and after `Save`/`Delete`).

`PresetController` state:

| Field | Meaning |
| --- | --- |
| `pending` | optional `{PresetData, ApplyMode, manual, exitRequested}`: the data is loaded by the menu (Import click) or copied from the auto-switch index; the controller reads no file |
| `lastResult` | `{name, ok, skipped, error}` for the menu's message popup |
| `sampleSecs` | time since the last stance sample |
| `lastStance`, `stanceKnown` | last sampled stance |

Transitions per `OnFrame`:

1. `pending` set → (manual, session active, `exitRequested` false → `ForceExit` + `HandleForceExitResult`, `exitRequested =
   true`) → wait while `MagicState::IsActive()` or `IsWaitingSheatheRestore()` → apply → `lastResult`, `pending` cleared.
2. Else, auto-switch: if a menu is open, a session is active (`IsActive()`) or a restore is pending
   (`IsWaitingSheatheRestore()`) → `sampleSecs = 0`, nothing
   else. Otherwise every 0.5 s sample the stance; on a change to a stance with an indexed preset → apply `Gameplay`.
3. Game load (`kPostLoadGame`) and new game reset `lastStance`, `stanceKnown`, `pending`.

## 9. StanceCondition (`include/Shared/StanceType.h`)

19 values: 8 base stances (`Fist`, `DualWield`, `SwordShield`, `SpellSword`, `DualSpell`, `Bow`, `TwoHanded`, `Staff`), the
same 8 while sneaking (base + 8), `Sheathed` (16), `Werewolf` (17), `VampireLord` (18). Detection in
`Application/StanceDetector.cpp`: werewolf race `Skyrim.esm|0CDD84`, vampire lord race `Dawnguard.esm|00283A`
(function-local statics), then sheathed, then the right-hand rules (research R9).
