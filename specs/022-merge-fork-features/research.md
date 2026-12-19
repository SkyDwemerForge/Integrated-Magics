# Research: Bring the personal fork's features and fixes into the mod

**Feature**: [spec.md](spec.md) | **Plan**: [plan.md](plan.md) | **Date**: 2026-12-18

Sources: this repository at `cc9340a` (branch `feat/fork-features-merge`), the fork through the read-only remote `fork`
(`fork/main` at `1fb99fd`), and its base `8fc41d1`. `git diff 8fc41d1 fork/main -- src include` shows the fork's delta
plus the older-base noise listed in spec finding 2.

Each section: **Decision**, **Rationale**, **Alternatives considered**.

---

## R1. Delivery: re-implementation in eight slices on one branch

**Decision**: re-implement on `feat/fork-features-merge`, one slice per user story, in this order, each slice building
with 0 warnings and passing its quickstart section before the next starts:

| Slice | Story | Depends on |
| --- | --- | --- |
| S1 | US1 M4/M5 | none |
| S2 | US2 modifiers | none |
| S3 | US6 weapon-drawn patch | S2 (same gate function) |
| S4 | US7 HUD extras | none |
| S5 | US4 custom icons | none (S4 for the 2×2 grid's school row) |
| S6 | US3 presets | S2 (modifier data), S5 (icon choices kept) |
| S7 | US5 auto-switch | S6 |
| S8 | US8 Chinese | S5 (icon editor search) |

Each slice MAY be its own pull request to `main` (rebasing the branch), or the branch MAY merge once; the tasks keep the
slices separable either way. So that every slice passes merge gate 4 on its own, each slice updates `.claude/CLAUDE.md`
for what it changes; the final docs task only reviews the file as a whole. One MINOR version bump (1.7.2 → 1.8.0) when the last slice lands.

**Rationale**: no shared history (`db23bae` vs `8bc41e2`), the fork's `MENU.cpp` is 3465 lines against 1595 here, and the
fork's cast flow predates specs 002-021 (spec finding 2). Slices follow the stories' independence and keep the risky
input change (S2) reviewable on its own.

**Alternatives considered**: `git merge --allow-unrelated-histories` (conflicts in nearly every file, reintroduces the
old cast flow); cherry-picking the six later fork commits (they patch fork-only code); one big change (unreviewable,
and one failing in-game case would block everything).

---

## R2. Mouse side buttons: blank keycap index and M4/M5 lookup

**Decision**:

- `kBlankKeyIndex` moves from 259 to **300**, with `static_assert(kBlankKeyIndex >= kMouseButtonBase + 10 &&
  kBlankKeyIndex < kMaxCode)`: mouse codes end at 256 + 9, so 300 is never a real code.
- `kb_named_map_` gains `M4_Key_Dark.svg → 259` and `M5_Key_Dark.svg → 260` (`kMouseButtonBase + 3/4`). They load
  lazily from Wheeler's `key/` folder like every other hint (`LoadKeyboardIconOnDemand`), so the plugin never reads its
  own folder for them.
- A new header `include/UI/KeyBadge.h` (no game types) holds `kSide1 = 259`, `kSide2 = 260`, `CompactName(code)`
  ("M4"/"M5", else empty) and the text-fallback measurement, shared by `Slotdrawer.cpp`, `Popupdrawer.cpp`, the preset
  preview and `MENU.cpp` (`KeyNameFromCode`).
- **Text fallback**: when `GetKeyboardIcon(code)` is invalid, `DrawSlotHotkeyIcons` draws the key name (`CompactName`,
  else the menu's key name) centered in the keycap box with the icon tint, and the row advances by the same width as a
  keycap, so the next icons never overlap (FR-006). Applies to any keyboard/mouse key with no image, not just M4/M5.
- **Package**: `SKSE/Plugins/wheeler/resources/key/M4_Key_Dark.svg` and `M5_Key_Dark.svg` are copied from
  `fork/main:assets/keyboard/` (the square-canvas version of fork commit `aa1c2b3`); `tools/gen_sidekey_svg.py` is copied
  to regenerate them.

**Rationale**: the 259 collision is why a bound M4 looks blank (the blank keycap is drawn for "M4"). The lookup path
follows spec 021 (Clarification Q1). Wheeler ships `M_Key_Dark.svg`, `4_Key_Dark.svg`, `5_Key_Dark.svg` but no side-button
keycaps; the file names follow Wheeler's `<Key>_Key_Dark` pattern and clash with nothing.

**Alternatives considered**: drawing "M4" on `M_Key_Dark.svg` (the fork's first attempt `13e6455`; looks like the M
key); the fork's wide 122:100 canvas (blurry in game, fixed by `aa1c2b3`); shipping them in the plugin's own folder
(rejected by the user, Q1).

---

## R3. Modifier model: effective combos in the hotkey cache

**Current model**: `[Modifier] KeyboardPosition` / `GamepadPosition` (1-3) name a position of slot 1's combo; `Config.cpp`
copies that key into every slot's combo at load (`propagate`), and the menu's "M" button does the same when marking. So
the input layer never sees a "modifier": it is an ordinary key of every combo. The HUD shows it once in the modifier
widget (`DrawModifierWidget`) and hides it from each slot's keys (`suppressMod`). The shipped INI uses
`GamepadPosition = 2` (RT, code 15, on every slot).

**Fork model**: up to 4 `ModifierBinding {code, rangeStart, rangeEnd}` per device. `SlotGated` (fork
`HotkeyMatcher.h`) fires a slot when its non-modifier keys are down and every modifier is held iff the slot is in its
range.

**Decision**: keep the input pipeline unchanged by giving it **effective combos**:

1. **Config** (`Config.h`, `Ports/InputBindings.h`, `ConfigAdapter.cpp`, `Config.cpp`): `modifierKeyboard[4]`,
   `modifierGamepad[4]` of `ModifierBinding` replace the two position ints; `IInputBindings` exposes `ModifierKb()` /
   `ModifierGp()` instead of `ModifierKbPosition()` / `ModifierGpPosition()`. Contract: [config-files.md](contracts/config-files.md) §1.
2. **Cache** (`HotkeyCacheStore`, `LoadHotkeyCache_FromConfig`): each slot's cached combo becomes
   `own keys that are not modifier codes` + `every modifier whose range contains the slot`, deduplicated. The cached
   combo type becomes `Input::Combo = std::array<int, kComboCapacity>` with `kComboCapacity = 3 + kMaxModifiers` (7);
   the helpers in `HotkeyMatcher.h` (`ComboDown`, `ComboContains`, `ComboStrictSubset`, `FindExtraHeldCode`, ...) take
   `Combo`. The config side (`SlotBinding`) stays 3 keys: players still bind at most 3 keys per device.
3. **Freeze**: the cache also stores, per slot and device, the modifier codes that do **not** gate it
   (`frozenByKb[slot]`, `frozenByGp[slot]`). A new helper `SlotComboDownGated(slot, device)` = effective combo down **and**
   none of those held. It replaces `ComboDown` at the three activation points: `ExclusiveTracker` pass 1
   (`kbArr`/`gpArr`), `QuickBindResolver` (`d = {...}`) and `SlotComboDown`. Event-filtering points (hold-back
   candidates, `MagicMenuHold`, `ConsumeHeldBackForCombo`, `FindExtraHeldCode`) use the effective combo as is.
4. **Everything downstream works unchanged**: hold-back owners, the 50 ms combo tolerance, longest-combo-wins (Shift+1
   beats 1), Require exclusive hotkey (a gating modifier is part of the combo, so it is not an "extra"; a non-gating
   held modifier is an extra and also freezes), Magic Menu hold and quick bind.

Contract: [input-gating.md](contracts/input-gating.md).

**Rationale**: the fork's `SlotGated` lives in the fork's single-pass `ExclusiveTracker`; this repository has five input
stages (spec 004, 005, 008) that all reason about "which keys make up this slot's combo". Feeding them the effective
combo keeps every one correct without touching their logic, and the migrated configuration produces exactly today's
cache (R4). Only the freeze rule is new, and it is inert unless a range modifier exists.

**Alternatives considered**: porting `SlotGated` into each stage (five rewrites, high regression risk on specs
004/005/008); capping effective combos at 3 keys (a slot with 3 own keys could not take a modifier, and two overlapping
modifiers + 2 keys would already exceed it).

---

## R4. Modifier INI migration and HUD look

**Decision**:

- **Load**: if no `KeyboardModifier1..4` key exists in `[Modifier]` and `KeyboardPosition` is 1-3, keyboard modifier 1
  becomes `{code = slot 1's keyboard key at that position, range = whole HUD}` (same for gamepad). The `propagate` step
  is removed: combos saved by older versions already hold the key in every slot, and the effective combo (R3) re-adds
  whole-HUD modifiers anyway. Log: `[Input] Modifier migrated: <kb|gp> position=<p> -> code=<c> whole HUD` (always on,
  once, so a user report shows it).
- **Save**: writes the new keys and deletes `KeyboardPosition` / `GamepadPosition`, so the migration runs once.
- **Shipped INI**: `[Modifier]` becomes `GamepadModifier1 = 15` with `Start/End = -1` (today's RT-on-every-slot setup).
- **Validation on load**: a keyboard code outside `0..kMaxCode-1` or a gamepad code outside `0..15` → unused; a range with `start < 0` → whole HUD; `start > end` or
  `start ≥ kMaxSlots` → whole HUD with a warning; a range past the current slot count is kept and clamped at use.
- **HUD**:
  - the existing modifier widget shows the **first whole-HUD modifier** of the displayed device; such a modifier is not
    repeated on the slots (today's look for every migrated setup);
  - **range** modifiers (and further whole-HUD ones) are drawn as **gold** keycaps before the slot's own keys
    (`SlotView::gatingKbCodes` / `gatingGpCodes`);
  - a code that is a modifier is never drawn among the slot's own keys (generalizes `suppressMod`);
  - `SlotView::modifierDown` (all its gating modifiers held, no foreign modifier held) replaces the global flag for
    `SlotAnimator`'s `slotModifierScale` and the `OnModifier` label visibility; `HudView::modifierHeld` stays "any
    modifier held" for the widget.

**Rationale**: constitution V (old keys still read, no lost setup). SC-002 needs a migrated setup to look and behave as
today, which the widget rule keeps.

**Alternatives considered**: dropping the widget (the fork's choice; changes every existing HUD); keeping the old keys
written alongside (two sources of truth).

---

## R5. Modifier menu

**Decision**: port the fork's Controls-tab behavior (`fork/main:src/UI/MENU.cpp`: `UnmarkKeyModifier`,
`ModifierRangeText`, `SlotIsModifierStart`, `OtherBindingSlotText`, `ClearOtherBindings`, `ClearBindingOfCodeAtSlot`,
`PendingConfirm`, `DrawConfirmPopup`, `DrawModifierDetailPanel`, `DrawModifierRangePicker`) on top of the current
`DrawKeyValueCapture` / `DrawInputDetailRow`:

- the "M" button on a binding row marks that key as a modifier starting at the selected slot (range start = end =
  slot), then the range picker sets the end; marking a key bound as a normal key in **other** slots asks first and, if
  confirmed, unbinds it there; in its own slot it asks nothing (fork `805b993`);
- overwriting a key that is already a modifier, or clearing one, asks first; confirming removes its range;
- clearing from the modifiers panel also clears the binding it was set on (`ClearBindingOfCodeAtSlot`);
- ranges may overlap (fork `9ceef1e` reverted the overlap ban); 4 per device, the picker says so when full
  (`Conflict_ModifierSlotsFull`);
- confirm and conflict popups use `ImGuiCond_Appearing` for position and size, so they can be dragged;
- the left slot list highlights (gold) the slot where a modifier's range starts.
- **Pair rule** (spec 006): every `BeginDisabled`/`EndDisabled`, style push/pop and `PushID`/`PopID` stays an
  unconditional pair or tests a `const` local computed before the control.

**Rationale**: FR-010 to FR-012 describe the fork's final behavior (after `9ceef1e` and `805b993`); the intermediate
exclusivity rules of `5502fff` were reverted by the fork itself.

**Alternatives considered**: a separate "Modifiers" tab (more UI; the fork's in-row marking is what its users know).

---

## R6. "Require weapon drawn" patch

**Decision**: `requireWeaponDrawnPatch` (`[Patches] RequireWeaponDrawnPatch`, default `false`) in `Config.h`,
`IPatchSettings::RequireWeaponDrawn()`, `ConfigAdapter.cpp`, Patches tab. `InputController` (Application, may read the
game) computes `slotsGated = flag && no session active && weapon state ∉ {kDrawn, kWantToDraw, kDrawing}` once per
frame. While gated, `ProcessAndFilter` skips `UpdateSlotsIfAllowed` and `FilterEvents`, so no slot fires and every
event reaches the game (no hold-back, no consume): the same as having no slot bound. Key state (`ProcessButtonEvents`),
the wheel toggle (`UpdateHudToggleState`) and the Magic Menu branch (quick bind) keep running. On the frame the gate
turns on, pending exclusive hold-backs are discarded (`DiscardExclusivePending`, as on a menu block). A running session
is never gated, so its release and exits are unchanged (principle III). Log (debug, on change):
`[Input] WeaponDrawnGate: <on|off> (weaponState=<n>)`.

**Rationale**: FR-013 and US6 AS1 ("the key reaches the game as usual"). The fork's version (`IsPlayerWeaponDrawn()`
inside `ExclusiveTracker`) put `RE::` into the input layer, which constitution VI asks to keep game-free.

**Alternatives considered**: gating in `MagicState::OnSlotPressed` (the key would still be consumed by the input layer
and never reach the game).

---

## R7. HUD extras

**Decision**:

- **Spacing**: `StyleConfig::slotSpacingX`, `slotSpacingY` (`styles.ini` `[HUD]` `SlotSpacingX`, `SlotSpacingY`,
  default 0, clamped 0-200). `SlotLayout::Compute` / `BoundingHalf` take `spacingX`, `spacingY` (extra gaps added to
  `spacing` on the matching axis: horizontal → X, vertical → Y, grid → both, circular → ignored). The popup passes 0, 0.
- **Follow**: `HudLayoutType::Follow = 4`, popup only. `GetLayout` reads `"Follow"`/`"4"`; the popup resolves it to
  `hudLayout` before computing; the HUD layout combo does not list it.
- **2×2 grid**: `StyleConfig::twoSpellGrid` (`[HUD]` `TwoSpellGrid`, default `false`). When on, a slot with two
  different spells draws the left and right spell icons on the top row and their type icons (`GetIcon(ClassifySpell)`)
  on the bottom row, each cell a quarter of the slot, no overlap. HUD, popup and preset preview. Saved in `styles.ini`,
  so presets carry it (Q2).
- **Lock mark**: `SlotView` gains `leftOwned`, `rightOwned`, `shoutOwned`, filled in `HudFrameLogic` with
  `PlayerHasSpell` / `PlayerCanUseShout` (`Shared/KnownForms.h`, spec 018), alongside the existing `owned`. The drawer
  draws the fork's lock glyph (`DrawLockedOverlay`, vector-drawn, no asset) over each unowned icon, in addition to the
  spec 018 unavailable look. The fork's `KnownSpells.h` is not taken.

**Rationale**: FR-026 to FR-029; reuse the spec 018 ownership test so the lock and the activation gate always agree.

**Alternatives considered**: the fork's `HasSpell`-free `KnownSpells` (duplicates spec 018's test); a lock texture
(needs an asset; the vector glyph scales).

---

## R8. Custom spell icons and atlases

**Decision**:

- **Choice storage**: `SpellSettings::icon` (string, empty = automatic), grammar in
  [config-files.md](contracts/config-files.md) §4: `type:<name>` (a type icon file stem from Wheeler's `icons/`, e.g.
  `type:destruction_fire`) or `atlas:<csvStem>/<iconName>`. The fork's `school:` prefix is read as `type:`.
  `IntegratedMagic_Spells.json` `version` 3 → 4; v3 files load with `icon = ""`.
- **API**: `SpellSettingsDB::SetIcon(form, key)`, `GetIcon(formID)`, `IconVersion()` (atomic counter bumped on every
  icon change), `GetAllEntries()`, `SetByStableKey(key, settings, keepIcon = true)` (presets never replace a chosen icon,
  FR-018).
- **Resolution**: `TextureManager::FindFormIcon` gets a step 0, before `unique/`: the form's chosen icon. To avoid a
  mutex per slot per frame, `TextureManager` keeps `icon_choices_` (`FormID → key`), rebuilt only when
  `IconVersion()` changes or after `kPostLoadGame`. A chosen icon that does not resolve (atlas removed) falls through to
  the automatic order, and the choice is kept (spec edge case). Source log: `icon source: form=<id> -> choice`.
- **Image UVs**: `TextureManager::Image` gains `uv0`/`uv1` (default 0,0 / 1,1); atlas icons share the atlas SRV with a
  sub-rectangle. Every icon draw (`AddImage`, `AddImageRounded`, `ImGui::Image` in the menu) passes them.
- **Atlases**: folder `SKSE/Plugins/IntegratedMagics/resources/icons/atlas/` (not shipped). At `kDataLoaded`
  `IndexAtlases` reads the CSVs only (both layouts: `IconName u0 v0 u1 v1` and `FormID Plugin u0 v0 u1 v1 Name`;
  skips `icons_cooldown`, `icons_spellproc_overlay`; dedupes identical UV rects). The DDS of a group is loaded on first
  use (a chosen icon of that group is drawn, or the picker shows the group): the file bytes are read by
  `IconDecodeWorker` (no game or D3D calls), the texture is created on the main thread by `PumpIconUploads`. DDS
  formats: DXT1/3/5, BC4/5/6H/7 (DX10 header), 32-bit uncompressed; others are skipped with a warning naming the file.
- **Color grading**: atlas icons follow the icon tint (vertex color) but not saturation/brightness, which need CPU
  pixels; compressed DDS are not decoded. Documented limitation (Complexity Tracking).
- **Editor**: a new **Icons** tab: spell/shout/power list of the character (`Actor::GetActorBase` spells, race spells,
  added spells, known shouts), search box, current icon, "Automatic" reset; picker with the type icons and one section per
  atlas group; manual hit-testing clamped to the picker's visible rect (fork fix for misclicks after scrolling);
  double-click opens an enlarged preview (`DrawMagnifyPopup`). Choice applies immediately and saves
  `IntegratedMagic_Spells.json`.

**Rationale**: FR-023 to FR-025; one resolution point (`FindFormIcon`) so the HUD, popup and preview agree; lazy DDS
keeps start-up within SC-007 (the fork loaded every atlas at `Init()`).

**Alternatives considered**: DirectXTex to decode BC formats for grading (new dependency, constitution technical
constraints); loading all atlases at start-up (fork; tens of MB of VRAM for icons never chosen).

---

## R9. Presets and auto-switch: one Application controller

**Decision**: a new `Application::PresetController` (main thread, called from `SpellSystemController::OnFrame` before
`DispatchSlotEvents`), plus `Persistence::PresetDB` (file I/O only).

- **Storage**: `SKSE/Plugins/IntegratedMagics/Presets/<name>.json`, format in
  [config-files.md](contracts/config-files.md) §5 (`formatVersion` 1). Names: 1-64 characters, `<>:"/\|?*` and control
  characters rejected in the export popup, trailing dots/spaces trimmed, case-insensitive uniqueness.
- **Export** (menu): `PresetDB::CaptureCurrent()` builds `PresetData` from `MagicConfig`, `styles.ini` text,
  `MagicConfigAdapter` slots and `SpellSettingsDB`; overwrite asks first; writes the file.
- **Import / auto-switch** (`PresetController::RequestApply(PresetData, ApplyMode::Full|Gameplay, manual)`): the data
  is already in memory: the menu loads the file with `PresetDB::Load` on the Import click (a load error shows its message
  and queues nothing), auto-switch copies it from the index. The controller never reads a file on the frame path; its
  only file operations are the writes of steps 2-4 (plan Complexity Tracking). On the next `OnFrame`:
  1. a manual import with a session active → `HandleForceExitResult(MagicState::ForceExit())` once; the request then
     stays pending, applying nothing, while `MagicState::IsActive()` or `IsWaitingSheatheRestore()` is true, and applies
     on the first frame where both are false (FR-022: gear restored, then apply);
  2. config: slot count, hotkeys, modifiers, HUD layout/grid columns → `MagicConfig` + `Save()` + hotkey reload
     (`NotifyConfigSaved`); `Full` also writes the `styles.ini` text and applies it from memory with `StyleConfig::ApplyIniText` (fonts rebuild through
     the existing `RebuildIfNeeded`, icon grading through `UpdateIconColorGrading`);
  3. slots: resolve each stable key (`TESDataHandler::LookupForm`), count the unresolved, apply through
     `MagicConfigAdapter`, then write them at once for the current save (`SaveSpellDB::Upsert(currentKey)` +
     `SaveToDisk`; no save loaded → only in memory, log); `RequestFormIcons` for the new forms;
  4. per-spell settings: `SetByStableKey(..., keepIcon = true)` + `Save()`;
  5. result message for the menu (`skipped=<n>`), log `[Preset] applied '<name>' mode=<full|gameplay> skipped=<n>`.
  The current save key is exposed by `plugin.cpp` through `Persistence/CurrentSave.h` (`CurrentSaveKey()`).
- **Auto-switch**: `PresetDB` keeps an in-memory index `stance → PresetData` of the presets with auto-switch, rebuilt at
  `kDataLoaded` and after every export, overwrite and delete; no file is read on the frame path. `PresetController`
  samples the stance every 0.5 s while: no menu is open (`g_softBlocked`), **no session is active and no restore is
  pending** (`MagicState::IsActive()`, `IsWaitingSheatheRestore()`), a save is loaded. On a change to a stance with a preset, it applies `Gameplay`. Stance changes while a
  session is active are ignored and the stance is re-read afterwards (amended FR-022): the slot itself changes the
  stance (it equips spells), so switching then would end every spell slot at its own start. Two presets on one stance: the
  first by name wins, warning at index time.
- **Stance**: `Shared/StanceType.h` keeps only the enum and pure helpers (`IsSneakCondition`, `ToBaseStance`);
  detection (`DetectCurrentStance`, race lookups through function-local statics, constitution invariant on DLL-load
  statics) moves to `Application/StanceDetector.cpp`. Rules as in the fork (right hand decides; staff right = Staff;
  spell right = two spells; one-handed right + empty left = dual wield).
- **Preview**: the menu loads the file once when the preview opens (never per frame), builds a `HudView` from it
  (slots resolved, owned flags via `KnownForms`), and draws it with `SlotLayout` and the slot drawing helpers, unscaled,
  hotkeys inside the border, names beside the slot. Draggable window.

**Rationale**: constitution I (UI does not mutate `MagicState`; effects through Application), III (gear restored before
a manual import; no auto-switch mid-session), frame budget (no reads on the frame path; writes only when data changes).
The fork applied presets from `HudController` and the menu, reading every preset file at each stance change.

**Alternatives considered**: applying from the menu directly (UI mutating config and slots while a session may run);
re-reading files at each stance change (the fork; file I/O on the frame path); ending the active slot on auto-switch
(the spec's first FR-022; breaks every spell slot, as above).

---

## R10. Chinese-language support (opt-in)

**Decision**:

- **Search**: `include/UI/PinyinInitials.h` (static CJK → initial table, from the fork) and `ToPinyinSearchKey` in a new
  `UI/SearchText.h`; the Icons tab list and picker match the lower-cased search text against the display name, the
  English fallback name and the pinyin initials.
- **Strings**: every new label goes through `Strings::Get(key, english)`; the shipped English
  `SKSE/Plugins/IntegratedMagic_Strings.txt` gains every new key. Atlas group and icon names use `Atlas_<stem>` /
  `AtlasIcon_<name>` with the raw name as fallback, so the English file needs no 2244 atlas lines.
- **Optional translation**: the fork's file, completed with the keys added here and since 1.5.1 (left in English where
  no translation exists), ships outside the main package at
  `packaging/optional/chinese-simplified/SKSE/Plugins/IntegratedMagic_Strings.txt`, as a separate optional download.
- **Fonts** (FR-032): nothing forced. `TexDesiredWidth = 4096` only when `RangeChineseSimplified`, `RangeJapanese` or
  `RangeKorean` is on; the spec 011 size guard stays. FR-032a: a missing configured font falls back to the bundled
  `resources/fonts/FuturaStd-Book.otf` before ImGui's default, with an always-on warning naming both paths. No CJK font
  is bundled; the README explains how to point `[Font] Path` at one.

**Rationale**: Clarification Q3 (opt-in). The fork's forced Simplified-Chinese range and bundled CJK font cost every
player memory and start-up time.

**Alternatives considered**: shipping the Chinese file in the main package under another name with a language setting
(the strings loader reads one fixed file name; a language switch is a new feature not in scope).

---

## R11. What is not taken from the fork

**Decision**: not ported: the fork's cast-flow files (spec finding 2), `KnownSpells.h` (R7), `spellNameFontScale`
(spec 011), the 0.95 scale of built-in icons, the fork's `#define DEBUG` handling, the removed hook-install logs, the
build wrapper `tools/im_ng_build.bat`, the vendored CommonLibSSE-NG, and `docs/TEST_MATRIX.md` (this repository's
quickstarts cover it). Fork Chinese comments are translated or dropped (FR-003).

**Rationale**: spec FR-002 and finding 3.

---

## R12. Observability and documentation

**Decision**: debug lines with prefixes `[Input]` (gating, freeze, migration, weapon gate), `[HUD]`, `[Icons]` (choice,
atlas index/load), `[Preset]` (export, apply, auto-switch, stance), always-on warnings for unreadable files, the
migration line and the font fallback. Exact lines in the contracts and the quickstart. `.claude/CLAUDE.md` gains
sections for modifiers, presets/auto-switch, custom icons, and updates "Input system", "Config & persistence", "Icon
sources", "Common tasks"; `README.md` describes the features and credits the fork's author; version 1.8.0.

**Rationale**: constitution VI and merge gate 4.
