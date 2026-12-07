# Quickstart: validating spell cooldowns

In-game validation guide for spec 012. There is no automated harness (Constitution VI). Validate on the **debug**
build (spec 010). Each case lists its steps, the expected result and the log lines to check. Contracts:
[cooldown-behavior.md](contracts/cooldown-behavior.md), [cooldown-file.md](contracts/cooldown-file.md).

## §0. Prerequisites

- **Builds**: `release`, then `debug` last, from the same checkout. Both with 0 warnings.
- **Where things are installed** (MO2):
  - **The DLL**: each build copies it to the MO2 mod folder, so the last build made is the one loaded.
  - **`IntegratedMagic.ini`**: written by "Apply changes"; the new keys appear there after the first apply.
  - **The cooldown file**: `SKSE\Plugins\IntegratedMagics\SpellCooldowns.txt` in the `Integrated Magic` mod, made by
    hand from `SpellCooldowns.example.txt` (§5).
- **Logs**: `IntegratedMagic.log` in `Documents\My Games\Skyrim Special Edition\SKSE`, emptied at each launch. Filter
  with `[Cooldown]`.
- **Spells** (console `help "<name>" 4` gives the ID, `player.addspell <ID>` adds it):
  - **Concentration, Novice**: Flames;
  - **Cast**: Firebolt (Apprentice), Fireball and Ice Spike (Adept), Incinerate (Expert);
  - **Bound weapon, Novice**: Bound Sword;
  - **Restoration, Novice, Concentration**: Healing;
  - a power (for example a racial power) and a shout;
  - **a two-handed ritual spell** (for example a Restoration ritual), for §8 step 6.
- **Slots**:
  - **Slot 1**: Fireball in the right hand;
  - **Slot 2**: Fireball in the left hand and Healing in the right;
  - **Slot 3**: Fireball in both hands (dual cast);
  - **Slot 4**: Flames;
  - **Slot 5**: Bound Sword;
  - **Slot 6**: Incinerate;
  - **Slot 7**: a shout;
  - **Slot 8**: a power.
- **Stopwatch**: the log timestamps, or a phone stopwatch, for the lengths.

## §1. Baseline, patch off (FR-001, SC-003, merge gate 3)

1. With "Spell cooldowns" off (the default), cast each of slots 1 to 8 three times in a row, in Hold, Press and
   Automatic for slots 1, 3 and 4.
   - **Expected**: every slot works as on `main`. No `[Cooldown]` line other than the file summary. No timer on any
     spell slot. The shout and the power show their usual cooldown in the HUD.
   - **The popup**: while the shout and the power are on cooldown, open the Magic Menu popup. Expected: as on `main`,
     with no cooldown fill on any slot, the shout and the power included (FR-001, FR-014).
   - **Dual cast** (slot 3, Automatic and Hold with auto-attack): both hands go DOWN together, a restart releases and
     presses both, and the spell fires as one dual cast (Principle IV).
2. Turn the patch on and set every table cell to 0 s (the defaults are not 0, spec.md Assumptions). Repeat step 1
   for slots 1 and 4.
   - **Expected**: no cooldown. `[Cooldown] none: ... secs=0 from=table Cast/Adept` (and `Concentration/Novice`).

## §2. One spell goes on cooldown (US1, FR-002, FR-007, FR-010, FR-011, SC-001, SC-002)

Setup: patch on, `Cast` / `Adept` = 10 s. Slot 1 in Automatic.

1. Cast slot 1.
   - **Expected**: Fireball fires; the slot's icon dims and refills from the bottom up over 10 s, then pulses.
   - **Log**: `release: hand=R spell=<Fireball> type=Cast slot=0`, then `start: ... secs=10 from=table Cast/Adept`,
     then `end: spell=<Fireball> after 10.0s`. The `release` line comes **after** `BeginCastRight` and around
     `MRh_SpellFire_Event`, not at the start of the charge (research R1). If it shows at the charge start, stop and
     switch to the fallback signal (R1).
2. Press slot 1 during the cooldown, 10 times (SC-001).
   - **Expected**: nothing happens: no equip, no draw, the hands keep what they hold. `slot=0 press REFUSED: ...
     remaining=<x>s/10.0s` each time.
3. Press slot 1 right after the pulse, 10 times over 10 cooldowns.
   - **Expected**: it activates on the first press each time.
4. Measure lengths of 5 s, 30 s and 120 s (SC-002).
   - **Expected**: each within 0.2 s of the value, from `start` to `end` in the log.
5. While slot 2 is active in Press mode (manual), press slot 1 while it is on cooldown.
   - **Expected**: refused; slot 2's session goes on.

## §3. The hand rule (FR-023, SC-009)

Setup: patch on, `Cast` / `Adept` = 10 s.

1. **Hold, no auto-attack** (slot 1): hold the hotkey and cast Fireball manually with the attack button, then try to
   cast again while still holding the hotkey. 5 tries.
   - **Expected**: one cast; the previous gear comes back right after it while the hotkey is still held.
   - **Log**: `hand=R mode=Hold released with cooldown -> finish + finalize`.
2. **Hold with auto-attack** (slot 1): hold the hotkey, release it.
   - **Expected**: one cast at the release, as today. No `released with cooldown` line (the hand ends by `CastStop`).
3. **Press, manual** (slot 1): press, cast manually, try to cast again.
   - **Expected**: one cast, then the gear comes back without a second press. `mode=Press released with cooldown`.
4. **Press with auto-attack** (slot 1): press once.
   - **Expected**: the auto-cast fires, then the gear comes back without a second press.
5. **Automatic** (slot 1): press once.
   - **Expected**: as today (one cast, gear back). No `released with cooldown` line.
6. With `Cast` / `Adept` = 0 s, repeat steps 1 and 3.
   - **Expected**: as on `main`: several manual casts per activation.
7. **Press with auto-attack and Skip Channeling** (slot 1, `Cast` / `Adept` = 10 s, "Skip channeling" on): note the
   magicka, press once, note the magicka after the cast. 5 tries.
   - **Expected**: the auto-cast fires once, then the gear comes back without a second press. The magicka spent equals
     Fireball's vanilla cost, as with the cooldown patch off (spec 002).
   - **Log**: either `hand=R charge skipped -> hand rule after the fire` then `SkipChanneling: fired ... owed=<x>` and
     `released with cooldown -> finish + finalize (after fire)`, or the fire before the release and the plain
     `released with cooldown` line. Never a `released with cooldown` line before `SkipChanneling: fired` while `owed`
     is above 0.

## §4. The table (US2, FR-004, FR-005, FR-006, SC-006, SC-008)

1. Open Patches. Fill all 15 cells with different values (for example `Concentration` 0, `Cast` 2/5/8/20/30, `Bound`
   0/0/0/0/0) and time it.
   - **Expected**: under 2 minutes (SC-008). With the patch off the table is greyed out and cannot be edited.
2. Type `7.3` in a cell, then `-5`, then `900`.
   - **Expected**: 7.5, then 0, then 600.
3. Apply, then cast Flames (slot 4), Firebolt, Fireball (slot 1) and Incinerate (slot 6).
   - **Expected**: Flames no cooldown, Firebolt 5 s (`Cast/Apprentice`), Fireball 8 s (`Cast/Adept`), Incinerate 20 s
     (`Cast/Expert`). The `from=` of each `start` line names that cell.
4. While Fireball is on cooldown, change `Cast` / `Adept` to 15 s and apply.
   - **Expected**: the running cooldown keeps 8 s; the next Fireball cast gets 15 s.
5. Restart the game 3 times (SC-006).
   - **Expected**: the values are still there; `IntegratedMagic.ini` has `[SpellCooldowns]` with the 15 keys and
     `SpellCooldownsPatch = true`.

## §5. The file (US3, FR-019 to FR-022, SC-010)

1. A fresh install: no `SpellCooldowns.txt`.
   - **Expected**: `[Cooldown] file: none at ...` (debug) and no warning.
2. Copy the example to `SpellCooldowns.txt` without editing it.
   - **Expected**: `file: 0 spell cooldown(s) loaded, 0 line(s) skipped`.
3. Add 10 lines: 7 good ones (Fireball = 20, Flames = 3 with `__` as separator, one ID with `0x`, one light-plugin
   spell if available, a value of 700, a duplicate of the Fireball line with 25, and one more vanilla spell) and 3
   bad ones (no `=`, a plugin that is not loaded, the ID of a power).
   - **Expected**: one summary line with the loaded and skipped counts, 3 `skipped` warnings with their line numbers,
     one `out of range -> 600` warning and one `repeated ... last value kept` warning (SC-010).
4. Cast Fireball and Ice Spike (Cast / Adept, not in the file), with `Cast` / `Adept` = 8 s.
   - **Expected**: Fireball 25 s (`from=file`), Ice Spike 8 s.
5. Add `Skyrim.esm|<Fireball> = 0` as the last line and restart.
   - **Expected**: Fireball never goes on cooldown, whatever the table says.
6. Change the load order (move a plugin above the one of a listed mod spell) and restart.
   - **Expected**: the entry still applies to the same spell.

## §6. A slot with two spells (US4, FR-009, FR-012, SC-004)

Setup: the file or the table gives Fireball 20 s and Healing 5 s. Slot 2 in Press with auto-attack.

1. Cast slot 2 (both hands release).
   - **Expected**: two `start` lines (20 s and 5 s). Slot 2 is blocked for 20 s; its fill runs over 20 s.
2. Put Healing alone in another slot and watch it.
   - **Expected**: it unblocks after 5 s, while slot 2 stays blocked until 20 s (within 0.2 s).
3. Cast only one hand of slot 2 (Press manual: cast the right hand only, then press the slot again).
   - **Expected**: only that spell goes on cooldown; slot 2 is still blocked until it ends.
4. **Dual cast** (slot 3, Fireball in both hands, Automatic and Press with auto-attack).
   - **Expected**: one dual cast (both hands go DOWN together), one `start` line, then `already running` for the
     second hand (or no second line). Principle IV: a restart releases and presses both hands.

## §7. The same spell in two slots (US5, FR-008)

1. Put Fireball in slots 1 and 6. Cast slot 1.
   - **Expected**: slot 6 shows the same timer and refuses a press.
2. While it runs, assign Fireball to an empty spell slot in the popup.
   - **Expected**: that slot shows the remaining time at once.

## §8. Casts that fail (FR-011, SC-007)

Setup: `Cast` / `Adept` = 10 s. 5 tries per cause.

1. **Released early**: slot 1 in Hold with auto-attack, release the hotkey before the charge completes.
2. **Interrupted**: get staggered during the charge (Automatic).
3. **Not enough magicka**: drain magicka below Fireball's cost and press slot 1.
   - **Expected** for all three: no `start` line, no timer.
4. **Concentration**: cast Flames (slot 4, `Concentration` / `Novice` = 5 s) in Hold with auto-attack for 2 s, then
   release.
   - **Expected**: `stream start` at the beginning, then at the release either `stream end` or `stream flushed (hand
     ended)` (whichever comes first, `CastStop` or the caster poll), then `start: ... secs=5`. The timer starts when
     the flames stop, not when they start.
   - **Record**: the `caster=<state>` value of the `stream end` lines (here and in Press manual). It confirms or
     corrects the `kCasting` hypothesis of research R2. A `stream end` while the flames still run means the test is
     wrong.
5. **Stream still running at the hand's end**: cast Flames in Hold without auto-attack, keep the attack button held,
   release the hotkey.
   - **Expected**: `stream flushed: hand=R ... (hand ended)` and `start` at the hotkey release; the restore then stops
     the flames. No later `stream end` line, and the next session starts with no watch (no `stream` line until a new
     cast).
6. **A two-handed ritual spell**: assign it to a slot, cast it (Automatic, then Press manual), with a table value
   above 0 for its type and level.
   - **Expected**: one cooldown, the slot blocked until it ends, the gear back after the cast.
   - **Record**: the `hand=` of the `release` (or `stream`) line, which tells which hand the game reports for it. If
     the line says `release ignored ... not the slot spell`, the attribution misses two-handed spells: stop and fix
     `AttributeRelease` before sign-off.

## §9. Pause, load and the patch toggle (FR-013)

1. Start a 30 s cooldown, open the Magic Menu for 20 s, close it.
   - **Expected**: the timer did not move while the menu was open.
2. Start a cooldown, then load a save.
   - **Expected**: `cleared (load): 1 cooldown(s)`; every slot is free.
3. Start a cooldown, turn the patch off (no need to apply).
   - **Expected**: `cleared (patch off)`; the timer disappears; the slot works.
4. Turn the patch back on.
   - **Expected**: no spell is on cooldown.

## §10. The look (FR-010, FR-014, SC-005)

1. Screenshot a shout cooldown and a spell cooldown side by side in the HUD.
   - **Expected**: the same look (dimmed icon refilled from the bottom up, pulse at the end).
2. Open the popup while both run, with the patch on.
   - **Expected**: both show their timer there too (research R9: with the patch on, shouts and powers show it in the
     popup as well). With the patch off, see §1 step 1.
3. A spell slot that is on cooldown and too expensive.
   - **Expected**: the cracked overlay and the fill both show.
4. The shout and the power (slots 7 and 8) in the HUD.
   - **Expected**: unchanged from `main` (length, look, pulse).

## §11. Sign-off

- [ ] §1 to §10 pass on the debug build, and the log has been reviewed.
- [ ] `release` and `debug` presets build with 0 warnings.
- [ ] `.claude/CLAUDE.md` updated (FR-018).
