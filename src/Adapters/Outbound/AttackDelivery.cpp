#include "Adapters/Outbound/AttackDelivery.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <optional>
#include <vector>

#include "Adapters/Outbound/SyntheticInput.h"
#include "PCH.h"

namespace IntegratedMagic::AttackDelivery {
    namespace {
        using namespace IntegratedMagic::Observe;

        struct Record {
            AttackCommand cmd;
            bool waiting = false;
        };

        constexpr std::size_t kRemembered = 32;

        // A release with no held time reads as neither down nor up (research R3).
        constexpr float kMinReleaseHeldSecs = 0.001f;

        // A run of held repeats of one hand: only its first and last repeat are traced (tasks T008).
        struct HoldRun {
            bool active = false;
            std::uint32_t frames = 0;
            AttackCommand last;
        };

        struct HandState {
            // The hand's reusable event (research R3), created on first use, never freed: the game never owns it.
            RE::ButtonEvent* event = nullptr;
            // A delivered press with no delivered release since: the plugin holds this hand's button.
            bool held = false;
            // The latest delivered held repeat while held: an attack the game starts on a held repeat links to it
            // (research R5, revised).
            std::optional<AttackCommand> lastHold;
            HoldRun run;
            // The owed release (research R6): at most one; delivered first, on the first poll every check passes.
            bool owed = false;
            AttackCommand owedCmd;
            std::uint64_t owedSince = 0;
            // Why the owed release was last refused: the hand's other commands end with this reason meanwhile.
            NotDeliveredReason owedRefusal = NotDeliveredReason::None;
        };

        struct DeliveryState {
            std::array<Record, kRemembered> records{};
            std::size_t next = 0;
            std::array<HandState, 2> hands{};
            std::vector<AttackOutcome> outcomes;
            bool menuBlocked = false;
        };

        DeliveryState& State() noexcept {
            static DeliveryState s;
            return s;
        }

        HandState& HandFor(Hand hand) noexcept { return State().hands[hand == Hand::Left ? 0 : 1]; }

        void Remember(const AttackCommand& cmd, bool waiting) noexcept {
            auto& st = State();
            st.records[st.next] = Record{cmd, waiting};
            st.next = (st.next + 1) % kRemembered;
        }

        enum class ActionClass : std::uint8_t { Other, Attack, Release, Dual };

        struct ClassifiedAction {
            ActionClass cls = ActionClass::Other;
            Hand hand = Hand::Right;
        };

        ClassifiedAction Classify(std::string_view name) noexcept {
            using enum ActionClass;
            if (name == "RightAttack" || name == "RightPowerAttack") return {Attack, Hand::Right};
            if (name == "LeftAttack" || name == "LeftPowerAttack") return {Attack, Hand::Left};
            if (name == "RightRelease") return {Release, Hand::Right};
            if (name == "LeftRelease") return {Release, Hand::Left};
            if (name == "DualAttack") return {Dual, Hand::Right};
            return {};
        }

        // Research R5 (revised): a press or a held repeat expects the hand's attack or power attack, or a dual attack;
        // a release expects the hand's release.
        bool Expects(const AttackCommand& cmd, ClassifiedAction a) noexcept {
            if (cmd.phase == AttackPhase::Release) return a.cls == ActionClass::Release && a.hand == cmd.hand;
            return a.cls == ActionClass::Dual || (a.cls == ActionClass::Attack && a.hand == cmd.hand);
        }

        OutcomeAction ToOutcome(ActionKind kind) noexcept {
            switch (kind) {
                case ActionKind::Accepted:
                    return OutcomeAction::Accepted;
                case ActionKind::Refused:
                    return OutcomeAction::Refused;
                case ActionKind::None:
                default:
                    return OutcomeAction::None;
            }
        }

        void AddOutcome(const AttackCommand& cmd, OutcomeAction action, bool expected) {
            AttackOutcome o;
            o.commandId = cmd.id;
            o.frame = cmd.frame;
            o.hand = cmd.hand;
            o.phase = cmd.phase;
            o.reason = cmd.delivery.reason;
            o.delivery = ClassOf(cmd.delivery.reason);
            o.action = action;
            o.expectedAction = expected;
            State().outcomes.push_back(o);
        }

        [[maybe_unused]] std::string_view ActionKindText(ActionKind kind) noexcept {
            switch (kind) {
                case ActionKind::Accepted:
                    return "accepted";
                case ActionKind::Refused:
                    return "refused";
                case ActionKind::None:
                default:
                    return "none";
            }
        }

        void TraceDeliver([[maybe_unused]] const AttackCommand& cmd, [[maybe_unused]] std::string_view phaseText) {
            MAGIC_TRACE_AT(cmd.frame, "cmd={} deliver hand={} phase={} origin={} result={} reason={}", cmd.id,
                           HandName(cmd.hand), phaseText, OriginName(cmd.origin),
                           cmd.delivery.delivered ? "delivered" : "not-delivered", ReasonName(cmd.delivery.reason));
        }

        // Ends the hand's run of held repeats, tracing its last repeat.
        void CloseHoldRun(HoldRun& run) {
            if (!run.active) return;
#ifdef MAGIC_DEBUG_LOGGING
            if (run.frames > 1) TraceDeliver(run.last, fmt::format("Hold last n={}", run.frames));
#endif
            run = {};
        }

        // The hand's reusable event (research R3, FR-012): created once, then only its value and held time change.
        RE::ButtonEvent* EventFor(Hand hand) {
            auto& hs = HandFor(hand);
            if (!hs.event) {
                const bool left = hand == Hand::Left;
                hs.event = RE::ButtonEvent::Create(
                    RE::INPUT_DEVICE::kMouse, left ? detail::LeftAttackEvent() : detail::RightAttackEvent(),
                    left ? detail::kLeftAttackMouseId : detail::kRightAttackMouseId, 0.0f, 0.0f);
                if (!hs.event) return nullptr;
                MAGIC_TRACE("input event created for={}", HandName(hand));
            }
            hs.event->next = nullptr;
            return hs.event;
        }

        // The checks of research R2, in order (contract G2); the first failure is the reason.
        NotDeliveredReason Check(RE::PlayerControls* controls) {
            if (!controls || !controls->attackBlockHandler || !RE::PlayerCharacter::GetSingleton())
                return NotDeliveredReason::HandlerUnavailable;
            if (!controls->attackBlockHandler->IsInputEventHandlingEnabled())
                return NotDeliveredReason::HandlerDisabled;
            const auto* controlMap = RE::ControlMap::GetSingleton();
            if (!controlMap || !controlMap->IsFightingControlsEnabled()) return NotDeliveredReason::FightingDisabled;
            if (State().menuBlocked) return NotDeliveredReason::Menu;
            if (auto* ui = RE::UI::GetSingleton(); ui && ui->GameIsPaused()) return NotDeliveredReason::Paused;
            return NotDeliveredReason::None;
        }

        // Checks, then ProcessButton inside a DeliveryScope (G3). On delivery, takes the expected action the game ran
        // inside it, if any (releases may; a press of a hand holding a spell runs its action later, research R5).
        NotDeliveredReason HandToGame(AttackCommand& cmd, std::size_t& actionsInScope) {
            auto* controls = RE::PlayerControls::GetSingleton();
            if (const auto reason = Check(controls); reason != NotDeliveredReason::None) return reason;

            auto* ev = EventFor(cmd.hand);
            if (!ev) return NotDeliveredReason::HandlerUnavailable;
            auto& data = ev->GetRuntimeData();
            data.value = cmd.value;
            switch (cmd.phase) {
                case AttackPhase::Press:
                    data.heldDownSecs = 0.0f;
                    break;
                case AttackPhase::Release:
                    data.heldDownSecs = std::max(cmd.heldSecs, kMinReleaseHeldSecs);
                    break;
                case AttackPhase::Hold:
                default:
                    data.heldDownSecs = cmd.heldSecs;
                    break;
            }
            if (!controls->attackBlockHandler->CanProcess(ev)) return NotDeliveredReason::CannotProcess;

            DeliveryScope scope(cmd.id);
            if (!scope.Valid()) return NotDeliveredReason::CannotProcess;  // G3: never nested

            controls->attackBlockHandler->ProcessButton(ev, &controls->data);
            actionsInScope = scope.ActionCount();
            for (std::size_t i = 0; i < scope.ActionCount(); ++i) {
                const auto& r = scope.Action(i);
                if (Expects(cmd, Classify(ActionName(r.action)))) {
                    cmd.action = r;
                    cmd.action.link = ActionLink::InScope;
                    break;
                }
            }
            return NotDeliveredReason::None;
        }

        // What a delivered command changes in the hand's held state.
        void NoteDelivered(HandState& hs, const AttackCommand& cmd) {
            switch (cmd.phase) {
                case AttackPhase::Press:
                    hs.held = true;
                    hs.lastHold.reset();
                    break;
                case AttackPhase::Release:
                    hs.held = false;
                    hs.lastHold.reset();
                    break;
                case AttackPhase::Hold:
                    if (hs.held) hs.lastHold = cmd;
                    break;
            }
        }

        // Links an unlinked player action to a delivered command (research R5, revised).
        void LinkLate(const Observation& obs, ClassifiedAction a, [[maybe_unused]] std::string_view name) {
            auto& st = State();

            const auto link = [&](AttackCommand& cmd) {
                cmd.action = obs.action;
                cmd.action.link = ActionLink::LinkedLate;
                MAGIC_TRACE("cmd={} linked {} -> {} late phase={}", cmd.id, name, ActionKindText(cmd.action.kind),
                            PhaseName(cmd.phase));
                if (cmd.phase != AttackPhase::Release) AddOutcome(cmd, ToOutcome(cmd.action.kind), true);
            };
            const auto inWindow = [&](const AttackCommand& cmd) {
                return obs.frame >= cmd.frame && obs.frame <= cmd.frame + 1;
            };

            if (a.cls == ActionClass::Dual) {
                // A dual attack answers every waiting press of its window, both hands (Q0.2 to confirm).
                bool any = false;
                for (auto& r : st.records) {
                    if (!r.waiting || r.cmd.phase != AttackPhase::Press || !inWindow(r.cmd)) continue;
                    r.waiting = false;
                    link(r.cmd);
                    any = true;
                }
                if (any) return;
            } else {
                // The most recent waiting command expecting this action.
                Record* best = nullptr;
                for (auto& r : st.records) {
                    if (!r.waiting || !Expects(r.cmd, a) || !inWindow(r.cmd)) continue;
                    if (!best || r.cmd.id > best->cmd.id) best = &r;
                }
                if (best) {
                    best->waiting = false;
                    link(best->cmd);
                    return;
                }
                if (a.cls != ActionClass::Attack) return;
            }

            // No press waits: an attack the game started on a held repeat of a hand the plugin holds.
            for (const Hand hand : {Hand::Left, Hand::Right}) {
                if (a.cls == ActionClass::Attack && a.hand != hand) continue;
                auto& hs = HandFor(hand);
                if (!hs.held || !hs.lastHold || obs.frame > hs.lastHold->frame + 1) continue;
                AttackCommand cmd = *hs.lastHold;
                link(cmd);
            }
        }
    }

    AttackCommand MakeCommand(Hand hand, float value, float heldSecs, AttackOrigin origin) noexcept {
        static std::atomic<std::uint32_t> s_next{0};
        std::uint32_t id = s_next.fetch_add(1, std::memory_order_relaxed) + 1;
        if (id == 0) id = s_next.fetch_add(1, std::memory_order_relaxed) + 1;

        AttackCommand cmd;
        cmd.id = id;
        cmd.hand = hand;
        cmd.origin = origin;
        cmd.value = value;
        cmd.heldSecs = heldSecs;
        if (value == 0.0f) {
            cmd.phase = AttackPhase::Release;
        } else if (heldSecs <= 0.0f && origin != AttackOrigin::Hold) {
            // A held repeat stays a Hold even with no time added (a frame with dt = 0).
            cmd.phase = AttackPhase::Press;
        } else {
            cmd.phase = AttackPhase::Hold;
        }
        cmd.enqueuedFrame = FrameClock::Frame();
        return cmd;
    }

    void BeginDelivery(bool menuBlocked) {
        auto& st = State();
        st.menuBlocked = menuBlocked;
        if (st.outcomes.capacity() < kRemembered) st.outcomes.reserve(kRemembered);

        // A run ends at the first poll with no held repeat for its hand.
        const std::uint64_t now = FrameClock::Frame();
        for (auto& hs : st.hands) {
            if (hs.run.active && hs.run.last.frame + 1 < now) CloseHoldRun(hs.run);
        }

        // Owed releases first (research R6), with a new id and origin Exit.
        for (const Hand hand : {Hand::Left, Hand::Right}) {
            auto& hs = HandFor(hand);
            if (!hs.owed) continue;

            AttackCommand cmd = MakeCommand(hand, 0.0f, hs.owedCmd.heldSecs, AttackOrigin::Exit);
            cmd.frame = now;
            std::size_t inScope = 0;
            const auto reason = HandToGame(cmd, inScope);
            if (reason != NotDeliveredReason::None) {
                hs.owedRefusal = reason;
                continue;
            }
            cmd.delivery.delivered = true;
            MAGIC_TRACE("cmd={} owed-release delivered hand={} after={}", cmd.id, HandName(hand), now - hs.owedSince);
            hs.owed = false;
            hs.owedRefusal = NotDeliveredReason::None;
            NoteDelivered(hs, cmd);
            Remember(cmd, cmd.action.link != ActionLink::InScope);
        }
    }

    bool Deliver(AttackCommand& cmd) {
        cmd.frame = FrameClock::Frame();
        cmd.delivery = {};
        cmd.action = {};

        auto& hs = HandFor(cmd.hand);
        // A press or a release of the hand ends its run of held repeats (the repeat before it is the last one).
        if (cmd.phase != AttackPhase::Hold) CloseHoldRun(hs.run);

        // While the hand's owed release is refused, nothing else of that hand reaches the game (research R6).
        std::size_t actionsInScope = 0;
        const NotDeliveredReason reason = hs.owed ? hs.owedRefusal : HandToGame(cmd, actionsInScope);
        cmd.delivery.reason = reason;
        cmd.delivery.delivered = reason == NotDeliveredReason::None;
        if (cmd.delivery.delivered) NoteDelivered(hs, cmd);

        const bool inScope = cmd.action.link == ActionLink::InScope;

        if (cmd.phase == AttackPhase::Hold) {
            const bool first = !hs.run.active;
            if (first) {
                hs.run.active = true;
                hs.run.frames = 0;
                TraceDeliver(cmd, "Hold first");
            } else if (!cmd.delivery.delivered || actionsInScope > 0) {
                TraceDeliver(cmd, "Hold");
            }
            ++hs.run.frames;
            hs.run.last = cmd;
            if (!cmd.delivery.delivered) {
                AddOutcome(cmd, OutcomeAction::None, false);
            } else if (inScope) {
                AddOutcome(cmd, ToOutcome(cmd.action.kind), true);
            }
            return cmd.delivery.delivered;
        }

        TraceDeliver(cmd, PhaseName(cmd.phase));

        if (!cmd.delivery.delivered) {
            if (cmd.phase == AttackPhase::Press) {
                AddOutcome(cmd, OutcomeAction::None, false);
            } else if (!hs.owed) {
                // A release is never dropped: it is owed until a poll lets it through (Constitution III, G8).
                hs.owed = true;
                hs.owedCmd = cmd;
                hs.owedSince = cmd.frame;
                hs.owedRefusal = reason;
                MAGIC_TRACE("cmd={} owed hand={} reason={}", cmd.id, HandName(cmd.hand), ReasonName(reason));
            }
            return false;
        }

        if (inScope && cmd.phase == AttackPhase::Press) AddOutcome(cmd, ToOutcome(cmd.action.kind), true);
        // A delivered press or release whose action has not run yet keeps its window open until the end of the next
        // frame (linked-late).
        Remember(cmd, !inScope);
        return true;
    }

    void OnObservations(std::span<const Observation> observations) {
        auto& st = State();

        for (const auto& obs : observations) {
            // Actions inside a delivery were taken by Deliver.
            if (obs.kind != ObservationKind::Action || obs.source == ObservationSource::Mod) continue;
            const std::string_view name = ActionName(obs.action.action);
            const auto a = Classify(name);
            if (a.cls == ActionClass::Other) continue;
            LinkLate(obs, a, name);
        }

        const std::uint64_t now = FrameClock::Frame();
        for (auto& r : st.records) {
            if (!r.waiting || r.cmd.frame + 1 >= now) continue;
            r.waiting = false;
            r.cmd.action = {};
            MAGIC_TRACE("cmd={} action none", r.cmd.id);
            if (r.cmd.phase == AttackPhase::Press) AddOutcome(r.cmd, OutcomeAction::None, false);
        }
    }

    std::span<const AttackOutcome> Outcomes() noexcept { return State().outcomes; }

    void ClearOutcomes() noexcept { State().outcomes.clear(); }

    void OnGameLoad() {
        auto& st = State();
        st.records = {};
        st.next = 0;
        st.outcomes.clear();
        for (auto& hs : st.hands) {
            hs.held = false;
            hs.lastHold.reset();
            hs.run = {};
        }
    }

    bool HasCommandsWaitingForAction() noexcept {
        const auto& st = State();
        for (const auto& r : st.records) {
            if (r.waiting) return true;
        }
        for (const auto& hs : st.hands) {
            if (hs.held) return true;
        }
        return false;
    }

}
