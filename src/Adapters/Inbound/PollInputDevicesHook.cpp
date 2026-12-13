#include "Adapters/Inbound/PollInputDevicesHook.h"

#include "Adapters/Inbound/EngineObservers.h"
#include "Adapters/Inbound/Observation.h"
#include "Adapters/Outbound/SyntheticInput.h"
#include "Application/HudController.h"
#include "Application/InputController.h"
#include "Application/SpellSystemController.h"
#include "HookUtil.hpp"
#include "PCH.h"

namespace IntegratedMagic::Inbound::PollInputDevicesHook {
    namespace {
        struct Impl {
            using Fn = void(RE::BSTEventSource<RE::InputEvent*>*, RE::InputEvent* const*);
            static inline std::uintptr_t func{0};

            static void thunk(RE::BSTEventSource<RE::InputEvent*>* a_dispatcher, RE::InputEvent* const* a_events) {
                if (!a_events) return;

                Observe::FrameClock::BeginFrame();
                Application::InputController::Get().ProcessAndFilter(const_cast<RE::InputEvent**>(a_events));
                const float dt = Application::InputController::Get().GetDeltaTime();
                const bool blocked = Application::InputController::Get().IsInputBlocked();
                Application::SpellSystemController::Get().OnFrame(dt, blocked);
                Application::HudController::Get().OnFrame();
                RE::InputEvent* head = IntegratedMagic::detail::FlushSyntheticInput(*a_events, blocked);
                // Spec 020 (FR-016a): what the delivery just learned reaches the domain in the same frame.
                Application::SpellSystemController::Get().OnDeliveryOutcomes();

                if (func == 0) return;
                RE::InputEvent* const arr[2]{head, nullptr};
                // Actions the real events run are traced as src=real (research R7).
                EngineObservers::RealInputDispatchScope realInput;
                reinterpret_cast<Fn*>(func)(a_dispatcher, arr);
            }
        };
    }

    void Install() {
        Hook::stl::write_call<Impl>(REL::RelocationID(67315, 68617, 0xC519E0), REL::VariantOffset(0x7B, 0x7B, 0x81));
        spdlog::info("[Hooks] PollInputDevicesHook installed");
    }
}