# Feature Specification: Slot cooldown bonus for two-spell slots

**Feature Branch**: `feat/two-spell-slot-cooldown`

**Created**: 2026-12-07

**Status**: Implemented, with the 2026-12-07 clarifications (dual cast gets the bonus; two concentration fixes). Confirmed in game: two different spells 15 s + 10 s -> 20 s, dual cast 15 s, one start per activation, end on time, press refused by the slot cooldown and by a spell cooldown, the slot cooldown kept across a swap, single-spell slot with no bonus (T011, T025; T015 in part), and the concentration fixes: a dual-cast Flames held past 1 s with `retry bound skipped` and no ForceExit, cooldowns and the slot cooldown only at the release (`stream flushed`) (T029 items 1-2). Pending in game (user): T012, T015 (cases 4b-4e), T017, T018, T029 item 3 (Hold without auto-attack); then T020 (final builds, release last).

**Input**: User description: "Adicionar um bônus no cooldown de slots com duas spells diferentes (patch de spell cooldowns da spec 012). Hoje usar duas spells no mesmo slot não tem custo de tempo maior. O cooldown do slot passa a ser o maior cooldown das duas spells somado a 50% do cooldown da outra spell do slot. O cooldown do slot começa assim que qualquer uma das duas spells for lançada pelo slot, mesmo que a outra mão não chegue a lançar. Se as spells do slot forem trocadas enquanto o slot está em cooldown, o slot continua seguindo o seu cooldown normalmente (o cooldown pertence ao slot, não muda nem reinicia com a troca). Os cooldowns de cada spell (que bloqueiam a spell em todos os slots) continuam como hoje. Branch: feat/two-spell-slot-cooldown."

## Context *(background)*

With the spell cooldowns patch (spec 012), each spell released from a slot starts its own cooldown. That cooldown
blocks the spell in every slot, and a slot shows the cooldown of its spell that ends last.

A slot holding two spells, one per hand, releases two spells in one activation, yet it waits only as long
as the longer of the two cooldowns. Two spells at once therefore cost no more time than the stronger one alone. This
feature adds a time cost to such slots, and makes that cost belong to the slot, so swapping the slot's spells cannot
skip it.

Example: a slot with Fireball (10 s) and Flames (4 s) waits 10 s today. With this feature it waits
10 + 50% × 4 = 12 s.

The same holds for a slot with the same spell in both hands (dual cast): it releases a stronger cast for the cost of
one, so Fireball + Fireball waits 10 + 50% × 10 = 15 s (clarification of 2026-12-07, after the first in-game run).

## Clarifications

### Session 2026-12-07

- Q: Does a slot with the same spell in both hands (dual cast) get the bonus? → A: Yes. A slot with a spell in each
  hand gets the slot cooldown whether the two spells are different or the same: Fireball + Fireball = 15 s. Only a
  single spell (one hand, or a two-handed spell) gets none.
- Q: The in-game run showed concentration casts cut short. Fix them here or in a separate spec? → A: Here. Two bugs
  already on `main`, both found while validating this spec:
  - **Dual-cast concentration ended after 1 s**: with the dual-cast perk the game casts through one caster (spec 014),
    so the other hand stays idle in `StartRequested`, and the spec 005 retry bound ended the session at
    `kMaxCastStartSecs`. An idle hand whose partner carries the dual cast (partner past `StartRequested`, its caster
    flagged `kDualCasting` and not idle) no longer counts as a failed start (FR-013).
  - **Concentration stream ended at its start** (spec 012): the stream watch tested `kCasting` alone, but the cast is
    reported while the caster is still in `kUnk04`, so the watch ended the stream on the next frame. The cooldowns
    (spell and slot) then started at the cast start, and in Press or Hold without auto-attack the hand rule would have
    ended the hand at once. The stream now lasts while the caster holds the spell in `kUnk04`, `kCharging` or
    `kCasting` (FR-014).

## User Scenarios & Testing *(mandatory)*

### User Story 1 - A two-spell slot waits longer than its longer spell (Priority: P1)

A player has a slot with two different spells, one in each hand, and the spell cooldowns patch is ON. When they
activate the slot and a spell is cast from it, the slot goes on cooldown for the longer of the two spells' cooldowns
plus half of the other spell's cooldown. The slot cannot be activated again until that time has passed.

**Why this priority**: this is the requested balance change. Without it, two spells in one slot are free extra power.

**Independent Test**: assign Fireball (cooldown 10 s) to one hand and Flames (cooldown 4 s) to the other hand of a
slot, activate it, and time how long the slot stays blocked: 12 s.

**Acceptance Scenarios**:

1. **Given** the patch ON and a slot with two different spells whose cooldowns are A and B (A ≥ B), **When** the slot
   is activated and a spell is cast from it, **Then** the slot is on cooldown for A + 0.5 × B, and a press of its
   hotkey during that time is ignored.
2. **Given** the same slot, **When** only one of its two spells is cast in the activation (the other hand does not
   cast), **Then** the slot cooldown is still A + 0.5 × B, starting when that spell was cast.
3. **Given** the same slot, **When** both spells are cast in the same activation, **Then** the slot cooldown starts
   once, at the first cast, and the second cast does not restart or lengthen it.
4. **Given** the same slot on cooldown, **When** the player looks at the HUD, **Then** the slot's cooldown ring fills
   over the slot cooldown (A + 0.5 × B) and the slot shows as ready only when it ends.
5. **Given** the same slot, **When** a spell is cast from it, **Then** each spell that was cast still gets its own
   cooldown (A or B), which blocks that spell in every other slot, as today.
6. **Given** the patch ON and a slot with the same spell in both hands (dual cast), cooldown A, **When** it is cast,
   **Then** the slot is on cooldown for 1.5 × A, and the spell's own cooldown A blocks it in other slots.

---

### User Story 2 - Swapping the spells does not cut the slot cooldown (Priority: P1)

While a slot is on its cooldown, the player opens the Magic Menu and assigns different spells to that slot, or removes
one of them. The slot keeps its cooldown: same end time, same remaining time. It does not restart, shorten or become
ready because its spells changed.

**Why this priority**: without it, the bonus could be skipped by reassigning the slot, and the user asked for this
check explicitly.

**Independent Test**: put the Fireball + Flames slot on cooldown (12 s), then within the first 3 s reassign the slot
to two spells that have never been cast. The slot stays blocked until 12 s after the first cast.

**Acceptance Scenarios**:

1. **Given** a slot on its slot cooldown, **When** its spells are replaced by spells that are not on cooldown,
   **Then** the slot stays on cooldown until the original slot cooldown ends.
2. **Given** a slot on its slot cooldown, **When** one of its spells is removed, leaving one spell, **Then** the slot
   stays on cooldown until the original slot cooldown ends.
3. **Given** a slot on its slot cooldown, **When** a spell with a running cooldown that ends later is assigned to it,
   **Then** the slot is blocked until the later of the two ends, the slot cooldown or the new spell's own cooldown.
4. **Given** a slot on its slot cooldown, **When** its spells are swapped between hands, **Then** nothing changes:
   the slot cooldown keeps running.
5. **Given** a slot whose slot cooldown has ended, **When** new spells are assigned and cast, **Then** the next slot
   cooldown is computed from the spells cast in that activation.

---

### User Story 3 - Everything else stays as it is (Priority: P2)

Single-spell slots (one hand, or a two-handed spell), shout and power slots, and the game with the patch OFF behave
exactly as they do today. (Dual-cast slots get the bonus: US1 scenario 6.)

**Why this priority**: the change must not alter cooldowns the player already knows.

**Independent Test**: run the spec 012 cases for a single-spell slot and a shout slot, with the patch ON and OFF, and
compare the cooldown times with the current release.

**Acceptance Scenarios**:

1. **Given** a slot with one spell, **When** it is cast, **Then** the slot waits only for that spell's cooldown, as
   today.
2. **Given** the patch OFF, **When** a two-spell slot is cast, **Then** no slot cooldown starts and the slot can be
   activated again at once, as today.
3. **Given** a shout or power slot, **When** it is used, **Then** its cooldown behavior is unchanged.

---

### Edge Cases

- **One of the two spells has a cooldown of 0**: the slot cooldown is the other spell's cooldown, with no bonus
  (0.5 × 0 = 0). If both are 0, no slot cooldown starts.
- **Both spells have the same cooldown A**: the slot cooldown is 1.5 × A.
- **The activation ends before any spell is cast** (cancelled, interrupted before the cast, not enough magicka): no
  slot cooldown starts.
- **Concentration spells**: a concentration spell counts as cast when spec 012 counts it as released (when its stream
  ends). The slot cooldown starts at the first of the two releases.
- **One spell is already on its own cooldown from another slot**: the slot could not be activated (spec 012 gate),
  so no slot cooldown starts.
- **Press mode with two spells**: after the first cast, the other hand may still cast in the same activation, as
  today. Its cast starts that spell's own cooldown but does not restart or lengthen the slot cooldown.
- **The slot becomes a shout or power slot while on its slot cooldown**: shout and power slots keep their own
  cooldown rules (specs 012 and 013), so the slot cooldown does not block the shout. It keeps counting down and
  blocks the slot again if spells are assigned back before it ends.
- **Game paused or a menu open**: the slot cooldown counts down only when spell cooldowns do (not while the game is
  paused).
- **Loading a save, starting a new game, or turning the patch OFF**: every slot cooldown is cleared, as spell
  cooldowns are.
- **Hotkey pressed while the slot cooldown runs**: the press is ignored, with no gear change and no session exit,
  exactly as for a spell cooldown (spec 012 gate).

## Requirements *(mandatory)*

### Functional Requirements

- **FR-001**: With the spell cooldowns patch ON, when a spell is cast from a slot that holds a spell in each hand
  (two different spells, or the same spell dual cast), the slot MUST go on a slot cooldown equal to the larger of the two spells' cooldowns plus 50% of the
  other spell's cooldown.
- **FR-002**: Each spell's cooldown in FR-001 MUST be the value spec 012 resolves for that spell (the per-spell file
  entry, else the type and level table).
- **FR-003**: The slot cooldown MUST start at the first spell cast from the slot in the activation, whether or not
  the other hand casts. Later casts in the same activation MUST NOT restart or lengthen it.
- **FR-004**: The slot cooldown MUST belong to the slot. Replacing, removing or swapping the slot's spells while it
  runs MUST NOT restart, shorten, lengthen or end it.
- **FR-005**: While its slot cooldown runs, a spell slot MUST refuse activation in the same way as a slot whose spell
  is on cooldown: the press is ignored, with no gear change and no session exit.
- **FR-006**: A slot MUST be blocked until the later of its slot cooldown and the cooldowns of the spells it
  currently holds ends. The HUD and the assignment popup MUST show that later one, with the same look as a spell
  cooldown.
- **FR-007**: Per-spell cooldowns MUST stay as in spec 012: each spell cast from the slot starts its own cooldown,
  which blocks that spell in every slot.
- **FR-008**: Slots with one spell (one hand, or a two-handed spell), shout slots and power slots MUST get no slot
  cooldown and MUST behave as today. Dual-cast slots get the slot cooldown (FR-001).
- **FR-009**: Slot cooldowns MUST count down, and be cleared, exactly when spell cooldowns are: no countdown while
  the game is paused, and a clear on save load, new game and when the patch is turned OFF.
- **FR-010**: With the patch OFF, no slot cooldown MUST start, and two-spell slots MUST behave as today.
- **FR-011**: The DEBUG log MUST show when a slot cooldown starts (slot, both spells, both spell cooldowns, the result),
  when it is kept after the slot's spells change, when a press is refused because of it, and when it ends.
- **FR-013**: In a dual cast carried by one caster (dual-cast perk), the idle hand MUST NOT end the session through
  the retry bound while its partner casts; a concentration dual cast MUST last as long as the hotkey is held (Hold) or
  the session runs.
- **FR-014**: A concentration spell's release (spec 012) MUST be the end of its stream, not its start: the stream
  lasts while the caster holds the spell in any of its casting states.
- **FR-012**: The documentation of the spell cooldowns feature (`.claude/CLAUDE.md`, Spell cooldowns section) MUST
  describe the slot cooldown, its formula, when it starts, and that it survives spell swaps.

### Key Entities

- **Slot cooldown**: a running cooldown that belongs to a slot number, not to a spell. It has a total time and a
  remaining time, and it exists only after a two-spell slot cast. It is independent of which spells the slot holds
  later.
- **Spell cooldown** (existing, spec 012): a running cooldown of one spell, which blocks that spell in every slot.
- **Two-spell slot**: a spell slot whose left and right hands each hold a spell, different or the same (dual cast).

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: A slot with a 10 s spell and a 4 s spell stays blocked 12 s (±0.5 s) after its first cast, in 10 out of
  10 activations, in Automatic and in Press mode.
- **SC-002**: A slot with two spells of 10 s each stays blocked 15 s (±0.5 s) after its first cast.
- **SC-003**: In 5 out of 5 tries, reassigning or removing a slot's spells during its slot cooldown leaves the slot
  blocked until the original end time (±0.5 s).
- **SC-004**: Single-spell, shout and power slots show the same cooldown times as the current release, a dual-cast
  slot with a 10 s spell stays blocked 15 s (±0.5 s), and with the patch OFF two-spell slots have no cooldown, in
  100% of the checked cases.
- **SC-005**: The HUD ring of a two-spell slot reaches full exactly when the slot becomes usable again, with no gap
  and no early "ready" pulse, in 10 out of 10 activations.

## Assumptions

- The bonus fraction is fixed at 50% and is not a setting. Changing it would be a separate feature.
- A "two-spell slot" has a spell in the left hand and one in the right hand, different or the same (dual cast). A
  two-handed spell or a single spell is not one.
- The slot cooldown is computed from the two spells in the slot when the first spell is cast, which are the spells of
  that activation.
- Slot cooldowns are not saved: like spell cooldowns, they are cleared when a save is loaded.
- Only casts made through the slot count, as in spec 012. Casting the same spells outside the plugin starts no slot
  cooldown.
- Shout and power slots keep their own cooldown rules (specs 012 and 013); a slot cooldown never blocks a shout or a
  power.
