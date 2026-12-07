# Feature Specification: Separate cooldowns per shout

**Feature Branch**: `feat/separate-shout-cooldowns` (off `main` at `e20b17c`)

**Created**: 2026-12-07

**Status**: Draft

**Input**: User description: "Separete shouts cooldowns: Desejo que os slots com shouts tenham cooldowns separados entre
si, ou seja, usar um shout não bloquei de usar outro. Para isso é necessário modificar a engine de shout para implementar
cooldowns separados por shout ou usar um como dependencia um mod que já implemente isso."

## Background & Investigation Findings *(context)*

Source: a review of `main` at `e20b17c`, and a search of existing mods (2026-12-07).

1. **The game has one shout timer**: the player has a single voice recovery timer. Any shout sets it to the recovery
   time of the word count used, times the player's Shout Recovery multiplier. While it runs, the game refuses
   **every** shout, not only the one just used. This is the behavior the request wants changed.
2. **How the plugin follows it today** (`SlotCooldownTracker`):
   - When the timer starts, the plugin looks for the slot holding the shout in the voice slot and shows the cooldown
     on that slot only. It works out the total from the shout's word counts.
   - Other slots holding other shouts show no cooldown, yet the game refuses them.
3. **The plugin's slot gate**: a shout slot in Hold or Automatic mode is refused while the single timer runs, whatever
   shout the slot holds. A Press slot is not refused by the plugin; the game refuses the shout.
4. **Powers**: they do not use the voice timer. Greater powers are once a day in game time; the plugin shows that with
   its own timer of one game day. Lesser powers have no cooldown.
5. **Spell cooldowns (spec 012)**: an opt-in patch gives spells cast from slots their own cooldowns. It explicitly left
   shouts and powers on the game's cooldowns. Its HUD look (dimmed icon refilled from the bottom up, pulse at the end)
   is the same look shouts and powers already use.
6. **Mods that already split the shout timer** (SKSE plugins, found on Nexus Mods):
   - **TISC - True Individual Shout Cooldown** (SE mod 173766): the most recent. Each shout has its own cooldown. Tested
     by its author on game version 1.6.1170 only.
   - **Individual Shout Cooldown Remake** (SE mod 37099): a remake of kassent's original plugin, built on Address
     Library. When the player switches to a shout still on cooldown, the game's shout meter shows full, though the real
     time is tracked.
   - **Individualized Shout Cooldowns** (kassent, Oldrim; source on GitHub): the original.
   - **Shout Cooldowns Parallelized** (SE mod 72262): a different model, a pool of shout charges, not one timer per
     shout. Not what the request asks for.
   - None of them offers an interface another plugin can query for a shout's remaining time, as far as the mod pages
     say. This is one reason the plugin provides the feature itself (Clarifications).

## Clarifications

### Session 2026-12-07

- Q: How are the separate cooldowns provided: by this plugin, by an existing mod as a dependency, or both? → A: by
  this plugin, with no dependency. When another per-shout cooldown mod is detected, the patch does not turn on and a
  warning names the mod in the log and in the menu (FR-004).
- Q: Do separate cooldowns apply to every shout the player uses, or only to shouts used from a slot? → A: to every
  shout the player uses, the game's own shout key included (User Story 4, FR-002).
- The feature is a toggle in the Patches tab. Off, the game keeps its default behavior (one timer for every shout)
  (FR-001, FR-012).

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Using one shout does not block another (Priority: P1)

The player has Unrelenting Force in slot 3 and Fire Breath in slot 4. They shout Unrelenting Force from slot 3, then
press slot 4 at once: Fire Breath is shouted. Pressing slot 3 again does nothing until Unrelenting Force's own cooldown
ends.

**Why this priority**: this is the feature. Today the second slot is refused until the first shout's cooldown ends.

**Independent Test**: assign two shouts to two slots, use the first, then press the second during the first one's
cooldown.

**Acceptance Scenarios**:

1. **Given** separate cooldowns are on and two slots hold two different shouts, **When** the player uses the first and
   presses the second during the first one's cooldown, **Then** the second shout is shouted.
2. **Given** a shout is on cooldown, **When** the player presses its slot, **Then** the slot does not activate, no gear
   changes and the voice slot is left as it was.
3. **Given** a shout's cooldown ended, **When** the player presses its slot, **Then** it is shouted normally.
4. **Given** each slot mode (Hold, Press, Automatic), **When** the player uses a shout while another is on cooldown,
   **Then** the slot behaves in that mode exactly as it does today with no cooldown running.
5. **Given** separate cooldowns are off, **When** the player uses any shout, **Then** the game's single timer applies,
   and the plugin behaves exactly as before the change.

---

### User Story 2 - Each shout's cooldown has its own length (Priority: P1)

Each shout's cooldown lasts what the game would give it alone: the recovery time of the number of words used, times
the player's Shout Recovery multiplier (blessings, amulets, perks). Using a shout with one word gives a shorter cooldown
than with three.

**Why this priority**: separate timers with wrong lengths would be a balance change the player did not ask for.

**Independent Test**: use Unrelenting Force with 1 word and then with 3 words, with and without the Amulet of Talos,
and time each cooldown.

**Acceptance Scenarios**:

1. **Given** a shout used with N words, **When** its cooldown starts, **Then** it lasts the recovery time of N words
   times the current Shout Recovery multiplier.
2. **Given** the player's Shout Recovery multiplier changes while a shout is on cooldown, **When** the cooldown runs,
   **Then** it behaves as the game's single timer does in the same case.

---

### User Story 3 - The HUD shows each shout's own cooldown (Priority: P2)

Every slot holding a shout on cooldown shows the cooldown look with that shout's own time, in the HUD and in the
assignment popup. A slot holding a shout that is ready shows no cooldown.

**Why this priority**: today only the last used shout's slot shows a timer. With separate cooldowns the player needs
to see which shouts are ready.

**Independent Test**: use three different shouts from three slots one after the other and watch the three slots.

**Acceptance Scenarios**:

1. **Given** three shouts used one after the other, **When** the player looks at the HUD, **Then** each of the three
   slots fills over its own shout's cooldown and pulses when it ends.
2. **Given** the same shout is in two slots, **When** it is used from one, **Then** both slots show its cooldown and
   both are blocked.
3. **Given** a shout on cooldown, **When** the player assigns it to another slot, **Then** that slot shows the remaining
   time at once.
4. **Given** separate cooldowns are off, **When** a shout is used, **Then** the HUD shows shout cooldowns as it does
   today.

---

### User Story 4 - Shouts used outside the slots (Priority: P2)

The player also shouts with the game's own shout key, with the shout chosen in the Magic Menu or the favorites menu.

Separate cooldowns apply to every shout the player uses, however it is used: a slot and the game's shout key follow
the same cooldowns.

**Why this priority**: a shout must not be blocked or free depending on how it was used. One rule everywhere is what
the player expects from a change to the shout system.

**Independent Test**: use a shout with the game's shout key, then press a slot holding another shout, and the reverse.

**Acceptance Scenarios**:

1. **Given** a shout used with the game's shout key, **When** the player presses a slot holding a different shout,
   **Then** that shout is shouted.
2. **Given** a shout used with the game's shout key, **When** the player presses a slot holding the same shout during
   its cooldown, **Then** the slot does not activate, and its timer shows the shout's remaining time.
3. **Given** a shout used from a slot, **When** the player equips another shout in the Magic Menu and uses the game's
   shout key, **Then** that shout is shouted.
4. **Given** a shout used from a slot, **When** the player equips the same shout and uses the game's shout key during
   its cooldown, **Then** the game refuses it, as it refuses any shout on cooldown today.

---

### Edge Cases

- **Powers**: greater and lesser powers keep their behavior and timers. Using a power never starts or blocks a shout
  cooldown, and the reverse.
- **The same shout in two slots**: one cooldown, shared by both slots (the cooldown belongs to the shout).
- **A shout interrupted before it is shouted** (staggered, the hotkey released before the first word, the slot
  cancelled): no cooldown starts, as with the game.
- **Several shouts on cooldown at once**: each runs and ends on its own. There is no limit to how many run together.
- **A shout used while another is mid-shout**: the game's own shout animation still has to end first. Separate
  cooldowns only remove the wait for the other shout's recovery.
- **Transform shouts and shouts with a long effect** (for example a shout that changes the player's form or calls an
  ally): their cooldown is their own recovery time, as for any shout. The plugin's existing handling of transform
  shouts is unchanged.
- **Menus and pause**: shout cooldowns run when the game's single timer would run, and stop when it would stop.
- **Game load**: the running shout cooldowns are not saved. After a load, the time the game's single timer holds (if
  the game keeps it in the save; the plan checks) goes to the shout that started it, and every other shout is free
  (FR-011).
- **Separate cooldowns turned off while shouts are on cooldown**: the game's single timer takes over. It MUST NOT leave
  the player with every shout blocked for longer than the longest cooldown that was running.
- **Separate cooldowns turned on while the single timer runs**: the running time is given to the shout that started
  it, or, if the game no longer records it, to the shout in the voice slot; with neither, no shout starts on cooldown.
- **The game's shout meter** (the bar next to the compass): it shows the shout in the voice slot. What it shows with
  separate cooldowns, and the accepted limit, are in the Assumptions ("The game's shout meter").
- **Spell cooldowns (spec 012)**: unchanged. The spell cooldown patch and this feature work independently and can be
  on together.
- **Other actors** (dragons, NPCs who shout): unchanged. Only the player's shouts get separate cooldowns.
- **Another per-shout cooldown mod installed** (TISC, Individual Shout Cooldown Remake, Individualized Shout
  Cooldowns): the patch does not turn on, so the two never act on the shouts together. A warning names the mod in the
  log and next to the toggle in the menu, and the HUD shows shout cooldowns as it does today.

## Requirements *(mandatory)*

### Functional Requirements

- **FR-001**: The feature MUST be a new patch, "Separate shout cooldowns", a toggle in the Patches tab, off by default.
  With it off, the game MUST keep its default shout behavior (one timer for every shout), and shout slots, the HUD, the
  assignment popup and saved data MUST behave exactly as before the change (Constitution V). Turning it on or off MUST
  take effect without restarting the game.
- **FR-002**: With the patch on, using a shout MUST put only that shout on cooldown. Other shouts MUST stay usable,
  from slots and with the game's own shout key alike.
- **FR-003**: A shout's cooldown length MUST equal what the game's single timer would get from the same use: the
  recovery time of the word count used, times the player's Shout Recovery multiplier.
- **FR-004**: The separate cooldowns MUST be provided by this plugin, with no other mod required. When another
  per-shout cooldown mod is detected (at least TISC, Individual Shout Cooldown Remake and Individualized Shout
  Cooldowns), the patch MUST NOT turn on, and an always-on warning MUST name the mod in the log and next to the toggle
  in the menu. The feature MUST NOT be merged until the DLL names of all three are known and listed.
- **FR-005**: A shout slot MUST NOT activate while its own shout is on cooldown, in every mode (Hold, Press, Automatic).
  The press MUST be ignored with no change to the player's gear or voice slot. The one exception is the slot already
  active: its press keeps its current meaning.
- **FR-006**: The slot side of FR-002: other shouts' cooldowns MUST NOT stop a shout slot from activating; only its
  own shout's cooldown does (FR-005).
- **FR-007**: The cooldown MUST belong to the shout, not to a slot: the same shout in several slots has one cooldown,
  and every one of those slots shows its timer (FR-008) and is blocked by it (FR-005).
- **FR-008**: The HUD and the assignment popup MUST show each shout's cooldown with the existing look (the dimmed icon
  refilled from the bottom up, and the pulse when it ends), from the shout's full length to zero. In the popup this
  applies to shout slots only: power and spell slots show cooldowns there only as they do today (with the spell
  cooldown patch, spec 012).
- **FR-009**: A shout that was not shouted (cancelled or interrupted before its first word) MUST NOT start a cooldown.
- **FR-010**: Powers (greater and lesser) MUST keep their current behavior, timers and HUD look.
- **FR-011**: Shout cooldowns MUST run and stop when the game's single timer would. They are not saved: on a game load
  or a new game they are cleared, then the time the game's own timer holds, if any, goes to the shout that started it
  (or, if that is unknown, to the shout in the voice slot). No shout is blocked after a load longer than the vanilla
  timer would block it.
- **FR-012**: Turning the patch off MUST return the player to the game's single timer with no shout blocked longer than
  the longest cooldown that was running. Turning it on MUST NOT block any shout that the single timer was not blocking.
- **FR-013**: Only the player's shouts are affected. Shouts of other actors MUST keep the game's behavior.
- **FR-014**: The patch flag MUST be saved in `IntegratedMagic.ini`. A missing key MUST mean off. Slot assignments and
  per-spell settings MUST load unchanged (Constitution V).
- **FR-015**: Each shout cooldown start (shout, word count, length), end, and refused slot press (slot and shout) MUST
  be logged in the debug build (Constitution VI).
- **FR-016**: New labels MUST come from `IntegratedMagic_Strings.txt`, with English defaults.
- **FR-017**: The feature MUST work on Skyrim SE and AE with one DLL (Technical Constraints).
- **FR-018**: The feature MUST be documented in `.claude/CLAUDE.md` and validated in game through the spec's
  quickstart, the baseline with the patch off included (Constitution VI and the merge gates).

### Key Entities

- **Shout cooldown**: one per player shout on cooldown, with its full length and the time left. Its length comes from
  the word count used and the Shout Recovery multiplier.
- **Slot shout cooldown view**: what a shout slot shows, taken from the cooldown of the shout it holds.
- **Separate shout cooldowns patch**: the on/off flag that turns the feature on, saved with the other patches.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: With the patch on, a slot holding a second shout activates during the first shout's cooldown, in 10 tries
  out of 10, in each mode (Hold, Press, Automatic).
- **SC-002**: With the patch on, a slot whose own shout is on cooldown never activates, in 10 tries out of 10, and
  activates on the first press after the cooldown, in 10 tries out of 10.
- **SC-003**: Each measured shout cooldown is within 0.2 s of the game's recovery time for the word count used times
  the Shout Recovery multiplier, for 1, 2 and 3 words, with and without a multiplier below 1.
- **SC-004**: Three shouts used one after the other show three independent timers in the HUD and the popup, each ending
  at its own time (within 0.2 s), compared on screenshots.
- **SC-005**: With the patch off, the quickstart's baseline cases (each mode, a shout, a power, two shouts in a row)
  behave as before the change.
- **SC-006**: Powers behave as before with the patch on: a greater power's once-a-day timer and a lesser power's lack
  of cooldown are unchanged, in 3 tries each.
- **SC-007**: A shout cancelled before its first word never starts a cooldown, in 5 tries out of 5.

## Assumptions

- **Opt-in**: separate cooldowns change the game's balance, so they are a patch, off by default (Constitution V).
- **Lengths unchanged**: each shout keeps the game's recovery times. Custom per-shout lengths (a table or a file, as in
  spec 012) are out of scope; they could be a later spec.
- **Player only**: NPCs and dragons keep the single timer.
- **Powers out of scope**: they already have separate timers.
- **Shout Recovery multiplier**: applied when the cooldown starts, as the game does for its single timer. If the game
  rescales a running timer when the multiplier changes, the plan matches that.
- **The game's shout meter**: showing the voice slot's own shout time is a goal. If the chosen route cannot do it, the
  meter may show full while that shout is on cooldown (the known limit of Individual Shout Cooldown Remake), and the
  slot's HUD timer is the reference. The plan records which.
- **Persistence**: shout cooldowns are not saved (FR-011). Only the game's single timer can carry time across a load;
  if the game does not save it, every shout is free after a load, as spell cooldowns are (spec 012).
- **Compatibility**: the plan identifies how each known per-shout cooldown mod can be detected (its DLL or plugin
  name). An unknown mod doing the same thing is not detected; the quickstart notes the result with the known ones.
- **No new dependency**: the feature needs only what the plugin already uses (Technical Constraints).
