# Feature Specification: Bound weapon stays summoned when its cooldown starts

**Feature Branch**: `fix/bound-weapon-cooldown-exit` (from `main` at `edb6acd`)

**Created**: 2026-12-08

**Status**: Implemented on `fix/bound-weapon-cooldown-exit`; validated in game by the user on 2026-12-08 (T011, T013, T015).

**Input**: User description: "tem um bug de bound weapons não funcionarem. Ele ativa a spell, mas logo em seguida
realiza o exit e volta pro loadout anterior. Eu acho que isso tem relação com o cooldown. No caso das bound weapons o
cooldown deve iniciar assim que a spell é usada, ou seja, o cooldown já começa a reduzir enquanto a arma invocada esta
equipada. Não se deve executar o exit imediato cancelando a bound weapon"

## Clarifications

### Session 2026-12-08

- Q: Every active slot is ended by a 30 s safety timeout, in every mode, so even after the fix a summoned weapon would
  go away 30 s after the slot started (Bound Sword lasts 120 s). What should happen? → A: a slot whose summoned bound
  weapon is in hand is exempt from that timeout. It ends by its mode (second press, hotkey release), by a forced exit
  (sheathing included), or when the game dismisses the weapon at the end of its duration; the plugin then ends the
  slot and brings the previous gear back.

## Background & Investigation Findings *(context)*

Source: a review of `main` at `edb6acd` (version 1.7.0).

1. **How a bound weapon slot is meant to work**: the slot equips the bound weapon spell and casts it. The game then
   summons the weapon into that hand, and the player fights with it while the slot stays active. The slot ends the way
   its mode says: a second press (Press, the default for bound weapons), or releasing the hotkey (Hold). When the slot
   ends, the previous gear comes back, and that dismisses the bound weapon.
2. **The spell cooldown rule** (spec 012, the optional "Spell cooldowns" patch): a spell cast from a slot goes on
   cooldown when it is released. A bound weapon spell is released when the weapon is summoned. Then the "hand rule"
   applies: in Press mode, and in Hold mode without auto-attack, a released spell with a cooldown above 0 **ends that
   hand at once**, so the player can't cast it again from the active slot. Once no hand is left, the slot ends and the
   previous gear comes back.
3. **The bug**: for a bound weapon, that rule ends the slot right after the summon. The previous gear comes back and
   replaces the bound weapon, which disappears at once. This matches the report: "it activates the spell, but right
   after it exits and goes back to the previous loadout".
   - **Where the rule ends the hand**: at the release, for Press without auto-attack and Hold without auto-attack;
     after the spell fired, for Press with auto-attack (the path that waits for the Skip Channeling magicka drain,
     spec 012 R4).
   - **Why only with the patch on**: with spell cooldowns off, no rule ends the hand after the summon.
   - The bound weapon cooldown table starts at 30 s (Novice) and goes up to 44 s (Master), so with the patch on every
     bound weapon spell has a cooldown above 0 unless the player sets it to 0.
4. **Why the rule exists for other spells**: for a Cast or Concentration spell in Press or Hold mode, the hand would
   otherwise stay on the spell and the player could keep casting it with the attack button while it is on cooldown.
   A bound weapon spell has no such risk: once the weapon is summoned, the hand holds the weapon, not the spell.
5. **A second limit, with or without the patch**: every active slot, in every mode, is ended after 30 s by a safety
   timeout meant for hung casts. A slot that keeps its bound weapon therefore loses it 30 s after the slot started,
   while vanilla bound weapons last 120 s. The player chose to exempt slots holding their summoned weapon from that
   timeout (Clarifications).
6. **When the game dismisses the weapon** (its duration ends): today nothing ends the slot then; only the timeout
   would. With the timeout exemption, the plugin needs its own exit for that moment, or the hand would stay empty
   until the player ends the slot.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - The summoned weapon stays until the player ends the slot (Priority: P1)

A player has spell cooldowns on and a bound weapon spell, for example Bound Sword, on a slot in Press mode. They press
the slot hotkey. The sword is summoned and stays in their hand, and they fight with it as long as the spell lasts. The
spell's cooldown starts when the sword is summoned and counts down while they use it. When they press the hotkey
again, or when the sword's duration ends, the slot ends and their previous gear comes back.

**Why this priority**: today the bound weapon is unusable from a slot while spell cooldowns are on, and limited to
30 s without them. This is the bug.

**Independent Test**: with spell cooldowns on, put Bound Sword on a slot in Press mode, press the hotkey, and check
that the sword stays in hand for more than 30 s until the hotkey is pressed again, while the slot's cooldown ring
counts down; then let a summon run to the end of its duration and check the gear comes back.

**Acceptance Scenarios**:

1. **Given** spell cooldowns on and a bound weapon spell in Press mode (no auto-attack) on a slot, **When** the slot
   hotkey is pressed and the weapon is summoned, **Then** the weapon stays in the hand and the slot stays active; the
   previous gear does not come back.
2. **Given** scenario 1 right after the summon, **When** the player looks at the HUD, **Then** the slot shows the
   spell's cooldown, already counting down from the summon.
3. **Given** scenario 1 with the weapon in hand, **When** the player presses the slot hotkey again, **Then** the slot
   ends and the previous gear comes back. The cooldown is not restarted or reset by the exit.
4. **Given** the slot ended while its cooldown is still running, **When** the player presses the slot hotkey again,
   **Then** the press is refused (spec 012 gate), as for any spell on cooldown.
5. **Given** the same setup in Press mode **with auto-attack**, with Skip Channeling on or off, **When** the weapon is
   summoned, **Then** the outcome is the same as scenarios 1 to 3.
6. **Given** scenario 1, **When** the player keeps the weapon for 60 s, **Then** the slot is still active and the
   weapon still in hand (no 30 s cut).
7. **Given** scenario 1, **When** the weapon's duration ends and the game dismisses it, **Then** the slot ends and the
   previous gear comes back within 1 s.
8. **Given** scenario 1 with the weapon in hand, **When** the player attacks with it, **Then** the attacks reach the
   game as with any weapon; the plugin does not hold them back.

---

### User Story 2 - Hold mode keeps the weapon while the hotkey is held (Priority: P2)

A player has a bound weapon spell on a slot in Hold mode without auto-attack, with spell cooldowns on. While they hold
the hotkey, the weapon is summoned and stays. Releasing the hotkey, or the weapon's duration ending, ends the slot and
brings the previous gear back.

**Why this priority**: same bug, in the less common mode for bound weapons.

**Independent Test**: with spell cooldowns on, put Bound Sword on a slot in Hold mode, hold the hotkey, cast with the
attack button, and check that the sword stays until the hotkey is released.

**Acceptance Scenarios**:

1. **Given** spell cooldowns on and a bound weapon spell in Hold mode without auto-attack, **When** the player holds
   the hotkey and the weapon is summoned, **Then** the weapon stays in the hand while the hotkey is held, and the
   cooldown counts down from the summon.
2. **Given** scenario 1, **When** the hotkey is released, **Then** the slot ends and the previous gear comes back.

---

### User Story 3 - Nothing else changes (Priority: P3)

Spells that are not bound weapons keep the spec 012 behavior, and bound weapons behave as before in the modes that
already end after the cast.

**Why this priority**: it guards against regressions in a rule that otherwise works.

**Independent Test**: repeat the spec 012 quickstart checks for a Cast and a Concentration spell in Press and Hold
mode, a bound weapon with spell cooldowns off, and a bound weapon in Automatic mode.

**Acceptance Scenarios**:

1. **Given** spell cooldowns on and a Cast spell (for example Firebolt) in Press mode, **When** it is released,
   **Then** the hand ends and the slot ends as today (spec 012 hand rule).
2. **Given** spell cooldowns off and a bound weapon spell in Press or Hold mode, **When** the slot is used, **Then**
   the behavior is the same as in version 1.7.0, except that the slot is no longer cut at 30 s and ends when the
   weapon is dismissed (FR-011, FR-012).
3. **Given** a bound weapon spell in Automatic mode, or in Hold mode with auto-attack, **When** the slot is used,
   **Then** the behavior is the same as in version 1.7.0, with spell cooldowns on or off.
4. **Given** a Cast spell slot whose cast hangs (no bound weapon in hand), **When** 30 s pass, **Then** the safety
   timeout still ends the slot as today.

---

### Edge Cases

- **Two spells in one slot**: a bound weapon in one hand and a Cast spell in the other, in Press mode. The Cast hand
  ends at its release under the hand rule; the bound weapon hand stays. The slot stays active until the player ends
  it or the weapon is dismissed, and the gear of both hands comes back then. The slot cooldown (spec 015) still starts
  at the first release.
- **Dual cast of a bound weapon** (the same bound weapon spell in both hands): neither hand is ended by the cooldown;
  what the game summons is the same as with the patch off, and it stays until the player ends the slot or the game
  dismisses it.
- **Two-handed bound weapons** (Bound Bow): the weapon takes both hands; it stays like a one-handed one, and the
  restore brings back the gear of both hands.
- **The weapon's own duration ends while the slot is active**: the game dismisses the weapon; the plugin ends the slot
  and brings the previous gear back (FR-012). If that dismissal is missed, the safety timeout ends the slot within
  30 s of the weapon being gone (FR-011).
- **Sheathing the summoned weapon**: the slot ends with the restore, as it does today for any slot (an existing
  forced exit).
- **Pressing the active slot again while its cooldown runs**: that press ends the slot (the "active slot pressed
  again" branch comes before the cooldown gate, spec 012), so the player can always leave the slot.
- **A bound weapon already summoned outside the plugin** when the slot starts: equipping the spell may make the game
  drop that weapon; that is not the slot's weapon being dismissed, and the slot must not end because of it.
- **A bound weapon spell with a cooldown of 0** (table cell or `SpellCooldowns.txt`): no cooldown starts and no hand
  rule applies, as today.
- **Game load or a forced exit while the weapon is summoned**: the cooldown is cleared or kept as spec 012 already
  says; this spec adds nothing.

## Requirements *(mandatory)*

### Functional Requirements

- **FR-001**: With spell cooldowns on, a bound weapon spell cast from a slot MUST start its cooldown when the weapon
  is summoned, as today (spec 012).
- **FR-002**: The cooldown of a bound weapon spell MUST count down while the summoned weapon is in the hand.
- **FR-003**: When a bound weapon spell is released with a cooldown above 0, the plugin MUST NOT end that hand or the
  slot because of the cooldown, in every mode where the spec 012 hand rule ends a hand today: Press without
  auto-attack, Press with auto-attack (with Skip Channeling on or off), and Hold without auto-attack.
- **FR-004**: A slot holding a summoned bound weapon MUST end only by: a second press (Press), releasing the hotkey
  (Hold), the game dismissing the weapon (FR-012), or the existing forced exits (game load, a foreign equip, sheathing,
  the hand-button cancel, and the others the plugin already has).
- **FR-005**: When such a slot ends, the previous gear MUST come back as it does for any slot.
- **FR-006**: The hand rule MUST keep working unchanged for spells that are not bound weapons (Cast, Concentration,
  two-handed spells), in both hands, including dual cast.
- **FR-007**: In a slot with a bound weapon in one hand and another spell in the other, the hand rule MUST still end
  the other spell's hand at its release, and the slot MUST stay active while the bound weapon hand is active.
- **FR-008**: Apart from FR-011 and FR-012, bound weapon slots with spell cooldowns off, and in Automatic mode or Hold
  with auto-attack, MUST behave exactly as in version 1.7.0.
- **FR-009**: The slot cooldown of a two-spell slot (spec 015) MUST still start at the first release, whether or not
  one of the spells is a bound weapon.
- **FR-010**: The debug log MUST say when the hand rule is not applied because the spell is a bound weapon (naming the
  hand, the mode and the spell), when the safety timeout is skipped because a summoned weapon is in hand, and when a
  dismissed weapon ends a hand, so a playtest log shows why the slot stayed active or ended.
- **FR-011**: While a hand of the active slot holds the weapon summoned by that hand's bound weapon spell, the 30 s
  safety timeout MUST NOT end the slot. It MUST still end the slot once no such weapon is in hand, as for any other
  slot.
- **FR-012**: When the game dismisses (unequips) a weapon summoned by a bound weapon spell of the active slot, and the
  hand that cast it no longer holds that weapon or that spell, the plugin MUST end that hand (both hands in dual cast)
  and, once no hand is left, end the slot with the restore. It MUST NOT react to a weapon dropped while the slot is
  being set up, nor after the slot has ended.

### Key Entities

- **Bound weapon spell**: a spell whose effect summons a weapon into the hand. The plugin already classifies spells by
  type (Concentration, Cast, Bound weapon, Power, Shout); this spec uses that classification.
- **Summoned weapon of the slot**: the weapon a bound weapon spell of the active slot summons (its effect's associated
  weapon), while it is in one of the player's hands.
- **Hand rule** (spec 012): ends a hand, and the slot once no hand is left, when its spell is released with a cooldown
  above 0. This spec excludes bound weapon spells from it.
- **Safety timeout**: ends any active slot 30 s after it started. This spec exempts slots holding their summoned
  weapon.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: With spell cooldowns on, in 10 activations of a bound weapon slot in Press mode, the weapon stays in the
  hand every time until the player presses the hotkey again (10 of 10), and the previous gear comes back every time
  after that press.
- **SC-002**: With spell cooldowns on, in 5 activations of a bound weapon slot in Hold mode without auto-attack, the
  weapon stays every time until the hotkey is released.
- **SC-003**: Right after the summon, the slot's cooldown ring is already counting down; when the slot ends 10 s
  later, the remaining time is the configured cooldown minus about 10 s (within 1 s).
- **SC-004**: The spec 012 quickstart checks for Cast and Concentration spells in Press and Hold mode give the same
  results as in version 1.7.0.
- **SC-005**: Bound weapon slots in Automatic mode give the same results as in version 1.7.0; with spell cooldowns
  off, Press and Hold bound weapon slots differ from 1.7.0 only by FR-011 and FR-012.
- **SC-006**: Both build presets (release and debug) build with 0 warnings.
- **SC-007**: A summoned weapon kept for 60 s is still in hand with the slot active, with the patch on and off.
- **SC-008**: When a summoned weapon's duration ends with the slot active, the previous gear is back within 1 s, in
  3 of 3 runs.

## Assumptions

- The reported bug happens with the "Spell cooldowns" patch on. The code review shows no other path that ends a bound
  weapon slot right after the summon. The quickstart checks this in game by turning the patch off: the bug must go
  away.
- "The cooldown starts as soon as the spell is used" means the summon, which is when spec 012 already releases a bound
  weapon spell. The timing of the cooldown start does not change; only the immediate exit is removed.
- Bound weapons are identified by the plugin's existing spell type classification (an effect that summons a weapon).
  Spells that summon armor or other items are not bound weapons for this spec.
- When a bound weapon's duration ends, the game unequips it from the player, which the plugin can observe as an
  unequip of that weapon. If it does not, the safety timeout still ends the slot (FR-011).
- Automatic mode and Hold with auto-attack already end the slot after the cast, with or without cooldowns; their
  handling of bound weapons is out of scope.
- No new setting is added: the hand rule change applies whenever spell cooldowns are on, and the timeout exemption and
  the dismissal exit apply always, since they fix a limit of the plugin, not a native game flow.
