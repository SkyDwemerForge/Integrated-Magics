# Feature Specification: Use icons made for Wheeler

**Feature Branch**: `feat/wheeler-icon-compat` (from `main` at `070983d`)

**Created**: 2026-12-07

**Status**: Implemented on `feat/wheeler-icon-compat`, version 1.7.0; `release` and `debug` build with 0 warnings. Validated in game by the user on 2026-12-07 (tasks T013, T016, T018).

**Input**: User description: "Compatible with icons made for Wheeler. Quero fazer que o mod possa usar icones feitos
para o wheeler pois esse mod já tem vários icones para ele. O padrão usado pelo wheeler para custom icons é
"SKSE/Plugins/wheeler/resources/icons_custom/FID_Skyrim.esm_0X02F2DF.svg", com esse sendo um exemplo svg para um shout.
Meu mod passa a ter como prioridade usar o icone unico da minha pasta unique/ o padrão que já tem hoje. Em segundo
lugar icones únicos do wheeler, e em terceiros os icones padrão que já vem com o mod."

## Background & Investigation Findings *(context)*

Source: a review of `main` at `070983d` and of the mods installed in the developer's MO2 profile.

1. **Where the plugin shows a form's icon**: the slot circles of the HUD and of the assignment popup. A hand slot shows
   its spell's icon; the voice slot shows its shout's or power's icon.
2. **How an icon is chosen today**, in this order:
   1. **A unique icon** from the plugin's own folder, `SKSE/Plugins/IntegratedMagics/resources/icons/unique/`. Three
      names are accepted:
      - `<plugin>/<8-digit local form ID>.svg`, for example `unique/Skyrim.esm/0002F2DF.svg`;
      - `<plugin>__<8-digit local form ID>.svg`, for example `unique/Skyrim.esm__0002F2DF.svg`;
      - `<8-digit runtime form ID>.svg` (legacy; it depends on the load order).
   2. **A built-in type icon** shipped with the plugin (`resources/icons/`): one per school (destruction fire, frost and
      shock, alteration, conjuration, illusion, restoration), plus `power`, `shout` and `spell_default`.
3. **When icons are read**: once, when the game's graphics start. All of them are read from disk and kept in video
   memory. The HUD's icon color settings (tint, saturation, brightness) apply to every icon, unique icons included.
4. **Wheeler's custom icons**: Wheeler is another SKSE mod with an equipment wheel. Icon packs made for it put one SVG
   per form in `SKSE/Plugins/wheeler/resources/icons_custom/`, named `FID_<plugin>_0X<local form ID in hex>.svg`.
   - **A real pack**: "I4 Shout Icons Overhaul", installed in the developer's profile, ships 29 such files, all shouts,
     from `Skyrim.esm`, `Dawnguard.esm` and `Dragonborn.esm`, for example `FID_Skyrim.esm_0X02F2DF.svg` and
     `FID_Dragonborn.esm_0X0179D8.svg`.
   - **The ID part**: `0X` in capitals, then 6 hex digits in that pack. The plugin name itself can contain `_`, so the
     name splits at the last `_0X`.
   - **Wheeler itself is not needed** to read these files: they are plain files in the game's data folder, and an icon
     pack can be installed on its own.

## Clarifications

None asked before the plan. The choices with a reasonable default are recorded in Assumptions.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - A shout from a Wheeler icon pack shows its pack icon (Priority: P1)

The player has a Wheeler icon pack installed, such as a shout icon overhaul, and no unique icon of their own for those
shouts. They put Unrelenting Force in a slot's voice. The slot shows the pack's Unrelenting Force icon instead of the
plugin's generic shout icon, in the HUD and in the assignment popup.

**Why this priority**: this is the request. Many icons already exist for Wheeler, and players get them in this plugin
with no extra work.

**Independent Test**: install a Wheeler icon pack that has a file for a known shout, start the game, assign that shout
to a slot, and compare the slot's icon with the pack's file.

**Acceptance Scenarios**:

1. **Given** `wheeler/resources/icons_custom/FID_Skyrim.esm_0X013E07.svg` exists and no unique icon exists for that
   shout, **When** the shout is in a slot, **Then** the HUD and the popup show that file's image for the slot.
2. **Given** a Wheeler icon for a spell or a power (not only shouts), **When** that spell is in a hand slot or that
   power is in the voice slot, **Then** the slot shows the Wheeler icon.
3. **Given** a Wheeler icon for a form from an ESL-flagged plugin or from a mod placed anywhere in the load order,
   **When** that form is in a slot, **Then** the Wheeler icon is shown, whatever the load order.
4. **Given** the HUD's icon color settings (tint, saturation, brightness) are changed, **When** a slot shows a Wheeler
   icon, **Then** the icon follows those settings like every other icon.

---

### User Story 2 - The player's own unique icon still wins (Priority: P1)

The player has made a unique icon for Fireball in the plugin's `unique/` folder, and also has a Wheeler pack with a
Fireball icon. The slot keeps showing the player's own unique icon. A spell with no icon in either place still shows
the plugin's built-in icon for its school, as today.

**Why this priority**: the order is part of the request (unique, then Wheeler, then built-in). A player who already
made icons must not lose them because they installed a Wheeler pack.

**Independent Test**: for one form, put an icon in `unique/` and another in Wheeler's folder; check the slot shows the
`unique/` one. Remove it from `unique/` and restart; check the slot shows the Wheeler one. Remove that too and restart;
check the slot shows the built-in type icon.

**Acceptance Scenarios**:

1. **Given** a form has an icon in `unique/` (in any of its accepted names) and one in Wheeler's folder, **When** it is
   in a slot, **Then** the slot shows the `unique/` icon.
2. **Given** a form has an icon only in Wheeler's folder, **When** it is in a slot, **Then** the slot shows the Wheeler
   icon.
3. **Given** a form has no icon in `unique/` nor in Wheeler's folder, **When** it is in a slot, **Then** the slot shows
   the same built-in icon as before this feature.

---

### User Story 3 - A player with no Wheeler icons sees no change (Priority: P2)

A player who never installed Wheeler or a Wheeler icon pack updates the plugin. Their HUD, popup and game start look
and behave exactly as before.

**Why this priority**: most players have no Wheeler icons; the update must not cost them anything.

**Independent Test**: with no `wheeler/resources/icons_custom/` folder, start the game and compare every slot's icon
and the start-up with the previous version.

**Acceptance Scenarios**:

1. **Given** the Wheeler folder does not exist, **When** the game starts, **Then** no error or warning is written and
   every slot shows the same icon as before.
2. **Given** the Wheeler folder exists but is empty, **When** the game starts, **Then** the result is the same as with
   no folder.

---

### Edge Cases

- **A badly named file** in Wheeler's folder (no `FID_` prefix, no `_0X` part, an ID that is not hex): ignored, with a
  debug log line; other files still load.
- **Lowercase or mixed case**: `0x` instead of `0X`, or a plugin name written in another case than the load order
  (`skyrim.esm`), still matches.
- **ID length**: an ID written with fewer or more leading zeros (`0X13E07`, `0X00013E07`) matches the same form.
- **A plugin name containing `_`** (`My_Mod.esp`): the name splits at the last `_0X`, so the plugin name stays whole.
- **A plugin that is not loaded**: its files are ignored; no form can use them.
- **A non-SVG file** (`.png`, `.dds`) in Wheeler's folder: ignored, since the plugin draws SVG icons only.
- **An SVG that cannot be read** (broken file): an error line names the file, and the form falls to the next source
  (built-in type icon).
- **Two Wheeler files for the same form** (different case or leading zeros, or two packs overwriting each other under
  MO2 with different names): one is used, the same one at every start, and a debug line names the one skipped.
- **Sub-folders** inside `icons_custom/`: not read, matching the flat layout Wheeler packs use.
- **Wheeler icons for non-magic forms** (weapons, armor, potions): never shown, since the plugin shows icons only for
  spells, shouts and powers.
- **A large pack** (hundreds or thousands of files): the game start and play stay smooth (see SC-003).

## Requirements *(mandatory)*

### Functional Requirements

- **FR-001**: The plugin MUST read icons from `SKSE/Plugins/wheeler/resources/icons_custom/` in the game's data folder,
  whether or not Wheeler itself is installed.
- **FR-002**: A file there MUST be matched to a form by its name `FID_<plugin>_0X<local form ID in hex>.svg`, with the
  name split at the last `_0X`, the `FID_` prefix, the `0X`/`0x` part, the `.svg` extension and the plugin name
  compared without regard to case, and the ID compared by value (leading zeros do not matter).
- **FR-003**: The match MUST identify the form by plugin and local form ID, resolved the way the game resolves them, so
  it holds for any load order, ESL-flagged plugins included.
- **FR-004**: For every spell, shout or power shown in a slot, the icon MUST be chosen in this order: (1) the plugin's
  own unique icon in `unique/`, in any of its accepted names; (2) the Wheeler icon; (3) the built-in icon for its type,
  as chosen today.
- **FR-005**: The order MUST apply everywhere the plugin shows a slot's form icon: the HUD and the assignment popup,
  hand slots and the voice slot alike.
- **FR-006**: Wheeler icons MUST follow the HUD's icon color settings (tint, saturation, brightness), and their changes,
  exactly like unique and built-in icons.
- **FR-007**: Files whose names do not match FR-002, that are not SVG, or that belong to a plugin not loaded MUST be
  ignored without affecting other icons. An SVG that fails to load MUST be reported in the log with its path.
- **FR-008**: When two Wheeler files name the same form, the plugin MUST pick one deterministically (the same one at
  every start) and log the one skipped at debug level.
- **FR-009**: With no Wheeler folder, or an empty one, every slot's icon, the logs (apart from debug lines), and the
  game start MUST be the same as before this feature.
- **FR-010**: The plugin MUST NOT write, move or delete anything in Wheeler's folder.
- **FR-011**: Reading Wheeler icons MUST NOT add file reads, or icon decoding work that freezes the picture, during play
  when the slots do not change; icons for forms never shown MUST NOT be kept in video memory without bound.
- **FR-012**: The plugin MUST log at debug level how many Wheeler icon files were found and how many were ignored, and,
  for a slot, which source its icon came from when that icon is first used.

### Key Entities

- **Form icon source**: where a form's icon comes from. Three sources, in priority order: the plugin's unique icons,
  Wheeler custom icons, the built-in type icons.
- **Wheeler custom icon**: one SVG file in Wheeler's `icons_custom/` folder, keyed by plugin name and local form ID taken
  from its file name.
- **Form key**: plugin name (case-insensitive) plus local form ID, the stable identity shared by unique icons and
  Wheeler icons.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: With "I4 Shout Icons Overhaul" installed, each of its 29 shouts placed in a slot shows its pack icon, in
  both the HUD and the popup (29 of 29).
- **SC-002**: For a form with an icon in both `unique/` and Wheeler's folder, the `unique/` icon is shown 100% of the
  time; with neither, the built-in icon is the same as in the previous version.
- **SC-003**: With a Wheeler folder of 1,000 icon files, the game's start-up takes less than 1 second longer than with
  none, and assigning or switching slots shows no visible stutter.
- **SC-004**: With no Wheeler folder, a player sees no difference from the previous version: same icons, no new warning
  or error lines in the log.
- **SC-005**: A player installs a Wheeler icon pack and sees its icons in the plugin with no setting to change and no
  file to copy or rename.

## Assumptions

- **Always on, no toggle**: the feature changes only which image a slot shows, not the cast, equip or input flow, so it
  is not a patch flag (constitution principle V covers game-flow changes). A player who does not want Wheeler icons can
  add a unique icon or not install the pack.
- **SVG only**: Wheeler packs ship SVG icons, and the plugin already draws SVG; other formats are out of scope.
- **The folder is read at game start**, like the plugin's own icons. Icons added while the game runs appear at the next
  start.
- **Only spells, shouts and powers**: the plugin shows no other form icons, so Wheeler icons for other forms are
  ignored.
- **Lookup by form only**: Wheeler's other icon sets (its built-in type icons, keyword-based icons) are not used; the
  third source stays the plugin's own built-in icons.
- **The Wheeler naming** is taken from Wheeler packs in use ("I4 Shout Icons Overhaul"): `FID_<plugin>_0X<hex>.svg`
  with the plugin's local form ID. If Wheeler also accepts other names, those are out of scope unless found during
  planning.
- **Mod managers**: under MO2's virtual data folder, Wheeler's folder holds the files of every installed pack, and the
  plugin reads it like any other data folder.
