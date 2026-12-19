#pragma once
#include <optional>
#include <string>

#include "Persistence/PresetDB.h"
#include "Shared/StanceType.h"

namespace Application {

    // Applies presets on the frame path (spec 022, research R9, data-model §8). Main thread only: OnFrame runs in
    // SpellSystemController::OnFrame, RequestApply / TakeLastResult in the menu (Present, same thread).
    // It reads no file: the menu loads the preset on the Import click, auto-switch copies it from PresetDB's index.
    class PresetController {
    public:
        enum class ApplyMode : std::uint8_t {
            Full,      // everything, the styles.ini text included (menu import)
            Gameplay,  // everything but styles.ini (auto-switch)
        };

        struct Result {
            std::string name;
            bool ok{false};
            int skipped{0};  // forms whose stable key did not resolve
        };

        static PresetController& Get();

        // Queues `data`; a later request replaces one not applied yet. `manual` = the player's import: an active slot
        // is ended first (its gear restored), then the preset applies.
        void RequestApply(IntegratedMagic::PresetData data, ApplyMode mode, bool manual);
        [[nodiscard]] bool HasPending() const { return _pending.has_value(); }
        // The result of the last manual apply, once.
        [[nodiscard]] std::optional<Result> TakeLastResult();

        // After ConsumeInputExitRequests, before DispatchSlotEvents.
        void OnFrame(float dt);
        // Game load and new game: drops the pending request and the last stance.
        void Reset();

    private:
        PresetController() = default;

        struct Pending {
            IntegratedMagic::PresetData data;
            ApplyMode mode{ApplyMode::Full};
            bool manual{false};
            bool exitRequested{false};
        };

        void Apply(const Pending& p);
        void SampleStance(float dt);

        std::optional<Pending> _pending;
        std::optional<Result> _lastResult;
        float _sampleSecs{0.0f};
        IntegratedMagic::StanceCondition _lastStance{IntegratedMagic::StanceCondition::Fist};
        bool _stanceKnown{false};
    };
}
