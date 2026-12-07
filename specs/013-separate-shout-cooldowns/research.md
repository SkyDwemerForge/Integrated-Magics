# Research: Separate cooldowns per shout

**Spec**: [spec.md](spec.md) | **Plan**: [plan.md](plan.md) | **Date**: 2026-12-07

Sources:
- the code on `main` at `e20b17c`;
- CommonLibSSE-NG (`extern/CommonLibVR-ng`);
- kassent's *Individualized Shout Cooldowns* source (GitHub, `Hook_Shouts.cpp`, `Serialization.cpp`, `main.cpp`).

The Nexus pages of TISC and Individual Shout Cooldown Remake refused automated reading (HTTP 403). R8 lists what
remains open about them.

---

## R1. The technique: swap the game's single timer

**Decision**: keep one running cooldown per shout in the plugin. Each frame, write into the game's single voice timer
the remaining time of the shout that is in the player's voice slot. The game then judges any shout by that shout's
own time, with its own check, its own refusal sound and its own shout meter. There is no new hook. The swap runs in
`SpellSystemController::OnFrame`, which runs inside `PollInputDevicesHook` before the frame's input events reach the
game. A shout key pressed this frame is therefore judged against the value written this frame.

**Rationale**:
- **Where the game reads**: the game refuses a shout while the player's voice recovery time is above 0. It reads that
  time with `Actor::GetVoiceRecoveryTime` (`RELOCATION_ID(37854, 38808)`); the same value is
  `AIProcess::high->voiceRecoveryTime` (`HighProcessData` + 0x18).
- **One value is enough**: only the shout in the voice slot can be used, so only its time needs to be in the game's
  timer.
- **Prior art**: kassent's plugin does the same swap, through `Get/SetVoiceRecoveryTime`. It stores the timer of the
  shout taken out of the voice slot and writes the timer of the one put in.
- **No hook needed**:
  - kassent hooks the equip and unequip functions with raw addresses for one game version.
  - A per-frame write needs no address beyond the struct field CommonLib already maps for SE and AE, and no hook space
    (Technical Constraints).
  - The plugin's own equips also write at once (R4), so the one-frame lag only applies to equips by the game, which
    come from paused menus or the favorites keys.

**Alternatives considered**:
- **Hook `ActorEquipManager::EquipShout` / `UnequipShout`**:
  - **Gain**: catches every equip in the same call.
  - **Cost**: two more call or detour hooks with SE and AE addresses, for a lag of one frame that a player cannot
    exploit: they cannot equip and shout in the same frame.
  - **Kept as the fallback** if the quickstart shows a case the frame write misses (§3.4).
- **Hook the game's shout check** (the function that refuses a shout on recovery): it would also need the game's
  meter patched, and its address is not mapped in CommonLib. Rejected.
- **Depend on TISC or Individual Shout Cooldown Remake**: rejected by the clarification (spec FR-004).

---

## R2. Knowing that a shout was used, which one, and for how long

**Decision**: each frame, before anything else, compare the game's timer with the value the plugin wrote last frame.
- **A use**: the game's timer is above the written value by more than 0.05 s. Only a shout makes the game raise the
  timer; the game itself only counts it down.
- **Which shout**: `high->currentShout` (the shout the game is running or just ran) when set, otherwise the
  `selectedPower` when it is a `TESShout`.
- **The length**: the game's new value. It already includes the word count and the Shout Recovery multiplier (spec
  FR-003); this is what the game would have counted down alone.
- **The word count**, for the log: `high->currentShoutVariation` when valid, otherwise inferred from the length, as
  `SlotCooldownTracker::InferUsedVariation` does today.
- **No shout found** (a rise while a power or nothing is equipped): no per-shout cooldown starts. The value becomes the
  "game-equivalent" time (R4), so the plugin does not cut short a block the game started. A debug line names the case.
- **A power in the voice slot** (implementation): a rise is never given to a shout then, even when `currentShout`
  still names an older shout. The rise goes to `SlotCooldownTracker::NoteVoiceRise`, the tracker's power branch
  (R6).

**Rationale**: the rise is what the game does exactly when a shout is shouted. A shout cancelled before its first word
never raises the timer, so it starts no cooldown (FR-009) with no extra check. A detection one frame late (at most
0.25 s, the clamp of the input delta) is within the 0.2 s of SC-003 only at normal frame rates. The length read is the
game's own value, so the measured length does not depend on the detection frame.

**Alternatives considered**:
- **Hook the function that sets the recovery time**: exact frame, but a new address and hook. Rejected for the reason
  in R1.
- **Work out the length from `TESShout::variations[i].recoveryTime` × `kShoutRecoveryMult`**: the game's own value
  already includes any modifier the plugin does not know about (perks from other mods). Kept only for the word-count
  log.

---

## R3. The clock

**Decision**: the per-shout timers count down by the frame delta the plugin already uses
(`InputController::GetDeltaTime`, real time, clamped to 0.25 s), only while `!UI::GameIsPaused()`. This is the same
clock as the spell cooldowns (spec 012).

**Rationale**:
- **Other shouts**: shouts not in the voice slot have no game timer to follow, so they need the plugin's clock anyway.
- **The equipped shout**: using the same clock for it keeps all shouts consistent. The value is rewritten every
  frame, so the game's own count-down of the field never accumulates a difference.
- **Matching the game** (FR-011): the game does not count the timer down in paused menus either.

**Alternatives considered**:
- **Use the game's own count-down of the field as the clock while the equipped shout has time left, and the frame
  delta otherwise**: two clocks that could drift apart under time effects. Rejected for simplicity.
- **The open point**: the game might scale its own count-down, for example during Slow Time. The quickstart measures
  a shout's cooldown against the vanilla one (patch off) and with Slow Time running (§4.3). A difference above 0.2 s
  would move this decision to the alternative.

---

## R4. What the plugin writes, and when

**Decision**:

| Voice slot holds | Value written to the game's timer |
|---|---|
| A shout | That shout's remaining time, 0 if none |
| A power, or nothing | The **game-equivalent** time: the time left of the last rise the game made (R2), counted down by the same clock. This is what the single timer would hold without the feature |

- **Every frame**: after the slot events, at the end of `OnFrame`, while the patch is effective (R8).
- **At once after each plugin equip of the voice slot**: `DispatchSlotEvents` after `EquipShoutInVoice`, and the
  restore after `ClearVoiceShout` / `EquipShoutInVoice`. The plugin passes the form it equipped, so the value does not
  depend on when the game updates `selectedPower`.
- **No-op writes**: a write that does not change the field (within 0.001 s) is skipped. A write that changes the target
  shout is logged once.
- **The end-of-frame write after a plugin equip** (implementation): the form the plugin equipped in the frame is kept
  (`pluginVoiceThisFrame`) and used by the end-of-frame write in place of `selectedPower`. `EquipShoutInVoice` goes
  through `ActorEquipManager` and updates the voice slot at once in practice; this guard only matters if it did not.

**Rationale**: powers keep exactly the game's behavior (FR-010), because the timer holds what the game would hold.
Writing immediately after the plugin's own equips closes the same-frame case, where the plugin equips a shout and
presses the shout key together (`startShoutDispatch`).

---

## R5. The slot gate

**Decision**: in `MagicState::OnSlotPressed`, in the shout branch, right after the "active slot pressed again" block
and before any overwrite of the active session, a shout slot whose shout is on cooldown in the store ignores the press
in every mode (FR-005). This is the same place and rule as the spell gate (spec 012). The log line is
`[Cooldown] shout slot=<s> press REFUSED: ...`.

While the patch is effective, the existing early exit on `GetVoiceRecoveryTime() > 0` (Hold / Automatic) is skipped.
That timer holds the voice slot's shout at that moment, not the slot's shout, and the new gate already refuses the
right cases. With the patch off, that early exit stays as it is (FR-001).

Powers are not gated: a `SpellItem` in a shout slot never has a store entry.

---

## R6. The HUD and the popup

**Decision**:
- **`SlotCooldownTracker`**: while the patch is effective, it skips its shout path: the shout branch of its
  "timer just started" step, and the tracking of shout slots. Its power path is unchanged (FR-010), so a power used
  with the game's key still gets its slot timer. Otherwise the plugin's own writes would look to it like shout uses.
  - **The power start** (implementation): the tracker's own "the timer just rose" test cannot tell a game rise from a
    plugin write (equipping a power writes the game-equivalent time, a rise from 0). So while the patch is effective
    the tracker starts nothing from that test; the controller calls `SlotCooldownTracker::NoteVoiceRise(value)` on a
    real rise it detected with no shout in the voice slot (R2), which runs the power branch only.
- **`HudController`**: for shout slots holding a shout, it fills `onCooldown`, `cooldownProgress` and
  `justFinishedCooldown` from a new domain query, `MagicState::SlotShoutCooldown(slot)` (the store entry of the slot's
  shout), and a new `SlotView::onShoutCooldown` flag. The pulse uses the same edge and `ClearCount` guard as spell
  slots, so a clear never pulses.
- **The popup**: a slot shows its cooldown when the spell cooldown patch is on (today's rule, every slot), **or** when
  `onShoutCooldown` is set. So with only this patch on, shout timers appear and power slots still look as today
  (FR-008, FR-010). The UI reads only the `HudView`.

**Rationale**: one store per shout gives every slot holding the shout the same timer (FR-007). The existing look is
reused (FR-008).

---

## R7. Load, new game, and turning the patch on or off

**Decision**:
- **Load** (`kPostLoadGame` and `TESLoadGameEvent` → `NotifyLoadGame`, where spell cooldowns are cleared) and **new
  game** (`kNewGame`): clear the store and the game-equivalent time, then **seed** on the next frame.
- **Seed** (also the first frame the patch is seen effective): if the game's timer is above 0, the shout that started
  it gets a cooldown of that value. That shout is found as in R2 (`VoiceTimer::CurrentShout`: `high->currentShout`,
  else the voice slot when it holds a shout), so a shout swapped into the voice slot after the use is not the one
  blocked. The total comes from the word-count inference, so the HUD fill is right. With no shout found, nothing is
  seeded. In both cases the game-equivalent time takes the timer's value.
- **The reason** shown in the seed and clear logs (`load`, `new game`, `patch on`, `patch off`) is an enum,
  `ShoutSyncReason`, not a string kept by pointer.
- **Patch turned off** (or a conflict found, R8): write the game-equivalent time into the game's timer, clear the
  store, and stop writing. The game is left in the state its single timer would be in (FR-012). If the seed was still
  pending (the patch turned on and off in the same paused menu), the plugin never took the timer over, so nothing is
  written and the game's own value stays.

**Rationale**:
- **Persistence**: whether the game keeps its timer in the save is not known. Seeding from the loaded value follows
  it either way (FR-011):
  - if the game saves it, the shout that was equipped keeps its time;
  - if it does not, nothing is blocked after a load, as with the vanilla timer.
- **The seeded shout**: the game's own record of the last shout (`currentShout`) is used first, so the time goes to
  the shout that started it (spec edge case "turned on while the single timer runs"). Other shouts' times are dropped
  on load. Under the vanilla timer they would have been blocked by that same single value, so no shout ends up blocked
  longer than in vanilla.
- **Turning off**: writing the game-equivalent time gives back exactly the single timer the game would have had, and
  no shout is blocked longer than the longest running cooldown (FR-012).
- **Turning on**: seeding only from the current single timer blocks nothing that was not already blocked (FR-012).

**Alternatives considered**:
- **An SKSE co-save record, as kassent does** (`'ISCD'`, object handle + remaining ms): it keeps every shout's time
  across a load, which the vanilla timer may not, and it would be the plugin's first serialization interface.
  Rejected: more than the spec asks for.
- **The `SaveSpellDB` JSON keyed by save name**: possible, for the same reason not needed.

The quickstart records which case the game is in (§6.1).

---

## R8. Another per-shout cooldown mod installed

**Decision**:
- **When**: at `kDataLoaded` (every SKSE plugin is loaded by then), look for known DLLs with `GetModuleHandleW`.
- **The list**: `IndividualizedShoutCooldowns.dll` (kassent's project name; the remake is expected to keep it) and the
  TISC DLL.
  - **The exact names** of the remake's and TISC's DLLs could not be read from their pages (HTTP 403). The tasks must
    take them from the downloaded archives before the list is final.
  - **Merge gate**: FR-004 names three mods, so the feature is not merged until the user supplies the two missing
    names (task T002) and they are in the list. T029 does not close without them.
  - **The list lives in one constant**, so a new name is a one-line change.
- **On a hit**:
  - the **effective** flag (`ShoutCooldownsActive`) is false whatever the INI says;
  - an always-on warning names the DLL: `[Cooldown] separate shout cooldowns disabled: <dll> detected`;
  - the Patches tab shows the toggle disabled, with a warning line naming the mod.

**Rationale**:
- **Not both at once**: two mods swapping the same timer would fight every frame, so only one may act (FR-004).
- **Detection by DLL name**: it is enough for SKSE plugins, which these mods are.
- **An unknown mod**: one that does the same thing is not detected (spec Assumptions).

**Alternatives considered**: detect a conflict at run time, from the game's timer changing in ways the plugin did not
cause. That is ambiguous with the game's own rises (R2). Rejected.

---

## R9. The game's shout meter

**Decision**: no extra work. The meter reads the game's timer, which now holds the voice slot's shout time (R4), so
switching to a shout on cooldown shows that shout's remaining time.

**The open point**: the meter may scale its fill by a total it stored at the last rise, so a swapped shout could show a
wrong fraction. The quickstart checks this (§5.3). The spec accepts a full or wrong meter as a known limit, with the
slot's HUD timer as the reference (spec Assumptions).

---

## R10. Where the code goes (Constitution I)

| Part | Layer | File |
|---|---|---|
| The per-shout store: `Start`, `Tick`, `Get`, `Clear`, `ClearCount`. No `RE::` type | Domain | `include/Domain/ShoutCooldowns.h`, `src/Domain/ShoutCooldowns.cpp` |
| The slot gate and the `SlotShoutCooldown(slot)` query | Domain | `src/Domain/MagicStateSlot.cpp`, `src/Domain/MagicStatePump.cpp` (next to `SlotSpellCooldown`), `include/Domain/State.h` |
| Read and write the player's voice timer, `currentShout`, `currentShoutVariation`, the voice slot form | Outbound adapter | `include/Adapters/Outbound/VoiceTimer.h`, `src/Adapters/Outbound/VoiceTimer.cpp` |
| The frame sync (detect, tick, seed, write), the toggles, the conflict check | Application | `SpellSystemController` (`UpdateShoutCooldowns`, `WriteVoiceTimer`, `ClearShoutCooldowns`) |
| The flag and the effective state | Config | `Config.h/.cpp`; the port `PatchSettings.h` declares `SeparateShoutCooldowns()`, `ShoutCooldownsActive()` (= flag && no conflict) and `ShoutCooldownConflict()`; `ConfigAdapter` implements them and adds the setter `SetShoutCooldownConflict` |
| The toggle and the warning | UI | `src/UI/MENU.cpp`, `IntegratedMagic_Strings.txt` |
| The HUD fill and the popup gate | Application / UI | `HudController.cpp`, `HudView.h` (`SlotView::onShoutCooldown`), `Popupdrawer.cpp`, `SlotCooldownTracker` (skip the shout path) |

**Config reads (Constitution I)**: every layer reads the effective state through the `IPatchSettings` port
(`ShoutCooldownsActive()`, `ShoutCooldownConflict()`), reached as `MagicConfigAdapter::Get()` like every other patch
flag. Only `plugin.cpp`, the composition root, calls the adapter-only setter `SetShoutCooldownConflict` at
`kDataLoaded`.

The domain never writes the game's timer: the controller does it through the adapter. The detection reads game state
in the controller, as `UpdateSpellCooldowns` reads the casters.
