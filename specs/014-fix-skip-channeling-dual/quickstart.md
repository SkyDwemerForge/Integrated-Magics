# Quickstart: validating Skip Channeling in dual cast

In-game validation guide for spec 014. There is no automated harness (Constitution VI). Validate on the **debug**
build (spec 010). Each case lists its steps, the expected result and the log lines to check. Contract:
[skip-channeling-dual.md](contracts/skip-channeling-dual.md).

## §0. Prerequisites

- **Builds**: `release`, then `debug` last, from the same checkout. Both with 0 warnings.
- **The DLL**: each build copies it to the MO2 mod folder, so the last build made is the one loaded.
- **Logs**: `IntegratedMagic.log` in `C:\Users\igora\OneDrive\Documentos\My Games\Skyrim Special Edition\SKSE`,
  emptied at each launch. Filter with `SkipChanneling`, `Casting (state=`, `OnSpellFired`, `DrainMagicka`.
- **Perks**: Destruction Dual Casting (`0x000153CF`) and Conjuration Dual Casting (`0x000153CE`), with console
  `player.addperk`.
- **Spells**: Fireball, Icy Spear, Bound Sword, Flames (Concentration), Firebolt.
- **Magicka**: enough for several Fireball dual casts (about 330 each).
- **Slots** (auto-attack ON for both hands of every dual slot, which the plugin requires to treat it as a dual cast):
  - **Slot 1**: Fireball in both hands, Automatic;
  - **Slot 2**: Fireball in both hands, Press with auto-attack;
  - **Slot 3**: Bound Sword in both hands, Automatic;
  - **Slot 4**: Fireball right hand only, Automatic (single-hand reference);
  - **Slot 5**: Fireball right + Firebolt left, Automatic (two spells);
  - **Slot 6**: Flames in both hands, Automatic (Concentration);
  - **Slot 7**: Fireball in both hands, Hold with auto-attack.
- **Stopwatch**: the log timestamps, from `OnSlotPressed` to `SpellFire_Event`.

## §1. Gate G1: which caster charges, and its flag (research R2)

1. Patch ON. Weapons sheathed. Press slot 1.
2. **Check in the log**:
   - one `SkipChanneling: applied dual hand=<H> (one caster) ... flags=0x.. partnerState=0`, with bit `0x1`
     (`kDualCasting`) set in `flags`;
   - `partnerState=0` (the other caster idle);
   - the hand of the `SpellFire_Event` (`MLh_` = L, `MRh_` = R). Record whether it is `H` or the partner. Either one
     must be followed by `fired ... owed=<o>` with `o > 0` (research R3).
3. Repeat once with weapons drawn, and once with slot 3 (Bound Sword) to confirm the same caster and flag for a
   bound weapon. The plugin always presses the left hand first, so the hand order cannot be reversed (research R2).
4. **If `flags` lacks `0x1`**: the log shows `not applied dual ... reason=no dual flag partnerState=0 flags=0x..`.
   Apply the R2 fallback (partner idle in the decision frame, 2 frames after `Casting`) and run §1 again.

## §2. Gate G2: magicka parity (research R3, SC-004)

1. Patch OFF. Note magicka just before pressing slot 1 and after the cast (use the HUD or console
   `player.getav magicka`, and wait for no regen: run the two reads within 1 s, or set `player.setav magickarate 0`).
2. Patch ON, the same. Check `applied dual ... cost=<c> mult=2.80 casterCost=<k> owed=<o>`, then
   `fired ... owed=<o>` and `[Action] DrainMagicka: owed=<o>`.
3. **Expected**: the ON cost is within 1 point of the OFF cost.
4. **If it fails**: compare `casterCost` with `cost × mult`, apply the R3 fallback and run §2 again.
5. Repeat for slot 3 (Bound Sword).

## §3. Dual cast fires instantly (User Story 1, SC-001, SC-002, SC-003)

1. Patch ON. Press slot 1 10 times and slot 2 10 times (slot 2: the second press ends the session). Alternate
   sheathed and drawn.
2. **Expected for each**:
   - the dual cast fires at most 0.3 s after the cast starts, from `PumpCastPhase: hand=<H> StartRequested →
     Casting` to `MLh_SpellFire_Event` or `MRh_SpellFire_Event` (single hand: about 0.22 s; dual today: about
     0.72 s). The time from `OnSlotPressed` to `Casting` is not counted;
   - no held charging pose: at most the first frames of the cast start;
   - one dual-cast projectile (the large dual Fireball), never two single ones;
   - the session ends and restores normally, with no `TIMEOUT` and no `cast did not start ... -> ForceExit`.
3. **Log**: one `applied dual` line per press, then one `OnSpellFired ... isDual=true`.

## §4. Dual-cast bound weapon (User Story 2)

1. Patch ON. Press slot 3.
2. **Expected**: no held charging pose, the weapon-appearing visual plays, the weapon is summoned once, and there are
   no repeated `spurious → UP` lines and no restart loop.
3. **Log**: one `applied dual hand=<H> (one caster)` with the same `H`, `0x1` flag and `partnerState=0` as §1, or
   `applied dual L+R` if both casters charged.

## §5. Constitution IV regression (dual-cast sync)

Use slot 1, patch ON, weapons **drawn** with a shield in the left hand and Skip Equip Animation OFF, which forces at
least one restart (spec 007).

1. **Both hands go DOWN together**: every `OnFrame: start Left` has an `OnFrame: start Right` with the same
   timestamp.
2. **A restart releases and presses both hands**: every `→ UP (DOWN next frame)` for one hand has a matching
   release of the other in the same frame (`dual-cast sync` lines), then both `deferred restart → DOWN` in the next
   frame.
3. **One dual cast**: one `SpellFire_Event`, one `OnSpellFired ... isDual=true`, and `FinishHand` for both hands in
   the same timestamp.

## §6. Failure after the skip (FR-005)

1. Patch ON. Lower magicka to just above the dual Fireball cost (`player.setav magicka <n>`).
2. Press slot 1 and get staggered during the cast if possible (an enemy power attack), or open a menu right after
   the press.
3. **Expected**: if the cast is interrupted after the skip, the log shows `interrupted after skip ... -> finish (no
   retry)`, both hands finish, gear is restored, and no `DrainMagicka` follows.

## §7. Spell cooldowns ON (spec 012)

1. Patches Skip Channeling and Spell cooldowns ON. Press slot 2 (Press mode).
2. **Expected**: `[Cooldown] hand=<..> charge skipped -> hand rule after the fire`, then `DrainMagicka`, then the
   hand rule `... (dual) (after fire)`. One cooldown start for Fireball.

## §8. Unchanged cases (User Story 3, FR-007, FR-008)

| Case | Steps | Expected |
| --- | --- | --- |
| Patch OFF baseline | Patch OFF, slots 1, 2 and 3 | Same as the 2026-12-07 log: full charge (about 0.9–1.1 s), one dual cast, no `SkipChanneling` line |
| Single hand | Patch ON, slot 4 | `applied hand=R`, fires about 0.22 s after `Casting`, as today |
| Two spells | Patch ON, slot 5 | Each hand per its own spell. No `applied dual` line |
| Concentration | Patch ON, slot 6 | `skipped ... reason=type=Concentration`. Behavior as today |
| Hold | Patch ON, slot 7 | Behavior as today. No `applied` line |
| No perk | `player.removeperk 000153CF`, patch ON, slot 1 | The plugin does not treat the slot as a dual cast (`isDualCasting=false`). Behavior as today |

**Not testable in game**: a dual cast where both casters charge (spec edge case "Both hands do start charging"). It
cannot be provoked on purpose. It follows spec 002's pairing (`applied dual L+R`), which the fix leaves unchanged. Its
coverage is the code review in T015, and §1 shows `applied dual L+R` if it ever happens.

## §9. Close-out

- All the cases above pass on the debug build, and the log was reviewed.
- Then build `release` last to play or publish.
