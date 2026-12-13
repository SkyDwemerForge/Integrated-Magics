# Quickstart: validate Wheeler's resource icons

**Feature**: [spec.md](spec.md) | **Contract**: [contracts/icon-sources.md](contracts/icon-sources.md)

In-game validation on the **debug** build (built last, so its DLL is the one in the MO2 mod folder). Log:
`Documents\My Games\Skyrim Special Edition\SKSE\IntegratedMagic.log`.

No dual-cast case is needed: `PumpAutomatic`, `PumpCastPhase`, `OnCasterInterrupt` and `SyntheticInput` are not touched
(constitution IV).

## 0. Build checks

1. `release` and `debug` presets build with 0 warnings.
2. `git ls-files SKSE/Plugins/IntegratedMagics/resources` lists only `fonts/FuturaStd-Book.otf` (no `icons/*.svg`, no
   `buttons/`).
3. `grep -rn "resources\\\\buttons\|IntegratedMagics\\\\resources\\\\icons)" include src` finds nothing (only `unique` and
   `ui` remain under the plugin's `resources`).

## 1. Setup

- MO2 profile with "Wheeler - Quick Action Wheel Of Skyrim" enabled. WIO and Wheeler Refined as stated per case.
- In the MO2 mod folder "Integrated Magic", delete `SKSE/Plugins/IntegratedMagics/resources/icons/*.svg` and
  `resources/buttons/` if an old copy is still there, **except** for case 6.
- A save with spells of every school, a power and a shout known. No `unique/` icons, unless stated.

## 2. Type icons (US1, SC-001)

1. WIO **disabled**. Assign Flames (fire), Frostbite (frost), Sparks (shock), Oakflesh, Conjure Familiar, Courage,
   Healing, a power (Highborn) and a shout (Unrelenting Force) to slots. Remove any Wheeler custom icon for them, or
   pick forms the installed custom packs do not cover.
2. **Expect**: each slot, in the HUD and in the popup (Magic Menu + HUD toggle), shows the image of the matching file in
   Wheeler's `icons/` (contract §1). They look the same as with version 1.8.0.
3. Log: `type icons: 12/12 loaded from .\Data\SKSE\Plugins\wheeler\resources\icons`; for each form,
   `icon source: form=... -> built-in`.
4. Change the icon tint, saturation and brightness in the menu: **expect** the type icons to follow.
5. Enable **WIO** (after Wheeler in MO2's order), restart: **expect** the school slots to show WIO's images, the same as
   in Wheeler's wheel.

## 3. Hint icons (US2, SC-002)

1. Bind slots to `Shift + 1`, `F1`, `Mouse Middle`, and with a gamepad `RT + A`, `LB + Dpad Up`.
2. **Expect** (keyboard style): Wheeler's `Shift_Key_Dark.svg`, `1_Key_Dark.svg`, `F1_Key_Dark.svg`,
   `Mouse_Middle_Key_Dark.svg`.
3. Switch the button icons to Xbox: **expect** `RT` drawn (from `XboxSeriesX_RTsvg.svg`), and `A`, `LB`, `Dpad Up`.
   Log: `Lazy loaded button icon: XboxSeriesX_RTsvg.svg (<px>px)`, and **no** `hint icon missing` line for index 15.
4. Switch to PlayStation: **expect** `PS5_R2`, `PS5_Cross`, `PS5_L1`, `PS5_Dpad_Up`.
5. Open the popup: **expect** its assign / clear hints (mouse left / right, or `X` / `B`, square / circle by style).
6. Change the hint size in the menu: **expect** the hints to reload at the new size, still from Wheeler's `key/`.

## 4. Per-form order (US3)

1. For Fireball, put an icon in `IntegratedMagics/resources/icons/unique/Skyrim.esm/0001C789.svg` and keep a Wheeler
   custom icon for it if a pack has one (or add `wheeler/resources/icons_custom/FID_Skyrim.esm_0X01C789.svg`).
   **Expect** the `unique/` icon (`icon source: ... -> unique`).
2. Remove the `unique/` file, restart: **expect** the custom icon (`-> wheeler`).
3. Remove the custom file, restart: **expect** Wheeler's `destruction_fire.svg` (`-> built-in`).

## 5. Wheeler missing (US5, SC-005)

1. Disable every Wheeler mod in MO2, start the game.
2. **Expect** two always-on warnings near the top of the plugin's lines: `Wheeler icons folder not found: ...` and
   `Wheeler key icons folder not found: ...`.
3. **Expect** slots without icons and without hints, the popup still opening and assigning, and a slot still casting,
   restoring gear and going on cooldown as before.
4. Re-enable Wheeler but hide one file (for example rename `power.svg` in a test copy): **expect**
   `type icon missing: power.svg` and power slots showing `spell_default.svg`; also hide `spell_default.svg`:
   **expect** `icon_default.svg`.

## 6. Old pack left on disk (US4)

1. Put back the 1.8.0 `IntegratedMagics/resources/icons/*.svg` and `resources/buttons/` in the MO2 mod folder, but edit
   one of them visibly (for example fill `shout.svg` red).
2. **Expect**: the shout slot shows Wheeler's `shout.svg`, not the red one; no log line mentions the old folders.
3. Delete the old files again.

## 7. Start-up and frame time (SC-006)

1. Compare the time between the plugin's first log line and the HUD's first frame with version 1.8.0: no more than
   1 s longer.
   - **Baseline (T001, 1.8.0 debug, run of 2026-12-12 23:39)**: first line `23:39:23.362`, last load line
     (`[Startup] SKSEPluginLoad done`) `23:39:23.366`, `[TextureManager] Loaded 0 stable per-spell icon(s)` (end of
     `Init()`'s icon loading) `23:39:49.510`, first `[HUD]` line `23:39:49.516`: **26.15 s**, almost all of it the
     game's own start before the D3D init. The `Init()` → first `[HUD]` gap is 6 ms.
2. Assign and switch slots quickly for a minute: no visible stutter.
