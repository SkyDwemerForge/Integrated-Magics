# The contents of this folder are what should be loaded with the mod. The compiled DLL should go inside the Plugins/

## What is here (1.9.0)

- `IntegratedMagic.ini`: slot count, hotkeys, patches, and the `[Modifier]` section (up to four keyboard and four
  gamepad modifier keys, each over a slot range or the whole HUD; older `KeyboardPosition` / `GamepadPosition` values are
  migrated once). The "Require weapon drawn" patch is `[Patches] RequireWeaponDrawnPatch`.
- `IntegratedMagics/resources/languages/` (1.9.0): the mod's text, one JSON file per language (`en.json`, `pt.json`,
  `zh.json`), chosen in the General tab and saved as `[General] Language` in `IntegratedMagic.ini`. Its `README.md`
  explains how to add a language and the fonts. The old `IntegratedMagic_Strings.txt` is no longer read.
- `IntegratedMagics/styles.ini`: the HUD look, now with `SlotSpacingX` / `SlotSpacingY`, `TwoSpellGrid` and the popup
  layout `Follow`.
- `IntegratedMagics/resources/icons/atlas/` (create it to use atlases): `<name>.dds` + `<name>.csv` icon atlases for the
  Icons tab.
- `IntegratedMagics/Presets/` (created on the first export): one JSON file per preset, written by the Presets tab.
- `wheeler/resources/key/M4_Key_Dark.svg`, `M5_Key_Dark.svg`: keycaps for the mouse side buttons, next to Wheeler's own
  hint icons (Wheeler ships none for them).

Credits: the 1.8.0 features come from a personal fork of Integrated Magic by its author, re-implemented on 1.7.2 (see
the main README).
