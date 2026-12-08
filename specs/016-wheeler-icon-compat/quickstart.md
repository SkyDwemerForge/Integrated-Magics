# Quickstart: validating Wheeler icons

In-game acceptance suite for spec 016 (Constitution VI). Run it on the **debug** build. The log is
`Documents\My Games\Skyrim Special Edition\SKSE\IntegratedMagic.log` (under OneDrive on this machine). The log lines
are in [contracts/wheeler-icons.md §4](contracts/wheeler-icons.md#4-diagnostic-lines).

The feature changes no cast, equip or input path, so the dual-cast regression cases of Constitution IV do not apply.

## 0. Setup

1. Build `release`, then `debug` last, so the debug DLL is the installed one.
2. MO2: enable **I4 Shout Icons Overhaul** (29 shout icons in `wheeler/resources/icons_custom/`).
3. Create an MO2 mod **IM Wheeler Test** with `SKSE/Plugins/wheeler/resources/icons_custom/` holding copies of any
   distinctive SVG (for example a built-in icon recolored, so it is easy to tell apart):

   | File | Purpose |
   | --- | --- |
   | `FID_Skyrim.esm_0X01C789.svg` | Fireball, a hand spell (§2) |
   | `FID_Skyrim.esm_0X<power ID>.svg` | A power you have (find its ID with `help <name>` in the console) (§2) |
   | `fid_skyrim.esm_0x13e07.SVG` | A duplicate of the pack's Unrelenting Force (§5) |
   | `FID_Skyrim.esm_013E07.svg`, `FID_Skyrim.esm_0XGG.svg`, `FID_Missing.esp_0X000800.svg`, `FID_Skyrim.esm_0X01C789.png`, `FID_Skyrim.esm_0X000012.svg` | Bad name, bad hex, plugin not loaded, not SVG, not a spell (§5) |

4. Slots:

   | Slot | Left | Right | Voice |
   | --- | --- | --- | --- |
   | A | — | — | Unrelenting Force |
   | B | — | Fireball | — |
   | C | — | — | the power from step 3 |
   | D | — | Flames | — |
   | E | — | — | another shout from the pack |

## 1. Shout pack icons (US1, SC-001)

1. Start the game and load the save.
2. Log, at start-up: `Wheeler icons: <n> indexed, <m> ignored in <ms> ms (...)`. With step 3: `n` = 31 (29 shouts +
   Fireball + the power), and one `ignored` line per file of §5.
3. Log, after the load: `Wheeler icon queued` then `Wheeler icon ready` for slots A, B, C and E, before the HUD first
   shows them.
4. HUD: A and E show the pack icons, B the test Fireball icon, C the test power icon. D (no Wheeler file) shows the
   built-in fire icon. `icon source: ... -> wheeler` for A, B, C, E; `-> built-in` for D.
5. Open the Magic Menu popup: the same icons in the popup's slot circles.
6. Put each of the 29 pack shouts in slot A in turn (popup assignment): each shows its pack icon (29 of 29).

## 2. Spells and powers (US1 scenario 2)

Covered by B and C in §1 step 4.

## 3. Color settings (US1 scenario 4, FR-006)

SKSE menu → HUD → Icons: change the tint, saturation and brightness. The Wheeler icons in A, B, C, E change like D's
built-in icon. Assign a new pack shout after the change: its icon is graded at once, with no ungraded frame.

## 4. Unique icons win (US2, SC-002)

1. Copy a distinct SVG to `SKSE/Plugins/IntegratedMagics/resources/icons/unique/Skyrim.esm/00013E07.svg`. Restart.
2. Slot A shows the `unique/` icon. `icon source: form=0x00013e07 -> unique`. No `Wheeler icon queued` line for it.
3. Rename it to the flat name `unique/Skyrim.esm__00013E07.svg`. Restart. Same result.
4. Delete it. Restart. A shows the pack icon again (`-> wheeler`).
5. Disable both Wheeler mods. Restart. A shows the built-in shout icon, B the built-in fire icon (`-> built-in`).

## 5. Bad and duplicate files (edge cases, FR-007, FR-008)

With **IM Wheeler Test** enabled, at start-up:

| File | Expected line |
| --- | --- |
| `FID_Skyrim.esm_013E07.svg` | `ignored: ... (bad name)` |
| `FID_Skyrim.esm_0XGG.svg` | `ignored: ... (bad name)` |
| `FID_Missing.esp_0X000800.svg` | `ignored: ... (plugin not loaded: Missing.esp)` |
| `FID_Skyrim.esm_0X01C789.png` | `ignored: ... (not svg)` |
| `FID_Skyrim.esm_0X000012.svg` | `ignored: ... (form not found)` or `(not a spell, shout or power)` |
| `fid_skyrim.esm_0x13e07.SVG` vs the pack's `FID_Skyrim.esm_0X013E07.svg` | `ignored: <one> (duplicate of <the other>)`; the kept one is the first in case-insensitive name order, at every start (restart twice and compare) |

Every other icon still loads.

A broken SVG (an empty file named `FID_Skyrim.esm_0X01C789.svg`, replacing the test Fireball one): the always-on
`Wheeler icon failed to load: <path>` line, and B shows the built-in fire icon.

## 6. No Wheeler folder (US3, SC-004, FR-009)

1. Disable both Wheeler mods. Restart, load the save.
2. Log: only `Wheeler icons: folder not found (...)` from this feature; no warning or error line.
3. Every slot shows the same icon as the previous release (compare with a screenshot taken on `main`).
4. Enable an empty `icons_custom/` folder (a mod with only the folder): `0 indexed, 0 ignored`; the same icons.

## 7. Large folder (SC-003)

1. In **IM Wheeler Test**, generate 1,000 copies of one SVG named `FID_Skyrim.esm_0X<hex>.svg` for consecutive IDs
   (a short PowerShell loop over `0x000800..0x000BE7`).
2. Restart. The `Wheeler icons: ... in <ms> ms` line shows under 1,000 ms; the game reaches the main menu with no
   visible extra delay.
3. Load the save, open the popup, and reassign slots with pack shouts quickly: no visible stutter. In the
   `Wheeler icon ready: frame=<n> ...` lines, no `frame=` value appears more than 4 times.
4. Remove the 1,000 copies afterward.
