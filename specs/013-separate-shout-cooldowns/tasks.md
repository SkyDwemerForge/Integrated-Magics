---

description: "Task list for spec 013: separate cooldowns per shout"
---

# Tasks: Separate cooldowns per shout

**Input**: design documents in `specs/013-separate-shout-cooldowns/`: [plan.md](plan.md), [spec.md](spec.md),
[research.md](research.md), [data-model.md](data-model.md),
[contracts/shout-cooldown-behavior.md](contracts/shout-cooldown-behavior.md), [quickstart.md](quickstart.md).

**Tests**: no automated harness exists (Constitution VI), and the spec asks for none. Validation is by build checks,
plus in-game runs by the user, marked **(in-game, user)** and run through the quickstart.

**Organization**:
- **Foundational** (Phase 2): the flag, the ports, the per-shout store, the voice timer adapter and the strings.
  Every story needs them.
- **US1** (one shout does not block another, P1, MVP): the frame sync, the immediate writes after plugin equips, the
  slot gate, the tracker bypass, the clears and the menu toggle.
- **US2** (each shout's own length, P1): delivered by the US1 detection (the game's own value). This phase is the
  word-count log plus validation.
- **US3** (the HUD, P2): the shout slot fill, the pulse and the popup.
- **US4** (the game's shout key, P2): delivered by the US1 design (the game judges the voice slot's own time). This
  phase is validation only.
- **Coexistence** (FR-004) and **Polish**: the conflict check, the docs, the builds and the remaining quickstart.

## Format: `[ID] [P?] [Story] Description`

- **[P]**: can run in parallel (different files, no dependency on an unfinished task)
- **[Story]**: the user story a task belongs to (US1 to US4, see spec.md)

## Conventions for every code task

- **Style**:
  - identifiers, comments and log messages are in English;
  - `.clang-format` applies (Google-based, 4-space indent, 120 columns, indented namespaces);
  - the touched source files use **CRLF** line endings in the working tree; keep each file's endings;
  - `SKSE/Plugins/IntegratedMagic.ini` starts with a UTF-8 BOM; keep it.
- **Debug logs**: `MAGIC_DEBUG_LOG` (compiled in by the `debug` preset only, spec 010), with the `[Cooldown]` prefix and
  the texts of [shout-cooldown-behavior.md §5](contracts/shout-cooldown-behavior.md). A value used only by a debug log
  gets `[[maybe_unused]]`. The conflict warning uses `spdlog::warn` (always on).
- **Layers** (Constitution I):
  - `Domain/` writes only its own `ShoutCooldowns` store, never game state;
  - only `SpellSystemController` calls `VoiceTimer::Write`;
  - config is read through the `IPatchSettings` port functions (`ShoutCooldownsActive()`, `ShoutCooldownConflict()`),
    reached as `MagicConfigAdapter::Get()` like every patch flag; only `plugin.cpp` calls the adapter-only
    `SetShoutCooldownConflict`;
  - `UI/` only reads `HudView` and the port.
- **Untouched**:
  - the cast flow: `PumpAutomatic`, `PumpCastPhase`, `OnCasterInterrupt`, `OnSpellFired`;
  - `src/Adapters/Outbound/SyntheticInput*` and the shout dispatch;
  - the spell cooldown code (spec 012) except the popup condition (T024, extended per slot) and one tooltip text
    (T030);
  - `SpellSettingsDB`, `SaveSpellDB`, `extern/`, and the hooks (no new hook, no hook space).
- **No game call at DLL load**: the sync state is a function-local static or plain members with no `RE::` constructor
  (CLAUDE.md invariant, spec 010).
- **Pair rules** (CLAUDE.md, SKSE menu pair rule): `BeginDisabled` / `EndDisabled` are an unconditional pair, and a
  conditional style push/pop tests one `const` local computed before its control.
- **Patch not effective = today**: every new runtime path tests `MagicConfigAdapter::Get().ShoutCooldownsActive()`
  first and returns before any read or write of the game's timer (FR-001).
- **Build**:
  - **Commands**: from a dev shell (`Launch-VsDevShell.ps1 -Arch amd64`, then `$env:VCPKG_ROOT = "D:\vcpkg"`),
    `cmake --preset <release|debug>`, then `cmake --build build/<release|debug> 2>&1 | tee <log>`.
  - **New `.cpp` files**: found by `collect_project_files` (`cmake/sourcelist.cmake`), so reconfigure with `--fresh`
    after adding one.
  - **What gets installed**: each build copies its DLL to the MO2 mod folder, so build release first and **debug
    last** before an in-game run.
  - **Warnings**: count `warning C` in the log. Both presets must show 0 (merge gate 1).
- **clang-format**: `"D:\Program Files\Microsoft Visual Studio\18\Community\VC\Tools\Llvm\x64\bin\clang-format.exe" -i`
  on each changed `.h` / `.cpp`. Revert whitespace-only hunks it makes in code this feature does not touch.

---

## Phase 1: Setup

- [X] T001 Record the baseline in an "Implementation log" section at the end of
  `specs/013-separate-shout-cooldowns/tasks.md`:
  - **Branch and tree**: `git status` shows `feat/separate-shout-cooldowns`.
  - **No existing symbol**: `grep -rn "ShoutCooldowns\|VoiceTimer\|SeparateShoutCooldowns" src include` finds nothing.
  - **The write target**: `voiceRecoveryTime` is at `HighProcessData` + 0x18 in
    `extern/CommonLibVR-ng/include/RE/H/HighProcessData.h`, and `AIProcess::GetVoiceRecoveryTime` reads it
    (`extern/CommonLibVR-ng/src/RE/A/AIProcess.cpp`).
- [ ] T002 **(user)** Give the DLL file names of TISC and Individual Shout Cooldown Remake, read from their downloaded
  archives (`SKSE/Plugins/*.dll`), and record them in the implementation log (research R8).
  - **Blocking**: T029 (and so Phase 7) does not close without them, and the feature is not merged without them
    (FR-004, plan merge gates).
  - **Meanwhile**: T027 can be written and built with `IndividualizedShoutCooldowns.dll` only, with a
    `TODO(spec 013 R8)` comment on the list, which T029 removes.

---

## Phase 2: Foundational (Blocking Prerequisites)

**Purpose**: the flag, the ports, the store, the adapter and the strings. No visible change: nothing calls them yet.

- [X] T003 [P] Add the flag in `include/Config/Config.h` and `src/Config/Config.cpp`:
  - **The member**: `bool separateShoutCooldownsPatch{false};` after `spellCooldownsPatch`.
  - **Load**: `separateShoutCooldownsPatch = _getBool(ini, "Patches", "SeparateShoutCooldownsPatch", false);` next to
    line 167. A missing key means `false`.
  - **Save**: `ini.SetBoolValue("Patches", "SeparateShoutCooldownsPatch", separateShoutCooldownsPatch);` next to
    line 224.
- [X] T004 [P] Add `SeparateShoutCooldownsPatch = false` under `[Patches]` in `SKSE/Plugins/IntegratedMagic.ini`, after
  `SpellCooldownsPatch` (keep the UTF-8 BOM and the file's line endings).
- [X] T005 Add the port and the adapter in `include/Config/Ports/PatchSettings.h`, `include/Config/ConfigAdapter.h` and
  `src/Config/ConfigAdapter.cpp` (after T003). Constitution I: every layer reads these through the port.
  - **The port** `IPatchSettings`, three pure virtuals after `SpellCooldownsEnabled()` (add `#include <string_view>`):
    - `[[nodiscard]] virtual bool SeparateShoutCooldowns() const = 0;`: the stored flag;
    - `[[nodiscard]] virtual bool ShoutCooldownsActive() const = 0;`: the effective state. Every runtime path reads
      this one, never the raw flag;
    - `[[nodiscard]] virtual std::string_view ShoutCooldownConflict() const = 0;`: the conflicting DLL, empty = none.
  - **The adapter** `MagicConfigAdapter` implements them (`override`):
    - `SeparateShoutCooldowns()` returns `Cfg().separateShoutCooldownsPatch`;
    - `ShoutCooldownsActive()` returns `SeparateShoutCooldowns() && _shoutCooldownConflict.empty()`;
    - `ShoutCooldownConflict()` returns `_shoutCooldownConflict`.
  - **Adapter only** (not on the port): `void SetShoutCooldownConflict(std::string name)`, backed by a private
    `std::string _shoutCooldownConflict` (empty = none). Called once by `plugin.cpp` at `kDataLoaded` (T027).
- [X] T006 [P] Create `include/Domain/ShoutCooldowns.h` and `src/Domain/ShoutCooldowns.cpp`. Namespace
  `IntegratedMagic`, **no `RE::` type** (data-model §1–§3), modeled on `include/Domain/SpellCooldowns.h`:
  - `struct ShoutCooldownEntry { float totalSecs{0.f}; float remainingSecs{0.f}; int words{-1}; };`
  - `struct EndedShoutCooldown { std::uint32_t shoutID{0}; float totalSecs{0.f}; };`
  - `struct SlotShoutCooldownInfo { bool onCooldown{false}; std::uint32_t shoutID{0}; float remainingSecs{0.f}; float totalSecs{0.f}; float progress{1.f}; };`
  - `class ShoutCooldowns` (singleton `Get()`, private ctor):
    - `bool Start(std::uint32_t id, float secs, int words)`: `secs <= 0` or `id == 0` does nothing and returns false.
      An existing entry is **replaced** (data-model §1). Sets `totalSecs = remainingSecs = secs`.
    - `void Seed(std::uint32_t id, float remainingSecs, float totalSecs, int words)`: like `Start`, with
      `totalSecs = std::max(totalSecs, remainingSecs)`.
    - `std::vector<EndedShoutCooldown> Tick(float dt)`: subtracts `dt` from each entry, and removes and returns those
      that reach `<= 0`.
    - `std::optional<ShoutCooldownEntry> Get(std::uint32_t id) const`.
    - `std::size_t Clear()`: empties the map, `++_clearCount`, and returns the count before.
    - `bool Empty() const noexcept` and `std::uint32_t ClearCount() const noexcept`.
  - Invariant to keep: `0 < remainingSecs <= totalSecs` for every stored entry.
- [X] T007 [P] Create `include/Adapters/Outbound/VoiceTimer.h` and `src/Adapters/Outbound/VoiceTimer.cpp` (namespace
  `IntegratedMagic::VoiceTimer`; contract §6):
  - **Access**: one private helper `HighProcessData* High(RE::PlayerCharacter*)` returning
    `player->GetActorRuntimeData().currentProcess` → `high`, or `nullptr`.
  - `float Read(RE::PlayerCharacter*)`: `high->voiceRecoveryTime`, 0 when there is no high process.
  - `void Write(RE::PlayerCharacter*, float secs)`: `high->voiceRecoveryTime = std::max(secs, 0.f)`. No-op without a
    high process.
  - `std::optional<UsedShout> CurrentShout(RE::PlayerCharacter*)`, with `struct UsedShout { RE::FormID shoutID; int words; };`:
    - `high->currentShout` when set, with `words = to_underlying(currentShoutVariation) + 1` when the variation is
      0..2;
    - else `selectedPower` when it is a `TESShout`, with `words = -1`;
    - else `std::nullopt`.
  - `RE::TESForm* VoiceForm(RE::PlayerCharacter*)`: `GetActorRuntimeData().selectedPower`.
  - `int InferWords(RE::FormID shoutID, float totalSecs)` and `float InferTotal(RE::FormID shoutID, float remaining)`:
    the closest `variations[i].recoveryTime × kShoutRecoveryMult`, as `InferUsedVariation` in
    `src/Domain/SlotCooldownTracker.cpp` (`InferTotal` takes the closest total that is `>= remaining`). Return `-1` /
    `remaining` when the shout is not found.
- [X] T008 [P] Add three keys in `SKSE/Plugins/IntegratedMagic_Strings.txt`, after `Tooltip_SpellCooldowns` (line
  136), in its `Key=Value` format with `\n` for line breaks:
  - `Item_SeparateShoutCooldowns=Separate shout cooldowns`
  - `Tooltip_SeparateShoutCooldowns=When enabled, each shout has its own cooldown: using one shout does not block the others.\nApplies to every shout you use, from a slot or with the game's shout key.\nPowers are unchanged.`
  - `Warn_ShoutCooldownModDetected=Disabled: this mod already gives shouts separate cooldowns:`
    (the menu appends the DLL name, T028).
- [X] T009 Build `release` then `debug` (with `--fresh`, new `.cpp` files). 0 warnings in both. Record in the
  implementation log.

**Checkpoint**: everything compiles. Nothing calls the new code yet, so the game behaves as on `main`.

---

## Phase 3: User Story 1 - Using one shout does not block another (Priority: P1) 🎯 MVP

**Goal**: with the patch on, using one shout blocks only that shout, from slots and with the game's key. Off, the game
behaves exactly as on `main`.

**Independent Test**: quickstart §1 (baseline, patch off) and §2 (two shouts in two slots, each mode).

- [X] T010 [US1] Add `[[nodiscard]] SlotShoutCooldownInfo SlotShoutCooldown(int slot) const;` to `MagicState` in
  `include/Domain/State.h` (next to `SlotSpellCooldown`, line 179, and include `Domain/ShoutCooldowns.h`). Implement it
  in `src/Domain/MagicStatePump.cpp` right after `SlotSpellCooldown`:
  - **Off cases**: return off when `!Config::MagicConfigAdapter::Get().ShoutCooldownsActive()`, when
    `!Slots::IsShoutSlot(slot)`, or when the store is empty.
  - **The lookup**: `id = Slots::GetSlotShout(slot)`, then `ShoutCooldowns::Get().Get(id)`. Powers never have an
    entry (only `TESShout` IDs are started, T012).
  - **The fill**: `onCooldown`, `shoutID`, `remainingSecs`, `totalSecs`, and
    `progress = totalSecs > 0 ? clamp(1 - remaining / total, 0, 1) : 1`.
- [X] T011 [US1] The slot gate in `src/Domain/MagicStateSlot.cpp`, in the `if (Slots::IsShoutSlot(slot))` branch
  (around line 245):
  - **Placement**: right **after** the "active slot pressed again" block (which ends with `return action;`), and
    **before** `if (_session.active && slot != _session.activeSlot)`.
  - **The gate**: `if (const auto scd = SlotShoutCooldown(slot); scd.onCooldown) { MAGIC_DEBUG_LOG("[Cooldown] shout slot={} press REFUSED: shout={:#010x} remaining={:.1f}s/{:.1f}s", ...); return action; }`.
    No gear change, no session change (FR-005).
  - **The old early exit** (`(Hold || Automatic) && !_shout.isPower && e.player->GetVoiceRecoveryTime() > 0.f`): prefix
    it with `!Config::MagicConfigAdapter::Get().ShoutCooldownsActive() &&`, so it only runs with the patch not
    effective (research R5). Its body is unchanged.
- [X] T012 [US1] Add the frame sync in `src/Application/SpellSystemController.cpp` and declare it in
  `include/Application/SpellSystemController.h` (research R2–R4, R7; data-model §4, §7).
  - **The reason type**: in `include/Application/SpellSystemController.h`, namespace `Application`,
    `enum class ShoutSyncReason : std::uint8_t { PatchOn, Load, NewGame, PatchOff };` and
    `constexpr std::string_view ToString(ShoutSyncReason r)` returning `"patch on"`, `"load"`, `"new game"`,
    `"patch off"` (data-model §4). No reason is ever kept as a pointer.
  - **The sync state**: a file-local struct in the anonymous namespace, reached through a function-local static
    `VoiceSync& Sync()`. Fields: `float lastWritten{-1.f}`, `float gameEquivalentSecs{0.f}`,
    `RE::FormID lastVoiceFormID{0}`, `bool wasActive{false}`, `ShoutSyncReason seedReason{ShoutSyncReason::PatchOn}`.
  - **`void UpdateShoutCooldowns(float dt) const`** (private), in this order:
    1. `active = ShoutCooldownsActive()`.
    2. **Off**: if `!active`:
       - if `wasActive`: write `gameEquivalentSecs` with `VoiceTimer::Write` (when there is a player), log
         `patch off -> voice timer=<s>s (game-equivalent)`, then `ClearShoutCooldowns(ShoutSyncReason::PatchOff)`;
       - then set `wasActive = false` and return.
    3. **The on edge**: if `!wasActive`, set `wasActive = true`, `lastWritten = -1`,
       `seedReason = ShoutSyncReason::PatchOn`.
    4. No player: return. Then `paused = ui && ui->GameIsPaused()` (`RE::UI::GameIsPaused` is not `const`; take a
       non-const `ui`), and `game = VoiceTimer::Read(player)`.
    5. **Seed** when `lastWritten < 0`:
       - wait for an unpaused frame (return while paused);
       - if `game > 0.05f` and `used = VoiceTimer::CurrentShout(player)` has a value (the shout that started the
         timer: `high->currentShout`, else the voice slot's shout, research R7):
         `Seed(id, game, VoiceTimer::InferTotal(id, game), words)` with `words = used->words`, or
         `InferWords(id, game)` when that is -1, and log
         `shout seeded (<ToString(seedReason)>): shout=<id> remaining=<r>s total=<t>s source=<currentShout|voice>`;
       - otherwise log `shout seed: nothing (timer=<s>s voice=<id|none>)`;
       - then set `gameEquivalentSecs = game`, `lastWritten = game`, `lastVoiceFormID = 0`, and return.
    6. **A rise**: when `game > lastWritten + 0.05f`:
       - with `used = VoiceTimer::CurrentShout(player)`: `ShoutCooldowns::Get().Start(used->shoutID, game, words)`,
         where `words` is `used->words`, or `InferWords(id, game)` when that is -1; log
         `shout start: shout=<id> words=<n|?> total=<s>s source=<currentShout|voice>`;
       - without one: log `shout rise ignored: value=<s>s voice=<id|none> (no shout)`;
       - in both cases `gameEquivalentSecs = game` and `lastWritten = game`.
    7. **The clock**: when `!paused`, `for (e : ShoutCooldowns::Get().Tick(dt))` log
       `shout end: shout=<id> after <s>s`, then `gameEquivalentSecs = max(0, gameEquivalentSecs - dt)`.
  - **`void WriteVoiceTimer(std::optional<RE::TESForm*> voice) const`** (private). `std::nullopt` means "read the voice
    slot from the game"; a value, `nullptr` included, means "this is what the plugin just left in the voice slot":
    1. Return when `!ShoutCooldownsActive()`, `lastWritten < 0` (seed pending) or no player.
    2. `form = voice ? *voice : VoiceTimer::VoiceForm(player)`.
    3. **Do not hide a rise**: if `VoiceTimer::Read(player) > lastWritten + 0.05f`, return. The next frame's step 6
       detects it.
    4. **The target**: for a `TESShout`, its store entry's `remainingSecs`, or 0 without an entry; otherwise (a power
       or nothing) `gameEquivalentSecs`.
    5. **The write**: `VoiceTimer::Write(player, target)` when `|Read − target| > 0.001f`; then `lastWritten = target`.
    6. **The log**: when the form ID differs from `lastVoiceFormID`, log
       `voice timer: voice=<id|none> -> <s>s (<shout|game-equivalent>)`, or the `plugin equip` form of the line when
       `voice` has a value; then update `lastVoiceFormID`.
  - **`void ClearShoutCooldowns(ShoutSyncReason reason) const`** (public, next to `ClearSpellCooldowns`):
    `n = Clear()`; `lastWritten = -1`; `gameEquivalentSecs = 0`; `lastVoiceFormID = 0`; `seedReason = reason`; log
    `shout cooldowns cleared (<ToString(reason)>): <n>` when `n > 0`. Do **not** touch `wasActive`.
- [X] T013 [US1] Wire the sync into `SpellSystemController::OnFrame` in `src/Application/SpellSystemController.cpp`
  (after T012):
  - **First**: call `UpdateShoutCooldowns(dt)` right after `UpdateSpellCooldowns(dt)`, before
    `ConsumeInputExitRequests()`.
  - **Last**: call `WriteVoiceTimer(std::nullopt)` as the last statement of `OnFrame`, **outside** the
    `if (!inputBlocked)` block, so it also runs in menus (a shout equipped in a paused menu gets its time at once).
- [X] T014 [US1] Write at once after each plugin voice equip in `src/Application/SpellSystemController.cpp` (research
  R4):
  - **In `DispatchSlotEvents`**: right after `if (action.shoutToEquip) MagicAction::EquipShoutInVoice(...)`, and
    before `if (action.startShoutDispatch) DispatchShout(1.0f, 0.0f)`, call `WriteVoiceTimer(action.shoutToEquip)`
    when `action.shoutToEquip` is set.
  - **In `ExecuteRestoreSnapshotPlan`**: at the end of the `if (plan.clearVoiceShout)` block, after the optional
    `EquipShoutInVoice(player, plan.equipVoiceForm)`, call `WriteVoiceTimer(plan.equipVoiceForm)` (it may be
    `nullptr`: the voice slot was left empty).
- [X] T015 [US1] Stop `SlotCooldownTracker` from reading the plugin's own writes as shout uses (research R6), in
  `include/Domain/SlotCooldownTracker.h` and `src/Domain/SlotCooldownTracker.cpp`:
  - **The signature**: `void Update(float dt, bool trackVoiceTimer = true);`.
  - **When `trackVoiceTimer` is false**:
    - start nothing from the tracker's own `justStarted` test, which cannot tell a game rise from a plugin write
      (equipping a power writes the game-equivalent time). The `justStarted` body moves to a private
      `StartFromVoiceTimer(value, powersOnly)`; a new public `NoteVoiceRise(float value)` runs it with
      `powersOnly = true`, and the controller calls it on a real rise with no shout in the voice slot (T012 step 6).
      So a power used with the game's key keeps its slot timer (research R2, R6, FR-010, quickstart §7.4);
    - in the slot loop, reset every slot with `trackedFormID != 0 && !isPower` to `{}`, with no `justFinished`;
    - keep the power path (`isPower` slots tick down and finish as today);
    - still set `_prevRemainingCooldown = currentRemaining` at the end.
  - **The caller**: in `src/Application/HudController.cpp` line 155, call
    `Update(dt, !IntegratedMagic::Config::MagicConfigAdapter::Get().ShoutCooldownsActive())`.
  - **Patch off**: the behavior is byte-for-byte today's.
- [X] T016 [US1] The clears, in `src/plugin.cpp` and `src/Application/SpellSystemController.cpp`:
  - **`kPostLoadGame`**: `ClearShoutCooldowns(Application::ShoutSyncReason::Load)` next to
    `ClearSpellCooldowns("load")` (line 119).
  - **`kNewGame`**: `ClearShoutCooldowns(Application::ShoutSyncReason::NewGame)` next to line 194.
  - **`NotifyLoadGame()`**: `ClearShoutCooldowns(ShoutSyncReason::Load)` after `ClearSpellCooldowns("load")`.
  - **Effect**: the next unpaused frame seeds from the loaded game timer (research R7).
- [X] T017 [US1] The toggle in `src/UI/MENU.cpp`: add `void DrawSeparateShoutCooldownsPatch(IntegratedMagic::MagicConfig& cfg, bool& dirty)`
  next to `DrawSpellCooldownsPatch` (line 1334), and call it right after `DrawSpellCooldownsPatch(cfg, dirty);` (line
  1485). For now it holds only the checkbox and its tooltip, as in `DrawSpellCooldownsPatch`:
  - the label is `S::Get("Item_SeparateShoutCooldowns", "Separate shout cooldowns")`;
  - the tooltip is `S::Get("Tooltip_SeparateShoutCooldowns", <the T008 text>)`;
  - it writes `cfg.separateShoutCooldownsPatch` and sets `dirty = true`;
  - the conflict state is added in T028.
- [X] T018 [US1] Build `release` then `debug`, 0 warnings in both. Static checks, recorded in the implementation log:
  - `VoiceTimer::Write` is called only from `src/Application/SpellSystemController.cpp`;
  - `ShoutCooldowns::Get().Start` / `Seed` / `Tick` / `Clear` are called only from `SpellSystemController.cpp`;
  - `git diff` shows no change to `PumpAutomatic`, `PumpCastPhase`, `OnCasterInterrupt`, `OnSpellFired` or
    `SyntheticInput*`.
- [ ] T019 [US1] **(in-game, user)** Quickstart §1 (baseline, patch off, the dual-cast regression included) and §2
  (each mode). Record the results and any surprise in the log lines in the implementation log.

**Checkpoint**: MVP. Separate shout cooldowns work from slots; the HUD still shows shout cooldowns the old way until
US3.

---

## Phase 4: User Story 2 - Each shout's cooldown has its own length (Priority: P1)

**Goal**: each cooldown lasts what the game would give that shout alone (words × Shout Recovery multiplier).

**Independent Test**: quickstart §4 (1, 2 and 3 words; the Amulet of Talos; Slow Time; a paused menu).

- [X] T020 [US2] Check, in `src/Application/SpellSystemController.cpp`, that the `shout start` line carries the word
  count: `CurrentShout`'s variation (+1), else `VoiceTimer::InferWords`. Also check that `total` is the game's value
  read at the rise, never a value worked out from the shout's record (research R2). Fix it if T012 differs.
- [ ] T021 [US2] **(in-game, user)** Quickstart §4.1–§4.4. Record the measured lengths against the patch-off lengths.
  - **Over 0.2 s off in §4.3 (Slow Time)**: apply the R3 alternative (the game's own count-down as the clock for the
    equipped shout) and note it in `research.md` R3.

**Checkpoint**: lengths match the game's.

---

## Phase 5: User Story 3 - The HUD shows each shout's own cooldown (Priority: P2)

**Goal**: every shout slot shows its own shout's timer, in the HUD and the popup; the same shout in two slots shows
in both.

**Independent Test**: quickstart §5 (three shouts in a row, a shared shout, a late assignment, the meter, the popup).

- [X] T022 [US3] Fill the shout slots in `src/Application/HudController.cpp`, in the slot loop (around line 175), after
  the `SlotCooldownTracker` fill:
  - **The view field**: add `bool onShoutCooldown{};` to `SlotView` in `include/UI/HudView.h`, after `onCooldown`
    (data-model §8).
  - **The fill**: `if (IntegratedMagic::Slots::IsShoutSlot(i))`, read `scd = MagicState::Get().SlotShoutCooldown(i)`.
    When `scd.onCooldown`, set `onCooldown = true`, `onShoutCooldown = true` and `cooldownProgress = scd.progress`.
    Powers never get an entry, so a power slot's fields come from `SlotCooldownTracker` only.
  - **The pulse**: `justFinishedCooldown = true` when `s_wasOnShoutCooldown[i] && !scd.onCooldown`; then
    `s_wasOnShoutCooldown[i] = scd.onCooldown`.
  - **No pulse on a clear**: before the loop, reset `s_wasOnShoutCooldown` to all false when
    `ShoutCooldowns::Get().ClearCount()` changed. This mirrors the `s_wasOnSpellCooldown` / `s_lastClearCount` code
    above it, with its own statics.
- [X] T023 [US3] Check the late assignment: a shout already on cooldown, assigned to a slot in the popup, shows on that
  slot the next frame. `SlotShoutCooldown` reads `Slots::GetSlotShout` every frame, so no code is expected; record it.
- [X] T024 [US3] The popup in `src/UI/Popupdrawer.cpp` (line 364 and the `DrawSlotVisual` call below it), per slot,
  so power and spell slots look as today (FR-008, FR-010):
  - keep `showCooldowns` (the spell cooldown patch) as it is;
  - in the slot loop, `const bool slotCooldown = (showCooldowns && sv.onCooldown) || sv.onShoutCooldown;`, and pass
    `slotCooldown` and `slotCooldown ? sv.cooldownProgress : 0.f` to `DrawSlotVisual`;
  - extend the comment above `showCooldowns` with "a shout slot also shows its own cooldown with separate shout
    cooldowns (spec 013, R6)".
  - No config read is added to the UI: `onShoutCooldown` is only set while the patch is effective.
- [ ] T025 [US3] Build `release` then `debug`, 0 warnings. **(in-game, user)** Quickstart §5.1–§5.4. Record what the
  game's meter shows in §5.3 (research R9) in the implementation log.

**Checkpoint**: the HUD and the popup show per-shout timers.

---

## Phase 6: User Story 4 - Shouts used outside the slots (Priority: P2)

**Goal**: the game's own shout key follows the same per-shout cooldowns.

**Independent Test**: quickstart §3.

- [ ] T026 [US4] **(in-game, user)** Quickstart §3.1–§3.4.
  - **If §3.4 shows a shout on cooldown being shouted** (the one-frame window of research R1), stop and plan the equip
    hook fallback:
    - hooks on `ActorEquipManager::EquipShout` / `UnequipShout` that call `WriteVoiceTimer`;
    - bump `kCallHookCount` per the hook space policy in `.claude/CLAUDE.md`;
    - record the change in `plan.md` Complexity Tracking.

**Checkpoint**: one rule for slots and the game's key.

---

## Phase 7: Coexistence (FR-004)

**Purpose**: never act together with another per-shout cooldown mod.

- [X] T027 Detect a conflicting mod in `src/plugin.cpp` (research R8):
  - **The list**: an anonymous-namespace `constexpr std::array<std::wstring_view, N> kShoutCooldownModDlls{L"IndividualizedShoutCooldowns.dll", /* T002 names */}`
    with a comment naming research R8.
  - **The check**: at `kDataLoaded`, before `MENU::Register()`, the first name with `GetModuleHandleW(name) != nullptr`
    goes to `MagicConfigAdapter::Get().SetShoutCooldownConflict(<narrow name>)`, and
    `spdlog::warn("[Cooldown] separate shout cooldowns disabled: {} detected", name)`.
  - **No hit**: no log line.
- [X] T028 Show the conflict in `DrawSeparateShoutCooldownsPatch` (`src/UI/MENU.cpp`, T017):
  - **The state**: `const std::string_view conflict = MagicConfigAdapter::Get().ShoutCooldownConflict();` and
    `const bool hasConflict = !conflict.empty();`, both before the checkbox.
  - **The checkbox**: wrap it in an unconditional `ImGuiMCP::BeginDisabled(hasConflict)` / `ImGuiMCP::EndDisabled()`
    pair.
  - **The warning**: after the pair, `if (hasConflict)` call
    `ImGuiMCP::TextColored(ImGuiMCP::ImVec4{1.0f, 0.6f, 0.2f, 1.0f}, "%s %.*s", S::Get("Warn_ShoutCooldownModDetected", "Disabled: this mod already gives shouts separate cooldowns:").c_str(), static_cast<int>(conflict.size()), conflict.data())`.
    If `ImVec4` is not in the `ImGuiMCP` namespace in `extern/SKSEMenuFramework/SKSEMenuFramework.h`, use the type that
    `TextColored` takes there.
- [ ] T029 **Needs T002.** Put the two DLL names from T002 in `kShoutCooldownModDlls` and remove the
  `TODO(spec 013 R8)` comment. Build `release` then `debug`, 0 warnings. **(in-game, user)** Quickstart §8 with each
  mod. Record the DLL name the log prints. Phase 7 does not close, and the feature is not merged, before this task is
  done (FR-004).

---

## Phase 8: Polish & Cross-Cutting Concerns

- [X] T030 [P] Update the spell cooldown tooltip, which says shouts keep the game's cooldowns:
  - **In `src/UI/MENU.cpp`** (`Tooltip_SpellCooldowns` fallback, around line 1343): change the last line to
    "Shouts and powers are not affected; see Separate shout cooldowns for shouts."
  - **In `SKSE/Plugins/IntegratedMagic_Strings.txt`** (line 136): the same text.
- [X] T031 [P] Document the feature in `.claude/CLAUDE.md`:
  - **A new section** "Separate shout cooldowns (spec 013)", after "Spell cooldowns (spec 012)":
    - the swap technique;
    - detection by a rise, the clock, what is written for a shout and for a power or nothing;
    - the immediate writes after plugin equips;
    - the gate and the old early exit;
    - the tracker bypass;
    - the seed, the clears and the off edge;
    - the conflict list;
    - the log lines.
  - **The tables**:
    - "Key singletons": add `IntegratedMagic::ShoutCooldowns::Get()`;
    - "Outbound adapters": add `VoiceTimer`;
    - `PatchSettings`: add `SeparateShoutCooldownsPatch` and the port functions `ShoutCooldownsActive()` /
      `ShoutCooldownConflict()`;
    - "HUD / UI": `SlotView::onShoutCooldown` and the popup rule.
  - **"Common tasks → files"**: a row "A shout is blocked wrongly, or one shout blocks another (separate shout
    cooldowns)", pointing at the files of plan.md and "check the `[Cooldown] shout` / `voice timer` lines first".
  - **Invariants**:
    - only `SpellSystemController` writes the game's voice timer, and only while `ShoutCooldownsActive()`;
    - a plugin equip or restore of the voice slot is followed by `WriteVoiceTimer(<form>)` in the same call.
  - **Spec 012 text**: the spell cooldown section says "Shouts and powers keep the game's own cooldowns"; add "unless
    separate shout cooldowns are on (spec 013)".
- [X] T032 Run clang-format on every changed `.h` / `.cpp`, revert whitespace-only hunks in code this feature does not
  touch, and check that every touched source file is still CRLF.
- [X] T033 Final builds, `release` then **`debug` last**: 0 warnings, 0 errors in both. Static checks, recorded in the
  implementation log:
  - **The menu pair**: the `BeginDisabled(hasConflict)` / `EndDisabled()` pair in `DrawSeparateShoutCooldownsPatch`
    is unconditional;
  - **The T018 checks** still hold;
  - **No static object reaches the game at DLL load**: no namespace-scope `RE::` object was added.
- [ ] T034 **(in-game, user)** Quickstart §6 (load, new game, toggles, the seed after a shout swap in §6.5), §7
  (powers from a slot and from the game's key, NPCs, the spell cooldown patch together) and §9 (cancelled shouts).
  Record in the implementation log:
  - the game version the run used (quickstart §0, FR-017);
  - which branch §6.1 took (does the game save its timer?), and update `research.md` R7 with the answer;
  - the final status. When everything passes, set `spec.md` **Status** to "Implemented and validated in game
    (<date>)".

---

## Dependencies & Execution Order

### Phase dependencies

- **Setup (Phase 1)**: none. T002 is the user's: T027 can start without it, but T029 (Phase 7) and the merge need it.
- **Foundational (Phase 2)**: after Setup. Blocks every story.
- **US1 (Phase 3)**: after Phase 2. Everything else builds on it.
- **US2 (Phase 4)**: after US1 (T012 holds the detection). Validation-led.
- **US3 (Phase 5)**: after US1 (needs `SlotShoutCooldown`, T010, and the store being filled, T012). Independent of
  US2.
- **US4 (Phase 6)**: after US1. Validation only.
- **Coexistence (Phase 7)**: after Phase 2 (T005) and T017. Independent of US2–US4.
- **Polish (Phase 8)**: after every phase it documents or validates.

### Within phases

- T003 → T005 (the port reads the member).
- T006, T007 → T010–T016.
- T010 → T011 (the gate uses the query).
- T012 → T013, T014.
- T017 → T028.
- T002 → T029.

### Parallel opportunities

- **Phase 2**: T003, T004, T006, T007 and T008 touch different files and can run together. T005 follows T003.
- **Phase 3**: T010/T011 (Domain), T015 (tracker) and T017 (menu) touch different files and can run alongside
  T012–T014 (controller) once Phase 2 is done. T016 touches `plugin.cpp` and the controller's `NotifyLoadGame`, so
  run it after T012.
- **After US1**: Phases 4, 5 and 7 can run in parallel (different files, except T022 and T015 both being in
  `HudController.cpp`, which T015 has already finished).
- **Phase 8**: T030 and T031 can run in parallel.

### Parallel example: Phase 2

```text
Task: "T003 Add the flag in include/Config/Config.h and src/Config/Config.cpp"
Task: "T006 Create include/Domain/ShoutCooldowns.h and src/Domain/ShoutCooldowns.cpp"
Task: "T007 Create include/Adapters/Outbound/VoiceTimer.h and src/Adapters/Outbound/VoiceTimer.cpp"
Task: "T008 Add three keys in SKSE/Plugins/IntegratedMagic_Strings.txt"
```

### Parallel example: after US1

```text
Task: "T022 Fill the shout slots in src/Application/HudController.cpp"
Task: "T027 Detect a conflicting mod in src/plugin.cpp"
Task: "T020 Check the shout start line in src/Application/SpellSystemController.cpp"
```

---

## Implementation Strategy

### MVP first (User Story 1)

1. Phase 1 and Phase 2.
2. Phase 3 (US1), then **stop and validate** with quickstart §1 and §2. Shout slots no longer block each other; the HUD
   still uses the old shout display.

### Incremental delivery

1. **US1**: separate cooldowns work, from slots and the game's key.
2. **US2**: the lengths are confirmed against vanilla, and the clock is adjusted if Slow Time requires it.
3. **US3**: per-shout timers in the HUD and the popup.
4. **US4**: the game's key is confirmed, with the hook fallback only if §3.4 fails.
5. **Coexistence**: the conflict check and the greyed toggle, closed once T002 gives the missing DLL names.
6. **Polish**: the docs, formatting, the final builds and the remaining quickstart (§6, §7, §9).

### Notes

- Every in-game run uses the **debug** build, built last (spec 010).
- Commit after each phase with Conventional Commits, for example
  `feat(Shout): :sparkles: separate cooldown per shout (spec 013)`.
- Stop at any checkpoint to validate the story on its own.

---

## Implementation log

### 2026-12-07: first implementation pass (`/speckit-implement`)

**T001, the baseline**:
- branch `feat/separate-shout-cooldowns`; `grep -rn "ShoutCooldowns|VoiceTimer|SeparateShoutCooldowns" src include` found
  nothing before the change;
- `HighProcessData`: `currentShout` at 0x08, `currentShoutVariation` at 0x10, `voiceRecoveryTime` at 0x18;
  `AIProcess::GetVoiceRecoveryTime` returns `high ? high->voiceRecoveryTime : 0`.

**Builds** (T009, T018, T025 build part, T029 build part, T033): `release` then `debug`, `--fresh` after the new `.cpp`
files. Every run: exit 0, **0 warnings**, 0 errors in both presets. The last build is `debug`, so its DLL is the one
installed in the MO2 mod folder.

**Static checks** (T018, T033):
- `VoiceTimer::Write` is called only in `src/Application/SpellSystemController.cpp` (the off edge and `WriteVoiceTimer`);
- `ShoutCooldowns` `Start` / `Seed` / `Tick` / `Clear` are called only there; `MagicStatePump.cpp` and
  `HudController.cpp` only read it;
- `git diff` changes nothing in `PumpAutomatic`, `PumpCastPhase`, `OnCasterInterrupt`, `OnSpellFired` or
  `SyntheticInput*`; `MagicStatePump.cpp` only gains `SlotShoutCooldown`;
- the `BeginDisabled(hasConflict)` / `EndDisabled()` pair in `DrawSeparateShoutCooldownsPatch` is unconditional;
- no namespace-scope object reaches the game: the sync state is a function-local static, and the only new
  namespace-scope object is the `constexpr` DLL name array in `plugin.cpp`.

**T020**: the `shout start` line takes the words from `currentShoutVariation` + 1, else `InferWords`; `total` is the
game's value read at the rise. No change needed.

**T023**: `SlotShoutCooldown` reads `Slots::GetSlotShout` every frame, so a late assignment shows at once. No code.

**T032**: clang-format applied to the new files and to the changed code only. Its other suggestions, in code this
feature does not touch (`MagicStatePump.cpp`, older lines of `SlotCooldownTracker.cpp`), were not applied. Every
touched source file is CRLF; the INI keeps its UTF-8 BOM.

**Choices made during the implementation** (recorded in research R2, R4, R6, R7, data-model section 4, contract section 6):
- **The tracker's power start** (T015): the tracker no longer starts anything from its own rise test while the patch is
  effective, because a plugin write (a power equipped while the game-equivalent time runs) looks like a rise. The
  controller calls `SlotCooldownTracker::NoteVoiceRise` on a real rise with no shout in the voice slot instead.
- **A power in the voice slot** is never a shout at a rise, even if `currentShout` still names an older shout.
- **The off edge** writes the game-equivalent time only if the plugin had taken the timer over (seed done). Turning the
  patch on and off in the same paused menu leaves the game's own value.
- **`pluginVoiceThisFrame`**: the end-of-frame write uses the form the plugin equipped in that frame, so it never
  depends on when the game updates `selectedPower`.
- **`UsedShout::fromCurrentShout`**, for the `source=` field of the `shout start` and `shout seeded` lines.

**T035** (convergence, 2026-12-07): a `VoiceLabel` helper prints `none` for an empty voice slot in the `shout seed:
nothing`, `shout rise ignored` and `voice timer` lines (the `plugin equip` form too, since a restore can leave the
slot empty). Builds `release` then `debug`: exit 0, 0 warnings in both.

**Patch off, every shout slot on cooldown** (user report, 2026-12-07):
- **The problem**: with the patch off, only the slot whose shout was used showed the cooldown, though the game's single
  timer blocks every shout. `SlotCooldownTracker` tracked only the first slot holding the voice slot's form.
- **The fix**: `SlotCooldownTracker` keeps one `VoiceCooldown` (shout, variation, total):
  - set at the timer's start, at a rise while it runs, or on the first frame it runs unseen (patch just turned off);
  - the shout is `high->currentShout`, else the voice slot's shout, and the total is its shortest variation not
    below the remaining time;
  - every slot holding a shout follows the timer with that total, a shout assigned mid-cooldown included, and all of
    them pulse at the end.
- **Unchanged**: power slots; the bypass while the patch is effective (shout slots reset, `_voice` cleared).
- **Log**: `[Cooldown] voice cooldown start: shout=<id> variation=<n> remaining=<s>s total=<s>s (every shout slot)`
  replaces the per-slot `shout start`.
- **Builds**: `release` then `debug`, exit 0, 0 warnings in both.

**Open**:
- **T002 (user)**: the TISC and Individual Shout Cooldown Remake DLL names. `kShoutCooldownModDlls` holds
  `IndividualizedShoutCooldowns.dll` only, with a `TODO(spec 013 R8)` comment. T029 and the merge wait for it.
- **In game (user)**: T019 (quickstart §1, §2), T021 (§4), T025 (§5), T026 (§3), T029 (§8), T034 (§6, §7, §9).


## Phase 9: Convergence

- [X] T035 Print `none` instead of `0x00000000` for an empty voice slot in the `[Cooldown] shout seed: nothing`, `shout rise ignored` and `voice timer: voice=` debug lines in `src/Application/SpellSystemController.cpp` (`UpdateShoutCooldowns`, `WriteVoiceTimer`), as `voice=<id|none>` in contracts/shout-cooldown-behavior.md §5 per FR-015 (partial)
