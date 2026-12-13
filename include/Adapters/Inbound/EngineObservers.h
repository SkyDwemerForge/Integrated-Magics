#pragma once
#include <string_view>

#include "PCH.h"

// Engine observers of the plugin's attack inputs (specs/020-auto-attack-rework, research R5, R7, R8):
//   the perform-action function       (the action the game ran for the player)
//   NotifyAnimationGraph              (events sent to the player's graph)
//   hkbClipGenerator Activate/Deactivate (clips that started and ended)
//   annotations, from the existing BSAnimationGraphEvent hook (AnimEventAdapter)
// Every hook calls the previous function in the chain with the same arguments and returns its result, with no
// exception (contracts/attack-pipeline.md, G4). Observers only push into the ObservationQueue.
namespace IntegratedMagic::Inbound::EngineObservers {

    // Installs the four hooks; the log line says whether each slot held a function before the write.
    void Install();

    // Records an annotation of the player's graph; duplicate when the same tag was already recorded this frame.
    void RecordAnnotation(std::string_view tag) noexcept;

    // Open while the input poll hands the frame's real input events to the game, so actions they run are traced as
    // src=real.
    class RealInputDispatchScope {
    public:
        RealInputDispatchScope() noexcept;
        ~RealInputDispatchScope();

        RealInputDispatchScope(const RealInputDispatchScope&) = delete;
        RealInputDispatchScope& operator=(const RealInputDispatchScope&) = delete;

    private:
        bool outer_ = false;
    };

}
