# Quickstart: validating the slot cooldown bonus

In-game acceptance suite for spec 015 (Constitution VI). Run it on the **debug** build. The log is
`Documents\My Games\Skyrim Special Edition\SKSE\IntegratedMagic.log` (under OneDrive on this machine). The log lines
are in [contracts/slot-cooldown.md §4](contracts/slot-cooldown.md#4-diagnostic-lines-magic_debug_log-cooldown-prefix).

## 0. Setup

1. Build `release`, then `debug` last, so the debug DLL is the installed one.
2. In `SKSE/Plugins/IntegratedMagics/SpellCooldowns.txt`, add `Skyrim.esm|<Firebolt's local form ID> = 4` so
   Firebolt has a 4 s cooldown (find the ID in the console with `help firebolt`). Fireball keeps its table value
   (Cast, Adept: 10 s by default). Check the values in the `slot start` line: `(10.0s)` and `(4.0s)`.
   - `0x012FCD`, used here before, is **Flames**, not Firebolt (seen in the in-game run of 2026-12-07).
   - The `[Cooldown] file: ... loaded, <s> line(s) skipped` line at start-up must show 0 lines skipped. The expected
     times below assume 10 s + 4 s; with other values, the expected slot time is `max + 0.5 × min` of the two values
     the `slot start` line shows. Without the file, Firebolt is Apprentice (6 s) and slot A is 13 s.
3. Patches tab: **Spell cooldowns ON**.
4. Slots:

   | Slot | Left | Right | Mode |
   | --- | --- | --- | --- |
   | A | Firebolt | Fireball | Automatic |
   | B | Firebolt | Fireball | Press with auto-attack |
   | C | Ice Storm (Cast, Adept, 10 s) | Fireball | Automatic |
   | D | — | Fireball | Automatic |
   | E | Fireball | Fireball (dual cast, with the perk) | Automatic |
   | F | a shout | — | — |
   | G | Firebolt | Fireball | Press **without** auto-attack |
   | H | Flames (Concentration) | Firebolt | Hold **without** auto-attack |
   | I | — | Bound Sword (Bound, Novice, 30 s) | Automatic |

   Ice Storm is an Adept spell (Chain Lightning works too). Do not use Ice Spike: it is Apprentice (6 s by default),
   which would give 13 s instead of 15 s.

5. Have a timer or count the HUD ring. Tolerance: ±0.5 s.

## 1. Two-spell slot: 12 s (US1, SC-001)

1. Press slot A. Both spells fire.
2. Log: one `slot start: slot=A ... -> 12.0s`, then the two spell `start` lines (10 s and 4 s), and
   `slot already running` for the second release.
3. Press A again at 5 s and at 11 s: each logs `press REFUSED: slot cooldown remaining=...`, with no gear change.
4. The HUD ring of A fills over 12 s; A pulses and works again at 12 s. `slot end: slot=A after 12.0s`.
5. Repeat 10 times with A and 10 times with B (Press: the first press casts; the session ends as spec 012 defines).

## 2. Equal cooldowns: 15 s (SC-002)

Press slot C. `slot start: ... (10.0s) ... (10.0s) -> 15.0s`; C is blocked 15 s. If the `slot start` line shows
another value for Ice Storm, the spell is not Adept in this load order: use Chain Lightning, or an entry in
`SpellCooldowns.txt` that makes both 10 s.

### 2b. Dual cast: 15 s (US1 scenario 6, SC-004)

Press slot E (Fireball + Fireball). `slot start: slot=E L=0x0001c789 (10.0s) R=0x0001c789 (10.0s) -> 15.0s`, then
Fireball's own `start` (10 s). E is blocked 15 s; a slot with Fireball alone is blocked only 10 s. The cast itself is
the same dual cast as before.

## 3. Only one hand casts (US1 scenario 2)

1. Press slot G (Press without auto-attack): both spells are equipped and nothing casts by itself.
2. Cast **only** the right hand with its attack button (Fireball). Do not cast the left hand.
3. Log: `slot start ... -> 12.0s` at that release, and only Fireball's own `start` (no Firebolt `start`).
4. Turn the session off (press G again, or let spec 012's hand rule end it). G is blocked until 12 s after the cast,
   even though Firebolt was never cast.

### 3b. Concentration stream ended with the hand

1. Hold slot H's hotkey and cast Flames with the left attack button; while it still streams, release the hotkey.
2. Log: `stream flushed: hand=L ...`, then `slot start: slot=H ...` with Flames' and Firebolt's values. With the
   default table and the §0 entry that is Flames 1 s (Concentration, Novice) and Firebolt 4 s, so `-> 4.5s`; with
   other values, `max + 0.5 × min` of the two values shown.
3. H is blocked for that time.

### 3c. Concentration: cooldown at the stream end, dual cast not cut (fixes of 2026-12-07)

1. A slot with Flames in both hands (dual cast, with the perk), Hold with auto-attack: hold the hotkey 5 s. The
   flames last the whole 5 s. Log: `stream start`, then **no** `stream end` while the flames run, and one
   `PumpAutomatic: hand=<L|R> idle, partner carries the dual cast -> retry bound skipped` at about 1 s instead of the
   old `cast did not start in 1.00s -> ForceExit`.
2. Release the hotkey: `stream end` (or `stream flushed`) only then, followed by `slot start ... -> 1.5s` and Flames'
   own `start`. The cooldowns count from the release, not from the cast start.
3. A slot with Frostbite alone in **Hold without auto-attack**: hold the hotkey and the attack button 3 s. The stream
   is not cut after a few milliseconds (before the fix, the false `stream end` ran the hand rule, which ends the hand).

## 4. Swapping the spells during the slot cooldown (US2, SC-003)

Run each case right after pressing slot A (slot cooldown 12 s). Within the first 3 s, open the Magic Menu and:

| Case | Change to slot A | Expected |
| --- | --- | --- |
| 4a | Assign two never-cast spells (for example Sparks and Frostbite) | Blocked until 12 s after the first cast |
| 4b | Remove the left spell | Blocked until 12 s |
| 4c | Swap left and right | Blocked until 12 s |
| 4d | After pressing A, cast slot I (Bound Sword, own cooldown 30 s), then assign Bound Sword to slot A | Blocked until Bound Sword's cooldown ends (about 30 s after slot I), not at 12 s; the `press REFUSED` line switches from `slot cooldown` to `spell=...`, and the HUD ring may jump when the cooldown that ends last changes (contract §2) |
| 4e | Assign a shout to slot A, **if the popup allows it on a slot that holds spells**; otherwise skip this case | The shout works at once; assign spells back before 12 s and A is blocked until 12 s |

Each change logs `slot=A spells changed -> slot cooldown kept remaining=<r>s/12.0s`. Five tries of 4a must all hold.

## 5. Unchanged cases (US3, SC-004)

| Case | Expected |
| --- | --- |
| Slot D (one spell) | Blocked 10 s; no `slot start` |
| Slot F (shout) | Shout cooldown as today (specs 012, 013) |
| Spell cooldowns OFF, slot A | No cooldown at all; no `[Cooldown]` lines |
| Spell cast from slot A's spells outside the plugin | No `slot start` |

## 6. Clears (FR-009)

1. Press slot A, then within 12 s:
   - load a save: A works at once; `cleared (...)` counts `1 slot cooldown(s)`;
   - or turn the patch OFF in the Patches tab: same, `cleared (patch off)`.
2. Press slot A and open the pause menu for 10 s: the ring does not move while paused.

## 7. Close-out

- Both presets build with 0 warnings.
- `.claude/CLAUDE.md` describes the slot cooldown (FR-012).
- Record the results in `tasks.md` and the spec status.
