# Integrated Magic — Development Guide

SKSE plugin for Skyrim SE/AE. A hotkey-driven magic slot system: assign spells, shouts, and powers to numbered slots; press a hotkey to equip them, cast, then auto-restore previous equipment. Inspired by action games like Black Myth: Wukong.

Built with CommonLibSSE-NG (C++23), ImGui (HUD), Microsoft Detours (hooks). Output: `IntegratedMagic.dll` in `SKSE/Plugins/`.

---

## Architecture layers

```
Inbound Hooks → Input Layer → Application Controllers → Domain (MagicState)
                                                       ↘ Outbound Adapters → Game
                HUD (ImGui) ←←←←←←←←←←←←←←←←←←←←←←←←←↗
```

| Layer | Namespace | Location |
|---|---|---|
| Inbound hooks (game → plugin) | — | `include/Adapters/Inbound/`, `src/Adapters/Inbound/` |
| Outbound adapters (plugin → game) | — | `include/Adapters/Outbound/`, `src/Adapters/Outbound/` |
| Application controllers | `Application::` | `include/Application/`, `src/Application/` |
| Domain / state machine | `IntegratedMagic::` | `include/Domain/`, `src/Domain/` |
| Input processing | `Input::` | `include/Input/`, `src/Input/` |
| UI / HUD | `UI::` | `include/UI/`, `src/UI/` |
| Config & persistence | `IntegratedMagic::Config::` | `include/Config/`, `src/Config/` |
| Shared value types | `IntegratedMagic::` | `include/Shared/` |
| Save/load persistence | `IntegratedMagic::` | `include/Persistence/`, `src/Persistence/` |

Entry point: `src/plugin.cpp` — SKSE plugin init, registers hooks, handles save/load events.
Hook installation: `include/Hooks.h` / `src/Hooks.cpp` (see [Hooks](#hooks)).

---

## Hooks

All hooks are installed once by `IntegratedMagic::Hooks::Install_Hooks()` during `SKSEPluginLoad`. The exceptions are `WndProcHook`, which `D3DInitHook` installs once the game window exists, and `MenuInputShieldHook`, which `DXGIPresentHook` installs on the first hotkey capture. Each `Install()` logs `[Hooks] <Name> installed` at `info` level, so the lines appear in release builds too.

| Hook | Kind | Trampoline bytes | Target |
|---|---|---|---|
| `PollInputDevicesHook` | call (5-byte) | 14 | `RelocationID(67315, 68617)` + `VariantOffset(0x7B, 0x7B, 0x81)` |
| `PlayerAnimGraphHook` | vtable | 0 | `VTABLE_PlayerCharacter[2]`, slot 1 (`BSTEventSink<BSAnimationGraphEvent>::ProcessEvent`) |
| `D3DInitHook` | call (5-byte) | 14 | `RelocationID(75595, 77226)` + `VariantOffset(0x9, 0x275, 0x9)` |
| `DXGIPresentHook` | call (5-byte) | 14 | `RelocationID(75461, 77246)` + `VariantOffset(0x9, 0x9, 0x15)` |
| `MagicCasterInterruptHook` | vtable | 0 | `VTABLE_ActorMagicCaster[0]`, slot 8 |
| `MagicCasterStartCastHook` | vtable | 0 | `VTABLE_ActorMagicCaster[0]`, slot 6 |
| `WndProcHook` | window procedure | 0 | `SetWindowLongPtr` on the game window |
| `MenuInputShieldHook` | call (5-byte) | 14 | Same site as `PollInputDevicesHook`. Installed on the first hotkey capture, after the hooks other plugins install there at load (SKSE Menu Framework, Input Manager), so it is the outermost thunk (spec 009) |
| `EngineObservers` action detour | detour | 0 | `RELOCATION_ID(40551, 41557)`, the function that runs an action of an actor (accepted / refused) (spec 020) |
| `EngineObservers` graph notify | vtable | 0 | `VTABLE_PlayerCharacter[3]` (`IAnimationGraphManagerHolder`), slot 1 (`NotifyAnimationGraph`) (spec 020) |
| `EngineObservers` clips | vtable | 0 | `VTABLE_hkbClipGenerator[0]`, slots 4 (`Activate`) and 7 (`Deactivate`) (spec 020) |

The three `EngineObservers` hooks install together and log one line, `[Hooks] EngineObservers installed action=<0|1> graph=<0|1> clip=<0|1>`. The bow mod (Integrated-bow-like-Zelda-BOTW) and SkipEquipAnimation patch the same detour target and vtable slots, so every thunk calls the previous function with the same arguments and returns its result (contract G4). The bow mod installs at `kDataLoaded`, after this plugin's `SKSEPluginLoad`, so its thunks are the outer ones whatever the DLL order.

### Hook space (trampoline) policy

Call-site hooks (`Hook::stl::write_call` / `write_jmp` in `extern/Detours/HookUtil.hpp`) write their jump stubs into `SKSE::GetTrampoline()`. That space is **reserved exactly once**:

- **Where**: `src/plugin.cpp` → `SKSE::Init(skse, {.trampoline = true, .trampolineSize = IntegratedMagic::Hooks::kHookSpaceBytes})`. The budget lives in `include/Hooks.h` (`kCallHookBytes`, `kCallHookCount`, `kHookSpaceBytes = 128`), and a `static_assert` keeps usage at or below 75%.
- **Fallback**: if SKSE exposes no trampoline interface, `Install_Hooks()` allocates `kHookSpaceBytes` itself with `Trampoline::create` and logs a warning.
- **Cost per helper**: `write_call<T, 5>` / `write_jmp` = 14 B, `write_call<T, 6>` = 8 B, `write_vfunc` / `write_detour*` = 0.
- **Forbidden**: `SKSE::AllocTrampoline`. It is deprecated in CommonLib v16, and since v10.1.0 only the *first* call is honored. Helpers must never reserve space themselves; they only check it (`Hook::stl::detail::EnsureHookSpace`, which fails with a message naming the calling `Install()`) and consume it.
- **Startup report**: `Install_Hooks()` ends with `[Hooks] hook space: <used> / <capacity> B used (<pct>%), SKSE trampoline interface: <yes|no>` and warns above 75%.

**Adding a hook**:

1. Install it from `Install_Hooks()`, or from a hook that runs later, as `WndProcHook` does.
2. If it uses the trampoline, bump `kCallHookCount`, or adjust the byte math for 6-byte patches. If the `static_assert` fires, raise `kHookSpaceBytes`.
3. Log `spdlog::info("[Hooks] <Name> installed")` after the patch is written.
4. Add it to the table above.

> History: commit `6188de8` (#64) removed the old upfront `AllocTrampoline(64)`. It went unnoticed until the CommonLib update to v10.1.0 (`8aaf4bb`) made repeated reservation requests no-ops, after which the second call hook failed with `Trampoline.cpp(164): Failed to handle allocation request`. See `specs/001-fix-trampoline-allocation/`.

### Animation events

`PlayerAnimGraphHook` patches the player's `BSTEventSink<BSAnimationGraphEvent>::ProcessEvent` (`RE::VTABLE_PlayerCharacter[2]`, slot 1). After calling the original handler, its thunk calls `AnimListener::HandleAnimEvent` (`include/Adapters/Inbound/AnimEventAdapter.h`), which forwards the event tag to `Application::SpellSystemController::NotifyAnimEvent`.

`AnimEventAdapter` is a stateless free function and needs **no instance and no `AddEventSink` registration**. Registering it as an event sink as well would deliver every animation event twice. Since spec 020 it also records each tag as an annotation observation (`EngineObservers::RecordAnnotation`), for the cast signals.

---

## Key singletons

| Singleton | Purpose |
|---|---|
| `IntegratedMagic::MagicState::Get()` | Core state machine — spell activation lifecycle |
| `Application::SpellSystemController::Get()` | Drives MagicState each frame, handles events |
| `Application::InputController::Get()` | Processes raw input, slot edge detection |
| `Application::HudController::Get()` | Drives HUD frame rendering |
| `IntegratedMagic::SlotCooldownTracker::Get()` | Per-slot cooldown progress tracking |
| `IntegratedMagic::Config::MagicConfigAdapter::Get()` | Config read/write |
| `IntegratedMagic::SaveSpellDB::Get()` | Per-save slot assignments |
| `IntegratedMagic::SpellSettingsDB::Get()` | Global per-spell activation mode settings |
| `IntegratedMagic::SpellCooldowns::Get()` | Running spell cooldowns, keyed by spell (spec 012) |
| `IntegratedMagic::SpellCooldownFile::Get()` | Per-spell cooldown values from `SpellCooldowns.txt` (spec 012) |
| `IntegratedMagic::ShoutCooldowns::Get()` | Running shout cooldowns, keyed by shout (spec 013) |
| `IntegratedMagic::Observe::ObservationQueue::Get()` | What the engine observers saw, mutex-guarded, drained once per frame (spec 020) |
| `IntegratedMagic::PresetDB::Get()` | Preset files and the in-memory auto-switch index (spec 022) |
| `Application::PresetController::Get()` | Applies a queued preset on the frame path; auto-switch sampling (spec 022) |
| `Application::CastSignalTracker::Get()` | Drains the observations, links them to the plugin's attack commands, builds the frame's cast signals (spec 020) |

> **Note:** Spell assignment is done via free functions in `IntegratedMagic::MagicAssign` (see `include/Shared/AssignService.h`): `ComputeSpellAssignment`, `ComputeShoutAssignment`, `ComputeClearHand`, `ComputeClearShout`. These are not a singleton.

---

## Per-frame data flow

```
PollInputDevicesHook thunk
  → Observe::FrameClock::BeginFrame() — the frame number every observation and trace line carries
  ↓
InputController::ProcessAndFilter(input_events)
  → InputController processes raw input
  → KeyStateStore updated (atomic per-key booleans)
  → HotkeyMatcher tests each slot combo
  → SlotEdgeStore detects press/release edges
  → ExclusiveStore enforces one-at-a-time activation
  ↓
SpellSystemController::OnFrame(dt, inputBlocked)
  → CastSignalTracker::OnFrame — drains the ObservationQueue, links late actions to commands
    (AttackDelivery::OnObservations), polls casters and player state, builds the frame's CastSignals
  → OnDeliveryOutcomes() — outcomes linked late reach MagicState::OnAttackOutcomes
  → MagicState::OnCastSignals(signals, frame, heldByGame, equipOrDraw, gameEquip) (not while input is blocked)
      → retry releases (origin Restart) and a safety-limit exit
  → UpdateObservationFilter() (again at the end of OnFrame)
  → UpdateSpellCooldowns / UpdateShoutCooldowns / ConsumeInputExitRequests
  → PresetController::OnFrame(dt) — a queued preset applies (after its forced exit and restore); else auto-switch
    samples the stance every 0.5 s (spec 022)
  → InputController::ConsumePressedSlot() / ConsumeReleasedSlot()
  → MagicState::OnSlotPressed(slot) → returns SlotPressAction
      • Snapshots current equipment → RestoreContext
      • Builds EquipIntents (which spells for which hands)
      • Sheathed activation of a spell slot: needsSkipEquipVars → MagicAction::SetSkipEquipVars;
        raiseHands (a right-hand-only slot) → DrawWeaponMagicHands(true). A left-only slot leaves the draw
        to the game (#71). Spec 019: when the slot casts with the left hand and the right hand holds a spell,
        clearRightSpell → ClearHandSpell(snapshot right spell) first, restored after the slot. A two-spell slot
        equips only its left spell, raiseHandsAfterEquip → DrawWeaponMagicHands(true) after that equip, and
        defers its right spell (SessionState::deferredRightSpell) until the hands are drawn. With the hands already
        drawn (spell right hand, no left spell, Skip Equip Animation on, new session): a left-only slot clears the
        right spell the same way; a two-spell slot sets fullEquipAnim (InstantEquipAnim off, no skip)
      • Two-handed weapon in the hands: removeTwoHanded; the equips come later (see Two-handed weapons)
  → ExecuteSlotEquip(SlotEquipPlan): MagicAction::EquipSpellInHand, OnEquipComplete, presses
  → MagicState::PumpAutomatic(dt) — advances auto-cast phases; retry presses (origin Retry)
  → MagicState::PumpAutoAttack(dt) — holds synthetic attack input
  → every attack press, held repeat and release is queued in SyntheticInput as an AttackCommand
  ↓
HudController::OnFrame()
  ↓
FlushSyntheticInput(events, blocked)
  → AttackDelivery::BeginDelivery(blocked) — closes finished held-repeat runs, owed releases first
  → walks the SyntheticInput queue in order: attack commands → AttackDelivery::Deliver (checks, DeliveryScope),
    shout inputs → their own path
  ↓
SpellSystemController::OnDeliveryOutcomes() — what the delivery learned reaches MagicState in the same frame
  ↓
original PollInputDevices inside RealInputDispatchScope (actions the real events run are traced src=real)
  ↓
DXGIPresentHook → HudManager::DrawHudFrame()
  → Reads MagicState + slot config → HudView
  → SlotDrawer renders slot circles, icons, cooldowns
  → PopupDrawer renders assignment popup if HUD toggle was pressed
  → Mouse click on popup → MagicAssign::ComputeSpellAssignment()
```

---

## MagicState — state machine

`include/Domain/State.h`. The heart of the system. Three files implement it:
- `src/Domain/MagicStateLifecycle.cpp` — slot press/release, snapshot, restore, equip-complete
- `src/Domain/MagicStatePump.cpp` — per-frame pump, interrupt/castStop handling, phase transitions
- `src/Domain/MagicStateSlot.cpp` — `EnterHand`, `TogglePressHand`, `DisableHand`, `FinishHand`, `PrepareSlotEntry`, `SetModeSpellsFromHand`

### Key structs inside MagicState

**`SessionState _session`** — overall session status:
- `active`, `activeSlot` — is a slot currently active and which one
- `wasHandsDown` — was the player's weapon state `kSheathed` when the slot was pressed
- `isDualCasting` — both hands have the same spell (dual cast mode)
- `activeTimeoutSecs` — safety timeout counter to force-exit hung sessions (30 s). While a hand holds the weapon its bound weapon spell summoned (`IsBoundWeaponHeld`), the counter restarts instead (spec 017)
- `activeLeftID`, `activeRightID`, `activeShoutID` — FormIDs of the active slot's spells/shout
- `deferredRightSpell` / `deferredRightWaitSecs` — spec 019: a two-spell slot activated sheathed draws with its left spell only; its right spell waits here until the weapon state is `kDrawn` (at most `kMaxDeferredRightEquipSecs` = 1.5 s), then `PumpAutomatic` returns `equipDeferredRight`, the controller equips it with `skipAnim = true` and presses both hands together. While set, `OnEquipComplete` dispatches nothing and no cast phase is pumped. Cleared by `ClearDeferredRight()` (new session, overwrite, `ResetSessionState`)
- `modeSpellLeft`, `modeSpellRight` — pointers to the equipped spells (used to match caster events)

**`HandMode _left / _right`** — per-hand cast state (same struct for both hands):
- `mode` — `ActivationMode::Hold | Press | Automatic`
- `holdActive` — hotkey is being held (Hold mode)
- `pressActive` — toggle is on (Press mode)
- `autoActive` — automatic cast is running
- `wantAutoAttack` — whether synthetic attack input should be injected for this hand
- `autoCastPhase` — `Idle → StartRequested → Casting → WaitingChargeRelease → Done`
- `waitingChargeComplete` — charge is in progress, waiting for `IsChargeComplete`
- `chargeComplete` — charge spell has been detected as fully charged
- `holdFiredAndWaitingCastStop` — Hold mode: attack was sent, waiting for final castStop
- `pendingRestartNextFrame` — a retry's UP was dispatched; its DOWN goes in a later frame than `restartReleaseFrame`
- `needsManualFireInKReady` — cast was confirmed externally without a synthetic hold; fire via stopAttack from kReady
- `chargeSkipped` — Skip Channeling forced this hand's charge in the current attempt. An interruption while set is a real failure (finish + finalize, no retry), never "spurious". Reset by `FinishHand`, `RequestAutoAttackStart`, the post-cast spurious branch and every value reset of `HandMode`
- `skipMagickaOwed` — Skip Channeling: the charge cost the game did not drain because the charge was skipped. Set with `chargeSkipped`, paid by `OnSpellFired` (`SpellFiredResult::magickaToDrain`), and reset in the same places as `chargeSkipped`, so a failed attempt costs nothing extra
- `cooldownStreamID` / `cooldownStreamSlot` — spell cooldowns (spec 012): the concentration spell streaming from this hand's slot, and its slot. Set at `StartCastImpl`, ended by the caster poll (`OnCooldownStreamEnded`), and flushed (cooldown started) by `FinishHand` and by every `ResetHandMode`
- `actionAccepted` — spec 020: the hand's press or a held repeat ran the expected action, accepted, in this attempt. Needed (with the caster in `kUnk02`) to confirm through the caster
- Start of the attempt (spec 020, reset by `RequestAutoAttackStart`, `FinishHand` and every `HandMode` reset):
  - `startWait` (`StartWait`) — `Pressed` (the press went out, waiting for its outcome or the confirmation), `Blocked` (refused for a passing reason, waiting for a signal), `Paused` (not delivered because of a menu or the pause, waiting for `MenuClosed`)
  - `startRefusedFrame` — frame of the refusal; only a signal of a later frame frees the retry
  - `equipHold` — the refusal came while the game's own equip ran: only an equip signal frees the retry
  - `startRetryFrame` — 0, or the frame from which a freed retry is sent (the signal's frame + 1, so a held repeat gets one frame to start the cast first)
  - `restartReleaseFrame` — frame of a retry's release; its press waits for a later frame (`pendingRestartNextFrame`)
  - `startQuietSecs` / `startTotalSecs` — the safety limits: quiet time is reset by every signal and does not advance while the game holds the player, an equip or draw animation plays, or the hand is `Paused`; total time is never reset during the attempt
  - `lastStartSignal` — the last signal seen, for the safety-limit trace only
- `releaseInterrupted` / `releaseRetried` / `staleFireExpected` — spec 020, the lost release (see the cast phase loop)
- `castingElapsedSecs` — elapsed time since cast confirmed (Casting phase)
- `waitingSpellFireFinalize` — waiting for spell fire event or caster idle to finalize
- `spellFireFinalizeSecs` — time since spell fire finalize was scheduled
- `finished` — this hand is done

**`RestoreContext _restore`** — equipment restoration:
- `snapshot` (`HandSnapshot`) — captured left/right objects + spells + shout before activation
- `prevExtraEquipped` — additional worn items to restore (overlay items)
- `dirtyLeft / dirtyRight / dirtyShout` — which slots were modified and need restoring
- `pendingRestore` — restore scheduled immediately after session ends
- `pendingRestoreAfterSheathe` — restore waits for sheathe animation to complete
- `sheatheAnimComplete` — sheathe animation event was received
- `pendingPowerRestore` — power/shout restore deferred until animation settles
- `pendingPowerRestoreDelaySecs` — countdown for power restore delay
- `sheatheWaitSecs` — time spent waiting for sheathe; gives up after `kSheatheWaitTimeoutSec`

**`AutoAttackState _aa`** — synthetic attack hold state: `heldLeft/heldRight`, `secsLeft/secsRight`; helpers `Held(Hand)`, `Secs(Hand)`.

**`FrameFacts _frameFacts`** — spec 020: the frame number and the tracker's frame facts (`heldByGame`, `equipOrDraw`, `gameEquip`), stored by `OnCastSignals` for the rest of the frame (`PumpCastPhase`, `OnAttackOutcomes`, `OnCasterInterrupt`). The domain sees no game types: the tracker interprets them.

**`ShoutState _shout`** — voice slot lifecycle:
- `modeShoutID`, `finished`, `held`, `heldSecs` — shout/power identity and hold state
- `isPower` — true if the equipped form is a Power (not a shout)
- `powerAutoSecs` — elapsed time for Automatic-mode power hold
- `waitingStopEvent` — waiting for `shoutStop` anim event before finishing
- `started` / `startWaitSecs` — spec 018: the voice started this slot's shout or power (latched), and the unpaused time waited for it. At `kMaxShoutStartSecs` (1.5 s) the slot ends (see [Slot ownership](#slot-ownership-spec-018)). Reset by `Reset()` and by `PrepareSlotEntry`
- `dirty` — shout slot was modified

### Activation modes

| Mode | Behavior |
|---|---|
| `Hold` | Hotkey held → cast loop. Release → restore. Uses `holdActive` + `holdFiredAndWaitingCastStop`. |
| `Press` | First press activates, second press (or cast end) deactivates. Uses `pressActive`. |
| `Automatic` | Fires once, auto-exits on cast complete. Uses `autoActive` + `AutoCastPhase`. |

### SpellType enum

`include/Shared/SpellType.h`: `Unknown`, `Concentration`, `Cast`, `Bound`, `Power`, `Shout`.

---

## Automatic mode — cast phase loop

For `Automatic` (and `Hold` with `wantAutoAttack`), the plugin drives the cast via synthetic attack input:

1. **StartRequested** — attack button held DOWN. The start is driven by what the game did, not by timers (spec 020, `specs/020-auto-attack-rework/`, contract G7). Each plugin-cast hand is in one wait (`StartWait`):
   - **Pressed**: the press went out. Its outcome comes from `AttackDelivery` (`MagicState::OnAttackOutcomes`):
     - not delivered for a permanent reason (handler missing or disabled, fighting controls off, cannot process): the session ends (`ForceExit`). Log: `[Trace] ... start not-delivered hand=<L|R> reason=<...> -> ForceExit`;
     - not delivered because of a menu or the pause: `Paused`;
     - the expected action accepted (in the delivery, or linked late from the player's update): `actionAccepted`;
     - the action refused, or no action while the caster is still below `kUnk02`, and no action accepted yet in the attempt: `Blocked` (`BlockStart`). An `Interrupt` signal on a `Pressed` hand does the same.
   - **Blocked**: waits for a state-change signal (`CastSignal`, built by `CastSignalTracker`: clip end, annotation, graph notify, weapon state, caster state, equip end, game-hold end, interrupt, menu closed) observed in a later frame than the refusal. When the refusal came while the game's own equip ran (`equipHold`), only an equip signal frees it (an equip clip's end, `Magic_Equip_Out`, `IsEquipping` 1 → 0, an expired equip clip). The retry goes out from the next frame (`startRetryFrame`), so a held repeat still gets a frame to start the cast: `RetryStart` releases the hand (origin `Restart`), and its press goes out in a later frame (origin `Retry`, `restartReleaseFrame`).
   - **Paused**: `MenuClosed` retries it.
   - **The game's own equip** (`IsGameEquipRunning`, read as `FrameFacts::gameEquip`): a `MagicForceEquip*` action accepted since the last plugin press and not yet ended by an equip signal, or an `*Equip*.hkx` clip of the player active. Clips are keyed by generator and expire after 2.0 s (`kMaxEquipClipSecs`): the shield draw activates its equip clips in two graphs and deactivates one, which once held the flag on for minutes.
   - **Confirmation** (`Casting`): the caster in `kUnk02` with `actionAccepted` (`confirm:caster`), or `OnCasterStartCast` of the slot spell (`confirm:startcast`; for concentration it comes before the held repeat's action is linked, so it does not need `actionAccepted`).
   - **Safety limits** (`PumpAutomatic`, research R12): quiet time `kMaxCastStartSecs` (1.0 s, no signal, not counted while the game holds the player, an equip or draw animation plays, or the hand is `Paused`) or total time `kMaxCastStartTotalSecs` (3.0 s) ends the session through `ForceExit`. They replace the spec 005 retry bound (`startFailSecs`), the spec 007 equip-animation pause (`equipAnimGraceSecs`, 2.0 s), the 0.15 s redispatch timer (`kRedispatchInterval`) and the 0.2 s spurious-interrupt window (`kSpuriousInterruptWindowSecs`), all removed.
     - **Exception** (`PartnerCarriesDualCast`, spec 015): in a dual cast carried by one caster (dual-cast perk: the partner is past `StartRequested`, its caster flagged `kDualCasting` and not idle), the idle hand is not a failed start. Log: `PumpAutomatic: hand=<L|R> idle, partner carries the dual cast -> safety limit skipped`.
   - **Dual-cast sync**: a retry of a dual-cast hand retries its partner too when the partner is still starting: both UP in one frame, both DOWN in the next. A `Blocked` hand does not retry while its partner is past `StartRequested` or holds an accepted action.
   - **Traces** (`[Trace] f=<n>`, debug build): `start hand=<L|R> <wait> -> <wait> why=<...> equip-hold=<0|1> caster=<n>`, `start hand=<L|R> retry freed signal=<kind> ... -> retry at f=<n>`, `start retry hand=<L|R> signal=<kind> dual=<0|1>`, `start hand=<L|R> Pressed -> Casting why=confirm:<caster|startcast>`, `start safety-limit hand=<L|R> limit=<quiet|total> ...`, `signal <kind> ...`, `game-equip on|off (action=<0|1> clips=<n>)`, `equip clip expired '<name>' after <s>s`. Format: `specs/020-auto-attack-rework/contracts/debug-trace.md`.
2. **Casting** — caster reached `kUnk02`. Accumulates `castingElapsedSecs`. Waits for `IsChargeComplete`.  
   - `SkipChanneling` patch (Automatic, or Press with auto-attack): once per attempt, when the caster is in `kUnk02` and the slot spell is classified `Cast` or `Bound` (`DetectSpellType`) with charge time > 0, the domain emits `forceChargeComplete`. `SpellSystemController` then calls `MagicAction::ForceChargeComplete`, which zeroes `castingTimer`.
     - **Magicka**: the game drains a charge's cost progressively (cost × frame / chargeTime), so a skipped charge pays almost nothing by itself. The domain records the unpaid part in `skipMagickaOwed`: `cost × (castingTimer − frame) / chargeTime`, where the frame term is what the game still drains in the skip frame. In dual cast with two casters charging, each hand owes half of `cost × GetDualCastCostMultiplier`. With one caster charging the dual cast (the dual-cast perk's normal case), that hand owes the skipped part of the whole `cost × GetDualCastCostMultiplier`, and the partner owes nothing. `OnSpellFired` returns it as `magickaToDrain`; in dual cast the first fire event pays both hands' owed amounts when either hand has `chargeSkipped`, whichever hand the event names. `SpellSystemController` calls `MagicAction::DrainMagicka` **after the spell fired**. Never drain during the charge: that makes the game cancel the cast, which caused the bound-weapon restart loop.
     - **Dual cast**: `PumpCastPhase` only reports `chargeSkipEligible`, and `PumpAutomatic` decides once per attempt, while neither hand has `chargeSkipped`:
       - both hands eligible (two casters charging): force both in the same frame;
       - one hand eligible, the partner caster idle (`kNone`) and the eligible caster flagged `kDualCasting`: force that hand only. With the dual-cast perk the game charges the dual cast through one caster, so this is the usual case (spec 014);
       - otherwise: nothing. One of two charging casters is never forced alone.
     - **Same spell in both hands without the perk** (spec 020, `SessionState::pairedHands`, set at `OnSlotPressed` when both hands hold the same spell with auto-attack and `isDualCasting` is false): two separate casts, but `PumpAutomatic` forces both charges in the same frame, or neither, so both hands release and fire together. A hand charging alone charges normally. Each hand owes the skipped part of its own cost (`cost`, no dual multiplier) and pays it at its own fire event. Forced apart, the first hand fired alone and the game's `MagicForceEquip` (after the two-hand equip) or `MagicWeap_ForceEquip` (after the first bound weapon summon) killed the other hand's release. Log: `SkipChanneling: applied paired L+R ...`.
       - Either hand's `chargeSkipped` ends the attempt's skip. Logs: `SkipChanneling: applied dual hand=<L|R> (one caster) ...` and, when a dual charge completes without the skip, `SkipChanneling: not applied dual hand=<L|R> ... reason=<partner busy|no dual flag|never eligible>`.
     - **Failure**: an interruption after the skip ends the hand(s) with no retry, unless the game's own equip runs (see below).
     - See `specs/002-fix-skip-channeling-bound/` and `specs/014-fix-skip-channeling-dual/`.
   - **Interruption while the game's own equip runs** (spec 020): the hand goes back to `StartRequested`, `Blocked` with `equipHold` (charge and skip state reset), and retries on the equip's end. Log: `start hand=<..> Pressed -> Blocked why=interrupt:game-equip`.
   - **Real interruption** (any other interruption after the confirmation): `OnCasterInterrupt` calls `FinishAndFinalize` for the hand, and for its dual-cast partner. That is `FinishHand` + `ScheduleSpellFireFinalize`, so the session ends and the gear comes back once nothing is left. Before spec 005 the hand was only finished, and the slot stayed active until the 30 s timeout (Automatic) or the hotkey release (Hold). Log: `OnCasterInterrupt: hand=<..> real interrupt -> finish + finalize session`.
3. **WaitingChargeRelease** — charge detected as complete. Attack button released UP. Spell fires.
   - **Lost release** (spec 020, `releaseInterrupted` / `releaseRetried` / `staleFireExpected`): an interruption here comes before the spell fired. The usual cause is the game's `MagicForceEquip`, about 0.1 s after a two-hand spell equip, which kills the first hand's release in a same-spell slot without the dual-cast perk when Skip Channeling made it that fast. `OnCasterInterrupt` only marks the hand. Once the caster is idle with no fire, `PumpCastPhase` retries the attempt once (back to `StartRequested`, DOWN next frame) instead of finishing the hand. The safety limits still apply, and dual cast is excluded. The lost release may still send its fire event a few frames late; `OnSpellFired` ignores a fire event while the hand is only marked, or after the retry until it reaches `WaitingChargeRelease` again (the caster state cannot tell: a real fire event also arrives with the caster back in `kNone`). The spell cooldown started at the lost release keeps running. Logs: `[State] OnCasterInterrupt: hand=<..> release interrupted before the fire ...`, `[FLOW] PumpCastPhase: hand=<..> release lost (interrupted before the fire) -> retry (DOWN next frame)` / `release lost again -> finish (retry already used)`, `[State] OnSpellFired: hand=<..> late fire event of the lost release -> ignored (phase=<n>)`.
4. **Done** — `OnSpellFired` received; `FinishHand` called; session exits.

---

## Spell cooldowns (spec 012)

An opt-in patch (`spellCooldownsPatch`, off by default): a spell released from a slot is blocked in every slot for its cooldown. Shouts and powers keep the game's own cooldowns (`SlotCooldownTracker`), unless separate shout cooldowns are on ([spec 013](#separate-shout-cooldowns-spec-013)). See `specs/012-spell-cooldowns/`.

- **The release** (`SpellSystemController::OnCastStarted` → `NoteSpellRelease`, after the original `StartCastImpl` ran):
  - **Cast and Bound spells**: released at `StartCastImpl` → `MagicState::OnSpellReleased`.
  - **Concentration spells**: `StartCastImpl` sets the hand's stream watch (`BeginCooldownStream`). `UpdateSpellCooldowns` polls the hand's caster each frame; once it no longer streams that spell (not in `kUnk04`, `kCharging` or `kCasting`, or another spell), `OnCooldownStreamEnded` releases it. `StartCastImpl` reports the cast while the caster is still in `kUnk04`, so testing `kCasting` alone ended every stream on the next frame (fixed in spec 015). If the hand ends first, `FinishHand` / `ResetHandMode` flush the watch and start the cooldown there.
  - **Attribution** (`AttributeRelease`): only the active session's spell in that hand counts. A two-handed spell (stored in the slot's left entry) reported on the other caster is counted on its session hand. Casting outside the plugin never starts a cooldown.
- **The value** (`MagicConfigAdapter::ResolveCooldown`, read at the release): the `SpellCooldowns.txt` entry, else the `[SpellCooldowns]` table cell of `DetectSpellType` × `DetectSpellLevel` (the costliest effect's minimum skill: <25 Novice, 25–49 Apprentice, 50–74 Adept, 75–99 Expert, ≥100 Master), 0 for powers and shouts. A cooldown already running keeps its time, so a dual cast starts one.
- **No hand rule** (spec 020): a cooldown never ends the hand. Press waits for its second press and Hold for the hotkey release, with or without auto-attack, while the cooldown runs; Automatic and Hold with auto-attack end after the cast by themselves; a bound weapon stays summoned (see [Bound weapons](#bound-weapons-spec-017)). During the cooldown the spell stays in hand and the player may still cast it with the game's button: the cooldown only blocks activating slots. Specs 012 to 017 ended Press and Hold without auto-attack at the release (`ApplyCooldownHandRule`, removed in spec 020 after the in-game run of 2026-12-12).

- **Slot cooldown (spec 015)**: a slot with a spell in each hand also goes on its own cooldown, `max(a, b) + 50% × min(a, b)` of the two spells' cooldowns (`TwoSpellSlotCooldownSecs`, `Shared/SpellCooldownLimits.h`). The two may be the same spell: a dual-cast Fireball (10 s) slot waits 15 s. A single spell or a two-handed spell (left entry only) gets none.
  - **The start**: `MagicState::StartSlotCooldown`, at the activation's first counted release, from `OnSpellReleased` and from `FlushCooldownStream` (a flushed concentration stream does not go through `OnSpellReleased`). It does not depend on the released spell's own cooldown, so the other hand not casting does not matter. The spells are the session's `activeLeftID` / `activeRightID` while the session is on that slot, else the slot assignment. A later release logs `slot already running`.
  - **The store**: a second map in `SpellCooldowns`, keyed by slot number (`StartSlot`, `GetSlot`, `TickSlots`, `SlotCount`), so it survives reassigning, removing or swapping the slot's spells. `Clear`, `Empty` and `ClearCount` cover both maps; it ticks and clears with the spell cooldowns.
  - **The reader**: `SlotSpellCooldown` returns the cooldown that ends last among the slot cooldown and the slot's spells' cooldowns (`fromSlot` marks the slot one), which the gate, the HUD and the popup read. The ring follows that one and can jump when another becomes the last. Shout slots ignore it while it keeps counting down.
  - See `specs/015-two-spell-slot-cooldown/`.
- **The gate** (`OnSlotPressed`): right after the "active slot pressed again" branch, so a Press session can still be turned off; a slot whose `SlotSpellCooldown` is on cooldown ignores the press (no gear change, no exit). Shout slots are never checked.
- **The clock** (`UpdateSpellCooldowns`, first in `SpellSystemController::OnFrame`): ticks only while `!UI::GameIsPaused()`.
- **The clears** (`ClearSpellCooldowns`: drop the watches, then `SpellCooldowns::Clear()`): `kPostLoadGame`, `kNewGame`, `NotifyLoadGame` (`TESLoadGameEvent`, through `DropSession`, which drops the watches before its exit), and the first frame the patch is seen off.
- **The look**: `HudController` fills `onCooldown` / `cooldownProgress` of spell slots from `SlotSpellCooldown` (the spell that ends last), and `justFinishedCooldown` on the on → off edge; a change of `SpellCooldowns::ClearCount()` resets that edge, so a clear never pulses. The popup passes the cooldown to `DrawSlotVisual` only while the patch is on.
- **Logs** (`[Cooldown]`, debug): `release`, `stream start|end|flushed`, `release ignored`, `start`, `none`, `already running`, `end`, `slot=<s> press REFUSED: spell=...|slot cooldown ...`, `cleared (<reason>): <n> cooldown(s), <m> slot cooldown(s), <w> stream watch(es) dropped`; spec 015: `slot start: slot=<s> L=<id> (<a>s) R=<id> (<b>s) -> <t>s`, `slot already running`, `slot=<s> spells changed -> slot cooldown kept`, `slot end`. Always on: the file summary `[Cooldown] file: <k> spell cooldown(s) loaded, <s> line(s) skipped (<path>)` and one warning per bad line.

---

## Bound weapons (spec 017)

A slot whose bound weapon spell summoned its weapon keeps it until the player ends the slot. See `specs/017-fix-bound-weapon-cooldown-exit/`.

- **The cooldown**: starts at the summon and never ends the slot (spec 020 removed the cooldown hand rule for every spell).
- **The safety timeout**: `PumpAutomatic` restarts `activeTimeoutSecs` instead of `ForceExit` while `IsBoundWeaponHeld()`: a hand of the session, not finished, with a bound weapon session spell, and the player holding (either hand) the weapon that spell summons (`SummonsWeapon`, `Shared/SpellTypeDetector.h`). Once the weapon is gone the timeout is again the fallback exit.
- **The dismissal**: when the game unequips the slot's summoned weapon (its duration ended), `MagicEquipSink`'s unequip branch (not in slot setup, `IsAssociatedBoundWeaponOfSlot`) queues a task → `SpellSystemController::NotifyBoundWeaponDismissed` → `MagicState::OnBoundWeaponDismissed`, which `FinishAndFinalize`s the hand(s) whose session spell summons it (both in dual cast), and the slot ends with the restore. Ignored when the session is inactive, the hand is finished, the player still holds the weapon, or the hand still holds its spell (a weapon dropped when the slot equipped the spell).
- **Menus**: container, inventory, magic, map, journal and dialogue menus force the exit of a session (`NotifyMenuOpen`), except while `MagicState::StaysActiveInMenus()`: the weapon is summoned (`IsBoundWeaponHeld`) and no plugin-cast hand still holds its spell. What that needs elsewhere:
  - **Hotkey**: when the menu closes, `InputController` marks the active slot's `slotDown` again, so a release the menu swallowed gives its edge (Hold ends) and a key still held gives no new press.
  - **Restore**: `DropUnownedHands` (`InventoryUtil.h`) empties the hands whose snapshot item the player no longer has.
  - **Saves**: a save made with a slot active stores the hands' own gear (`MagicState::GearOwed` → `SaveSpells.json` `owedGear`, `OwedHandGear`); after a load it goes back on the first unblocked frame (`QueueGearAfterLoad`, `RestoreGearAfterLoad`).
  - **Leaving the game**: load, new game and the main menu end the session with no restore (`SpellSystemController::DropSession`): the snapshot belongs to the game that ended.
- **Other exits**: second press (Press), hotkey release (Hold), sheathing (`ShouldForceInterrupt`), and the other forced exits. Attacks with the weapon reach the game: the hand is not plugin-cast after the summon.
- **Logs** (debug): `[State] PumpAutomatic: TIMEOUT skipped, bound weapon in hand slot=<n> -> timer restarted`, `[EquipSink] bound weapon <id> of the active slot unequipped -> dismissal check`, `[State] OnBoundWeaponDismissed: weapon=<id> hand=<L|R|both> -> finish + finalize` / `ignored (<not active|still held|no hand>)`, `[SpellSystem] NotifyMenuOpen: '<menu>' opened, bound weapon in hand -> slot=<n> kept`, `[Input] Menu closed with slot=<n> active: hotkey <still held|released -> release edge>`, `[State] Restore: item <id> is no longer in the inventory -> hand left empty`, `[SaveLoad] saved with a slot active: gear owed ...`, `[SaveLoad] gear owed by a slot active at the save: ... -> restored`.

---

## Two-handed weapons (hand swap)

A slot activated with a greatsword, battleaxe, bow or crossbow in the hands. About 0.1 s after such a weapon leaves the hands, the game empties both hands, or gives back what they held before the weapon. Equipping the slot's spells over the weapon lost them that way: the plugin then punched until the safety limit, or ended by "spell mismatch" (in-game run of 2026-12-25). Why the game does it is not confirmed; `PlayerCharacter::lastOneHandItems` and the equip queue are the suspects.

- **The wait** (`SessionState::handSwap`, `HandSwap` in `State.h`): `OnSlotPressed` returns `removeTwoHanded` and no equips (`MagicAction::UnequipTwoHanded`). `PumpHandSwapWait` waits until the hands and the equip queue (`HasQueuedEquips`) are unchanged for `kHandSwapStableSecs` (0.15 s) and `kHandSwapStableFrames` (5), at most `kMaxHandSwapWaitSecs` (0.8 s). Then `PlanSlotEquip` plans the equips for the hands as they are (spec 019 rules included), and `PumpAutomaticResult::equipSlot` → `ExecuteSlotEquip` equips and presses. No hand is pressed meanwhile, and `_inSlotSetup` stays true, so what the game equips is not taken for the player's choice.
- **The repair**: until the cast starts (`IsHandSwapWatched`), a slot spell that leaves its hand releases the inputs and starts the wait again, for the missing spells only (`RepairHandSwap`), at most `kMaxHandSwapRepairs` (2) times; then `ForceExit`.
- **No attack without the spell** (every session): a hand in `StartRequested` that does not hold its slot spell (`HandHoldsSlotSpell`) gets no retry press and no held repeat.
- **Logs** (debug): `[Action] UnequipTwoHanded: ...`, `[State] HandSwap: settled|timeout after <s>s queued=<0|1> reequip=<0|1> <hands>`, `HandSwap: slot spell lost <s>s after the equip, repair <n>/2 <hands>`, `HandSwap: repairs used up -> ForceExit`, `[FLOW] PumpCastPhase: hand=<L|R> retry held back, ...`, `[Hands] f=<n> L=<id> R=<id> remembered=[<id>, <id>] queued=<0|1> ws=<n>` (on change, in and out of sessions), `[EquipSink] equipped|unequipped <id> (<kind>) slot=<n> setup=<0|1>` (every player equip event).

---

## Slot ownership (spec 018)

A slot whose shout, power or spell the character does not have does nothing, and a shout or power slot whose shout never starts ends by itself. See `specs/018-fix-unowned-slot-stuck/`.

- **The test** (`Shared/KnownForms.h`): `PlayerHasSpell` (spells and powers: `Actor::HasSpell`, or the base's or race's spell list) and `PlayerCanUseShout` (`Actor::HasShout` or those lists, and the first word learned, `GetKnown()`, and unlocked, record flag `kUnlocked`). Each returns an `OwnershipReason`.
- **Per slot** (`Domain/SlotOwnership.h`): `ComputeSlotOwnership(slot)` → `{assigned, owned, missingID, kind, reason}`. A spell slot is owned only when every assigned spell is (a slot with one of its two spells missing is refused).
- **The gate** (`OnSlotPressed`, `RefuseUnownedSlot` in `MagicStateSlot.cpp`): in both branches, right after the cooldown gate and before the overwrite of an active slot. A refused press changes nothing (no session, gear, input or cooldown, the active slot untouched). It is checked at every press, so a form learned again works at once.
- **The HUD**: `SlotView::owned`; `SlotDrawer` uses `castable = owned && (!hasSpells || canCast)`, so an unowned slot, shout slots included, gets the "cannot pay" look.
- **The start deadline** (`PumpAutomatic`, after the 30 s timeout): while a shout or power session is not finished and not `started`, `IsVoiceStarted(player, form)` (`Domain/CasterUtil.h`) latches the start when the voice caster (`CastingSource::kOther`) is out of `kNone` **and** its `currentSpell` is the slot's power or one of the shout's variation spells. Otherwise `startWaitSecs` grows; at 1.5 s the shout input is released and the slot ends through `ForceExit`, with the restore. `OnShoutStop` also latches `started`. Never use `HighProcessData::currentShout` for this: it stays set after a shout ends.
- **The forced-exit shout release**: `ForceExit` fills `StateExitResult::shout` when `_shout.held`, and `HandleForceExitResult` dispatches `DispatchShout(0, held)`; `PumpAutomatic`'s `mergeForceExit` carries it to `stopShout`. Before spec 018, no forced exit released a held shout input.
- **Logs** (debug): `[State] OnSlotPressed: slot=<s> press REFUSED: <spell|shout|power>=<id> not owned (<not known|no first word|word not learned|word not unlocked>)`, `[State] ShoutStart: slot=<s> form=<id> started after <x>s (caster=<state> spell=<id>)`, `... voice busy with spell=<id> -> not this slot's start` (first frame only), `... did not start in <x>s -> ForceExit`, `[State] ForceExit: shout input released held=<x>s`.

---

## Presets (spec 022)

A preset is the whole setup in one file; it can also switch in by itself when the player's stance changes. See `specs/022-merge-fork-features/` (research R9, data-model §8 and §9, `contracts/config-files.md` §5).

- **The files** (`PresetDB`, `include/Persistence/PresetDB.h`, file I/O only, main thread): `SKSE/Plugins/IntegratedMagics/Presets/<name>.json`, `formatVersion` 1: slot count, hotkeys, keyboard and gamepad modifiers, HUD layout and grid columns, the whole `styles.ini` text, slots and per-spell mode / auto-attack (never the icon), and an `autoSwitch` field that is no longer read (the setting is per save, see the index below). Forms are stable keys `<plugin lower-cased>|<8-hex local ID>` (`StableKeyOf`, `StableKeyResolver`, `include/Persistence/StableKey.h`). Names: 1-64 characters, `<>:"/\|?*` and control characters refused, trailing dots and spaces trimmed, unique ignoring case (`ValidateName`, `FindExisting`). Load clamps the slot count to 1-64, ignores extra entries and modifiers past 4, and returns `NewerVersion` (format above 1) or `Unreadable` (always-on warning); nothing is applied then.
- **Export** (Presets tab): `CaptureCurrent(name)` reads `MagicConfig`, the `styles.ini` file, the slots (`MagicConfigAdapter::ReadAllSlots`) and the slot forms' `SpellSettingsDB` entries; overwriting asks first; the save's auto-switch setting for that name is untouched.
- **Import**: the tab loads the file on the click (`PresetDB::Load`, never per frame) and queues the data, `PresetController::RequestApply(data, Full, manual = true)`. A load error shows its message and queues nothing. The menu never applies a preset itself.
- **The apply** (`Application::PresetController`, `SpellSystemController::OnFrame` after `ConsumeInputExitRequests`, before `DispatchSlotEvents`; it reads no file):
  1. a manual request with a session active → `SpellSystemController::ForceExitSession()` once, then the request waits while `MagicState::IsActive()` or `IsWaitingSheatheRestore()` (FR-022: the gear comes back first);
  2. config: slot count, hotkeys (slots past the count unbound), modifiers → `MagicConfig::Save()` + `NotifyConfigSaved()` (hotkey reload). `Full` writes the `styles.ini` text and applies it from memory (`StyleConfig::ApplyIniText`); `Gameplay` sets only `hudLayout` / `gridColumns` and saves the style;
  3. slots: each stable key resolved (a hand takes a spell, the voice a shout or a spell), the unresolved counted as skipped, `ApplyAllSlots`, then `SaveSpellDB::Upsert(CurrentSaveKey())` + `SaveToDisk` (no save loaded: memory only), `RequestFormIcons`;
  4. `SpellSettingsDB::SetByStableKey(..., keepIcon = true)` + `Save()`;
  5. the result for the menu (`TakeLastResult`, manual only: "imported", "N spell(s) skipped").
- **`CurrentSaveKey()`** (`include/Persistence/CurrentSave.h`, defined in `plugin.cpp`): the loaded save's key, empty before a load or in a new game not yet saved.
- **Auto-switch** (slice S7):
  - **Stances** (`include/Shared/StanceType.h`, no game types): 19 values, the 8 weapon stances `Fist`, `DualWield`, `SwordShield`, `SpellSword`, `DualSpell`, `Bow`, `TwoHanded`, `Staff`, the same while sneaking (`<Base>Sneak`, base + 8), `Sheathed`, `Werewolf`, `VampireLord`.
  - **Detection** (`Application::DetectCurrentStance`, `src/Application/StanceDetector.cpp`, ported from the fork): werewolf race `Skyrim.esm|0CDD84`, vampire lord race `Dawnguard.esm|00283A` (function-local statics; no Dawnguard = never), then the weapon state (`kSheathed` = `Sheathed`; drawing or sheathing = no sample, so a weapon swap with the weapons out, which draws again, never reads as `Sheathed`), then the right hand: spell = `DualSpell`, staff = `Staff`, bow or crossbow = `Bow`, two-handed = `TwoHanded`, one-handed with the left empty or a melee weapon = `DualWield`, a shield = `SwordShield`, a spell or a staff = `SpellSword`; plus sneaking.
  - **Per save** (amended after the in-game run of 2026-12-19): which preset auto-switches on which stance belongs to the save, like its slots. `AutoSwitchBinding {preset, enabled, stance}` (`include/Persistence/AutoSwitchBinding.h`), kept in `SaveSpells.json` as each save entry's `autoSwitch` array (`SaveSpellDB::SetAutoSwitch` / `TryGetAutoSwitch`, apart from the slots so a slot `Upsert` never drops them; `Erase` removes both). `plugin.cpp`: `kPostLoadGame` → `PresetDB::SetSaveAutoSwitch(the save's bindings)`, `kSaveGame` → `SetAutoSwitch(key, SaveAutoSwitch())`, `kNewGame` → none. The Presets tab's toggle and stance combo call `PresetDB::SetBinding` (memory; stored at the next save); deleting a preset drops its binding. The preset files are shared by every character.
  - **The index**: `PresetDB` keeps `stance → PresetData` of the loaded save's enabled bindings (each file read in `RebuildAutoSwitchIndex`, never on the frame path), rebuilt at `kDataLoaded`, at load, after every `Save` / `Delete` and binding change. Two presets on one stance: the first by name wins, always-on warning. `AutoSwitchFor(stance)` reads only the index.
  - **Ownership**: before queuing, `PlayerOwnsPreset` (`PresetController.cpp`) resolves every slot form of the preset and tests it with the spec 018 ownership test (`PlayerHasSpell` / `PlayerCanUseShout`); a form not found or not owned skips the switch (`[Preset] stance <S> -> auto-switch '<name>' skipped: <key> (<reason>) not owned`). A manual import is not checked.
  - **Sampling**: every 0.5 s, only while no menu is open (`HUD::g_softBlocked`), no session is active, no restore is pending and a save is loaded. A change to a stance with a preset queues a copy of it (`Gameplay`, no theme, no icons). The first sample after a load only records the stance; the same stance never re-applies. `Reset()` at `kPostLoadGame` and `kNewGame` drops the pending request and the last stance.
- **Logs** (`[Preset]`, debug): `apply requested '<name>' mode=<full|gameplay> manual=<0|1>`, `import waiting for restore (slot=<n>)`, `form skipped: '<key>' (not found|wrong kind)`, `no save loaded -> slots kept in memory only`, `applied '<name>' mode=<full|gameplay> skipped=<n>`, `stance <S> -> auto-switch '<name>'`, `stance <S> (no preset)`, `stance change ignored: session active (<A> -> <B>)`, `saved '<name>' ...`, `deleted '<name>'`, `auto-switch index: <n> stance(s), <m> unreadable file(s)`. Always on: `unreadable preset file`, `preset file from a newer version`, `stance <S>: '<a>' and '<b>' both auto-switch`, `cannot write`.

## Separate shout cooldowns (spec 013)

An opt-in patch (`separateShoutCooldownsPatch`, off by default): each player shout has its own cooldown, so using one shout does not block another, from slots and with the game's shout key alike. Powers are unchanged. See `specs/013-separate-shout-cooldowns/`.

- **The technique (the swap)**: the game has one voice recovery timer (`HighProcessData::voiceRecoveryTime`). The plugin keeps one running cooldown per shout (`ShoutCooldowns`, Domain, no game types) and writes into the game's timer the remaining time of the shout in the voice slot. The game then judges every shout by its own time, with its own refusal and meter. No hook, no address.
- **The effective flag**: `IPatchSettings::ShoutCooldownsActive()` = the flag and no conflicting mod. Every runtime path reads it; with it false nothing reads or writes the timer and every old path runs as before.
- **The frame** (`SpellSystemController`, sync state in a function-local `VoiceSync`):
  1. `UpdateShoutCooldowns(dt)`, right after `UpdateSpellCooldowns`: the on/off edges, the seed, the detection, the clock.
  2. `DispatchSlotEvents`: the gate reads the store; after `EquipShoutInVoice` and before `DispatchShout`, `WriteVoiceTimer(<form>)` writes the new shout's time at once. `ExecuteRestoreSnapshotPlan` does the same after the voice restore (`nullptr` = left empty).
  3. `WriteVoiceTimer(std::nullopt)` last in `OnFrame`, outside the `inputBlocked` block (it runs in menus).
- **Detection** (R2): the game's timer above the last written value + 0.05 s is a use. The shout is `high->currentShout` (its variation gives the words), else the voice slot's shout; the length is the game's own value (words × Shout Recovery). A power in the voice slot is never a shout: `SlotCooldownTracker::NoteVoiceRise` gets it (power branch only).
- **What is written** (R4): for a shout, its store entry's remaining time, or 0; for a power or nothing, the "game-equivalent" time (the last rise, counted down), which is what the single timer would hold. A write never hides a rise not yet detected.
- **The clock** (R3): the input frame delta, only while `!UI::GameIsPaused()`.
- **The gate** (`OnSlotPressed`, shout branch): after the "active slot pressed again" block, a slot whose `SlotShoutCooldown` is on cooldown ignores the press in every mode. The old Hold/Automatic early exit on `GetVoiceRecoveryTime() > 0` runs only while the patch is not effective.
- **The tracker bypass** (R6): `SlotCooldownTracker::Update(dt, trackVoiceTimer)` with `trackVoiceTimer = !ShoutCooldownsActive()`: no start from the timer's rise, shout slots reset; power slots tick and finish as before.
- **The look**: `HudController` fills shout slots from `SlotShoutCooldown`, with its own `ClearCount` pulse guard, and sets `SlotView::onShoutCooldown`; the popup shows a slot's cooldown when the spell cooldown patch is on or `onShoutCooldown` is set, so power slots look as before.
- **Edges** (R7): load (`kPostLoadGame`, `NotifyLoadGame`) and new game call `ClearShoutCooldowns(ShoutSyncReason::Load|NewGame)`; the store is not saved. The next unpaused frame seeds: a game timer above 0 goes to `CurrentShout` (the shout that started it). The on edge seeds the same way. The off edge writes the game-equivalent time back (only if the plugin had taken the timer over) and clears.
- **Conflicts** (R8): at `kDataLoaded`, `plugin.cpp` looks for `kShoutCooldownModDlls` with `GetModuleHandleW`; a hit sets `MagicConfigAdapter::SetShoutCooldownConflict(<dll>)`, logs an always-on warning, and the Patches tab greys the toggle with a warning line.
- **Logs** (`[Cooldown]`, debug): `shout start`, `shout rise ignored`, `shout end`, `shout slot=<s> press REFUSED`, `voice timer: voice=<id> -> <s>s (<shout|game-equivalent>)` (on a target change), `voice timer: plugin equip voice=<id> -> <s>s`, `shout seeded (<reason>)` / `shout seed: nothing`, `shout cooldowns cleared (<reason>)`, `patch off -> voice timer=<s>s (game-equivalent)`. Always on: `[Cooldown] separate shout cooldowns disabled: <dll> detected`.

---

## Input system

`include/Input/` — all stateless-ish stores, no singletons.

**`KeyStateStore`** — atomic `bool[kMaxCode]` tracking which keys are currently down. Updated by `PollInputDevicesHook` each frame.
- **Mouse codes**: stored as `kMouseButtonBase + id` (256 + `RE::BSWin32MouseDevice::Keys`).
- **The wheel (ids 8 and 9) is never recorded.** The game sends a press with no release, and the wheel is not a hotkey input. `ProcessButtonEvents` skips it before hotkey capture and before any write, and `FilterEvents` always passes it to the game. See `specs/003-fix-mouse-wheel-hotkeys/`.
- **`mouseNoVkLastPressedMs`**: the last pressed (down or held) event for mouse ids 5–7, which have no Windows key state. Main thread only.

**Stuck-key recovery** — `ReconcilePhysicalKeyState` runs every 200 ms while no slot session and no exclusive press is pending. It clears inputs that are recorded as held but are no longer held:
- keyboard and mouse ids 0–4: Windows key state (`GetAsyncKeyState`),
- mouse ids 5–7: a 500 ms heartbeat (`kMouseHeartbeatTimeoutMs`),
- gamepad: XInput.

`ClearLikelyStuckKeysAfterMenuClose` also clears non-combo keys when a menu that blocks input closes.

**`HotkeyCacheStore`** — cached hotkey combos loaded from config: each slot's **effective** combo per device (`Combo`, `kComboCapacity = 3 + kMaxModifiers = 7`, -1 padded) and its freeze lists (`frozenByKb` / `frozenByGp`, `ModifierCodes`).

**`HotkeyMatcher`** — tests `AreAllKeysInComboDown(slot)` against `KeyStateStore`.

**Modifier keys** (spec 022, slice S2; `specs/022-merge-fork-features/contracts/input-gating.md`). Up to 4 modifiers per device (`Config::ModifierBinding {code, rangeStart, rangeEnd}`, `kMaxModifiers`), each over a slot range or the whole HUD (`rangeStart = -1`). Ranges may overlap.
- **Effective combos** (`LoadHotkeyCache_FromConfig`): own(s) = the slot's bound keys minus every modifier code of the device; gating(s) = the codes of the modifiers whose range contains s (`InRange`, a range past the slot count is clamped); effective = own ∪ gating; frozenBy(s) = the other modifier codes. A slot whose own keys are empty has no combo on that device (a slot cannot be the modifier alone). The multi-key flags come from the effective combo. Log (debug): `[Input] LoadHotkeyCache: slot=<s> kb=[..] gp=[..] effKb=[..] effGp=[..] frozenKb=[..] frozenGp=[..] isMultiKey=..`.
- **The gate** (`SlotComboDownGated`): the effective combo fully held and no `frozenBy` code held. It is used at exactly three activation points: `SlotComboDown`, `RecomputeSlotEdges` pass 1 (`ExclusiveTracker.cpp`) and the quick bind (`QuickBindResolver.cpp`). Log (debug, once per press): `[Input] Gating: slot=<s> frozen by <label>`.
- **The HUD**: `InputController::IsModifierHeld()` (any modifier of either device, the widget), `IsSlotModifierDown(slot)` (the slot's gating modifiers all held, none of its freezing ones) → `SlotView::modifierDown` → `SlotAnimator::Update(..., modifierMask, ...)` (one bit per slot).
- **Controls tab** (`src/UI/MENU.cpp`): "M" on a slot row marks the row's key as a modifier with range start = end = that slot and opens the range picker (`DrawModifierRangePicker`) for the end or "Whole HUD"; when the key is bound as a normal key in other slots it asks first and unbinds it there. Overwriting or clearing ("D") a modifier key asks first (`PendingConfirm`, `DrawConfirmPopup`); binding a key that is a modifier elsewhere is refused (`Conflict_ModifierKey`), and a fifth modifier shows `Conflict_ModifierSlotsFull`. The "Modifiers" list entry (`DrawModifierDetailPanel`) lists, re-ranges and clears every modifier; clearing also clears the key from every slot (`ClearBindings`), since an edited range may no longer start at the slot it was set on. A fifth modifier is refused before anything changes (`CheckFreeModifierEntry`). Every slot a modifier gates (its range, or every slot for the whole HUD) is gold in the list (`SlotHasModifier`). A slot inside a range set on another slot shows that modifier in an empty row, gold and read-only, with "Cap" but no "M" or "D" (`InheritedModifierRows`: the row it sits in on the slot it was set on, if empty here, else the first empty one); nothing is stored in that slot's bindings.

**`SlotEdgeStore`** — detects rising/falling edges per slot (press vs. hold).

**`ExclusiveStore`** — tracks per-slot timing windows used by two optional patches (`MagicConfig`):

- `requireExclusiveHotkeyPatch` — a slot only activates if *exactly* the keys in its combo are pressed and no others. Example: combo R1+L1 will not fire if R1+L1+R2 are all held simultaneously. Only W/A/S/D are allowed extras (keyboard). On gamepad no extra button is allowed; the sticks are not buttons, so they never count. A refusal is logged once per press with the culprit, `[Input] ComputeAcceptedExclusive: slot=<n> <kb|gp> REFUSED (not exclusive) extra=<kb:0x..|mouse:<id>|gp:<n>>` (`FindExtraHeldCode` in `HotkeyMatcher.h`). A cancelled pending press logs `pending CANCELLED ... extra=<label>`.
- `pressBothAtSamePatch` — all keys in the combo must be pressed within a short time window of each other. Holding R1 for a long time and then pressing L1 will not activate the slot even though both are held. Key fields: `pendingSrc`, `pendingTimer`, `simWindowActive`, `simWindowRemaining`, `filterWindowActive`, `filterWindowTimer`, `deactivatedThisPress`, `fullComboSeen`.
- `deactivatedThisPress` — set when a press turns its slot off (`SlotPressResult::Deactivated`). While the combo stays held, the slot gets no new pending; it clears once the combo is no longer held, read from the key state (`ComputeAcceptedExclusive`, `ComputeSlotAcceptance`). Never rely on the release event alone: a tap accepted at its release had that event filtered before the flag was set, and the stale flag cut every later hold of the slot after one frame (equip, restore, equip... loop). Log: `[Input] ComputeAcceptedExclusive: slot=<n> deactivating press released -> flag cleared`.

**`ReplaySystem`** (`ReplayArr`, `DeferredVec`, `RetainedArr`) — defers input events that arrive while a slot's timing window is active and replays them once the window closes, so a held key that spans the window is not lost.

**Shared buttons and held-back presses** (`ShouldFilterAndSave` in `InputFilter.cpp`, `ExclusiveTracker.cpp`; see `specs/004-fix-gamepad-slot-priority/`). On the default gamepad layout every slot shares `RT` (the modifier).
- **Candidates**: every slot whose combo contains the button. The slot number never decides.
- **Fresh press**:
  - if any candidate is down, or has its combo fully held, it is filtered and **consumed**;
  - otherwise it is **held back** under one owner (most of its combo held, then the longest combo, then the lowest slot), and a filter window of `kComboToleranceSec` (50 ms) opens.
- **Fate of a held-back press**:
  - **consumed** when any slot whose combo contains it activates (`ConsumeHeldBackForCombo`);
  - kept while a slot containing it is **pending** (`kMaxContestedHoldSec` = 0.5 s);
  - kept while 2 or more of a combo's buttons are held (`kMaxChordHoldSec` = 100 ms, two tolerance gaps): a **chord in progress**, or a combo completed this frame whose slot goes pending later in the frame (`complete`). The cap counts the frame that crosses it;
  - otherwise **handed to the game** (replayed).
- **Combo tolerance** (`kComboToleranceSec` = 50 ms, combos of 2+ buttons): the second button within 50 ms of the first, and a 3-button combo within 100 ms. A multi-button slot activates 50 ms after its full combo is held, so a longer combo completed within that time still wins. Single-key slots with Require exclusive hotkey keep a 40 ms wait (`kSingleKeyAcceptDelaySec`).
- **Press fate** (`ExclusiveStore::kbFate` / `gpFate`, `PressFate`): a button's held repeats and release follow its own press, consumed or passed. An active session does **not** block new presses, so `RT` still casts manually during a Press session. `slotWasAccepted` is no longer used to filter events; it only keeps its edge role in `RecomputeSlotEdges`.

**Overlapping combos** (`RecomputeSlotEdges` pass 2, `ResolveOverlaps`):
- Among slots completing at the same moment (rising together, or the longer one still pending), the **longest** combo wins.
- For identical combos, the lower slot wins.
- The loser is `suppressedUntilRelease` until its combo is released.
- `LoadHotkeyCache_FromConfig` warns about identical combos: `HotkeyCache: slots <a> and <b> have the same <kb|gp> combo`.

**Logs**:
- `HoldBack: <label> held for slot=… / consumed by slot=… / handed to game (slot=…)`
- `HoldBack: slot=… window extended (slot=… pending|chord|complete)`
- `RecomputeSlotEdges: slot=… SUPPRESSED by slot=…`

**Hand-button gate** (`include/Input/HandButtonStore.h`, `GateHandEvent` in `src/Input/InputFilter.cpp`; see `specs/005-fix-left-hand-block/`). The plugin casts a hand with the same game action the player's button sends (`"Left Attack/Block"` = right mouse button / `LT`, `"Right Attack/Block"` = left mouse button / `RT`), so the two must not mix.
- **Where it runs**: on events of those user events that would reach the game: in `FilterEvents` **after** the combo rules (so combo presses such as the `RT` modifier are never gated), and on replays before `InputController` injects them.
- **Flags**: `InputController` builds `HandGateFlags` from `MagicState::IsHandPluginCast(hand)` each frame. A hand is plugin-cast when its session is active and it is `!finished && (autoActive || (holdActive && wantAutoAttack))`. `mayCancel` is "a hand plugin-cast && `!IsPressMode()`", the same rule as `blockStart`.
- **Rules** (`DecideHandEvent`):
  - a fresh press of a **plugin-cast hand** is kept from the game; it cancels in Hold/Automatic and is ignored in Press;
  - a fresh press of the **other hand** (for example a shield) reaches the game and cancels in Hold/Automatic;
  - a kept press stays kept until its release, even after the session;
  - a fresh press always starts a new fate.
- **Takeover** (`SpellSystemController::DispatchAttackPress`, every synthetic press): for each hand whose action the game sees held by the player (`HandButtonState::gameHeld`), a release is dispatched first and that press is kept until released. This is what lowers a shield held up before a slot.
- **Cancel**: the gate sets `HandButtonStore::cancelRequested`. `SpellSystemController::OnFrame` → `ConsumeInputExitRequests` runs `ForceExit` (unless `IsPressMode()`) before `DispatchSlotEvents`. The same function consumes the transform-shout `ConsumeForceExit()`, which had no caller before spec 005.
- **Resets**: `ResetInputState` (game load) clears the store. Menu close clears both hands and the pending cancel.
- **Require exclusive hotkey** is unchanged: a held block button still counts as an extra key.
- **Logs**: `HandGate: <hand> press during plugin cast -> cancel session | ignored (Press mode)`, `other-hand press -> passes, cancel session`, `button taken at cast start -> released in game`, `button released -> gate cleared`, `[SpellSystem] HandGate cancel -> ForceExit`.

**Magic Menu hold** (`include/Input/MagicMenuHold.h`, `src/Input/MagicMenuHold.cpp`; see `specs/008-fix-magic-menu-hotkey-leak/`). Quick bind (hover + slot hotkey) and the wheel hotkey work in the Magic Menu, but the menu must not run its own functions for those keys.
- **Why a separate path**: the Magic Menu is in `IsInputBlockedByMenus`, which skips `FilterEvents` entirely. So `InputController::ProcessAndFilter` runs this hold while `IsMagicMenuOpen()` and no capture is pending, after `FilterMouseForPopup`. Slots still never activate in menus.
- **Hold codes**: keys, mouse buttons and gamepad buttons in any active slot combo or in the wheel combo (`cache.hud`). Everything else, plus mouse movement, thumbsticks and the mouse wheel, passes untouched.
- **Rules** (`FilterMagicMenuEvents`, then `TickMagicMenuHold` every frame):
  - a fresh press is **consumed** if a combo containing it is fully held, otherwise **held** in a FIFO queue;
  - each frame, every fully held slot or wheel combo consumes its codes' queued and outbox events, and their held repeats and releases are dropped;
  - a queued press is handed over when `kMagicMenuHoldSec` (0.3 s, Magic Menu only) passes or its key is released. A queued release goes right after its press;
  - handed events go to an outbox that sends **one event per frame** through `EnqueueRetainedEvent`, with no hand-button gate.
- **Fates** (`MenuFate`, per code): `Held`, `Handing`, `Passed`, `Consumed`. A repeat or release follows its press and never arrives before it.
- **Clears** (`ClearMagicMenuHold`): Magic Menu close, game load (`ResetInputState`), hotkey reload or config change, and a pending capture in the Magic Menu. Queued events are dropped, not sent.
- **Logs**: `[Input] MenuHold: <label> held (queue=<n>)`, `consumed by slot=<n>|wheel`, `release consumed`, `handed to menu after <s>s (window|released)`, `<n> queued event(s) dropped (<reason>)`.
- The old `ShouldFilterHudToggle` was removed: it lived in `FilterEvents`, which never runs in the Magic Menu.
- **Which slot a quick bind assigns** (`include/Input/QuickBindResolver.h`, `ResolveQuickBind`, via `InputController::ResolveQuickBindSlots` from `HudController::OnFrame`):
  - among hotkeys completed together, the **longest** wins, and the lower slot wins between identical ones (the spec 004 rule);
  - a hotkey contained in a longer one waits up to `kMagicMenuHoldSec`, or its release, and is suppressed if the longer one completes meanwhile;
  - hotkeys contained in no other one are assigned at once.
  - **State**: `QuickBindState` (`wasDown`, `pending`, `pendingSecs`), reset on game load, hotkey reload and config change.
  - **Logs**: `[Input] QuickBind: slot=<s> waiting for a longer combo (slot=<t>)`, `SUPPRESSED by slot=<t> (longer combo|identical combo)`, `assigned after <x>s (released|window)`.

**Weapon-drawn gate** (spec 022, slice S3; `InputController::ProcessAndFilter`, `ComputeWeaponDrawnGate`). With `requireWeaponDrawnPatch` on and no slot session running, slots are gated while the player's weapon state is not `kDrawn`, `kWantToDraw` or `kDrawing`:
- `UpdateSlotsIfAllowed` runs as if blocked (no slot edge, the masks drained) and `FilterEvents` is skipped, so every key reaches the game;
- key state (`ProcessButtonEvents`), the wheel toggle and the Magic Menu branch (hold, quick bind) are unchanged;
- on the frame the gate turns on, every slot's exclusive pending is discarded (`DiscardExclusivePending`), as when a menu blocks input;
- a running session is never gated, so its release and exits are unchanged. The weapon state is read in `Application`; nothing enters `src/Input`.
- Log (debug, on change): `[Input] WeaponDrawnGate: <on|off> (weaponState=<n>)`.

**`CaptureState`** — captures the next keypress for hotkey rebinding. Activated via `InputController::RequestHotkeyCapture()`, polled via `PollCapturedHotkey()`.

---

## Outbound adapters

**`MagicAction`** (`include/Adapters/Outbound/MagicEquip.h`) — namespace with functions to equip spells/shouts and manage animation variables:
- `EquipSpellInHand(player, spell, hand, skipAnim)`
- `EquipShoutInVoice(player, form)`
- `ClearHandSpell(player, hand)` / `ClearVoiceShout(player)`
- `SetSkipEquipVars(player, on)` / `ResetSkipEquipToken()` / `ApplySkipEquipAnimReturn(...)`
- `DrawWeaponMagicHands(bool)`
- `ForceChargeComplete(player, hand)` — Skip Channeling: zeroes the hand caster's `castingTimer` so the charge completes now (no magicka write)
- `DrainMagicka(player, amount)` — Skip Channeling: after the spell fired, drains the charge cost the skipped charge left unpaid. Clamped so magicka never goes below 0

**`VoiceTimer`** (`include/Adapters/Outbound/VoiceTimer.h`, spec 013) — the player's voice recovery timer: `Read`, `Write` (only `SpellSystemController` calls it), `CurrentShout` (`high->currentShout`, else the voice slot's shout), `VoiceForm`, `InferWords`, `InferTotal`.

**`Outbound::RestoreOneHand` / `ReequipPrevExtraEquipped`** (`include/Adapters/Outbound/RestoreEquip.h`) — restores items from `RestoreContext::snapshot`. Handles per-hand objects, spells, shout, and extra worn items.

**`AttackDelivery`** (`include/Adapters/Outbound/AttackDelivery.h`, spec 020) — the one path of the plugin's attack presses, held repeats and releases into `PlayerControls::attackBlockHandler->ProcessButton` (contract G1):
- **Commands**: `AttackCommand` (id, hand, phase `Press|Hold|Release`, origin `Start|Retry|Hold|Restart|Stop|Exit|Takeover`), built by `MakeCommand`.
- **Checks first** (G2): handler missing, handler disabled, fighting controls disabled, menu, pause, `CanProcess`. A failed check is `NotDelivered(<reason>)` and the handler is not called.
- **One scope per delivery** (G3): `DeliveryScope` with the command id, so the observers link the action the game runs to the command (in the delivery, or late from the player's update, `OnObservations`).
- **Reusable events**: one `ButtonEvent` per hand, never freed per call.
- **Owed releases** (G8): a release not delivered is owed and goes first in the next `BeginDelivery` whose checks pass, even after a load. While one is owed, the hand's other commands are not delivered.
- **Outcomes**: `Outcomes()` / `ClearOutcomes()`, read by `SpellSystemController::OnDeliveryOutcomes` → `MagicState::OnAttackOutcomes`.

**`SyntheticInput` / `detail::DispatchAttack` / `detail::DispatchShout`** (`include/Adapters/Outbound/SyntheticInput.h`) — one ordered queue of plugin inputs, walked by `FlushSyntheticInput` in the poll thunk: attack commands go to `AttackDelivery::Deliver`, shout inputs keep their own path (one reusable event). The retained-event stream (`EnqueueRetainedEvent`) carries only the player's own events replayed by the input layer, never a plugin command.

---

## Config & persistence

**`include/Config/Config.h`** — main config struct: per-slot hotkeys, spell assignments, activation modes, HUD style settings, patch flags, and the mod's language (`language`, `[General] Language`, spec 023; `SaveLanguage()` writes only that key).

**`include/Config/Ports/PatchSettings.h`** — patch flags:
- `skipEquipAnimationPatch` — injects skip-equip-animation variables when equipping spells
- `skipEquipAnimationOnReturnPatch` — same, applied when restoring equipment
- `requireExclusiveHotkeyPatch` — exclusive hotkey detection (see Input system)
- `pressBothAtSamePatch` — simultaneous key window detection (see Input system)
- `spellCooldownsPatch` — spell cooldowns (spec 012): a spell released from a slot is blocked from slots for its cooldown (see [Spell cooldowns](#spell-cooldowns-spec-012))
- `separateShoutCooldownsPatch` (`[Patches] SeparateShoutCooldownsPatch`) — separate shout cooldowns (spec 013): each shout has its own cooldown. The port also exposes `ShoutCooldownsActive()` (flag && no conflicting mod, what every runtime path reads) and `ShoutCooldownConflict()` (see [Separate shout cooldowns](#separate-shout-cooldowns-spec-013))
- `requireWeaponDrawnPatch` (`[Patches] RequireWeaponDrawnPatch`, off by default, spec 022) — slot hotkeys activate only while the weapons are drawn or being drawn (see the weapon-drawn gate in Input system)
- `skipChannelingPatch` — instantly completes the charge of `Cast` / `Bound` spells cast automatically (Automatic, or Press with auto-attack) via `MagicAction::ForceChargeComplete`; the part of the cost the skipped charge did not drain is charged after the spell fires (`MagicAction::DrainMagicka`), so the total equals the vanilla cost

**`include/Config/Ports/`** — sub-configs: `InputBindings`, `SlotAssignments`, `SpellSettings`, `HudSettings`, `PatchSettings`.

**Modifier keys** (spec 022, `specs/022-merge-fork-features/contracts/config-files.md` §1): `MagicConfig::modifierKeyboard` / `modifierGamepad` (`std::array<ModifierBinding, 4>`, read through `IInputBindings::ModifierKb()` / `ModifierGp()`), `IntegratedMagic.ini` `[Modifier]` keys `KeyboardModifierN`, `KeyboardModifierNStart`, `KeyboardModifierNEnd` and the `Gamepad…` ones (N = 1..4, 0-based slots, -1 = unused / whole HUD).
- **Validation on load**: a keyboard code outside `0..399` or a gamepad code outside `0..15` → unused; `Start < 0` → whole HUD; `Start > End` or `Start ≥ 64` → whole HUD with the always-on warning `[Input] Modifier <kb|gp><N>: invalid range <s>-<e> -> whole HUD`.
- **One-time migration**: with none of the new keys and the old `KeyboardPosition` / `GamepadPosition` at 1–3, modifier 1 becomes slot 1's key at that position, whole HUD (always on: `[Input] Modifier migrated: <kb|gp> position=<p> -> code=<c> whole HUD`). Save writes the new keys and deletes the old ones. The old "propagate the modifier key into every slot" step is gone.

**`include/Persistence/SaveSpellDB.h`** — per-save slot assignments (`SaveSpells.json`), keyed by save filename (lowercased, without `.ess`). The current slots live in memory (`MagicConfigAdapter::m_currentSlots`); `src/plugin.cpp` moves them:
- `kPreLoadGame` records the save's key; `kPostLoadGame` applies that save's entry, or clears the slots when it has none.
- `kSaveGame` stores the current slots under the new save's key; `kDeleteGame` erases the entry.
- `kNewGame` clears the slots (`ClearSlots`) and the current key, so a new character never inherits the slots of the save played before. Log: `[SaveLoad] kNewGame: slots cleared, save key reset`.

**`include/Persistence/SpellSettingsDB.h`** — global activation mode settings per spell `FormID`. Persists across saves.
- **Format version 4** (spec 022, `specs/022-merge-fork-features/contracts/config-files.md` §4): each entry adds `icon` (`""` automatic, `type:<stem>`, `atlas:<csvStem>/<iconName>`; the fork's `school:` is read as `type:`, `NormalizeIconKey`). Version 3 files load with every icon empty; a newer version logs `[Icons] spell settings version <v> is newer than 4; unknown fields ignored` (always on).
- **The icon has its own setter**: `SetIcon(form, key)` changes only the icon, bumps `IconVersion()` and saves the file at once (no "Apply changes"). `Set` keeps the entry's icon, so a mode edit never clears it. The Icons tab calls `GetOrCreateSpellSettings` first, so a new entry gets the type's default mode.
- **Presets**: `GetAllEntries()`, `SetByStableKey(key, settings, keepIcon = true)`. `CollectIconChoices()` resolves the entries with an icon to runtime FormIDs (plugin name in any case).

**Presets** (spec 022): `SKSE/Plugins/IntegratedMagics/Presets/<name>.json`, one file per preset, read and written only by `PresetDB` on menu clicks and at `kDataLoaded` (see [Presets](#presets-spec-022)).

**`include/Persistence/Slots.h`** — API to read/write slot assignments (used by both config and persistence layers).

**Spell cooldown values** (spec 012):
- **The table**: `MagicConfig::spellCooldownSecs[3][5]` (Concentration, Cast, Bound × Novice … Master), `IntegratedMagic.ini` `[SpellCooldowns]`, keys `<Type>_<Level>` (`Cast_Adept`), 0–600 s rounded to 0.5 on load and edit (`NormalizeSpellCooldownSecs`). Read through `ICooldownSettings` (`include/Config/Ports/CooldownSettings.h`). Edited in the Patches tab.
- **The file**: `SKSE/Plugins/IntegratedMagics/SpellCooldowns.txt` (`include/Persistence/SpellCooldownFile.h`), read once at `kDataLoaded`, never written. Lines `<plugin>|<local form ID> = <seconds>` (`__` also accepted, split at the last separator), resolved with `TESDataHandler::LookupForm`. Only `SpellCooldowns.example.txt` ships. Format: `specs/012-spell-cooldowns/contracts/cooldown-file.md`.

Max slots: `IntegratedMagic::Config::kMaxSlots = 64` (`include/Config/Limits.h`).

---

## HUD / UI

`include/UI/` — all rendered via ImGui on the DXGI Present hook.

**`HudManager`** — coordinator. Reads `MagicState` + slot config, builds `HudView`, delegates to drawers. The Magic Menu always shows the small HUD (unless the assignment popup is open), whatever the HUD visibility flags, so a quick bind is seen at once.

**`HudView`** — view model: array of `SlotView` (64 slots), each with `rightSpell`, `leftSpell`, `shoutFormID`, `cooldownProgress`, `kbCodes[3]`, `gpCodes[3]`, `canCast`, `owned` (spec 018), `onCooldown`, and since spec 022 `gatingKbCodes` / `gatingGpCodes` (the gating modifiers drawn in gold before the slot's own keys) and `modifierDown`. `HudView::modifierKbCode` / `modifierGpCode` is the widget's modifier (the first whole-HUD one), `modifierKbCodes` / `modifierGpCodes` every modifier code.

**`SlotDrawer`** — renders slot circles, spell icons (from `TextureManager`), glow on active slot, cooldown arc, hotkey label.

**HUD layout extras** (spec 022, slice S4). Every option at its default draws the 1.7.2 HUD.
- **Extra spacing**: `StyleConfig::slotSpacingX` / `slotSpacingY` (`styles.ini` `[HUD]` `SlotSpacingX` / `SlotSpacingY`, 0–200, `NormalizeSlotSpacingExtra` on load and edit). `SlotLayout::Compute` / `BoundingHalf` take them after `spacing`: horizontal adds X, vertical Y, grid both, circular neither. The popup passes 0, 0.
- **Popup "Follow"**: `HudLayoutType::Follow = 4`, valid for `[Popup] Layout` only; `Popupdrawer` resolves it to `hudLayout` before the layout. A `[HUD] Layout = Follow` loads as `Circular`, and the HUD combo does not offer it.
- **Two-spell grid**: `StyleConfig::twoSpellGrid` (`[HUD] TwoSpellGrid`, off). A slot with two different spells draws the left and right spell icons on the top row and their type icons (`TextureManager::GetTypeIcon`) below, each in a quarter of the slot, in the HUD and the popup (`SlotIconCells` in `Slotdrawer.cpp`).
- **Lock mark**: `SlotView::leftOwned` / `rightOwned` / `shoutOwned` (filled by `FillHudViewFromConfig` with `PlayerHasSpell` / `PlayerCanUseShout`, the spec 018 test). `DrawSlotVisual` takes `SlotLocks` (`LocksFor(slotView)`; a two-handed spell uses `leftOwned` for the full-slot icon) and draws `DrawLockedOverlay` (a vector glyph, no asset) over each icon the character does not have, on top of the spec 018 unavailable look.
- **The style file**: `StyleConfig::IniPath()` is the one path of `styles.ini`; `ApplyIniText(text)` applies an ini text from memory (a preset's theme), and `Load` reads the file and applies it the same way (`ApplyIni`). Keys missing from the text keep their values.

**`PopupDrawer`** — renders the assignment popup when HUD toggle is pressed while Magic Menu is open. Clicking a slot circle calls `MagicAssign::ComputeSpellAssignment(slot, hand, existingLeftID)`.

**`SlotCooldownTracker`** (`include/Domain/SlotCooldownTracker.h`) — tracks per-slot cooldown progress for the HUD ring display. Shout slots all follow the game's single voice timer (it blocks every shout), with the length of the shout that set it (`VoiceCooldown`); power slots keep their own. While separate shout cooldowns are effective it does not track shout slots (spec 013); `SlotView::onShoutCooldown` then marks a shout slot whose shout is on cooldown, which the popup shows.

**Icon sources** (`src/UI/TextureManager.cpp`; see `specs/016-wheeler-icon-compat/` and `specs/021-wheeler-resource-icons/`). The plugin ships no type or button icons (spec 021): they come from Wheeler's `resources/` folder. A slot's spell, shout or power icon comes from the first of these sources:

0. The icon the player chose in the Icons tab (spec 022): `icon_choices_` (`FormID → key`, rebuilt when `SpellSettingsDB::IconVersion()` changes and after `kPostLoadGame`, `InvalidateIconChoices`) → `GetChosenIcon(key)`. A choice that does not resolve, or whose atlas is not loaded yet, falls through and is kept. Log source: `choice`.
1. `IntegratedMagics/resources/icons/unique/`: stable names (`<plugin>/<8-hex local ID>.svg`, `<plugin>__<8-hex>.svg`) or the legacy runtime ID.
2. Wheeler's custom icons, `SKSE/Plugins/wheeler/resources/icons_custom/FID_<plugin>_0X<local ID>.svg`. `FID_`, `_0x` and `.svg` match in any case, and the name splits at the last `_0x` (`ParseWheelerIconName`, `include/UI/WheelerIconName.h`, no game types). Wheeler need not be installed.
3. The type icon (`ClassifySpell` → `GetIcon`), from Wheeler's `SKSE/Plugins/wheeler/resources/icons/` (`icon_dir_`), so a Wheeler icon overhaul (WIO) restyles it. `Init()` lists the folder once; names match in any case (`filename_map_` keys are lower-case) and every file is rasterized at `kTypeIconPx` (256), whatever its canvas. `GetIcon` falls back to `spell_default.svg`, then to `icon_default.svg` (`fallback_icon_`, graded like the others), then to nothing (the drawers skip an invalid image).

The order is in one place, `FindFormIcon`, which `GetSpellIcon` and `GetIconForForm` call, so the HUD and the popup, hand and voice slots, all follow it.

- **Icon atlases** (spec 022, slice S5): `IndexAtlases`, from `plugin.cpp` at `kDataLoaded`, lists `IntegratedMagics/resources/icons/atlas/` once: each `<stem>.dds` with its `<stem>.csv` (layouts `IconName u0 v0 u1 v1` and `FormID Plugin u0 v0 u1 v1 Name`), text only. `icons_cooldown` and `icons_spellproc_overlay` are skipped, duplicate UV rectangles keep the first name, a DDS without CSV warns (always on). A group's DDS is read on first use (`RequestAtlasGroup`, from `GetChosenIcon` or an opened picker section) by `IconDecodeWorker` (`RequestKind::RawFile`), and `PumpIconUploads` creates the texture (`CreateTextureFromDds`: DXT1-5, ATI1/ATI2, DX10 BC1-BC7, 32-bit). A failed group is never retried in the session (`[Icons] atlas group failed: <path> (<reason>)`, always on). Each atlas icon's `Image` shares the group's texture with its own `u0`/`v0`/`u1`/`v1`; every icon draw passes the image's UVs. Atlas icons are not color-graded (the textures stay compressed).
- **The Icons tab** (`src/UI/MENU.cpp`, `DrawIconsTab`): the character's spells, powers and shouts (race and base lists, added spells; passive and hidden spells skipped), grouped by type, with their current icon (`GetFormIcon`); the picker shows the type icons, then one collapsible section per atlas group (`Atlas_<stem>`, tooltips `AtlasIcon_<name>`). A click binds after the double-click time; a double-click opens the magnifier instead. A click counts only inside the picker child's visible range (`g_pickerTopY` / `g_pickerBottomY`) and on a visible item, so a scrolled-out icon never takes it.
- **Logs** (`[Icons]`, debug): `atlases indexed: <g> group(s), <n> icon(s) in <ms> ms`, `atlas group queued|ready`, `icon choices rebuilt`, `icon of <key> -> '<icon>'`; `[HUD] frame time avg=<ms> max=<ms> over 600 frames` (`HudManager::DrawHudFrame`, for SC-007).

- **The index**: `IndexWheelerIcons`, from `plugin.cpp` at `kDataLoaded`, lists the folder once (not recursive), sorted by lower-cased name. It resolves each file through the loaded plugins (name in any case) and `TESDataHandler::LookupForm`, Wheeler's own semantics, so ESL works. It keeps spells and shouts only, first file per form, as `FormID → path` (`wheeler_index_`). No image is read there.
- **The decode**: the first `FindFormIcon` of an indexed form queues it (`wheeler_icons_`, `Queued → Ready | Failed`). The `IconDecodeWorker` thread (detached, its state in a never-freed heap object) reads the file and rasterizes it at 256 px (`DecodeSvgFile`, `include/UI/SvgDecode.h`, the CPU half of `LoadSVG`). It touches no `RE::`, D3D or `MagicState`.
- **The upload**: `PumpIconUploads`, from `HudController::RenderFrame` before `ImGui::NewFrame`, creates at most 4 textures per frame and grades them with the current icon colors. `UpdateIconColorGrading` re-grades the ready ones. Until then, and after a failure (never retried), the slot shows its built-in icon.
- **Prefetch**: `RequestFormIcons(slot IDs)` at `kPostLoadGame`, after `ApplySlotsToConfig`.
- **Hint icons** (spec 021): keyboard, mouse and gamepad hints load lazily from Wheeler's flat `resources/key/` folder (`key_icon_dir_`), at `modifierWidgetRadius × 4` px. Gamepad buttons have a list of candidate names per index (`xbox_filename_map_`, `ps_filename_map_`, `HintCandidates`): the Xbox `RT` tries `XboxSeriesX_RT.svg`, then `XboxSeriesX_RTsvg.svg` (the name Wheeler ships). A hint with no loadable file caches an empty sentinel for that size.
- **Mouse side buttons and the text keycap** (spec 022, slice S1): M4/M5 (codes 259/260, `KeyBadge::kSide1/kSide2`) load `M4_Key_Dark.svg` / `M5_Key_Dark.svg` from Wheeler's `key/` like every other hint; Wheeler has none, so the mod's package ships the two (`SKSE/Plugins/wheeler/resources/key/`, regenerated by `tools/gen_sidekey_svg.py`), and the plugin never reads its own folder for them. The blank keycap index is 300 (`kBlankKeyIndex`, with a `static_assert` that it is no real key or mouse code; it was 259 = M4, which made a bound M4 look blank). Any keyboard/mouse key without an image is drawn as its name (`KeyBadge::CompactName`, else `KeyBadge::KeyName`) with `KeyBadge::DrawKeyText`, in the keycap's box with the keycap's tint, and the row keeps its width, in the HUD (`DrawSlotButtonLabel`) and the popup (`DrawSlotHotkeyIcons`). `KeyBadge` (`include/UI/KeyBadge.h`, no game types) is the one place that names keys: the Controls tab shows `KeyName` next to each code.
- **Wheeler missing** (spec 021): `Init()` warns once per missing folder, always on: `[TextureManager] Wheeler icons folder not found: <path> (...)` and `Wheeler key icons folder not found: <path> (...)`. The plugin keeps working with no type icons or hints. An SVG that exists and cannot be decoded logs `Failed to load: <path>` (always on).
- **Logs** (`[TextureManager]`, debug): `type icons: <n>/12 loaded from <path>`, `type icon missing: <file>`, `hint icon missing: <kb|xbox|ps> index=<n> tried=<file>[,<file>]` (spec 021); `Wheeler icons: folder not found` / `<n> indexed, <m> ignored in <ms> ms`, `Wheeler icon ignored: <file> (not svg|bad name|plugin not loaded: <p>|form not found|not a spell, shout or power|duplicate of <file>)`, `Wheeler icon queued`, `Wheeler icon ready: frame=<n> ...`, `icon source: form=<id> -> unique|unique (legacy)|wheeler|built-in` (on change only; `built-in` = the type icon from Wheeler's `icons/`). Always on: `Wheeler icon failed to load: <path>`.

**Spell name size** (`src/UI/FontLoader.cpp`, `include/UI/HudTextUtil.h`; see `specs/011-spell-name-font-size/`).
- **The setting**: `StyleConfig::spellNameScale`, `styles.ini` `[HUD]` `SpellNameScale`, 0.5–2.0 in steps of 0.05. Load and the menu ("Size (%)" under "Padding") both go through `NormalizeSpellNameScale`. 1.0 is today's look.
- **The name font**: ImGui 1.89.1 rasterizes a font at one size, so scaling text blurs it. The atlas holds the base font (`[Font]` `Size`, always added first, so it stays the default for every other text) and, only when the scale is not 1.0 and names are on, a name font at base × scale with the same character sets.
- **The rebuild**: `FontLoader::RebuildIfNeeded`, through `HudController::PrepareFonts`, runs in the Present thunk after `SetCurrentContext` and before `ImGui_ImplDX11_NewFrame`. It rebuilds once the wanted size has been stable for 0.25 s, then `ImGui_ImplDX11_InvalidateDeviceObjects` makes the next `NewFrame` upload the atlas. The atlas must never change between `NewFrame` and `Render`.
  - **No file I/O on the frame path**: the font file is read once by `LoadFontsFromConfig` (a language font at `kDataLoaded`, or on `IconDecodeWorker` after a menu pick, spec 023), and every build adds fonts from that buffer (`FontDataOwnedByAtlas = false`).
  - **The size guard**: an atlas side above 16384, or a failed `Build()`, rebuilds the base font alone and warns. The same size is not retried until it changes.
- **Drawing**: every measurement or draw of a spell name runs inside `ImGui::PushFont(FontLoader::SpellNameFont())` / `PopFont()` (`nullptr` = the default font): `DrawSpellLabel` and the popup reserve in `PopupDrawer`. Nothing else uses the name font.
- **No window clip**: `DrawSpellLabel` draws inside `PushClipRectFullScreen`, because the HUD window has no room for names and the popup reserve is 1.6 lines, while a wrapped name can need more.
- **The HUD anchor ignores the names**: `SlotDrawer::Draw` places and sizes the HUD window from the slot layout's half size plus `scalePad`, with no name reserve. No name setting (shown, position, padding, size) moves the slots, and a name may run past the screen edge (research R10, FR-014). Do not add the name room back into `stableHalf`.
- **Logs**: `[HUD] FontLoader: atlas built (base=<px> px, names=<px> px|none, scale=<s>) <w>x<h> in <ms> ms` (debug), and the warnings `spell name font too large (<w>x<h>)` / `atlas build failed (names=<px> px)`, `names use the base font`.

**Chinese text and search** (spec 022, slice S8).
- **Pinyin search**: the Icons tab's spell list and atlas picker match a query (ASCII case ignored) against the display name, the English name and the display name's pinyin initials (`MatchesSearch`, `ToPinyinSearchKey`, `include/UI/SearchText.h`; the table is `include/UI/PinyinInitials.h`, the only file of `src` / `include` allowed to hold CJK data, ASCII only today). The atlas picker caches the three texts per icon (`AtlasIconLabel`).
- **The atlas width**: `BuildAtlas` sets `TexDesiredWidth = 4096` when more than 256 of the built glyph code points are at or above U+2E80 (a CJK language file, or `RangeChineseSimplified` / `RangeJapanese` / `RangeKorean` on; spec 023), else 0, ImGui's choice; the spec 011 size guard is unchanged. No glyph range is forced on (the fork always merged the Chinese range).
- **A missing font**: when `[Font] Path` does not exist, `LoadFontsFromConfig` reads the bundled `Data\SKSE\Plugins\IntegratedMagics\resources\fonts\FuturaStd-Book.otf`, then ImGui's default font, with the always-on warning `[HUD] FontLoader: font '<path>' not found, using '<bundled>'` (or `nor '<bundled>': using ImGui's default font`).
- **Chinese**: `zh.json` in the language folder (see [Language files](#language-files-spec-023)), with the fork's translation and the `Atlas_*` / `AtlasIcon_*` names; its font `NotoSansSC-Regular.ttf` (SIL OFL) is not shipped (the player puts it in `SKSE/Plugins/Fonts/`, read by the framework and by the HUD), and the settings page needs SKSE Menu Framework's Chinese glyph language. The spec 022 optional file `packaging/optional/chinese-simplified/` was removed in spec 023.

**Language files** (spec 023; `specs/023-language-files/`, contracts `language-file.md` and `menu-font.md`).
- **The folder**: `SKSE/Plugins/IntegratedMagics/resources/languages/<id>.json` (`en`, `pt`, `zh` ship), `{formatVersion, language, font, strings}`. `<id>` = the lower-cased stem. The old `IntegratedMagic_Strings.txt` is never read; its presence logs an always-on warning. `tools/strings_to_language_json.py` converts one (`<in.txt> <out.json> --name ... [--font ...]`) and checks a translation (`--check <ref.json> <lang.json>`: missing keys, `{}` count, `##` suffix).
- **The registry** (`include/UI/Strings.h`, `src/UI/Strings.cpp`): `LoadLanguages(wantedId)` at `kDataLoaded`, after `MagicConfig::Load` (for the saved choice) and before `MENU::Register` (it reads `SectionName`). Files sorted by lower-cased name, broken ones skipped with a log line, a case clash keeps the first; order `en` first, then by id. `Languages()`, `Active()` (nullptr = built-in English, the call sites' fallbacks), `SetActive(id)`, `Version()` (+1 per activation), `ActiveGlyphText()` (name + every value), `ActiveSampleGlyphs()` (up to 4 non-ASCII code points of the name), `Get(key, fallback)`. A text cache keys itself on `Version()` (`AtlasIconLabel`). Slot names come from one numbered text per place (`List_Magic`, `Detail_Magic`, `SlotLabel` in `MENU.cpp`), and a `List_Magic<N>` key names one slot.
- **The saved choice**: `MagicConfig::language` / `languageSaved`, `IntegratedMagic.ini` `[General] Language` (default `en`, `IHudSettings::Language()`). A saved id with no file falls back to `en` (or built-in) and is kept; nothing rewrites it at start. The General tab's combo (`DrawLanguageSection`, labels `<name> (<id>)`) switches at once through `SwitchLanguage`: `SetActive`, `SaveLanguage()` (writes only that key, so other unsaved edits stay unsaved), the HUD font, and `SKSEMenuFramework::RenameSection` queued as an SKSE task (outside the menu draw).
- **The HUD font** (`include/UI/LanguageFont.h`, no ImGui types; `src/UI/FontLoader.cpp`): `SetLanguageFont(font, glyphText, async)`. The font file is looked up in `IntegratedMagics/resources/fonts/` (the HUD font), then `SKSE/Plugins/Fonts/`; its bytes are kept in `g_languageFontData`. Each family is the `[Font] Path` font first, then the language font merged into it (`MergeMode`, same glyph range): ImGui never overwrites a glyph the base font has, so Latin text stays in the HUD font and the language font only fills the missing glyphs (Chinese). Missing → the base font alone, always-on `language font '<f>' not found, using '<path>'`. At `kDataLoaded` the read is synchronous; a menu pick queues `IconDecodeWorker` `RequestKind::FontFile` (one candidate at a time), `PumpIconUploads` hands the bytes to `OnFontBytes` (a stale path is dropped), and the next `RebuildIfNeeded` swaps the font in at once, before `NewFrame`. One glyph range for the family (`BuildGlyphRanges`): default + the language text + the characters of every spell, power and shout name of the game (`AddSpellNameGlyphs` in `plugin.cpp` at `kDataLoaded` → `FontLoader::AddNameGlyphs`; the HUD draws those names in the game's language, and without them the characters missing from the language file showed as "?") + the `[Font] Range*` options on. Size stays `[Font] Size`.
- **The settings page font**: when the menu's own font lacks a sample glyph, `DrawSettings` pushes `SKSEMenuFramework::PushFont(<font file>)`, then the stem if `GetFont()` did not change, and pops before its single exit (spec 006 pair rule); only the mod's page. The sample glyphs are tested with `ImFontManger::FindGlyphNoFallback`; if one is missing the General tab shows a built-in English notice (turn on the framework's glyph language). Never test the push with the header's `ImGuiContext::FontStack`: it did not show an accepted push (run of 2026-12-26). The page's Chinese needs the framework's glyph language (`EnableChinese`) and the font file in `SKSE/Plugins/Fonts/`; without the file it uses the game's Traditional font and Simplified characters show as "?" (run of 2026-12-25). A refused push is not repeated until the language or the framework's font changes: each one logs two warnings in the framework's log.
- **Logs**: `[Strings] language '<id>' name=... font=... texts=<n>`, `languages loaded: <n> file(s), <m> skipped in <ms> ms`, `active language: <id> (saved|default|fallback)`, `language switch: <a> -> <b>`, `[HUD] FontLoader: language font '<f|none>' from '<path>', <n> glyph code point(s)`, `[UI] page font '<f>': pushed=<0|1> as '<name>' glyphs=<ok|missing>`, `[UI] section rename <ok|failed> ...` (debug); always on: `language file skipped: <file> (<reason>)`, `<id>: font '<f>' ignored (file name only)`, `no language file in <folder>: built-in English text`, `language '<id>' not found, using '<en|built-in>' (saved choice kept)`, `IntegratedMagic_Strings.txt is no longer read (spec 023) ...`.

**SKSE menu pair rule** (`src/UI/MENU.cpp`, spec 006). The settings page draws into SKSE Menu Framework's **shared** ImGui context (`ImGuiMCP::`), so an unbalanced pair breaks the whole SKSE menu, other mods' pages included.
- `BeginDisabled(cond)` / `EndDisabled()` are always an **unconditional** pair. Never guard them with two `if`s on a state the control in between can change: that is how the capture button made the menu fade with every capture (`specs/006-fix-menu-capture-transparency/`).
- A conditional `PushStyleColor` / `PopStyleColor` (or `PushStyleVar` / `PopStyleVar`) pair tests one `const` local computed before its control.
- `PushID` / `PopID` are unconditional, with no early `return` between them.

**Hotkey capture input guard** (`include/UI/CaptureInputGuard.h`, `src/UI/CaptureInputGuard.cpp`; see `specs/009-fix-capture-input-leak/`).
- **Why**: SKSE Menu Framework hooks the **same input call site** as `PollInputDevicesHook`, as the outer hook. While its window is open, it feeds every event to its ImGui context and passes an empty list on. So the plugin's own event filtering never reaches the menu, and the capture reads XInput (`PollCapturedInput` in `DXGIPresentHook`) and window messages (`WndProcHook`).
- **The guard**:
  - **What it does**:
    - **The outer hook**: `MenuInputShieldHook` hands the framework an empty event list while `ShouldHideMenuInput()` holds (guard on or capture waiting, with the page drawn in the last 0.25 s). That is what stops the menu: the framework acts on raw events in its own thunk, before ImGui and before its `AddInputEvent` callbacks, so key ownership and the input callback alone did not stop it in game.
    - **Key ownership**: it also claims every named ImGui key once per frame with `igSetKeyOwner` (owner `0x494D4347`, `ImGuiInputFlags_LockUntilRelease`), for input ImGui reads by itself.
    - **The hotkey**: it calls `SKSEMenuFramework::SetHotkeyEnabled(false)`.
  - **When**: while a capture waits, and until every gamepad button, mouse button and key is released, for at most `kCaptureGuardReleaseCapSec` (3 s).
  - **Restore**: only the hotkey state needs it. Once no longer claimed, unheld keys lose the owner by themselves, and held keys at their release.
  - **Updated**: once per frame from `PollCapturedInput` through `HudController::UpdateCaptureGuard`.
  - **Do not use `ImGuiConfigFlags`**: the framework rewrites its navigation flags every frame, so clearing `NavEnableGamepad` does nothing (the first design, which failed in game).
- **Edge-triggered captures**:
  - the first waiting frame records what is already held and captures nothing, so `A` on "Cap" is not captured;
  - `WndProcHook` ignores auto-repeat `WM_KEYDOWN` (`lParam` bit 30);
  - XInput is read only while a capture waits or the guard is on, because it is slow with no controller connected.
- **Outcomes**:
  - the other device cancels the capture (`DrawKeyValueCapture`), and so does `Escape`, which is never a value;
  - a capture whose page (`DrawSettings` → `NoteCapturePageDrawn`) was not drawn for `kCapturePageTimeoutSec` (0.25 s) is cancelled;
  - `DrawKeyValueCapture` clears a stale `g_fieldCapture`.
- **Held state**: undefined virtual keys and the gamepad VK range are skipped (`IsIgnoredVirtualKey`), because VK `0x07` was reported as held all the time.
- **Logs**: `[Hooks] MenuInputShieldHook installed (outer, previous target in <module>)`, where `<module>` is the hook that was outermost before (`InputManager.dll` in the validation run, with the framework's hook further in); `[UI] CaptureGuard: on (menu input hidden, keys claimed, hotkey off)`, `<n> ImGui keys claimed`, `waiting for release of <gp:n|vk:0x..>`, `off after <s>s (released|cap), input frames hidden from the menu=<n>`; `[UI] Capture: <kb|gp> input during a <gp|kb> capture -> cancelled`, `Escape -> cancelled`, `page not shown -> cancelled`, `stale field capture cleared`.

---

## Common tasks → files

| Task | Files to look at |
|---|---|
| Change how a spell is equipped | `include/Adapters/Outbound/MagicEquip.h`, `src/Adapters/Outbound/MagicEquip.cpp` |
| Change restore logic | `include/Adapters/Outbound/RestoreEquip.h`, `src/Domain/MagicStateLifecycle.cpp` (`RestoreContext`) |
| Bug in castStop / cast interruption | `src/Domain/MagicStatePump.cpp` (`OnCastStop`, `OnCasterInterrupt`) |
| Bug in Hold mode | `src/Domain/MagicStatePump.cpp` (`PumpCastPhase`), `HandMode::holdActive/holdFiredAndWaitingCastStop` |
| Bug in Press mode | `src/Domain/MagicStateSlot.cpp` (`TogglePressHand`), `HandMode::pressActive` |
| Bug in Automatic mode | `src/Domain/MagicStatePump.cpp` (`PumpCastPhase`, `PumpAutomatic`), `AutoCastPhase` |
| Bug in dual-cast sync | `src/Domain/MagicStatePump.cpp` (`PumpAutomatic` dual-cast sync, `OnCasterInterrupt` dual-cast sync) |
| Bug in auto-attack timing | `src/Domain/MagicStatePump.cpp` (`PumpAutoAttack`, `RequestAutoAttackStart`), `AutoAttackState` |
| Shout/power behavior | `include/Domain/State.h` (`ShoutState`), `src/Domain/MagicStatePump.cpp` (`OnShoutStop`) |
| Skip channeling behavior | `src/Domain/MagicStatePump.cpp` (`PumpCastPhase` → SkipChanneling block, `PumpAutomatic` dual-cast pairing, `OnCasterInterrupt` `chargeSkipped` failure path, `OnSpellFired` magicka owed), `src/Adapters/Outbound/MagicEquip.cpp` (`ForceChargeComplete`, `DrainMagicka`), `src/Application/SpellSystemController.cpp` (`NotifyAnimEvent` → `DrainMagicka`) |
| Skip equip animation | `include/Adapters/Outbound/MagicEquip.h` (`SetSkipEquipVars`, `ApplySkipEquipAnimReturn`) |
| Hotkey not detected / double-firing | `include/Input/ExclusiveStore.h`, `src/Input/ExclusiveTracker.cpp`, `src/Input/InputFilter.cpp` (`ProcessButtonEvents`, `FilterEvents`), `src/Input/PhysicalReconciler.cpp` (stuck-key recovery). Check the log for `REFUSED (not exclusive) extra=` first. For shared buttons or a game action leaking during a combo, check the `HoldBack:` lines (`specs/004-fix-gamepad-slot-priority/`) |
| Block / attack button breaking a cast (twitching, slot not ending, a hand stuck after blocking) | `include/Input/HandButtonStore.h`, `src/Input/InputFilter.cpp` (`GateHandEvent`), `src/Application/InputController.cpp` (`BuildHandGateFlags`, `TakeHeldHandButtons`), `src/Application/SpellSystemController.cpp` (`DispatchAttackPress`, `ConsumeInputExitRequests`), `src/Domain/MagicStatePump.cpp` (`OnCasterInterrupt`, `PumpAutomatic` safety limits). Check the `HandGate:` lines (`specs/005-fix-left-hand-block/`) |
| Hotkey in the Magic Menu triggers a menu action (quick bind or wheel), or a quick bind fills the wrong slot | `src/Input/MagicMenuHold.cpp`, `src/Input/QuickBindResolver.cpp` (overlapping hotkeys, `QuickBind:` lines), `src/Application/InputController.cpp` (`ProcessAndFilter`, Magic Menu block). Check the `MenuHold:` lines first: `held` with no `consumed` = the hotkey never became fully held; no line = not a hold code, or the event never reached the filter (`specs/008-fix-magic-menu-hotkey-leak/`) |
| Hotkey rebinding | `include/Input/CaptureState.h`, `Application::InputController::RequestHotkeyCapture()` |
| The SKSE menu reacts during a hotkey capture, or a capture takes the wrong input | `src/UI/CaptureInputGuard.cpp`, `src/Adapters/Inbound/DXGIPresentHook.cpp` (`PollCapturedInput`), `src/Adapters/Inbound/WndProcHook.cpp`, `src/UI/MENU.cpp` (`DrawKeyValueCapture`). Check the `CaptureGuard:` / `Capture:` lines first (`specs/009-fix-capture-input-leak/`) |
| HUD slot rendering | `include/UI/SlotDrawer.h`, `src/UI/SlotDrawer.cpp` |
| Spell name size, blurry or cut-off spell names | `src/UI/FontLoader.cpp` (`RebuildIfNeeded`, `BuildAtlas`), `include/UI/HudTextUtil.h` (`DrawSpellLabel`), `src/UI/Slotdrawer.cpp` (HUD anchor, no name reserve), `src/UI/Popupdrawer.cpp` (popup name reserve), `src/UI/MENU.cpp` ("Size (%)"). Check the `FontLoader: atlas built` lines first (`specs/011-spell-name-font-size/`) |
| Assignment popup | `include/UI/PopupDrawer.h`, `src/UI/PopupDrawer.cpp`, `IntegratedMagic::MagicAssign` |
| Cooldown display | `include/Domain/SlotCooldownTracker.h` |
| A slot shows the wrong icon or none, a Wheeler icon is missing, or a hotkey hint is missing | `src/UI/TextureManager.cpp` (`Init` type icons, `GetIcon`, `IndexWheelerIcons`, `FindFormIcon`, `PumpIconUploads`, `LoadGamepadIconOnDemand`, `LoadKeyboardIconOnDemand`), `src/UI/WheelerIconName.cpp`, `src/UI/IconDecodeWorker.cpp`. Check the `Wheeler ... folder not found`, `type icon missing:` / `hint icon missing:`, `Wheeler icon ignored:` and `icon source:` lines first (`specs/016-wheeler-icon-compat/`, `specs/021-wheeler-resource-icons/`) |
| Adding a new config option | `include/Config/Config.h` + relevant `Ports/` file + `src/Config/ConfigAdapter.cpp` |
| Menu text in the wrong language, a language missing from the list, or boxes instead of characters | `src/UI/Strings.cpp` (`LoadLanguages`, validation), `src/UI/FontLoader.cpp` (`SetLanguageFont`, `OnFontBytes`, `BuildGlyphRanges`), `src/UI/MENU.cpp` (`DrawLanguageSection`, `SwitchLanguage`, the `DrawSettings` font push). Check the `[Strings]`, `language font` and `page font` lines first (`specs/023-language-files/`) |
| A modifier key gates the wrong slots, a slot fires with a modifier held, or the Controls tab marks / clears a modifier wrongly | `src/Input/HotkeyMatcher.cpp` (`LoadHotkeyCache_FromConfig` effective combos, `SlotComboDownGated`), `src/Input/ExclusiveTracker.cpp`, `src/Input/QuickBindResolver.cpp`, `src/Config/Config.cpp` (`[Modifier]` load, validation, migration), `src/UI/MENU.cpp` (`MarkModifierAtSlot`, `DrawModifierRangePicker`, `DrawModifierDetailPanel`, `DrawConfirmPopup`). Check the `LoadHotkeyCache:`, `Gating:` and `Modifier migrated` lines first (`specs/022-merge-fork-features/contracts/input-gating.md`) |
| Slots fire with weapons sheathed, or never fire, with "Require weapon drawn" | `src/Application/InputController.cpp` (`ComputeWeaponDrawnGate`, `ProcessAndFilter`). Check the `WeaponDrawnGate:` lines first (spec 022) |
| A preset does not export, import or preview right, or an import changes nothing | `src/Persistence/PresetDB.cpp` (file format, names, `CaptureCurrent`), `src/Application/PresetController.cpp` (`OnFrame`, `Apply`), `src/Persistence/StableKey.cpp`, `src/UI/MENU.cpp` (`DrawPresetsTab`, `ImportPreset`, `OpenPresetPreview`). Check the `[Preset]` lines first (see [Presets](#presets-spec-022)) |
| A preset does not switch with the stance, or switches at a wrong time | `src/Application/StanceDetector.cpp`, `src/Application/PresetController.cpp` (`SampleStance`), `src/Persistence/PresetDB.cpp` (`RebuildAutoSwitchIndex`). Check the `[Preset] stance` lines first |
| A chosen icon or an atlas icon does not show, or an atlas group never loads | `src/UI/TextureManager.cpp` (`IndexAtlases`, `RequestAtlasGroup`, `CreateTextureFromDds`, `GetChosenIcon`, `FindFormIcon` step 0), `src/Persistence/SpellSettingsDB.cpp` (`SetIcon`, `CollectIconChoices`), `src/UI/MENU.cpp` (`DrawIconsTab`). Check the `[Icons]` lines first (spec 022) |
| HUD spacing, two-spell grid, lock mark or popup "Follow" layout looks wrong | `include/UI/SlotLayout.h`, `src/UI/Slotdrawer.cpp` (`SlotIconCells`, `DrawSlotLocks`), `src/UI/Popupdrawer.cpp`, `src/UI/HudFrameLogic.cpp` (`leftOwned` / `rightOwned` / `shoutOwned`), `src/Config/StyleConfig.cpp` (spec 022) |
| Save/load slot assignments | `include/Persistence/SaveSpellDB.h`, `src/Persistence/SaveSpellDB.cpp` |
| Global spell settings (mode, auto-attack) | `include/Persistence/SpellSettingsDB.h` |
| Slot fails with weapons drawn and a weapon or shield in a hand (draw restarts, `start safety-limit`) | `src/Domain/MagicStatePump.cpp` (`OnCastSignals`, `PumpAutomatic` safety limits), `src/Application/CastSignalTracker.cpp` (equip signals, `IsGameEquipRunning`), `include/Shared/HandDiagnostics.h`. Check the `Activation hands:` / `Press hands:` lines (`eq=1/0` = the game's equip animation is playing) and the `[Trace] ... start` and `game-equip` lines first. See `specs/007-fix-drawn-weapon-cast/` and `specs/020-auto-attack-rework/` |
| A slot cast does not start, starts late, or retries in a loop (auto-attack) | `src/Adapters/Outbound/AttackDelivery.cpp` (checks, outcomes, owed releases), `src/Adapters/Inbound/EngineObservers.cpp` (action, graph notify and clip hooks), `src/Application/CastSignalTracker.cpp` (signals, game equip), `src/Domain/MagicStatePump.cpp` (`OnAttackOutcomes`, `OnCastSignals`, `BlockStart`, `RetryStart`, `PumpCastPhase` confirmation, `PumpAutomatic` safety limits), `src/Application/SpellSystemController.cpp` (`OnFrame` order, `OnDeliveryOutcomes`, `DispatchAttackPress`). Check the `[Trace] ... start` and `deliver` lines first (`specs/020-auto-attack-rework/`) |
| A slot fails with a bow or two-handed weapon in the hands (punches, ends at once, the spells vanish) | `src/Domain/MagicStatePump.cpp` (`PumpHandSwapWait`, `RepairHandSwap`, `HandHoldsSlotSpell`), `src/Domain/MagicStateSlot.cpp` (`OnSlotPressed`, `PlanSlotEquip`), `src/Application/SpellSystemController.cpp` (`ExecuteSlotEquip`). Check the `HandSwap:` and `[Hands]` lines first (see [Two-handed weapons](#two-handed-weapons-hand-swap)) |
| A bound weapon slot ends right after the summon, after 30 s, or stays after the weapon is gone | `src/Domain/MagicStatePump.cpp` (`PumpAutomatic` timeout, `IsBoundWeaponHeld`, `OnBoundWeaponDismissed`), `src/Adapters/Inbound/EquipEventAdapter.cpp` (unequip branch), `src/Shared/SpellTypeDetector.cpp` (`SummonsWeapon`). Check the `bound weapon` lines first (`specs/017-fix-bound-weapon-cooldown-exit/`) |
| A slot does nothing when pressed, a slot looks unavailable on the HUD, or a shout or power slot ends after 1.5 s | `src/Shared/KnownForms.cpp`, `src/Domain/SlotOwnership.cpp`, `src/Domain/MagicStateSlot.cpp` (`RefuseUnownedSlot`), `src/Domain/MagicStatePump.cpp` (`PumpAutomatic` start deadline), `src/Domain/CasterUtil.cpp` (`IsVoiceStarted`), `src/Domain/MagicStateLifecycle.cpp` (`ForceExit` shout release). Check the `press REFUSED` and `ShoutStart:` lines first (`specs/018-fix-unowned-slot-stuck/`) |
| A left-hand slot cast fires at a wrong angle (not toward the crosshair), weapons sheathed or drawn with a spell in the right hand | `src/Domain/MagicStateSlot.cpp` (`OnSlotPressed` `raiseHands` / `clearRightSpell`), `src/Application/SpellSystemController.cpp` (`DispatchSlotEvents` right-hand clear and draw, `OnCastStarted` release line). Compare the draw events (`WeapEquip_Out` vs `Magic_Equip_Out`). Check the `sheathed activation` and `Release hands:` lines first (`specs/019-fix-left-spell-aim/`) |
| A spell goes on cooldown wrongly, never does, or a slot stays blocked (spell cooldowns) | `src/Domain/SpellCooldowns.cpp`, `src/Domain/MagicStatePump.cpp` (`OnSpellReleased`, the stream API), `src/Domain/MagicStateSlot.cpp` (gate, `FinishHand` flush), `src/Application/SpellSystemController.cpp` (`NoteSpellRelease`, `UpdateSpellCooldowns`, `ClearSpellCooldowns`), `src/Config/ConfigAdapter.cpp` (`ResolveCooldown`), `src/Persistence/SpellCooldownFile.cpp`. A two-spell slot blocked too long or too short: `StartSlotCooldown` / `SlotSpellCooldown` in `MagicStatePump.cpp` and the slot map in `SpellCooldowns.cpp`. Check the `[Cooldown]` lines first (`specs/012-spell-cooldowns/`, `specs/015-two-spell-slot-cooldown/`) |
| A shout is blocked wrongly, or one shout blocks another (separate shout cooldowns) | `src/Application/SpellSystemController.cpp` (`UpdateShoutCooldowns`, `WriteVoiceTimer`, `ClearShoutCooldowns`), `src/Adapters/Outbound/VoiceTimer.cpp`, `src/Domain/ShoutCooldowns.cpp`, `src/Domain/MagicStateSlot.cpp` (shout gate, old early exit), `src/Domain/MagicStatePump.cpp` (`SlotShoutCooldown`), `src/Domain/SlotCooldownTracker.cpp` (bypass, `NoteVoiceRise`), `src/Application/HudController.cpp`, `src/UI/Popupdrawer.cpp`, `src/plugin.cpp` (conflict list, clears). Check the `[Cooldown] shout` / `voice timer` lines first (`specs/013-separate-shout-cooldowns/`) |
| The debug build fails to load (`fatal error occurred while loading plugin`), or another start-up fault | `src/plugin.cpp` (`LoadPlugin`, the load fault report), `src/Hooks.cpp`. Check the last `[Startup]` / `[Hooks] installing` line and the `[Startup] load fault:` lines first. A `game module base=0x0` means a static object reached the game at DLL load. See `specs/010-fix-debug-build-define/` (research R7) |

---

## Debug logging

Macro: `MAGIC_DEBUG_LOG(fmt, ...)`. Output: `IntegratedMagic.log` in SKSE's log folder (`SKSE::log::log_directory()`, i.e. `Documents\My Games\Skyrim Special Edition\SKSE`). It is written line by line and emptied at each game launch.

**Which build has it** (spec 010):
- **The switch**: `CMakeLists.txt` defines `MAGIC_DEBUG_LOGGING` for the `Debug` configuration only (`target_compile_definitions`, `PRIVATE`). So the `debug` preset writes the debug lines, and the `release` preset compiles them out: no calls and no format strings in the DLL.
- **Never a source edit**: debug-only code tests `#ifdef MAGIC_DEBUG_LOGGING`. `DEBUG` is not the switch any more, and `include/PCH.h` stops the build with `#error` if it is defined.
- **Values used only by debug logs**: mark them `[[maybe_unused]]`, or the release build warns (C4189 / C4100) when the logs are compiled out. Both presets must build with 0 warnings.
- **Always-on lines**: direct `spdlog::info` / `warn` / `error` calls are written in every build. The list is in `specs/010-fix-debug-build-define/contracts/build-switch.md` §3.
- **Validation**: specs are validated in game on the debug build, built last so its DLL is the one installed (each build copies its DLL to the MO2 mod folder). Build release last to play or to publish.

**Start-up diagnostics** (debug build only; `specs/010-fix-debug-build-define/contracts/load-fault-report.md`):
- **Breadcrumbs**: `[Startup] StyleConfig::Load`, `RegisterListener`, `Install_Hooks (game module base=0x<hex>)` and `SKSEPluginLoad done`, plus `[Hooks] installing <Name>` before each hook.
- **The load fault report**: an exception filter around `SKSEPluginLoad`. It logs `[Startup] load fault: code=... at <module>+0x<rva>`, the access type and target of an access violation, and up to 24 frames with symbols from the PDB the debug build copies next to the DLL. Then it lets SKSE handle the fault as before.

Key prefixes in logs:
- `[FLOW]` — high-level cast flow events
- `[State]` — MagicState transitions
- `[SaveLoad]` — persistence events
- `[Input]` — input processing

**Hand diagnostics** (spec 007). These lines describe the weapon state and both hands: item kind and ID, `iLeftHandType` / `iRightHandType`, `IsEquipping` / `IsUnequipping`, `bEquipOk`, `IsBlocking`, `IsAttacking`, and the caster's state and spell. The format is in `specs/007-fix-drawn-weapon-cast/contracts/diagnostic-log.md`, written by `DescribeHandsForLog` (`include/Shared/HandDiagnostics.h`).
- `[State] Activation hands: ... slot=<n>`: at each new session.
- `[SpellSystem] Press hands: hand=<L|R> ...`: at each plugin press of a hand, restarts included.
- `[SpellSystem] Restore hands (before|after): ...`: around the restore. Queued equips may not show yet in `after`.
- `[SpellSystem] Release hands: hand=<L|R> spell=<id> ...`: at each cast start (`OnCastStarted`) during a session, either hand (spec 019). `ws=<n>` is the weapon state (0 sheathed, 1 want to draw, 2 drawing, 3 drawn).
- `[State] OnSlotPressed: sheathed activation raiseHands=<0|1> clearRight=<id|0> (<right spell in slot|left-only, right spell cleared|left-only, right hand <empty|weapon>>)`, `[SpellSystem] ExecuteSlotEquip: right spell <id> cleared for the cast` + `Clear hands (after): ... R=empty` and `... DrawWeaponMagicHands(true) (raiseHands)`: how a sheathed spell activation prepares the hands (spec 019).
- **Sheathed slot casting with the left hand** (spec 019; left-only and two-spell slots): with two magic hands the game plays the magic draw (`Magic_Equip_Out`), which with the instant-equip variable skips the arm raise, and the left spell fires from the idle arm (down). With an empty right hand it plays the weapon draw (`WeapEquip_Out`, `tailCombatState`), which aims. So the right spell is cleared for the cast and restored, and a two-spell slot equips its right spell only after the draw (`[State] DeferredRight:` lines). With the hands already drawn, every skip-anim equip replays the draw: a left-only slot gets the same clear (`[State] OnSlotPressed: drawn activation clearRight=<id> (left-only, right spell cleared)`); a two-spell slot cannot defer its right spell (its equip replays the instant magic draw, which drops the left arm again), so it equips both with the full equip animation (`(two spells, full equip animation)`, `[SpellSystem] ExecuteSlotEquip: InstantEquipAnim off (full equip animation)`). Raising the hands first did not help (`specs/019-fix-left-spell-aim/research.md`).
- `[Trace] f=<n> cmd=<id> deliver hand=<L|R> phase=<Press|Hold|Release> origin=<...> result=<delivered|not-delivered> reason=<...>`: each plugin attack input and whether the game's attack/block handler took it (spec 020, replaces `[Action] synthetic attack dropped:`). A refused press of a plugin-cast hand ends the slot: `start not-delivered hand=<L|R> reason=<...> -> ForceExit`; a refused release is owed (`owed`, then `owed-release delivered`). Format: `specs/020-auto-attack-rework/contracts/debug-trace.md`.
- `[Trace] f=<n> start ...`, `signal <kind>`, `game-equip on|off`: the start of an auto-attack cast (spec 020, see the cast phase loop). Also `action <name> -> accepted|refused ... src=<mod|real|other>`, `clip activate|deactivate '<file>'`, `notify '<event>'`, `anno '<tag>'`, `caster hand=<L|R> <state> -> <state>`: what the observers saw.

---

## Invariants to preserve

- `MagicState` is not thread-safe. All calls must come from the game's main thread (hooks run on main thread).
- `KeyStateStore` is `atomic<bool>[]` — safe to read from any thread for display, but write only from `PollInputDevicesHook`.
- When `_session.active = true`, `_session.activeSlot >= 0` is always true.
- `RestoreContext` is only valid while `_session.active`. Cleared by `ResetSessionState()`.
- Never call `MagicState::OnSlotPressed` while `_inSlotSetup = true` (re-entrant guard), except during a hand swap wait, which keeps it true across frames: a press then ends or replaces the slot.
- No namespace-scope or static-member object may call into the game at DLL load: no `RE::BSFixedString`, `REL::Relocation` or `GetSingleton()` in a global initializer. Use a function-local static, which is built on first use. In Debug, CommonLib's `REL::Module::_instance` is constructed after the plugin's static objects, and that resets the module base to 0 for every later address (spec 010, research R7).
- Every value reset of a `HandMode` goes through `ResetHandMode`, never `_left = {}` / `_right = {}` directly, and `FinishHand` flushes the stream watch: a concentration stream still running when its hand ends starts its cooldown there, and no watch survives into the next session (spec 012).
- A spell cooldown never ends a hand or a session; only the mode, the player or a forced exit does (spec 020).
- Only `SpellSystemController` writes the game's voice timer (`VoiceTimer::Write`), and only while `ShoutCooldownsActive()` (spec 013).
- A plugin equip or restore of the voice slot is followed by `WriteVoiceTimer(<form>)` in the same call, before any shout dispatch (spec 013).
- Textures are created only on the main thread, which also runs the Present hook. `IconDecodeWorker` never touches `RE::`, D3D or `MagicState`, and the Wheeler icon index is written only at `kDataLoaded` (spec 016).
- The engine observers (action detour, `NotifyAnimationGraph`, clip `Activate` / `Deactivate`) always call the previous function with the same arguments and return its result; for any actor but the player they do nothing else (spec 020, G4, G5).
- Observers only push into the `ObservationQueue`. `MagicState` changes only on the frame path (`SpellSystemController::OnFrame`, `OnDeliveryOutcomes`) and in the hook callbacks that already called it (animation events, caster interrupt and start) (spec 020, G6).
- Every start retry follows a signal observed in a later frame than the refusal; no timer triggers a retry, and a permanent "not delivered" ends the session (spec 020, G7).
- Every delivered press has a release on every exit path; a release not delivered is owed and delivered first (spec 020, G8).
- Every attack input of the plugin goes through `AttackDelivery`; nothing else calls `attackBlockHandler->ProcessButton` (spec 020, G1).
- A slot activates only through `SlotComboDownGated` (its effective combo held, no freezing modifier held), at the three activation points; never test a slot's raw bound keys to activate it (spec 022).
- A preset applies only on the frame path (`PresetController::OnFrame`), never from the menu, and never while a session is active or a restore is pending; no preset file is read on the frame path (spec 022, FR-022).
- In dual-cast mode (`_session.isDualCasting`), both hands must always restart DOWN together. Any UP dispatched for one hand must be paired with an UP for the other in the same frame so both go DOWN on the next frame — otherwise the game's behavior machine exits dual-cast and fires individual casts.
