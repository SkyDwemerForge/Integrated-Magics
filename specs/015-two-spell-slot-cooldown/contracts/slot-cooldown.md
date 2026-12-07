# Contract: Slot cooldown for two-spell slots

Extends [spec 012's contract](../../012-spell-cooldowns/). Everything spec 012 defines for spell cooldowns is
unchanged: each released spell starts its own cooldown, which blocks that spell in every slot.

## 1. When a slot cooldown starts

| Condition (all must hold) | Value |
| --- | --- |
| Spell cooldowns patch | ON |
| The release | Counted by spec 012 for this slot (Cast and Bound at the cast, Concentration when its stream ends or is flushed at the hand's end) |
| The slot | A spell slot whose left and right spells are both set, different or the same (dual cast): the activation's spells (session IDs) while the session is on that slot, else the assignment at the release |
| The result `max(a, b) + 0.5 × min(a, b)` | > 0, with `a`, `b` the two spells' spec 012 cooldowns |
| The slot | Has no running slot cooldown |

Exactly one slot cooldown per activation: the first counted release starts it, a later release logs
`slot already running`.

## 2. What blocks a spell slot

A spell slot is blocked while **either** runs:

- its slot cooldown;
- the cooldown of a spell it holds now (spec 012).

The gate, the HUD ring, the end pulse and the popup all use the one that ends **last**. A blocked press is ignored
with no gear change and no session exit (spec 012 gate).

The ring shows the progress of that one cooldown (`1 − remaining / total` of the one that ends last). If another
cooldown becomes the one that ends last (for example a spell with a long cooldown of its own assigned during the slot
cooldown, quickstart case 4d), the ring switches to it and can jump. This is expected; the slot still unblocks
exactly when the last cooldown ends.

A shout or power slot is never blocked by a slot cooldown. The entry keeps counting down, and it blocks the slot
again if spells are assigned back before it ends.

## 3. What never changes a running slot cooldown

- Assigning other spells to the slot, removing one, or swapping the hands.
- A later release in the same activation.
- The spec 012 hand rule (Press and Hold): it still depends only on the released spell's own cooldown.

Only the countdown (not while the game is paused) and a clear (save load, new game, patch turned OFF) end it.

## 4. Diagnostic lines (`MAGIC_DEBUG_LOG`, `[Cooldown]` prefix)

New:

```text
[Cooldown] slot start: slot=<s> L=<0xFORMID> (<a>s) R=<0xFORMID> (<b>s) -> <t>s
[Cooldown] slot already running: slot=<s> remaining=<r>s
[Cooldown] slot=<s> spells changed -> slot cooldown kept remaining=<r>s/<t>s
[Cooldown] slot end: slot=<s> after <t>s
```

Changed:

```text
[Cooldown] slot=<s> press REFUSED: slot cooldown remaining=<r>s/<t>s      (new form, when the slot cooldown ends last)
[Cooldown] slot=<s> press REFUSED: spell=<0xFORMID> remaining=<r>s/<t>s   (unchanged form, when a spell ends last)
[Cooldown] cleared (<reason>): <n> cooldown(s), <m> slot cooldown(s), <w> stream watch(es) dropped
```

Unchanged and still expected: `release`, `start`, `none`, `already running`, `end`, the hand rule lines.
