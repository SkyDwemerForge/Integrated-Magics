# Data Model: A slot with a shout, power or spell the character does not have no longer gets stuck

No persisted data and no configuration. Everything below lives in memory, on the main thread.

## 1. Ownership result (`Shared/KnownForms`)

`PlayerCanUseShout` and `PlayerHasSpell` return a verdict and, for the log, a reason:

| Reason | Meaning |
| --- | --- |
| `owned` | the character has the form and can use it |
| `not known` | not in the actor's spells or shouts, nor in its base's or race's lists (R2, R3) |
| `no first word` | a shout with no word in its first variation (R3) |
| `word not learned` | the first word is not learned (`kKnown` unset) |
| `word not unlocked` | the first word is learned but not unlocked (`kUnlocked` unset) |

## 2. `SlotOwnership` (`Domain/SlotOwnership.h`)

| Field | Type | Meaning |
| --- | --- | --- |
| `assigned` | `bool` | the slot has at least one form that resolves (a shout or power, or a spell in a hand) |
| `owned` | `bool` | every assigned form is owned (spec Q1); `true` when `assigned` is false |
| `missingID` | `RE::FormID` | the first form not owned (0 when owned) |
| `kind` | `shout \| power \| spell` | the missing form's kind, for the log |
| `reason` | reason of §1 | why it is not owned |

Rules:

- **Shout slot**: the form in the slot is a `TESShout` (→ `PlayerCanUseShout`) or a power `SpellItem`
  (→ `PlayerHasSpell`).
- **Spell slot**: right then left; a slot with the same spell in both hands checks it once. A two-handed spell (left
  entry only) is one form.
- A form ID that no longer resolves is not "assigned"; `PrepareSlotEntry` keeps refusing that case as today.

## 3. `ShoutState` (two new fields)

| Field | Type | Default | Set | Reset |
| --- | --- | --- | --- | --- |
| `started` | `bool` | `false` | `PumpAutomatic` when `IsVoiceStarted` holds; `OnShoutStop` | `ShoutState::Reset()`; `PrepareSlotEntry` (shout branch) |
| `startWaitSecs` | `float` | `0` | `PumpAutomatic`: `+= dt` while `!started && !finished` | the same |

Constant: `MagicState::kMaxShoutStartSecs = 1.5f`, next to `kMaxActiveTimeoutSecs`.

### Shout slot lifecycle with the deadline

```text
press ──(not owned)──────────────────────────────► refused, nothing changes
  │
  └─(owned) PrepareSlotEntry: started=false, startWaitSecs=0
        │
        ├─ voice caster out of kNone casting this form ───► started=true ─► ends as before (mode rules, shoutStop)
        ├─ shoutStop ──────────────────────────────────────► started=true, ends as before
        ├─ mode ends it first (Press second press, Automatic power 0.2 s, Hold power release) ─► as before
        └─ startWaitSecs ≥ 1.5 s (unpaused) ───────────────► release shout input, finished=true, ForceExit (restore)
```

## 4. `SlotView::owned` (`UI/HudView.h`)

| Field | Type | Default | Filled by |
| --- | --- | --- | --- |
| `owned` | `bool` | `true` | `HudController`, from `ComputeSlotOwnership(i).owned` |

`SlotDrawer`: `castable = sv.owned && (!sv.hasSpells || sv.canCast)`.

## 5. `ForceExit` result

`StateExitResult::shout` (existing field) is now filled by `ForceExit` when `_shout.held`, with the held time
(`heldSecs`, or 0.1 s when 0), and `_shout.held` / `heldSecs` are cleared. `HandleForceExitResult` dispatches it as
`DispatchShout(0.0f, heldSecs)` before the restore.
