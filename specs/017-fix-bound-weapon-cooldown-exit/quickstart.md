# Quickstart: validating bound weapons with spell cooldowns

In-game acceptance suite for spec 017 (Constitution VI). Run it on the **debug** build. The log is
`Documents\My Games\Skyrim Special Edition\SKSE\IntegratedMagic.log` (under OneDrive on this machine). The log lines
are in [contracts/hand-rule.md §3](contracts/hand-rule.md#3-diagnostic-lines).

## 0. Setup

1. Build `release`, then `debug` last, so the debug DLL is the installed one (in MO2, the `IntegratedMagic` mod enabled
   above `Integrated Magic`).
2. A character with **Bound Sword**, **Bound Bow**, **Firebolt** and **Flames**, enough magicka, and a one-handed weapon
   and a shield equipped before each test (the gear the restore must bring back). Vanilla bound weapons last 120 s.
3. SKSE menu → Patches: **Spell cooldowns ON**; Skip Channeling OFF unless a step says otherwise. Note the Bound row of
   the cooldown table (default 30 s Novice to 44 s Master). To repeat runs faster, set the Bound row to a few seconds
   and restore it at the end.
4. Slots:

   | Slot | Left | Right | Mode (per spell) |
   | --- | --- | --- | --- |
   | A | — | Bound Sword | Press, no auto-attack (the default) |
   | B | Bound Sword | Bound Sword | Press (dual cast) |
   | C | Firebolt | Bound Sword | Press |
   | D | — | Firebolt | Press |
   | E | — | Bound Bow | Press |

## 1. Press keeps the weapon (US1, SC-001, SC-003, SC-007)

1. Press slot A's hotkey; cast with the attack button if the mode needs it. The sword is summoned in the right hand.
2. Log: `[Cooldown] start: spell=<Bound Sword> ... from=table Bound/<level>`, then `[Cooldown] hand=R mode=Press
   spell=<Bound Sword> bound weapon -> hand rule skipped (weapon stays)`. No `released with cooldown -> finish +
   finalize` line.
3. The sword stays in the hand. Attack with it: the swings reach the game, no `HandGate:` cancel line (US1 scenario 8).
   The HUD shows slot A's cooldown ring counting down from the summon.
4. Keep it for **60 s** (SC-007). Around 30 s: `[State] PumpAutomatic: TIMEOUT skipped, bound weapon in hand slot=<A>
   -> timer restarted`, and again around 60 s; no `TIMEOUT -> ForceExit`. The sword and the slot are still there.
5. Press A again: the slot ends, the weapon and shield come back, the sword is gone.
6. Press A again while the ring runs: refused (`[Cooldown] slot=<A> press REFUSED: spell=...`), no gear change.
7. Repeat steps 1, 2 and 5 ten times (SC-001: 10 of 10); once, end the slot about 10 s after the summon and check the
   ring shows about the cooldown minus 10 s (within 1 s, SC-003).

## 1b. The weapon's duration ends (US1 scenario 7, SC-008)

1. Press A and keep the sword until the game dismisses it (120 s for vanilla Bound Sword). For the second and third
   runs, the console command `player.dispelallspells` dismisses it at once.
2. Log: `[EquipSink] bound weapon <id> of the active slot unequipped -> dismissal check`, then
   `[State] OnBoundWeaponDismissed: weapon=<id> hand=R -> finish + finalize`, `TryFinalizeExit`, `ExitAllNow`.
3. The weapon and shield are back within 1 s. 3 of 3 runs (SC-008).
4. If no `[EquipSink] bound weapon ...` line appears, note it: the timeout must then end the slot within 30 s
   (`TIMEOUT -> ForceExit`), and research R10 needs another signal.

## 2. Press with auto-attack, Skip Channeling on and off (US1 scenario 5)

1. Wait for A's cooldown to end. Set Bound Sword to Press **with** auto-attack.
2. Skip Channeling OFF: press A. The sword is summoned and stays; the bound weapon skip line appears. Press A again:
   the gear comes back.
3. Skip Channeling ON, after the cooldown: press A. The sword is summoned and stays. Log: `SkipChanneling: ...` lines,
   then `[Cooldown] hand=R mode=Press spell=<Bound Sword> bound weapon -> hand rule skipped (after fire)` (or the
   release-time skip line); no `finish + finalize (after fire)`. Magicka drops by the spell's full cost once.
4. Press A again: the gear comes back. Set Bound Sword back to Press without auto-attack.

## 3. Hold keeps the weapon while held (US2, SC-002)

1. Set Bound Sword to Hold, no auto-attack. After the cooldown, hold A's hotkey and cast with the attack button.
2. The sword is summoned and stays while the hotkey is held; log `mode=Hold ... bound weapon -> hand rule skipped`.
3. Release the hotkey: the gear comes back. Repeat 5 times (SC-002). Set Bound Sword back to Press.

## 4. Dual cast, two-spell and two-handed slots (spec edge cases, Constitution IV)

1. Slot B (Bound Sword in both hands): press B. Both hands go DOWN together. What the game summons is the same as with
   the patch off (record it). The weapon stays; no `finish + finalize (dual)` line. Press B again: the gear comes back.
   Repeat, and this time end it with `player.dispelallspells`: `OnBoundWeaponDismissed ... hand=both` (or one line per
   hand) and the gear comes back.
2. Slot C (Firebolt left, Bound Sword right): press C, cast both. Log: `slot start: slot=<C> ...`; for Firebolt
   `hand=L mode=Press released with cooldown -> finish + finalize`; for the sword the bound weapon skip line. The left
   hand ends, the sword stays, the slot stays active. Press C again: both hands' gear comes back.
3. Slot E (Bound Bow): press E. The bow is summoned and stays; the skip line appears. Press E again: the weapon **and**
   the shield come back.

## 5. Baseline with the patch off (US3, SC-005, merge gate 3)

1. Spell cooldowns **OFF**. Press A: the sword stays until A is pressed again, the gear comes back. No `[Cooldown]`
   line. This also confirms the bug needed the patch on (spec Assumptions). Keep it 60 s once: no 30 s cut (the
   intended difference from 1.7.0, FR-011).
2. Set Bound Sword to **Automatic**: press A, with the patch off and then on. The behavior is the same in both runs
   and the same as in 1.7.0 (record what happens; no bound weapon skip line, since Automatic never reaches the rule).

## 6. Other spells unchanged (US3, SC-004)

1. Spell cooldowns ON. Slot D (Firebolt, Press): press D and cast. Log `hand=R mode=Press released with cooldown ->
   finish + finalize`; the slot ends and the gear comes back, as in 1.7.0.
2. Dual-cast Firebolt in Press (both hands): both hands go DOWN together, one dual cast fires, `finish + finalize
   (dual)`, the gear comes back.
3. A Concentration spell (Flames) in Hold without auto-attack: the cooldown starts when the stream stops and the hand
   ends, as in 1.7.0.
4. Spell cooldowns OFF, slot D (Firebolt) in Press: press D and do not cast. After 30 s: `TIMEOUT -> ForceExit`, the
   gear comes back (the timeout still works without a bound weapon, US3 scenario 4).

## 7. Build (SC-006)

`release` and `debug` build with 0 warnings.
