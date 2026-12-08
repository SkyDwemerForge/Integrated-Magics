# Quickstart: validating spec 018 in game

The acceptance suite for this spec (Constitution VI). Run it on the **debug** build, then read
`Documents\My Games\Skyrim Special Edition\SKSE\IntegratedMagic.log`. The log lines are in
[contracts/slot-ownership.md §6](contracts/slot-ownership.md#6-diagnostic-lines).

## Prerequisites

- `cmake --build build/release`, then `cmake --build build/debug` last, so the debug DLL is the one in MO2.
- A save with at least: a shout such as Unrelenting Force (find its IDs with `help "Unrelenting Force" 4`), a second
  shout, a power (a race power such as Highborn, or a lesser power), Flames, and a Bound Sword spell.
- Slots used below:
  - **A**: a shout the character has, mode Hold.
  - **B**: the same shout, mode Automatic. **C**: the same shout, mode Press.
  - **D**: a power, mode Hold. **E**: the same power, mode Automatic.
  - **F**: Flames in the right hand (Press without auto-attack). **G**: Flames in both hands, Automatic (dual cast).
  - **H**: Flames right + Bound Sword left (two spells).
- Console commands: `player.addshout <id>`, `player.teachword <word id>`, `player.unlockword <word id>`,
  `player.removespell <id>`, `player.addspell <id>`, and `player.removeshout <id>` to remove a shout. If
  `removeshout` is not accepted by the console, run §1 with a character that never learned the shout (a new game, or
  a save from before it), and add it with `addshout` for step 6.
- For §2b step 5: the "Spell cooldowns" patch on.

## §0 Observation: the voice start signal (R6 risk)

1. With every form owned, press A (hold 1 s), B, C (press twice), D, E.
2. **Expect** for each: `[State] ShoutStart: ... started after <x>s` with `x` below 0.5 s, and no `did not start`.
3. Note the caster state and spell shown; the spell must be the shout's variation spell or the power. If a shout or
   power that worked shows `did not start`, stop and report it.
4. **Voice still busy** (analysis A1): use the shout with the shout key, and while it is still playing press C.
   **Expect**: `voice busy with spell=<id> -> not this slot's start`, then either `started after` (C's own shout
   started) or `did not start ... -> ForceExit` if the game's shout cooldown blocks it; never `started after` with the
   earlier shout's spell.
5. **Between shouts**: use the shout with the shout key, wait for it to end, then press B: the first `ShoutStart` line
   for B is `started after` with B's spell (the caster went back to `kNone` in between).

## §1 Shout the character does not have (US1, FR-001, FR-006, SC-001)

1. `player.removeshout <shout id>`.
2. Press A, B, C, each 10 times in total.
3. **Expect**: nothing changes (voice slot, hands, no shout sound); each press logs
   `press REFUSED: shout=<id> not owned (not known)`.
4. Right after each refused press, press F: it activates at once.
5. Activate F (Press), then press A: F stays active (FR-006).
6. `player.addshout <shout id>` and `player.teachword` + unlock the first word: press A, it works at the first press
   (FR-008, SC-004).

## §1b Shout learned with its first word not unlocked (FR-003)

1. With the shout added and the first word learned but not unlocked (`player.teachword` only, no dragon soul spent).
2. Press A: refused, `(word not unlocked)`. The HUD slot looks unavailable (§3).

## §2 Power the character does not have (US1, FR-002)

1. `player.removespell <power id>`.
2. Press D and E, 10 times in total. **Expect**: nothing changes; `press REFUSED: power=<id> not owned (not known)`.
3. `player.addspell <power id>`: D and E work again.

## §2b Spell the character does not have (US2, FR-004, FR-005, SC-002)

1. `player.removespell <Flames id>`.
2. Press F, G (10 times in total): nothing changes, `press REFUSED: spell=<id> not owned (not known)`.
3. Press H (Bound Sword still known): refused as a whole (Q1); no hand changes.
4. `player.addspell <Flames id>`: F, G, H work at the first press.
5. **No cooldown** (FR-007): with the "Spell cooldowns" patch on and Flames removed again, press F: the log shows the
   `press REFUSED` line and no `[Cooldown] start` or `slot start` line; add Flames back and F is not on cooldown.

## §3 HUD (US3, FR-010)

1. With the forms of §1, §2, §2b removed: slots A–H show the "cannot pay" look.
2. Add them back: the slots look normal again, with the usual pulse, without reloading.

## §4 Start deadline (US4, FR-013, FR-014, SC-007) and regressions

1. **Deadline**: with the shout owned, make it fail to start, for example with the game's own shout cooldown and
   Separate Shout Cooldowns off: shout with the shout key, then at once press C (Press mode). **Expect**: within
   about 1.5 s `ShoutStart: ... did not start in 1.5s -> ForceExit`, `ForceExit: shout input released`, the voice slot
   and gear come back. Repeat 5 times; another slot works right after.
2. **Pause**: press C in the same setup and open the pause menu at once for 5 s; on return the slot ends about 1.5 s
   of game time after the press, not at once.
3. **Hold charge**: press and hold A for 3 s with a 3-word shout: no `did not start`, the shout fires at the release.
4. **Regressions** (everything owned): each mode of A–E works as before; F in Press, G in Automatic as a dual cast
   (both hands go down together and the spell fires as one dual cast; Constitution IV), H in its mode.
5. **Forced exit of a shout slot** (FR-015, SC-008): hold A, then block (right mouse button / LT): the slot ends, the
   log shows `ForceExit: shout input released`, and the shout key works normally after.
6. **Load during a held shout** (analysis R1): hold A and load a save (quick load) while holding it: the load finishes
   normally, and the shout key and slot A work after it.

## §5 Build

- `release` and `debug` build with 0 warnings (FR-012, SC-006).
