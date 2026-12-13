#pragma once
#include <array>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <span>
#include <string>
#include <vector>

#include "Adapters/Inbound/Observation.h"
#include "PCH.h"
#include "Shared/CastSignals.h"

namespace Application {

    // Turns what the engine observers saw into what the frame path uses (specs/020-auto-attack-rework, data-model §4):
    // drains the ObservationQueue once per frame, closes the late links of the plugin's attack commands, traces every
    // observation, and builds the frame's state-change signals (research R10). It holds only last-frame values of what
    // it polls, never session state.
    class CastSignalTracker {
    public:
        static CastSignalTracker& Get();

        // First in SpellSystemController::OnFrame. `inputBlocked` is the frame's menu block (MenuClosed on 1 -> 0).
        void OnFrame(bool inputBlocked);

        // A signal raised by a hook callback between frames (the caster interrupt); merged into the next frame's list.
        void AddSignal(const IntegratedMagic::CastSignal& signal);

        // The frame's signals, valid until the next OnFrame.
        [[nodiscard]] std::span<const IntegratedMagic::CastSignal> Signals() const noexcept { return _signals; }

        // This frame: the game holds the player (research R11).
        [[nodiscard]] bool IsPlayerHeldByGame() const noexcept { return _heldByGame; }
        // This frame: an equip or draw animation plays (IsEquipping, or the weapon state wants to draw or draws).
        [[nodiscard]] bool IsEquipOrDrawPlaying() const noexcept { return _equipOrDraw; }
        // This frame: the game's own equip runs (research R9): a MagicForceEquip* action accepted since the last plugin
        // press and not yet ended by an equip signal, or an *Equip*.hkx clip of the player active for at most
        // kMaxEquipClipSecs.
        [[nodiscard]] bool IsGameEquipRunning() const noexcept {
            return _forceEquipAction || !_activeEquipClips.empty();
        }

        // A plugin press of a hand: an older MagicForceEquip no longer counts.
        void NotePluginPress() noexcept { _forceEquipAction = false; }

        // Game load or new game: the last-frame values and the pending signals are dropped.
        void OnGameLoad();

    private:
        CastSignalTracker() = default;

        void BuildObservationSignals();
        void PollCasters();
        void PollPlayerState(bool inputBlocked);
        void Push(IntegratedMagic::CastSignalKind kind, bool equip = false,
                  std::optional<IntegratedMagic::Hand> hand = std::nullopt);

        std::vector<IntegratedMagic::Observe::Observation> _observations;
        std::vector<IntegratedMagic::CastSignal> _signals;

        std::mutex _pendingLock;
        std::vector<IntegratedMagic::CastSignal> _pending;

        // Last-frame caster state of each hand (0 = left, 1 = right).
        std::array<std::uint32_t, 2> _lastCasterState{};
        std::array<RE::FormID, 2> _lastCasterSpell{};

        // Last-frame player state, for the edges. Unprimed after a load: the first frame records without signals.
        bool _primed = false;
        int _lastWeaponState = 0;
        bool _lastEquipAnim = false;
        bool _lastHeldByGame = false;
        bool _lastInputBlocked = false;
        bool _lastPaused = false;

        bool _heldByGame = false;
        bool _equipOrDraw = false;
        bool _forceEquipAction = false;
        // The player's *Equip*.hkx clips active now, one entry per generator (Activate adds, Deactivate of the same
        // generator removes). An entry older than kMaxEquipClipSecs expires: the game activates some equip clips in two
        // graphs and deactivates only one, which held the flag on for minutes (in-game run of 2026-12-12).
        struct ActiveEquipClip {
            std::uintptr_t id = 0;
            std::chrono::steady_clock::time_point since{};
            std::string name;
        };
        std::vector<ActiveEquipClip> _activeEquipClips;
        void ExpireEquipClips();
        // Debug trace of the game-equip edges.
        bool _lastGameEquipTraced = false;
    };

}
