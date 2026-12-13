# Data model: auto attack rework

**Feature**: [spec.md](spec.md) | **Plan**: [plan.md](plan.md) | **Research**: [research.md](research.md)

Everything lives in memory during a game session. Nothing is saved in the save, the INI or `SaveSpells.json`. At game
load every structure goes back to its initial state, except an owed release (research R6).

## 1. AttackCommand (`Adapters/Outbound/AttackDelivery.h`)

One input the plugin hands to the game's attack/block handler (research R1, R4).

| Field | Type | Rules |
| --- | --- | --- |
| `id` | `uint32` | session counter, never 0 (0 = no command) |
| `hand` | `Left` \| `Right` | `Right` = "Right Attack/Block" (mouse 0), `Left` = "Left Attack/Block" (mouse 1) |
| `phase` | `Press` \| `Hold` \| `Release` | `value` 1/1/0; a `Press` has held time 0, a `Release` at least 0.001 s |
| `origin` | `Start` \| `Retry` \| `Hold` \| `Restart` \| `Stop` \| `Exit` \| `Takeover` | trace only; given by the producer's call site |
| `heldSecs` | `float` | the producer's held time |
| `enqueuedFrame`, `frame` | `uint64` | frame clock at enqueue and at delivery |
| `delivery` | `DeliveryOutcome` | §2 |
| `action` | `ActionResult` | §3; filled inside the delivery or late |

Producer → origin: `PumpAutomatic` start (first press of an attempt) `Start`, its retry press `Retry`;
`PumpAutoAttack` held repeat `Hold`; a retry's release (`releaseLeft/RightAttack`, `OnCastInterrupted` release)
`Restart`; `PumpAutomatic` / `OnSpellFired` stop `Stop`; exit results (`HandleExitAllResult`, `HandleForceExitResult`,
slot press/release actions) `Exit`; `DispatchAttackPress` release of the player's held button `Takeover`.

Queue: the existing ordered list of `SyntheticInput`, whose attack entries carry an `AttackCommand`; walked once per
poll in enqueue order, attack and shout entries interleaved as today (research R1). Per hand at most one owed release,
delivered first; while it is refused, that hand's other commands end as `NotDelivered` with its reason (R6). At load:
every queued command dropped, owed releases kept (R6).

## 2. DeliveryOutcome

| Value | Class | Effect on a Press or Hold | Effect on a Release |
| --- | --- | --- | --- |
| `Delivered` | — | §5 | none |
| `NotDelivered(handler-unavailable \| handler-disabled \| fighting-disabled \| cannot-process)` | permanent | the session ends now (`ForceExit`, FR-016a) | owed |
| `NotDelivered(menu \| paused)` | paused | the hand goes to `Paused` | owed |

## 3. ActionResult and Observation (`Adapters/Inbound/Observation.h`)

`ActionResult`: `kind` (`None` \| `Refused` \| `Accepted`), `action` (name of research R5 or FormID), `animEvent`
(fixed text), `result`, `link` (`InScope` \| `LinkedLate` \| `Unlinked`). `None` = no action linked by the end of the
frame after the delivery.

`Observation` (one entry of the `ObservationQueue`, capacity 256, oldest dropped and counted):

| Kind | Fields |
| --- | --- |
| `Action` | `ActionResult`, `commandId` (0 if unlinked), source `mod` \| `real` \| `other` |
| `GraphNotify` | event text, `accepted`, source `mod(<id>)` \| `real` \| `external` |
| `Clip` | animation name, `Activate` \| `Deactivate` |
| `Annotation` | tag, `duplicate` (same tag already in this frame) |

Common: `frame`, `threadId`, `threadIsPoll` (trace only). Text fields are fixed 64-byte copies: pushing never allocates.

`DeliveryScope` (RAII, `thread_local`): the command id while `ProcessButton` runs, up to 4 actions recorded inside.
Never nested.

`FrameClock`: `BeginFrame()` first in the poll thunk (frame counter, poll thread id); `Frame()`.

## 4. CastSignal and AttackOutcome (`Shared/CastSignals.h`, no game types)

What the Application layer hands to the domain (Constitution I).

```text
AttackOutcome { uint32 commandId; Hand hand; AttackPhase phase; Delivery delivery; ActionKind action;
                bool expectedAction; }
    Delivery: Delivered | NotDeliveredPermanent | NotDeliveredPaused
    ActionKind: None | Refused | Accepted    (Hold: only when an expected action was linked to it, research R5)
    expectedAction: the action is the kind the hand's press expects (research R5 answers)

CastSignal { CastSignalKind kind; std::optional<Hand> hand; bool equip; }
    CastSignalKind: ClipEnd | Annotation | GraphNotify | WeaponState | Caster | EquipEnd | GameHoldEnd
                    | Interrupt | MenuClosed
    equip: the signal ends the game's own equip (research R10, T019): the end of an `*Equip*.hkx` clip, the
           `Magic_Equip_Out` annotation, or `EquipEnd`
```

The tracker also reports, per frame, whether the game's own equip is running (research R9, T019): a
`MagicForceEquip*` action accepted since the hand's last press, or an `*Equip*.hkx` clip of the player active
(`IsGameEquipRunning()`).

The domain receives `MagicState::OnAttackOutcomes(span<const AttackOutcome>)` from `OnDeliveryOutcomes`, at two points:
right after the delivery in the poll thunk (outcomes known at once: not delivered, or an action inside the delivery)
and right after the drain in `OnFrame` (actions linked late, and `None` at the end of the window; research R5). It also
receives `MagicState::OnCastSignals(span<const CastSignal>, frame-scoped)` from the first step of
`OnFrame`. Both return the dispatch intents of the existing result types (§6).

`Application::CastSignalTracker` builds them: it drains the `ObservationQueue`, closes late links
(`AttackDelivery::OnObservations`), polls each frame the two hand casters (state, spell), the weapon state,
`IsEquipAnimationPlaying` and the "held by the game" test (research R11), and turns edges into signals. It holds only
last-frame values for those edges; it holds no session state.

## 5. HandMode changes (`Domain/State.h`)

New start sub-state, inside `AutoCastPhase::StartRequested`:

| Field | Type | Rules |
| --- | --- | --- |
| `startWait` | `StartWait` (`Pressed` \| `Blocked` \| `Paused`) | set to `Pressed` by `RequestAutoAttackStart` and each retry press |
| `startRefusedFrame` | `uint64` | frame of the refusal; a signal frees a retry only if observed after it (research R10) |
| `equipHold` | `bool` | the refusal came while the game's own equip ran; only an `equip` signal frees the retry (R10, T019) |
| `startRetryFrame` | `uint64` | 0, or the frame from which a freed retry is sent: the freeing signal's frame + 1, so held repeats get one frame (R10, T019) |
| `restartReleaseFrame` | `uint64` | frame of a retry's release; its press (`pendingRestartNextFrame`) waits for a later frame (T047) |
| `startQuietSecs` | `float` | replaces `startFailSecs`; reset by every signal; not advanced while held by the game, the equip or draw animation plays, or `Paused` |
| `startTotalSecs` | `float` | never reset during the attempt; advanced in every frame `PumpCastPhase` runs |
| `lastStartSignal` | `CastSignalKind` | trace of the safety limit only |
| `actionAccepted` | `bool` | the hand's press or a held repeat ran the expected action, accepted, in this attempt |

Removed: `startRequestSecs`, `startFailSecs` (renamed), `equipAnimGraceSecs`, `equipAnimGraceActive`. Kept:
`pendingRestartNextFrame` (the retry's DOWN on the next frame), `chargeSkipped`, `skipMagickaOwed`, and every other
field.

Constants: `kMaxCastStartSecs` = 1.0 s (meaning: quiet time), new `kMaxCastStartTotalSecs` = 3.0 s; removed
`kMaxEquipAnimGraceSecs`, `kRedispatchInterval` and `kSpuriousInterruptWindowSecs` (research R9, Q0.6 answer).

All of them reset through `ResetHandMode` (value reset) and in `RequestAutoAttackStart`; a retry resets only
`startWait`, `startRefusedFrame`, `equipHold`, `startRetryFrame` and `actionAccepted` (Constitution II).

### Transitions of a plugin-cast hand's start

| From | Event | To | Intent |
| --- | --- | --- | --- |
| — | `RequestAutoAttackStart` | `Pressed` | press (`Start`) |
| `Pressed` | `AttackOutcome` press or hold, `Accepted`, expected | `Pressed` + `actionAccepted` | — |
| `Pressed` | R9 confirmation (caster `>= kUnk02`, or the cast start notification for the slot's spell) | `Casting` | `ConfirmAutoCastStarted` |
| `Pressed` | `Refused`; or `None` with no caster progress (caster `< kUnk02`); or `Interrupt` signal for the hand | `Blocked` (`startRefusedFrame` = now, `equipHold` = game equip running) | — |
| `Casting` (confirmed) | `Interrupt` while the game's own equip runs (R9, Q0.6), `chargeSkipped` or not | `StartRequested` / `Blocked`, `equipHold` set | `chargeSkipped`, `skipMagickaOwed` reset |
| `Blocked` | `AttackOutcome` hold `Accepted`, expected | `Pressed` | — |
| `Blocked` | a `CastSignal` with frame > `startRefusedFrame` (`equip` only when `equipHold`) | `Blocked`, `startRetryFrame` = signal frame + 1 | — |
| `Blocked` | frame >= `startRetryFrame` (non-zero), still `Blocked` | retry | release (`Restart`) now, press (`Retry`) next frame; dual cast: both hands |
| any | press or hold `NotDeliveredPaused` | `Paused` | — |
| `Paused` | `MenuClosed` (menu block or game pause 1 → 0) | retry | as above |
| any | press or hold `NotDeliveredPermanent` | — | `ForceExit` |
| any | `startQuietSecs >= 1.0` or `startTotalSecs >= 3.0`, and not `PartnerCarriesDualCast` | — | `ForceExit` |
| any | `chargeSkipped` and an interruption outside the game's equip | finished | as today (no retry) |

Dual cast (Constitution IV): a retry of either hand releases both hands in the same frame and presses both on the next;
a confirmation of one hand does not confirm the other, except through `PartnerCarriesDualCast` (spec 015).

## 6. Result types (`Shared/PumpResults.h`)

`PumpAutomaticResult` gains `retryLeftAttack` / `retryRightAttack` (press with origin `Retry`, so the trace tells a
retry from a first press). `CastInterruptResult` keeps its fields; its pre-cast release becomes origin `Restart`. A new
`CastSignalResult` (same shape as the release and press fields of `PumpAutomaticResult`, plus an optional
`StateExitResult` for `ForceExit`) is returned by `OnCastSignals` and `OnAttackOutcomes`. `AttackEnabledResult` and
`NotifyAttackEnabled` are removed (`EnableBumper` is an annotation signal).
