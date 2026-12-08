# Contract: slot ownership, the shout start deadline, and the forced-exit shout release

The behavior the code must keep. Section numbers are referenced from `tasks.md` and `quickstart.md`.

## 1. Ownership

- A **spell or power** is owned when `Actor::HasSpell` is true, or it is in the player base's or race's spell list.
- A **shout** is owned when the character has it (`Actor::HasShout`, or the base's or race's shout list) and its first
  word is learned and unlocked.
- A **slot** is owned when every form it holds is owned. A slot with nothing that resolves is neither owned nor refused
  here (the existing refusal in `PrepareSlotEntry` applies).

## 2. The press gate (`OnSlotPressed`)

Order, per branch (unchanged steps in plain text, new step in bold):

| Shout branch | Spell branch |
| --- | --- |
| active slot pressed again (Press toggle) | active slot pressed again (Press toggle) |
| shout cooldown gate (spec 013) | spell / slot cooldown gate (specs 012, 015) |
| **ownership gate: not owned → return the empty action** | **ownership gate: not owned → return the empty action** |
| overwrite of another active slot | overwrite of another active slot |
| `PrepareSlotEntry`, equip, dispatch | affordability, `PrepareSlotEntry`, equip, dispatch |

A refused press: no session, no snapshot, no equip, no input, no cooldown, no change to an active slot.

## 3. The shout start deadline (`PumpAutomatic`)

- Runs after the 30 s safety timeout check, only while a shout or power session is active and
  `!_shout.finished && !_shout.started`.
- `IsVoiceStarted(player, form)`: the voice caster (`CastingSource::kOther`) state is not `kNone` and its
  `currentSpell` is the slot's form (the power, or one of the shout's `variations[i].spell`). True → `started = true`,
  and the deadline is off for this session. `high->currentShout` is never read: it stays set after a shout ends.
- The caster out of `kNone` with another spell is not a start (the voice still busy with an earlier shout); it is
  logged on the session's first pumped frame.
- Otherwise `startWaitSecs += dt`. At `startWaitSecs >= 1.5 s`: if `_shout.held`, release it (stop intent);
  `_shout.finished = true`; then `ForceExit()` (restore, finalize, reset shout).
- `OnShoutStop` sets `started = true` before its own handling.
- Only unpaused frames count (`PumpAutomatic` does not run while input is blocked).

## 4. Forced-exit shout release (`ForceExit`, `HandleForceExitResult`)

- `ForceExit` fills `result.shout` when `_shout.held` (held time, or 0.1 s), and clears `held` / `heldSecs`.
- `HandleForceExitResult` dispatches `DispatchShout(0.0f, held)` after the attack releases and before the restore.
- Every caller of `ForceExit` gets it: the safety timeout, the start deadline, the hand-button cancel, `blockStart` /
  `BashExit`, stagger and knockdown, `ShouldForceInterrupt`, the load.

## 5. HUD

- `SlotView::owned` from `ComputeSlotOwnership`; `castable = owned && (!hasSpells || canCast)`.
- An unowned slot looks like a slot the character cannot pay for; it returns to normal when the form is owned again.

## 6. Diagnostic lines

All debug only (`MAGIC_DEBUG_LOG`):

| Line | When |
| --- | --- |
| `[State] OnSlotPressed: slot=<s> press REFUSED: <spell\|shout\|power>=<id> not owned (<reason>)` | §2 refusal; reasons from data-model §1 |
| `[State] ShoutStart: slot=<s> form=<id> started after <x>s (caster=<state> spell=<id>)` | §3 latch |
| `[State] ShoutStart: slot=<s> form=<id> voice busy with spell=<id> -> not this slot's start` | §3, first pumped frame of the session |
| `[State] ShoutStart: slot=<s> form=<id> did not start in <x>s -> ForceExit` | §3 deadline |
| `[State] ForceExit: shout input released held=<x>s` | §4 |
