# Research: auto attack rework, with direct delivery and start confirmed by the game

**Feature**: [spec.md](spec.md) | **Plan**: [plan.md](plan.md) | **Date**: 2026-12-11

Sources: `main` at `49bea6e`; the bow mod's spec 004 (`D:\repositorios\Integrated-bow-like-Zelda-BOTW`,
`specs/004-auto-attack-rework`, commit `6adf4aa`), whose research was confirmed in game on AE 1.7.104; the
CommonLibSSE-NG headers in `extern/CommonLibVR-ng/include/RE`. Each item is Decision / Rationale / Alternatives.
Items marked **[scenario 0]** are confirmed by the observation-only run of [quickstart §0](quickstart.md#0-scenario-0-observation-only-us1)
before any behavior changes; items marked **[scenario 1]** need the new delivery and are confirmed in quickstart §1.
User Story 3 is not built until every **[scenario 0]** item has its answer recorded below (spec SC-002).

## Current flow (reference)

1. **Input poll** (`PollInputDevicesHook`, a call hook at `RelocationID(67315, 68617)`): `InputController::ProcessAndFilter`
   → `SpellSystemController::OnFrame(dt, blocked)` → `HudController::OnFrame` → `FlushSyntheticInput` → the game's
   dispatch of the frame's real events. `MenuInputShieldHook` wraps the same site from outside (spec 009).
2. **Producers of attack input**: `DispatchAttack(hand, value, heldSecs)` is called from `OnFrame` (held repeats of
   `PumpAutoAttack`, `PumpAutomatic` starts, restarts and stops, the deferred right press of spec 019), from
   `DispatchSlotEvents` (equip presses, exit releases), from `DispatchAttackPress` (takeover releases of spec 005),
   from `NotifyAnimEvent` (`EnableBumper` redispatch, `MRh/MLh_SpellFire_Event` stops), from `OnCastInterrupted` and from
   the exit handlers. Calls made outside the poll (animation events, caster hooks) are queued and delivered at the next
   poll.
3. **Delivery** (`SyntheticInput.cpp`, `FireAttackDirect`): `IsInputEventHandlingEnabled` and `CanProcess`, then
   `attackBlockHandler->ProcessButton(new ButtonEvent, &data)`. The event is never freed; the result is not returned.
4. **Start detection** (`MagicStatePump.cpp`): `PumpCastPhase` reads the caster each frame and confirms at `>= kUnk02`.
   Retries: UP then DOWN next frame every `kRedispatchInterval` (0.15 s), on a pre-cast `OnCasterInterrupt`, on a
   post-cast interrupt within `kSpuriousInterruptWindowSecs` (0.2 s), and on `EnableBumper` (`NotifyAttackEnabled`,
   at least 0.1 s apart). Bound: `kMaxCastStartSecs` (1.0 s) of `startFailSecs`, plus up to `kMaxEquipAnimGraceSecs`
   (2.0 s) while `IsEquipAnimationPlaying` in a drawn activation (spec 007).

## R1. Delivery point and order

**Decision**: keep the producers as they are (they enqueue) and deliver every queued attack command at the place
`FlushSyntheticInput` runs today: inside the poll thunk, after `OnFrame` and `HudController::OnFrame`, before the game's
dispatch of real events. The existing ordered queue of `SyntheticInput` stays the one queue: its attack entries now
carry an **attack command** (id, hand, phase, origin, held time) built by `AttackDelivery`, and the flush walks it in
enqueue order, handing each attack command to `AttackDelivery::Deliver` and each shout entry to the shout path, so the
relative order of attack and shout inputs is the same as today (FR-007). Right after the delivery loop, still in the thunk, the outcomes are handed to
`SpellSystemController::OnDeliveryOutcomes`, which feeds the domain in the same frame (spec US2 scenario 1).

**Rationale**: producers run in hooks that are not the poll (animation events, caster hooks), so a queue is needed
anyway. Delivering at the existing point keeps today's order (plugin input before the frame's real events) and the
synchronous action link of R5 inside the same frame.

**Alternatives**: delivering inside each producer. Rejected: animation event and caster hook callbacks would call the
handler from inside the game's own animation or magic code, re-entrantly.

## R2. Checks before a delivery (FR-008) and what a failure does (FR-016a)

**Decision**: in this order, the first failure is the reason:

| Check | Reason | Press / Hold not delivered | Release not delivered |
| --- | --- | --- | --- |
| `PlayerControls`, `attackBlockHandler` or the player null | `handler-unavailable` | slot ends now (`ForceExit`) | owed (R6) |
| `!attackBlockHandler->IsInputEventHandlingEnabled()` | `handler-disabled` | slot ends now | owed |
| `!ControlMap::IsFightingControlsEnabled()` | `fighting-disabled` | slot ends now | owed |
| the frame's `blocked` flag (`IsInputBlockedByMenus`, computed once by the poll thunk and passed in, so the outbound adapter does not call up into `Input/` or `Application/`) | `menu` | hand paused, retried on `menu-closed` | owed |
| `UI::GameIsPaused()` | `paused` | hand paused, retried on `menu-closed` | owed |
| `!attackBlockHandler->CanProcess(event)` | `cannot-process` | slot ends now | owed |

**Rationale**: the game passes events to the handler only when fighting controls are on and no menu blocks input; the
direct call skips that filter, so the plugin repeats it (bow R3). The split between "ends now" and "paused" is the
clarification of 2026-12-11 (spec FR-016a). A release is never dropped (Constitution III).

**Alternatives**: trusting `CanProcess` alone (bow R3: it looks only at the event, not the controls).

## R3. One reusable event per hand (FR-012)

**Decision**: `AttackDelivery` creates one `ButtonEvent` per hand on first use (mouse, idCode 0 = "Right Attack/Block",
1 = "Left Attack/Block", as today) and rewrites `value` and `heldDownSecs` before each delivery. A release with a held
time of 0 gets 0.001 s (bow: the game reads `value 0, held 0` as neither down nor up). The shout input gets the same
treatment inside `SyntheticInput` (one event, `FireShoutDirect`), with its checks unchanged.

**Rationale**: the event never enters the game's input list, so nothing else frees it; today's code leaks one per hand
per frame while a cast is held.

## R4. Command identity and the delivery scope

**Decision**: each command gets an id from a session counter (never 0) when it is enqueued. `ProcessButton` runs inside
a `DeliveryScope` (RAII, `thread_local`) holding the id. Scopes do not nest; a nested one is refused as
`cannot-process` and traced as a programming error. The command's origin (`Start`, `Retry`, `Hold`, `Restart`, `Stop`,
`Exit`, `Takeover`) is given by the producer's call site, for the trace.

**Rationale**: the scope is what lets the action observer (R5) and the graph observer (R7) tell a plugin action from
the player's real input (bow R5, R7).

## R5. Observing the action: perform-action detour

**Decision**: a detour on the perform-action function `RELOCATION_ID(40551, 41557)` with `Hook::stl::write_detour` (0 B
of trampoline space). The thunk compares the actor to the player first (other actors: compare and call, nothing else);
for the player it calls the original and records the action (named through the `BGSDefaultObjectManager` entries
`kActionRightAttack`, `kActionRightRelease`, `kActionLeftAttack`, `kActionLeftRelease`, `kActionRightPowerAttack`,
`kActionLeftPowerAttack`, `kActionDualAttack`, else its FormID), the result, `animEvent` and `result`. Inside a
`DeliveryScope` the action is `in-scope`; outside, an action of the kind expected by a command delivered in this or the
previous frame is `linked-late`; any other is `unlinked`. The detour never changes the result (spec clarification Q1:
no suppressed release in this feature).

**Rationale**: the bow mod's scenario 0 showed that the player's attack actions do not go through the
`TESActionData::Process` vfunc but all go through this function, and that actions from a direct `ProcessButton` run
synchronously inside it (`in-scope`, bow R5b).

**[scenario 0] questions for magic** (answers go here before US3):

- **Q0.1** Which action does a press of each hand run when the hand holds a spell (expected: `RightAttack` /
  `LeftAttack`), with which `animEvent` (for example `BeginCastRight`)?
- **Q0.2** A dual cast: one `DualAttack`, or two hand actions? On the press of which hand?
- **Q0.3** Concentration, charged (with and without Skip Channeling), bound weapon and two-handed spells: the same
  action? Which action does the release run (`RightRelease` / `LeftRelease`), and does it fire the spell?
- **Q0.4** With the hand blocked (drawn activation with Skip Equip Animation off, spec 007): is the press refused, or
  is no action attempted? Does a later held repeat run the action by itself once the game is ready?
- **Q0.5** Does the player's own cast with the same spell run the same actions (marked `real`)?

**Scenario 0, first answers** (log of 2026-12-12, one game session: Healing, Flames, Frostbite, Courage, Fury, Lesser
Ward; Automatic, Press and Hold with auto-attack; sheathed and drawn, sword in the right hand):

- **Q0.1** (partial, no charged spell yet): a press runs `RightAttack` / `LeftAttack`, with `anim=`
  `MRh_SpellAimedStart`, `MRh_SpellSelfConcentrationStart`, `MRh_SpellAimedConcentrationStart` or `MRh_WardStart` (the
  `MLh_` events for the left hand).
- **Never inside the delivery**: none of the 237 delivered presses and releases ran a press action inside
  `ProcessButton`. For a hand holding a spell the handler only records the button; the action runs later in the same
  frame, in the player's update. All 52 linked press actions came in the delivery frame (same `f=`), 38 of them on
  another thread (`poll=0`). Releases: 11 of 24 ran inside the delivery (`RightRelease` / `LeftRelease`, accepted with
  `SpellRelease_Event`, or refused with `anim=-`); the others came in the delivery frame or the next one.
- **No action at all**: 57 presses (`action none`). Each was followed 1 to 8 frames later by the timed restart's
  release, with no attack action of that hand in between: the game did not try the action (the "no action attempted"
  refusal of R10).
- **Source**: actions run by the player's update are `src=other`, whether the plugin or the player pressed. `src=real`
  marks only the few that run inside the game's input dispatch. Q0.5 needs a run with manual casts only.
- Still open after the first log: Q0.2, Q0.3 for charged, bound and two-handed spells, Q0.4, Q0.5, Q0.6, Q0.7.

**Scenario 0, final answers** (T019; logs of the 2026-12-12 runs at 19:39, 20:04 and 20:18, the last one kept: Bound
Sword in both hands without the dual-cast perk, Fireball with the perk, Icy Spear, Frostbite in Hold, manual left
Frostbite casts; Firebolt, Courage, Flames and Rally in the earlier runs):

- **Q0.1**: a press of a hand holding a spell runs `RightAttack` / `LeftAttack`. Its `anim=` names the cast kind:
  `M?h_SpellAimedStart` (aimed), `M?h_SpellSelfStart` (self, bound weapons included),
  `M?h_SpellAimedConcentrationStart` / `M?h_SpellSelfConcentrationStart` (concentration), `M?h_WardStart`. No
  `PowerAttack` was ever seen with a spell. The action runs in the player's update after the delivery, so it is linked
  late (R5 revised decision); every linked press in the last log came one frame after its delivery (18 of 18).
- **Q0.2**: no `DualAttack` action was ever seen.
  - **With the perk**, a dual cast is one `LeftAttack` with `anim=DualMagic_SpellAimedStart`, run by the left press and
    carried by the left caster (flags `0x9`, the right caster stays `kNone`, as spec 014 found). The right press gets
    no action at all (`action none`); `PartnerCarriesDualCast` already covers that hand.
  - **Without the perk** (same spell in both hands, presses in the same frame), the game accepts `LeftAttack` and
    refuses `RightAttack` (its `M?h_...Start` event refused by the graph) in that frame. The right hand starts on a
    later press.
  - So the `DualAttack` rule of the revised link decision stays harmless but unused. A `LeftAttack` whose `anim=`
    starts with `DualMagic_` is the start of both hands.
- **Q0.3**:
  - **Charged (Cast) and bound weapon spells**: the same press action, then caster `kNone → kUnk02` (charging) →
    `kReady`. The release runs `RightRelease` / `LeftRelease` **inside** the delivery (`link=in-scope`, accepted with
    `M?h_SpellRelease_Event`), and the caster goes `kReady → kUnk04`. The spell fires at the `M?h_SpellFire_Event`
    annotation a few frames later. Skip Channeling changes nothing in the actions: it only moves `kUnk02 → kReady`
    within one frame.
  - **Bound weapons**: after the fire the game runs `MagicWeap_ForceEquip` (about 0.15 s later) and draws the weapon
    (`weaponDraw`, `WeapEquip_Out`).
  - **Concentration**: the press runs `M?h_...ConcentrationStart`, and the game runs the hand's `Release` action
    **itself in the same frame** (`MRh_SpellRelease_Event`, unlinked). The caster goes `kNone → kUnk04 → kCasting`
    with no `kUnk02`, so "caster `>= kUnk02`" (R9) still holds.
  - The plugin's final release of a concentration hand is refused with `anim=-` when the restore already took the spell
    away. That is harmless, and the hand-gate path does not depend on it.
  - **Two-handed spells** were not in a kept log (the 19:51 sessions with `0x0007a82b` ran normally); quickstart §5
    rechecks them in US3.
- **Q0.4** (partly; the spec 007 case itself, with Skip Equip Animation off, is not in a kept log and is rechecked in
  quickstart §5 in US3):
  - **While the game plays its own equip, no action is refused: none is attempted.** The equip is the
    `MagicForceEquip` / `MagicForceEquipRight` action and its `MRh_and_MLh_ForceEquip.hkx` / `MRh_and_MLh_Equip.hkx`
    clips, which the game runs about 0.1 s after the plugin equips a spell, and again after a weapon draw. A press in
    that window ends `action none`. Its caster may go `kNone → kUnk01` and back to `kNone` with an `InterruptCast`
    annotation, which `OnCasterInterrupt` sees as a pre-cast interruption.
  - **A held repeat runs the action by itself once the equip ends**: 4 of the 8 starts after a timed restart in the
    last log were `linked ... late phase=Hold`, one or two frames after the equip clip ended, with no new press.
- **Q0.5**: yes. The player's own left Frostbite casts (outside any session) ran `LeftAttack` with
  `MLh_SpellAimedConcentrationStart` and the game's same-frame `LeftRelease`, both `src=other`, exactly like the
  plugin's. The source field cannot tell the player from the plugin for actions run by the player's update (`src=real`
  appears only for weapon attacks run inside the input dispatch, such as `attackStart` with a bound sword). Only the
  command link identifies the plugin's actions, as the revised link decision already assumes.

**Revised decision (link), from these answers**: a late link is the normal link of a press, not an exception.

- An unlinked player action is linked to the most recent waiting command of the same hand that expects its kind,
  delivered in the observation's frame or the frame before:
  - a press expects the hand's `Attack` or `PowerAttack`, or `DualAttack`. A `DualAttack` is linked to every waiting
    press of its frame, both hands (Q0.2 will confirm);
  - a release expects the hand's `Release`.
- While the plugin holds the hand (a delivered press, no release since) and no press of that hand waits, an unlinked
  `Attack` of that hand is linked late to the hand's latest held repeat (`phase=Hold`). That is how an action started by
  a held repeat after a refusal is seen (R10, `Blocked` → `Pressed`).
- Timing: a press's action outcome reaches the domain at the drain of the next frame (first step of `OnFrame`), before
  that frame's deliveries; `action none` is decided one frame later. The delivery outcome (delivered or not, with the
  reason) is still known at once, right after the delivery (FR-016a).

**[scenario 1]** Q1.1: answered by scenario 0 (no for presses: they are linked late). Quickstart §1.1 checks that
every press with an action has its `linked ... late` line in the delivery frame.

**Alternatives**: the `TESActionData::Process` vfunc (refuted by the bow mod's scenario 0); no action observer, caster
state only (the start would still be inferred, not confirmed; it stays as the fallback of R9).

## R6. Owed release (FR-013)

**Decision**: a release not delivered for any reason stays **owed** for its hand: `AttackDelivery` delivers it, with a
new id and origin `Exit`, on the first poll where every check passes, before any other command of that hand. While the
owed release is still refused, the hand's other commands are not handed to the game either: each ends as
`NotDelivered` with the owed release's reason, so a press behind it follows FR-016a (the slot ends at once, or the hand
is paused) instead of waiting unseen. Owed releases survive a game load (spec Edge
Cases); every other queued command is dropped at load. A hand has at most one owed release.

**Rationale**: the menu check (R2) now refuses releases that today reach the handler during a menu (for example the
`ForceExit` of `NotifyMenuOpen`). If the release were dropped, the handler would keep the button held (bow R6, menu
case).

**Alternatives**: exempting releases from the menu and pause checks. Rejected: it contradicts FR-008's single check
order, and the bow mod showed a release delivered over a menu does not undo the game's state anyway.

## R7. Observing graph events

**Decision**: hook vfunc 0x01 of `VTABLE_PlayerCharacter[3]` (`IAnimationGraphManagerHolder::NotifyAnimationGraph`),
as in the bow mod and SkipEquipAnimation. Records the event, whether the graph accepted it, and its cause: `mod(<id>)`
inside a `DeliveryScope`, `real` inside a player action run outside a scope, `external` otherwise.

**Rationale**: shows events that do not go through an action (for example the magic draw of spec 019) and whether the
graph took each one.

## R8. Observing clips

**Decision**: hooks of `Activate` (0x04) and `Deactivate` (0x07) of `VTABLE_hkbClipGenerator[0]`; no `Update` hook. The
actor comes from the context (`BShkbAnimationGraph` at `character - 0xC0`, field `holder`), as in the bow mod; other
actors pay one comparison.

**Rationale**: the end of a clip (an equip, a draw, a stagger) is the most direct "state changed" signal for R10.
`Update` runs for every clip of every actor every frame.

**Coexistence**: the bow mod and SkipEquipAnimation write the same vtable slots and the same detour. `write_vfunc`
returns the previous pointer and each thunk calls it; Detours chains attaches on one target. Any load order works while
every thunk calls the previous one (FR-003). Quickstart §6 checks both mods together.

## R9. What confirms a start (FR-015)

**Decision (default, revised from the scenario 0 answers)**: a hand's start is confirmed when, after the hand's press
or one of its held repeats ran the expected action and it was accepted (R5), the hand's caster reaches `kUnk02` or
later, or the cast start notification (`MagicCasterStartCastHook`) reports the slot's spell for that hand. Without an
action observation for magic (if Q0.1 shows none), the caster test alone confirms, as today.

**Post-cast "spurious" interruptions**: today an interruption within 0.2 s of the confirmation restarts the cast
(`kSpuriousInterruptWindowSecs`), which FR-017 forbids for a confirmed cast. **[scenario 0] Q0.6**: do such
interruptions happen with an accepted action? If they do, the confirmation moves to the first signal that follows them
(the cast start notification or a cast annotation), so they become pre-cast refusals; if they do not, the window is
removed.

**Rationale**: the accepted action is what the bow mod gained; the caster state is the evidence the plugin already
trusts.

**[scenario 0] Q0.6, answer**: yes, and always for the same reason.

- **The evidence**: both post-cast "spurious" interruptions of the last log came after an accepted `LeftAttack` and a
  caster at `kUnk02`, so R9 had confirmed them. The earlier dual-cast hand retract (17:51 run, `castingSecs=0.1`,
  `depleteEnergy=true`) is the same case.
- **The cause**: in each case the game's `MagicForceEquip` ran one frame after the confirmation (its
  `MRh_and_MLh_ForceEquip.hkx` clips activated), and `InterruptCast` followed 0.1 s after the press. The lost release
  of T018b is the same equip arriving one step later, during the release.

**Decision (final)**:

- **Confirmation**: unchanged from the default above, an accepted expected action and the caster at `kUnk02` or later,
  or the cast start notification.
- **The 0.2 s window is removed**: a confirmed cast interrupted outside the game's equip is a real interruption.
- **The game's equip exception**: a hand interrupted while the game's own equip is running is not a confirmed-cast
  interruption. "The game's equip is running" means a `MagicForceEquip*` action accepted since the hand's press, or an
  `*Equip*.hkx` clip of the player active.
  - A hand in `StartRequested` or `Casting` goes back to `Blocked` (R10). This holds even when Skip Channeling already
    forced its charge: the cost is drained only after the fire, so the restart loop the no-retry rule guards against
    cannot come from this.
  - A hand in `WaitingChargeRelease` keeps the T018b retry.
- **Why**: the window was a stand-in for this one cause. Naming the cause keeps FR-017 (no retry of a confirmed cast)
  for every other interruption.

## R10. State-change signals and retries (FR-016, FR-017)

**Decision**: the start of a hand has three waits: `Pressed` (press delivered, waiting for its outcome or the
confirmation), `Blocked` (refused for a passing reason, waiting for a signal) and `Paused` (not delivered because of a
menu or a pause). Transitions:

| From | Event | To | Effect |
| --- | --- | --- | --- |
| `Pressed` | action accepted, then R9 | `Casting` (confirmed) | as `ConfirmAutoCastStarted` today |
| `Pressed` | action refused; no action by the end of the next frame and no caster progress; pre-cast caster interrupt | `Blocked` | none: held repeats continue |
| `Blocked` | an action accepted on a held repeat | `Pressed` | none |
| `Blocked` | a state-change signal observed after the refusal | retry | UP now, DOWN next frame (`pendingRestartNextFrame`); dual cast: both hands |
| any wait | press not delivered: `menu` or `paused` | `Paused` | none |
| `Paused` | `menu-closed` | retry | as above |
| any wait | press or hold not delivered: other reasons | session ends | `ForceExit` (FR-016a) |

Signals, each traced with its name: `clip-end` (a player clip deactivated), `anno` (a player annotation, once per tag
per frame; `EnableBumper` is one of them), `notify` (a graph event accepted), `weapon-state` (`GetWeaponState` changed),
`caster` (a hand caster's state changed), `equip-end` (`IsEquipAnimationPlaying` 1 → 0, spec 007), `game-hold-end`
(R11), `interrupt` (`OnCasterInterrupt` for the hand), `menu-closed` (the frame's menu block, or `GameIsPaused`
without a menu, goes from 1 to 0, so every `Paused` hand has a way out). A signal frees a retry only from `Blocked` and only
if it was observed in a frame after the refusal, so one refusal gives at most one retry.

What goes away: `kRedispatchInterval`, `startRequestSecs`, the 0.15 s restart in `PumpCastPhase`, the timed redispatch
of `NotifyAttackEnabled` (`EnableBumper` becomes a signal) and the 2.0 s equip-animation pause (`equip-end` replaces it,
the no-count rule of R12 covers the time).

**Rationale**: bow R11 (clarification there: no timed watchdog). The retry keeps today's UP-then-DOWN shape, which
Constitution IV requires for dual casts.

**[scenario 0] Q0.7**: in every case where today's timed restart helped (it shows as `StartRequested for 0.15s → UP`
followed by a start), does a signal from the list appear between the refusal and the start? If one case has none, the
missing signal is added to the list before US3 ships (SC-006).

**[scenario 0] Q0.7, answer**: yes, in every case.

- **The cases**: the last log has 13 timed restarts. They lead to 8 starts; the other 4 restarts belong to the right
  hand of the perk dual cast, which never starts by design.
- **Before each start, a listed signal was seen after the refusal**:
  - in 7 of 8, the end of the game's equip clip (`MRh_and_MLh_ForceEquip.hkx` or `MRh_and_MLh_Equip.hkx`), then the
    start in the same frame (on a press) or one or two frames later (on a held repeat). In 3 of those, `equip-end`
    (`IsEquipping` 1 → 0) came in the same frame;
  - in 1 (Icy Spear), the `Magic_Equip_Out` and `EnableBumper` annotations, then the start one frame later;
  - the perk dual cast started on the frame its turn-in-place clip (`Mag_TurnRight60.HKX`) ended. The press made during
    the turn had no action.
- **The cause of every refusal** was the game's equip (Q0.4) or, once, a turn in place. No missing signal is added.
- **Density**: signals are dense. 382 of the 902 traced frames have a clip end, and 273 an annotation, mostly
  locomotion; only 21 have the end of an `*Equip*.hkx` clip. "Any signal after the refusal" would therefore free a
  retry almost every other frame while the player moves. The retry's release frame then drops the held button, which
  is exactly the frame in which a held repeat would have started the cast (Q0.4).

**Revised decision (from Q0.4 and Q0.7)**:

- **Equip hold**: a refusal while the game's own equip is running (R9 definition) moves the hand to `Blocked` with
  `equipHold` set. Only an equip-end signal frees its retry: the end of an `*Equip*.hkx` clip, a `Magic_Equip_Out`
  annotation, or `EquipEnd`. The tracker marks those signals (`CastSignal::equip`).
- **Held repeats first**: a signal frees the retry only from the next frame on, and only if no held repeat of the hand
  had its action accepted meanwhile (`Blocked` → `Pressed` wins). The plugin keeps the button held through the frame
  in which the game is free again, so the cast usually starts without a retry.
- **Any other refusal** (a turn in place, a refused action with no equip running) keeps the rule above: any signal
  observed after the refusal, with the same one-frame wait.
- **Unchanged**: the dual-cast pairing, `Paused` / `MenuClosed`, and the safety limits (R12).

## R11. The game holding the player

**Decision**: "held by the game" = `IsInKillMove()`, `AsActorState()->IsStaggered()`, `actorState2.recoil`, or
`GetKnockState() != kNormal`, plus paralysis (`kKnockState` covers it in vanilla). Its end is the `game-hold-end`
signal. Note: in Hold and Automatic modes `staggerStart` and `KnockDown` already end the session (`NotifyAnimEvent`), so
this mainly matters in Press mode with auto-attack, paralysis, recoil and kill moves.

## R12. Safety limits (FR-018, clarification Q4)

**Decision**: two counters per hand while its start is not confirmed, advanced only by `PumpCastPhase` (which does not
run while `inputBlocked`, so menu time never counts):

- `startQuietSecs`: reset by every signal; not advanced while the game holds the player (R11), plays an equip or draw
  animation (`IsEquipAnimationPlaying`, or `GetWeaponState()` in `kWantToDraw` / `kDrawing`: spec FR-018 names both,
  and the bow mod saw a draw last 2.7 s with no event), in any activation, not only drawn, or while the hand is
  `Paused`. Limit 1.0 s
  (`kMaxCastStartSecs`, unchanged).
- `startTotalSecs`: never reset during the attempt; advanced in every unpaused frame, game hold and equip or draw
  animation included (clarification Q4). Limit 3.0 s (`kMaxCastStartTotalSecs`, new).

Either limit ends the session through `ForceExit` (today's exit), with the `PartnerCarriesDualCast` exception (spec
015) kept. `RequestAutoAttackStart` resets both; restarts (retries) reset neither. The 30 s session timeout stays.

**Rationale**: today's bounds are 1.0 s plus up to 2.0 s of equip pause, so 3.0 s keeps the worst case.

## R13. Threads

**Decision**: observers push into a fixed-capacity `ObservationQueue` (256 entries, mutex, oldest dropped and counted,
fixed-size text, no allocation). `SpellSystemController::OnFrame` drains it once, first thing, before
`UpdateSpellCooldowns`. In release builds, player observations are accepted only while a session has a plugin-cast hand
or a command is waiting for its action; the debug build always accepts (for the trace). `MagicState` is only called
from `OnFrame`, `OnDeliveryOutcomes` (in the poll thunk) and the existing hook callbacks, as today (Constitution II).

**Rationale**: the bow mod found that each frame's work runs on one of a pool of threads that changes almost every
frame (bow R10); the frame callbacks never run in parallel with themselves, so draining once per frame is safe, but
nothing may rely on `thread_local` across frames.

## R14. Phasing (spec US1 to US3)

**Decision**: one branch, three stages, each built and validated before the next:

1. **US1**: `Observation`, `EngineObservers`, the trace, the frame clock, and command ids with `DeliveryScope` inside
   today's `FireAttackDirect` (needed to mark actions `mod`). No behavior change (FR-007).
2. **US2**: `AttackDelivery` replaces `FireAttackDirect` (checks, reusable events, outcomes, owed release, the shout
   event fix); the domain receives outcomes and applies FR-016a; the timed retries stay.
3. **US3**: the start waits, signals and the two safety limits replace the timed retries (R10, R12).

**Rationale**: the bow mod's scenario 0 refuted its first observer design; validating each stage in game keeps a
refuted assumption from spreading into the state machine.

## R15. Patch flag and version

**Decision**: no patch flag (spec FR-021, clarification Q3). Plugin version 1.7.1 → 1.8.0 (MINOR: a reworked feature,
no INI or persisted change).

## R16. Tests

**Decision**: no automated tests (Constitution VI). The acceptance suite is [quickstart.md](quickstart.md) on the debug
build, read through the [trace](contracts/debug-trace.md). Both presets with 0 warnings.
