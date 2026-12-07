# Quickstart: validating separate shout cooldowns

In-game validation guide for spec 013. There is no automated harness (Constitution VI). Validate on the **debug**
build (spec 010). Each case lists its steps, the expected result and the log lines to check. Contract:
[shout-cooldown-behavior.md](contracts/shout-cooldown-behavior.md).

## §0. Prerequisites

- **Builds**: `release`, then `debug` last, from the same checkout. Both with 0 warnings.
- **The DLL**: each build copies it to the MO2 mod folder, so the last build made is the one loaded.
- **Logs**: `IntegratedMagic.log` in `Documents\My Games\Skyrim Special Edition\SKSE`, emptied at each launch. Filter
  with `[Cooldown]`.
- **Shouts**: unlock every word of Unrelenting Force, Fire Breath and Become Ethereal (console `player.teachword`
  and `player.unlockword`, or `psb`), and Slow Time for §4.3.
- **A Shout Recovery item**: the Amulet of Talos (console `help "Amulet of Talos" 4`, `player.additem <ID> 1`).
- **A power**: a racial greater power, and a lesser power if the race has one.
- **Slots**:
  - **Slot 1**: Unrelenting Force;
  - **Slot 2**: Fire Breath;
  - **Slot 3**: Become Ethereal;
  - **Slot 4**: Unrelenting Force again (shared cooldown);
  - **Slot 5**: the greater power;
  - **Slot 6**: Fireball (a spell slot, for the spell cooldown checks).
- **Modes**: each shout slot is tested in Hold, Press and Automatic where a case says so (the `H` / `P` / `A`
  controls in the popup).
- **Stopwatch**: the log timestamps.
- **No other per-shout cooldown mod** installed, except in §8.
- **The runtime** (FR-017): record the game version the run used (SE 1.5.97 or AE 1.6.x) in the implementation log.
  The fields used (`HighProcessData::voiceRecoveryTime`, `currentShout`) have one layout in CommonLib for both, so one
  runtime is validated in game and the other is covered by the shared DLL build.

## §1. Baseline, patch off (FR-001, SC-005, merge gate 3)

1. With "Separate shout cooldowns" off (the default), use slot 1, then press slot 2 at once. Do it in Hold, Press and
   Automatic.
   - **Expected**: as on `main`. The game's single timer blocks Fire Breath until Unrelenting Force's recovery ends.
     In Hold and Automatic, the plugin exits early: `[State] OnSlotPressed: shout on cooldown -> early exit`.
   - **Log**: no `[Cooldown] shout` line and no `voice timer` line.
2. Use slot 5 (the greater power), then a shout.
   - **Expected**: the power's slot timer is as on `main`, and the shout behaves as on `main`.
3. Use the game's shout key with Unrelenting Force equipped, then switch to Fire Breath in the favorites menu and
   press the shout key.
   - **Expected**: refused, as in vanilla.
4. **Dual cast, unchanged** (Principle IV, regression only: the cast pipeline is not touched): slot 6 set to Fireball
   in both hands in Automatic.
   - **Expected**: both hands go DOWN together and the spell fires as one dual cast.

## §2. One shout does not block another (US1, FR-002, FR-005, FR-006, SC-001, SC-002)

Setup: turn the patch on, "Apply changes", close the menu.

1. Use slot 1 (3 words), then press slot 2 at once. Repeat in Hold, Press and Automatic, 10 times per mode.
   - **Expected**: Fire Breath is shouted each time.
   - **Log**: `shout start: shout=<UF> words=3 total=<t>s source=currentShout`, then
     `voice timer: plugin equip voice=<FB> -> 0.0s`, then `shout start: shout=<FB> ...`.
2. Press slot 1 during Unrelenting Force's cooldown, 10 times per mode.
   - **Expected**: nothing happens: no equip, the voice slot keeps what it holds.
   - **Log**: `shout slot=0 press REFUSED: shout=<UF> remaining=<r>s/<t>s`.
3. Press slot 1 right after its HUD timer ends, 10 times.
   - **Expected**: it is shouted on the first press.
4. During a Press session on slot 2, press slot 2 again.
   - **Expected**: the Press toggle still ends the session (the active slot is never refused).

## §3. The game's own shout key (US4, FR-002)

1. Use slot 1. In the favorites menu, equip Fire Breath; press the game's shout key.
   - **Expected**: Fire Breath is shouted.
   - **Log**: `voice timer: voice=<FB> -> 0.0s (shout)`.
2. Equip Unrelenting Force again and press the shout key during its cooldown.
   - **Expected**: refused with the game's own sound.
3. Use Unrelenting Force with the shout key, then press slot 2.
   - **Expected**: Fire Breath is shouted. Slots 1 and 4 show Unrelenting Force's timer.
4. **Same-frame check** (research R1): bind Fire Breath to a favorites number key. While Unrelenting Force is on
   cooldown, press the number key and the shout key as close together as possible, 10 times.
   - **Expected**: Fire Breath is shouted, or the shout key is pressed one frame early and nothing happens. Unrelenting
     Force is never shouted during its cooldown.
   - **If it is shouted**: move to the equip hook fallback (R1).

## §4. Lengths (US2, FR-003, FR-011, SC-003)

1. Use Unrelenting Force with 1, 2 and 3 words (from slot 1, holding Hold for longer). Compare each slot timer length
   with the same use on the patch-off baseline (§1).
   - **Expected**: within 0.2 s. The `shout start` total matches the vanilla length.
2. Wear the Amulet of Talos and repeat step 1.
   - **Expected**: shorter lengths, equal to the vanilla ones with the amulet.
3. Shout Slow Time, then Unrelenting Force, and time Unrelenting Force's cooldown while Slow Time runs. Repeat with
   the patch off.
   - **Expected**: within 0.2 s of the patch-off length.
   - **If not**: change the clock per research R3.
4. Open the Magic Menu during a cooldown for 10 s.
   - **Expected**: the remaining time did not move while the menu was open.

## §5. HUD and popup (US3, FR-007, FR-008, SC-004)

1. Use slots 1, 2 and 3 one after the other.
   - **Expected**: three slots fill independently, each over its own length, and each pulses when it ends. Slot 4
     (Unrelenting Force again) shows the same timer as slot 1 and is blocked.
2. While Fire Breath is on cooldown, assign it to an empty slot in the popup.
   - **Expected**: the new slot shows the remaining time at once.
3. **The game's meter**: switch the voice slot between a shout on cooldown and a ready one.
   - **Expected**: the meter shows the equipped shout's time. A wrong or full meter is recorded here as a known limit
     (research R9).
4. Open the Magic Menu popup while two shouts and the greater power are on cooldown, with the spell cooldown patch off.
   - **Expected**: both shout slots show their timers. The power slot (slot 5) shows no cooldown in the popup, as on
     `main` (FR-008, FR-010).

## §6. Load, new game, toggles (FR-011, FR-012)

1. Use Unrelenting Force, save at once, then load that save.
   - **Expected**: one of the two:
     - `shout seeded (load): shout=<UF> remaining=<r>s ...` if the game kept its timer;
     - `shout seed: nothing (timer=0.0s ...)` if it did not.
   - **Record which**: it answers research R7.
2. Use two shouts, then load any save.
   - **Expected**: `shout cooldowns cleared (load): 2`. No slot stays blocked longer than the seeded one.
3. Use slots 1 and 2, then turn the patch off and "Apply changes".
   - **Expected**: `patch off -> voice timer=<s>s (game-equivalent)`, where `<s>` is Fire Breath's remaining time (the
     last shout). Every shout is then blocked by the single timer until it ends, and never longer than the longest
     cooldown that was running.
4. With the patch off, use Unrelenting Force, then turn the patch on.
   - **Expected**: `shout seeded (patch on): shout=<UF> ... source=currentShout`. Fire Breath is usable at once;
     Unrelenting Force is blocked until its time ends.
5. With the patch off, use Unrelenting Force, equip Fire Breath in the favorites menu, then turn the patch on.
   - **Expected**: `shout seeded (patch on): shout=<UF> ...`, not Fire Breath. Fire Breath is shouted with the shout key
     at once; Unrelenting Force (slot 1) is blocked until its time ends.

## §7. Powers and others (FR-010, FR-013, SC-006)

1. With the patch on, use the greater power from slot 5, then slot 1.
   - **Expected**: both work. The power's slot timer is as in §1.2. No `shout start` for the power.
2. Use a shout, then the greater power.
   - **Expected**: the power works as on `main`.
3. Use the lesser power 3 times in a row.
   - **Expected**: as on `main`.
4. Equip the greater power in the favorites menu and use it with the game's shout key (not the slot).
   - **Expected**: slot 5 shows the power's timer as on `main` (research R6: the tracker's power path is kept while the
     patch is on). No `shout start` line.
5. Fight a dragon, or an NPC who shouts.
   - **Expected**: their shouts are paced as in vanilla.
6. With the spell cooldown patch on as well, cast Fireball from slot 6 and use slot 1.
   - **Expected**: each follows its own feature.

## §8. Conflicting mod (FR-004)

Precondition (merge gate, research R8): the DLL names of TISC and Individual Shout Cooldown Remake are in the list
(task T002). Run step 1 with each of them.

1. Install one of the per-shout cooldown mods (TISC or Individual Shout Cooldown Remake), with the INI flag on.
   - **Expected**: `[Cooldown] separate shout cooldowns disabled: <dll> detected` (also in the release build). The
     toggle is greyed out with the warning line. No `voice timer` line. Shout slots behave as with the patch off.
   - **Record**: the DLL name, to confirm the list in research R8.
2. Remove the mod.
   - **Expected**: the feature works again with the flag still on.

## §9. Cancelled shouts (FR-009, SC-007)

1. In Hold mode, release slot 1 before the first word comes out, 5 times.
   - **Expected**: no `shout start`, no timer, and the slot activates again at once.
2. Get staggered while starting a shout, 5 times.
   - **Expected**: same, unless the game counted the shout (then its normal cooldown shows).
