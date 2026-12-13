# Feature Specification: Use Wheeler's resource icons instead of the plugin's own pack

**Feature Branch**: `feat/wheeler-resource-icons` (from `main` at `392158d`)

**Created**: 2026-12-12

**Status**: Implemented, version 1.9.0. Code tasks done (T001-T007, T009-T012, T014, T016, T017, T019, T021-T023); `release` and `debug` build with 0 warnings (2026-12-13), the debug DLL installed in MO2. In-game validation pending: T008 (§2), T013 (§3), T015 (§4), T018 (§6), T020 (§5), T024 (§7)

**Input**: User description: "o mod vai parar de usar o próprio pacote de spells. Agora vai usar os icones da pasta de
resources do wheeler. Na pasta key/ tem os icones dos botões. Na pasta icons/ tem os icones basicos. O meu mod
atualmente já tem suporte aos icones custom do wheeler. Os icones do wheeler fica na pasta
SKSE/Plugins/wheeler/resources/. A pasta com os icones esta na pasta do MO2. Crie uma nova branch a partir da main
atualizada para essa spec"

## Background & Investigation Findings *(context)*

Source: a review of `main` at `392158d` and of the Wheeler mods installed in the developer's MO2 profile
(`D:\ModdingSkyrim\MO2\mods\`).

1. **What the plugin ships today** (`SKSE/Plugins/IntegratedMagics/resources/`):
   - `icons/`: 11 built-in type icons: `spell_default`, `alteration`, `conjuration`, `illusion`, `restoration`,
     `destruction`, `destruction_fire`, `destruction_frost`, `destruction_shock`, `power`, `shout` (all `.svg`). A slot
     whose form has no unique or Wheeler custom icon shows one of these, chosen by the form's type and school.
   - `buttons/keyboard/` (85 files, `<Key>_Key_Dark.svg`, mouse buttons, `Blank_Black_Normal.svg`), `buttons/xbox/`
     (16 files, `XboxSeriesX_<Button>.svg`), `buttons/ps/` (16 files, `PS5_<Button>.svg`): the hotkey hints drawn on the
     HUD slots and in the assignment popup (the mouse left / right hints for assign and clear).
   - `fonts/FuturaStd-Book.otf`: the HUD font.
   - The plugin also reads the player's own `icons/unique/` folder (none is shipped) and an optional `ui/` folder with
     slot backgrounds (none is shipped).
2. **What the plugin already reads from Wheeler** (spec 016): the custom per-form icons in
   `SKSE/Plugins/wheeler/resources/icons_custom/`. The icon order today is: (1) the player's `unique/` icon, (2) the
   Wheeler custom icon, (3) the plugin's built-in type icon.
3. **Wheeler's `resources/` folder** in the MO2 profile, merged from three mods (MO2 shows the game one folder where a
   later mod's file replaces an earlier one of the same name):
   - **"Wheeler - Quick Action Wheel Of Skyrim"** (the base mod): `icons/` (60 files) and `key/` (117 files), plus
     `fonts/` and `icons_custom/`.
   - **"WHEELER - Refined"**: `icons/` (14 indicator icons only, such as `left_hand_indicator.svg`) and `key/` (the same
     117 files).
   - **"WIO Wheeler Icons Overhaul"**: `icons/` (22 restyled icons, the magic school icons among them) and
     `icons_custom/`.
4. **Wheeler's `icons/`** holds every type icon the plugin uses, with the **same file names**: the eight school icons,
   `power.svg`, `shout.svg` and `spell_default.svg`. It also holds `icon_default.svg` and many non-magic icons
   (weapons, armor, potions) the plugin has no use for.
5. **Wheeler's `key/`** holds, in one flat folder, the same keyboard, Xbox and PlayStation hint icons as the plugin's
   three `buttons/` folders, with the same names (85 keyboard + 16 Xbox + 16 PS5 = 117), with **one exception**: the
   Xbox right trigger is named `XboxSeriesX_RTsvg.svg` in Wheeler (a typo in Wheeler's own file) instead of
   `XboxSeriesX_RT.svg`.
6. **A missing icon today**: a slot or a hint whose image could not be loaded is simply not drawn (no placeholder).

## Clarifications

None asked before the plan. The choices with a reasonable default are recorded in Assumptions; the two with the most
impact (Wheeler becomes required, `unique/` is kept) are flagged in the completion report for the user to confirm.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Slot icons come from Wheeler's icon set (Priority: P1)

The player has Wheeler installed. They put Fireball in a slot's hand and Unrelenting Force in its voice, with no unique
or Wheeler custom icon for either. The slot shows Wheeler's fire destruction icon and Wheeler's shout icon, in the HUD
and in the assignment popup. If the player also has an icon overhaul for Wheeler (such as WIO) that restyles the school
icons, the slot shows the restyled icons, the same ones the player sees in Wheeler's wheel.

**Why this priority**: this is the request. The plugin stops carrying its own copy of the type icons, and its HUD matches
the player's Wheeler look, icon overhauls included, with no extra work.

**Independent Test**: with Wheeler installed, assign one spell of each school, a power and a shout to slots that have no
unique or custom icon, and compare each slot's icon with the matching file in Wheeler's `icons/` (as MO2 shows it).

**Acceptance Scenarios**:

1. **Given** Wheeler's `icons/destruction_fire.svg` exists and Fireball has no unique or Wheeler custom icon, **When**
   Fireball is in a slot, **Then** the HUD and the popup show that file's image.
2. **Given** an icon overhaul for Wheeler replaces `icons/restoration.svg`, **When** a restoration spell with no unique or
   custom icon is in a slot, **Then** the slot shows the overhaul's image.
3. **Given** a power or a shout with no unique or custom icon, **When** it is in the voice slot, **Then** the slot shows
   Wheeler's `power.svg` or `shout.svg`.
4. **Given** the HUD's icon color settings (tint, saturation, brightness) are changed, **When** a slot shows an icon from
   Wheeler's `icons/`, **Then** it follows those settings like every other icon.

---

### User Story 2 - Hotkey hints come from Wheeler's key icons (Priority: P1)

The player's slots use keyboard, mouse or gamepad hotkeys. The key and button hints drawn on the HUD slots, and the
mouse hints in the assignment popup, are Wheeler's `key/` icons. Switching the gamepad icon style between Xbox and
PlayStation still switches the hints.

**Why this priority**: the hints are the other half of the plugin's own pack. Without them a player cannot see which
key casts which slot.

**Independent Test**: bind slots to keyboard keys, mouse buttons and gamepad buttons (every Xbox button including `RT`,
then the PlayStation style), open the HUD and the popup, and check every hint is drawn and matches Wheeler's `key/`
file.

**Acceptance Scenarios**:

1. **Given** a slot bound to `Shift + 1`, **When** the HUD shows the slot, **Then** the hints are Wheeler's
   `Shift_Key_Dark.svg` and `1_Key_Dark.svg`.
2. **Given** a slot bound to `RT + A` with the Xbox style, **When** the HUD shows the slot, **Then** both hints are drawn,
   the trigger from Wheeler's `XboxSeriesX_RTsvg.svg`.
3. **Given** the same slot with the PlayStation style, **When** the HUD shows it, **Then** the hints are `PS5_R2.svg` and
   `PS5_Cross.svg` from Wheeler's `key/`.
4. **Given** the assignment popup is open, **When** it draws its assign and clear hints, **Then** they are Wheeler's
   `Mouse_Left_Key_Dark.svg` and `Mouse_Right_Key_Dark.svg`.

---

### User Story 3 - Per-form icons keep their priority (Priority: P1)

A player with their own `unique/` icon for a spell, or a Wheeler custom icon pack, sees no change for those forms: the
`unique/` icon still wins, then the Wheeler custom icon. Only the last source, used when a form has neither, changes from
the plugin's own type icons to Wheeler's.

**Why this priority**: the order from spec 016 is part of the plugin's behavior; players who made or installed per-form
icons must keep them.

**Independent Test**: for one form, put an icon in `unique/` and another in `icons_custom/`; check the slot shows the
`unique/` one. Remove it and restart: the custom one. Remove that and restart: Wheeler's type icon from `icons/`.

**Acceptance Scenarios**:

1. **Given** a form has a `unique/` icon and a Wheeler custom icon, **When** it is in a slot, **Then** the `unique/` icon
   is shown.
2. **Given** a form has only a Wheeler custom icon, **When** it is in a slot, **Then** the custom icon is shown.
3. **Given** a form has neither, **When** it is in a slot, **Then** the matching type icon from Wheeler's `icons/` is
   shown.

---

### User Story 4 - The plugin no longer ships its own icon pack (Priority: P2)

A player installs the new version. The plugin's download contains no type icons and no button icons any more; it relies
on Wheeler's. A player who updates over an old manual install that still has the old `resources/icons/*.svg` and
`resources/buttons/` files sees Wheeler's icons, not the old ones.

**Why this priority**: removing the duplicate pack is the point of the change, but it only matters once stories 1 to 3
work.

**Independent Test**: build the release package and list its files; then, in a profile with the old files left in
place, check every slot icon and hint matches Wheeler's.

**Acceptance Scenarios**:

1. **Given** the release package, **When** its files are listed, **Then** it contains no `resources/icons/*.svg` type
   icons and no `resources/buttons/` folder.
2. **Given** an old install's `resources/icons/` and `resources/buttons/` files are still on disk, **When** the game
   starts, **Then** they are not read, and every type icon and hint comes from Wheeler.

---

### User Story 5 - Missing Wheeler resources are reported, never a crash (Priority: P2)

A player installs the plugin without Wheeler, or with a Wheeler install missing `icons/` or `key/`. The game starts and
the slots work as before. Slots without a per-form icon and the hints whose file is missing are drawn without an image,
and the log says which Wheeler folder was not found, so the player (or a bug report) shows the cause at once.

**Why this priority**: Wheeler becomes a requirement for the icons; its absence must be easy to diagnose and must not
break casting.

**Independent Test**: disable the Wheeler mods in MO2, start the game, use a slot, and read the log.

**Acceptance Scenarios**:

1. **Given** no `wheeler/resources/icons/` folder, **When** the game starts, **Then** one warning line names the missing
   folder, slots with no per-form icon are drawn without an image, and activating a slot works as before.
2. **Given** no `wheeler/resources/key/` folder, **When** the game starts, **Then** one warning line names the missing
   folder and the slots are drawn without hints.
3. **Given** Wheeler's folders exist but one expected file is missing, **When** that icon is needed, **Then** that one
   image is not drawn and a debug line names the file; every other icon is unaffected.

---

### Edge Cases

- **The Xbox right trigger name**: Wheeler's file is `XboxSeriesX_RTsvg.svg`. The hint MUST still be found; if a later
  Wheeler version (or a key icon replacer) fixes the name to `XboxSeriesX_RT.svg`, that MUST work too.
- **Several mods writing Wheeler's folders** (base Wheeler, Wheeler Refined, WIO): the plugin reads the folder as the game
  sees it, so the winning file in MO2's order is the one shown, exactly as in Wheeler.
- **Files of the plugin's old pack left on disk**: never read (see story 4).
- **Non-magic icons in Wheeler's `icons/`** (weapons, armor, potions) and indicator icons from Wheeler Refined: never
  used.
- **A form with no school** (or a school the plugin has no icon for): falls to `spell_default.svg`, as today.
- **`spell_default.svg` missing but `icon_default.svg` present**: the slot uses `icon_default.svg` as the last fallback.
- **File name case**: Wheeler's files are matched without regard to case (`Shift_Key_Dark.svg` = `shift_key_dark.svg`).
- **An SVG that cannot be read**: an error line names the file; that icon is not drawn and nothing else is affected.
- **Hotkeys with no Wheeler icon** (a key Wheeler has no file for): not drawn, as today for a key with no file.
- **The player's `unique/` folder and the optional `ui/` slot background folder**: unchanged, still read from the
  plugin's own `resources/` folder.
- **The HUD font**: unchanged, still the plugin's own `fonts/FuturaStd-Book.otf`.
- **Icon color settings changed while the game runs**: Wheeler-sourced icons re-grade like every other icon.

## Requirements *(mandatory)*

### Functional Requirements

- **FR-001**: The plugin MUST take every built-in type icon (the eight school icons, `power`, `shout`, `spell_default`)
  from `SKSE/Plugins/wheeler/resources/icons/` in the game's data folder, by the same file names it uses today.
- **FR-002**: The plugin MUST take every keyboard, mouse, Xbox and PlayStation hint icon from
  `SKSE/Plugins/wheeler/resources/key/`, by the same file names it uses today, in the single flat folder.
- **FR-003**: The Xbox right trigger hint MUST be found under Wheeler's name `XboxSeriesX_RTsvg.svg` and under
  `XboxSeriesX_RT.svg`.
- **FR-004**: For every spell, shout or power shown in a slot, the icon MUST be chosen in this order: (1) the player's
  `unique/` icon; (2) the Wheeler custom icon (`icons_custom/`); (3) the type icon from Wheeler's `icons/`, chosen by type
  and school as today; (4) Wheeler's `icon_default.svg` when the type icon file is missing.
- **FR-005**: The order and the sources MUST apply everywhere the plugin shows these icons: the HUD and the assignment
  popup, hand slots, voice slots and hotkey hints.
- **FR-006**: Icons from Wheeler's `icons/` MUST follow the HUD's icon color settings (tint, saturation, brightness) and
  their changes, exactly like unique and custom icons. Hint icons MUST look as they do today (same size and placement).
- **FR-007**: The plugin MUST NOT read type icons from its own `resources/icons/` folder nor hint icons from its own
  `resources/buttons/` folders any more, even if those files exist on disk.
- **FR-008**: The plugin's release package MUST NOT contain its former type icons nor its button icons.
- **FR-009**: When Wheeler's `icons/` or `key/` folder does not exist, the plugin MUST log one warning per missing folder
  at game start, naming the folder, and MUST keep working: icons it cannot load are not drawn, and slot activation,
  casting, cooldowns and the popup behave as with the icons present.
- **FR-010**: A single missing or unreadable Wheeler file MUST affect only that icon; an unreadable SVG MUST be reported
  with its path.
- **FR-011**: The plugin MUST read Wheeler's folders as the game's data folder presents them (with a mod manager, the
  merged result), matching file names without regard to case.
- **FR-012**: The plugin MUST NOT write, move or delete anything in Wheeler's folders.
- **FR-013**: The `unique/` folder, the optional `ui/` folder and the HUD font MUST keep their current locations and
  behavior.
- **FR-014**: Taking icons from Wheeler MUST NOT add file reads or decoding work that freezes the picture during play
  when the slots and hotkeys do not change, nor make the game start noticeably slower than today.
- **FR-015**: The plugin MUST log at debug level, at game start, how many type icons and hint icons were found in
  Wheeler's folders, and, when a needed file is missing, its name.
- **FR-016**: The mod's documentation (description / requirements) MUST list Wheeler as a requirement for icons.

### Key Entities

- **Wheeler resources folder**: `SKSE/Plugins/wheeler/resources/`, owned by Wheeler and its add-ons; the plugin only reads
  it. Three sub-folders matter: `icons/` (type icons), `key/` (hint icons), `icons_custom/` (per-form icons, spec 016).
- **Type icon**: the image for a kind of form (a magic school, power, shout, default), chosen when a form has no per-form
  icon. Now sourced from Wheeler's `icons/`.
- **Hint icon**: the image of a key, mouse button or gamepad button drawn next to a slot or in the popup. Now sourced from
  Wheeler's `key/`.
- **Form icon source**: where a slot's form icon comes from, in priority order: `unique/`, Wheeler custom icons, Wheeler
  type icons, Wheeler's default icon.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: With Wheeler installed, each of the 11 type icons the plugin uses is shown from Wheeler's folder for a form
  with no per-form icon (11 of 11), in the HUD and the popup.
- **SC-002**: Every hotkey hint the plugin could draw before this change (every keyboard key with an icon, the three
  mouse buttons, the 16 Xbox and 16 PlayStation buttons) is drawn from Wheeler's `key/` folder (100%), the Xbox `RT`
  included.
- **SC-003**: With an icon overhaul for Wheeler installed (WIO), the slot icons match the icons Wheeler shows for the same
  schools.
- **SC-004**: The plugin's release package is smaller by the removed icon files (128 SVG files no longer shipped) and
  contains no type or button icon.
- **SC-005**: With Wheeler absent, the game starts, slots cast and restore gear as before, and the log names the missing
  Wheeler folders within the first lines of the plugin's start-up.
- **SC-006**: Game start-up with Wheeler installed takes no more than 1 second longer than with the previous version, and
  assigning or switching slots shows no visible stutter.

## Assumptions

- **Wheeler becomes a required dependency for icons**: since the plugin no longer ships its pack, a player without
  Wheeler gets slots without type icons and without hints (FR-009), but every other feature works. No fallback pack is
  kept, per the request ("o mod vai parar de usar o próprio pacote").
- **`unique/` is kept**: it is the player's own per-form icon folder, not part of the shipped pack, and stays first in
  the order (spec 016).
- **Only `icons/` and `key/` are taken from Wheeler**: the HUD font stays the plugin's own (the request names only icons),
  and the optional `ui/` slot backgrounds stay in the plugin's folder.
- **Same file names as today**: the plugin's pack was copied from Wheeler's, so names match one to one (finding 4 and 5),
  apart from the Xbox `RT` typo (FR-003).
- **Always on, no toggle**: the change only moves where images are read from, not the cast, equip or input flow, so it is
  not a patch flag (constitution principle V). No INI key is renamed or removed.
- **Read at game start**, like today; files changed while the game runs appear at the next start.
- **SVG only**, as today.
- **Paths are fixed** to Wheeler's standard location; a setting to point at another folder is out of scope.
