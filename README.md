# Integrated Magic

> A SKSE plugin that brings a hotkey-driven magic slot system to Skyrim — assign spells, shouts, and powers to dedicated slots and cast them on demand, with full control over how and when they fire.

---

## What does it do?

**Integrated Magic** replaces the need to manually equip spells before combat. You assign spells, shouts, and powers to numbered slots, bind hotkeys to those slots, and the mod handles equipping, casting, and restoring your gear automatically.

### Features

#### 🎯 Magic Slots with Hotkeys

Bind up to N hotkeys, one (or a combo of max 3) per slot. Press a hotkey and the spell assigned to that slot is equipped and activated immediately — no need to open menus mid-combat.

Each slot can hold:

- **Two spells** — one per hand (left and right independently)
- **One shout or power** — centered in the voice slot

#### 🖱️ HUD Assignment via Magic Menu

Open the in-game Magic Menu, hover over any spell, shout, or power, and trigger the assignment popup with a configurable hotkey. A visual circle appears for each slot — click to assign the hovered item. Right-click to clear.

#### ⚙️ Activation Modes

Each spell or shout in a slot can be configured independently with one of three activation modes:

| Mode | Behavior |
| --- | --- |
| **Hold** | Activates while the hotkey is held, deactivates on release |
| **Press** | Toggles on with the first press, off with the second |
| **Automatic** | Fires once and exits automatically when the cast completes |

#### 🗣️ Shouts & Powers

Shouts (`TESShout`) and powers (`SpellItem` of type Power or Lesser Power) are fully supported as slot content. They use the voice slot and respect the same activation mode rules.

#### ⚔️ Auto-Cast / Auto-Attack

For Hold and Automatic modes, the mod can automatically fire the attack input after equipping, allowing continuous casting without manual button presses. Works with the Skyrim attack animation system and respects charge time before firing.

#### 💾 Persistence

All slot assignments are saved per save file and restored on load. Activation mode settings (Hold/Press/Automatic and auto-attack preference) are stored per spell FormID and persist globally across saves.

#### 🔑 Modifier keys (1.8.0)

Up to four modifier keys per device (keyboard and gamepad), each over a range of slots or the whole HUD. A slot in a
modifier's range fires only with that modifier held, and a slot outside it does not fire while it is held, so the same
key can drive one slot alone and another with a modifier. Ranges may overlap. In the Controls tab, **M** on a slot row
makes that row's key a modifier and opens the range picker; the **Modifiers** entry lists, re-ranges and clears them.
Older `KeyboardPosition` / `GamepadPosition` settings are migrated once, as a whole-HUD modifier.

#### 📦 Presets and auto-switch (1.8.0)

The Presets tab saves the whole setup under a name: slot count, hotkeys, modifiers, HUD layout, visual theme, slot
spells and their cast settings. Presets are plain JSON files in `SKSE/Plugins/IntegratedMagics/Presets/`. You can
preview a preset as the HUD would draw it, import it (an active slot ends and your gear comes back first), overwrite or
delete it. Spells from plugins you do not have are skipped and counted; the icons you chose are kept.

A preset can switch in by itself when you enter a stance: unarmed, dual wield, sword and shield, weapon and spell, two
spells, bow, two-handed, staff (each also while sneaking), weapons sheathed, werewolf or vampire lord. The stance is
checked twice a second, never in a menu and never while a slot is active, and only the gameplay part (not the theme)
is applied.

#### 🖼️ Custom icons (1.8.0)

The Icons tab lists your character's spells, powers and shouts and lets you pick any type icon or any icon from an
atlas for each of them. Atlases are DDS files with a CSV of icon names and UV rectangles, placed in
`SKSE/Plugins/IntegratedMagics/resources/icons/atlas/` (`<name>.dds` + `<name>.csv`); a group's texture loads the first
time it is used. The choice shows on the HUD, in the popup and in preset previews.

#### 🎨 HUD extras (1.8.0)

- Extra horizontal and vertical spacing between slots.
- The popup can follow the HUD's layout ("Follow HUD").
- An option to draw two-spell slots as a 2×2 grid: both spell icons on top, their type icons below.
- A lock mark over each spell, power or shout the character does not have.
- Mouse side buttons M4 and M5 show as keycaps (two Wheeler-style keycap images ship with the mod in
  `SKSE/Plugins/wheeler/resources/key/`); any key without an image is drawn as its name.

#### 🛡️ "Require weapon drawn" patch (1.8.0)

An optional patch in the Patches tab: slot hotkeys work only while your weapons are drawn or being drawn. With weapons
sheathed every key reaches the game as usual. A slot already running is never cut by it.

#### 🌐 Languages (1.9.0)

Pick the mod's language in the **General** tab: English, Português and 简体中文 ship with the mod, and the text changes
at once. Each language is one JSON file in `SKSE/Plugins/IntegratedMagics/resources/languages/`; drop in a new file and
it is listed by its own name. A language can name its own font, which the HUD and popup use with every character its
text needs.

- **Add a language**: copy `en.json`, set `"language"` (and `"font"` if needed), translate the values. The folder's
  `README.md` has the rules; `python tools/strings_to_language_json.py --check en.json <yours>.json` checks a
  translation.
- **Chinese**: put `NotoSansSC-Regular.ttf` (Google Fonts, SIL Open Font License) in `Data/SKSE/Plugins/Fonts/`, where
  both the HUD and SKSE Menu Framework find it, and turn on the Chinese glyph language in SKSE Menu Framework's
  settings. Without the font there, the settings page shows "?" for many characters. The HUD keeps FuturaStd-Book for
  Latin text and takes only the Chinese characters from Noto. The Icons tab search accepts pinyin initials.
- **Old strings file**: `IntegratedMagic_Strings.txt` is no longer read. Convert one with
  `python tools/strings_to_language_json.py <in.txt> <out.json> --name "<language name>"`.

---

## How it works (brief)

1. Open the Magic Menu and hover over a spell or shout
2. Press the HUD toggle hotkey — a popup appears with your slots
3. Click a slot circle to assign the hovered item
4. Close the menu and press the slot's hotkey in combat
5. The mod equips the item, activates it according to its mode, then restores your previous equipment when done

---

## Mod requirements

- [SKSE64](https://skse.silverlock.org/)
- [Address Library for SKSE Plugins](https://www.nexusmods.com/skyrimspecialedition/mods/32444)
- [SKSE Menu Framework](https://www.nexusmods.com/skyrimspecialedition/mods/120352) *(the settings page)*
- **Wheeler**: its `SKSE/Plugins/wheeler/resources/icons/` and `key/` folders provide the slot type icons and the
  hotkey hints. Integrated Magic no longer ships its own icon pack. Without Wheeler the mod still works, but it draws no
  type icons and no hotkey hints.

Because the icons come from Wheeler's folders, a Wheeler icon overhaul (for example WIO) or a custom pack restyles
Integrated Magic's HUD too. Wheeler's per-spell custom icons (`icons_custom/`) and Integrated Magic's own
`IntegratedMagics/resources/icons/unique/` icons still take priority over the type icons.

---

## Build requirements

- [Visual Studio 2022](https://visualstudio.microsoft.com/) *(free Community edition)*
- [`vcpkg`](https://github.com/microsoft/vcpkg)
  1. Clone the repository or [download as .zip](https://github.com/microsoft/vcpkg/archive/refs/heads/master.zip)
  2. Enter the `vcpkg` folder and run `bootstrap-vcpkg.bat`
  3. Add a system/user environment variable:
     - **Name:** `VCPKG_ROOT`
     - **Value:** `C:\path\to\your\vcpkg`

<img src="https://raw.githubusercontent.com/SkyrimDev/Images/main/images/screenshots/Setting%20Environment%20Variables/VCPKG_ROOT.png" height="150">

---

## Building

Open the project folder in Visual Studio 2022, VS Code, or CLion. CMake will run automatically and download [CommonLibSSE NG](https://github.com/alandtse/CommonLibVR) and all dependencies.

> For VS Code: install the [C++](https://marketplace.visualstudio.com/items?itemName=ms-vscode.cpptools) and [CMake Tools](https://marketplace.visualstudio.com/items?itemName=ms-vscode.cmake-tools) extensions if not prompted automatically, then reopen the folder.

By default the compiled `.dll` goes into `build/`. To output directly into your game or mod manager:

**Output to Skyrim `Data` folder:**

- Set environment variable `SKYRIM_FOLDER` to your Skyrim installation path
  - e.g. `C:\Program Files (x86)\Steam\steamapps\common\Skyrim Special Edition`

<img src="https://raw.githubusercontent.com/SkyrimDev/Images/main/images/screenshots/Setting%20Environment%20Variables/SKYRIM_FOLDER.png" height="150">

**Output to Mod Organizer 2 / Vortex `mods` folder:**

- Set environment variable `SKYRIM_MODS_FOLDER` to your mods path
  - MO2: `C:\Users\<user>\AppData\Local\ModOrganizer\Skyrim Special Edition\mods`
  - Vortex: `C:\Users\<user>\AppData\Roaming\Vortex\skyrimse\mods`

<img src="https://raw.githubusercontent.com/SkyrimDev/Images/main/images/screenshots/Setting%20Environment%20Variables/SKYRIM_MODS_FOLDER.png" height="150">

<details>
<summary>Finding your mods folder in MO2</summary>

> Click the `...` next to "Mods" to get the full folder path

<img src="https://raw.githubusercontent.com/SkyrimDev/Images/main/images/screenshots/MO2/MO2SettingsModsFolder.png" height="150">
</details>

<details>
<summary>Finding your mods folder in Vortex</summary>

<img src="https://raw.githubusercontent.com/SkyrimDev/Images/main/images/screenshots/Vortex/VortexSettingsModsFolder.png" height="150">
</details>

---

## Compatibility

Built with [CommonLibSSE NG](https://github.com/alandtse/CommonLibVR) — supports:

| Edition | Supported |
| --- | --- |
| Skyrim SE | ✅ |
| Skyrim AE | ✅ |
| Skyrim GOG | Not tested |

---

## Credits

The 1.8.0 features (modifier keys with ranges, presets and auto-switch, custom and atlas icons, the "Require weapon
drawn" patch, the HUD extras, the M4/M5 keycaps, pinyin search and the Simplified Chinese strings) come from a personal
fork of Integrated Magic by its author (Git author "IntegratedMagic Dev"), re-implemented on top of 1.7.2. The fork
commits taken are `db23bae` (the feature set), `8e53b4f`, `13e6455`, `5502fff`, `9ceef1e`, `aa1c2b3` and `805b993`
(their fixes and the M4/M5 keycaps); `1fb99fd` (the fork notes) describes them. Thank you!

---

## License

[MIT](LICENSE)
