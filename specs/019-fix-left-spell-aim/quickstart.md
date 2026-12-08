# Quickstart: validating spec 019 in game

The acceptance suite for this spec (Constitution VI). Run it on the **debug** build, then read
`Documents\My Games\Skyrim Special Edition\SKSE\IntegratedMagic.log`. The log lines are in
[contracts/sheathed-left-cast.md §5](contracts/sheathed-left-cast.md#5-diagnostic-lines-debug-build).

## Prerequisites

- `cmake --build build/release`, then `cmake --build build/debug` last, so the debug DLL is the one in MO2.
- A save with Firebolt, Flames, Healing and a one-handed sword. A fixed target: a mark on a wall about 10 m away, or
  an NPC standing still (`tcai` keeps NPCs from moving).
- Slots used below:
  - **L1**: Firebolt in the **left** entry only. **L2**: Flames left only. **L3**: Healing left only.
  - **L4**: Fire Rune left only. **L5**: a two-handed master spell (Fire Storm) in the left entry. **L6**: Bound Sword
    left only. Add them with `player.addspell <id>` (find the IDs with `help "Fire Rune" 4`).
  - **R1**: Firebolt in the right entry only. **D1**: Firebolt in both entries, Automatic (dual cast).
- Every slot is tested in Hold, Press and Automatic unless a step says otherwise.
- "Hits" means the projectile or stream reaches the point under the crosshair.

## §0 Diagnosis before the fix (R2, R4)

Build debug with the diagnostics only (tasks phase 1), weapons sheathed, aim at the target:

1. Right hand: Flames equipped. Press L1 (Automatic). Note where Firebolt goes.
2. Right hand: empty. Press L1.
3. Right hand: the sword. Press L1.
4. **Record** for each the `Release hands:` line: the weapon state (`ws=<n>`: 0 sheathed, 1 want to draw, 2 drawing,
   3 drawn, 4 want to sheathe, 5 sheathing) and `eq=<IsEquipping>/<IsUnequipping>` at the release.
5. **Expect (H1)**: case 1 releases with `ws=1` or `ws=2`, or `eq=1/…`; cases 2 and 3 release with `ws=3`. If case 1
   releases with `ws=3` and still misses, note it in research.md (H3) before going on.

## §1 Spell in the right hand: aimed (US1, FR-001 to FR-003, SC-001, SC-002)

Weapons sheathed, Flames in the right hand:

1. Press L1, 10 times per mode, aiming level. **Expect**: hits every time; the right hand is a fist during the cast;
   `raiseHands=0 clearRight=<Healing id> (left-only, right spell cleared)` and `right spell <id> cleared for the cast`;
   the draw events are the weapon draw (`WeapEquip_Out`, `tailCombatState`), not `Magic_Equip_Out`.
2. Repeat aiming about 30° up, then 30° down. **Expect**: hits.
3. Repeat step 1 in first person.
4. Press L2 (Automatic and Hold): the stream goes to the crosshair for its whole duration.
5. Press L3: the heal works as before.
6. Press L4 (Automatic): the rune lands under the crosshair. Press L5 (Automatic): Fire Storm casts as before (it
   centers on the player). FR-003.
7. After each cast: the right hand holds Flames again, the left hand its previous item, and the hands are sheathed
   again (FR-004, SC-005). Log: `BuildRestoreSnapshotPlan: ... dirtyRight=true` and `Restore hands (after): ... R=spell:<Flames id>`.
   Also after §1b step 3 (sheathing during the cast): the right spell comes back.
8. Press-to-release time: compare with §2 step 1 from the log timestamps (`OnSlotPressed` to `OnCastStarted`);
   **expect** at most 0.25 s more (SC-004).

## §1b Edge cases with a spell in the right hand (spec Edge Cases)

Weapons sheathed, Flames in the right hand unless a step says otherwise:

1. **Bound weapon**: press L6 (Press). **Expect**: the sword is summoned in the left hand, the slot ends at the second
   press or the dismissal, and the gear comes back (spec 017 unchanged).
2. **Same spell in both**: Firebolt in the right hand, press L1. **Expect**: one cast from the left hand, aimed; the
   slot is not a dual cast (no `isDualCasting=true` in `preparing equip`).
3. **Sheathing during the cast**: press L2 (Hold) and sheathe (`R`) while the stream runs. **Expect**: the slot ends,
   the gear comes back, no slot stays active.
4. **Turning during the draw**: press L1 (Automatic) while turning the camera. **Expect**: the projectile follows the
   aim at its release.

## §1c Two-spell slot with weapons sheathed (FR-012, SC-008)

Slot **T1**: Flames in both entries, not dual cast (auto-attack off in one entry, or no dual-cast perk), Hold.

1. Weapons sheathed, Healing in the right hand: press T1, 10 times. **Expect**: both streams go toward the
   crosshair. Log: `raiseHands=0 raiseAfterEquip=1 clearRight=<Healing id> (two spells, right deferred)`,
   `right spell <id> cleared for the cast`, `DrawWeaponMagicHands(true) after the left equip`, `right spell <id>
   deferred -> presses wait for the draw`, the weapon draw (`WeapEquip_Out`, not `Magic_Equip_Out`), `DeferredRight:
   spell=<Flames id> equip after <s>s (drawn, ws=3)` with `s` below 1.5, then `DeferredRight: equipped ->
   dispatchL=true dispatchR=true`.
2. After each cast: Healing back in the right hand only after `weaponSheathe` (FR-011).
3. Right hand empty, then the sword: press T1. **Expect**: the same, with no `cleared for the cast` line; the sword
   comes back sheathed.
4. Release T1 (Hold) right after pressing, before the draw ends. **Expect**: the slot ends, `DeferredRight: both
   hands finished -> ... dropped` or a normal exit, the gear comes back, no attack input stays held.

## §1d Weapons drawn, spell in the right hand (FR-013, SC-009)

Skip Equip Animation on. Weapons drawn, Healing in the right hand, left hand empty.

1. Press L1 (Flames left only), 10 times. **Expect**: the left arm rises and Flames goes toward the crosshair. Log:
   `drawn activation clearRight=<Healing id> (left-only, right spell cleared)`, `right spell <id> cleared for the
   cast`, the replayed draw `WeapEquip_Out` (not `Magic_Equip_Out`). At the end Healing is back in the right hand at
   once.
2. Press T1 (Flames in both entries), 10 times. **Expect**: both arms rise with the equip animation and both streams
   go toward the crosshair. Log: `drawn activation clearRight=0x00000000 (two spells, full equip animation)`,
   `InstantEquipAnim off (full equip animation)`, no `InstantEquipAnim = true` at the equips, `EquipAnimGrace` lines,
   no `cast did not start`.
3. A dual-cast slot: the same, one dual cast toward the crosshair.
4. Weapons drawn, Flames already in the left hand, Healing in the right: press L1. **Expect**: as before, no `drawn
   activation` line.

## §2 Right hand empty or with a weapon: unchanged (US2, FR-005, SC-003)

Weapons sheathed:

1. Right hand empty: press L1, 10 times. **Expect**: hits; `raiseHands=0 clearRight=0x00000000 (left-only, right hand empty)`;
   no `DrawWeaponMagicHands(true) (raiseHands)` and no `cleared for the cast` line.
2. Right hand: the sword. Press L1, 10 times. **Expect**: hits; `raiseHands=0 clearRight=0x00000000 (left-only, right hand weapon)`, no
   `DrawWeaponMagicHands(true) (raiseHands)` and no `cleared for the cast` line; the sword comes back sheathed.

## §3 Other activations: unchanged (US2, FR-005)

1. Weapons drawn, right hand empty or holding a weapon: press L1. **Expect**: hits; no `sheathed activation` or
   `drawn activation` line.
2. Weapons sheathed: press R1. **Expect**: as before; `raiseHands=1 clearRight=0x00000000 (right spell in slot)`.
3. Weapons sheathed: press a shout slot. **Expect**: as before; no `sheathed activation` line.

## §4 Dual-cast regression (Constitution IV, SC-006)

1. Weapons sheathed, press D1. **Expect**: both spells go toward the crosshair; both hands go DOWN together
   (`DeferredRight: equipped -> dispatchL=true dispatchR=true`, then the two presses in the same frame), one dual
   cast fires (dual-cast visual and cost); `raiseHands=0 raiseAfterEquip=1 ... (two spells, right deferred)`.
2. Weapons drawn, press D1. **Expect**: the same.
3. Force a restart (press D1 while the player is being hit): **expect** both hands released and pressed together, and
   still one dual cast.

## §5 Patches (FR-007)

Repeat §1 step 1 (Automatic only, 3 times) with:

1. Skip Equip Animation on, then off.
2. Skip Equip Animation on Return on, then off.
3. Skip Channeling on.

**Expect**: hits in every combination, and the gear comes back. With Skip Equip Animation off, the log has no
`cast did not start` line and no `EquipAnimGrace` line (research R3, risk: the left equip after the plugin's draw).

## §6 Builds (FR-010, SC-007)

`release` and `debug` presets build with 0 warnings.
