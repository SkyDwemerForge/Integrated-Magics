# Quickstart: validate the fork's features in this mod

**Feature**: [spec.md](spec.md) | **Contracts**: [config-files.md](contracts/config-files.md),
[input-gating.md](contracts/input-gating.md)

In-game validation on the **debug** build (built last, so its DLL is the one in the MO2 mod folder). Log:
`Documents\My Games\Skyrim Special Edition\SKSE\IntegratedMagic.log`. Each section matches a slice of
[research.md](research.md) R1 and is run when that slice lands; §11 is run once at the end.

## 0. Build checks (every slice)

1. `release` and `debug` presets build with 0 warnings.
2. `git diff main --stat -- src/Domain src/Adapters/Outbound/AttackDelivery.cpp src/Adapters/Outbound/SyntheticInput.cpp`
   shows nothing (the cast pipeline is not touched; spec FR-002).
3. `grep -rn "RE::" src/Input include/Input` finds no new line (the weapon gate lives in `InputController`).
4. `grep -rnP "[\x{4e00}-\x{9fff}]" src include` finds nothing outside `include/UI/PinyinInitials.h` (FR-003).

Baseline at cc9340a: `grep -rn "RE::" src/Input include/Input` = 100 lines; CJK lines in `src` and `include` = 0 (Git
Bash's grep rejects `\x{4e00}`; counted with PowerShell `Select-String -Pattern '[\u4e00-\u9fff]'`).

## 1. Setup

- MO2 profile with Wheeler installed (spec 021), this build, an existing 1.7.2 `IntegratedMagic.ini` with the shipped
  `[Modifier] GamepadPosition = 2`, and an `IntegratedMagic_Spells.json` of version 3 (back both up).
- A save with spells of several schools (Flames, Frostbite, Healing, Oakflesh), one power and one shout known, a bow,
  a sword and a shield in the inventory. A second save of a character that knows fewer spells.
- For §6: copy a few SpellHotbar2 atlases (`icons_vanilla.dds` + `.csv`, one mod atlas) into
  `SKSE/Plugins/IntegratedMagics/resources/icons/atlas/`.

## 2. Upgrade baseline (SC-002, merge gate 3)

1. Start with the 1.7.2 files above, every new option at its default. Load the save.
2. **Expect**: every slot keeps its spells, hotkeys and look; gamepad `RT + A` etc. fire exactly as before; the HUD's
   modifier widget still shows RT and the slots do not repeat it.
3. Log (always on): `[Input] Modifier migrated: gp position=2 -> code=15 whole HUD`. After "Apply changes", the INI has
   `GamepadModifier1 = 15` and no `GamepadPosition`.
4. Restart: no migration line (it ran once). `IntegratedMagic_Spells.json` is still version 3 until a setting changes,
   then version 4 with `"icon": ""` entries; modes and auto-attack unchanged.

## 3. M4/M5 (US1, SC-006)

1. Bind slot 1 to M4 and slot 2 to M5 + 1 (keyboard icons).
2. **Expect**: HUD and popup show the M4 keycap, and M5 followed by 1 laid out like Shift + 1. Controls tab rows read
   "M4" / "M5". Log: `Lazy loaded ... M4_Key_Dark.svg`.
3. Rename `wheeler/resources/key/M4_Key_Dark.svg` in the MO2 mod folder, restart: **expect** "M4" drawn as text in the
   keycap box, slot 2's keycaps not shifted. Log: `hint icon missing: kb index=259 tried=M4_Key_Dark.svg`. Restore it.
4. A slot bound to nothing shows no blank keycap where M4 used to look blank.

## 4. Modifiers (US2, SC-003)

1. 12 slots. Keyboard: keys 1, 2, 3, 4 on slots 1-4, 5-8 and 9-12. Mark Left Shift as a modifier on slot 5, range 5-8;
   Left Alt on slot 9, range 9-12.
2. **Expect** ([input-gating.md](contracts/input-gating.md) §2): `1` fires slot 1 only; `Shift+1` slot 5 only; `Alt+1`
   slot 9 only; `Shift+Alt+1` nothing. 12 of 12 combinations fire the expected slot. Log:
   `LoadHotkeyCache: slot=4 ... effKb=[2,42] frozenKb=[56]` and `Gating: slot=0 frozen by kb:0x2a` while Shift is held.
3. HUD: slots 5-8 show a gold Shift keycap before `1..4`; slots 9-12 a gold Alt; holding Shift enlarges only slots 5-8
   (`slotModifierScale`) and, with labels "On modifier", shows only their labels.
4. Overlap: set Alt's range to 7-12. `Shift+3` fires nothing; `Shift+Alt+3` fires slot 7.
5. Menu: mark `1` (bound on slots 1, 5, 9) as a modifier on slot 1 → a confirm lists slots 5, 9; cancel = nothing
   changes; confirm = `1` unbound there. Marking it within slot 1 only asks nothing. Overwrite Shift with another key →
   confirm; clear Alt from the modifiers panel → confirm, Alt's binding on slot 9 is cleared too. The confirm window can
   be dragged. Menu does not fade after repeated clicks (spec 006 pair rule).
6. With **Require exclusive hotkey** on: `Shift+1` still fires slot 5 (Shift is part of its combo); `Ctrl+1` fires
   nothing (`REFUSED (not exclusive) extra=kb:0x1d`).
7. Gamepad: `RT` whole HUD (migrated) + `LB` over slots 3-4: `RT+A` fires slot 1; `RT+LB+X` fires slot 3.
8. Quick bind in the Magic Menu with Shift held assigns to slots 5-8 only.

## 5. Weapon-drawn patch (US6)

1. Patch off: press slot 1 sheathed → it fires (baseline).
2. Patch on: sheathed, press slot 1 → nothing; the key does what the game does with it (e.g. `1` favorites). Log:
   `WeaponDrawnGate: on (weaponState=0)`.
3. Draw the weapon (`R`), press slot 1 → fires. While drawing (`weaponState=1|2`) it already fires.
4. Magic Menu quick bind and the wheel toggle work sheathed with the patch on.

## 6. HUD extras (US7)

1. Grid layout, `SlotSpacingX = 20`, `SlotSpacingY = 0`: columns spread, rows unchanged; both 0 = the 1.7.2 look.
2. Popup layout "Follow" with HUD Horizontal: the popup is horizontal; change HUD to Grid: the popup follows.
3. A slot with Flames + Healing: grid option off = today's look; on = 2×2 (spells top, type icons bottom) in HUD, popup
   and preset preview.
4. Load the second save (fewer spells): slots with spells it lacks show a lock over that icon and the spec 018
   unavailable look; a slot with one owned and one missing spell locks only the missing one.

## 7. Custom icons (US4)

1. Icons tab: the list shows the character's spells, shouts and powers. Give Flames `icons_vanilla/Flames` (atlas).
2. **Expect**: every slot with Flames, in HUD, popup and preview, shows the atlas icon. Log:
   `[Icons] atlas group ready: icons_vanilla <w>x<h>` (first use only) and `icon source: form=0x00012fcd -> choice`.
3. Scroll the picker down and click an icon: exactly that one is chosen; double-click opens the enlarged view.
4. Restart: the choice persists (`IntegratedMagic_Spells.json` version 4, `"icon": "atlas:icons_vanilla/Flames"`).
5. Reset to Automatic: the Wheeler/type icon returns. Choose `type:destruction_frost` for Flames: the frost type icon.
6. Remove the atlas files, restart: Flames shows its automatic icon, the choice is still in the JSON; put them back: the
   atlas icon returns.
7. A DDS without CSV and a DDS in an unsupported format: skipped, always-on warning naming the file; others load.
8. Start-up with 37 atlases installed: at most 1 s longer than without (SC-007). HUD draw time: compare
   `[HUD] frame time avg=<ms> max=<ms> over 600 frames` with 8 slots, modifiers, chosen atlas icons and the 2×2 grid on
   against the same scene with all of them off: avg at most +0.5 ms, max at most +2 ms (SC-007).

## 8. Presets (US3, SC-004)

1. Configure 8 slots, Shift over 5-8, a gamepad modifier, grid layout, a theme color change, icons chosen. Presets tab →
   Export "Mage". File `SKSE/Plugins/IntegratedMagics/Presets/Mage.json` per [config-files.md](contracts/config-files.md) §5.
2. Export "Mage" again → overwrite confirm.
3. Change slot count, hotkeys, modifiers, layout, colors, slot spells and modes. Preview "Mage": the window shows the
   exported HUD (layout, icons, names, hotkeys, gold modifiers, locks), draggable; the live HUD is unchanged.
4. Import "Mage" (Full): everything of step 1 returns (100%); chosen icons unchanged. Log:
   `[Preset] applied 'Mage' mode=full skipped=0`. Quit to menu without saving, load the save: the slots are the imported
   ones (written at once for the current save).
5. With a slot active (Hold held / Press on), import from the menu: the slot ends and the gear comes back first; the
   slots change only after the restore. Log: `[Preset] import waiting for restore` then `[Preset] applied 'Mage' ...`.
6. Edit `Mage.json`: put a slot form from a plugin not installed and one with a bad key → import reports "2 skipped".
   Set `formatVersion` 2 → refused with the newer-version message; corrupt the JSON → refused, nothing applied.
7. Export names `a/b`, `con?`, an existing name in other case → rejected or confirmed as overwrite. Delete "Mage": file
   gone, list updated.

## 9. Auto-switch (US5, SC-005)

1. Preset "Archer" tied to Bow, "Mage" tied to DualSpell, "Sheathed" tied to Sheathed.
2. Equip a bow and draw: within 1 s the slots switch to Archer's; the theme does not change. Log:
   `[Preset] stance Bow -> auto-switch 'Archer'`.
3. Stand still 10 s: no re-apply.
4. Open the SKSE menu, change stance through the inventory: no switch until the menu closes.
5. With Archer active, press a slot holding two spells (stance becomes DualSpell while it is active): the slot works
   normally, **no** switch while it is active (`stance change ignored: session active`); after the restore the bow is
   back, the stance is Bow again, nothing switches.
6. Sheathe: "Sheathed" applies. Transform into a werewolf (if available): the Werewolf preset applies if one exists.
7. Two presets on one stance: the first by name applies; warning at start-up.

## 10. Chinese (US8)

1. Without the optional file and with `RangeChineseSimplified=false`: fonts load as in 1.7.2 (log
   `FontLoader: atlas built (base=<px> px ...)` with the same atlas size as 1.7.2), start-up time unchanged.
2. Install the optional `IntegratedMagic_Strings.txt`, set `[Font] Path` to a CJK font and enable
   `RangeChineseSimplified`: the menu is in Chinese (atlas group names too), Chinese spell names render without "?".
3. Icons tab search `hs` → 火舌术 (Flames); `flames` and `火舌` also find it.
4. Point `[Font] Path` at a missing file: always-on warning naming it and `FuturaStd-Book.otf`; the HUD uses FuturaStd.

## 11. Regression (end of branch)

1. Dual cast (constitution IV; the cast pipeline is not changed, run as a smoke test): a slot with the same
   fire-and-forget spell in both hands, Automatic, with the dual-cast perk: both hands go DOWN together and the spell
   fires as one dual cast; with Skip Channeling on: same. Log: `[Trace] ... start ... dual=1`. Restart case: during the
   dual cast, trigger a pre-cast interrupt (stagger or a redispatch timeout): both hands go UP on the same frame and DOWN
   together on the next (`pendingRestartNextFrame`), and the spell still fires as one dual cast.
2. Spec 004/005/008 cases with modifiers configured: `RT + B` on slot 5 casts and does not jump; a block press during a
   Hold slot cancels it; quick bind in the Magic Menu does not trigger menu actions.
3. Every new option off and no presets/atlases: §2 again, identical to 1.7.2.
