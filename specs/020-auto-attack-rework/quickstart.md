# Quickstart: in-game acceptance suite for the auto attack rework

**Feature**: [spec.md](spec.md) | **Plan**: [plan.md](plan.md) | **Trace**: [contracts/debug-trace.md](contracts/debug-trace.md)

Every case runs on the **debug** build (built last, so its DLL is the one in the MO2 mod folder). After each case, read
`IntegratedMagic.log` (`Documents\My Games\Skyrim Special Edition\SKSE`) for the listed lines. A case passes only when
the in-game result and the log both match.

## Setup

- `cmake --preset debug` and `cmake --build --preset debug`; then `release` (0 warnings in both, SC-011), then
  `debug` again so the debug DLL is installed.
- A test save with: Firebolt (fire-and-forget, charged), Flames (concentration), Bound Sword (bound), Lightning Storm or
  another charged spell, a two-handed spell (a ritual or a master spell), Healing, a shield and a one-handed weapon,
  the dual-cast perk off (and a second save, or console `player.addperk`, with it on).
- Slots: Firebolt right; Firebolt left; Flames right; Bound Sword right; the two-handed spell; Firebolt in both entries
  (dual cast); Flames left + Firebolt right (two spells). Modes: Automatic, Press with auto-attack, Hold with
  auto-attack.
- Patches: run §1 to §4 with Skip Channeling and Skip Equip Animation **off**, then §5 with each on.

## 0. Scenario 0: observation only (US1)

Build with only User Story 1 in place. The plugin must behave exactly as on `main` (FR-007).

| # | Steps | Expected | Log |
| --- | --- | --- | --- |
| 0.1 | Each spell slot, each mode, sheathed and drawn ([0.1 matrix](#01-matrix)) | slot works as on `main` | every `deliver` line has a `cmd=`; each press or release has `action ...` or `action none` (SC-001) |
| 0.2 | Same spells cast with the game's own buttons, no slot | vanilla cast | `action ... src=real`, `notify ... src=real` |
| 0.3 | Dual-cast slot, perk off and on | one dual cast | the action(s) of the dual press: answers Q0.2 |
| 0.4 | Drawn, shield in the left hand, Skip Equip Animation off, left Firebolt slot (spec 007 case) | cast starts after the draw | refusal or `action none` during the equip clip, then the signal before the start: answers Q0.4, Q0.7 |
| 0.5 | Each spell kind, Automatic | as on `main` | press action and anim event, release action, the first `caster` / `clip` / `anno` line of the start: answers Q0.1, Q0.3 |
| 0.6 | Any spell, 20 activations | as on `main` | any `OnCasterInterrupt ... post-cast spurious` after an accepted action: answers Q0.6 |
| 0.7 | Repeat 0.1 for three existing cases each of specs 005, 007, 012, 014, 015, 017, 019 | same result as on `main` (SC-003) | — |
| 0.8 | Release build | — | no `[Trace]` line |

### 0.1 matrix

Every slot of the Setup in every mode, sheathed and drawn: 7 slots × 3 modes × 2 = 42 runs. Mark each cell ✓ or ✗
(with a note). Skip Channeling and Skip Equip Animation off.

- **Sheathed**: weapons sheathed, a one-handed weapon in the right hand and a shield in the left.
- **Drawn**: the same gear, drawn.
- **Automatic**: press once; the slot casts once, ends by itself and restores the gear.
- **Press**: press, let it cast, press again; the slot ends and restores the gear.
- **Hold**: hold the hotkey about 3 s, release; the slot ends and restores the gear.
- **Log, every run**: every `deliver` line has a `cmd=`; each press and release has an `action ...` or `action none`
  line (SC-001); no `[Action] synthetic attack dropped:` line that `main` does not also show.

| # | Slot | Mode | Sheathed | Drawn | Watch for |
| --- | --- | --- | --- | --- | --- |
| M1 | Firebolt right | Automatic | ☐ | ☐ | charge, fire, one cast |
| M2 | Firebolt right | Press | ☐ | ☐ | casts until the second press |
| M3 | Firebolt right | Hold | ☐ | ☐ | casts while held, stops at release |
| M4 | Firebolt left | Automatic | ☐ | ☐ | left hand casts toward the crosshair (spec 019) |
| M5 | Firebolt left | Press | ☐ | ☐ | same, until the second press |
| M6 | Firebolt left | Hold | ☐ | ☐ | same, until release |
| M7 | Flames right | Automatic | ☐ | ☐ | the stream starts and ends as on `main` |
| M8 | Flames right | Press | ☐ | ☐ | the stream lasts until the second press |
| M9 | Flames right | Hold | ☐ | ☐ | the stream lasts until release |
| M10 | Bound Sword right | Automatic | ☐ | ☐ | sword summoned; the slot ends as on `main` (spec 017) |
| M11 | Bound Sword right | Press | ☐ | ☐ | sword stays until the second press or its dismissal |
| M12 | Bound Sword right | Hold | ☐ | ☐ | sword stays until release |
| M13 | Two-handed spell | Automatic | ☐ | ☐ | both hands cast it once |
| M14 | Two-handed spell | Press | ☐ | ☐ | same, until the second press |
| M15 | Two-handed spell | Hold | ☐ | ☐ | same, until release |
| M16 | Firebolt dual cast | Automatic | ☐ | ☐ | one dual cast; both `origin=Start` presses with the same `f=` |
| M17 | Firebolt dual cast | Press | ☐ | ☐ | dual casts until the second press, hands always together |
| M18 | Firebolt dual cast | Hold | ☐ | ☐ | dual casts while held, hands always together |
| M19 | Flames left + Firebolt right | Automatic | ☐ | ☐ | sheathed: right spell after the draw (`DeferredRight:`); drawn: full equip animation |
| M20 | Flames left + Firebolt right | Press | ☐ | ☐ | same, both hands until the second press |
| M21 | Flames left + Firebolt right | Hold | ☐ | ☐ | same, both hands until release |

**Gate**: write the answers Q0.1 to Q0.7 into [research.md](research.md) (R5, R9, R10) before building User Story 3.

## 1. Delivery (US2)

| # | Steps | Expected | Log |
| --- | --- | --- | --- |
| 1.1 | Repeat 0.1 and 0.5 | same as 0.1 | `deliver ... result=delivered`; every press has `linked <Right\|Left>Attack ... late` or `action none`, its action line with the delivery's `f=` (Q1.1, research R5) |
| 1.2 | Automatic Firebolt right, 10 times | the action reaches the domain at the start of the next frame | `linked ... late` line with `f=` = the delivery's `f=` + 1 (US2 scenario 1) |
| 1.3 | Hold with auto-attack, Flames, hold the hotkey 60 s | the stream lasts, then stops at release | `phase=Hold first` and one `phase=Hold last n=<frames>`; no `Hold` line per frame |
| 1.4 | Shield raised (block held) when pressing a right Firebolt slot | the shield lowers, the cast starts (spec 005 takeover) | `origin=Takeover` release before `origin=Start` press, both delivered |

## 2. Not delivered (US2, FR-016a)

| # | Steps | Expected | Log |
| --- | --- | --- | --- |
| 2.1 | Console `DisablePlayerControls` (or a scene that disables fighting), press a Firebolt slot | slot ends in the frame of the press, gear restored (SC-007) | `not-delivered reason=fighting-disabled`, `start not-delivered ... -> ForceExit` |
| 2.2 | Start a Hold Flames stream, open the Tween menu, wait 5 s, close it | the stream pauses with the game and continues or exits as on `main`; the handler is not left holding (a normal attack works right after) | `owed` and `owed-release delivered` if a release happened during the menu |
| 2.3 | Press a slot and open the Inventory during the start (interrupt menu) | slot ends, gear restored; after closing, a real attack works | `Exit` release `owed`, then `owed-release delivered` |
| 2.4 | Start a Hold slot, quick-load a save from the pause menu | the loaded game starts with nothing held | `owed-release delivered` after the load, no other old command delivered |

## 3. Signal-driven start (US3)

| # | Steps | Expected | Log |
| --- | --- | --- | --- |
| 3.1 | 20 activations per spell kind, Automatic, sheathed and drawn | every spell starts and fires (SC-004) | every `start retry` has a `signal=`; no retry without a signal before it |
| 3.2 | Case 0.4, 10 times | cast starts within 0.2 s after the equip clip ends (SC-005) | `start retry ... signal=equip-end` or an accepted hold action, time from `clip deactivate` to `confirm` ≤ 0.2 s |
| 3.3 | Same slot, 10 activations, compare with `main` | median press-to-start time not worse by more than 0.05 s (SC-006) | `f=` of `origin=Start` to `confirm:` |
| 3.4 | Magicka at 0, press a Firebolt slot, 10 times | slot ends within 3.0 s, gear restored (SC-007) | `start safety-limit` or refusals without retry storm |
| 3.5 | Press mode with auto-attack, get paralyzed (Paralyze scroll from an NPC) during the start | if the hold lasts past 3.0 s the slot ends with the gear restored; a short stagger retries after `game-hold-end` | `start safety-limit limit=total` or `start retry ... signal=game-hold-end` |
| 3.6 | A confirmed cast (any spell): watch 1 s of log after `confirm:` | no release-and-press of that hand | no `origin=Restart` / `origin=Retry` after `confirm` (FR-017) |

## 4. Dual cast (Constitution IV, SC-008)

| # | Steps | Expected | Log |
| --- | --- | --- | --- |
| 4.1 | Dual-cast Firebolt slot, perk off, 10 times | both hands go down together; one dual cast fires | both `origin=Start` presses with the same `f=` |
| 4.2 | Same, drawn with a shield (forces a refusal) | a retry releases and presses both hands together; one dual cast | `start retry ... dual=1`; both `Restart` in one frame, both `Retry` in the next |
| 4.3 | Dual-cast Flames, perk on (one caster carries it) | the stream lasts the whole hold; no end at 1 s | no `safety-limit` for the idle hand (`PartnerCarriesDualCast`) |
| 4.4 | Dual-cast Firebolt with Skip Channeling on | one dual cast, magicka cost as spec 014 | `SkipChanneling: applied dual` lines unchanged |

## 5. Regressions

| # | Steps | Expected |
| --- | --- | --- |
| 5.1 | Skip Channeling on: Automatic Firebolt, Bound Sword | charge skipped, magicka drained after the fire; an interruption after the skip ends the hand with no retry (spec 002) |
| 5.2 | Skip Equip Animation on and on return: every slot of §3.1, 5 each | as on `main` |
| 5.3 | Two-spell slot sheathed with Healing in the right hand (spec 019) | the right spell is equipped after the draw, both hands pressed together, both aim |
| 5.4 | Bound Sword, Press mode | the weapon stays summoned; the slot ends on the second press or the dismissal (spec 017) |
| 5.5 | Spell cooldowns on: Firebolt (Hold, Press, each with and without auto-attack), Flames stream | cooldowns start and end as spec 012; Press stays active after the fire until the second press, Hold until release (FR-024) |
| 5.6 | Hold and Press without auto-attack | the player's own input casts; no `deliver` line except exit releases |
| 5.7 | Shout and power slots | as on `main` |
| 5.8 | A block press during an Automatic cast (spec 005) | the session ends as today; a charged spell may fire on the exit release (clarification Q1) |

## 6. With the bow mod (SC-009)

Install the bow mod (Integrated-bow-like-Zelda-BOTW) with this build. Load order A then B, then B then A.

| # | Steps | Expected | Log |
| --- | --- | --- | --- |
| 6.1 | Bow mode Hold with Auto Attack, draw and fire 5 times | bow works | bow log: its own `action ... in-scope` lines |
| 6.2 | §3.1 with 5 activations per spell kind | magic slots work | `action ... in-scope` for this plugin's commands; the bow's commands, if any, are `src=other` here |

## 7. Cost (spec Edge Cases)

| # | Steps | Expected |
| --- | --- | --- |
| 7.1 | Release build, a battle with 10+ casters (Whiterun dragon, or console spawns), FPS overlay | no FPS drop compared with `main` in the same scene |
| 7.2 | Debug build, 10 min of play with slots | no `queue dropped=` line outside load screens |
| 7.3 | Debug build, 10 min of play with Hold slots and a shout slot | at most three `input event created` lines in the whole log (SC-010) |
