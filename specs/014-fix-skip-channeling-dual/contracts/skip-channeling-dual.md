# Contract: Skip Channeling in dual cast

Supersedes the dual-cast parts of [spec 002's contract](../../002-fix-skip-channeling-bound/contracts/skip-channeling.md)
(§1 "Dual cast", the dual line of §2 "Magicka", and the dual line of §4). Everything else in that contract is
unchanged: the per-hand applicability conditions, the single-hand path, the failure handling and the tooltip.

## 1. Applicability in dual cast

A hand is **eligible** when it meets spec 002 §1: patch ON, `autoActive`, phase `Casting`, caster in `kUnk02`, spell
type `Cast` or `Bound` with charge time > 0, and `chargeSkipped == false`.

When `_session.isDualCasting`, the skip is decided once per attempt, while neither hand has `chargeSkipped`:

| Case | Action |
| --- | --- |
| Both hands eligible in the same frame (two casters charging) | Force both, same frame (unchanged) |
| One hand eligible, partner caster `kNone`, eligible caster has `kDualCasting` (one caster charging the dual cast) | Force that hand only |
| One hand eligible, partner caster neither idle nor eligible | Force nothing this frame |

A dual cast is never forced on one of two charging casters (Constitution IV). Gate G1 can replace the `kDualCasting`
condition with "partner idle in the decision frame, and at least 2 frames since the hand reached `Casting`"
(research R2).

## 2. Magicka

| Case | Owed (charged after the fire, by `OnSpellFired`) |
| --- | --- |
| Two casters | Each hand: skipped part of `cost × multiplier × 0.5` (unchanged) |
| One caster | Forced hand: skipped part of `cost × multiplier`. Partner: 0 |

"Skipped part" is `SkippedChargeCost(caster, chargeTime, total)` = `total × clamp(castingTimer − frame, 0,
chargeTime) / chargeTime`. The total per dual cast must match the patch OFF within 1 point (SC-004, gate G2). Nothing
is drained during the charge, and nothing is drained on a failed attempt.

**Who pays**: the first fire event of the dual cast pays the owed amounts of both hands when **either** dual hand has
`chargeSkipped`. Whether the event is `MLh_` or `MRh_` does not matter (research R3).

## 3. Unchanged guarantees

- With the patch OFF, no dual-cast code path changes.
- DOWN, restart and release of both hands are unchanged. The forced caster's charge only completes earlier.
- An interruption after the skip finishes both hands with no retry.
- The spell cooldown hand rule waits for the fire whenever either dual hand still owes the skip cost.

## 4. Diagnostic lines (`MAGIC_DEBUG_LOG`)

New:

```text
[FLOW] SkipChanneling: applied dual hand=<L|R> (one caster) spell=<0xFORMID> '<name>' chargeTime=<s> castingTimer=<s> cost=<n> mult=<x> casterCost=<n> flags=<0xHEX> partnerState=<n> owed=<n> magicka=<n>
[FLOW] SkipChanneling: not applied dual hand=<L|R> spell=<0xFORMID> reason=<partner busy|no dual flag|never eligible> partnerState=<n> flags=<0xHEX>
```

- `applied dual ... (one caster)` is written once, when the skip is forced.
- `not applied dual` is written when a dual-cast hand's charge completes naturally while the patch is ON and the
  spell type qualifies. A charge completes once per attempt, so the line is written once.
- `partnerState` and `flags` are always written. They are read when the charge completes, not at the decision.
- The reason is the first that holds:
  - `partner busy`: the partner caster is not idle;
  - `no dual flag`: the hand's caster lacks `kDualCasting`;
  - `never eligible`: the partner is idle and the flag is set, but the hand never met §1 in `kUnk02` during
    `Casting`, for example after a restart confirmed `Casting` with the caster already past `kUnk02`.
- An attempt interrupted before its charge completes, with no skip, writes neither line (spec SC-006).

Unchanged and still expected in a dual cast: `applied dual L+R ...` (two casters),
`fired hand=<L|R> magicka=<n> owed=<n>`, `[Action] ForceChargeComplete: hand=<..>`,
`[Action] DrainMagicka: owed=...`, and `interrupted after skip ... -> finish (no retry)`.
