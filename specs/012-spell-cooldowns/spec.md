# Feature Specification: Cooldowns for spells cast from slots

**Feature Branch**: `feat/spell-cooldowns` (off `main` at `1432881`)

**Created**: 2026-12-07

**Status**: Implemented and validated in game (2026-12-07)

**Input**: User description: "Adicionar cooldowns para spells: Uma spell ativada em um slot entra em cooldown e não
pode ser usada até o cooldown zerar. Deve permitir customização dos cooldowns de cada spell ou o cooldown geral por
tipo/categoria de spell. Ex: Spells de concentração podem ter cooldown zerado. Essa feat poderia ser ativada ou
desativada no menu de patchs. A HUD deve mostrar o efeito de timer quando uma spell esta em cooldown da mesma forma que
mostra para poderes e shouts atualmente. Caso um slot tenha duas spells então vale o cooldown da maior spell, ou seja,
um slot não pode ser ativado se uma spells nele estiverem em cooldown." Task note:
`.claude/tasks/feature-01-cooldowns.md`, from a player comparing the mod with Spell Hotbar 2 ("I love being able to add
cooldowns via Spell Hotbar2...").

## Background & Investigation Findings *(context)*

Source: a review of `main` at `1432881`.

1. **Cooldowns today**: only shouts and powers have them, and they come from the game.
   - **Shouts**: the game's voice recovery timer. The plugin reads it and works out which slot holds the shout.
   - **Powers**: once a day in game time. The plugin starts a timer of one game day in real seconds (86400 / timescale)
     when the power's slot ends.
   - **Blocking**: the plugin never blocks a slot for a cooldown; the game refuses the shout or power by itself.
   - **Not saved**: the timers are not kept in the save and are not cleared on load.
2. **The HUD's cooldown look** (HUD and popup alike, `DrawSlotVisual`):
   - the slot's icon is drawn dimmed (25%);
   - a bright copy is revealed from the bottom up as the time runs out;
   - the slot pulses briefly when the cooldown ends.
   This is the look the request asks for spells.
3. **Spells cannot be blocked from a slot for any reason except magicka**. When the slot's spells cost more magicka
   than the player has, the slot press is refused and the HUD draws a cracked overlay on the slot.
4. **Per-spell settings**: each spell, shout or power has a global setting (mode Hold / Press / Automatic, and
   auto-attack).
   - **Where it is saved**: in a JSON file shared by every save.
   - **Where it is edited**: with the `H` / `P` / `A` and `AA` controls under each slot in the Magic Menu's assignment
     popup.
   - **How it starts**: it is created the first time the spell is seen, from the defaults of its type.
5. **Defaults by type**: the SKSE menu's General tab has "Default spell behavior", with one row per type.
   - **The types**: Concentration, Cast, Bound weapon, Power, Shout.
   - **Each row**: a mode and an auto-cast flag.
   - **Where they are saved**: `IntegratedMagic.ini` `[SpellTypeDefaults]`.
6. **Patches tab**: five on/off patches, saved in `[Patches]`, all off by default. A new behavior that changes how
   the game plays must be one of them, off by default (Constitution V).
7. **Two spells in one slot**: a slot can hold a left and a right spell, either different spells or the same spell
   in both hands (dual cast).
8. **Unique spell icons, the pattern for per-spell files**: a player or a mod author gives one spell its own icon by
   dropping a file in `SKSE/Plugins/IntegratedMagics/resources/icons/unique/`. The file name says which spell.
   - **How a spell is named**: its plugin file name (`Skyrim.esm`, any case) and its local form ID, the 8 hex digits
     without the load-order prefix. Either in a folder (`Skyrim.esm/0001C789.svg`) or flat
     (`Skyrim.esm__0001C789.svg`).
   - **Why that naming**: it survives load order changes. An older naming by the full runtime form ID is still read,
     for files made before.
   - **When files are read**: once, when the game starts. The plugin never writes them.
9. **Spell level**: the game gives each spell a skill level (Novice, Apprentice, Adept, Expert, Master) from the
   minimum skill of its main magic effect (0, 25, 50, 75, 100). The plugin does not use it today.

## Clarifications

### Session 2026-12-07

- Q: Which categories have a general cooldown? → A: the cast type and the spell level together: Concentration, Cast
  and Bound weapon, each with Novice, Apprentice, Adept, Expert and Master, so 15 values (FR-004).
- Q: Where is a spell's own cooldown set? → A: in a file, following the pattern of the unique spell icons: the spell
  is named by its plugin and its local form ID. A spell with no entry uses the table cell of its type and level
  (FR-003, FR-019 to FR-022).
- Q: When does a cooldown start? → A: when the spell is released (for a concentration spell, when its stream stops).
  With a cooldown above 0, that hand's part of the slot activation ends there, so holding a Hold hotkey does not cast
  the same spell again (FR-011, FR-023).

## User Scenarios & Testing *(mandatory)*

### User Story 1 - A spell cast from a slot goes on cooldown (Priority: P1)

The player turns on the cooldown patch and casts Fireball from its slot. Fireball goes on cooldown: the slot's icon
dims and refills from the bottom up as the time runs out. Pressing the slot again before it is full does nothing. When
the time is up, the slot pulses and can be used again.

**Why this priority**: this is the feature. Without it, nothing else in the spec has an effect.

**Independent Test**: turn the patch on, give Cast spells a 10 s cooldown, cast a slot holding Fireball, press it
again at once and again after 10 s.

**Acceptance Scenarios**:

1. **Given** the patch is on and Fireball has a 10 s cooldown, **When** the player casts it from its slot, **Then**
   its slot shows the cooldown look and fills over 10 s.
2. **Given** Fireball is on cooldown, **When** the player presses its slot, **Then** the slot does not activate, no
   gear changes and the current state of the player's hands is kept.
3. **Given** the cooldown ended, **When** the player presses the slot, **Then** it activates normally.
4. **Given** a slot activation that ended before the spell was cast (released early, interrupted, not enough
   magicka), **When** it ends, **Then** no cooldown starts.
5. **Given** the patch is off, **When** the player casts any spell from a slot, **Then** nothing goes on cooldown, and
   the plugin behaves exactly as before the change.

---

### User Story 2 - The player sets cooldowns by cast type and level (Priority: P1)

In the SKSE menu, the player fills a table of cooldowns: one row per cast type (Concentration, Cast, Bound weapon) and
one column per level (Novice to Master). For example, Concentration all at 0 s, and Cast from 2 s at Novice to 30 s at
Master. Every spell with no value of its own uses the cell of its type and level.

**Why this priority**: setting a value for every spell is slow. The table makes the feature usable in a minute, and it
covers the request's example ("concentration spells can have no cooldown") and stronger spells waiting longer.

**Independent Test**: set Concentration to 0 s everywhere, Cast Apprentice to 2 s and Cast Expert to 20 s, then cast
Flames (Novice, Concentration), Firebolt (Apprentice, Cast) and Incinerate (Expert, Cast) from slots.

**Acceptance Scenarios**:

1. **Given** every Concentration cell is 0 s, **When** the player casts Flames from a slot, **Then** Flames never goes
   on cooldown.
2. **Given** Cast Expert is 20 s and Cast Apprentice is 2 s, **When** the player casts Incinerate and Firebolt (no
   value of their own), **Then** Incinerate goes on cooldown for 20 s and Firebolt for 2 s.
3. **Given** the player changes a cell, **When** they next cast a spell of that type and level with no value of its
   own, **Then** the new value applies. A cooldown already running keeps its length.
4. **Given** values were set and applied, **When** the game restarts, **Then** they are still set.

---

### User Story 3 - A file gives chosen spells their own cooldown (Priority: P2)

A player or a mod author lists spells in the cooldown file, each with its own cooldown, which wins over the table. The
spells are named the way unique spell icons are: by plugin file and local form ID. A spell not in the file follows the
table.

**Why this priority**: the request asks for it. It is P2 because the table already covers most of the need, and the
file is for players who want exceptions or for mod authors shipping a balance.

**Independent Test**: with Cast Adept at 8 s, put Fireball in the file with 20 s, start the game, cast Fireball and
Ice Spike, then remove Fireball's entry and restart.

**Acceptance Scenarios**:

1. **Given** Cast Adept is 8 s and the file gives Fireball 20 s, **When** Fireball is cast from a slot, **Then** it
   goes on cooldown for 20 s, and Ice Spike (Adept, not in the file) for 8 s.
2. **Given** Fireball's entry was removed, **When** the game restarts, **Then** Fireball uses 8 s again.
3. **Given** the file gives a spell 0 s, **When** it is cast, **Then** it never goes on cooldown, whatever the table
   says.
4. **Given** the load order changes, **When** the game starts, **Then** every entry still names the same spell.
5. **Given** an entry names a plugin that is not loaded, or a malformed line, **When** the game starts, **Then** that
   entry is skipped, a warning names it in the log, and the other entries apply.
6. **Given** the file does not exist, **When** the game starts, **Then** every spell follows the table, with no
   warning.

---

### User Story 4 - A slot with two spells follows the longer cooldown (Priority: P2)

A slot holding two different spells is blocked while either of them is on cooldown, and its timer shows the one that
ends last.

**Why this priority**: the request states it. Slots with two spells are common, and without the rule one hand could
be used while the other is still on cooldown.

**Independent Test**: put Fireball (20 s) in the left hand and Healing (5 s) in the right hand of one slot, cast both,
and watch the slot.

**Acceptance Scenarios**:

1. **Given** a slot with Fireball (20 s) and Healing (5 s), **When** both are cast from it, **Then** the slot is
   blocked for 20 s and its timer fills over 20 s.
2. **Given** Healing is also in another slot on its own, **When** 5 s have passed, **Then** that other slot can be
   used, and the two-spell slot is still blocked.
3. **Given** a slot with the same spell in both hands (dual cast), **When** it is cast, **Then** one cooldown starts
   for that spell, not two.
4. **Given** only one of the slot's two spells was cast, **When** the activation ends, **Then** only that spell goes
   on cooldown, and the slot is still blocked until it ends.

---

### User Story 5 - A spell on cooldown is blocked in every slot that holds it (Priority: P2)

The cooldown belongs to the spell. If the player put the same spell in two slots, both slots show the timer and both
are blocked.

**Why this priority**: otherwise the player would get around a cooldown by assigning the spell to a second slot.

**Independent Test**: put Fireball in slots 1 and 2, cast slot 1, look at slot 2 and press it.

**Acceptance Scenarios**:

1. **Given** Fireball is in slots 1 and 2, **When** it is cast from slot 1, **Then** slot 2 also shows the timer and
   cannot be activated.
2. **Given** Fireball is on cooldown, **When** the player assigns it to a third slot, **Then** that slot shows the
   remaining time at once.

---

### Edge Cases

- **When the cooldown starts**: when the spell is released. A concentration spell is released when its stream stops,
  or when that hand's part of the activation ends while it still streams (the restore stops the stream right after),
  whichever comes first. A bound weapon spell is released when the weapon is summoned. With a cooldown above 0, that
  hand is done for this activation: holding a Hold hotkey does not cast it again, and the activation ends once the
  slot's other hand is done too.
- **Skip Channeling with Press and auto-attack**: the hand ends after the spell fired, once the part of the charge cost
  the skipped charge left unpaid has been drained, so the spell still costs its vanilla price (spec 002).
- **Two-handed spells** (rituals, stored in the slot's left entry): they follow the same rules. The cooldown starts at
  the release on whichever hand the game reports, and the slot is blocked while it runs. The quickstart checks which
  hand the game reports.
- **Two spells released at different moments**: each starts its own cooldown when it is released. The slot stays
  blocked until the last one ends.
- **A spell with no level** (a mod spell whose main effect has an unusual minimum skill): it takes the level its
  minimum skill falls into (below 25 = Novice, 25 to 49 = Apprentice, and so on, 100 and above = Master).
- **A spell in the file twice**: the last entry wins, and a warning names the spell.
- **The file is edited while the game runs**: the change applies at the next game start, as with unique icons.
- **A cast that fails**: no cooldown starts, whatever the reason (interrupted, not enough magicka, the hotkey released
  before the spell left the hand).
- **The patch is turned off while spells are on cooldown**: every spell cooldown ends at once. The shout and power
  timers are unchanged.
- **The patch is turned on**: no spell starts on cooldown.
- **Game load**: spell cooldowns are cleared, as the shout and power timers are not saved either.
- **Menus**: the time does not run while the game is paused (any menu that pauses the game, the Magic Menu
  included), so a menu cannot be used to wait a cooldown out.
- **The spell is removed from the slot or replaced**: the slot shows the cooldown of what it holds now. The removed
  spell keeps its own cooldown.
- **Shouts and powers**: they keep their game cooldowns, their timing and their HUD look. The only change is that,
  with the patch on, the assignment popup shows their cooldown too, as it shows spell cooldowns (FR-014).
- **A slot with a spell and a shout**: not possible today (a shout or power fills the whole slot). No rule is needed.
- **The same spell cast outside the plugin** (equipped by the player in the Magic Menu and cast with the attack
  buttons): not affected. The cooldown only gates slot activations.
- **Cooldown and magicka together**: a slot can be on cooldown and too expensive at once. Both looks show (the
  cracked overlay and the cooldown fill).
- **An active slot activation when another slot on cooldown is pressed**: the press is ignored, and the active
  activation goes on.
- **A table value out of range in `IntegratedMagic.ini` edited by hand**: it is brought into range, and a missing
  value means 0 s.

## Requirements *(mandatory)*

### Functional Requirements

- **FR-001**: A new patch, "Spell cooldowns", MUST be added to the Patches tab, off by default. With it off, slot
  activation, the HUD, the assignment popup and saved data MUST behave exactly as before the change (Constitution V).
- **FR-002**: With the patch on, a spell (Concentration, Cast or Bound weapon type) cast from a slot MUST go on
  cooldown for its cooldown value, when the value is above 0.
- **FR-003**: A spell's cooldown value MUST be its entry in the cooldown file when it has one, otherwise the table
  cell of its cast type and level.
- **FR-004**: The SKSE menu MUST offer a cooldown table with one row per cast type (Concentration, Cast, Bound weapon)
  and one column per level (Novice, Apprentice, Adept, Expert, Master), 15 values. They MUST be saved with the other
  settings by "Apply changes".
- **FR-005**: A spell's level MUST be the game's skill level of the spell, from the minimum skill of its main magic
  effect: below 25 Novice, 25 to 49 Apprentice, 50 to 74 Adept, 75 to 99 Expert, 100 and above Master.
- **FR-006**: Cooldown values MUST be in seconds, from 0 to 600. The table MUST step by 0.5 s; the file MAY use any
  value in range. 0 means no cooldown.
- **FR-007**: A slot MUST NOT activate while any of its spells is on cooldown. The press MUST be ignored with no
  change to the player's gear, hands or current activation. The one exception is the slot already active: its press
  keeps its current meaning (for example the second press that turns a Press activation off), even when one of its
  spells went on cooldown during the activation.
- **FR-008**: The cooldown MUST belong to the spell: every slot holding a spell on cooldown MUST be blocked and MUST
  show the timer.
- **FR-009**: A slot's timer MUST show the cooldown of its spell that ends last, from its full length to zero.
- **FR-010**: The HUD and the assignment popup MUST show a spell cooldown with the same look as the shout and power
  cooldowns: the dimmed icon refilled from the bottom up, and the pulse when it ends.
- **FR-011**: A cooldown MUST start when the spell is released: the cast leaves the hand, a concentration stream stops
  (or its hand's part of the activation ends while it streams), or a bound weapon is summoned. A failed or cancelled
  cast MUST NOT start one.
- **FR-012**: A dual cast of one spell MUST start one cooldown for that spell.
- **FR-013**: The cooldown time MUST run only while the game is not paused, and spell cooldowns MUST be cleared on
  game load and when the patch is turned off.
- **FR-014**: Shout and power cooldowns, their timing and their HUD look MUST not change. With the patch on, the
  assignment popup MUST show them too, with the same look, so every slot shows its cooldown in both places. With the
  patch off, the popup MUST look as before (FR-001, plan research R9).
- **FR-015**: The table values and the patch flag MUST be saved in `IntegratedMagic.ini`. Missing keys MUST mean 0 s
  and patch off. The existing per-spell settings file and the slot assignments MUST load unchanged (Constitution V).
- **FR-016**: Each start, end and refused press MUST be logged in the debug build: a cooldown start with the spell,
  the slot and the length; a cooldown end; a refused press with the slot and the spell holding it back
  (Constitution VI).
- **FR-017**: New labels MUST come from `IntegratedMagic_Strings.txt`, with English defaults.
- **FR-018**: The feature MUST be documented in `.claude/CLAUDE.md` and validated in game through the spec's
  quickstart, the baseline with the patch off included (Constitution VI and the merge gates).
- **FR-019**: Per-spell cooldowns MUST come from one text file in the plugin's folder (`SKSE/Plugins/IntegratedMagics/`),
  written by the player or a mod author. The plugin MUST only read it, never write it.
- **FR-020**: Each entry MUST name its spell the way unique spell icons do: the plugin file name, any case, and the
  spell's local form ID in hex, without the load-order prefix. Light plugins (ESL) MUST work the same way.
- **FR-021**: The file MUST be read when the game starts. A missing file MUST mean no entries, with no warning.
  A malformed entry, an unknown plugin, a form that is not a spell, or a value out of range MUST be skipped (a value out
  of range MAY instead be brought into range), with an always-on warning naming the line, while every other entry
  applies.
- **FR-022**: The plugin MUST ship an example of the file with its format explained and no active entry, so an install
  behaves as if the file were empty.
- **FR-023**: With a cooldown above 0, the hand whose spell was released MUST end its part of the slot activation
  right after the release, whatever the mode, and its gear MUST be restored as on any other end. Automatic and Hold
  with auto-attack already end there by themselves; Hold without auto-attack and Press MUST be ended by the feature.
  With Skip Channeling, the end MUST wait for the spell to fire, so the unpaid charge cost is still drained. With a
  cooldown of 0, or the patch off, the modes MUST behave as before.

### Key Entities

- **Spell cooldown value**: how long a spell is blocked after it is released from a slot, in seconds. It is the
  spell's entry in the cooldown file, or else its table cell.
- **Cooldown table**: 15 values, one per cast type (Concentration, Cast, Bound weapon) and level (Novice to Master),
  saved with the other settings.
- **Cooldown file entry**: a spell, named by plugin file and local form ID, and its cooldown. Read at game start.
- **Running cooldown**: one per spell on cooldown, with its full length and the time left. It is not saved.
- **Slot cooldown view**: what a slot shows, taken from its spells' running cooldowns (the one that ends last).

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: With the patch on and a 10 s cooldown, a slot pressed during the cooldown never activates, in 10 tries
  out of 10, and activates on the first press after it, in 10 tries out of 10.
- **SC-002**: The measured cooldown length is within 0.2 s of the set value, for values of 5 s, 30 s and 120 s.
- **SC-003**: With the patch off, the quickstart's baseline cases (each mode, dual cast, a slot with two spells, a
  shout, a power) behave as before the change.
- **SC-004**: A two-spell slot with cooldowns of 20 s and 5 s stays blocked for 20 s (within 0.2 s), and a slot
  holding only the 5 s spell unblocks after 5 s.
- **SC-005**: A spell's cooldown shows in every slot holding it, in the HUD and in the popup, with the same look as a
  shout cooldown, compared on screenshots.
- **SC-006**: Table values are still set after a game restart, 3 times out of 3, and a file entry still applies after
  the load order changes.
- **SC-007**: A cast that fails never starts a cooldown, in 5 tries per cause (released early, interrupted, not enough
  magicka).
- **SC-008**: A player fills the 15 table values in under 2 minutes.
- **SC-009**: Holding a Hold hotkey on a spell with a cooldown casts it exactly once, in 5 tries out of 5, and the
  player's previous gear is back each time.
- **SC-010**: A cooldown file with 3 bad entries among 10 applies the 7 good ones and logs 3 warnings, each naming its
  line.

## Assumptions

- **Spells only**: shouts and powers keep the game's own cooldowns. A plugin cooldown for them is out of scope.
- **Slots only**: the cooldown gates slot activations. Casting the spell outside the plugin is not blocked.
- **Default values** (chosen by the user after the in-game validation, 2026-12-07): turning the patch on applies this
  table at once; the player can change any cell. Bound weapons last long, so they start at 30 s and grow 10% per
  level (rounded to 0.5).

| Type | Novice | Apprentice | Adept | Expert | Master |
|---|---|---|---|---|---|
| Concentration | 1 | 3 | 6 | 10 | 15 |
| Cast | 3 | 6 | 10 | 15 | 30 |
| Bound | 30 | 33 | 36.5 | 40 | 44 |
- **Where the table goes**: in the Patches tab, under the "Spell cooldowns" patch, so the feature is set up in one
  place. The plan may move it if the tab gets too crowded.
- **No in-game editor for the file**: per-spell values are edited outside the game, as unique icons are. The per-spell
  JSON with the spell's mode is not used for cooldowns.
- **The old runtime form ID naming**: the unique icons still read it for old files. The cooldown file is new, so it
  only takes the plugin and local form ID naming.
- **One file**: a folder of files, one per mod, is out of scope. Mod authors document their lines for players to add.
- **Not saved**: running cooldowns are not saved in the game save, as with shouts and powers.
- **No sound or message**: a refused press gives no message. The slot's timer already shows why.
- **Scope of the HUD look**: the existing cooldown look is reused as is. No new style setting.
