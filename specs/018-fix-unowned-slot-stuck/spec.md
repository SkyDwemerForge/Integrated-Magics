# Feature Specification: A slot with a shout, power or spell the character does not have no longer gets stuck

**Feature Branch**: `fix/unowned-slot-stuck` (from `main` at `87d4fb5`)

**Created**: 2026-12-08

**Status**: Implemented on `fix/unowned-slot-stuck`; `release` and `debug` build with 0 warnings. In-game
validation pending (T006, T008, T012, T022).

**Input**: User description: "Corrigir problema de Ativar um shout quando não tem o shout disponível fica preso com o
slot ativado. O problema é caso no slot tenha um shout, power ou spell que o personagem não possui então ele fica preso
com o slot ativado."

## Clarifications

### Session 2026-12-08

- Q: A slot with a spell in each hand where the character has only one of them: what happens? → A: the slot does not
  activate, as when the character has neither; the HUD shows it as unavailable.
- Q: A shout can also fail to start for other reasons (a mod or an effect that blocks the voice), and the slot would
  still wait for the 30 s timeout. Add a fallback? → A, with 1.5 s: if the shout or power of an activated slot does not
  start within 1.5 s, the slot ends and the previous gear comes back.

## Background & Investigation Findings *(context)*

Source: a review of `main` at `87d4fb5` (version 1.7.0.1).

1. **How a slot can hold something the character does not have**: slot assignments are kept per save. A slot can still
   hold a shout, power or spell the current character does not have:
   - the assignment came from another save or character;
   - a quest, script or mod took the spell or power away;
   - the shout was learned, but no word of it can be used yet.
2. **No ownership check today**: pressing a slot never checks that the character has what it holds. The slot activates:
   it saves the current gear, equips the shout, power or spell, and starts the cast.
3. **Why a shout or power slot gets stuck**: a shout or power slot ends when the game reports that the shout ended. A
   shout the character does not have never starts, so that report never comes. The slot stays active and keeps holding
   the shout button. The only thing that ends it is the 30 s safety timeout. For those 30 s, the previous gear does not
   come back and no other slot can take over.
4. **Spell slots**: a spell the character does not have is not cast either. A spell slot cast by the plugin (Automatic,
   or Hold or Press with auto-attack) gives up after about 1 s. A slot waiting for the player's own cast (Press or Hold
   without auto-attack) stays active, with the spell in hand, until the player ends it or the 30 s timeout does.
5. **The existing refusals**: a slot whose spell or shout is on cooldown (specs 012 and 013) ignores the press, with no
   gear change. A spell slot the character cannot pay magicka for is shown as unavailable on the HUD and ignores the
   press. This fix follows the same pattern.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - A shout or power slot the character does not have does nothing (Priority: P1)

The player presses a slot that holds a shout or power the current character does not have. Nothing happens: the
voice slot keeps what it had, the gear does not change, and the player can use any other slot at once.

**Why this priority**: this is the reported bug. Today the slot stays active and blocks the other slots for 30 s.

**Independent Test**: assign a shout to a slot, remove it from the character with the console, press the slot in each
mode (Hold, Press, Automatic). Nothing changes, and another slot pressed right after works normally.

**Acceptance Scenarios**:

1. **Given** a slot holding a shout the character does not have, **When** the player presses it (any mode), **Then**
   the slot does not activate, the voice slot keeps its shout or power, and no shout input is sent to the game.
2. **Given** a slot holding a power the character does not have, **When** the player presses it (any mode), **Then**
   the same as scenario 1.
3. **Given** a slot holding a shout the character learned but has no usable word of, **When** the player presses it,
   **Then** the same as scenario 1.
4. **Given** the player pressed such a slot, **When** they press another valid slot right after, **Then** that slot
   activates normally, with no wait.
5. **Given** another slot is active, **When** the player presses a slot whose shout or power the character does not
   have, **Then** the active slot is not affected.
6. **Given** the character has the shout or power (it was learned again), **When** the player presses the slot, **Then**
   it works as before this fix.

---

### User Story 2 - A spell slot the character does not have does nothing (Priority: P2)

The player presses a slot that holds a spell the current character does not have. Nothing happens: the hands keep what
they hold, and the slot is not left waiting with a spell the character cannot normally use.

**Why this priority**: the same bug for spells. It is less severe, because slots cast by the plugin already give up
after about 1 s, but Press and Hold without auto-attack can stay active up to 30 s.

**Independent Test**: assign a spell to a slot, remove it from the character with the console, press the slot in each
mode. Nothing changes.

**Acceptance Scenarios**:

1. **Given** a slot holding one spell the character does not have, **When** the player presses it (any mode), **Then**
   the slot does not activate and the hands keep their gear.
2. **Given** a slot with a spell in each hand and the character has neither, **When** the player presses it, **Then**
   the same as scenario 1.
3. **Given** a slot with a spell in each hand and the character has only one of them, **When** the player presses it,
   **Then** the slot does not activate, as in scenario 1 (Clarifications, Q1).
4. **Given** another slot is active, **When** the player presses a slot whose spell the character does not have,
   **Then** the active slot is not affected.

---

### User Story 3 - The HUD shows which slots the character cannot use (Priority: P3)

A slot whose shout, power or spell the character does not have looks unavailable on the HUD, the way a spell slot the
character cannot pay magicka for does. The player sees the reason before pressing.

**Why this priority**: the fix works without it; it only tells the player why a press does nothing.

**Independent Test**: with the slot from User Story 1 or 2 on the HUD, the slot looks unavailable; once the character
has the shout, power or spell again, it looks normal.

**Acceptance Scenarios**:

1. **Given** a slot holding a shout, power or spell the character does not have, **When** the HUD is shown, **Then**
   the slot looks unavailable.
2. **Given** the character gets the shout, power or spell back, **When** the HUD is shown, **Then** the slot looks
   normal again, with no game reload.

---

### User Story 4 - A shout or power slot whose shout never starts ends by itself (Priority: P3)

A shout or power slot activates, the character has the shout or power, but the game does not start it, for a reason
other than ownership (a mod or an effect that blocks the voice, for example). After 1.5 s without a start, the slot ends
by itself and the previous gear comes back, instead of waiting for the 30 s timeout.

**Why this priority**: a safety net for causes this fix does not check; the ownership check (User Story 1) covers the
reported case.

**Independent Test**: make an owned shout fail to start: with Separate Shout Cooldowns off, use the shout with the
shout key, then press its slot in Press mode while the game's own shout cooldown runs. The slot ends within about
1.5 s and the gear and voice slot come back. Without the cooldown, the same slot works as before.

**Acceptance Scenarios**:

1. **Given** a shout slot activated in any mode, **When** the shout has not started 1.5 s after the activation,
   **Then** the slot ends and the previous gear and voice slot come back.
2. **Given** a power slot activated in any mode, **When** the power has not started 1.5 s after the activation,
   **Then** the same as scenario 1.
3. **Given** a shout or power that starts within 1.5 s, **When** it is still running after 1.5 s (a Hold shout being
   charged, a long shout), **Then** the slot is not ended by this rule.
4. **Given** a menu opens or the game pauses during those 1.5 s, **When** the game resumes, **Then** the time paused
   does not count.

---

### Edge Cases

- **The character loses the shout, power or spell while its slot is active**: the active slot is not cut; it ends the
  way it normally would (or by the 30 s timeout). The next press is refused.
- **Two-handed spell** (stored in one hand of the slot): judged like a single spell.
- **Assignment from the Magic Menu**: only what the character has can be assigned there, so this fix does not change
  assignment.
- **Spells the character has through race, birthsign or perks**: they count as had.
- **A shout learned with some words not usable yet**: the slot works; the game uses the usable words, as it does with
  the shout key.
- **A slot pressed during a menu or a load**: unchanged; slots never activate in menus.
- **Spell or shout cooldowns** (specs 012, 013): a slot refused here starts no cooldown.

## Requirements *(mandatory)*

### Functional Requirements

- **FR-001**: Pressing a shout slot whose shout the character does not have MUST do nothing: no session, no gear or voice
  change, no shout input sent to the game, in every mode.
- **FR-002**: Pressing a shout slot whose power the character does not have MUST do nothing, as in FR-001.
- **FR-003**: A shout the character learned but has no usable word of MUST count as not had.
- **FR-004**: Pressing a spell slot whose spells the character does not have MUST do nothing: no session and no gear
  change, in every mode.
- **FR-005**: A slot with a spell in each hand where the character has only one of them MUST do nothing, as in
  FR-004 (Clarifications, Q1).
- **FR-006**: A refused press MUST NOT end or change a slot that is already active.
- **FR-007**: A refused press MUST NOT start any spell, slot or shout cooldown.
- **FR-008**: What the character has MUST be checked at each press, so a shout, power or spell learned again works at
  the next press with no reload.
- **FR-009**: A slot whose shout, power or spell the character has MUST behave exactly as before this fix, in every
  mode, except for FR-013 (a shout or power that does not start) and FR-015 (the shout input released on a forced
  exit).
- **FR-010**: The HUD MUST show a slot whose shout, power or spell the character does not have as unavailable, with
  the same look as a spell slot the character cannot pay for, and update when that changes.
- **FR-011**: Every refused press MUST write a debug log line naming the slot and the form the character does not have.
- **FR-012**: The fix MUST keep the release and debug builds at 0 warnings.
- **FR-013**: A shout or power slot that activated MUST end, with the previous gear and voice slot restored, when
  its shout or power has not started 1.5 s of unpaused game time after the activation, in every mode (Clarifications,
  Q2). A shout or power that started MUST NOT be ended by this rule.
- **FR-014**: The rule in FR-013 MUST write a debug log line naming the slot, the form and the time waited.
- **FR-015**: Every forced exit of a shout or power slot (the safety timeout, the rule in FR-013, blocking, bashing,
  stagger, knockdown, the attack-button cancel, sheathing, a game load) MUST release the shout input the slot was
  holding, so the game never keeps it held (Constitution III).

### Key Entities

- **Slot content**: what a slot holds: a spell per hand, or a shout or power.
- **Character's known forms**: the spells, powers and shouts (with their usable words) the current character has.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: In 10 of 10 presses of a slot whose shout or power the character does not have (any mode), nothing changes
  on the character, and a valid slot pressed right after activates at once.
- **SC-002**: In 10 of 10 presses of a slot whose spell the character does not have (any mode), the hands keep their
  gear.
- **SC-003**: No slot activates because of a shout, power or spell the character does not have.
- **SC-004**: A slot whose shout, power or spell was learned again works at its first press.
- **SC-005**: Slots whose shout, power or spell the character has behave as before in every mode (regression run of
  each mode for a spell, a shout and a power).
- **SC-006**: Both builds compile with 0 warnings.
- **SC-007**: A shout or power slot whose shout or power never starts ends within 2 s of the press (1.5 s plus one
  restore), in 5 of 5 tries per mode.
- **SC-008**: After any forced exit of a held shout slot, the shout key works normally at the next use (FR-015).

## Assumptions

- "Does not have" means: the character's spell list (including race, birthsign and perk spells) lacks the spell or
  power, or the character's shout list lacks the shout, or no word of the shout is usable yet.
- The refusal is silent in game (no notification); the HUD look (User Story 3) and the debug log are the feedback,
  as for the cooldown refusals.
- Slot assignments are not changed or cleared: a slot keeps its content, so it works again once the character gets it
  back.
- Validation is in game on the debug build, with the console used to remove and add spells, powers and shouts.
