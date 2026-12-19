---

description: "Task list for spec 022: bring the personal fork's features and fixes into the mod"
---

# Tasks: Bring the personal fork's features and fixes into the mod

**Input**: Design documents from `specs/022-merge-fork-features/`

**Prerequisites**: [plan.md](plan.md), [spec.md](spec.md), [research.md](research.md), [data-model.md](data-model.md),
[contracts/config-files.md](contracts/config-files.md), [contracts/input-gating.md](contracts/input-gating.md),
[quickstart.md](quickstart.md)

**Tests**: no automated test tasks. The spec asks for none and the constitution (principle VI) validates through build
checks plus in-game quickstart cases, so every phase ends with a build task and a quickstart task.

**Organization**: one phase per user story, in the **slice order of research R1** (S1 to S8). That order follows the
dependencies (presets need modifiers, icons and the HUD extras, auto-switch needs presets), so it differs from the plain
priority order only where a P3 story must land before a P2 one that uses it.

## Format: `[ID] [P?] [Story] Description`

- **[P]**: can run in parallel (different files, no dependency on an unfinished task)
- **[Story]**: the user story of spec.md the task serves (US1-US8)
- Paths are relative to the repository root `D:\repositorios\Integrated-Magics`
- **Fork reference**: `git show fork/main:<path>` shows a fork file; `git diff 8fc41d1 fork/main -- <path>` shows what the
  fork changed (ignore spec finding 2: the fork's older cast flow is never taken)

## Rules for every task

- Constitution layers (principle I): new options go through `include/Config/Config.h` + a Port in
  `include/Config/Ports/` + `src/Config/ConfigAdapter.cpp` in the same task group; `UI/` never mutates `MagicState`.
- English identifiers, comments and log text; translate or drop the fork's Chinese comments (FR-003).
- Every new UI label uses `IntegratedMagic::Strings::Get("<Key>", "<English>")`, and the key is added to
  `SKSE/Plugins/IntegratedMagic_Strings.txt` in the same phase (FR-031).
- SKSE menu pair rule (spec 006): every `BeginDisabled`/`EndDisabled`, style push/pop and `PushID`/`PopID` is an
  unconditional pair, or tests a `const` local computed before the control.
- Debug logs use `MAGIC_DEBUG_LOG` with the prefix named in the task; values used only by a debug log are
  `[[maybe_unused]]`.
- New `.cpp` files are picked up by `cmake/CollectFiles.cmake` (`GLOB_RECURSE CONFIGURE_DEPENDS`); re-run the configure
  step after adding one.

---

## Phase 1: Setup

**Purpose**: confirm the branch, the fork reference and a clean baseline.

- [X] T001 Confirm the repository state in the repository root: current branch `feat/fork-features-merge`, `git fetch fork`, `git rev-parse --short fork/main` is `1fb99fd`, the `fork` push URL is `DISABLED`; if `main` moved past `cc9340a`, rebase the branch on it first
- [X] T002 Configure and build the `release` and `debug` CMake presets from `CMakeLists.txt` at the branch start and confirm 0 warnings for both (baseline for quickstart §0.1)
- [X] T003 [P] Prepare the in-game test setup of quickstart §1 outside the repository: a copy of a 1.7.2 `IntegratedMagic.ini` with `[Modifier] GamepadPosition = 2`, an `IntegratedMagic_Spells.json` with `"version": 3`, and the two test saves described there (confirmed by the user in game, 2026-12-19)

---

## Phase 2: Foundational

**Purpose**: baselines that the per-slice checks compare against. The stories share no new infrastructure: every shared
piece (for example `KeyBadge.h`, `StyleConfig::IniPath()`) is created in the first story that needs it.

- [X] T004 Record the quickstart §0 baselines in `specs/022-merge-fork-features/quickstart.md` §0 (append a "Baseline at cc9340a" line): the line count of `grep -rn "RE::" src/Input include/Input` and of `grep -rnP "[\x{4e00}-\x{9fff}]" src include`, so later checks can say "no new line"

**Checkpoint**: baseline recorded; slices can start.

---

## Phase 3: User Story 1 - Mouse side buttons are shown and named (Priority: P1) 🎯 MVP

**Goal**: M4/M5 bound keys show a keycap on the HUD and popup and a name in the menu; any key without an image is drawn
as text (slice S1, research R2).

**Independent Test**: bind slot 1 to M4 and slot 2 to M5 + 1; check the HUD, the popup and the Controls tab
(quickstart §3).

### Implementation for User Story 1

- [X] T005 [P] [US1] Create `include/UI/KeyBadge.h` (namespace `IntegratedMagic::KeyBadge`, includes only `Shared/InputConstants.h`, `<string>`, `<string_view>` and the ImGui header used by `src/UI/Slotdrawer.cpp`; no `RE::`): `inline constexpr int kSide1 = kMouseButtonBase + 3;` (259), `kSide2 = kMouseButtonBase + 4;` (260), `[[nodiscard]] constexpr std::string_view CompactName(int code)` returning `"M4"`/`"M5"` for those codes and an empty view otherwise, `[[nodiscard]] std::string KeyName(int code, bool keyboard)`, and `void DrawKeyText(ImDrawList* dl, ImVec2 boxMin, ImVec2 boxMax, std::string_view text, ImU32 tint)` (text centered in the box, font size reduced until it fits the box width)
- [X] T006 [US1] Create `src/UI/KeyBadge.cpp` (after T005) implementing `KeyBadge::KeyName` by porting the fork's `KeyNameFromCode` (`git show fork/main:src/UI/MENU.cpp`, around line 174): gamepad names by button index, `CompactName` first for mouse codes, "Mouse Left/Right/Middle", `F1`-`F10`, letters and the rest of the scancode switch; labels go through `Strings::Get("Key_<Name>", "<Name>")` instead of the fork's `LocKey`; and `KeyBadge::DrawKeyText`
- [X] T007 [US1] In `include/UI/TextureManager.h` change `kBlankKeyIndex` from 259 to 300 and add `static_assert(kBlankKeyIndex >= kMouseButtonBase + 10 && kBlankKeyIndex < kMaxCode, "blank keycap index must not be a real key or mouse code");` then grep `src/UI` for any literal `259` used as the blank keycap and replace it with `kBlankKeyIndex`
- [X] T008 [US1] In `src/UI/TextureManager.cpp` add `{"M4_Key_Dark.svg", KeyBadge::kSide1}` and `{"M5_Key_Dark.svg", KeyBadge::kSide2}` to `kb_named_map_` so `LoadKeyboardIconOnDemand` loads them lazily from Wheeler's `SKSE/Plugins/wheeler/resources/key/` like every other hint icon (never from the plugin's own folder, FR-005); when a keyboard index has no file, log once per index `MAGIC_DEBUG_LOG("[HUD] hint icon missing: kb index={} tried={}", ...)`
- [X] T009 [US1] In `src/UI/Slotdrawer.cpp` `DrawSlotHotkeyIcons`: when `GetKeyboardIcon(code)` is not valid for a keyboard/mouse code, draw `KeyBadge::CompactName(code)` (else `KeyBadge::KeyName(code, true)`) with `KeyBadge::DrawKeyText` in the keycap's box using the icon tint, and advance the row by the same width as a keycap so the next keycaps never overlap (FR-006); this covers the popup too, which calls `SlotDrawer::DrawSlotHotkeyIcons` from `src/UI/Popupdrawer.cpp`
- [X] T010 [US1] In `src/UI/MENU.cpp` `DrawKeyValueCapture`: after the code `InputInt`, show `KeyBadge::KeyName(v, wantKeyboard)` with `SameLine()` + `TextDisabled`, so a row holding M4/M5 reads "M4"/"M5" (US1 AS5); add the `Key_*` English names used by `KeyName` to `SKSE/Plugins/IntegratedMagic_Strings.txt`
- [X] T011 [P] [US1] Copy the square-canvas keycaps from the fork into the package: `git show fork/main:assets/keyboard/M4_Key_Dark.svg > SKSE/Plugins/wheeler/resources/key/M4_Key_Dark.svg` and the same for `M5_Key_Dark.svg` (fork commit `aa1c2b3` version); check both files are valid SVG with a square `viewBox` (FR-005a: no other key or type icon is added)
- [X] T012 [P] [US1] Copy the generator into `tools/gen_sidekey_svg.py` from `fork/main:tools/gen_sidekey_svg.py`, translate any Chinese comment to English, and add a header comment saying it regenerates `SKSE/Plugins/wheeler/resources/key/M4_Key_Dark.svg` and `M5_Key_Dark.svg`
- [X] T013 [US1] Update `.claude/CLAUDE.md` "Icon sources" (in "HUD / UI"): blank keycap index 300 with its `static_assert`, M4/M5 keycaps read from Wheeler's `key/` and shipped by the package, the `KeyBadge` text fallback for any key without an image (merge gate 4)
- [X] T014 [US1] Build both presets with 0 warnings (quickstart §0) and run quickstart §3 in game on the debug build (confirmed by the user in game, 2026-12-19)

**Checkpoint**: US1 complete; it can ship on its own (MVP).

---

## Phase 4: User Story 2 - Several modifier keys, each for a range of slots (Priority: P1)

**Goal**: up to 4 keyboard and 4 gamepad modifiers with slot ranges, through effective combos in the hotkey cache;
one-time INI migration; the fork's confirm-based menu; gold modifier keycaps on the HUD (slice S2, research R3-R5,
[input-gating.md](contracts/input-gating.md)).

**Independent Test**: Shift over slots 5-8 and Alt over 9-12 with keys 1-4 reused; 12 of 12 combinations fire the
expected slot (quickstart §4); a 1.7.2 INI behaves as before (quickstart §2).

### Config and migration

- [X] T015 [P] [US2] Create `include/Config/ModifierBinding.h`: `struct ModifierBinding { int code{-1}; int rangeStart{-1}; int rangeEnd{-1}; [[nodiscard]] bool Used() const; [[nodiscard]] bool WholeHud() const; [[nodiscard]] bool InRange(int slot, int slotCount) const; }` with the data-model §1 rules verbatim: `code` "-1 unused; keyboard 0-399 (mouse 256+), gamepad 0-15", `rangeStart` "-1 = whole HUD; else 0..63", `rangeEnd` "≥ `rangeStart`; ignored when `rangeStart` is -1", and `InRange(slot)` = `rangeStart < 0 || (rangeStart ≤ slot ≤ min(rangeEnd, slotCount - 1))`; no game types
- [X] T016 [P] [US2] Add `inline constexpr std::size_t kMaxModifiers = 4;` to `include/Config/Limits.h`
- [X] T017 [US2] In `include/Config/Config.h` replace the two modifier position fields with `std::array<ModifierBinding, Config::kMaxModifiers> modifierKeyboard{}` and `modifierGamepad{}` (same thread-safety pattern as the surrounding fields); in `include/Config/Ports/InputBindings.h` replace `ModifierKbPosition()` / `ModifierGpPosition()` with `ModifierKb()` / `ModifierGp()` returning the array by value; update `include/Config/ConfigAdapter.h` and `src/Config/ConfigAdapter.cpp`
- [X] T018 [US2] In `src/Config/Config.cpp` load: read `KeyboardModifierN`, `KeyboardModifierNStart`, `KeyboardModifierNEnd`, `GamepadModifierN`, `GamepadModifierNStart`, `GamepadModifierNEnd` (N = 1..4, default -1) per [config-files.md](contracts/config-files.md) §1; validate (keyboard code outside `0..399` or gamepad code outside `0..15` → -1; `Start < 0` → whole HUD; `Start > End` or `Start ≥ 64` → whole HUD and always-on warning `[Input] Modifier <kb|gp><N>: invalid range <s>-<e> -> whole HUD`); new keys win when both old and new exist
- [X] T019 [US2] In `src/Config/Config.cpp` migration: when no `KeyboardModifier1..4` key exists and `KeyboardPosition` is 1-3, set keyboard modifier 1 to `{slot 1's KeyboardScanCode<Position>, -1, -1}`; same for gamepad with `GamepadPosition` / `GamepadButton<Position>`; log always on `[Input] Modifier migrated: <kb|gp> position=<p> -> code=<c> whole HUD`; remove the `propagate` step that copied the modifier key into every slot's combo
- [X] T020 [US2] In `src/Config/Config.cpp` save: write all 24 new keys and delete `KeyboardPosition` and `GamepadPosition` from `[Modifier]` so the migration runs once
- [X] T021 [P] [US2] In the shipped `SKSE/Plugins/IntegratedMagic.ini` replace `[Modifier]` with `GamepadModifier1 = 15`, `GamepadModifier1Start = -1`, `GamepadModifier1End = -1` plus commented documentation of the 24 keys (former `GamepadPosition = 2`)

### Input layer: effective combos and freeze

- [X] T022 [US2] In `include/Input/HotkeyMatcher.h` introduce `inline constexpr std::size_t kComboCapacity = 3 + Config::kMaxModifiers;` and `using Combo = std::array<int, kComboCapacity>;` and change every helper that takes `std::array<int, 3>` (`AnyEnabled`, `ComboContains`, `ComboDown`, `AnyComboKeyDown`, `FindExtraHeldCode`, `ComboExclusiveNow`, `ComboKeyCount`, `ComboHeldCount`, `ComboContainsAll`, `ComboStrictSubset`, `ComboSameKeys`) to take `Combo`
- [X] T023 [US2] In `include/Input/HotkeyCacheStore.h` change `SlotHotkeys::kb`, `gp` and the `hud` combo to `Combo` (filled with -1) and add `std::array<int, Config::kMaxModifiers> frozenByKb{-1,-1,-1,-1}` and `frozenByGp{-1,-1,-1,-1}` (data-model §2)
- [X] T024 [US2] Update the remaining `std::array<int, 3>` combo users to `Input::Combo`: `BeatsOnDevice` in `src/Input/ExclusiveTracker.cpp` and `using Combo` in `src/Input/MagicMenuHold.cpp`; grep `src/Input` and `src/Application` for other 3-wide combo copies and convert them
- [X] T025 [US2] In `src/Input/HotkeyMatcher.cpp` `LoadHotkeyCache_FromConfig`: build each slot's effective combo per [input-gating.md](contracts/input-gating.md) §1 (`own(s)` = bound keys minus every modifier code of that device; `gating(s)` = codes of modifiers whose range contains `s`, a range past the slot count ending at the last slot; `effective(s)` = `own ∪ gating` without duplicates; `foreign(s)` into `frozenByKb`/`frozenByGp`; `own(s)` empty → no combo on that device); debug log per slot `[Input] LoadHotkeyCache: slot=<s> kb=[...] gp=[...] effKb=[...] effGp=[...] frozenKb=[...] frozenGp=[...]`
- [X] T026 [US2] In `src/Input/HotkeyMatcher.cpp` / `include/Input/HotkeyMatcher.h` add `[[nodiscard]] bool SlotComboDownGated(int slot, bool gamepad, const HotkeyCacheStore&, const KeyStateStore&)` = effective combo down and no `frozenBy*` code down; when the slot's own keys are down but a foreign modifier is held, debug log `[Input] Gating: slot=<s> frozen by <kb|gp>:0x<code>` once per press; replace `LoadModifierBinding_FromConfig` with a helper filling all modifier codes of both devices
- [X] T027 [US2] Use `SlotComboDownGated` instead of `ComboDown` at the three activation points only: `ExclusiveTracker` pass 1 (`kbArr`/`gpArr` in `src/Input/ExclusiveTracker.cpp`), the `d = {...}` test in `src/Input/QuickBindResolver.cpp`, and `SlotComboDown` in `src/Input/HotkeyMatcher.cpp`; leave hold-back candidates (`src/Input/InputFilter.cpp`), `src/Input/MagicMenuHold.cpp`, `ConsumeHeldBackForCombo` and `FindExtraHeldCode` on the effective combo unchanged (research R3 item 3)
- [X] T028 [US2] In `include/Application/InputController.h` and `src/Application/InputController.cpp` replace `m_modifierKbCode` / `m_modifierGpCode` with the arrays of modifier codes; `IsModifierHeld()` = any configured modifier of either device held; add `[[nodiscard]] bool IsSlotModifierDown(int slot) const` (all gating modifiers of the slot held and no foreign one) for the HUD

### HUD

- [X] T029 [US2] In `include/UI/HudView.h` remove `HudView::modifierKbPos` / `modifierGpPos`; add `modifierKbCode`, `modifierGpCode` (the widget's modifier: first whole-HUD one, -1 if none), `modifierKbCodes[4]`, `modifierGpCodes[4]`; add to `SlotView` `gatingKbCodes[4]`, `gatingKbCount`, `gatingGpCodes[4]`, `gatingGpCount`, `modifierDown` (data-model §3)
- [X] T030 [US2] In `src/UI/HudFrameLogic.cpp` `FillHudViewFromConfig`: fill the new `HudView`/`SlotView` fields from `IInputBindings::ModifierKb()/ModifierGp()` (gating codes = range modifiers plus whole-HUD ones other than the widget's) and `SlotView::modifierDown` from the input controller; `modifierHeld` stays "any modifier held"
- [X] T031 [US2] In `src/UI/Slotdrawer.cpp`: `DrawModifierWidget` shows `modifierKbCode`/`modifierGpCode` of the displayed device; `DrawSlotHotkeyIcons` draws the slot's `gatingKbCodes`/`gatingGpCodes` as **gold** keycaps before its own keys (a modifier without an image uses the T009 text fallback, tinted gold) and skips any own key that appears in `modifierKbCodes`/`modifierGpCodes` (replaces the `suppressMod` / `modPos` rule at lines ~726-744); the `OnModifier` button-label visibility uses `SlotView::modifierDown`
- [X] T032 [US2] In `include/UI/SlotAnimator.h` change `Update(..., bool modifierHeld, ...)` to take per-slot modifier flags (`std::span<const bool>` or a 64-bit mask) so `slotModifierScale` grows only the slots whose `modifierDown` is true; raise `SlotAnimator::kMaxSlots` from 8 to `Config::kMaxSlots` (the per-slot state `s_slots[kMaxSlots]` is indexed by slot, and slots past 8 must animate too); update the caller in `src/UI/Slotdrawer.cpp` (~line 837)

### Menu (port of the fork's Controls-tab behavior, research R5)

- [X] T033 [US2] In `src/UI/MENU.cpp` port the modifier helpers from `fork/main:src/UI/MENU.cpp` onto `ModifierBinding`: `UnmarkKeyModifier`, `ModifierRangeText`, `SlotIsModifierStart`, `OtherBindingSlotText`, `ClearOtherBindings`, `ClearBindingOfCodeAtSlot`
- [X] T034 [US2] In `src/UI/MENU.cpp` port `PendingConfirm` and `DrawConfirmPopup`: confirm before overwriting a key that is already a modifier, before clearing a modifier, and before marking as a modifier a key bound as a normal key in another slot (listing those slots); confirming removes the old range or unbinds the key there; cancel changes nothing; marking within the key's own slot asks nothing (fork `805b993`); popup position and size use `ImGuiCond_Appearing` so it can be dragged
- [X] T035 [US2] In `src/UI/MENU.cpp` `DrawInputDetailRow` / `DrawKeyValueCapture`: replace the current "M" button behavior (which set the position) with the fork's: mark the row's key as a modifier with range start = end = the selected slot, opening `DrawModifierRangePicker` (ported) to set the end; ranges may overlap; when 4 modifiers of the device already exist, show `Conflict_ModifierSlotsFull`
- [X] T036 [US2] In `src/UI/MENU.cpp` port `DrawModifierDetailPanel` (list and clear every modifier of both devices; clearing also clears the binding it was set on via `ClearBindingOfCodeAtSlot`, FR-011) and highlight in gold, in the Controls tab's left slot list, each slot where a modifier's range starts (`SlotIsModifierStart`)
- [X] T037 [US2] Check every new widget in `src/UI/MENU.cpp` against the spec 006 pair rule (unconditional `BeginDisabled`/`EndDisabled`, push/pop and `PushID`/`PopID` pairs) and add the new English keys (`Btn_MarkModifier`, `Modifier_*`, `Confirm_*`, `Conflict_ModifierSlotsFull`, ...) to `SKSE/Plugins/IntegratedMagic_Strings.txt`
- [X] T038 [US2] Update `.claude/CLAUDE.md` "Input system" and "Config & persistence": `ModifierBinding` and `[Modifier]` keys with the one-time migration, effective combos (`Combo`, `kComboCapacity = 7`), freeze lists, `SlotComboDownGated` at the three activation points, the new `HudView`/`SlotView` modifier fields and per-slot `SlotAnimator` flags; add the gating rule to "Invariants to preserve" (merge gate 4)
- [X] T039 [US2] Build both presets with 0 warnings; check quickstart §0.3 (no new `RE::` in `src/Input`, `include/Input`); run quickstart §2 (upgrade baseline) and §4 (modifiers) in game (confirmed by the user in game, 2026-12-19)

**Checkpoint**: US1 and US2 work; a 1.7.2 setup is unchanged.

---

## Phase 5: User Story 6 - Slots only fire with weapons drawn (Priority: P3)

**Goal**: opt-in patch flag; while sheathed, slot input passes untouched to the game (slice S3, research R6,
[input-gating.md](contracts/input-gating.md) §3).

**Independent Test**: quickstart §5.

- [X] T040 [US6] Add `requireWeaponDrawnPatch` (bool, default `false`) to `include/Config/Config.h`, load/save `[Patches] RequireWeaponDrawnPatch` in `src/Config/Config.cpp`, add `RequireWeaponDrawn()` to `include/Config/Ports/PatchSettings.h` and implement it in `include/Config/ConfigAdapter.h` / `src/Config/ConfigAdapter.cpp`
- [X] T041 [US6] In `src/Application/InputController.cpp` `ProcessAndFilter`: once per call compute `slotsGated = RequireWeaponDrawn() && !spellSystemActive && weaponState ∉ {kDrawn, kWantToDraw, kDrawing}` (player `AsActorState()->GetWeaponState()`; a running session is never gated, so its release and exits are unchanged). While gated: keep `ProcessButtonEvents` (key state), `UpdateHudToggleState` (wheel toggle) and the Magic Menu branch (`FilterMagicMenuEvents`/`TickMagicMenuHold`, quick bind) as they are; skip `UpdateSlotsIfAllowed` and `FilterEvents`, so no slot edge fires and every event reaches the game. On the frame the gate turns on, call `DiscardExclusivePending` for every slot (as the existing menu-block transition does) so nothing stays held back. Debug log on change `[Input] WeaponDrawnGate: <on|off> (weaponState=<n>)`; no `RE::` enters `src/Input`
- [X] T042 [US6] In `src/UI/MENU.cpp` `DrawPatchesTab` add the "Require weapon drawn" checkbox with tooltip, and the keys `Patch_RequireWeaponDrawn` / `Patch_RequireWeaponDrawn_Tip` in `SKSE/Plugins/IntegratedMagic_Strings.txt`; document the key (commented, `false`) in `SKSE/Plugins/IntegratedMagic.ini`
- [X] T043 [US6] Update `.claude/CLAUDE.md` "Config & persistence" patch list with `requireWeaponDrawnPatch` and "Input system" with the weapon-drawn gate in `InputController::ProcessAndFilter` (merge gate 4)
- [X] T044 [US6] Build both presets with 0 warnings and run quickstart §5 in game (confirmed by the user in game, 2026-12-19)

**Checkpoint**: patch off = identical behavior.

---

## Phase 6: User Story 7 - HUD layout extras (Priority: P3)

**Goal**: X/Y spacing, popup "Follow", opt-in 2×2 two-spell grid, lock mark on unowned forms (slice S4, research R7).

**Independent Test**: quickstart §6.

- [X] T045 [US7] In `include/Config/StyleConfig.h` add `float slotSpacingX{0.f}`, `float slotSpacingY{0.f}` ("clamped 0-200 on load and edit"), `bool twoSpellGrid{false}`, `HudLayoutType::Follow = 4` ("valid for `popupLayout` only; `hudLayout = Follow` read from a file is treated as `Circular`") and `static std::filesystem::path IniPath()` (data-model §4)
- [X] T046 [US7] In `src/Config/StyleConfig.cpp` load/save `[HUD] SlotSpacingX`, `SlotSpacingY`, `TwoSpellGrid` and accept `Follow`/`4` in `GetLayout` for `[Popup] Layout` only (treat it as `Circular` for `[HUD]`); make `Load`/`Save` use `IniPath()` instead of the inline `.\Data\SKSE\Plugins\IntegratedMagics\styles.ini` literal; split `Load` into the file read and `static void ApplyIniText(std::string_view text)` (parses with SimpleIni `LoadData` and applies the values), so a preset's theme can be applied from memory without reading the file
- [X] T047 [US7] In `include/UI/SlotLayout.h` add `spacingX`, `spacingY` parameters to `Compute` and `BoundingHalf` (horizontal adds `spacingX`, vertical `spacingY`, grid both, circular ignores them); pass `st.slotSpacingX`/`slotSpacingY` from the HUD in `src/UI/Slotdrawer.cpp` and `0, 0` from `src/UI/Popupdrawer.cpp`
- [X] T048 [US7] In `src/UI/Popupdrawer.cpp` resolve `popupLayout == HudLayoutType::Follow` to `StyleConfig::Get().hudLayout` before computing the layout
- [X] T049 [US7] In `include/UI/HudView.h` add `leftOwned`, `rightOwned`, `shoutOwned` to `SlotView`; fill them in `src/UI/HudFrameLogic.cpp` with `PlayerHasSpell` / `PlayerCanUseShout` from `include/Shared/KnownForms.h` (spec 018), next to the existing `owned`
- [X] T050 [US7] In `src/UI/Slotdrawer.cpp` add `DrawLockedOverlay(ImDrawList*, ImVec2 center, float size, ImU32 color)` (vector lock glyph ported from `fork/main:src/UI/Slotdrawer.cpp`, no asset) and draw it over each icon whose `*Owned` is false, in addition to the spec 018 unavailable look; declare it in `include/UI/SlotDrawer.h` and call it in `src/UI/Popupdrawer.cpp` for each popup slot icon (the popup reads the same `SlotView` filled by `FillHudViewFromConfig`, so T049 already gives it the owned flags; check that the popup slot views come from that function, and fill the flags there too if the popup builds its own views)
- [X] T051 [US7] In `src/UI/Slotdrawer.cpp` add the 2×2 two-spell drawing: when `twoSpellGrid` is on and the slot holds two different spells, draw left/right spell icons on the top row and their type icons (`TextureManager::GetIcon(ClassifySpell(...))`) on the bottom row, each cell a quarter of the slot, no overlap, locks per cell; with the option off keep today's drawing exactly; use the same helper from `src/UI/Popupdrawer.cpp` (declared in `include/UI/SlotDrawer.h` for the preset preview)
- [X] T052 [US7] In `src/UI/MENU.cpp` `DrawHudTab`: sliders "Extra horizontal spacing" / "Extra vertical spacing" (0-200), checkbox "Two-spell slots as a 2×2 grid", and add "Follow" to the popup layout combo only (not the HUD layout combo); add the English keys to `SKSE/Plugins/IntegratedMagic_Strings.txt`
- [X] T053 [US7] Update `.claude/CLAUDE.md` "HUD / UI": `SlotSpacingX`/`SlotSpacingY`, `HudLayoutType::Follow` (popup only), `TwoSpellGrid`, the per-form owned flags and the lock mark, `StyleConfig::IniPath()` and `ApplyIniText` (merge gate 4)
- [X] T054 [US7] Build both presets with 0 warnings and run quickstart §6 in game (confirmed by the user in game, 2026-12-19)

**Checkpoint**: every new option at default = the 1.7.2 look.

---

## Phase 7: User Story 4 - Choose a custom icon for each spell (Priority: P2)

**Goal**: per-form icon choice (type icon or atlas sub-icon), settings format v4, atlases indexed at `kDataLoaded` and
loaded lazily, Icons tab with picker and magnifier (slice S5, research R8).

**Independent Test**: quickstart §7.

### Data

- [X] T055 [P] [US4] In `include/Shared/SpellSettings.h` add `std::string icon;` with the data-model §6 rule: `""` automatic, `type:<stem>`, `atlas:<csvStem>/<iconName>`; `school:` read as `type:`
- [X] T056 [US4] In `include/Persistence/SpellSettingsDB.h` / `src/Persistence/SpellSettingsDB.cpp`: bump the file to `"version": 4`; v3 files load with `icon = ""`; a version above 4 loads known fields and logs `[Icons] spell settings version <v> is newer than 4; unknown fields ignored`; read `school:` as `type:`; add `SetIcon(RE::TESForm*, std::string key)` (saves the file), `GetIcon(std::uint32_t formID)`, `IconVersion()` (atomic counter bumped on every icon change and on `Load`), `GetAllEntries()`, `SetByStableKey(std::string_view key, const SpellSettings&, bool keepIcon = true)` ([config-files.md](contracts/config-files.md) §4)

### Texture side

- [X] T057 [US4] In `include/UI/TextureManager.h` add `ImVec2 uv0{0,0}`, `ImVec2 uv1{1,1}` to `TextureManager::Image`, and pass them in every icon draw call (`AddImage`, `AddImageRounded`, `ImGui::Image`/`ImGuiMCP::Image`) in `src/UI/Slotdrawer.cpp`, `src/UI/Popupdrawer.cpp` and `src/UI/MENU.cpp`
- [X] T058 [US4] Extend `include/UI/IconDecodeWorker.h` / `src/UI/IconDecodeWorker.cpp` with a raw-file request kind (read a DDS file's bytes off-thread, no game, D3D or ImGui calls) next to the existing SVG decode; results carry the bytes and the group stem
- [X] T059 [US4] In `src/UI/TextureManager.cpp` add the atlas index (data-model §7: `AtlasGroup {stem, ddsPath, state Indexed→Queued→Ready|Failed, Image atlas}`, `AtlasIcon {group stem, name, uv0, uv1}`) and `static void IndexAtlases()`: scan `SKSE/Plugins/IntegratedMagics/resources/icons/atlas/` for `<stem>.csv` + `<stem>.dds`, parse both CSV layouts (`IconName u0 v0 u1 v1` and `FormID Plugin u0 v0 u1 v1 Name`, port from `fork/main:src/UI/TextureManager.cpp` `ReloadAtlasIcons`), skip `icons_cooldown` and `icons_spellproc_overlay`, keep the first name of duplicate UV rects, warn always-on for a DDS without CSV; text parsing only, no texture
- [X] T060 [US4] In `src/UI/TextureManager.cpp` port the DDS header parser (`LoadDDS` from the fork, no new dependency) for DXT1/3/5, BC4/5/6H/7 (DX10 header) and 32-bit uncompressed; create the texture on the main thread in `PumpIconUploads` from worker results (within `kMaxIconUploadsPerFrame`); unsupported or unreadable files → group `Failed` (never retried this session) with an always-on warning naming the file; on success debug log `[Icons] atlas group ready: <stem> <w>x<h>`
- [X] T061 [US4] In `src/UI/TextureManager.cpp` add `GetChosenIcon(std::string_view key)`: `type:<stem>` → the Wheeler type icon `<stem>.svg` through the existing type-icon loading; `atlas:<stem>/<name>` → an `Image` sharing the group SRV with the icon's `uv0`/`uv1`, queueing the group's DDS on first use and returning nullptr until it is ready
- [X] T062 [US4] In `src/UI/TextureManager.cpp` `FindFormIcon`: add step 0 before `unique/` that looks the form up in `icon_choices_` (`FormID → key`, rebuilt only when `SpellSettingsDB::IconVersion()` differs from the version it was built at, or after `kPostLoadGame`) and returns `GetChosenIcon(key)` when it resolves, with source `"choice"` (debug log `icon source: form=<id> -> choice`); a choice that does not resolve falls through to the automatic order and is kept
- [X] T063 [US4] In `src/plugin.cpp` call `TextureManager::IndexAtlases()` at `kDataLoaded` and invalidate `icon_choices_` at `kPostLoadGame`

### Editor

- [X] T064 [US4] In `src/UI/MENU.cpp` add the Icons tab (`Tab_Icons`) after the Patches tab: list the character's spells, powers and shouts (actor base spells, race spells, added spells, known shouts), each with its current icon (`FindFormIcon`), a search box (plain lower-case substring match for now; pinyin arrives in US8), and an "Automatic" reset button that calls `SpellSettingsDB::SetIcon(form, "")`
- [X] T065 [US4] In `src/UI/MENU.cpp` port the picker (`DrawIconEditorTab`, `IconSelectButton` from `fork/main:src/UI/MENU.cpp`): the Wheeler type icons first, then one collapsible section per atlas group (label `Strings::Get("Atlas_<stem>", stem)`, icon tooltips `Strings::Get("AtlasIcon_<name>", name)`); opening a section requests its DDS; manual hit-testing clamped to the picker child's visible rect so a scrolled click picks exactly the icon under the cursor; a click calls `SpellSettingsDB::SetIcon` (applies at once, saves the file)
- [X] T066 [US4] In `src/UI/MENU.cpp` port `DrawMagnifyPopup`: double-click on a picker icon opens an enlarged, draggable preview (`ImGuiCond_Appearing`); then check the new widgets against the spec 006 pair rule and add the English keys (`Tab_Icons`, `Icons_*`) to `SKSE/Plugins/IntegratedMagic_Strings.txt`
- [X] T067 [US4] Update `.claude/CLAUDE.md` "Icon sources" and "Config & persistence": the chosen icon as step 0 of `FindFormIcon`, the `icon_choices_` cache and `IconVersion()`, the atlas index at `kDataLoaded` and lazy DDS loading through `IconDecodeWorker`, `IntegratedMagic_Spells.json` version 4 (merge gate 4)
- [X] T068 [US4] In `src/UI/HudManager.cpp` `DrawHudFrame` add a debug-only timing log (compiled out of release): average and max draw time over 600 frames, `[HUD] frame time avg=<ms> max=<ms> over 600 frames`, used by quickstart §7.8 to check SC-007
- [X] T069 [US4] Build both presets with 0 warnings and run quickstart §7 in game, including the start-up time check with 37 atlases (SC-007) (confirmed by the user in game, 2026-12-19)

**Checkpoint**: chosen icons show in HUD and popup; automatic order unchanged when nothing is chosen.

---

## Phase 8: User Story 3 - Presets: save, preview, load and delete a whole setup (Priority: P2)

**Goal**: preset files with export, overwrite, preview, import (full or gameplay) and delete; apply on the frame path
from an Application controller (slice S6, research R9, [config-files.md](contracts/config-files.md) §5).

**Independent Test**: quickstart §8.

### Persistence

- [X] T070 [P] [US3] Create `include/Persistence/CurrentSave.h` declaring `[[nodiscard]] std::string CurrentSaveKey();` and implement it in `src/plugin.cpp` from the existing `g_currentEssPath` (empty when no save is loaded)
- [X] T071 [P] [US3] Create `include/Persistence/PresetDB.h` with `PresetData` exactly as data-model §8: `formatVersion`, `name`, `slotCount`, `hotkeys[slotCount]` (kb[3], gp[3]), `modKb[≤4]`, `modGp[≤4]` (`ModifierBinding`), `hudLayout`, `gridColumns`, `styleIni` (text), `slots[slotCount]` (left/right/shout stable keys), `spellSettings` (stable key → mode, autoAttack; never `icon`), `autoSwitch {enabled, stance}`; and the API `List()`, `Load(name)`, `Save(data)`, `Delete(name)`, `CaptureCurrent(name)`, `AutoSwitchFor(stance)`
- [X] T072 [US3] Create `src/Persistence/PresetDB.cpp`: folder `SKSE/Plugins/IntegratedMagics/Presets/` (created on first save), one `<name>.json` per preset in the §5 format; names 1-64 characters, `<>:"/\|?*` and control characters rejected, trailing dots/spaces trimmed, case-insensitive uniqueness; on load clamp `slotCount` to 1-64, ignore extra `hotkeys`/`slots` entries and modifiers past 4, treat missing entries as unbound/empty; `formatVersion` above 1 → error `Preset_Error_NewerVersion`; unparsable JSON → error `Preset_Error_Unreadable`; always-on warning for unreadable files; port the JSON layout from `fork/main:src/Persistence/PresetDB.cpp` and add the gamepad modifiers the fork did not store
- [X] T073 [US3] In `src/Persistence/PresetDB.cpp` implement `CaptureCurrent(name)` from `MagicConfig` (slot count, hotkeys, modifiers, layout, grid columns), the text of `StyleConfig::IniPath()`, the slot assignments through `MagicConfigAdapter` (stable keys `<plugin>|<8-hex local ID>`) and `SpellSettingsDB` (mode, autoAttack of the slot forms)

### Application

- [X] T074 [US3] Create `include/Application/PresetController.h` / `src/Application/PresetController.cpp` (main thread): `enum class ApplyMode { Full, Gameplay }`, `RequestApply(PresetData data, ApplyMode, bool manual)` (the data is already loaded: the controller never reads a file), `TakeLastResult()`, state `pending {PresetData, ApplyMode, manual, exitRequested}`, `lastResult {name, ok, skipped, error}`, `Reset()` (data-model §8)
- [X] T075 [US3] In `src/Application/PresetController.cpp` implement the apply sequence of research R9 with no file read on the frame path: (1) manual request with a session active → `HandleForceExitResult(MagicState::ForceExit())` once (`exitRequested = true`), then keep the request pending, applying nothing, while `MagicState::Get().IsActive()` or `IsWaitingSheatheRestore()` is true (FR-022: gear restored, then apply; debug log `[Preset] import waiting for restore`); apply on the first frame where both are false; (2) config: slot count, hotkeys, modifiers, layout, grid columns → `MagicConfig` + `Save()` + `NotifyConfigSaved()`; `Full` also writes `styleIni` to `StyleConfig::IniPath()` and calls `StyleConfig::ApplyIniText(styleIni)` (from memory, no re-read); (3) slots: resolve stable keys with `TESDataHandler::LookupForm`, count unresolved, apply through `MagicConfigAdapter`, then `SaveSpellDB::Upsert(CurrentSaveKey())` + `SaveToDisk` (no save loaded → memory only, debug log), `TextureManager::RequestFormIcons` for new forms; (4) `SpellSettingsDB::SetByStableKey(..., keepIcon = true)` + `Save()`; (5) `lastResult` and debug log `[Preset] applied '<name>' mode=<full|gameplay> skipped=<n>`; the only file operations are the writes of steps 2-4 (plan Complexity Tracking)
- [X] T076 [US3] In `src/Application/SpellSystemController.cpp` `OnFrame` call `PresetController::OnFrame()` before `DispatchSlotEvents()` (after `ConsumeInputExitRequests()`); call `PresetController::Reset()` at `kPostLoadGame` and `kNewGame` in `src/plugin.cpp`

### Menu

- [X] T077 [US3] In `src/UI/MENU.cpp` add the Presets tab: list from `PresetDB::List()`; export popup with name validation messages and an overwrite confirm; Import (Full) button that loads the file with `PresetDB::Load(name)` on the click (never per frame) and, on success, calls `PresetController::RequestApply(data, Full, true)`; on a load error (newer version, unreadable) it shows the message and queues nothing, so the setup stays untouched (the menu never applies itself); Delete with confirm; result popup from `TakeLastResult()` ("N spells skipped", newer-version and unreadable messages); all popups draggable (`ImGuiCond_Appearing`)
- [X] T078 [US3] In `src/UI/MENU.cpp` add the preset preview: load the file once when the preview opens (never per frame), build a `HudView` from it (slots resolved by stable key, per-form owned flags via `KnownForms`, gating codes from the preset's modifiers), draw it unscaled with `SlotLayout::Compute` and the `SlotDrawer` helpers (icons, 2×2 grid when the preset's `styleIni` enables it, lock mark, gold modifiers, M4/M5 keycaps), hotkeys inside the border and names beside each slot, in a draggable window; the live HUD is not changed (port the layout of `fork/main:src/UI/MENU.cpp` preview)
- [X] T079 [US3] Check the Presets tab against the spec 006 pair rule and add every new English key (`Tab_Presets`, `Preset_*`, `Preset_Error_NewerVersion`, `Preset_Error_Unreadable`) to `SKSE/Plugins/IntegratedMagic_Strings.txt`
- [X] T080 [US3] Update `.claude/CLAUDE.md`: a "Presets" section (`PresetDB` file I/O, `PresetController` in `SpellSystemController::OnFrame`, the menu loading the file and queuing the data, the apply sequence and its wait for the restore), the new flow line in "Per-frame data flow", and the presets folder in "Config & persistence" (merge gate 4)
- [X] T081 [US3] Build both presets with 0 warnings and run quickstart §8 in game (SC-004) (confirmed by the user in game, 2026-12-19)

**Checkpoint**: preset round trip restores 100% of exported settings.

---

## Phase 9: User Story 5 - Presets switch automatically with the player's stance (Priority: P3)

**Goal**: a preset tied to one of 19 stances is applied (gameplay only) on a stance change, sampled every 0.5 s, never
while a menu is open, a session is active or a restore is pending (slice S7, research R9, amended FR-022).

**Independent Test**: quickstart §9.

- [X] T082 [P] [US5] Create `include/Shared/StanceType.h` (enum and pure helpers only, no game types): `enum class StanceCondition : std::uint8_t` with the 19 values of data-model §9 (`Fist`, `DualWield`, `SwordShield`, `SpellSword`, `DualSpell`, `Bow`, `TwoHanded`, `Staff`, the same 8 while sneaking at base + 8, `Sheathed` = 16, `Werewolf` = 17, `VampireLord` = 18), `IsSneakCondition`, `ToBaseStance`, `ToString`/`FromString` using the §5 names (`<Base>Sneak` for sneaking)
- [X] T083 [US5] Create `include/Application/StanceDetector.h` / `src/Application/StanceDetector.cpp`: `std::optional<StanceCondition> DetectCurrentStance()` ported from `fork/main:include/Shared/StanceType.h`: werewolf race `Skyrim.esm|0CDD84`, vampire lord race `Dawnguard.esm|00283A` (looked up in function-local statics, never DLL-load statics; a missing Dawnguard simply never matches), then sheathed, then the right-hand rules (staff right = Staff; spell right = two spells; one-handed right + empty left = dual wield; bow/crossbow; two-handed; shield left = SwordShield; spell left = SpellSword), plus sneaking
- [X] T084 [US5] In `src/Persistence/PresetDB.cpp` add the in-memory auto-switch index `stance → PresetData` of presets with `autoSwitch.enabled`, rebuilt at `kDataLoaded` and after every `Save`/`Delete`; two presets on one stance → the first by name wins, always-on warning at index time; `AutoSwitchFor(stance)` reads only this index (no file I/O on the frame path); call the index build from `src/plugin.cpp` at `kDataLoaded`
- [X] T085 [US5] In `src/Application/PresetController.cpp` add the auto-switch path of data-model §8 transition 2: when no request is pending, if `g_softBlocked` (menu open), `MagicState::Get().IsActive()` (session active), `MagicState::Get().IsWaitingSheatheRestore()` (restore pending), or no save is loaded (`CurrentSaveKey()` empty) → reset `sampleSecs` and do nothing else (debug log `[Preset] stance change ignored: session active` when the stance differs during a session); otherwise sample every 0.5 s and, on a change to a stance with an indexed preset, queue it with `RequestApply(<copy of the indexed PresetData>, Gameplay, false)` (no `styleIni`, no icons, no file read), debug log `[Preset] stance <S> -> auto-switch '<name>'`; same stance → no re-apply; `Reset()` clears `lastStance`/`stanceKnown`
- [X] T086 [US5] In `src/UI/MENU.cpp` Presets tab: per preset, an "Auto-switch" checkbox and a stance combo (19 values, labels `Stance_<Name>`), saved through `PresetDB::Save` (which rebuilds the index); add the English keys to `SKSE/Plugins/IntegratedMagic_Strings.txt`
- [X] T087 [US5] Update `.claude/CLAUDE.md` "Presets": the 19 stances, `StanceDetector`, the in-memory auto-switch index, the 0.5 s sampling and the rule that no switch happens while a session is active or a restore is pending (FR-022); add that rule to "Invariants to preserve" (merge gate 4)
- [X] T088 [US5] Build both presets with 0 warnings and run quickstart §9 in game (SC-005), including step 5 (no switch while a two-spell slot is active) (confirmed by the user in game, 2026-12-19)

**Checkpoint**: auto-switch applies within 1 s and never mid-session.

---

## Phase 10: User Story 8 - Chinese-language support (Priority: P3)

**Goal**: pinyin search in the Icons tab, English keys for every new label, optional Simplified-Chinese strings file,
CJK font settings opt-in, FuturaStd fallback (slice S8, research R10).

**Independent Test**: quickstart §10.

- [X] T089 [P] [US8] Copy `fork/main:include/UI/PinyinInitials.h` to `include/UI/PinyinInitials.h` (the static CJK → initial table is data; translate the comments to English); this is the only file allowed to contain CJK characters (quickstart §0.4)
- [X] T090 [P] [US8] Create `include/UI/SearchText.h`: `ToPinyinSearchKey(std::string_view utf8)` (initials of CJK characters, other characters lower-cased) and `MatchesSearch(std::string_view query, std::string_view displayName, std::string_view englishName)` testing the lower-cased query against the display name, the English fallback name and the pinyin initials
- [X] T091 [US8] In `src/UI/MENU.cpp` use `MatchesSearch` for the Icons tab spell list and the icon picker (atlas icon display name and raw name) instead of the plain substring match of T064 (FR-030)
- [X] T092 [US8] In `src/UI/FontLoader.cpp` force no glyph range (unlike the fork): set `TexDesiredWidth = 4096` only when `RangeChineseSimplified`, `RangeJapanese` or `RangeKorean` is enabled, keep the spec 011 size guard; when the configured `[Font] Path` file is missing, fall back to the bundled `Data\SKSE\Plugins\IntegratedMagics\resources\fonts\FuturaStd-Book.otf` (the default path of the shipped `styles.ini`) before ImGui's default with an always-on warning naming both paths (FR-032a)
- [X] T093 [US8] Audit `SKSE/Plugins/IntegratedMagic_Strings.txt` against every `Strings::Get("<Key>"` added on this branch (`git diff main -- src include | grep -o 'Strings::Get("[^"]*"'`) and add any missing English key (FR-031)
- [X] T094 [US8] Create `packaging/optional/chinese-simplified/SKSE/Plugins/IntegratedMagic_Strings.txt` from `fork/main:assets/strings/IntegratedMagic_Strings.txt`, completed with every key of the English file that the fork lacks (left in English where no translation exists) and the fork's `Atlas_*`/`AtlasIcon_*` entries; add `packaging/optional/chinese-simplified/README.md` explaining it replaces the English strings file and that `[Font] Path` must point at a CJK font with `RangeChineseSimplified=true`
- [X] T095 [US8] Update `.claude/CLAUDE.md` "HUD / UI": pinyin search (`SearchText.h`), the 4096 atlas width only with a CJK range, the FuturaStd fallback for a missing font, and the optional Chinese strings file (merge gate 4)
- [X] T096 [US8] Build both presets with 0 warnings, check quickstart §0.4 (CJK characters only in `include/UI/PinyinInitials.h`), and run quickstart §10 in game (confirmed by the user in game, 2026-12-19)

**Checkpoint**: nothing changes for a player who installs nothing Chinese.

---

## Phase 11: Polish & Cross-Cutting Concerns

**Purpose**: documentation, version and the end-of-branch regression.

- [X] T097 [P] Review `.claude/CLAUDE.md` as a whole after the per-phase updates: "Common tasks → files" gains rows for modifiers, presets, auto-switch, custom icons and the weapon-drawn patch; no section still describes the old modifier position or `propagate` (merge gate 4)
- [X] T098 [P] Update `README.md` and `SKSE/Plugins/README.md`: modifiers and ranges, presets and auto-switch, custom icons and the atlas folder, the "Require weapon drawn" patch, the HUD extras, the optional Chinese file and how to set a CJK font, the two shipped Wheeler keycaps; credit the fork's author and list the fork commits taken (FR-034)
- [X] T099 Bump the version to 1.8.0 in `CMakeLists.txt` (`project(IntegratedMagic VERSION 1.8.0 ...)`) and in any other place that states 1.7.2 (grep `1\.7\.2` outside `specs/`)
- [X] T100 Run quickstart §0 on the whole branch: both presets 0 warnings; `git diff main --stat -- src/Domain src/Adapters/Outbound/AttackDelivery.cpp src/Adapters/Outbound/SyntheticInput.cpp` empty (FR-002); no new `RE::` in `src/Input`/`include/Input`; CJK only in `include/UI/PinyinInitials.h`
- [X] T101 Run quickstart §11 in game: dual-cast smoke test (constitution IV), spec 004/005/008 cases with modifiers configured, and §2 again with every new option off and no presets or atlases (SC-001, SC-002, SC-008) (confirmed by the user in game, 2026-12-19)

---

## Dependencies & Execution Order

### Phase dependencies

- **Setup (Phase 1)** and **Foundational (Phase 2)**: no dependencies; Phase 2 blocks the stories only by recording
  baselines.
- **Stories**: in slice order (research R1); each ends with a build and its quickstart section before the next starts.
- **Polish (Phase 11)**: after every story.

### User story dependencies

| Story | Slice | Depends on |
| --- | --- | --- |
| US1 M4/M5 (P1) | S1 | none |
| US2 Modifiers (P1) | S2 | none (uses `KeyBadge` from US1 for gold M4/M5 keycaps when present) |
| US6 Weapon drawn (P3) | S3 | US2 (same `InputController` gate path) |
| US7 HUD extras (P3) | S4 | none |
| US4 Custom icons (P2) | S5 | none (US7 for the 2×2 grid's type-icon row) |
| US3 Presets (P2) | S6 | US2 (modifier data), US4 (`SetByStableKey` keeps icons), US7 (`IniPath()`, preview drawing) |
| US5 Auto-switch (P3) | S7 | US3 |
| US8 Chinese (P3) | S8 | US4 (icon editor search) |

### Within each story

- Data and config types first, then the layer that fills them, then drawing and menu, then build and quickstart.
- Tasks touching `src/UI/MENU.cpp`, `src/UI/Slotdrawer.cpp` or `src/Config/Config.cpp` run one after another.

### Parallel opportunities

- Setup: T003 alongside T001-T002.
- US1: T005, T011, T012 (T006 after T005).
- US2: T015, T016, T021 first; the menu group (T033-T037) can run alongside the input group (T022-T028) once T017 is
  done, since they touch different files.
- US7 can be developed alongside US2 and US6, but they share `include/UI/HudView.h`, `src/UI/HudFrameLogic.cpp`,
  `src/UI/Slotdrawer.cpp` and `src/UI/MENU.cpp`: T049 must follow T029-T030, T050-T051 must follow T031-T032, and
  T052 must follow T033-T037.
- US4: T055 and T057-T058 in parallel; T089-T090 of US8 can be prepared any time.
- US3: T070 and T071 in parallel.
- Polish: T097 and T098 in parallel.

---

## Parallel Example: User Story 2

```text
Task: "T015 Create include/Config/ModifierBinding.h"
Task: "T016 Add kMaxModifiers to include/Config/Limits.h"
Task: "T021 Update [Modifier] in SKSE/Plugins/IntegratedMagic.ini"
# after T017:
Task: "T022-T028 input layer (include/Input, src/Input, src/Application/InputController.cpp)"
Task: "T033-T037 Controls tab (src/UI/MENU.cpp)"
```

## Parallel Example: User Story 4

```text
Task: "T055 Add icon to include/Shared/SpellSettings.h"
Task: "T057 Image uv0/uv1 in include/UI/TextureManager.h and draw calls"
Task: "T058 Raw-file requests in src/UI/IconDecodeWorker.cpp"
```

---

## Implementation Strategy

### MVP first (User Story 1)

1. Phase 1 and Phase 2.
2. Phase 3 (US1): a self-contained bug fix with its two package files.
3. Stop and validate quickstart §3; it can ship as its own pull request.

### Incremental delivery

Each slice MAY be its own pull request to `main` (research R1): S1 → S2 (with quickstart §2, the upgrade baseline) → S3 →
S4 → S5 → S6 → S7 → S8 → Polish. The version bump to 1.8.0 (T099) lands with the last slice. Commits follow Conventional
Commits (`feat:`, `fix:`, `docs:`); one commit per task group is enough.

---

## Notes

- [P] = different files, no dependency on an unfinished task.
- Never port the fork's cast-flow files, `KnownSpells.h`, `spellNameFontScale`, the 0.95 icon scale, the build wrapper,
  the vendored CommonLibSSE-NG or `docs/TEST_MATRIX.md` (research R11).
- Stop at any checkpoint to validate the story on its own.
