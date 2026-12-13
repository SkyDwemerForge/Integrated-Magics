#pragma once
#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

#include "PCH.h"

// What the game did with the plugin's attack inputs, as seen by the engine observers
// (specs/020-auto-attack-rework/data-model.md §3). Observers may run on any thread: they only push into the
// ObservationQueue, which the frame path drains once per frame (contracts/attack-pipeline.md, G6).
namespace IntegratedMagic::Observe {

    // One tick per input poll (PollInputDevicesHook). The game runs each frame's work on one of a pool of threads that
    // changes from frame to frame, so "poll thread" means the thread that ran the current frame's poll.
    namespace FrameClock {
        void BeginFrame() noexcept;
        [[nodiscard]] std::uint64_t Frame() noexcept;
        [[nodiscard]] bool IsPollThread() noexcept;
    }

    // Fixed-size copy of a game string, so pushing an observation never allocates.
    struct FixedText {
        static constexpr std::size_t kCapacity = 64;

        std::array<char, kCapacity> chars{};
        std::uint8_t length = 0;

        void Assign(const char* text) noexcept;
        void Assign(std::string_view text) noexcept;
        [[nodiscard]] std::string_view View() const noexcept { return {chars.data(), length}; }
        [[nodiscard]] bool Empty() const noexcept { return length == 0; }
    };

    enum class ObservationKind : std::uint8_t { Action, GraphNotify, Clip, Annotation };

    // Action: mod | real | other. GraphNotify: mod(<id>) | real | external.
    enum class ObservationSource : std::uint8_t { Mod, Real, Other };

    enum class ActionKind : std::uint8_t { None, Refused, Accepted };

    enum class ActionLink : std::uint8_t { InScope, LinkedLate, Unlinked };

    enum class ClipPhase : std::uint8_t { Activate, Deactivate };

    struct ActionResult {
        ActionKind kind = ActionKind::None;
        // The BGSAction the game ran (perform-action detour); named by ActionName.
        const RE::BGSAction* action = nullptr;
        FixedText animEvent;
        std::int32_t result = 0;
        // Unlinked is never assigned to a command, only written to the trace.
        ActionLink link = ActionLink::Unlinked;
    };

    struct Observation {
        ObservationKind kind = ObservationKind::Action;
        std::uint64_t frame = 0;
        // Win32 id of the thread that recorded it, and whether it ran this frame's input poll (trace only).
        std::uint32_t threadId = 0;
        bool threadIsPoll = false;

        // Action: the command in scope (0 if Unlinked). GraphNotify and Clip: the command in scope for source Mod.
        std::uint32_t commandId = 0;
        ObservationSource source = ObservationSource::Other;

        // Action
        ActionResult action;

        // GraphNotify
        bool accepted = false;

        // Clip: the phase, and the generator's address (identity only, never dereferenced). Each player graph has its
        // own generator for the same animation name.
        ClipPhase clipPhase = ClipPhase::Activate;
        std::uintptr_t clipId = 0;

        // Annotation: the same tag was already recorded in this frame.
        bool duplicate = false;

        // GraphNotify: event. Clip: animationName. Annotation: tag.
        FixedText text;
    };

    class ObservationQueue {
    public:
        static constexpr std::size_t kCapacity = 256;

        static ObservationQueue& Get() noexcept;

        // Fixed capacity: when full, the oldest entry is dropped and counted.
        void Push(const Observation& obs) noexcept;

        // Moves every pending observation into out (cleared first) and returns how many were dropped since the last
        // drain; the dropped counter goes back to zero.
        std::uint32_t Drain(std::vector<Observation>& out);

        // Release build filter (research R13): the observers record the player's observations only while the frame
        // path needs them. The debug build always records, for the trace.
        static void SetAcceptingPlayerObservations(bool accept) noexcept;
        [[nodiscard]] static bool IsAcceptingPlayerObservations() noexcept;

    private:
        ObservationQueue() = default;

        struct Impl;
        static Impl& State() noexcept;
    };

    // Open while the plugin hands one command to the attack/block handler (contracts/attack-pipeline.md, G3). Scopes
    // do not nest: a scope opened inside another is invalid and leaves the outer one in place.
    class DeliveryScope {
    public:
        static constexpr std::size_t kMaxActions = 4;

        explicit DeliveryScope(std::uint32_t commandId) noexcept;
        ~DeliveryScope();

        DeliveryScope(const DeliveryScope&) = delete;
        DeliveryScope& operator=(const DeliveryScope&) = delete;

        [[nodiscard]] bool Valid() const noexcept { return valid_; }

        // Actions the game ran for the player inside this scope, in order (they run synchronously inside
        // ProcessButton, research R5).
        [[nodiscard]] std::size_t ActionCount() const noexcept { return actionCount_; }
        [[nodiscard]] const ActionResult& Action(std::size_t i) const noexcept { return actions_[i]; }

        [[nodiscard]] static std::uint32_t CurrentCommandId() noexcept;
        [[nodiscard]] static bool IsActive() noexcept;
        // Called by the action observer for an action seen inside the active scope.
        static void RecordAction(const ActionResult& result) noexcept;

    private:
        bool valid_ = false;
        std::uint32_t commandId_ = 0;
        std::array<ActionResult, kMaxActions> actions_{};
        std::size_t actionCount_ = 0;
    };

    // Name used in the trace and to match actions to commands: RightAttack, RightRelease, LeftAttack, LeftRelease,
    // RightPowerAttack, LeftPowerAttack, DualAttack, or empty for any other action.
    [[nodiscard]] std::string_view ActionName(const RE::BGSAction* action) noexcept;

    // Writes one observation in the format of contracts/debug-trace.md. Does nothing in the release build.
    void TraceObservation(const Observation& obs);

}

#ifdef MAGIC_DEBUG_LOGGING
    // [Trace] line stamped with the current frame (contracts/debug-trace.md).
    #define MAGIC_TRACE(fmtStr, ...)            \
        MAGIC_DEBUG_LOG("[Trace] f={} " fmtStr, \
                        ::IntegratedMagic::Observe::FrameClock::Frame() __VA_OPT__(, ) __VA_ARGS__)
    // [Trace] line stamped with the frame an observation was recorded in.
    #define MAGIC_TRACE_AT(frame, fmtStr, ...) \
        MAGIC_DEBUG_LOG("[Trace] f={} " fmtStr, (frame)__VA_OPT__(, ) __VA_ARGS__)
#else
    #define MAGIC_TRACE(...) ((void)0)
    #define MAGIC_TRACE_AT(...) ((void)0)
#endif
