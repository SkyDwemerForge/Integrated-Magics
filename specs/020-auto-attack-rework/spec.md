# Feature Specification: Auto attack rework, with direct delivery and start confirmed by the game

**Feature Branch**: `feat/auto-attack-rework` (from `main` at `49bea6e`)

**Created**: 2026-12-11

**Status**: Implemented on `feat/auto-attack-rework`, version 1.8.0; `release` and `debug` build with 0 warnings. Validated in game by the user on 2026-12-12: US1 observation (T015-T017), US2 delivery (T030, T031), US3 signal-driven start (T048-T051, including the stagger after a shield draw), the bow mod (T056) and the cost checks (T057).

**Input**: User description: "Rework do auto ataque do Integrated Magic: entrega direta e monitoramento pelo jogo, no
modelo da spec 004 do mod Integrated-bow-like-Zelda-BOTW (`specs/004-auto-attack-rework`, commit `6adf4aa`). [...]
Objetivo: ter controle confiável de se o auto ataque realmente iniciou. [...] Fases: US1 só observação (trace na build
debug, sem mudança de comportamento [...]); US2 entrega pelo AttackDelivery com resultado ligado ao comando; US3
máquina de estados por sinal no lugar dos timers de restart. Validação em jogo pela build debug com quickstart; sem
testes automatizados."

## Background & Investigation Findings *(context)*

Source: a review of `main` at `49bea6e` and of the auto attack rework of the user's other mod
(`D:\repositorios\Integrated-bow-like-Zelda-BOTW`, spec 004, commit `6adf4aa`), which this feature follows.

1. **How the plugin sends the attack input today**: every press, held repeat and release of a hand is queued during
   the frame and, in the same input poll, handed straight to the game's attack/block handler, not to the game's input
   event list. Only two checks run before it (the handler accepts input, the handler can process the event). The
   game's own filter for that handler (fighting controls enabled, no menu, not paused) is skipped, because the input
   never goes through the normal input dispatch.
2. **Fire and forget**: the result of a delivery is not returned to the state machine. The plugin does not know whether
   the input was delivered, refused before delivery, or turned by the game into an action that was accepted or refused.
3. **A new input event per delivery**: each delivery creates a new input event that is never freed, about one per hand
   per frame while a cast is held. The shout input does the same.
4. **How the start is detected today**: the state machine reads the hand's caster state every frame and treats it as
   started when the caster reaches its stable charging state. Retries are timed: the hand is released and pressed
   again every 0.15 s without progress; the attempt ends after 1.0 s without a stable cast (spec 005), with up to
   2.0 s more while the game plays its equip animation (spec 007); an interruption within 0.2 s of the start counts as
   pre-cast noise and is retried.
5. **The model to follow (bow mod, spec 004)**: each command gets an id and an outcome; the delivery repeats the game's
   own filter; observers of the game (the function that runs an action, the animation graph events, the animation clips
   and the annotations) record what the game did with each command; a refused command is delivered again only after an
   observed change of state, never on a timer; a safety limit ends a wait that never resolves. In that mod, an
   observation-only first step (its "scenario 0") showed which game function sees the player's attack actions before
   any behavior changed.
6. **What is unknown for magic**: which action the handler runs when a hand holds a spell (for each hand, for a dual
   cast, and for concentration, charged and bound weapon spells), and which observed signals reliably mean "the cast
   started". This feature answers it first, by observation only (User Story 1).

## Clarifications

### Session 2026-12-11

- Q: When a cast in progress is cancelled (block press, sheathe, another forced exit), must the plugin guarantee the
  spell does not fire, as the bow mod does with its suppressed release? → A: No, out of scope: cancellation stays as
  today (the exit release may fire a spell already charged); the observers never change the game's result.
- Q: When a command is refused before it reaches the game (fighting controls disabled by a scene or script, the
  handler disabled), must the slot end at once with the gear restored, or wait for the safety limit? → A: End at once
  when the handler is missing or disabled, fighting controls are disabled, or the handler cannot process the event; a
  menu or a pause only pauses the slot.
- Q: Must the new auto attack sit behind a patch flag (old timed path kept), or replace the old path? → A: Replace it,
  with no flag.

### Session 2026-12-12

- Found in the scenario 0 run (present on `main` since spec 012): with spell cooldowns on, a Press slot (with or without
  auto-attack) and a Hold slot without auto-attack ended right after the spell fired. Q: Must a cooldown end the slot?
  → A: No. Press stays active until its second press and Hold until the hotkey release, in this branch (FR-024). The
  spell stays castable with the game's button during its cooldown; the cooldown only blocks activating slots.
- Q: While the game holds the player during the wait for the start (stagger, knockdown, paralysis, kill move), does
  that time count toward the 3.0 s total? → A: Yes: the 3.0 s total always runs (menus and pauses aside); a long hold
  ends the slot with the gear restored. Only the 1.0 s limit without a signal ignores it.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Observe what the game does with every plugin attack input (Priority: P1)

The developer plays the debug build with the plugin working exactly as before. For every attack input the plugin
sends, the debug log shows one line per command (hand, phase, origin) and what the game did with it: whether it was
delivered, which action the game ran, whether the game accepted or refused it, and which animation events, clips and
annotations followed. The log answers which action the handler runs for each kind of spell and each hand, and which
signals confirm that a cast started.

**Why this priority**: every later decision (what confirms a start, what counts as a refusal, what allows a retry)
depends on these answers. The bow mod's scenario 0 refuted its first design; magic may differ from bows in the same way.

**Independent Test**: on the debug build, cast with slots of each kind (fire-and-forget, concentration, charged with
and without Skip Channeling, bound weapon, two-handed, dual cast) in each hand, sheathed and drawn, in Automatic, Press
with auto-attack and Hold with auto-attack. Then cast the same spells with the game's own controls. Check that every
plugin command has its outcome in the log, and that every slot behaves exactly as on `main`.

**Acceptance Scenarios**:

1. **Given** the debug build and any slot that auto-casts, **When** the player activates it, **Then** the log shows
   each plugin press and release with a command id, its delivery outcome and the game's action linked to it (or that no
   action was attempted).
2. **Given** the same slot, **When** the cast runs, **Then** the log shows the animation events, clips and annotations
   of the player's graph in order, each marked as caused by the plugin's command, by the player's real input, or by
   something else.
3. **Given** the player casts with the game's own controls (no slot), **When** the cast runs, **Then** the log shows the
   same kind of lines, marked as real input, so plugin casts can be compared with vanilla casts.
4. **Given** User Story 1 alone is installed, **When** any existing quickstart case of specs 002, 005, 007, 012, 014,
   015, 017 and 019 is repeated, **Then** the result is the same as on `main`.
5. **Given** the release build, **When** the player plays, **Then** nothing is written for this trace.

---

### User Story 2 - The plugin knows the outcome of every attack input it sends (Priority: P2)

Every press, held repeat and release the plugin sends goes through one delivery path that first checks the game would
accept player input for that handler right now, then hands it over and returns an outcome: not delivered (with the
reason) or delivered, with the action the game ran and whether it was accepted. The state machine receives that
outcome as a plain event. The plugin no longer creates an input event per delivery.

**Why this priority**: the outcome is what the signal-driven state machine (User Story 3) acts on. On its own it also
removes deliveries the game's own filter would never allow (fighting controls disabled by a script, a menu, a pause)
and the per-frame allocation.

**Independent Test**: repeat the User Story 1 cases; then cast while a scene or script disables fighting controls,
and open a menu during a cast. The log shows each command's outcome, and casting works as before in every case
where the game allows it.

**Acceptance Scenarios**:

1. **Given** a slot that auto-casts and the player in control, **When** the slot activates, **Then** each command is
   delivered and its outcome reaches the state machine: whether it was delivered in the same frame, and the game's
   action (accepted or refused, which runs after the delivery in the player's update) at the start of the next frame.
2. **Given** fighting controls disabled (a scene, a script), **When** the player presses the slot, **Then** the plugin's
   commands are not delivered, the log gives the reason, and the slot ends in that frame through the usual forced
   exit, with the gear restored (Constitution III).
3. **Given** a long Hold session with auto-attack (60 s or more), **When** it ends, **Then** the plugin created at most
   one input event per hand (and one for the shout) during the whole game session.
4. **Given** a dual-cast slot, **When** it activates, **Then** both hands are delivered in the same frame, and each
   hand's outcome is known.

---

### User Story 3 - Retries happen only after the game's state changed (Priority: P3)

When a cast does not start, the plugin does not release and press again on a timer. It waits until the game shows a
change of state (an animation ended, the equip animation finished, the weapon state changed, the caster left a state,
a stagger ended, an interruption) and only then delivers the press again. A cast confirmed by the game is never
restarted. A start that never comes still ends the slot within a bounded time, with the gear restored.

**Why this priority**: it is the goal of the rework (reliable control of whether the auto attack really started), but
it needs the answers of User Story 1 and the outcomes of User Story 2.

**Independent Test**: activate slots in the situations that make the first press fail today: weapons drawn with a
weapon or shield in the hand and Skip Equip Animation off (spec 007), while staggered, during a draw or sheathe,
right after another slot ended, with the block button held (spec 005). The log shows no retry without a state-change
signal before it, and the cast starts as soon as the game allows it.

**Acceptance Scenarios**:

1. **Given** a slot whose first press is refused by the game, **When** the game's state changes, **Then** the plugin
   delivers the press again, and the log names the signal that allowed the retry.
2. **Given** a slot whose first press is refused and no state change follows, **When** the safety limit passes,
   **Then** the slot ends through the usual forced exit and the previous gear comes back.
3. **Given** a cast that the game confirmed as started, **When** a later frame shows no new signal, **Then** the plugin
   does not release and press that hand again.
4. **Given** a dual-cast slot whose start fails, **When** a retry is allowed, **Then** both hands are released together
   and pressed again together (Constitution IV).
5. **Given** the player is staggered, knocked down or in a kill move while the slot waits for its start, **When** that
   state ends within the 3.0 s total, **Then** the 1.0 s limit has not counted that time and the plugin retries; **When**
   it lasts past the 3.0 s total, **Then** the slot ends through the usual forced exit and the gear comes back.
6. **Given** a drawn activation with Skip Equip Animation off and a weapon in the hand, **When** the game plays its
   equip animation, **Then** the plugin waits for its end instead of a fixed 2.0 s pause, and the cast starts right
   after it.

---

### Edge Cases

- **Not enough magicka**: the game refuses the cast. It is retried only after a state change; with none, the slot ends
  within the safety limit and the gear comes back. A magicka regeneration tick is not a state change that allows a
  retry.
- **A cast cancelled by the player or a forced exit** (block press, sheathe, hotkey release in Hold): the exit release
  behaves as today, and a spell already charged may fire on it. Suppressing that fire is out of scope (Clarifications).
- **A menu opens during a start or a cast**: no command is delivered while it is open; on close the slot continues or
  exits by the rules it follows today (menu close, hotkey release over the menu). The safety limit does not count the
  menu time.
- **Staggered, knocked down or paralyzed while the start is pending**: the 1.0 s limit waits, the 3.0 s total does not;
  a hold that lasts past the total ends the slot with the gear restored (Clarifications).
- **Game load or new game during a session**: every command, outcome and observation still pending is dropped; nothing
  carries into the loaded game, except a release still owed to the handler (FR-013), which is delivered on the first
  frame the game accepts it, so the handler does not start the loaded game holding a button.
- **The player's real attack or block input during a plugin cast**: the hand-button gate of spec 005 is unchanged;
  actions run by real input are marked as real and never confirm or refuse a plugin command.
- **The block button held when the slot starts** (takeover, spec 005): the release that lowers the shield is a plugin
  command with its own outcome; it is not mistaken for the cast's press.
- **Skip Channeling**: the forced charge completion and the magicka drained after the fire (specs 002 and 014) are
  unchanged; an interruption after a skipped charge is still a failure, never a retry.
- **Deferred right spell** (spec 019): the right hand's press waits for the drawn state as today; its delivery uses the
  new path, and both hands of a two-spell slot are pressed together.
- **Bound weapon spells** (spec 017): once the weapon is summoned the hand is no longer plugin-cast; nothing in this
  feature retries or releases it afterwards.
- **Concentration spells**: the held repeat keeps the stream running for the slot's duration; the stream's end
  (spell cooldowns, spec 012) is detected as today.
- **Two-handed spells** (stored in the left entry): the game may run a different action than for a one-handed spell;
  User Story 1 records it and the confirmation follows what was observed.
- **Dual cast carried by one caster** (dual-cast perk, spec 015): the idle partner caster is not a failed start.
- **Hold mode without auto-attack and Press mode without auto-attack**: the player's own input casts; the plugin sends
  no attack command, so nothing changes.
- **Shouts and powers**: their input keeps today's behavior; only the per-call allocation of the shout input event is
  removed.
- **Other mods that observe or drive the same game functions** (the bow mod, which installs the same observers, and
  combat mods that send actions): the plugin's observers always call the previous function with the same arguments and
  return its result; actions caused by others are marked as such and never confirm a plugin command.
- **Many actors casting at once** (large battles): observing only the player costs other actors one comparison.

## Requirements *(mandatory)*

### Functional Requirements

**Observation** (User Story 1)

- **FR-001**: The plugin MUST observe, for the player only, the actions the game runs (with the result: accepted or
  refused, and the animation event chosen), the events sent to the player's animation graph (with whether the graph
  accepted them), the start and end of the player's animation clips, and the player's animation annotations.
- **FR-002**: Each observed action or graph event MUST be marked by its cause: a plugin command (with its id), the
  player's real input, or something else.
- **FR-003**: Observers MUST NOT change what the game does: they call the previous function in the chain with the same
  arguments and return its result, so another mod hooking the same function keeps working in any load order. There is
  no exception: unlike the bow mod, no action is suppressed (Clarifications).
- **FR-004**: Observers MUST NOT touch the slot state machine. Their records are read once per frame, on the frame
  callback that drives the state machine (Constitution II).
- **FR-005**: For actors other than the player, each observer MUST only compare the actor and call the previous
  function, with no allocation and no lock.
- **FR-006**: The debug build MUST write one trace line per plugin command and per observation, in a documented format,
  with the frame number; held repeats MUST NOT write a line every frame. The release build MUST compile the trace out.
- **FR-007**: With only User Story 1 in place, every slot MUST behave exactly as on `main`.

**Delivery** (User Story 2)

- **FR-008**: Every attack press, held repeat and release the plugin sends MUST go through one delivery path. Before
  handing a command to the game's attack/block handler it MUST check, in order, and stop at the first failure: the
  handler and the player exist, the handler accepts input, fighting controls are enabled, no menu blocks input, the
  game is not paused, and the handler can process the event. A failed check is the command's "not delivered" reason.
- **FR-009**: Each command MUST carry an id, its hand, its phase (press, held, release) and its origin (cast start,
  retry, held repeat, retry release, stop or fire, exit release, takeover release), and MUST end with an outcome: not delivered (reason), or delivered
  with the action the game ran for it (accepted, refused, or none attempted).
- **FR-010**: The action the game runs inside the delivery MUST be linked to the command. An action of the expected
  kind seen by the end of the next frame, outside any delivery, MAY be linked late; any other action is never linked.
- **FR-011**: The state machine MUST receive each command's outcome as an event without game types (Constitution I).
- **FR-012**: The plugin MUST NOT create a new input event per delivery: one reusable event per hand for attacks, and
  one for the shout input.
- **FR-013**: Every press delivered MUST still be released on every exit path (Constitution III). A release that cannot
  be delivered because a menu is open MUST be delivered when it can, so the handler is never left holding the button.
- **FR-014**: In a dual cast, both hands' presses MUST be delivered in the same frame, and both releases of a restart in
  the same frame (Constitution IV).

**Signal-driven start** (User Story 3)

- **FR-015**: A hand's cast start MUST be confirmed by game signals (which ones is decided from the User Story 1 log:
  the action accepted, the caster state, the cast start notification, the annotations), not by elapsed time alone.
- **FR-016**: A command refused for a passing reason (no action attempted while the game equips, draws or sheathes;
  the action refused, not enough magicka) MUST be delivered again only after an observed change of state.
- **FR-016a**: A command not delivered because the handler is missing or disabled, fighting controls are disabled, or
  the handler cannot process the event MUST end the slot in the same frame through the usual forced exit, with the
  gear restored, and MUST NOT be retried. A command not delivered because of a menu or a pause MUST only pause the
  slot: nothing is delivered and no limit counts until the menu closes or the game resumes (Clarifications).
- **FR-017**: The timed release-and-press every 0.15 s MUST be removed. A confirmed cast MUST NOT be restarted.
- **FR-018**: A start that is never confirmed MUST end the slot through the usual forced exit, with the gear restored,
  after at most 1.0 s of unpaused time without a state-change signal, and at most 3.0 s in total. Time while the game
  holds the player (stagger, recoil, knockdown, paralysis, kill move) or plays its equip or draw animation MUST NOT
  count toward the 1.0 s, but MUST count toward the 3.0 s total. Time with a menu open or the game paused counts toward
  neither (FR-016a, Clarifications).
- **FR-019**: The exceptions of today MUST keep their effect: the idle partner of a dual cast carried by one caster is
  not a failed start (spec 015); an interruption after a skipped charge ends the hand without a retry (spec 002).
- **FR-020**: Every transition of the start state and every retry MUST write a debug line naming the signal or the
  limit that caused it (Constitution VI).

**General** (all stories)

- **FR-021**: The rework MUST NOT add a patch flag: it changes how the plugin drives the game, not what the player sees
  (the slot still casts), so Constitution V does not require one, as in spec 019 (FR-008). The old timed path is
  removed, not kept beside the new one (Clarifications).
- **FR-022**: Activation modes, Skip Channeling, Skip Equip Animation, spell and shout cooldowns, the hand-button gate,
  bound weapons and the deferred right spell MUST behave as before, apart from the timing of retries (FR-016 to
  FR-018) and FR-024.
- **FR-023**: Both builds MUST compile with 0 warnings, and every new hook MUST be added to the hooks table and the
  hook-space budget in `.claude/CLAUDE.md`.
- **FR-024**: A spell cooldown MUST NOT end a hand or a slot. Press, with or without auto-attack, ends only on its
  second press and Hold only on the hotkey release (or a forced exit); the spec 012 hand rule is removed. Bound weapons
  keep the spec 017 behavior (the weapon stays summoned).

### Key Entities

- **Attack command**: one input the plugin hands to the game: id, hand, phase, origin, frame, delivery outcome, and the
  game's action linked to it.
- **Delivery outcome**: delivered, or not delivered with a reason (handler unavailable, handler disabled, fighting
  disabled, menu, paused, cannot process).
- **Action result**: the action the game ran, accepted or refused (or none attempted), its animation event, and how it
  was linked to the command (inside the delivery, late, not linked).
- **Observation**: one record of what the game did for the player in a frame: an action, a graph event, a clip start
  or end, or an annotation, with its cause.
- **Start state of a hand**: waiting to press, press delivered, blocked until a state change, started (confirmed),
  with the time and the last signal used by the safety limit.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: In the User Story 1 runs, 100% of plugin presses and releases have a delivery outcome and either a
  linked game action or "none attempted" in the log.
- **SC-002**: The User Story 1 log answers, for each spell kind (fire-and-forget, concentration, charged, bound,
  two-handed) and for each hand and a dual cast, which action the game runs and which signal first marks the start;
  the answers are recorded in the plan's research before User Story 3 is built.
- **SC-003**: With User Story 1 alone, every existing quickstart case repeated passes as on `main`.
- **SC-004**: In 20 of 20 activations per spell kind in Automatic mode (sheathed and drawn), the spell starts and
  fires, and the log shows no retry that was not preceded by a state-change signal.
- **SC-005**: In the spec 007 case (drawn, weapon or shield in a hand, Skip Equip Animation off), the cast starts
  within 0.2 s after the equip animation ends, in 10 of 10 activations.
- **SC-006**: The median time from the press to the cast start, over 10 activations of the same slot, is not longer
  than on `main` by more than 0.05 s.
- **SC-007**: A slot that cannot start ends with the gear restored, in 10 of 10 activations: in the frame of the
  press when fighting controls are disabled, and within 3.0 s when the magicka is not enough.
- **SC-008**: The dual-cast regression cases pass (Constitution IV): both hands go down together, a restart releases
  and presses both together, and the spell fires as one dual cast.
- **SC-009**: With the bow mod installed and loaded alongside, both mods' auto attacks work, in either load order.
- **SC-010**: The number of input events the plugin creates does not grow with play time (at most one per hand and one
  for the shout per game session).
- **SC-011**: Both builds compile with 0 warnings.

## Assumptions

- The game function that runs actions sees the player's magic actions as it sees the bow and melee actions in the bow
  mod's scenario 0. If User Story 1 shows it does not, the plan picks the confirmation from the signals that do appear
  (caster state, the cast start notification, annotations), and FR-010 applies to whatever action is observed.
- The held repeat is still sent every frame while a hand is held, as the game's real input does; testing whether it can
  be dropped is a separate feature, as in the bow mod.
- The safety limit values (1.0 s without a signal, 3.0 s in total) match today's bounds (spec 005 and the spec 007
  pause cap); the plan may tune them from the User Story 1 log, without exceeding the 30 s session timeout.
- Shouts and powers keep their input behavior; making the shout input signal-driven is out of scope.
- The bow mod's code is a reference, not a dependency: nothing is shared at build or run time.
- No change to the INI, the saved slots or the per-spell settings.
- Validation is in game on the debug build with the spec's quickstart; there are no automated tests.
