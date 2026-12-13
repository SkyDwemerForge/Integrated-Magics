#include "Application/CastSignalTracker.h"

#include <algorithm>
#include <cctype>
#include <utility>

#include "Adapters/Outbound/AttackDelivery.h"
#include "PCH.h"
#include "Shared/HandDiagnostics.h"

namespace Application {
    namespace {
        using IntegratedMagic::CastSignal;
        using IntegratedMagic::CastSignalKind;
        using IntegratedMagic::Hand;

        [[maybe_unused]] std::string_view CasterStateName(std::uint32_t state) noexcept {
            constexpr std::array<std::string_view, 10> kNames{"None",     "Unk01",   "Unk02", "Ready", "Unk04",
                                                              "Charging", "Casting", "Unk07", "Unk08", "Unk09"};
            return state < kNames.size() ? kNames[state] : "?"sv;
        }

        bool ContainsNoCase(std::string_view text, std::string_view word) noexcept {
            const auto found = std::ranges::search(text, word, [](char a, char b) {
                return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
            });
            return !found.empty();
        }

        // An equip or unequip clip of the player (research R10: the game's equip ends with its clip).
        bool IsEquipClip(std::string_view name) noexcept { return ContainsNoCase(name, "equip"sv); }

        // The game's own equip after a spell or bound weapon equip (MagicForceEquip, MagicForceEquipRight; research
        // R9).
        bool IsForceEquipAction(std::string_view animEvent) noexcept {
            return animEvent.starts_with("MagicForceEquip");
        }

        // Research R11: kill moves, stagger, recoil, knockdown and paralysis.
        bool IsHeldByGame(RE::PlayerCharacter* player) {
            if (player->IsInKillMove()) return true;
            const auto* state = player->AsActorState();
            if (!state) return false;
            return state->IsStaggered() || state->actorState2.recoil != 0 ||
                   state->GetKnockState() != RE::KNOCK_STATE_ENUM::kNormal;
        }

        // A bounded list: an equip clip whose Deactivate was never observed must not hold the flag for long.
        constexpr std::size_t kMaxActiveEquipClips = 8;
        // The longest an equip clip counts as the game's equip: the longest equip animation seen, the draw replayed by
        // a left-hand spell equip (about 1.4 s, specs/007-fix-drawn-weapon-cast research R11), with margin.
        constexpr std::chrono::milliseconds kMaxEquipClipSecs{2000};
    }

    CastSignalTracker& CastSignalTracker::Get() {
        static CastSignalTracker inst;
        return inst;
    }

    void CastSignalTracker::OnFrame(bool inputBlocked) {
        using namespace IntegratedMagic::Observe;

        if (_observations.capacity() < ObservationQueue::kCapacity) _observations.reserve(ObservationQueue::kCapacity);
        if (_signals.capacity() < ObservationQueue::kCapacity) _signals.reserve(ObservationQueue::kCapacity);
        _signals.clear();

        [[maybe_unused]] const std::uint32_t dropped = ObservationQueue::Get().Drain(_observations);
        if (dropped != 0) MAGIC_TRACE("queue dropped={}", dropped);

        IntegratedMagic::AttackDelivery::OnObservations(_observations);

#ifdef MAGIC_DEBUG_LOGGING
        for (const auto& obs : _observations) TraceObservation(obs);
#endif

        // In the release build the observers record only while the frame path needs them (research R13): the clip
        // list cannot be trusted across a gap.
        if (!ObservationQueue::IsAcceptingPlayerObservations()) _activeEquipClips.clear();

        BuildObservationSignals();
        ExpireEquipClips();
        {
            std::scoped_lock lock(_pendingLock);
            _signals.insert(_signals.end(), _pending.begin(), _pending.end());
            _pending.clear();
        }
        PollCasters();
        PollPlayerState(inputBlocked);

#ifdef MAGIC_DEBUG_LOGGING
        // The game's own equip as the domain sees it (research R9): a value stuck on would show here.
        if (const bool running = IsGameEquipRunning(); running != _lastGameEquipTraced) {
            _lastGameEquipTraced = running;
            MAGIC_TRACE("game-equip {} (action={} clips={})", running ? "on" : "off", _forceEquipAction ? 1 : 0,
                        _activeEquipClips.size());
        }
#endif
    }

    void CastSignalTracker::AddSignal(const CastSignal& signal) {
        std::scoped_lock lock(_pendingLock);
        _pending.push_back(signal);
    }

    void CastSignalTracker::OnGameLoad() {
        {
            std::scoped_lock lock(_pendingLock);
            _pending.clear();
        }
        _signals.clear();
        _primed = false;
        _forceEquipAction = false;
        _activeEquipClips.clear();
        _heldByGame = false;
        _equipOrDraw = false;
    }

    void CastSignalTracker::Push(CastSignalKind kind, bool equip, std::optional<Hand> hand) {
        // An equip signal ends the game's equip, so its MagicForceEquip action no longer counts.
        if (equip) _forceEquipAction = false;
        _signals.push_back(CastSignal{kind, hand, equip});
    }

    void CastSignalTracker::ExpireEquipClips() {
        if (_activeEquipClips.empty()) return;
        const auto now = std::chrono::steady_clock::now();
        const auto expired = std::erase_if(_activeEquipClips, [now](const ActiveEquipClip& c) {
            if (now - c.since < kMaxEquipClipSecs) return false;
            MAGIC_TRACE("equip clip expired '{}' after {:.2f}s (no deactivate)", c.name,
                        std::chrono::duration<float>(now - c.since).count());
            return true;
        });
        // The game's equip counts as ended: a hand held for it may retry.
        if (expired != 0) Push(CastSignalKind::ClipEnd, true);
    }

    void CastSignalTracker::BuildObservationSignals() {
        using namespace IntegratedMagic::Observe;

        for (const auto& obs : _observations) {
            switch (obs.kind) {
                case ObservationKind::Action:
                    if (obs.action.kind == ActionKind::Accepted && IsForceEquipAction(obs.action.animEvent.View())) {
                        _forceEquipAction = true;
                    }
                    break;
                case ObservationKind::Clip: {
                    const auto name = obs.text.View();
                    const bool equip = IsEquipClip(name);
                    const auto byId = [id = obs.clipId](const ActiveEquipClip& c) { return c.id == id; };
                    if (obs.clipPhase == ClipPhase::Activate) {
                        // A generator activated again keeps its first entry (and its age).
                        if (equip && std::ranges::none_of(_activeEquipClips, byId)) {
                            if (_activeEquipClips.size() >= kMaxActiveEquipClips)
                                _activeEquipClips.erase(_activeEquipClips.begin());
                            _activeEquipClips.push_back(
                                ActiveEquipClip{obs.clipId, std::chrono::steady_clock::now(), std::string{name}});
                        }
                    } else {
                        if (equip) std::erase_if(_activeEquipClips, byId);
                        Push(CastSignalKind::ClipEnd, equip);
                    }
                    break;
                }
                case ObservationKind::Annotation:
                    if (!obs.duplicate) Push(CastSignalKind::Annotation, obs.text.View() == "Magic_Equip_Out"sv);
                    break;
                case ObservationKind::GraphNotify:
                    if (obs.accepted) Push(CastSignalKind::GraphNotify);
                    break;
            }
        }
    }

    void CastSignalTracker::PollCasters() {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) return;

        constexpr std::array kSources{RE::MagicSystem::CastingSource::kLeftHand,
                                      RE::MagicSystem::CastingSource::kRightHand};
        for (std::size_t i = 0; i < kSources.size(); ++i) {
            auto* caster = player->GetMagicCaster(kSources[i]);
            const auto state = caster ? static_cast<std::uint32_t>(std::to_underlying(caster->state.get())) : 0u;
            const RE::FormID spell = caster && caster->currentSpell ? caster->currentSpell->GetFormID() : 0u;
            if (state == _lastCasterState[i] && spell == _lastCasterSpell[i]) continue;

            MAGIC_TRACE("caster hand={} {} -> {} spell={:#010x}", i == 0 ? "L" : "R",
                        CasterStateName(_lastCasterState[i]), CasterStateName(state), spell);
            if (state != _lastCasterState[i]) Push(CastSignalKind::Caster, false, i == 0 ? Hand::Left : Hand::Right);
            _lastCasterState[i] = state;
            _lastCasterSpell[i] = spell;
        }
    }

    void CastSignalTracker::PollPlayerState(bool inputBlocked) {
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* ui = RE::UI::GetSingleton();
        if (!player || !player->AsActorState()) return;

        const auto ws = player->AsActorState()->GetWeaponState();
        const int weaponState = static_cast<int>(std::to_underlying(ws));
        const bool equipAnim = IntegratedMagic::IsEquipAnimationPlaying(player);
        const bool heldByGame = IsHeldByGame(player);
        const bool paused = ui && ui->GameIsPaused();

        _heldByGame = heldByGame;
        _equipOrDraw = equipAnim || ws == RE::WEAPON_STATE::kWantToDraw || ws == RE::WEAPON_STATE::kDrawing;

        if (_primed) {
            if (weaponState != _lastWeaponState) {
                MAGIC_TRACE("signal weapon-state {} -> {}", _lastWeaponState, weaponState);
                Push(CastSignalKind::WeaponState);
            }
            if (_lastEquipAnim && !equipAnim) {
                MAGIC_TRACE("signal equip-end");
                Push(CastSignalKind::EquipEnd, true);
            }
            if (_lastHeldByGame && !heldByGame) {
                MAGIC_TRACE("signal game-hold-end");
                Push(CastSignalKind::GameHoldEnd);
            }
            const bool menuClosed = _lastInputBlocked && !inputBlocked;
            const bool pauseEnded = _lastPaused && !paused;
            if (menuClosed || pauseEnded) {
                MAGIC_TRACE("signal menu-closed (menu={} pause={})", menuClosed ? 1 : 0, pauseEnded ? 1 : 0);
                Push(CastSignalKind::MenuClosed);
            }
        }

        _primed = true;
        _lastWeaponState = weaponState;
        _lastEquipAnim = equipAnim;
        _lastHeldByGame = heldByGame;
        _lastInputBlocked = inputBlocked;
        _lastPaused = paused;
    }

}
