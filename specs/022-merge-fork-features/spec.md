# Feature Specification: Bring the personal fork's features and fixes into the mod

**Feature Branch**: `feat/fork-features-merge` (from `main` at `cc9340a`, version 1.7.2). The fork is the read-only
remote `fork` (`fork/main` at `1fb99fd`).

**Created**: 2026-12-18

**Status**: Draft

**Input**: User description: "Isso se trata de uma versão modificada do meu mod integrated magics. Ele esta na mesma
pasta que esse mod aqui. O cara que fez as modificações me enviou esse código e perguntou se eu iria querer fazer o
merge das features e fixes que ele fez. Agora quero comparar esse mod ao meu outro em D:\repositorios\Integrated-Magics.
Quero fazer o mod de todas as features e fixes dessa versão"

## Background & Investigation Findings *(context)*

Sources: the fork at `D:\repositorios\IntegratedMagic-personal-mod` (`HEAD` `1fb99fd`, 8 commits, its
`docs/FORK_NOTES.md`), compared file by file against this repository at `e9347f8` (1.7.2) and against upstream commit
`8fc41d1` (the 1.5.1 "patch for spell channeling skip" source the fork was built on).

1. **What the fork is**: a third party's personal build of the mod. Its first commit is the author's 1.5.1 source plus
   about two months of personal work, squashed; six later commits add fixes and one feature. The fork author offers it
   as a reference to cherry-pick from, not as a patch series: this repository has moved 20 specs past 1.5.1 (input
   rework, cooldowns, ownership checks, Wheeler icons), so the fork's code cannot be merged as is.
2. **Differences that are NOT fork features**: the fork's copy of the cast flow is older than `8fc41d1`. It lacks the
   Skip Channeling charge/magicka work, the trampoline sizing, several hook-install log lines and the `DEBUG` define
   handling. These are things this repository has and the fork does not; they MUST NOT be carried back.
3. **Fork items already covered here** (nothing to merge, only verify):
   - **Menu fading on each bind click** (fork `8e53b4f`): already fixed by spec 006 (unconditional
     `BeginDisabled`/`EndDisabled` pair).
   - **Longest combo wins** (fork's `ComboIsStrictSubset` pass): already present (spec 004, `QuickBindResolver`).
   - **Spell-name font scale** (fork's `spellNameFontScale`): superseded by spec 011's configurable spell-name size.
   - **Font atlas rebuild after adding fonts**: already present in `FontLoader`.
   - **"Unlearned" detection that misses race/starting spells** (fork's `KnownSpells`): this repository has its own
     ownership check (spec 018, `KnownForms` / `SlotOwnership`), which the merge reuses.
   - **Built-in school icons scaled 0.95**: moot since spec 021 takes type icons from Wheeler.
4. **Fork items NOT present here** (the merge scope), grouped:
   - **Mouse side buttons (M4/M5)**: a bound M4/M5 shows a blank icon because the blank keycap uses index 259, which
     is also Mouse Side 1 (still true here: `kBlankKeyIndex = 259`); M5 (260) has no icon at all; the settings row shows
     the raw code `260` instead of a key name. The fork adds `M4`/`M5` names, two keycap images matching the stock
     keycap geometry, and a text fallback when an image is missing.
   - **Several modifier keys with slot ranges**: here, a "modifier" is one position (1-3) of slot 1's combo, copied
     to every slot (`[Modifier] KeyboardPosition` / `GamepadPosition`). The fork replaces this with up to 4 modifier
     keys per device, each gating a range of slots (`KeyboardModifier1..4` + `Start`/`End`). Holding a modifier
     freezes slots outside its range; a slot inside a range needs its modifier held; several modifiers combine. The
     menu marks a key as a modifier from a slot's binding row, picks its range, asks for confirmation before
     overwriting or clearing a modifier or turning an already-used key into one, and shows gold modifier keycaps on
     the HUD left of the slot's own keys.
   - **"Require weapon drawn" patch**: when on, no slot fires while the player's weapons are sheathed.
   - **Presets**: export the whole setup (slot count, hotkeys, modifiers, HUD layout, the full visual theme, slot
     contents, per-spell settings) to a named file, then preview, import (full or gameplay only), overwrite or delete
     it. Spells from plugins that are not installed are skipped and counted. Previews look like the in-game HUD.
   - **Preset auto-switch**: a preset can be tied to one of 19 stance conditions (8 weapon stances, each also while
     sneaking, plus weapon sheathed, werewolf, vampire lord); when the player enters that stance, the preset's gameplay
     and layout are applied, never its theme or icons. Paused while a menu is open.
   - **Per-spell custom icons and icon editor**: a menu tab lists the character's spells, shouts and powers; the
     player picks an icon per spell from the built-in type icons or from DDS+CSV icon atlases (SpellHotbar2-style
     packs) placed in the plugin folder, with a magnifier and a picker that does not misclick after scrolling. Stored in
     the global spell settings (`icon`, settings format version 3 → 4).
   - **HUD and layout extras**: extra horizontal/vertical slot spacing; a "Follow" assignment-popup layout that uses
     the HUD's layout; a slot holding two different spells drawn as a 2×2 grid (spell icons on top, school icons below);
     a lock mark over a spell, shout or power the character does not have.
   - **Chinese-language support**: search by Chinese, English or pinyin initials (`hs` → 火舌术) in the icon editor's
     lists; every new UI label (including 37 atlas group names and 2207 atlas icon names) read from the strings file
     with an English fallback; a complete Simplified-Chinese strings file; a 4096-px font atlas and a fallback to a
     bundled CJK font; the Simplified-Chinese glyph range forced on.
   - **Tooling**: `tools/gen_sidekey_svg.py` (regenerates the M4/M5 keycaps) and a build wrapper script.

## Clarifications

### Session 2026-12-18

- Q: Where do the M4/M5 keycap images come from, given spec 021 reads every hint icon from Wheeler's `key/` folder,
  which has none for M4/M5? → A: the plugin looks for both in Wheeler's `key/` folder like any other key; the mod's own
  release package ships the two images at `SKSE/Plugins/wheeler/resources/key/` (the author adds that folder to the
  package), so a mod manager merges them into Wheeler's folder. Text fallback when they are absent (FR-005, FR-006).
- Q: A slot with two different spells: replace today's look with the fork's 2×2 grid, or make it an option? → B: a HUD
  option, off by default; with it off the HUD looks as today (FR-028).
- Q: Chinese-specific font and files: take as is, opt-in, or leave out? → B: opt-in. The Chinese strings file ships as an
  optional translation; the CJK glyph range, the larger font atlas and any CJK font apply only when the player configures
  them; nothing changes for other players (FR-032).
- Planning finding (2026-12-18, research R9): an auto-switch during an active slot would fire on the stance the slot
  itself creates, so FR-022 now defers the switch until the slot has ended instead of ending the slot.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Mouse side buttons are shown and named (Priority: P1)

A player who binds a slot to mouse button 4 or 5 sees that key on the HUD, in the assignment popup and in the settings
menu, exactly like any other key.

**Why this priority**: a plain bug in the current version (a bound slot looks unbound), small, and independent of
every other item.

**Independent Test**: bind slot 1 to M4 and slot 2 to M5 + 1; check the HUD, the popup and the Controls tab.

**Acceptance Scenarios**:

1. **Given** slot 1 is bound to M4, **When** the HUD is shown, **Then** slot 1 shows an M4 keycap, not a blank key.
2. **Given** slot 2 is bound to M5 + 1, **When** the HUD is shown, **Then** slot 2 shows the M5 keycap followed by the
   1 keycap, laid out like Shift + 1.
3. **Given** the mod's package installed, **When** the game starts, **Then** the M4/M5 keycaps are read from Wheeler's
   `key/` folder, where the package placed them.
4. **Given** the keycap image for M4 or M5 cannot be found, **When** the HUD is shown, **Then** the key name is drawn
   as text in the keycap's place and the next keycaps do not overlap it.
5. **Given** the Controls tab, **When** a binding row holds M4 or M5, **Then** it reads "M4" / "M5", not a number.

---

### User Story 2 - Several modifier keys, each for a range of slots (Priority: P1)

A player with many slots uses modifier "layers": for example slots 1-4 on plain keys, slots 5-8 on Shift + the same
keys, slots 9-12 on Alt + the same keys. They set each modifier and its range in the menu, and the HUD shows which
modifier each slot needs.

**Why this priority**: the largest gameplay feature of the fork, and the one the other features (presets) carry.

**Independent Test**: set Shift over slots 5-8 and Alt over 9-12 with the same three keys reused; press each
combination in game and check which slot fires.

**Acceptance Scenarios**:

1. **Given** Shift gates slots 5-8 and key 1 is bound to slots 1 and 5, **When** the player presses 1, **Then** slot
   1 fires and slot 5 does not.
2. **Given** the same setup, **When** the player holds Shift and presses 1, **Then** slot 5 fires and slot 1 does not.
3. **Given** two modifiers whose ranges overlap on a slot, **When** the player holds only one of them, **Then** that
   slot does not fire; holding both fires it.
4. **Given** an existing INI with the old single modifier (`KeyboardPosition` / `GamepadPosition` > 0), **When** the
   updated mod loads it, **Then** the same key acts as a modifier for the whole HUD and every slot behaves as before.
5. **Given** a key already used as a modifier, **When** the player binds it as a modifier somewhere else or clears it,
   **Then** the menu asks for confirmation first; confirming removes the old range; cancelling changes nothing.
6. **Given** a key bound as a normal key in other slots, **When** the player marks it as a modifier, **Then** the menu
   asks for confirmation and, if confirmed, unbinds it from the other slots; marking it within its own slot asks
   nothing.
7. **Given** a modifier is cleared from the modifiers panel, **When** the panel closes, **Then** the binding where the
   modifier was set is cleared too, leaving no stray normal key.
8. **Given** slots gated by a modifier, **When** the HUD is shown, **Then** each gated slot shows the modifier's keycap
   in gold before its own keys, and a key that is a modifier is not drawn twice.

---

### User Story 3 - Presets: save, preview, load and delete a whole setup (Priority: P2)

A player keeps several setups (a mage build, a spellsword build) and switches between them, or shares one as a file.

**Why this priority**: high value, but it depends on User Story 2's modifier data and stands on its own otherwise.

**Independent Test**: export the current setup as "Mage", change slots, hotkeys and theme, preview "Mage", import it,
check everything is back; delete it.

**Acceptance Scenarios**:

1. **Given** a configured setup, **When** the player exports it under a name, **Then** a preset file with that name
   holds the slot count, hotkeys, modifiers and their ranges, HUD layout and grid columns, the full visual theme, every
   slot's spells/shout/power and their per-spell settings.
2. **Given** a name that already exists, **When** the player exports, **Then** the menu asks before overwriting.
3. **Given** a preset, **When** the player opens its preview, **Then** it shows the slots laid out like the in-game HUD,
   with each slot's icon, spell name and hotkey, and a lock on spells the current character does not have; the preview
   window can be dragged.
4. **Given** a preset made in a game with a plugin the current game lacks, **When** the player imports it, **Then**
   every other slot loads and a message states how many spells were skipped.
5. **Given** an import, **When** it completes, **Then** the slots take effect at once and are saved for the current save
   without waiting for a game save; per-spell icons the player chose are kept, not replaced by the preset's.
6. **Given** a preset, **When** the player deletes it, **Then** its file is removed and it leaves the list.

---

### User Story 4 - Choose a custom icon for each spell (Priority: P2)

A player who dislikes a spell's automatic icon picks another one from the built-in type icons or from installed icon
atlases, sees it enlarged before choosing, and can revert to automatic.

**Why this priority**: purely visual, independent of input and presets.

**Independent Test**: in the icon editor, give Flames an atlas icon, check the HUD and popup; reset it; check the
automatic icon returns.

**Acceptance Scenarios**:

1. **Given** the icon editor tab, **When** it opens, **Then** it lists the character's spells, shouts and powers with
   their current icon.
2. **Given** a spell, **When** the player picks an atlas icon for it, **Then** the HUD, the popup and the preset preview
   show that icon for that spell in every slot that holds it, and the choice survives a game restart.
3. **Given** a spell with a custom icon, **When** the player resets it, **Then** the icon follows the automatic order
   again (spec 021).
4. **Given** the picker scrolled down, **When** the player clicks an icon, **Then** exactly that icon is chosen; a
   double-click opens an enlarged view.
5. **Given** an atlas file with no matching CSV, an unreadable atlas or an atlas format the plugin cannot decode,
   **When** the game starts, **Then** that atlas is skipped with a logged warning and the others load.
6. **Given** a settings file written by the current version (format 3), **When** the updated mod loads it, **Then**
   every spell keeps its mode and auto-attack setting and has the automatic icon.

---

### User Story 5 - Presets switch automatically with the player's stance (Priority: P3)

A player ties a preset to a stance (for example "Bow" or "Werewolf"); entering that stance loads the preset's slots
and hotkeys without opening a menu.

**Why this priority**: builds on User Story 3; useful but optional.

**Independent Test**: tie preset "Archer" to Bow; equip a bow and draw it; check the slots switch within one second;
open a menu and change stance; check nothing switches until the menu closes.

**Acceptance Scenarios**:

1. **Given** a preset tied to a stance, **When** the player enters that stance, **Then** within one second the preset's
   slot count, hotkeys, modifiers, slot contents, per-spell settings and layout are applied, and its theme and icons
   are not.
2. **Given** the player stays in the same stance, **When** time passes, **Then** the preset is not re-applied.
3. **Given** a menu is open, **When** the stance changes, **Then** no switch happens until the menu closes.
4. **Given** a slot is active, or its gear is being restored, **When** the stance changes (for example because the
   slot equipped two spells), **Then** no switch happens; once the slot has ended and the gear is back, the stance is
   read again and a switch applies only if that stance has a preset (constitution principle III).

---

### User Story 6 - Slots only fire with weapons drawn (Priority: P3)

A player who mis-presses hotkeys in towns turns on "Require weapon drawn" so no slot fires while sheathed.

**Why this priority**: small opt-in patch, independent.

**Independent Test**: turn the patch on, press a slot sheathed (nothing), draw, press (fires); turn it off and check
the baseline.

**Acceptance Scenarios**:

1. **Given** the patch is on and the weapons are sheathed, **When** the player presses a slot's hotkey, **Then** the
   slot does not fire and the key reaches the game as usual.
2. **Given** the patch is on and the weapons are drawn or being drawn, **When** the player presses the hotkey, **Then**
   the slot fires.
3. **Given** the patch is off (the default), **When** the player presses a slot sheathed, **Then** behavior is
   identical to the current version.

---

### User Story 7 - HUD layout extras (Priority: P3)

A player fine-tunes the HUD: separate horizontal and vertical spacing, a popup that follows the HUD's layout, a clearer
look for slots with two different spells, and a lock mark on things the character does not have.

**Why this priority**: cosmetic, independent items.

**Independent Test**: change each option in the HUD tab and check the HUD and the popup.

**Acceptance Scenarios**:

1. **Given** horizontal and vertical spacing set, **When** the HUD is shown in a grid, horizontal or vertical layout,
   **Then** the gaps grow by those amounts on the matching axis; at 0 the HUD looks as today.
2. **Given** the popup layout is "Follow", **When** the popup opens, **Then** it uses the HUD's layout.
3. **Given** a slot holding two different spells and the 2×2 option on, **When** the HUD is shown, **Then** it is
   drawn as a 2×2 grid (FR-028); with the option off (the default) it looks as today.
4. **Given** a slot holding a spell, shout or power the character does not have, **When** the HUD is shown, **Then** a
   lock mark appears over that icon in addition to the spec 018 unavailable look.

---

### User Story 8 - Chinese-language support (Priority: P3)

A Chinese-speaking player uses the mod in Chinese, finds spells by typing pinyin initials, and never sees "?" in place
of characters.

**Why this priority**: valuable for one audience; most of it is text and data.

**Independent Test**: install the Simplified-Chinese strings file, open the menu, search `hs` in the icon editor,
check Flames (火舌术) is found; check spell names on the HUD render.

**Acceptance Scenarios**:

1. **Given** the icon editor's spell list or icon picker, **When** the player types pinyin initials, Chinese or English,
   **Then** matching entries are listed.
2. **Given** the Chinese strings file installed, **When** the menu opens, **Then** every label, including atlas group
   and icon names, is in Chinese; with the English file every new label is in English.
3. **Given** the configured font is missing, **When** the game starts, **Then** the HUD falls back to the plugin's
   bundled default font and logs it.
4. **Given** a player who installs nothing Chinese and changes no font setting, **When** the game starts, **Then** fonts
   load exactly as in the current version (no CJK glyphs, same atlas size, same start-up time).
5. **Given** a player who sets a CJK font and enables the Simplified-Chinese range, **When** the game starts, **Then**
   Chinese spell names render on the HUD with no "?" characters.

---

### Edge Cases

- A preset file that is corrupt, from a newer version, or hand-edited with out-of-range values: the import is refused
  with a message, or the bad values are clamped; the current setup is never left half-applied.
- A preset with more slots than the maximum (64) or more modifiers than 4: extra entries are ignored.
- A preset name with characters invalid in file names: rejected or sanitized before saving.
- Importing a preset during an active slot: the active slot ends and restores gear first (principle III). An
  auto-switch waits until no slot is active (FR-022).
- Two auto-switch presets tied to the same stance: one deterministic choice (first by name) and a logged warning.
- A modifier range that reaches past the current slot count (after lowering the slot count): treated as ending at the
  last slot; the stored range is kept.
- A modifier whose key is also one of the keys of a slot combo: it counts only as the modifier for that slot.
- A gamepad modifier: same rules as keyboard; presets store gamepad modifiers too (the fork stored keyboard only).
- The old INI keys and the new ones both present: the new keys win; the old ones are still read when the new are
  absent.
- An atlas icon chosen for a spell whose atlas is later removed: the spell falls back to its automatic icon and the
  choice is kept, so re-adding the atlas restores it.
- A save without the stance's race (no Dawnguard): the vampire-lord condition never matches; nothing fails.
- M4/M5 used as modifiers: shown as gold keycaps like any modifier.

## Requirements *(mandatory)*

### Functional Requirements

#### Merge rules

- **FR-001**: Every fork item listed in finding 4 MUST be present in the mod, as amended by the Clarifications (opt-in
  Chinese support, optional 2×2 grid, M4/M5 keycaps in Wheeler's `key/`) and except the items the Assumptions leave out
  (the fork's build wrapper), re-implemented on top of the current code and its architecture (constitution principle I),
  not copied over it.
- **FR-002**: The merge MUST NOT bring back any older behavior listed in finding 2, and MUST NOT change the items of
  finding 3 except to verify them.
- **FR-003**: Code comments and log messages MUST be in English (technical constraints); the fork's Chinese comments
  are translated or dropped.

#### Mouse side buttons

- **FR-004**: The blank keycap MUST NOT share a key index with any real key or mouse button.
- **FR-005**: M4 and M5 MUST have readable names ("M4", "M5") wherever a key name is shown, and keycap images on the
  HUD, popup and preset preview. The plugin MUST read the M4/M5 keycap images from Wheeler's `key/` folder, like every
  other hint icon (spec 021 FR-002, FR-011), under the names `M4_Key_Dark.svg` and `M5_Key_Dark.svg`, and MUST NOT read
  them from its own folder.
- **FR-005a**: The mod's release package MUST contain exactly these two keycap images at
  `SKSE/Plugins/wheeler/resources/key/`, and no other key or type icon. This narrows spec 021 FR-008 for two icons
  Wheeler does not provide; the plugin itself still never writes to Wheeler's folders (spec 021 FR-012).
- **FR-006**: When a keycap image is missing, the key name MUST be drawn as text in its place, with the same tint, and
  the row's layout MUST account for it.

#### Modifiers

- **FR-007**: Players MUST be able to set up to 4 keyboard and 4 gamepad modifier keys, each with an inclusive slot
  range or the whole HUD.
- **FR-008**: A slot MUST fire only when its own keys are down and, for every configured modifier, the modifier is
  held if and only if the slot is inside that modifier's range.
- **FR-009**: The old `[Modifier] KeyboardPosition` / `GamepadPosition` settings MUST still be read when the new keys
  are absent, and MUST map to one whole-HUD modifier with the same key, so an existing setup behaves the same
  (principle V). The INI MUST store the new keys from then on.
- **FR-010**: The Controls tab MUST let the player mark a binding as a modifier, choose its range, view and clear all
  modifiers, and MUST ask for confirmation before: overwriting a key that is already a modifier; clearing a modifier;
  marking as a modifier a key bound as a normal key in another slot. Confirmation dialogs MUST be movable.
- **FR-011**: Clearing a modifier MUST also clear the binding it was set on; marking a key inside its own slot MUST NOT
  ask for confirmation.
- **FR-012**: The HUD and popup MUST show each slot's gating modifiers as gold keycaps before its own keys, and MUST NOT
  draw a modifier twice; the Controls tab's slot list MUST highlight the slot where a modifier's range starts.

#### Weapon-drawn patch

- **FR-013**: A "Require weapon drawn" patch flag MUST exist in the Patches tab and INI, default off; when on, no slot
  fires unless the player's weapons are drawn, being drawn, or wanted drawn; a slot that is already active is never
  blocked, so its release and exits work as before (principle III); when off, behavior MUST be unchanged.

#### Presets

- **FR-014**: Players MUST be able to export the current setup to a named preset holding: slot count, every slot's
  keyboard and gamepad hotkeys, keyboard and gamepad modifiers with ranges, HUD layout and grid columns, the full
  visual theme, every slot's left/right spell and shout/power, and those forms' per-spell settings.
- **FR-015**: Forms MUST be stored by plugin name and local form ID, so a preset works across load orders; forms whose
  plugin is missing MUST be skipped and counted in the import message.
- **FR-016**: Players MUST be able to list, preview, import, overwrite (with confirmation) and delete presets. Presets
  MUST be stored as one human-readable file per preset in a dedicated folder next to the plugin's other user data.
- **FR-017**: The preview MUST show the preset as the HUD would (layout, icons, names, hotkeys, lock on unowned forms)
  without changing the current setup.
- **FR-018**: Import MUST apply immediately and save the slots for the current save at once; it MUST NOT replace a
  spell's player-chosen icon.
- **FR-019**: Preset files MUST carry a format version; unknown future versions are refused with a message.

#### Auto-switch

- **FR-020**: A preset MAY be tied to one of 19 stance conditions: unarmed, dual wield, sword and shield, spell and
  sword, two spells, bow/crossbow, two-handed, staff (each also while sneaking), weapon sheathed, werewolf, vampire
  lord.
- **FR-021**: The stance MUST be checked at most twice a second, never while a menu is open, and a matching preset MUST
  be applied once per stance change, gameplay and layout only (not theme, not icons). The check MUST NOT read preset
  files every frame (frame budget constraint).
- **FR-022**: An auto-switch MUST NOT happen while a slot is active or its gear is being restored: the slot itself
  changes the stance (it equips spells), so switching then would end every spell slot at once. Stance changes during
  that time are ignored; the stance is read again once no slot is active and no restore is pending. A manual import
  during an active slot ends that slot through the normal exit path with gear restored, then applies.

#### Custom icons

- **FR-023**: Each spell, shout and power MUST be able to have a player-chosen icon: automatic (default), a built-in
  type icon, or an icon from a DDS+CSV atlas in the plugin's atlas folder (both CSV layouts the fork reads; DXT1/3/5,
  BC4/5/6H/7 and 32-bit uncompressed DDS). A player-chosen icon MUST take precedence over the automatic order of spec
  021; a missing chosen icon MUST fall back to that order. UI-overlay atlases (cooldown ring, proc overlay) MUST NOT be
  offered.
- **FR-024**: The global spell settings MUST store the icon choice under a new format version; files of the current
  version MUST load with every spell on "automatic" (principle V).
- **FR-025**: Atlases MUST be loaded without stalling frames (at start-up or on demand outside the per-frame path).

#### HUD extras

- **FR-026**: The HUD MUST offer extra horizontal and extra vertical slot spacing, default 0 (today's look).
- **FR-027**: The popup layout MUST offer "Follow", which uses the HUD's current layout.
- **FR-028**: The HUD tab MUST offer an option, off by default, to draw a slot holding two different spells as a 2×2
  grid (the two spell icons on the top row, their type icons on the bottom row, filling the slot without overlap).
  With the option off, such slots MUST look exactly as today. The option MUST apply to the HUD, the popup and the preset
  preview, and MUST be saved with the visual theme (so presets carry it).
- **FR-029**: A form the character does not have MUST show a lock mark, using the same ownership check as spec 018, in
  the HUD, the popup and the preset preview.

#### Language

- **FR-030**: The icon editor's spell list and icon picker MUST match search text against the display name, the
  English name and the pinyin initials of Chinese names.
- **FR-031**: Every label the merge adds MUST be read from the strings file with an English fallback; the English
  strings file MUST gain the new keys. Atlas group and icon names are data, not fixed labels: they are looked up as
  `Atlas_<stem>` / `AtlasIcon_<name>` with the raw name as fallback, so the English file does not list them.
- **FR-032**: Chinese-language support MUST be opt-in:
  - the fork's Simplified-Chinese strings file, updated with every key the merge adds, MUST ship as an optional
    translation that the player chooses to install; the English strings file stays the default;
  - the Simplified-Chinese glyph range MUST stay a font setting, off by default, and MUST NOT be forced on;
  - the default font MUST stay the plugin's current one; no CJK font is bundled, and a CJK font is used only when the
    player sets it in the font settings;
  - the larger font atlas the full CJK range needs MUST be used only when a CJK glyph range is enabled;
  - with none of this configured, font loading, memory use and start-up time MUST be the same as today.
- **FR-032a**: When the configured font file is missing, the HUD MUST fall back to the plugin's bundled default font and
  log the fallback, instead of the generic built-in font.

#### Cross-cutting

- **FR-033**: Every new behavior MUST log its decisions at debug level with a component prefix (`[Input]` for gating,
  `[Preset]`, `[Icons]`, `[HUD]`) (principle VI).
- **FR-034**: The mod's documentation MUST describe modifiers, presets, auto-switch, custom icons and the new patch, and
  credit the fork's author.

### Key Entities

- **Modifier binding**: a key code (keyboard or gamepad), a slot range start and end (or whole HUD). Up to 4 per device.
- **Preset**: a named snapshot (FR-014) plus an optional auto-switch stance and a format version; one file each.
- **Stance condition**: one of 19 values derived from the player's race, sneaking, weapon state and equipped items.
- **Spell icon choice**: per form, global across saves: automatic, a built-in type icon, or an atlas icon (atlas name +
  icon name).
- **Icon atlas**: a DDS image plus a CSV mapping icon names to rectangles, found in the plugin's atlas folder.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: 100% of the fork items in scope per FR-001 are present and pass their acceptance scenarios in game on a
  DEBUG build; 0 items of finding 2 are reintroduced.
- **SC-002**: An existing player's INI, per-save slots and spell settings from 1.7.2 load after the update with 0 lost
  assignments and the same slot behavior with every new option at its default.
- **SC-003**: With 12 slots over 3 modifier layers, 12 of 12 key combinations fire exactly the expected slot and no
  other.
- **SC-004**: A preset round trip (export, change everything, import) restores 100% of exported settings; a preset with
  missing plugins reports the exact skipped count.
- **SC-005**: An auto-switch applies within 1 second of the stance change and never while a menu is open.
- **SC-006**: Bound M4/M5 keys are visible in 3 of 3 places (HUD, popup, menu).
- **SC-007**: With presets, modifiers and custom icons in use, the HUD's average draw time (debug timing log over 600
  frames) is at most 0.5 ms above the same scene with every new feature off, no single frame exceeds 2 ms more, and
  game start-up is at most 1 second longer with 37 atlases installed.
- **SC-008**: Both `debug` and `release` builds have 0 new warnings; the dual-cast regression cases (principle IV) pass.

## Assumptions

- **Re-implementation, not a git merge**: the fork shares no usable history with `main` past 1.5.1, so each item is
  rebuilt on current code using the fork as the reference. The fork's commits are credited in the documentation.
- **One spec, delivered in slices**: the user stories are independent and MAY ship as separate pull requests in the
  priority order; the plan decides the split.
- **Fork author consent**: the fork author offered the code for merging under the same MIT license.
- **Gamepad modifiers in presets**: presets store them too, although the fork stored keyboard modifiers only.
- **Cooldown settings are not part of presets**: per-spell cooldowns (specs 012-015) stay global; presets do not carry
  them.
- **Atlas folder**: atlases are read from the plugin's own `resources/icons/atlas/` folder and are not shipped; the
  player installs them.
- **Icon priority**: an explicit choice in the icon editor beats every automatic source, including `unique/` and
  Wheeler custom icons, because the player chose it on purpose.
- **Auto-switch is opt-in per preset**: no preset switches anything unless the player ties it to a stance, so no patch
  flag is needed for it.
- **Modifier gating is not a patch flag**: with no modifiers set it is inert, and the migration (FR-009) keeps current
  setups unchanged.
- **The fork's tools**: `gen_sidekey_svg.py` is kept under `tools/` to regenerate the two shipped keycaps; the fork's
  build wrapper is not taken. Neither is part of the release package.
- **M4/M5 keycap names**: the fork's file names (`M4_Key_Dark.svg`, `M5_Key_Dark.svg`) follow Wheeler's `<Key>_Key_Dark`
  pattern and do not clash with any Wheeler file, so the package's copies never overwrite a Wheeler icon.
- **Optional Chinese translation**: delivered as an optional file of the release (for example a separate download or an
  installer option), installed in place of the English strings file; how it is packaged is decided in the plan.
- **Version**: the merge is a MINOR release; the persisted-format changes (spell settings, INI modifier keys) are
  additive with migrations, so no MAJOR bump.
