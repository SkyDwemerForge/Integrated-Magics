#include "Adapters/Inbound/Observation.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <mutex>
#include <string>
#include <utility>

#include "PCH.h"

// Windows.h maps GetObject to GetObjectW, which hides BGSDefaultObjectManager::GetObject.
#ifdef GetObject
    #undef GetObject
#endif

namespace IntegratedMagic::Observe {
    namespace {
        std::atomic<std::uint64_t> g_frame{0};
        std::atomic<std::uint32_t> g_pollThreadId{0};

        thread_local DeliveryScope* t_activeScope = nullptr;
        std::atomic_bool g_acceptingPlayerObservations{false};

        struct NamedAction {
            RE::DefaultObjectID id;
            std::string_view name;
        };

        constexpr std::array kNamedActions{
            NamedAction{RE::DefaultObjectID::kActionRightAttack, "RightAttack"sv},
            NamedAction{RE::DefaultObjectID::kActionRightRelease, "RightRelease"sv},
            NamedAction{RE::DefaultObjectID::kActionLeftAttack, "LeftAttack"sv},
            NamedAction{RE::DefaultObjectID::kActionLeftRelease, "LeftRelease"sv},
            NamedAction{RE::DefaultObjectID::kActionRightPowerAttack, "RightPowerAttack"sv},
            NamedAction{RE::DefaultObjectID::kActionLeftPowerAttack, "LeftPowerAttack"sv},
            NamedAction{RE::DefaultObjectID::kActionDualAttack, "DualAttack"sv},
        };

        [[maybe_unused]] std::string_view SourceName(const Observation& obs) noexcept {
            switch (obs.source) {
                case ObservationSource::Mod:
                    return "mod"sv;
                case ObservationSource::Real:
                    return "real"sv;
                case ObservationSource::Other:
                default:
                    return obs.kind == ObservationKind::GraphNotify ? "external"sv : "other"sv;
            }
        }

        [[maybe_unused]] std::string_view LinkName(ActionLink link) noexcept {
            switch (link) {
                case ActionLink::InScope:
                    return "in-scope"sv;
                case ActionLink::LinkedLate:
                    return "linked-late"sv;
                case ActionLink::Unlinked:
                default:
                    return "unlinked"sv;
            }
        }

        [[maybe_unused]] std::string_view ActionKindName(ActionKind kind) noexcept {
            switch (kind) {
                case ActionKind::Accepted:
                    return "accepted"sv;
                case ActionKind::Refused:
                    return "refused"sv;
                case ActionKind::None:
                default:
                    return "none"sv;
            }
        }
    }

    // ---- FrameClock ------------------------------------------------------------------------------------------------

    namespace FrameClock {
        void BeginFrame() noexcept {
            g_pollThreadId.store(static_cast<std::uint32_t>(::GetCurrentThreadId()), std::memory_order_relaxed);
            g_frame.fetch_add(1, std::memory_order_relaxed);
        }

        std::uint64_t Frame() noexcept { return g_frame.load(std::memory_order_relaxed); }

        bool IsPollThread() noexcept {
            const auto poll = g_pollThreadId.load(std::memory_order_relaxed);
            return poll != 0 && poll == static_cast<std::uint32_t>(::GetCurrentThreadId());
        }
    }

    // ---- FixedText -------------------------------------------------------------------------------------------------

    void FixedText::Assign(std::string_view text) noexcept {
        const std::size_t n = std::min(text.size(), kCapacity);
        if (n != 0) std::memcpy(chars.data(), text.data(), n);
        length = static_cast<std::uint8_t>(n);
    }

    void FixedText::Assign(const char* text) noexcept {
        if (!text) {
            length = 0;
            return;
        }
        Assign(std::string_view{text, ::strnlen(text, kCapacity)});
    }

    // ---- ObservationQueue ------------------------------------------------------------------------------------------

    struct ObservationQueue::Impl {
        std::mutex mutex;
        std::array<Observation, kCapacity> ring{};
        std::size_t head = 0;  // oldest entry
        std::size_t count = 0;
        std::uint32_t dropped = 0;
    };

    ObservationQueue::Impl& ObservationQueue::State() noexcept {
        static Impl s;
        return s;
    }

    ObservationQueue& ObservationQueue::Get() noexcept {
        static ObservationQueue q;
        return q;
    }

    void ObservationQueue::Push(const Observation& obs) noexcept {
        auto& st = State();
        std::scoped_lock lk(st.mutex);
        if (st.count == kCapacity) {
            st.head = (st.head + 1) % kCapacity;
            --st.count;
            ++st.dropped;
        }
        st.ring[(st.head + st.count) % kCapacity] = obs;
        ++st.count;
    }

    std::uint32_t ObservationQueue::Drain(std::vector<Observation>& out) {
        out.clear();
        if (out.capacity() < kCapacity) out.reserve(kCapacity);

        auto& st = State();
        std::scoped_lock lk(st.mutex);
        for (std::size_t i = 0; i < st.count; ++i) {
            out.push_back(st.ring[(st.head + i) % kCapacity]);
        }
        st.head = 0;
        st.count = 0;
        return std::exchange(st.dropped, 0u);
    }

    void ObservationQueue::SetAcceptingPlayerObservations(bool accept) noexcept {
        g_acceptingPlayerObservations.store(accept, std::memory_order_relaxed);
    }

    bool ObservationQueue::IsAcceptingPlayerObservations() noexcept {
#ifdef MAGIC_DEBUG_LOGGING
        return true;
#else
        return g_acceptingPlayerObservations.load(std::memory_order_relaxed);
#endif
    }

    // ---- DeliveryScope ---------------------------------------------------------------------------------------------

    DeliveryScope::DeliveryScope(std::uint32_t commandId) noexcept : commandId_(commandId) {
        if (t_activeScope) {
            // G3: a delivery inside another delivery is refused by the caller.
            MAGIC_TRACE("cmd={} deliver nested outer={}", commandId, t_activeScope->commandId_);
            return;
        }
        valid_ = true;
        t_activeScope = this;
    }

    DeliveryScope::~DeliveryScope() {
        if (valid_ && t_activeScope == this) t_activeScope = nullptr;
    }

    std::uint32_t DeliveryScope::CurrentCommandId() noexcept { return t_activeScope ? t_activeScope->commandId_ : 0; }

    bool DeliveryScope::IsActive() noexcept { return t_activeScope != nullptr; }

    void DeliveryScope::RecordAction(const ActionResult& result) noexcept {
        auto* scope = t_activeScope;
        if (!scope || scope->actionCount_ >= kMaxActions) return;
        scope->actions_[scope->actionCount_++] = result;
    }

    // ---- Names and trace -------------------------------------------------------------------------------------------

    std::string_view ActionName(const RE::BGSAction* action) noexcept {
        if (!action) return {};

        static std::array<const RE::BGSAction*, kNamedActions.size()> s_cache{};
        auto* dom = RE::BGSDefaultObjectManager::GetSingleton();

        for (std::size_t i = 0; i < kNamedActions.size(); ++i) {
            if (!s_cache[i] && dom) {
                // The default objects are filled when the game data loads; keep looking until they are.
                auto** slot = dom->GetObject<RE::BGSAction>(kNamedActions[i].id);
                s_cache[i] = slot ? *slot : nullptr;
            }
            if (s_cache[i] == action) return kNamedActions[i].name;
        }
        return {};
    }

    void TraceObservation([[maybe_unused]] const Observation& obs) {
#ifdef MAGIC_DEBUG_LOGGING
        const int onPoll = obs.threadIsPoll ? 1 : 0;

        switch (obs.kind) {
            case ObservationKind::Action: {
                const auto& r = obs.action;
                std::string name{ActionName(r.action)};
                if (name.empty()) name = fmt::format("0x{:08X}", r.action ? r.action->GetFormID() : 0u);
                const std::string cmd = obs.commandId != 0 ? std::to_string(obs.commandId) : std::string("-");
                const std::string_view anim = r.animEvent.Empty() ? "-"sv : r.animEvent.View();
                MAGIC_TRACE_AT(obs.frame, "cmd={} action {} -> {} anim={} link={} src={} poll={} tid={}", cmd, name,
                               ActionKindName(r.kind), anim, LinkName(r.link), SourceName(obs), onPoll, obs.threadId);
                break;
            }
            case ObservationKind::GraphNotify: {
                const std::string src = obs.source == ObservationSource::Mod ? fmt::format("mod({})", obs.commandId)
                                                                             : std::string(SourceName(obs));
                MAGIC_TRACE_AT(obs.frame, "notify '{}' -> {} src={} poll={} tid={}", obs.text.View(),
                               obs.accepted ? 1 : 0, src, onPoll, obs.threadId);
                break;
            }
            case ObservationKind::Clip: {
                const std::string src =
                    obs.source == ObservationSource::Mod ? fmt::format(" src=mod({})", obs.commandId) : std::string{};
                MAGIC_TRACE_AT(obs.frame, "clip {} '{}'{} poll={} tid={}",
                               obs.clipPhase == ClipPhase::Activate ? "activate"sv : "deactivate"sv, obs.text.View(),
                               src, onPoll, obs.threadId);
                break;
            }
            case ObservationKind::Annotation:
                MAGIC_TRACE_AT(obs.frame, "anno '{}' dup={} tid={}", obs.text.View(), obs.duplicate ? 1 : 0,
                               obs.threadId);
                break;
        }
#endif
    }

}
