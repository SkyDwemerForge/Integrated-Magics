#include "Adapters/Outbound/SyntheticInput.h"

#include <mutex>
#include <vector>

#include "PCH.h"
#include "Shared/Hand.h"

namespace IntegratedMagic::detail {
    // Game strings are built on first use, never at DLL load. A BSFixedString built during static initialization
    // resolves a game address before CommonLib's REL::Module instance is constructed, and in Debug builds that
    // construction then wipes the module base, so every later hook address is wrong (spec 010, research R7).
    const RE::BSFixedString& RightAttackEvent() {
        static const RE::BSFixedString name{"Right Attack/Block"};
        return name;
    }

    const RE::BSFixedString& LeftAttackEvent() {
        static const RE::BSFixedString name{"Left Attack/Block"};
        return name;
    }

    namespace {
        const RE::BSFixedString& ShoutUserEvent() {
            static const RE::BSFixedString name{"Shout"};
            return name;
        }
    }

    enum class DirectKind : std::uint8_t { Attack, Shout };

    // One entry of the ordered direct-action queue: an attack command, or a shout input (spec 020, research R1).
    struct DirectAction {
        DirectKind kind;
        AttackDelivery::AttackCommand attack;  // Attack only
        float value = 0.0f;                    // Shout only
        float heldSecs = 0.0f;                 // Shout only
    };

    struct DirectState {
        std::mutex mutex;
        std::vector<DirectAction> pending;
    };

    static DirectState& GetDirect() {
        static DirectState s;
        return s;
    }

    // The shout input's reusable event (spec 020, research R3, FR-012): created once, never freed (the game never
    // owns it).
    static RE::ButtonEvent* ShoutEvent() {
        static RE::ButtonEvent* s_event = nullptr;
        if (!s_event) {
            s_event = RE::ButtonEvent::Create(RE::INPUT_DEVICE::kKeyboard, ShoutUserEvent(), 0, 0.0f, 0.0f);
            if (!s_event) return nullptr;
            MAGIC_TRACE("input event created for=shout");
        }
        s_event->next = nullptr;
        return s_event;
    }

    static void FireShoutDirect(float value, float heldSecs) {
        auto* pc = RE::PlayerControls::GetSingleton();
        if (!pc || !pc->shoutHandler) return;
        if (!pc->shoutHandler->IsInputEventHandlingEnabled()) {
            MAGIC_DEBUG_LOG(
                "[SyntheticInput] FireShoutDirect: blocked - IsInputEventHandlingEnabled=false (value={:.2f})", value);
            return;
        }

        auto* ev = ShoutEvent();
        if (!ev) return;
        ev->GetRuntimeData().value = value;
        ev->GetRuntimeData().heldDownSecs = heldSecs;

        const bool canProcess = pc->shoutHandler->CanProcess(ev);
        if (value == 0.0f) {
            auto* player = RE::PlayerCharacter::GetSingleton();
            [[maybe_unused]] const RE::FormID selPower = (player && player->GetActorRuntimeData().selectedPower)
                                                             ? player->GetActorRuntimeData().selectedPower->GetFormID()
                                                             : 0u;
            MAGIC_DEBUG_LOG(
                "[SyntheticInput] FireShoutDirect: stopShout held={:.3f} canProcess={} selectedPower={:#010x}",
                heldSecs, canProcess, selPower);
        }
        if (canProcess) pc->shoutHandler->ProcessButton(ev, &pc->data);
    }

    void DispatchAttack(Hand hand, float value, float heldSecs, AttackDelivery::AttackOrigin origin) {
        DirectAction entry{DirectKind::Attack, AttackDelivery::MakeCommand(hand, value, heldSecs, origin)};
        auto& st = GetDirect();
        std::scoped_lock lk(st.mutex);
        st.pending.push_back(entry);
    }

    void DispatchShout(float value, float heldSecs) {
        DirectAction entry{DirectKind::Shout, {}, value, heldSecs};
        auto& st = GetDirect();
        std::scoped_lock lk(st.mutex);
        st.pending.push_back(entry);
    }

    struct StreamState {
        std::mutex mutex;
        std::vector<RE::ButtonEvent*> pending;
    };

    static StreamState& GetStream() {
        static StreamState s;
        return s;
    }

    void EnqueueRetainedEvent(RE::INPUT_DEVICE dev, std::uint32_t idCode, const RE::BSFixedString& userEvent,
                              float value, float heldSecs) {
        auto* ev = RE::ButtonEvent::Create(dev, userEvent, idCode, value, heldSecs);
        if (!ev) return;
        auto& st = GetStream();
        std::scoped_lock lk(st.mutex);
        st.pending.push_back(ev);
    }

    static RE::InputEvent* DrainStream(RE::InputEvent* head) {
        std::vector<RE::ButtonEvent*> local;
        {
            auto& st = GetStream();
            std::scoped_lock lk(st.mutex);
            local.swap(st.pending);
        }
        if (local.empty()) return head;

        RE::InputEvent* synthHead = nullptr;
        RE::InputEvent* synthTail = nullptr;
        for (auto* ev : local) {
            if (!ev) continue;
            ev->next = nullptr;
            if (!synthHead)
                synthHead = synthTail = ev;
            else {
                synthTail->next = ev;
                synthTail = ev;
            }
        }
        if (!synthHead) return head;
        if (head) synthTail->next = head;
        return synthHead;
    }

    void DropQueuedAttacks() {
        auto& st = GetDirect();
        std::scoped_lock lk(st.mutex);
        [[maybe_unused]] const auto before = st.pending.size();
        std::erase_if(st.pending, [](const DirectAction& a) {
            return a.kind == DirectKind::Attack && a.attack.phase != AttackDelivery::AttackPhase::Release;
        });
        MAGIC_DEBUG_LOG("[SyntheticInput] load: {} queued attack press(es) dropped, {} entr(ies) kept",
                        before - st.pending.size(), st.pending.size());
    }

    RE::InputEvent* FlushSyntheticInput(RE::InputEvent* head, bool menuBlocked) {
        std::vector<DirectAction> direct;
        {
            auto& st = GetDirect();
            std::scoped_lock lk(st.mutex);
            direct.swap(st.pending);
        }
        // Attack and shout inputs reach the game in enqueue order, as before spec 020 (research R1).
        AttackDelivery::BeginDelivery(menuBlocked);
        for (auto& a : direct) {
            switch (a.kind) {
                using enum DirectKind;
                case Attack:
                    AttackDelivery::Deliver(a.attack);
                    break;
                case Shout:
                    FireShoutDirect(a.value, a.heldSecs);
                    break;
            }
        }

        return DrainStream(head);
    }
}