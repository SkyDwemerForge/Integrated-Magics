# Feature Specification: A left-hand slot cast with weapons sheathed fires where the player aims

**Feature Branch**: `fix/left-spell-aim` (from `main` at `309062f`)

**Created**: 2026-12-08

**Status**: Implemented on `fix/left-spell-aim`; `release` and `debug` build with 0 warnings. The first fix (raise the hands) was
refuted in game; the fix is now F2 (the right spell is cleared for the cast and restored). The left-only slot is confirmed
in game (run 3). Two-spell slots now draw with the left spell and equip the right one after the draw (R7),
confirmed in game (T025). With the hands already drawn, a left-only slot gets the same remedy and a two-spell slot
equips with the full equip animation (R8, FR-013); in-game validation pending (T029, T010, T011).

**Input**: User description: "Fix With the weapon down and the spell on the left of the slot, activating the slot
results in an incorrect firing angle. Acontece quando tem uma magia já equipada na direita. Se a direita estiver
desarmada ou com arma então o ângulo sai normal"

## Background & Investigation Findings *(context)*

Source: the user's report and a review of `main` at `309062f` (version 1.7.0.1). The cause is not confirmed yet; the
plan's research must confirm it in game with the debug log.

1. **The report**: with weapons sheathed, a slot whose spell is only in its left entry fires at a wrong angle: the
   spell does not go where the player is aiming. It happens only when the right hand already holds a spell. With the
   right hand empty, or holding a weapon, the angle is correct.
2. **How a sheathed activation raises the hands today**: when the slot has a right-hand spell, the plugin raises the
   hands itself (draws magic) before it equips and casts. When the slot has only a left-hand spell, it does not: it
   equips the left spell and sends the left cast input while the hands are still down, and the game draws the hands
   as part of that input.
3. **Why the right hand matters (likely)**: with a spell already in the right hand, that draw is a magic draw of both
   hands, and the left cast starts during it. The likely cause is that the spell is released before the draw has
   turned the character to the aiming direction, so it leaves along the wrong direction. With the right hand empty or
   holding a weapon, the game uses another draw, and the cast comes out aimed.
4. **The left-only sheathed case is already special**: a left-only slot activated from sheathed is exempt from the
   "player sheathing" exit, so the existing flow already treats it apart from the other activations.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - The left-hand spell fires where the player aims (Priority: P1)

With weapons sheathed and a spell already in the right hand, the player presses a slot whose spell is only in the
left hand. The hands come up, and the spell fires toward the crosshair, as it would if the player had cast it with the
game's own controls.

**Why this priority**: this is the reported bug. A spell that misses its target makes the slot useless in combat.

**Independent Test**: sheathe, equip any spell in the right hand, aim at a fixed target (a wall mark or an NPC), press
a slot with a projectile spell (Firebolt, for example) in its left entry. The projectile hits where the crosshair
points. Repeat looking up, down and to the side.

**Acceptance Scenarios**:

1. **Given** weapons sheathed, a spell in the right hand, and a slot with a projectile spell only in its left entry,
   **When** the player presses the slot (any mode), **Then** the spell fires toward the crosshair.
2. **Given** the same setup, **When** the player aims up or down (not level) before pressing, **Then** the spell
   follows that vertical angle too.
3. **Given** the same setup, **When** the cast ends, **Then** the previous gear comes back as before this fix: the
   right hand has its spell back, the left hand gets its previous item, and the hands are sheathed again as before.
4. **Given** the same setup with a concentration spell (Flames, for example), **When** the player presses the slot,
   **Then** the stream goes toward the crosshair for its whole duration.

---

### User Story 2 - The cases that already work keep working (Priority: P2)

Every other combination of weapon state and right-hand content behaves exactly as before: the angle is correct and
the flow (timing, restore, sheathe) is unchanged.

**Why this priority**: the fix touches the sheathed activation path, which every slot uses; a regression there is
worse than the reported bug.

**Independent Test**: repeat the test of User Story 1 with the right hand empty, with a one-handed weapon in it, and
with weapons drawn; then with a slot that has a right-hand spell, and with a dual-cast slot.

**Acceptance Scenarios**:

1. **Given** weapons sheathed and the right hand empty or holding a weapon, **When** the player presses a left-only
   slot, **Then** the spell fires toward the crosshair and the gear comes back, as before this fix.
2. **Given** weapons drawn (any right-hand content), **When** the player presses a left-only slot, **Then** the
   behavior is unchanged.
3. **Given** weapons sheathed, **When** the player presses a slot with a right-hand spell, or a spell in each hand,
   or a dual-cast slot, **Then** the behavior is unchanged, and a dual cast still fires as one dual cast.
4. **Given** a shout or power slot, **When** the player presses it with weapons sheathed, **Then** the behavior is
   unchanged.

---

### Edge Cases

- **Two-handed spells** (stored in the slot's left entry): with weapons sheathed and a spell in the right hand, the
  spell must also fire where the player aims.
- **Self, touch and target-location spells** (heal, wards, runes, summons): they must keep working; a rune or summon
  lands where the crosshair points.
- **Bound weapon spells** in the left entry: the weapon is summoned in the left hand as before (spec 017 unchanged).
- **Skip Equip Animation on or off**: the angle is correct in both cases.
- **Skip Channeling on**: a skipped charge still fires toward the crosshair.
- **The same spell in the right hand as in the slot's left entry**: the slot is not a dual cast; the spell fires once,
  from the left hand, aimed.
- **Third person and first person**: the angle is correct in both views.
- **The player moves or turns during the draw**: the spell follows the aim at the moment it is released, as a cast
  made with the game's own controls would.
- **Sheathing during the cast, or another forced exit**: the slot ends and the gear comes back as before.

## Requirements *(mandatory)*

### Functional Requirements

- **FR-001**: With weapons sheathed and a spell in the right hand, a slot whose spell is only in its left entry MUST
  release its spell toward the player's aim (the crosshair), in every activation mode (Hold, Press, Automatic, with
  and without auto-attack).
- **FR-002**: FR-001 MUST hold for any aim angle, including looking up and down, and in first and third person.
- **FR-003**: FR-001 MUST hold for every spell delivery that uses the aim: projectiles, concentration streams, spells
  placed at a target location, and two-handed spells stored in the left entry.
- **FR-004**: After the fix, the slot MUST still restore the previous gear and weapon state when it ends, as before
  (Constitution III): the right hand gets its spell back, the left hand gets its previous item back, and the hands are
  sheathed again if they were sheathed.
- **FR-005**: Every other activation (weapons drawn, except the case of FR-013; sheathed with the right hand empty or
  holding a weapon; slots with a right-hand spell only; shout and power slots) MUST behave exactly as before.
- **FR-006**: The time from the press to the spell's release MUST NOT grow by more than 0.25 s compared with the same
  slot activated with the right hand empty (SC-004).
- **FR-007**: The fix MUST work with the Skip Equip Animation, Skip Equip Animation on Return and Skip Channeling
  patches either on or off.
- **FR-008**: The fix MUST NOT add a new patch flag: it corrects a defect, and the correct angle is the vanilla
  behavior.
- **FR-009**: The fixed path MUST write debug log lines that show how the hands were raised and when the cast was
  sent, so a wrong angle can be traced from the log (Constitution VI).
- **FR-010**: The fix MUST keep the release and debug builds at 0 warnings.
- **FR-011**: When the fix removes the right hand's spell for the cast, it MUST remove it before the hands are raised
  or the slot's spell is equipped, and MUST give it back only after the slot ends; when the hands were down at the
  press, only after the hands are lowered again (the user, 2026-12-08).
- **FR-012**: With weapons sheathed, a slot with a spell in each hand MUST fire its left spell toward the aim too, any
  right-hand content at the press. The hands are drawn with the slot's left spell only; the slot's right spell is
  equipped once the hands are drawn, without its equip animation, and only then are the hands cast, together, so a
  dual cast stays one dual cast (the user, 2026-12-08, after in-game run 3).
- **FR-013**: With weapons drawn, a spell in the right hand, no spell in the left hand, and Skip Equip Animation on, a
  slot with a spell in its left entry (left-only or both entries) MUST fire its left spell toward the aim (the user,
  2026-12-08). A left-only slot removes the right spell first and gives it back when the slot ends. A two-spell slot
  equips both spells with the full equip animation: with the instant one, every equip while drawn replays the instant
  magic draw, which leaves the left arm down (research R8). It is the only case where the fix costs time, so FR-006
  does not apply to it.

### Key Entities

- **Activation context**: the weapon state at the press (sheathed or drawn) and what each hand holds (a spell, a
  weapon, a shield, nothing).
- **Slot content**: the slot's left and right spell entries.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: In 10 of 10 presses of a left-only projectile slot, with weapons sheathed and a spell in the right hand,
  the projectile hits a target under the crosshair, for each mode (Hold, Press, Automatic).
- **SC-002**: SC-001 holds when aiming about 30° up and about 30° down.
- **SC-003**: In 10 of 10 presses, the same slot with the right hand empty and with a weapon in the right hand still
  hits the target (no regression).
- **SC-004**: A left-only slot's press-to-release time with a spell in the right hand differs by at most a quarter of
  a second from the same slot with the right hand empty.
- **SC-005**: After every test cast, the right hand holds its previous spell, the left hand its previous item, and
  the weapon state matches the state before the press.
- **SC-006**: The dual-cast regression cases (Constitution IV) pass: both hands go down together and the spell fires
  as one dual cast.
- **SC-007**: Both builds compile with 0 warnings.
- **SC-008**: In 10 of 10 presses of a two-spell slot (Flames in both entries, and a dual-cast slot) with weapons
  sheathed and Healing in the right hand, both spells go toward the crosshair, and Healing comes back after the
  sheathe.
- **SC-009**: In 10 of 10 presses with weapons drawn and Healing in the right hand, a left-only Flames slot and a
  two-spell Flames slot fire toward the crosshair, and Healing comes back when the slot ends.

## Assumptions

- "Incorrect firing angle" means the spell does not travel toward the crosshair (it goes along the character's facing,
  the camera's level line, or another fixed direction); the plan's research records the exact direction seen in game.
- The reported case was a projectile spell; the other aimed deliveries are assumed to have the same defect and are
  covered by FR-003.
- The fix may change the right hand during the cast (it empties it, research R3 / F2)
  as long as the visible result matches the vanilla cast and FR-004 to FR-006 hold.
- The right-hand spell present at the press is not part of the slot: it is never cast; it is removed for the cast and
  comes back with the restore (decision 2026-12-08, after the in-game evidence).
- Validation is in game on the debug build.
