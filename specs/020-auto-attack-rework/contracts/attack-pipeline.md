# Contract: delivery and observation of the plugin's attack commands

Internal guarantees between the producers (`SpellSystemController`, `MagicState` intents), the delivery
(`AttackDelivery`), the observers (`EngineObservers`, the existing animation event sink and caster hooks) and the
interpretation (`CastSignalTracker`). The [quickstart](../quickstart.md) checks each one through the
[trace](debug-trace.md).

## G1. One delivery path

Every attack press, held repeat and release the plugin sends goes through `AttackDelivery`. Nothing else calls
`attackBlockHandler->ProcessButton`. Attack commands and shout inputs share the one ordered queue of `SyntheticInput`
(the direct-action queue) and are handed to the game in enqueue order, as today. The other list of `SyntheticInput`,
the retained-event stream (`EnqueueRetainedEvent` / `DrainStream`, which puts events into the game's own input list),
stays only for the player's own events replayed by the input layer (`ReplaySystem`, the Magic Menu outbox); it never
carries a plugin command. The shout input keeps its own path in `SyntheticInput` (out of scope), with one reusable event.

## G2. Checks first

`AttackDelivery` calls the handler only when every check of research R2 passes, in that order. Otherwise the command
ends as `NotDelivered(<reason>)` and the handler is not called.

## G3. One delivery, one scope

Each `ProcessButton` call of the plugin runs inside a `DeliveryScope` with the command id. Scopes never nest: a nested
one is refused as `cannot-process` and traced.

## G4. Observers never change the result

The perform-action detour, the `NotifyAnimationGraph` hook and the clip `Activate` / `Deactivate` hooks always call the
previous function in the chain (the game, or another mod such as the bow mod or SkipEquipAnimation) with the same
arguments and return its result. There is no exception (spec clarification Q1).

## G5. Cheap for other actors

In the action and clip hooks, the first test compares the actor with the player. For any other actor the thunk only
calls the previous function: no allocation, no lock, no queue.

## G6. State only on the frame path

Observers only push into the `ObservationQueue`. `MagicState` changes only in `SpellSystemController::OnFrame`, in
`SpellSystemController::OnDeliveryOutcomes` (called by the poll thunk right after the delivery, and by `OnFrame` right
after the drain for the outcomes linked late) and in the existing hook
callbacks that already call it (animation events, caster interrupt and start). The queue is drained once per frame,
first in `OnFrame`.

## G7. Every retry has a signal

A hand whose press was refused for a passing reason is pressed again only after a state-change signal observed in a
later frame than the refusal (research R10). A permanent "not delivered" is never retried: it ends the session. No
timer triggers a retry.

## G8. Nothing stays held

- Every delivered press has a release on every exit path (Constitution III).
- A release that cannot be delivered is owed and delivered first, on the first frame the checks pass, even after a game
  load (research R6). While it is refused, the hand's other commands end as `NotDelivered` with its reason, so none
  waits unseen behind it.
- Every wait of a hand's start ends by confirmation, by refusal handling, or by one of the two safety limits
  (research R12). The 30 s session timeout stays as the last fallback.

## G9. Dual cast (Constitution IV)

A retry of a dual-cast hand releases both hands in the same frame and presses both in the next frame. Both hands'
first presses are delivered in the same poll.
