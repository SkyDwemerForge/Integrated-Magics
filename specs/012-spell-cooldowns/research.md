# Research: Cooldowns for spells cast from slots

**Spec**: [spec.md](spec.md) | **Plan**: [plan.md](plan.md) | **Date**: 2026-12-07

Source: `feat/spell-cooldowns` at `1432881` (`main`), and CommonLibSSE-NG in `extern/CommonLibVR-ng`.

## R1. The release signal: when a spell leaves the hand

**Findings**:
- **`MagicCasterStartCastHook`** already patches `ActorMagicCaster` vfunc 6, which CommonLib names `StartCastImpl`
  (`RE/M/MagicCaster.h`). The vtable has `RequestCastImpl` (03), `StartChargeImpl` (04), `StartReadyImpl` (05),
  `StartCastImpl` (06), `FinishCastImpl` (07) and `InterruptCastImpl` (08), so 06 is the step after the charge: the
  cast itself.
- **What the thunk gets**: the hand (`GetCastingSource`), the spell (`currentSpell`) and its casting type. It calls
  `SpellSystemController::OnCastStarted` for the player only.
- **How the domain uses it today**: `MagicState::OnCasterStartCast` confirms an automatic cast in `StartRequested`.
  That only happens for concentration spells, whose cast starts right after a short charge. A fire-and-forget spell
  in `StartRequested` is still charging, and its start is confirmed by the caster state instead (CLAUDE.md, Automatic
  mode). Both agree with 06 being the release.
- **The animation events** `MRh_SpellFire_Event` / `MLh_SpellFire_Event` also mark a fire (`OnSpellFired` uses them
  for Automatic and for the Skip Channeling drain). They carry the hand but not the spell.
- **Failed casts**: the game checks the cost (`CheckCast`, vfunc 0A) before the cast. A cast refused for magicka, or
  released before the charge completes, never reaches `StartCastImpl`.

**Decision**: the release is `StartCastImpl` on the player's left or right hand caster.
- **Fire-and-forget spells** (Cast and Bound weapon types): released at that call.
- **Concentration spells**: the call starts the stream. The release is when the stream stops (R2).
- **The validation**: the quickstart (§2) checks the order of `[Cooldown] release` and the `SpellFire` animation
  events in the debug log. If 06 turns out to run at the charge for fire-and-forget spells, the fallback is the
  `SpellFire` events with the hand's session spell, which need no new hook.

**Alternatives considered**:
- **The `SpellFire` animation events alone**: proven, but they do not name the spell, and a concentration stream's end
  is not among them. Kept as the fallback.
- **A new hook on `SpellCast` (vfunc 09)**: names the spell and the cast result, but it is a new patch with no use in
  the plugin yet and the same timing as 06. Rejected while 06 works.

## R2. When a concentration stream stops

**Findings**:
- **While streaming**, the hand's caster is expected to be in `kCasting` with `currentSpell` = the spell. This is a
  **hypothesis** from the CommonLib state names, not yet seen in game. The `stream end` log line prints the caster
  state, and quickstart §8.4 confirms it (T024). If the state differs, only the "is streaming" test changes.
- **The stream ends** in several ways: the attack button is released, magicka runs out, the spell is unequipped (the
  slot's restore), a stagger, or a menu. Each ends with the caster leaving `kCasting` or changing `currentSpell`.
- **`FinishCastImpl` (07)** is a `return;` stub in the base class per CommonLib, and whether `ActorMagicCaster` calls
  it on every stream end is not documented. `InterruptCastImpl` (08) runs on some ends but not all.
- **The slot session can end before the stream**: in Hold with auto-attack, releasing the hotkey releases the attack,
  and `CastStop` finishes the hand. The gear restore then unequips the spell, which ends the stream on the same or the
  next frame.

**Decision**: a **stream watch** per hand, kept in the hand's `HandMode` and polled each frame.
- **Start**: `StartCastImpl` for a concentration spell that belongs to the active slot session (R4) records the spell
  and the slot in `HandMode::cooldownStreamID` / `cooldownStreamSlot`. A watch already pending on that hand is flushed
  first (its cooldown starts), so none is lost.
- **End, the stream stops**: each frame, the controller reads the hand's caster. When it is no longer streaming that
  spell, `MagicState::OnCooldownStreamEnded(hand)` clears the watch and calls `OnSpellReleased` (R4).
- **End, the hand ends first**: the watch is session state (Constitution II: "a flag that can survive into the next
  session is a defect"), so it never outlives the hand. Every path that ends or resets a hand **flushes** it:
  `FinishHand`, and every value reset of a `HandMode` (`ResetHandStates`, `DisableHand`, `EnsureActiveWithSnapshot`,
  the power exit, the slot overwrite and `PrepareSlotEntry` / `OnSlotPressed`), through one helper
  `ResetHandMode(hand)`. A flush starts the cooldown at once (`StartSpellCooldown`, no hand rule), since the restore
  that follows stops the stream anyway.
  - **The cost**: the cooldown may start up to the restore delay (at most 0.7 s) before the flames actually stop.
    The slot is blocked either way, and SC-002 measures from `start` to `end`.
- **Clears**: game load, new game and patch off drop the watches with no cooldown (`MagicState::DropCooldownStreams`),
  so a later flush cannot start a cooldown after the clear.

**Why not a watch that outlives the session**: it was the first design. It breaks Constitution II, and it needs its
own clear on every exit path anyway. Moving it into `HandMode` reuses the resets that already exist.

**Alternatives considered**:
- **A new `FinishCastImpl` hook**: one event, no polling, but its coverage of every stream end is unproven. Rejected;
  polling two casters per frame is cheap.
- **Start the cooldown only when the hand finishes**: misses a stream that stops during a Press session, which must
  end the hand (R4). Kept only as the flush for a stream still running at the hand's end.

## R3. The spell level

**Findings**:
- **What the game uses**: the level shown in the Magic Menu, and used by the spell perks, is the minimum skill of the
  spell's costliest effect: 0 Novice, 25 Apprentice, 50 Adept, 75 Expert, 100 Master.
- **The CommonLib API**: `MagicItem::GetCostliestEffectItem()` (returns `Effect*`, may be null) and
  `EffectSetting::GetMinimumSkillLevel()` (`data.minimumSkill`).
- **Mod spells** may use other values (for example 10 or 60), or none.

**Decision**: `SpellLevelFromMinimumSkill(int)`, a pure function: below 25 Novice, 25–49 Apprentice, 50–74 Adept,
75–99 Expert, 100 and above Master. `DetectSpellLevel(const RE::MagicItem*)` reads the costliest effect and returns
Novice when there is none. Both live next to `DetectSpellType` (`Shared/SpellTypeDetector`).

**Alternatives considered**:
- **The half-cost perk's skill or the spell's own level field**: Skyrim has no spell level field, and perks differ
  between mods. Rejected.

## R4. Which releases count, and the hand ending (FR-011, FR-023)

**Findings**:
- **Only slot casts**: the cooldown gates slots, and casting outside the plugin is not blocked (spec Assumptions). A
  release belongs to a slot when a session is active and the spell is that hand's session spell
  (`_session.modeSpellLeft` / `modeSpellRight`). Shouts and powers use the voice caster and never match.
- **Which modes cast again on their own** (MagicState review):
  - **Automatic**: one cast, then `OnSpellFired` / `OnCastStop` finish the hand. Ends already.
  - **Hold with auto-attack**: the charge is held while the hotkey is held, the spell is released when the hotkey is
    released (`holdFiredAndWaitingCastStop`), then `CastStop` finishes the hand. One cast per hold already.
  - **Hold without auto-attack**: the spell stays equipped while the hotkey is held, and the player casts it
    manually, as often as they want.
  - **Press, manual or after the auto-cast**: after `OnSpellFired` with `pressActive`, the hand stays (phase `Done`)
    until the second press. The player can cast manually meanwhile.
- **An existing exit for a hand that is done**: `FinishAndFinalize` (spec 005) = `FinishHand` +
  `ScheduleSpellFireFinalize`. The session ends once nothing is left, after the caster is idle or 0.7 s.
- **Skip Channeling's drain** (spec 002): `OnSpellFired` drains `skipMagickaOwed` when `chargeSkipped` is set, and
  `FinishHand` zeroes both. Skip Channeling runs in Automatic and in Press with auto-attack. In Press with
  auto-attack, `StartCastImpl` may arrive before the `SpellFire` event; finishing the hand there would erase the debt,
  and the spell would cost less than in vanilla.

**Decision**: `MagicState::OnSpellReleased(hand, spellID)` (domain) decides, and returns a `StateExitResult` the
controller executes with `HandleExitAllResult`.
1. **Attribution**: the release counts when the patch is on, the session is active and `spellID` is the hand's
   session spell. A two-handed spell sits in the slot's left entry; when the game reports it on the other caster, the
   controller counts it on the hand whose session spell it is, and logs `two-handed spell=<id> reported on hand=<x>`. Concentration streams are attributed when they start (R2) and released later, so the stream end
   calls the same function with the attribution taken at the start.
2. **The cooldown**: `StartSpellCooldown(spellID, slot)` = `ResolveCooldown` (R5), then, above 0,
   `SpellCooldowns::Start(spellID, secs, slot)`. The R2 flush calls only this step.
3. **The hand ending** (`ApplyCooldownHandRule`), only when the cooldown is above 0, the session is still active with
   that spell in that hand, and the hand is not finished:
   - **Hold without auto-attack, and Press (any)**: `FinishAndFinalize(hand)`. In dual cast (`_session.isDualCasting`)
     both hands finish in the same call, so any UP for one hand goes with the other's (Principle IV).
   - **Automatic and Hold with auto-attack**: nothing; they already end after this cast. `PumpAutomatic`,
     `PumpCastPhase`, `OnCasterInterrupt` and `SyntheticInput` are not changed.
   - **A skipped charge still owed** (`hm.chargeSkipped && hm.skipMagickaOwed > 0`, or the same on the dual-cast
     partner; Press with auto-attack): nothing at the release. Testing `chargeSkipped` alone would never apply the
     rule when the fire comes first, because the drain zeroes `skipMagickaOwed` but leaves `chargeSkipped` set. The rule
     runs in `OnSpellFired`'s `pressActive` branch instead, after the drain was taken into `magickaToDrain`, when a
     cooldown is running for the hand's session spell. It finishes the hand (and its dual partner) the way the
     non-Press branch below it does: `FinishHand`, the stop intents and the finalize flags. Whichever of the release
     and the fire comes second applies the rule, so both orders work.

**Alternatives considered**:
- **Finish the hand in every mode**: also hits Automatic, which `OnSpellFired` finishes a few frames later. Two exits
  for one cast risk a double finalize, and change the dual-cast flow. Rejected.
- **Defer the rule for every auto-cast hand (`hm.autoActive`)**: covers the drain too, but a concentration auto-cast
  may never send a `SpellFire` event, and the rule would never run. Deferring only on `chargeSkipped`, which Skip
  Channeling sets only for Cast and Bound spells, targets the one case that loses magicka. Rejected.
- **Count every player cast of the spell**: blocks casts outside the plugin, against the spec. Rejected.

## R5. Where the values live, and how they combine

**Findings**:
- **Patch flags**: `MagicConfig` fields, `[Patches]` keys in `IntegratedMagic.ini`, read through `IPatchSettings`
  (`Config/Ports/PatchSettings.h`) by `MagicConfigAdapter`. Constitution I: a new option goes into `Config.h`, its
  Port and `ConfigAdapter.cpp` in the same change.
- **Per-type rows** already exist: `[SpellTypeDefaults]`, one mode and one auto-cast per type, loaded from a
  `kSpellTypeEntries` table.
- **Per-spell global settings** (`SpellSettingsDB`) are created on first sight from the type defaults, so a later
  default change does not reach them. The cooldown must follow the table live (spec US2 scenario 3), so it does not
  belong there.

**Decision**:
- **The flag**: `MagicConfig::spellCooldownsPatch`, `[Patches]` `SpellCooldownsPatch` (default `false`), read by a new
  `IPatchSettings::SpellCooldownsEnabled()`.
- **The table**: `MagicConfig::spellCooldownSecs[3][5]` (type × level), `[SpellCooldowns]`, one key per cell named
  `<Type>_<Level>` (`Concentration_Novice` … `Bound_Master`), defaults in `kDefaultSpellCooldownSecs` (first `0.0`;
  set after the in-game validation, spec.md Assumptions), clamped to 0–600 and rounded to 0.5 on
  load (FR-006, FR-015).
- **The port**: `ICooldownSettings` (`Config/Ports/CooldownSettings.h`), implemented by `MagicConfigAdapter`:
  `SpellCooldownSecs(SpellType, SpellLevel)` for the table, and `ResolveCooldown(const RE::MagicItem*)`, which
  returns the file entry (R6) when there is one, else the table cell of the spell's type and level, and 0 for powers,
  shouts and unknown forms.
- **When it is read**: at the release, so a table change applies to the next cast and a running cooldown keeps its
  length.

**Alternatives considered**:
- **A cooldown field in `SpellSettings`**: frozen at first sight, so it would not follow the table, and it would need
  a JSON format change. Rejected.

## R6. The cooldown file

**Findings**:
- **The unique icons pattern** (`TextureManager::LoadUniqueSpellIcons`):
  - **The key**: the plugin name and the local form ID (`MakeStableFormKey` = lower-case plugin + `|` + 8 hex digits).
  - **Accepted names**: `Plugin.esp/0001C789.svg` (folder) and `Plugin.esp__0001C789.svg` (flat, split at the last
    `__`).
  - **When it is read**: once, at graphics init. The plugin never writes these files.
- **Name lookup**: `TESDataHandler::LookupForm(localID, pluginName)` resolves a local ID in a regular, master or light
  plugin, once the data is loaded (`kDataLoaded`).
- **The shipped files** live in `SKSE/Plugins/` of the repo. A mod update overwrites the files it ships.

**Decision**:
- **Path**: `SKSE/Plugins/IntegratedMagics/SpellCooldowns.txt`, next to `styles.ini` and the `resources` folder.
- **Shipped**: `SpellCooldowns.example.txt`, all comments, explaining the format and showing commented-out examples.
  The plugin reads only `SpellCooldowns.txt`, so a mod update never overwrites the player's entries, and an install
  behaves as if the file were empty (FR-022).
- **Format**: one entry per line, `<plugin>|<local form ID> = <seconds>`. `__` is accepted in place of `|`, as in the
  flat icon names, and the split is at the last separator. Spaces around tokens are ignored; `;` or `#` starts a
  comment; blank lines are skipped. The contract is [contracts/cooldown-file.md](contracts/cooldown-file.md).
- **When it is read**: at `kDataLoaded`, after `MagicConfig::Load`. Each entry resolves to a runtime FormID through
  `LookupForm`, so the map is keyed by FormID for the rest of the session.
- **Errors**: each bad line is skipped with an always-on warning naming the line number and the reason. A duplicate
  keeps the last value, with a warning. One always-on summary line gives the counts.
- **The parser** is split from the lookup: `ParseCooldownLine(std::string_view)` returns a plugin, a local ID and
  seconds, or an error, with no `RE::` type (Constitution VI, unit-testable).

**Alternatives considered**:
- **SimpleIni**: cannot report line numbers, and `|` in keys is unusual. Rejected.
- **A folder of files, one per mod**: closer to the icon folder, but the spec chose one file. Out of scope.
- **Ship `SpellCooldowns.txt` itself**: every mod update would erase the player's entries. Rejected.

## R7. The running cooldowns and the clock

**Findings**:
- **Frame entry**: `PollInputDevicesHook` calls `SpellSystemController::OnFrame(dt)` and then
  `HudController::OnFrame()` every frame, on the main thread, menus included. `dt` is wall-clock time clamped to 0.25 s
  (`InputController::CalculateDeltaTime`).
- **Pause**: `RE::UI::GameIsPaused()` is true while a menu that pauses the game is open (the Magic Menu included).
- **The HUD view** is built in `HudController::OnFrame` on the same thread, so it can read the store without a lock.
- **Load**: `src/plugin.cpp` handles `kPostLoadGame` by reloading the save's slots only.
  `SpellSystemController::NotifyLoadGame` (ForceExit + input reset) is called by `CastGuardEvents` on
  `TESLoadGameEvent` (`include/Adapters/Inbound/GameEventAdapter.h`). The first version of this research said it had
  no caller; the implementation found the caller (implementation log, T001).

**Decision**:
- **`SpellCooldowns`** (`Domain/SpellCooldowns.h`), a singleton with no `RE::` type:
  - **The running cooldowns**: `std::unordered_map<std::uint32_t, Entry{total, remaining}>`, at most a few dozen
    entries. The stream watches are not here: they live in `HandMode` (R2).
  - **The interface**: `Start` (a spell already running keeps its time, so a dual cast starts one cooldown),
    `Tick(dt)` (returns the spells that ended, for the log), `Get(id)`, `Clear()`, `Empty()`, and
    `ClearCount()`, which goes up by one at each `Clear()`, so the HUD can tell a clear from an end (R9).
- **The tick**: `SpellSystemController::OnFrame`, before `DispatchSlotEvents`, only when the patch is on and the game
  is not paused. A frame hitch above 0.25 s is lost time, at most one frame per hitch (SC-002 allows 0.2 s).
- **Clears**: `SpellSystemController::ClearSpellCooldowns(reason)` = `MagicState::DropCooldownStreams()` +
  `SpellCooldowns::Clear()`. Called from `src/plugin.cpp` on `kPostLoadGame` (every load, whatever `ok` says) and
  `kNewGame`, from `NotifyLoadGame` (which drops the watches before its `ForceExit`, so the exit's flush cannot start a
  cooldown during the load), and from `OnFrame` on the first frame the patch is seen off with entries or watches
  left.

**Alternatives considered**:
- **Extend `SlotCooldownTracker`**: it is per slot and driven by the voice timer. A spell cooldown belongs to the spell
  (FR-008), so a separate store keyed by spell is simpler. The tracker keeps shouts and powers unchanged (FR-014).
- **Game time** (like powers): waiting or sleeping would clear cooldowns. Rejected; real gameplay seconds match the
  request.

## R8. Blocking the slot (FR-007, FR-008, FR-009)

**Findings**:
- **`OnSlotPressed`** order: the shout branch, the "active slot pressed again" branch (second press of Press mode),
  then the overwrite of another active slot, then the magicka check, which exits the active session when the slot is
  unaffordable.
- **The spec wants** an ignored press: no exit, no gear change.

**Decision**: `MagicState::SlotSpellCooldown(slot)` returns the slot's longest-remaining spell cooldown (right and left
spells, the two-handed spell in the left entry). The check sits right after the "active slot pressed again" branch,
so a Press session can always be turned off, and before the overwrite. When on cooldown, the press returns an empty
`SlotPressAction` and logs `REFUSED`. Shout slots are not checked.

**Alternatives considered**:
- **Before every branch**: would stop the second press that turns a Press session off when one of its spells went on
  cooldown mid-session. Rejected.
- **In the input layer**: the input layer does not know spells. Rejected (Constitution I).

## R9. The HUD and the popup (FR-009, FR-010)

**Findings**:
- **The HUD** gets `onCooldown`, `justFinishedCooldown` and `cooldownProgress` per slot from `SlotCooldownTracker` in
  `HudController::OnFrame`, and `DrawSlotVisual` draws the look. `justFinishedCooldown` starts the pulse.
- **The popup** calls `DrawSlotVisual` without the cooldown arguments, so it shows no cooldown today, for shouts
  either.

**Decision**:
- **The HUD view**: for a spell slot with the patch on, `HudController` fills the three fields from
  `SlotSpellCooldown(slot)`: progress = 1 − remaining / total of the spell that ends last. `justFinishedCooldown` is
  set on the frame the slot goes from on cooldown to off, from a per-slot `wasOnSpellCooldown` array in the
  controller. Shout slots keep the tracker.
- **No pulse on a clear**: the controller keeps the last `SpellCooldowns::ClearCount()`. When it changes, the array
  is zeroed before the comparison, so a load, a new game or the patch turned off does not pulse every blocked slot.
- **The popup** passes `sv.onCooldown` and `sv.cooldownProgress` to `DrawSlotVisual` **only while the patch is on**,
  for every slot. With the patch on, shouts and powers on cooldown show it in the popup too, so the two places agree.
  With the patch off, the call is the one of today, so the popup is unchanged (FR-001, merge gate 3). The HUD look of
  shouts and powers is unchanged either way (FR-014).

**Alternatives considered**:
- **The popup shows cooldowns whatever the patch**: a small improvement for shouts and powers, but a visible change
  with the patch off, against FR-001 and Constitution V. Rejected.

## R10. The settings page

**Findings**:
- **Patches tab** (`DrawPatchesTab`): one checkbox and one tooltip per patch.
- **Pair rules** (spec 006): `BeginDisabled` / `EndDisabled` are always an unconditional pair, and `PushID` / `PopID`
  likewise.
- **Number fields**: `ImGuiMCP::InputFloat` is already used (`ModeWidgetWidth`).

**Decision**: under the new "Spell cooldowns" checkbox:
- **The table**: a 6-column table (type label + Novice … Master), one row per type, one `InputFloat` per cell with
  step 0.5, clamped to 0–600 and rounded to 0.5 on edit.
- **When the patch is off**: the table is inside an unconditional `BeginDisabled(!patch)` / `EndDisabled()` pair, and
  each row has its own `PushID` / `PopID`.
- **Saving**: "Apply changes" saves, as for the other settings.
- **Labels**: from `IntegratedMagic_Strings.txt` (FR-017).
