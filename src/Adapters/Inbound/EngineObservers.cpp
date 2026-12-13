#include "Adapters/Inbound/EngineObservers.h"

#include <array>
#include <cstddef>
#include <functional>
#include <mutex>

#include "Adapters/Inbound/Observation.h"
#include "HookUtil.hpp"
#include "PCH.h"

namespace IntegratedMagic::Inbound::EngineObservers {
    namespace {
        using namespace IntegratedMagic::Observe;

        // Depth of player actions running on this thread: a graph event sent while one runs, outside a delivery
        // scope, comes from the player's own input (research R7).
        thread_local int t_playerActionDepth = 0;
        thread_local bool t_realInputDispatch = false;

        [[nodiscard]] Observation MakeObservation(ObservationKind kind) noexcept {
            Observation obs;
            obs.kind = kind;
            obs.frame = FrameClock::Frame();
            obs.threadIsPoll = FrameClock::IsPollThread();
            obs.threadId = static_cast<std::uint32_t>(::GetCurrentThreadId());
            return obs;
        }

        [[nodiscard]] RE::Actor* ActorFromContext(const RE::hkbContext& a_context) noexcept {
            if (!a_context.character) return nullptr;
            // The hkbCharacter lives inside its BShkbAnimationGraph (characterInstance, offset 0xC0), as in
            // SkipEquipAnimation and the bow mod.
            const auto* graph = reinterpret_cast<const RE::BShkbAnimationGraph*>(
                reinterpret_cast<const std::byte*>(a_context.character) - 0xC0);
            return graph->holder;
        }

        // ---- The action the game runs for the player -----------------------------------------------------------
        // Detour on the perform-action function RELOCATION_ID(40551, 41557). The bow mod's scenario 0 (2026-12-10)
        // showed that the player's attack actions do not all go through the TESActionData::Process vfunc, while this
        // function sees every one of them (research R5).
        struct ActionPerformDetour {
            using Fn = bool(RE::TESActionData*);
            static inline Fn* func{nullptr};

            static bool CallOriginal(RE::TESActionData* a_this) { return func ? func(a_this) : false; }

            static bool thunk(RE::TESActionData* a_this) {
                auto const* player = RE::PlayerCharacter::GetSingleton();
                // G5: other actors only pay a pointer compare.
                if (!a_this || !player || a_this->source.get() != player) {
                    return CallOriginal(a_this);
                }

                const bool inScope = DeliveryScope::IsActive();
                const std::uint32_t commandId = inScope ? DeliveryScope::CurrentCommandId() : 0;

                // G4: the game's result is never changed (spec clarification Q1).
                ++t_playerActionDepth;
                const bool ret = CallOriginal(a_this);
                --t_playerActionDepth;

                if (!inScope && !ObservationQueue::IsAcceptingPlayerObservations()) return ret;

                ActionResult result;
                result.kind = ret ? ActionKind::Accepted : ActionKind::Refused;
                result.action = a_this->action;
                if (!a_this->animEvent.empty()) {
                    result.animEvent.Assign(std::string_view{a_this->animEvent.c_str(), a_this->animEvent.size()});
                }
                result.result = static_cast<std::int32_t>(a_this->result);
                result.link = inScope ? ActionLink::InScope : ActionLink::Unlinked;

                if (inScope) DeliveryScope::RecordAction(result);

                Observation obs = MakeObservation(ObservationKind::Action);
                obs.commandId = commandId;
                if (inScope) {
                    obs.source = ObservationSource::Mod;
                } else if (t_realInputDispatch) {
                    obs.source = ObservationSource::Real;
                }
                obs.action = result;
                ObservationQueue::Get().Push(obs);

                return ret;
            }
        };

        // ---- IAnimationGraphManagerHolder::NotifyAnimationGraph (vfunc 0x01 of VTABLE_PlayerCharacter[3]) --------

        struct NotifyAnimationGraphHook {
            using Fn = bool(RE::IAnimationGraphManagerHolder*, const RE::BSFixedString&);
            static inline std::uintptr_t func{0};

            static bool CallOriginal(RE::IAnimationGraphManagerHolder* a_this, const RE::BSFixedString& a_event) {
                return func != 0 ? reinterpret_cast<Fn*>(func)(a_this, a_event) : false;
            }

            static bool thunk(RE::IAnimationGraphManagerHolder* a_this, const RE::BSFixedString& a_event) {
                const bool ret = CallOriginal(a_this, a_event);

                auto* player = RE::PlayerCharacter::GetSingleton();
                if (!player || a_this != static_cast<RE::IAnimationGraphManagerHolder*>(player)) {
                    return ret;
                }
                const bool inScope = DeliveryScope::IsActive();
                if (!inScope && !ObservationQueue::IsAcceptingPlayerObservations()) return ret;

                Observation obs = MakeObservation(ObservationKind::GraphNotify);
                obs.accepted = ret;
                obs.text.Assign(std::string_view{a_event.c_str(), a_event.size()});
                if (inScope) {
                    obs.source = ObservationSource::Mod;
                    obs.commandId = DeliveryScope::CurrentCommandId();
                } else if (t_playerActionDepth > 0) {
                    obs.source = ObservationSource::Real;
                }
                ObservationQueue::Get().Push(obs);

                return ret;
            }
        };

        // ---- hkbClipGenerator Activate (0x04) and Deactivate (0x07); no Update hook (research R8) -------------

        void RecordClip(const RE::hkbClipGenerator* a_clip, ClipPhase a_phase) noexcept {
            const bool inScope = DeliveryScope::IsActive();
            if (!inScope && !ObservationQueue::IsAcceptingPlayerObservations()) return;
            Observation obs = MakeObservation(ObservationKind::Clip);
            if (inScope) {
                obs.source = ObservationSource::Mod;
                obs.commandId = DeliveryScope::CurrentCommandId();
            }
            obs.clipPhase = a_phase;
            obs.clipId = reinterpret_cast<std::uintptr_t>(a_clip);
            obs.text.Assign(a_clip->animationName.c_str());
            ObservationQueue::Get().Push(obs);
        }

        struct ClipActivateHook {
            using Fn = void(RE::hkbClipGenerator*, const RE::hkbContext&);
            static inline std::uintptr_t func{0};

            static void thunk(RE::hkbClipGenerator* a_this, const RE::hkbContext& a_context) {
                if (func != 0) reinterpret_cast<Fn*>(func)(a_this, a_context);

                auto const* player = RE::PlayerCharacter::GetSingleton();
                if (!a_this || !player || ActorFromContext(a_context) != player) return;
                RecordClip(a_this, ClipPhase::Activate);
            }
        };

        struct ClipDeactivateHook {
            using Fn = void(RE::hkbClipGenerator*, const RE::hkbContext&);
            static inline std::uintptr_t func{0};

            static void thunk(RE::hkbClipGenerator* a_this, const RE::hkbContext& a_context) {
                if (auto const* player = RE::PlayerCharacter::GetSingleton();
                    a_this && player && ActorFromContext(a_context) == player) {
                    RecordClip(a_this, ClipPhase::Deactivate);
                }

                if (func != 0) reinterpret_cast<Fn*>(func)(a_this, a_context);
            }
        };

        // ---- Annotation de-duplication -------------------------------------------------------------------------

        struct RecentAnnotations {
            struct Entry {
                std::uint64_t frame = 0;
                std::size_t hash = 0;
            };

            std::mutex mutex;
            std::array<Entry, 16> entries{};
            std::size_t next = 0;

            // True when the tag was already recorded in this frame; records it otherwise.
            bool SeenThisFrame(std::uint64_t frame, std::size_t hash) noexcept {
                std::scoped_lock lk(mutex);
                for (const auto& e : entries) {
                    if (e.frame == frame && e.hash == hash) return true;
                }
                entries[next] = {frame, hash};
                next = (next + 1) % entries.size();
                return false;
            }
        };

        RecentAnnotations& GetRecentAnnotations() noexcept {
            static RecentAnnotations s;
            return s;
        }
    }

    void RecordAnnotation(std::string_view tag) noexcept {
        if (!ObservationQueue::IsAcceptingPlayerObservations()) return;
        Observation obs = MakeObservation(ObservationKind::Annotation);
        obs.text.Assign(tag);
        obs.duplicate = GetRecentAnnotations().SeenThisFrame(obs.frame, std::hash<std::string_view>{}(tag));
        ObservationQueue::Get().Push(obs);
    }

    RealInputDispatchScope::RealInputDispatchScope() noexcept : outer_(!t_realInputDispatch) {
        t_realInputDispatch = true;
    }

    RealInputDispatchScope::~RealInputDispatchScope() {
        if (outer_) t_realInputDispatch = false;
    }

    void Install() {
        // Fails the load if the Address Library lacks the id, like every detour (spec, Assumptions).
        Hook::stl::write_detour<ActionPerformDetour>(RELOCATION_ID(40551, 41557));

        // VTABLE_PlayerCharacter[3] = IAnimationGraphManagerHolder (as in SkipEquipAnimation and the bow mod).
        REL::Relocation<std::uintptr_t> holderVtbl{RE::VTABLE_PlayerCharacter[3]};
        NotifyAnimationGraphHook::func = holderVtbl.write_vfunc(0x01, NotifyAnimationGraphHook::thunk);

        REL::Relocation<std::uintptr_t> clipVtbl{RE::VTABLE_hkbClipGenerator[0]};
        ClipActivateHook::func = clipVtbl.write_vfunc(0x04, ClipActivateHook::thunk);
        ClipDeactivateHook::func = clipVtbl.write_vfunc(0x07, ClipDeactivateHook::thunk);

        spdlog::info("[Hooks] EngineObservers installed action={} graph={} clip={}",
                     ActionPerformDetour::func != nullptr, NotifyAnimationGraphHook::func != 0,
                     ClipActivateHook::func != 0 && ClipDeactivateHook::func != 0);
    }

}
