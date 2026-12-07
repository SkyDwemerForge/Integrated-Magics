---

description: "Task list for spec 012: cooldowns for spells cast from slots"
---

# Tasks: Cooldowns for spells cast from slots

**Input**: design documents in `specs/012-spell-cooldowns/`: [plan.md](plan.md), [spec.md](spec.md),
[research.md](research.md), [data-model.md](data-model.md),
[contracts/cooldown-behavior.md](contracts/cooldown-behavior.md), [contracts/cooldown-file.md](contracts/cooldown-file.md),
[quickstart.md](quickstart.md).

**Tests**: no automated harness exists (Constitution VI), and the spec asks for none. Validation is by build checks,
plus in-game runs by the user, marked **(in-game, user)** and run through the quickstart.

**Organization**:
- **Foundational** (Phase 2): the level, the limits, the config (flag and table), the ports and the cooldown store.
  Every story needs them.
- **US1** (a spell goes on cooldown): the release, the start, the hand rule, the gate, the clock, the HUD and the
  patch checkbox. Values come from the table, set by editing `IntegratedMagic.ini` until US2.
- **US2** (the table): the menu table.
- **US3** (the file): the parser, the loader and the file-first resolution.
- **US4** (two spells in a slot) and **US5** (one spell in two slots): delivered by the US1 design (a store keyed by
  spell, the slot view taking the longest). Their phases are validation only.

## Format: `[ID] [P?] [Story] Description`

- **[P]**: can run in parallel (different files, no dependency on an unfinished task)
- **[Story]**: the user story a task belongs to (US1 to US5, see spec.md)

## Conventions for every code task

- **Style**:
  - identifiers, comments and log messages are in English;
  - `.clang-format` applies (Google-based, 4-space indent, 120 columns, indented namespaces);
  - the touched source files use **CRLF** line endings in the working tree; keep each file's endings;
  - `SKSE/Plugins/IntegratedMagic.ini` starts with a UTF-8 BOM; keep it.
- **Debug logs**: `MAGIC_DEBUG_LOG` (compiled in by the `debug` preset only, spec 010), with the `[Cooldown]` prefix and
  the texts of [cooldown-behavior.md §5](contracts/cooldown-behavior.md). A value used only by a debug log gets
  `[[maybe_unused]]`. Messages players must see use `spdlog::info` / `spdlog::warn` (file summary and warnings).
- **Layers** (Constitution I):
  - `Domain/` may write only its own `SpellCooldowns` store, never game state;
  - config is read through `MagicConfigAdapter` and its ports;
  - `UI/` only reads `HudView`.
- **Untouched**: `PumpAutomatic`, `PumpCastPhase`, `OnCasterInterrupt`, `src/Adapters/Outbound/SyntheticInput*`, the
  `SlotCooldownTracker` logic, `SpellSettingsDB`, `SaveSpellDB` and `extern/`. `OnSpellFired` changes only in its
  `pressActive` branch (T014), and `FinishHand` only gains the stream flush (T015).
- **Pair rules** (CLAUDE.md, SKSE menu pair rule): `BeginDisabled` / `EndDisabled` and `PushID` / `PopID` are
  unconditional pairs with no `return` between them.
- **Patch off = today**: every new path tests `MagicConfigAdapter::Get().SpellCooldownsEnabled()` first and returns
  before any change (FR-001).
- **Build**:
  - **Commands**: `cmake --preset <debug|release>`, then `cmake --build build/<debug|release> 2>&1 | tee <log>`. New
    `.cpp` files are found by `GLOB_RECURSE` (`cmake/CollectFiles.cmake`), so rerun the configure step after adding
    one.
  - **What gets installed**: each build copies its DLL to the MO2 mod folder, so build release first and **debug
    last** before an in-game run.
  - **Warnings**: count `warning C` in the log. Both presets must show 0 (merge gate 1).
- **clang-format**: `"D:\Program Files\Microsoft Visual Studio\18\Community\VC\Tools\Llvm\x64\bin\clang-format.exe" -i`
  on each changed `.h` / `.cpp`.

---

## Phase 1: Setup

- [X] T001 Record the baseline in the "Implementation log" at the end of `specs/012-spell-cooldowns/tasks.md`:
  - **Branch and tree**: `git status`, on `feat/spell-cooldowns`. The staged button SVGs and the two staged deletions
    are the user's own, not this feature's.
  - **No existing symbol**: `grep -rn "SpellCooldown\|SpellLevel" src include` finds nothing.
  - **Load handling**: `grep -rn "NotifyLoadGame" src include` (research R7 said it had no caller; see the log).

---

## Phase 2: Foundational (Blocking Prerequisites)

**Purpose**: the level, the limits, the config, the ports and the store. No visible change: nothing calls them yet.

- [X] T002 [P] Create `include/Shared/SpellLevel.h` (namespace `IntegratedMagic`, no `RE::` type):
  - `enum class SpellLevel : std::uint8_t { Novice = 0, Apprentice, Adept, Expert, Master };`
  - `inline constexpr std::size_t kSpellLevelCount = 5;`
  - `constexpr SpellLevel SpellLevelFromMinimumSkill(int skill)`: "below 25 Novice, 25–49 Apprentice, 50–74 Adept,
    75–99 Expert, 100 and above Master" (research R3).
  - `constexpr const char* SpellLevelName(SpellLevel)`: `"Novice"`, `"Apprentice"`, `"Adept"`, `"Expert"`,
    `"Master"`. These are also the INI key suffixes.
- [X] T003 [P] Create `include/Shared/SpellCooldownLimits.h` (namespace `IntegratedMagic`, includes
  `Shared/SpellType.h` and `Shared/SpellLevel.h`, no `RE::` type):
  - `inline constexpr float kMaxSpellCooldownSecs = 600.f;` and `inline constexpr float kSpellCooldownStepSecs = 0.5f;`
  - `inline constexpr std::size_t kCooldownTypeCount = 3;`
  - `constexpr int CooldownTypeIndex(SpellType t)`: `Concentration` → 0, `Cast` → 1, `Bound` → 2, anything else → -1.
  - `constexpr const char* CooldownTypeName(int index)`: `"Concentration"`, `"Cast"`, `"Bound"`. These are also the
    INI key prefixes.
  - `inline float NormalizeSpellCooldownSecs(float s)`: NaN → 0; clamp to [0, 600]; round to the nearest multiple of
    0.5 (`std::round(s / kSpellCooldownStepSecs) * kSpellCooldownStepSecs`).
  - `inline float ClampSpellCooldownSecs(float s)`: NaN → 0; clamp to [0, 600], no rounding (file values,
    data-model "Any decimal is kept").
  - `struct CooldownValue { float secs{0.f}; bool fromFile{false}; SpellType type{SpellType::Unknown}; SpellLevel
    level{SpellLevel::Novice}; };`
- [X] T004 Add to `include/Shared/SpellTypeDetector.h` / `src/Shared/SpellTypeDetector.cpp` (after T002):
  - the declaration `[[nodiscard]] SpellLevel DetectSpellLevel(const RE::MagicItem* spell);`, with the
    `Shared/SpellLevel.h` include;
  - the body: `spell` null → Novice; `const auto* e = spell->GetCostliestEffectItem();` if `e && e->baseEffect` return
    `SpellLevelFromMinimumSkill(e->baseEffect->GetMinimumSkillLevel())`, else Novice.
- [X] T005 In `include/Config/Config.h` (after T002, T003), in `MagicConfig`:
  - after `skipChannelingPatch`: `bool spellCooldownsPatch{false};`
  - after `spellTypeDefaults`: `std::array<std::array<float, kSpellLevelCount>, kCooldownTypeCount>
    spellCooldownSecs{};` (all 0), with the `Shared/SpellCooldownLimits.h` include.
- [X] T006 In `src/Config/Config.cpp` (after T005), [contract §1](contracts/cooldown-behavior.md):
  - **Load**, after `skipChannelingPatch = ...`: `spellCooldownsPatch = _getBool(ini, "Patches",
    "SpellCooldownsPatch", false);`. Then, after the `SpellTypeDefaults` loop, for each type index 0–2 and level 0–4,
    with `key = std::format("{}_{}", CooldownTypeName(t), SpellLevelName(level))`:
    `spellCooldownSecs[t][l] = NormalizeSpellCooldownSecs(static_cast<float>(ini.GetDoubleValue("SpellCooldowns",
    key.c_str(), 0.0)));`.
  - **Save**, after `SkipChannelingPatch`: `ini.SetBoolValue("Patches", "SpellCooldownsPatch", spellCooldownsPatch);`.
    After the `SpellTypeDefaults` loop: `ini.SetDoubleValue("SpellCooldowns", key.c_str(), spellCooldownSecs[t][l]);`
    for the same 15 keys.
- [X] T007 [P] In `include/Config/Ports/PatchSettings.h`, add `[[nodiscard]] virtual bool SpellCooldownsEnabled() const = 0;`.
- [X] T008 [P] Create `include/Config/Ports/CooldownSettings.h` (namespace `IntegratedMagic::Config`, forward-declare
  `namespace RE { class MagicItem; }`), class `ICooldownSettings`:
  - `[[nodiscard]] virtual float SpellCooldownSecs(SpellType type, SpellLevel level) const = 0;` (0 for any type
    with `CooldownTypeIndex < 0`);
  - `[[nodiscard]] virtual CooldownValue ResolveCooldown(const RE::MagicItem* spell) const = 0;`.
- [X] T009 In `include/Config/ConfigAdapter.h` / `src/Config/ConfigAdapter.cpp` (after T004–T008), make
  `MagicConfigAdapter` also derive from `ICooldownSettings`:
  - `bool SpellCooldownsEnabled() const override { return Cfg().spellCooldownsPatch; }` (next to `SkipChanneling`);
  - `SpellCooldownSecs`: the table cell, or 0 when the type index is negative;
  - `ResolveCooldown(spell)`:
    1. `type = DetectSpellType(spell)`; a type index below 0 (a power, a shout, Unknown, or a null spell) returns
       `{0, false, type, Novice}`;
    2. `level = DetectSpellLevel(spell)`;
    3. **(US3 adds the file lookup here, T030)**;
    4. return `{SpellCooldownSecs(type, level), false, type, level}`.
- [X] T010 [P] Create `include/Domain/SpellCooldowns.h` and `src/Domain/SpellCooldowns.cpp` (namespace
  `IntegratedMagic`, no `RE::` type; include `Shared/Hand.h`), per [data-model.md](data-model.md) "Runtime state":
  - **Types**:
    - `struct SpellCooldownEntry { float totalSecs; float remainingSecs; int slot; };`
    - `struct EndedSpellCooldown { std::uint32_t spellID; float totalSecs; };`
  - **The class** `SpellCooldowns`, a singleton (`static SpellCooldowns& Get();`):
    - `bool Start(std::uint32_t id, float secs, int slot)`: `secs <= 0` → false. Already running → false, keeps its
      time ("a dual cast starts one"). Else insert `{secs, secs, slot}` → true.
    - `std::vector<EndedSpellCooldown> Tick(float dt)`: `dt <= 0` → no change. Subtract `dt` from every entry; erase
      and return the entries at or below 0. Returns an empty vector, with no allocation, when nothing ends.
    - `[[nodiscard]] std::optional<SpellCooldownEntry> Get(std::uint32_t id) const;`
    - `std::size_t Clear()`: erases every entry, increments `_clearCount`, and returns how many entries there were.
    - `[[nodiscard]] bool Empty() const`: no entry.
    - `[[nodiscard]] std::uint32_t ClearCount() const`: for the HUD's "no pulse on a clear" (T018).
  - **Storage**: `std::unordered_map<std::uint32_t, SpellCooldownEntry> _running;` and `std::uint32_t _clearCount{0};`.
  - **No stream watches here**: they are session state and live in `HandMode` (T012, research R2, Constitution II).
  - **Also in this header**: `struct SlotSpellCooldownInfo { bool onCooldown{false}; std::uint32_t spellID{0}; float
    remainingSecs{0.f}; float totalSecs{0.f}; float progress{1.f}; };`.
- [X] T011 Configure and build the `debug` preset (`cmake --preset debug`, `cmake --build build/debug`). Expected: it
  compiles with 0 warnings. Record the result in the implementation log.

**Checkpoint**: the foundation compiles; nothing changes in game.

---

## Phase 3: User Story 1 - A spell cast from a slot goes on cooldown (Priority: P1) 🎯 MVP

**Goal**: with the patch on, a spell released from a slot goes on cooldown. Its slot refuses presses until the
cooldown ends. The HUD shows the timer, and repeat casts in Hold (manual) and Press end the hand.

**Independent Test**: patch on, `[SpellCooldowns] Cast_Adept = 10` set in `IntegratedMagic.ini` before launch. Then
quickstart §1–§3 and §8–§10.

- [X] T012 [US1] In `include/Domain/State.h` (include `Domain/SpellCooldowns.h`), per data-model "Session state":
  - **`HandMode`**, after `skipMagickaOwed`, with a comment naming spec 012 R2:
    - `std::uint32_t cooldownStreamID{0};` (0 = no watch)
    - `int cooldownStreamSlot{-1};`
  - **Public in `MagicState`**:
    - `std::optional<int> AttributeRelease(Hand hand, const RE::MagicItem* spell) const;`
    - `StateExitResult OnSpellReleased(Hand hand, std::uint32_t spellID, int slot);`
    - `SlotSpellCooldownInfo SlotSpellCooldown(int slot) const;`
    - `void BeginCooldownStream(Hand hand, std::uint32_t spellID, int slot);`
    - `[[nodiscard]] std::optional<std::uint32_t> CooldownStream(Hand hand) const;` (`nullopt` when the field is 0)
    - `StateExitResult OnCooldownStreamEnded(Hand hand);`
    - `int DropCooldownStreams();` (returns how many watches were dropped, for the clear log)
  - **Private in `MagicState`**:
    - `bool StartSpellCooldown(std::uint32_t spellID, int slot);` (resolve + start + logs; returns whether a cooldown
      above 0 is now running for the spell, started or already running)
    - `StateExitResult ApplyCooldownHandRule(Hand hand, std::uint32_t spellID, int slot);`
    - `void FlushCooldownStream(Hand hand);`
    - `void ResetHandMode(Hand hand) { FlushCooldownStream(hand); ModeFor(hand) = {}; }`
  - **`ResetHandStates()`**: replace `_left = {}; _right = {};` with `ResetHandMode(Hand::Left);
    ResetHandMode(Hand::Right);`.
- [X] T013 [US1] In `src/Domain/MagicStatePump.cpp`, implement `AttributeRelease`: returns `_session.activeSlot` when
  `_session.active` and the hand's session spell (`_session.modeSpellLeft` / `modeSpellRight`) is non-null and has
  the same FormID as `spell`; else `std::nullopt` (research R4).
- [X] T014 [US1] In `src/Domain/MagicStatePump.cpp`, per research R2, R4 and
  [contract §3–§5](contracts/cooldown-behavior.md):
  - **`StartSpellCooldown(spellID, slot)`**:
    1. **Patch off**: `if (!Config::MagicConfigAdapter::Get().SpellCooldownsEnabled()) return false;`
    2. **The value**: look up the `RE::SpellItem`, then `const auto cv =
       MagicConfigAdapter::Get().ResolveCooldown(spell)`. If `cv.secs <= 0`: log `[Cooldown] none: spell=<id>
       '<name>' secs=0 from=<...>` and return false. `from=` is `file`, or `table <CooldownTypeName>/<SpellLevelName>`.
    3. **The start**: `SpellCooldowns::Get().Start(spellID, cv.secs, slot)`. Log `[Cooldown] start: spell=<id>
       '<name>' slot=<s> secs=<x> from=<...>` when it starts, or `[Cooldown] already running: spell=<id>
       remaining=<x>s` when it does not. Return true either way.
  - **`OnSpellReleased(hand, spellID, slot)`**: `if (!StartSpellCooldown(spellID, slot)) return {};` then `return
    ApplyCooldownHandRule(hand, spellID, slot);`.
  - **`ApplyCooldownHandRule(hand, spellID, slot)`** ([contract §4](contracts/cooldown-behavior.md)):
    1. **Continue only when**: `_session.active && _session.activeSlot == slot`; the hand's session spell has FormID
       `spellID`; `!hm.finished`.
    2. **Skip auto-driven hands**: return when `hm.mode == ActivationMode::Automatic || (hm.mode ==
       ActivationMode::Hold && hm.wantAutoAttack)`.
    3. **Defer a skipped charge**: when `hm.chargeSkipped && hm.skipMagickaOwed > 0` (or the same on the dual-cast
       partner), log `[Cooldown] hand=<L|R> charge skipped -> hand rule
       after the fire` and return. Finishing now would zero `skipMagickaOwed` before `OnSpellFired` drains it.
    4. **Finish**: `CastInterruptResult cr{}; FinishAndFinalize(hand, cr);`. If `_session.isDualCasting`, also
       `FinishAndFinalize(<other hand>, cr)` when that hand is not finished, then `_session.isDualCasting = false`
       (mirrors `OnSpellFired`).
    5. **The result**: map `cr.finishedLeft` / `finishedRight` (when `!= -1.f`) to `result.leftAttack` / `rightAttack
       = StopDispatchIntent{...}`.
    6. **Log**: `[Cooldown] hand=<L|R> mode=<Hold|Press> released with cooldown -> finish + finalize`, with ` (dual)`
       when both hands were finished.
  - **`OnSpellFired`, `pressActive` branch** (the only change to this function): after the existing four lines and
    before its `return result;`, when the patch is on, the hand's session spell is non-null and
    `SpellCooldowns::Get().Get(<its FormID>)` has a value, finish the hand as the non-Press branch below does: in dual
    cast `FinishHand(Left)` and `FinishHand(Right)` into `result.leftAttack` / `rightAttack`, `_session.isDualCasting
    = false`, both `finalize` flags; else `FinishHand(hand)` into its intent and its `finalize` flag. The drain at the
    top of the function has already moved `skipMagickaOwed` into `result.magickaToDrain`. Log the hand rule line with
    ` (after fire)`.
  - **The stream API**:
    - `BeginCooldownStream(hand, id, slot)`: `FlushCooldownStream(hand)`, then set `cooldownStreamID` /
      `cooldownStreamSlot`.
    - `CooldownStream(hand)`: the field, or `nullopt` when it is 0.
    - `OnCooldownStreamEnded(hand)`: copy and clear both fields, then `return OnSpellReleased(hand, id, slot);`.
    - `FlushCooldownStream(hand)`: when `cooldownStreamID != 0`, copy and clear both fields, log `[Cooldown] stream
      flushed: hand=<L|R> spell=<id> (hand ended)`, then `StartSpellCooldown(id, slot)`. No hand rule.
    - `DropCooldownStreams()`: clear both hands' fields with no cooldown; return how many were set.
- [X] T015 [US1] In `src/Domain/MagicStateSlot.cpp` and `src/Domain/MagicStateLifecycle.cpp`:
  - **The flush on every hand exit** (research R2, Constitution II):
    - `FinishHand(hand)`: call `FlushCooldownStream(hand)` first, before the fields are reset.
    - Replace every value reset of a `HandMode` with `ResetHandMode(...)`. In `MagicStateSlot.cpp`: `DisableHand`
      (`ModeFor(hand) = {};`), `PrepareSlotEntry` (the shout branch's `_left = {}` / `_right = {}`, and the two
      missing-hand branches), `OnSlotPressed` (the two missing-hand branches). In `MagicStateLifecycle.cpp`:
      `EnsureActiveWithSnapshot`, the power exit in `TryFinalizeExit`, and `PrepareForOverwriteToSlot`. The shout
      branch keeps setting `finished = true` after the reset.
    - Afterwards, `grep -n "_left = {}\|_right = {}\|ModeFor(hand) = {}" src include` shows only `ResetHandMode`.
  - **`SlotSpellCooldown(slot)`**:
    - return `{}` when the patch is off, or `Slots::IsShoutSlot(slot)`;
    - else, for `Slots::GetSlotSpell(slot, Hand::Right)` and `(slot, Hand::Left)` (non-zero IDs), read
      `SpellCooldowns::Get().Get(id)` and keep the entry with the largest `remainingSecs` ("the spell that ends
      last", FR-009);
    - `progress = std::clamp(1.f - remaining / total, 0.f, 1.f)` (1 when total ≤ 0).
  - **The gate in `OnSlotPressed`**: right **after** the `if (_session.active && slot == _session.activeSlot) { ... }`
    block (which always returns) and **before** `if (_session.active && slot != _session.activeSlot)`, add
    `if (const auto cd = SlotSpellCooldown(slot); cd.onCooldown) { MAGIC_DEBUG_LOG("[Cooldown] slot={} press
    REFUSED: spell={:#010x} remaining={:.1f}s/{:.1f}s", ...); return action; }` (research R8). The shout branch
    above returns earlier, so shout slots are never checked.
- [X] T016 [US1] In `include/Application/SpellSystemController.h` / `src/Application/SpellSystemController.cpp`:
  - **`OnCastStarted`**: after the existing `OnCasterStartCast` call, if the patch is on and `spell` is non-null:
    - `slot = state.AttributeRelease(*hand, spell)`. None → log `[Cooldown] release ignored: hand=<L|R>
      spell=<id> (no session|not the slot spell)` and return.
    - `type == RE::MagicSystem::CastingType::kConcentration` → `state.BeginCooldownStream(*hand, id, *slot)` and log
      `[Cooldown] stream start: ...`.
    - Else → log `[Cooldown] release: hand=<L|R> spell=<id> type=<Cast|Bound> slot=<s>` (type from
      `DetectSpellType`), then `HandleExitAllResult(state.OnSpellReleased(*hand, id, *slot))`.
  - **`void ClearSpellCooldowns(std::string_view reason) const`** (public): `m =
    MagicState::Get().DropCooldownStreams()`, then `n = SpellCooldowns::Get().Clear()`; log `[Cooldown] cleared
    (<reason>): <n> cooldown(s), <m> stream watch(es) dropped` when `n + m > 0`.
  - **A private `UpdateSpellCooldowns(float dt) const`**, called first thing in `OnFrame` (before
    `ConsumeInputExitRequests`):
    1. **Patch off**: if the store is not `Empty()` or either hand has a `CooldownStream`,
       `ClearSpellCooldowns("patch off")`; then return.
    2. **The clock**: if `!(RE::UI::GetSingleton() && RE::UI::GetSingleton()->GameIsPaused())`, call `Tick(dt)` and
       log `[Cooldown] end: spell=<id> after <total>s` for each spell that ended.
    3. **The stream watches**, for each hand with `state.CooldownStream(hand)`: read the caster with
       `GetMagicCaster(RE::PlayerCharacter::GetSingleton(), <kLeftHand|kRightHand>)`. It is streaming when the caster
       is non-null, `caster->state.get() == RE::MagicCaster::State::kCasting`, and `caster->currentSpell` has the
       watched FormID (`kCasting` is a hypothesis, research R2: the log line below prints the state so T024 confirms
       it). When it is not streaming:
       - log `[Cooldown] stream end: hand=<L|R> spell=<id> caster=<state int>`;
       - `HandleExitAllResult(state.OnCooldownStreamEnded(hand))`.
- [X] T017 [US1] In `src/plugin.cpp`, `MessageHandler`:
  - at the start of `case SKSE::MessagingInterface::kPostLoadGame:`, call
    `Application::SpellSystemController::Get().ClearSpellCooldowns("load");` (every load, whatever `ok` is);
  - add `case SKSE::MessagingInterface::kNewGame:` with `ClearSpellCooldowns("new game"); break;`.
- [X] T018 [US1] In `src/Application/HudController.cpp`, in the per-slot loop of `OnFrame`, after the three
  `SlotCooldownTracker` fields are filled (research R9, data-model "HUD view"):
  - **The state**: function-local `static std::array<bool, kMaxViewSlots> s_wasOnSpellCooldown{};` and `static
    std::uint32_t s_lastClearCount = 0;`. Before the loop, when `SpellCooldowns::Get().ClearCount() !=
    s_lastClearCount`, zero `s_wasOnSpellCooldown` and store the new count, so a clear does not pulse (research R9).
  - **Shout slots** (`IntegratedMagic::Slots::IsShoutSlot(i)`): nothing changes; the tracker fields stay.
  - **Spell slots** (`!IsShoutSlot(i)`):
    - `const auto scd = IntegratedMagic::MagicState::Get().SlotSpellCooldown(i);`
    - when `scd.onCooldown`: `onCooldown = true`, `cooldownProgress = scd.progress`;
    - when `s_wasOnSpellCooldown[i] && !scd.onCooldown`: `justFinishedCooldown = true`;
    - then `s_wasOnSpellCooldown[i] = scd.onCooldown`.
- [X] T019 [P] [US1] In `src/UI/Popupdrawer.cpp`, `DrawDetailPopup`: with `const bool showCd =
  IntegratedMagic::Config::MagicConfigAdapter::Get().SpellCooldownsEnabled();` computed before the call, pass `true,
  showCd && sv.onCooldown, showCd ? sv.cooldownProgress : 0.f` after `true` (`forceOffset`) to
  `SlotDrawer::DrawSlotVisual(...)`. `false` and `0.f` are the parameters' defaults in `include/UI/SlotDrawer.h`, so
  the patch-off call draws exactly as today. `canCast` stays `true`. With the patch on, every slot shows its cooldown in
  the popup (FR-010, FR-014); with it off the popup is unchanged (FR-001).
- [X] T020 [US1] In `src/UI/MENU.cpp`, `DrawPatchesTab`, after the Skip Channeling block: the checkbox
  `Item_SpellCooldowns` ("Spell cooldowns") bound to `cfg.spellCooldownsPatch` (`dirty = true` on change), with the
  tooltip `Tooltip_SpellCooldowns`, written in the same pattern as `skipChannelingPatch`. English default text:
  - "When enabled, a spell cast from a slot cannot be cast from any slot again until its cooldown ends.";
  - "The time comes from the table below, or from SpellCooldowns.txt for listed spells.";
  - "Shouts and powers keep the game's own cooldowns.".
- [X] T021 [P] [US1] In `SKSE/Plugins/IntegratedMagic_Strings.txt`, after `Tooltip_SkipChanneling`, add
  `Item_SpellCooldowns=Spell cooldowns` and `Tooltip_SpellCooldowns=...`, with the T020 text and `\n` between its
  sentences.
- [X] T022 [P] [US1] In `SKSE/Plugins/IntegratedMagic.ini` (keep the BOM and the CRLF endings), add
  `SpellCooldownsPatch = false` at the end of `[Patches]`.
- [X] T023 [US1] Run clang-format on the files changed in T012–T020, then build `release` then `debug`. Expected: 0
  warnings each. Record the counts in the implementation log.
- [X] T024 [US1] **(in-game, user)** Set `Cast_Adept = 10` under `[SpellCooldowns]` and `SpellCooldownsPatch = true`
  in the installed `IntegratedMagic.ini`. Then run quickstart §1 (with the patch off first, then on at 0 s), §2,
  §3 (with step 7, Skip Channeling), §8 (with step 6, a ritual spell), §9 and §10. Check:
  - §2 step 1: the `release` line is near `MRh_SpellFire_Event`, not at the start of the charge (research R1). If it
    fails, stop and switch to the `SpellFire` fallback before going on;
  - §8 step 4: the `stream end` line's `caster=` state, which confirms or corrects the `kCasting` hypothesis (R2).
    Record it in the implementation log.

**Checkpoint**: US1 is usable through the INI; this is the MVP.

---

## Phase 4: User Story 2 - The player sets cooldowns by cast type and level (Priority: P1)

**Goal**: the 3 × 5 table in the Patches tab, saved by "Apply changes".

**Independent Test**: quickstart §4.

- [X] T025 [US2] In `src/UI/MENU.cpp`, `DrawPatchesTab`, right after the T020 checkbox ([contract §2](contracts/cooldown-behavior.md),
  research R10):
  - **Disabled when off**: `ImGuiMCP::BeginDisabled(!cfg.spellCooldownsPatch);`, closed by an unconditional
    `ImGuiMCP::EndDisabled();` after the table.
  - **The table**: `ImGuiMCP::BeginTable("##SpellCooldowns", 6, <BordersOuter | BordersInnerV | RowBg |
    SizingFixedFit>)`, as `DrawInputDetail` does.
    - **Columns**: a label column (fixed 110), then 5 columns (fixed 90), headed by `SpellLevel_Novice` …
      `SpellLevel_Master`, then `TableHeadersRow()`.
    - **One row per type index 0–2**, between `PushID(t)` / `PopID()`: the label `SpellType_Concentration` /
      `SpellType_Cast` / `SpellType_Bound` (existing keys), then 5 cells.
    - **Each cell**, between `PushID(l)` / `PopID()`: `SetNextItemWidth(-1)`, then `ImGuiMCP::InputFloat("##cd", &v,
      0.5f, 5.f, "%.1f s")` on a copy `v` of `cfg.spellCooldownSecs[t][l]`. On change,
      `cfg.spellCooldownSecs[t][l] = NormalizeSpellCooldownSecs(v); dirty = true;`.
  - **`EndTable()`** only when `BeginTable` returned true, as everywhere in the file.
- [X] T026 [P] [US2] In `SKSE/Plugins/IntegratedMagic_Strings.txt`, after the T021 keys, add `SpellLevel_Novice=Novice`,
  `SpellLevel_Apprentice=Apprentice`, `SpellLevel_Adept=Adept`, `SpellLevel_Expert=Expert`,
  `SpellLevel_Master=Master`.
- [X] T027 [P] [US2] In `SKSE/Plugins/IntegratedMagic.ini` (keep BOM and CRLF), append a `[SpellCooldowns]` section
  with the 15 keys `Concentration_Novice` … `Bound_Master`, each `= 0.0`, in type-then-level order.
- [X] T028 [US2] clang-format `src/UI/MENU.cpp`; build `release` then `debug`, 0 warnings each.
- [X] T029 [US2] **(in-game, user)** Run quickstart §4.

**Checkpoint**: the feature is usable from the menu alone.

---

## Phase 5: User Story 3 - A file gives chosen spells their own cooldown (Priority: P2)

**Goal**: `SpellCooldowns.txt` entries win over the table ([contracts/cooldown-file.md](contracts/cooldown-file.md)).

**Independent Test**: quickstart §5.

- [X] T030 [US3] Create `include/Persistence/SpellCooldownFile.h` (namespace `IntegratedMagic`):
  - **The line API**, with no `RE::` type:
    - `enum class CooldownLineError { None, Blank, NoEquals, NoKey, BadFormID, BadValue };`
    - `struct CooldownLineResult { CooldownLineError error{CooldownLineError::Blank}; std::string plugin;
      std::uint32_t localID{0}; float secs{0.f}; std::string badText; };`
    - `[[nodiscard]] CooldownLineResult ParseCooldownLine(std::string_view line);`
  - **The class** `SpellCooldownFile`: `static SpellCooldownFile& Get();`, `void Load();`, `[[nodiscard]]
    std::optional<float> Find(RE::FormID id) const;`, `static std::filesystem::path Path();` (=
    `GetThisDllDir() / "IntegratedMagics" / "SpellCooldowns.txt"`, `Shared/ConfigPath.h`), and the member
    `std::unordered_map<RE::FormID, float> _byForm;`.
  - **Wire it into the resolution**: in `src/Config/ConfigAdapter.cpp`, `ResolveCooldown` step 3 (T009) becomes `if
    (auto v = SpellCooldownFile::Get().Find(spell->GetFormID())) return {*v, true, type, level};`.
- [X] T031 [US3] In `src/Persistence/SpellCooldownFile.cpp`, implement `ParseCooldownLine` per
  [cooldown-file.md §2](contracts/cooldown-file.md), checks 1–4:
  1. **Comments and blanks**: cut the line at the first `;` or `#`; trim spaces, tabs and a trailing `\r`. Empty →
     `Blank`.
  2. **`=`**: missing → `NoEquals`. The key is left of the first `=`, the value right of it, both trimmed.
  3. **The separator**: the last occurrence in the key of `|` or of `__`, whichever is further right. None, or an
     empty plugin or ID → `NoKey`. The plugin is trimmed.
  4. **The ID**: strip an optional `0x` / `0X`; 1–8 hex digits parsed with `std::from_chars(..., 16)`, using the whole
     token. Otherwise → `BadFormID`, with `badText` = the ID token.
  5. **The value**: `std::from_chars` on a `float`, using the whole token. Otherwise → `BadValue`, with `badText`.
  6. Else `None`, with the fields filled.
- [X] T032 [US3] In `src/Persistence/SpellCooldownFile.cpp`, implement `Load()` per [cooldown-file.md
  §3](contracts/cooldown-file.md), checks 5–9 and summary:
  - **Start**: clear `_byForm`. A missing file → `MAGIC_DEBUG_LOG("[Cooldown] file: none at {}", path)` and return.
    Else read with `std::ifstream` and `std::getline`, counting lines from 1, and strip a UTF-8 BOM from line 1.
  - **Per line**: `Blank` → skip silently. Any other error → `spdlog::warn` with the contract text, `++skipped`.
  - **The plugin**: compare the name case-insensitively (`_stricmp`) with every `RE::TESFile*` in
    `RE::TESDataHandler::GetSingleton()->files`. No match → `plugin '<name>' not loaded -> skipped`.
  - **The form**: `dh->LookupForm(localID, file->GetFilename())`, then `form->As<RE::SpellItem>()`. Null → `<plugin>|<ID>
    is not a spell -> skipped`. `CooldownTypeIndex(DetectSpellType(spell)) < 0` → `is a power or shout ->
    skipped`.
  - **The value**: out of range → `value <v> out of range -> <clamped>` (kept, `ClampSpellCooldownSecs`).
  - **Duplicates**: keep a `std::unordered_map<RE::FormID, int> lineOf`; a repeat warns `repeated (line <m>) -> last
    value kept` and overwrites.
  - **The summary**: `spdlog::info("[Cooldown] file: {} spell cooldown(s) loaded, {} line(s) skipped ({})", ...)`.
  - **`Find`**: a lookup in `_byForm`.
- [X] T033 [US3] In `src/plugin.cpp`, `kDataLoaded`, after `IntegratedMagic::SpellSettingsDB::Get().Load();`, call
  `IntegratedMagic::SpellCooldownFile::Get().Load();` (include `Persistence/SpellCooldownFile.h`).
- [X] T034 [P] [US3] Create `SKSE/Plugins/IntegratedMagics/SpellCooldowns.example.txt` (UTF-8, no BOM, CRLF), all
  comment lines:
  - the header of [cooldown-file.md §4](contracts/cooldown-file.md);
  - the format of §2;
  - the three commented example lines of §2, with no spell names.
- [X] T035 [US3] In `src/UI/MENU.cpp`, below the T025 table and still inside the disabled block, add
  `ImGuiMCP::TextDisabled("%s", Strings::Get("Hint_SpellCooldownsFile", "Per-spell values: SpellCooldowns.txt (see
  SpellCooldowns.example.txt)").c_str());`. Add the same key to `SKSE/Plugins/IntegratedMagic_Strings.txt` after the
  `SpellLevel_*` keys.
- [X] T036 [US3] clang-format the T030–T035 sources; reconfigure (new `.cpp`) and build `release` then `debug`, 0
  warnings each.
- [X] T037 [US3] **(in-game, user)** Run quickstart §5.

**Checkpoint**: table and file both work.

---

## Phase 6: User Story 4 - A slot with two spells follows the longer cooldown (Priority: P2)

**Goal**: delivered by T014 (one `Start` per spell, dual cast ignored the second time) and T015 (the slot view keeps
the spell that ends last). No new code.

**Independent Test**: quickstart §6.

- [X] T038 [US4] Review `src/Domain/MagicStateSlot.cpp` (`SlotSpellCooldown`) and `src/Domain/MagicStatePump.cpp`
  (`OnSpellReleased`) against FR-009 and FR-012:
  - a slot with two different running spells reports the larger `remainingSecs` and that spell's total;
  - a dual cast's second release returns `already running`;
  - the dual hand rule finishes both hands in one call, in `ApplyCooldownHandRule` and in the `OnSpellFired`
    deferred rule alike;
  - a dual concentration cast whose first stream end finishes both hands flushes the other hand's watch into
    `already running`, with no second hand rule.
  Record the result in the implementation log; fix and rebuild if any point fails.
- [X] T039 [US4] **(in-game, user)** Run quickstart §6, with the dual-cast cases of step 4 (Principle IV).

---

## Phase 7: User Story 5 - A spell on cooldown is blocked in every slot that holds it (Priority: P2)

**Goal**: delivered by the store being keyed by spell (T010) and the slot view reading it per slot (T015, T018). No
new code.

**Independent Test**: quickstart §7.

- [X] T040 [US5] **(in-game, user)** Run quickstart §7.

---

## Phase 8: Polish & Cross-Cutting Concerns

- [X] T041 Update `.claude/CLAUDE.md` (FR-018, merge gate 4):
  - **Key singletons**: add `IntegratedMagic::SpellCooldowns::Get()` (running spell cooldowns and concentration
    stream watches) and `IntegratedMagic::SpellCooldownFile::Get()` (per-spell values from `SpellCooldowns.txt`).
  - **A new "Spell cooldowns (spec 012)" section**, after "Automatic mode — cast phase loop":
    - the release signal (`StartCastImpl` / the stream watch);
    - attribution to the session slot;
    - the hand rule table;
    - the gate's place in `OnSlotPressed`;
    - the clock (not paused) and the clears (`kPostLoadGame`, `kNewGame`, patch off);
    - the HUD and popup fields;
    - the `[Cooldown]` log lines;
    - a link to `specs/012-spell-cooldowns/`.
  - **`PatchSettings`**: add `spellCooldownsPatch`.
  - **Config & persistence**: the `[SpellCooldowns]` table, and the file format and path.
  - **Common tasks → files**: a row "A spell goes on cooldown wrongly, never does, or a slot stays blocked":
    `src/Domain/SpellCooldowns.cpp`, `src/Domain/MagicStatePump.cpp` (`OnSpellReleased`),
    `src/Domain/MagicStateSlot.cpp` (gate), `src/Application/SpellSystemController.cpp` (`UpdateSpellCooldowns`,
    `OnCastStarted`), `src/Persistence/SpellCooldownFile.cpp`. Check the `[Cooldown]` lines first.
  - **Invariants**: "The concentration stream watch lives in `HandMode` (`cooldownStreamID`, `cooldownStreamSlot`).
    Every value reset of a `HandMode` goes through `ResetHandMode`, and `FinishHand` flushes the watch, so a stream
    still running at the hand's end starts its cooldown there and no watch survives into the next session. Never
    write `_left = {}` / `_right = {}` directly." And: "With Skip Channeling, the cooldown hand rule never finishes a
    hand whose charge is still owed; `OnSpellFired` applies it after the drain."
  - **The clears**: `kPostLoadGame`, `kNewGame` and `NotifyLoadGame` (`TESLoadGameEvent`), research R7.
- [X] T042 Run clang-format on every `.h` / `.cpp` changed by this feature; `git diff --stat` shows no unrelated
  file.
- [X] T043 Build `release` then `debug` from a clean configure. Expected: 0 warnings each, the debug DLL installed
  last. Record the counts.
- [X] T044 Static checks, recorded in the implementation log:
  - `grep -n "BeginDisabled\|EndDisabled" src/UI/MENU.cpp` shows the new pair unconditional;
  - `grep -rn "SpellCooldowns::Get()" src` shows writes (`Start`, `Tick`, `Clear`) only in `src/Domain` and
    `src/Application/SpellSystemController.cpp`;
  - `grep -rn "_left = {}\|_right = {}\|ModeFor(hand) = {}" src include` shows only `ResetHandMode`;
  - `grep -rn "PumpAutomatic\|PumpCastPhase\|OnCasterInterrupt" $(git diff --name-only)` shows no change to those
    functions.
- [X] T045 **(in-game, user)** Quickstart §11 sign-off: §1–§10 on the debug build, with the log reviewed.
- [X] T046 Set `**Status**` in `specs/012-spell-cooldowns/spec.md` to the outcome (implemented, validation state),
  and finish the implementation log below.

---

## Dependencies & Execution Order

### Phase dependencies

- **Setup (Phase 1)**: none.
- **Foundational (Phase 2)**: after Setup. Blocks every story.
- **US1 (Phase 3)**: after Phase 2. The MVP.
- **US2 (Phase 4)**: after T020, because the table sits under the checkbox. Independent of US3.
- **US3 (Phase 5)**: after Phase 2 (T009) for the resolution. T035 needs T025 (US2) for its place in the menu.
  Without US2, put the hint right under the T020 checkbox.
- **US4, US5 (Phases 6, 7)**: after US1 (validation of its design).
- **Polish (Phase 8)**: after the stories that will ship.

### Within the phases

- T002, T003 → T004, T005 → T006; T007, T008 → T009; T010 is independent.
- T012 → T013, T014, T015 → T016 → T017; T018 needs T010 and T015; T019, T021 and T022 are independent.
- T030 → T031 → T032 → T033.

### Parallel opportunities

- **Phase 2**: T002, T003, T007, T008, T010 (five different new or small files).
- **US1**: T019, T021, T022, alongside T013–T018.
- **US2**: T026 and T027, alongside T025.
- **US3**: T034, alongside T030–T033.

## Parallel Example: Phase 2

```text
Task: "T002 Create include/Shared/SpellLevel.h"
Task: "T003 Create include/Shared/SpellCooldownLimits.h"
Task: "T007 Add SpellCooldownsEnabled() to include/Config/Ports/PatchSettings.h"
Task: "T008 Create include/Config/Ports/CooldownSettings.h"
Task: "T010 Create include/Domain/SpellCooldowns.h and src/Domain/SpellCooldowns.cpp"
```

## Parallel Example: User Story 1

```text
Task: "T019 Pass the cooldown to DrawSlotVisual in src/UI/Popupdrawer.cpp"
Task: "T021 Add Item_SpellCooldowns / Tooltip_SpellCooldowns to SKSE/Plugins/IntegratedMagic_Strings.txt"
Task: "T022 Add SpellCooldownsPatch to SKSE/Plugins/IntegratedMagic.ini"
```

## Implementation Strategy

### MVP first (US1)

1. Phases 1 and 2.
2. Phase 3 (US1), then T024 in game: values through the INI, the release signal confirmed (R1).
3. **Stop and validate** before building more. A wrong release signal would change every later phase.

### Incremental delivery

1. **US1**: cooldowns work, set through the INI.
2. **US2**: the menu table; the feature can be shipped from here.
3. **US3**: the per-spell file.
4. **US4 and US5**: validation of the slot rules.
5. **Polish**: CLAUDE.md, clean builds, the full quickstart.

## Implementation log

### 2026-12-07, `/speckit-implement` (code, docs, builds)

- **T001 baseline**:
  - `feat/spell-cooldowns` at `1432881`. The staged button SVGs and the staged deletions of
    `.claude/tasks/feature-04-tamanho-fonte-nomes.md` and `docs/TEST_MATRIX.md` are the user's; untouched.
  - `grep -rn "SpellCooldown\|SpellLevel" src include`: nothing.
  - **Correction**: `NotifyLoadGame` **has** a caller, `CastGuardEvents::ProcessEvent(TESLoadGameEvent)` in
    `include/Adapters/Inbound/GameEventAdapter.h`. Research R7 said it had none. Consequence: its `ForceExit` would
    flush a pending stream watch into a cooldown during the load. `NotifyLoadGame` now drops the watches first, and
    clears the cooldowns after the exit (`ClearSpellCooldowns("load")`). The `kPostLoadGame` and `kNewGame` clears
    (T017) stay. R7, the contract §3 and T041 were updated.
- **Phase 2 (T002–T011)**: done as written. `ResolveCooldown` already includes the file lookup (T030), because the
  whole plan was implemented in one run.
- **US1 (T012–T023)**: done, with three deviations:
  - **The deferral condition** (T014 step 3): `chargeSkipped && skipMagickaOwed > 0` on the hand or its dual
    partner, not `chargeSkipped` alone. With `chargeSkipped` alone, a `SpellFire` arriving before `StartCastImpl`
    zeroes the debt but leaves `chargeSkipped` set, and the rule would never run. R4, the contract §4 and T014 were
    updated.
  - **Two-handed spells** (spec edge case, U2): `NoteSpellRelease` retries the attribution on the other hand when a
    `SpellItem` passes `SpellClassify::IsTwoHandedSpell`, and logs `[Cooldown] two-handed spell=<id> reported on
    hand=<x> -> counted on hand=<y>`. Quickstart §8 step 6 checks it.
  - **The release path** in the controller is a private `NoteSpellRelease`, called by `OnCastStarted` when the patch
    is on.
- **US2 (T025–T028)**: `DrawSpellCooldownsPatch` in `src/UI/MENU.cpp`, called at the end of `DrawPatchesTab`. Columns
  are 120 px wide (the `InputFloat` step buttons need room); the label column is 110 px.
- **US3 (T030–T036)**: `include/Persistence/SpellCooldownFile.h`, `src/Persistence/SpellCooldownFile.cpp`. A plugin
  is matched case-insensitively among `TESDataHandler::files`, then must pass `LookupLoadedModByName` or
  `LookupLoadedLightModByName`.
- **T038 review**: passed.
  - `SlotSpellCooldown` keeps the entry with the largest `remainingSecs` and its total.
  - A second `Start` for a running spell returns false (`already running`).
  - The dual hand rule finishes both hands in `ApplyCooldownHandRule` and in the `OnSpellFired` deferred rule.
  - A dual concentration stream end finishes both hands; the other hand's `FinishHand` flushes its watch into
    `already running`, with no second hand rule.
- **T042 clang-format**: run on every changed `.h` / `.cpp`. It also reflowed 9 untouched statements in
  `MagicStateLifecycle.cpp`, `MagicStatePump.cpp` and `SpellTypeDetector.cpp`; those whitespace-only hunks were
  reverted, so the diff only carries the feature. Every touched or new source file is CRLF.
- **Builds** (T011, T023, T028, T036, T043): `release` configured with `--fresh` (new `.cpp` files), then `debug`.
  **0 warnings, 0 errors** in both. The debug DLL was built last and is the one installed in the MO2 mod folder.
  - Build environment: `Launch-VsDevShell.ps1 -Arch amd64`, then `$env:VCPKG_ROOT = "D:\vcpkg"`. The dev shell points
    `VCPKG_ROOT` at Visual Studio's bundled vcpkg, which has no `spdlog`.
  - One compile error fixed on the way: `RE::UI::GameIsPaused()` is not `const`.
- **T044 static checks**: passed.
  - `BeginDisabled(!cfg.spellCooldownsPatch)` (line 1370) / `EndDisabled()` (line 1407): an unconditional pair.
  - Store writes (`Start`, `Tick`, `Clear`) only in `src/Domain/MagicStatePump.cpp` and
    `src/Application/SpellSystemController.cpp`.
  - `_left = {}` / `_right = {}` / `ModeFor(hand) = {}` only in `ResetHandMode`.
  - `MagicStatePump.cpp` hunks: the includes, `OnSpellFired`'s `pressActive` branch and the new functions at the end.
    `PumpAutomatic`, `PumpCastPhase` and `OnCasterInterrupt` are unchanged.
- **Pending, in game (user)**: T024, T029, T037, T039, T040, T045, through `quickstart.md`. Record there the
  `caster=` state of the `stream end` lines (R2 hypothesis) and the hand of the ritual spell (§8 step 6).

### 2026-12-07, after the in-game validation

- **Validated in game by the user**: every quickstart scenario works.
- **Default table** (user's values; T003, T027 first shipped every cell at `0.0`): `kDefaultSpellCooldownSecs` in
  `include/Shared/SpellCooldownLimits.h` is the initial value of `MagicConfig::spellCooldownSecs` and the fallback of a
  missing `[SpellCooldowns]` key; the shipped `IntegratedMagic.ini` carries the same values.

| Type | Novice | Apprentice | Adept | Expert | Master |
|---|---|---|---|---|---|
| Concentration | 1 | 3 | 6 | 10 | 15 |
| Cast | 3 | 6 | 10 | 15 | 30 |
| Bound | 30 | 33 | 36.5 | 40 | 44 |
