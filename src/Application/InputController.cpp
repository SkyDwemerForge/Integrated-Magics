#include "Application/InputController.h"

#include <xinput.h>

#include <algorithm>
#include <chrono>
#include <utility>

#include "Adapters/Outbound/SyntheticInput.h"
#include "Config/ConfigAdapter.h"
#include "Domain/State.h"
#include "Input/ExclusiveTracker.h"
#include "Input/HotkeyMatcher.h"
#include "Input/HudToggle.h"
#include "Input/InputFilter.h"
#include "Input/PhysicalReconciler.h"
#include "Input/ReplaySystem.h"
#include "PCH.h"
#include "Shared/AssignService.h"
#include "Shared/Hand.h"

namespace Application {

    namespace {
        // Per-frame flags for the hand-button gate, read from the domain at the start of the frame (spec 005, R4).
        Input::HandGateFlags BuildHandGateFlags(const IntegratedMagic::MagicState& ms) {
            using enum IntegratedMagic::Hand;
            Input::HandGateFlags f{};
            f.pluginCastLeft = ms.IsHandPluginCast(Left);
            f.pluginCastRight = ms.IsHandPluginCast(Right);
            f.mayCancel = (f.pluginCastLeft || f.pluginCastRight) && !ms.IsPressMode();
            return f;
        }

        // Require weapon drawn (spec 022, slice S3): slots activate only while the weapons are drawn or being drawn.
        // A running session is never gated, so its release and exits stay as they are.
        bool ComputeWeaponDrawnGate(bool spellSystemActive, int& weaponState) {
            weaponState = -1;
            if (spellSystemActive || !IntegratedMagic::Config::MagicConfigAdapter::Get().RequireWeaponDrawn())
                return false;
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto* state = player ? player->AsActorState() : nullptr;
            if (!state) return false;
            const auto ws = state->GetWeaponState();
            weaponState = static_cast<int>(std::to_underlying(ws));
            using enum RE::WEAPON_STATE;
            return ws != kDrawn && ws != kWantToDraw && ws != kDrawing;
        }
    }

    InputController& InputController::Get() {
        static InputController inst;  // NOSONAR
        return inst;
    }

    void InputController::ProcessAndFilter(RE::InputEvent** a_evns) {
        if (!a_evns) return;

        if (!m_cacheInitialized) {
            Input::detail::LoadHotkeyCache_FromConfig(m_hotkeys, m_slots);
            Input::detail::LoadModifierCodes_FromConfig(m_modifierKbCodes, m_modifierGpCodes);
            m_cacheInitialized = true;
        }

        if (Input::detail::ConsumeHotkeyReloadRequest()) {
            Input::detail::LoadHotkeyCache_FromConfig(m_hotkeys, m_slots);
            Input::detail::LoadModifierCodes_FromConfig(m_modifierKbCodes, m_modifierGpCodes);
            Input::detail::ResetExclusiveState(m_slots, m_exclusive, m_replay, m_retained, m_deferred);
            Input::detail::ClearMagicMenuHold(m_menuHold, "reset");
            Input::detail::ResetQuickBind(m_quickBind);
        }

        for (int i = 0; i < m_slots.ActiveSlots(); ++i) {
            const auto s = static_cast<std::size_t>(i);
            if (m_replay[s].armed && !Input::detail::HasDeferredReplayForSlot(s, m_deferred))
                Input::detail::ResetReplayState(s, m_replay);
        }

        const bool spellSystemActive = IntegratedMagic::MagicState::Get().IsActive();
        const int activeSlot = IntegratedMagic::MagicState::Get().ActiveSlot();
        m_handFlags = BuildHandGateFlags(IntegratedMagic::MagicState::Get());

        Input::detail::ReconcilePhysicalKeyState(m_keys, m_slots, m_exclusive, m_replay, m_retained, m_deferred,
                                                 spellSystemActive);

        bool wantCapture = CaptureState::Get().captureRequested.load(std::memory_order_relaxed);
        const bool wantCaptureBefore = wantCapture;
        const float dt = CalculateDeltaTime();
        m_lastDt = dt;
        const bool blocked = Input::detail::IsInputBlockedByMenus();
        const bool inMagicMenu = Input::detail::IsMagicMenuOpen();
        if (m_prevInMagicMenu && !inMagicMenu) Input::detail::ClearMagicMenuHold(m_menuHold, "Magic Menu closed");
        m_prevInMagicMenu = inMagicMenu;

        if (m_prevBlocked && !blocked) {
            Input::detail::ClearLikelyStuckKeysAfterMenuClose(m_keys, m_slots, m_exclusive, m_hotkeys, m_replay,
                                                              m_retained, m_deferred);
            // A slot can stay active through a menu (a summoned bound weapon). Its hotkey counts as held again, so a
            // release the menu swallowed gives its edge now (Hold ends) and a key still held gives no new press.
            if (spellSystemActive && activeSlot >= 0 && activeSlot < m_slots.ActiveSlots()) {
                m_slots.slotDown[static_cast<std::size_t>(activeSlot)].store(true, std::memory_order_relaxed);
                MAGIC_DEBUG_LOG("[Input] Menu closed with slot={} active: hotkey {}", activeSlot,
                                Input::detail::SlotComboDown(activeSlot, m_hotkeys, m_keys, m_slots)
                                    ? "still held"
                                    : "released -> release edge");
            }
            // The gate does not see events while menus block input (spec 005, R4).
            m_handButtons.ResetHands();
            m_handButtons.cancelRequested = false;
        }
        if (!m_prevBlocked && blocked) {
            const int n = m_slots.ActiveSlots();
            for (int slot = 0; slot < n; ++slot)
                Input::detail::DiscardExclusivePending(static_cast<std::size_t>(slot), m_exclusive, m_replay,
                                                       m_retained, m_deferred);
        }
        m_prevBlocked = blocked;

        int weaponState = -1;
        const bool slotsGated = ComputeWeaponDrawnGate(spellSystemActive, weaponState);
        if (slotsGated != m_prevSlotsGated) {
            MAGIC_DEBUG_LOG("[Input] WeaponDrawnGate: {} (weaponState={})", slotsGated ? "on" : "off", weaponState);
            // Nothing stays held back once slots cannot fire: the keys go to the game (as when a menu blocks input).
            if (slotsGated && !blocked) {
                const int n = m_slots.ActiveSlots();
                for (int slot = 0; slot < n; ++slot)
                    Input::detail::DiscardExclusivePending(static_cast<std::size_t>(slot), m_exclusive, m_replay,
                                                           m_retained, m_deferred);
            }
        }
        m_prevSlotsGated = slotsGated;

        const auto buttonResult = Input::detail::ProcessButtonEvents(a_evns, CaptureState::Get(), wantCapture, m_keys);

        if (buttonResult.forceExit) {
            m_pendingForceExit = IntegratedMagic::MagicState::Get().ForceExitNoRestore();
        }
        Input::detail::UpdateHudToggleState(m_hotkeys, m_keys);

        // Gated: no slot edge (the masks are drained as in a menu), and every event reaches the game (no FilterEvents).
        Input::detail::UpdateSlotsIfAllowed(blocked || slotsGated, dt, m_slots, m_exclusive, m_hotkeys, m_keys, m_retained,
                                            m_deferred, m_replay, spellSystemActive, activeSlot);

        const auto replayResult = Input::detail::DrainOneDeferredReplayEvent(m_replay, m_deferred);
        if (replayResult.replayEvent) {
            const auto& ev = *replayResult.replayEvent;
            // Replays bypass FilterEvents, so the hand-button gate checks them here (spec 005, R3).
            if (!Input::detail::GateHandEvent(ev.userEvent, ev.value, ev.heldSecs, m_handButtons, m_handFlags))
                IntegratedMagic::detail::EnqueueRetainedEvent(ev.dev, ev.rawIdCode, ev.userEvent, ev.value,
                                                              ev.heldSecs);
        }
        Input::detail::FilterMouseForPopup(a_evns);

        // Magic Menu: hotkey keys are held back, consumed by a completed hotkey, or replayed to the menu (spec 008).
        if (inMagicMenu && !wantCaptureBefore) {
            Input::detail::FilterMagicMenuEvents(a_evns, m_keys, m_slots, m_hotkeys, m_menuHold);
            Input::detail::TickMagicMenuHold(dt, m_keys, m_slots, m_hotkeys, m_menuHold);
            if (const auto ev = Input::detail::PopMagicMenuOutbox(m_menuHold))
                IntegratedMagic::detail::EnqueueRetainedEvent(ev->dev, ev->rawIdCode, ev->userEvent, ev->value,
                                                              ev->heldSecs);
        } else if (inMagicMenu) {
            Input::detail::ClearMagicMenuHold(m_menuHold, "reset");
        }

        if (!blocked && !slotsGated)
            Input::detail::FilterEvents(a_evns, m_keys, m_slots, m_hotkeys, m_exclusive, m_replay, m_retained,
                                        m_handButtons, m_handFlags);

        if (wantCaptureBefore && !blocked) {
            RE::InputEvent* prev = nullptr;
            RE::InputEvent* cur = *a_evns;
            while (cur) {
                RE::InputEvent* next = cur->next;
                if (cur->AsButtonEvent()) {
                    if (prev)
                        prev->next = next;
                    else
                        *a_evns = next;
                } else {
                    prev = cur;
                }
                cur = next;
            }
        }
    }

    void InputController::OnConfigChanged() {
        Input::detail::LoadHotkeyCache_FromConfig(m_hotkeys, m_slots);
        Input::detail::LoadModifierCodes_FromConfig(m_modifierKbCodes, m_modifierGpCodes);
        Input::detail::ResetExclusiveState(m_slots, m_exclusive, m_replay, m_retained, m_deferred);
        Input::detail::ClearMagicMenuHold(m_menuHold, "reset");
        Input::detail::ResetQuickBind(m_quickBind);
    }

    void InputController::ResetInputState() {
        MAGIC_DEBUG_LOG("[Input] ResetInputState: resetting exclusive state on game load");
        Input::detail::ResetExclusiveState(m_slots, m_exclusive, m_replay, m_retained, m_deferred);
        Input::detail::ClearMagicMenuHold(m_menuHold, "reset");
        Input::detail::ResetQuickBind(m_quickBind);
        m_handButtons = {};
    }

    bool InputController::ConsumeHandCancelRequest() noexcept {
        return std::exchange(m_handButtons.cancelRequested, false);
    }

    InputController::TakenHandButtons InputController::TakeHeldHandButtons() {
        using enum IntegratedMagic::Hand;
        TakenHandButtons taken{Input::TakeHeldForCast(m_handButtons.For(Left)),
                               Input::TakeHeldForCast(m_handButtons.For(Right))};
        if (taken.left)
            MAGIC_DEBUG_LOG("[Input] HandGate: Left button taken at cast start -> released in game (held={:.2f}s)",
                            *taken.left);
        if (taken.right)
            MAGIC_DEBUG_LOG("[Input] HandGate: Right button taken at cast start -> released in game (held={:.2f}s)",
                            *taken.right);
        return taken;
    }

    std::optional<int> InputController::ConsumeBit(std::atomic<std::uint64_t>& mask) const {
        while (true) {
            const int n = m_slots.ActiveSlots();
            const std::uint64_t allowed = (n >= 64) ? ~0uLL : ((1uLL << n) - 1uLL);
            std::uint64_t curAll = mask.load(std::memory_order_relaxed);
            std::uint64_t cur = curAll & allowed;
            if (cur == 0uLL) {
                if (curAll != 0uLL)
                    (void)mask.compare_exchange_weak(curAll, curAll & allowed, std::memory_order_relaxed);
                return std::nullopt;
            }
            int idx = -1;
            for (int i = 0; i < n; ++i)
                if (cur & (1uLL << i)) {
                    idx = i;
                    break;
                }
            if (idx < 0) return std::nullopt;
            if (mask.compare_exchange_weak(curAll, curAll & ~(1uLL << idx), std::memory_order_relaxed)) return idx;
        }
    }

    std::optional<int> InputController::ConsumePressedSlot() { return ConsumeBit(m_slots.pressedMask); }
    std::optional<int> InputController::ConsumeReleasedSlot() { return ConsumeBit(m_slots.releasedMask); }

    std::optional<IntegratedMagic::StateExitResult> InputController::ConsumeForceExit() {
        return std::exchange(m_pendingForceExit, std::nullopt);
    }

    std::optional<int> InputController::GetDownSlotForSelection() const {
        const int n = m_slots.ActiveSlots();
        for (int slot = 0; slot < n; ++slot)
            if (Input::detail::SlotComboDown(slot, m_hotkeys, m_keys, m_slots)) return slot;
        return std::nullopt;
    }

    bool InputController::IsSlotHotkeyDown(int slot) const {
        return Input::detail::SlotComboDown(slot, m_hotkeys, m_keys, m_slots);
    }

    bool InputController::IsModifierHeld() {
        return Input::detail::FirstHeldCode(m_modifierKbCodes, m_keys.kbDown) >= 0 ||
               Input::detail::FirstHeldCode(m_modifierGpCodes, m_keys.gpDown) >= 0;
    }

    bool InputController::IsSlotModifierDown(int slot) const {
        if (slot < 0 || slot >= m_slots.ActiveSlots()) return false;
        const auto& hk = m_hotkeys.slots[static_cast<std::size_t>(slot)];
        // On one device: the slot has a gating modifier, all of them are held, and no foreign one is (spec 022, R4).
        const auto deviceDown = [](const Input::Combo& combo, const Input::ModifierCodes& all,
                                   const Input::ModifierCodes& frozenBy, const auto& down) {
            bool anyGating = false;
            for (const int code : combo) {
                if (code < 0 || code >= kMaxCode || std::ranges::find(all, code) == all.end()) continue;
                anyGating = true;
                if (!down[static_cast<std::size_t>(code)].load(std::memory_order_relaxed)) return false;
            }
            return anyGating && Input::detail::FirstHeldCode(frozenBy, down) < 0;
        };
        return deviceDown(hk.kb, m_modifierKbCodes, hk.frozenByKb, m_keys.kbDown) ||
               deviceDown(hk.gp, m_modifierGpCodes, hk.frozenByGp, m_keys.gpDown);
    }

    bool InputController::ConsumeHudToggle() const {
        return g_hudTogglePending.exchange(false, std::memory_order_relaxed);
    }

    std::uint64_t InputController::ResolveQuickBindSlots(bool active, int slotCount) {
        return Input::detail::ResolveQuickBind(m_quickBind, active, m_lastDt, slotCount, m_hotkeys, m_keys, m_slots);
    }

    void InputController::RequestHotkeyCapture() { CaptureState::Get().Request(); }
    void InputController::CancelHotkeyCapture() { CaptureState::Get().Cancel(); }
    int InputController::PollCapturedHotkey() { return CaptureState::Get().Poll(); }

    void InputController::SetCaptureModeActive(bool active) {
        CaptureState::Get().captureActive.store(active, std::memory_order_relaxed);
    }
    bool InputController::IsCaptureModeActive() const {
        return CaptureState::Get().captureActive.load(std::memory_order_relaxed);
    }

    void InputController::InjectCapturedScancode(int scancode) {
        auto& cap = CaptureState::Get();
        if (!cap.captureRequested.load(std::memory_order_relaxed)) return;
        cap.capturedEncoded.store(scancode, std::memory_order_relaxed);
        cap.captureRequested.store(false, std::memory_order_relaxed);
        cap.captureActive.store(false, std::memory_order_relaxed);
    }
    void InputController::InjectCapturedGamepad(int buttonIndex) {
        auto& cap = CaptureState::Get();
        if (!cap.captureRequested.load(std::memory_order_relaxed)) return;
        cap.capturedEncoded.store(-(buttonIndex + 2), std::memory_order_relaxed);
        cap.captureRequested.store(false, std::memory_order_relaxed);
        cap.captureActive.store(false, std::memory_order_relaxed);
    }

    float InputController::CalculateDeltaTime() {
        using clock = std::chrono::steady_clock;
        static clock::time_point last = clock::now();
        const auto now = clock::now();
        float dt = std::chrono::duration<float>(now - last).count();
        last = now;
        if (dt < 0.0f || dt > 0.25f) dt = 0.0f;
        return dt;
    }

    bool InputController::IsInputBlocked() const { return Input::detail::IsInputBlockedByMenus(); }
}