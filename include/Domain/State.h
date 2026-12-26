#pragma once

#include <optional>
#include <span>
#include <vector>

#include "Domain/ShoutCooldowns.h"
#include "Domain/SpellCooldowns.h"
#include "PCH.h"
#include "Shared/CastSignals.h"
#include "Shared/Hand.h"
#include "Shared/OwedHandGear.h"
#include "Shared/PumpResults.h"
#include "Shared/RestoreSnapshotPlan.h"
#include "Shared/SlotEquipPlan.h"
#include "Shared/SlotPressAction.h"
#include "Shared/SpellSettings.h"
#include "Shared/SpellType.h"
#include "Shared/StateExitResult.h"

namespace IntegratedMagic {
    struct SpellSettings;

    struct HandSnapshot {
        ObjSnapshot rightObj{};
        ObjSnapshot leftObj{};
        RE::MagicItem* rightSpell{nullptr};
        RE::MagicItem* leftSpell{nullptr};
        RE::FormID snapShoutID{0};
        bool valid{false};
    };

    enum class AutoCastPhase : std::uint8_t { Idle = 0, StartRequested, Casting, WaitingChargeRelease, Done };

    // Spec 020 (research R10, data-model §5): the wait of a plugin-cast hand inside StartRequested. Pressed: the press
    // went out, waiting for its outcome or the confirmation. Blocked: refused for a passing reason, waiting for a
    // signal. Paused: not delivered because of a menu or the pause, waiting for MenuClosed.
    enum class StartWait : std::uint8_t { Pressed, Blocked, Paused };

    struct HandMode {
        IntegratedMagic::ActivationMode mode{IntegratedMagic::ActivationMode::Hold};
        bool wantAutoAttack{true};
        bool pressActive{false};
        bool holdActive{false};
        bool autoActive{false};
        bool waitingChargeComplete{false};
        bool chargeComplete{false};
        bool holdFiredAndWaitingCastStop{false};
        bool finished{false};
        bool pendingRestartNextFrame{false};
        bool needsManualFireInKReady{false};
        // Skip Channeling forced this hand's charge in the current attempt (reset per attempt).
        bool chargeSkipped{false};
        // Skip Channeling: charge cost the game did not drain; paid when the spell fires (reset with chargeSkipped).
        float skipMagickaOwed{0.f};
        // Spec 020 (data-model §5): the hand's press or a held repeat ran the expected action, accepted, in this
        // attempt (reset by RequestAutoAttackStart and every HandMode reset).
        bool actionAccepted{false};
        // Spec 020: a release interrupted before the spell fired (the game's MagicForceEquip right after a two-hand
        // equip). The attempt is retried once when the caster is idle (releaseRetried), and the fire event the lost
        // release still sends afterwards is ignored (staleFireExpected). Reset by RequestAutoAttackStart and
        // FinishHand.
        bool releaseInterrupted{false};
        bool releaseRetried{false};
        bool staleFireExpected{false};
        // Spell cooldowns (spec 012, R2): the concentration spell streaming from this hand's slot (0 = no watch) and
        // the slot it was cast from. Flushed by FinishHand and by every reset (ResetHandMode), so it never outlives
        // the hand: a stream still running when the hand ends starts its cooldown there.
        std::uint32_t cooldownStreamID{0};
        int cooldownStreamSlot{-1};
        // Spec 020 (research R10, R12, data-model §5): the start of the attempt.
        StartWait startWait{StartWait::Pressed};
        // Frame of the refusal: a signal frees a retry only if observed in a later frame.
        std::uint64_t startRefusedFrame{0};
        // The refusal came while the game's own equip ran: only an equip signal frees the retry.
        bool equipHold{false};
        // 0, or the frame from which a freed retry is sent (the freeing signal's frame + 1, so a held repeat gets one
        // frame to start the cast first).
        std::uint64_t startRetryFrame{0};
        // Frame of a retry's release: its press waits for a later frame (pendingRestartNextFrame).
        std::uint64_t restartReleaseFrame{0};
        // Safety limits (R12). Quiet: reset by every signal; not advanced while the game holds the player, the equip
        // or draw animation plays, or the hand is Paused. Total: never reset during the attempt.
        float startQuietSecs{0.f};
        float startTotalSecs{0.f};
        // The last signal seen during the start, for the safety-limit trace only.
        std::optional<CastSignalKind> lastStartSignal;
        float castingElapsedSecs{0.f};
        bool waitingSpellFireFinalize{false};
        float spellFireFinalizeSecs{0.f};
        AutoCastPhase autoCastPhase{AutoCastPhase::Idle};
    };

    // A slot activated with a two-handed weapon in the hands. About 0.1 s after such a weapon leaves, the game empties
    // both hands (or gives back what they held before it), which took the slot's spells away. So the weapon leaves
    // first, and the spells are equipped once the hands stay the same for a while; if they still vanish before the
    // cast starts, they are equipped again, at most kMaxHandSwapRepairs times.
    struct HandSwap {
        bool active{false};     // this activation took a two-handed weapon out: its start is watched
        bool waiting{false};    // the hands are settling; nothing is equipped or pressed
        bool reequip{false};    // the wait follows a loss: only the missing spells are equipped
        bool sheathed{false};   // activated with the hands down (SlotEquipPlan::needsSkipEquipVars)
        bool queued{false};     // HasQueuedEquips at the last look
        RE::FormID left{0};     // the hands at the last look
        RE::FormID right{0};
        float waitSecs{0.f};
        float stableSecs{0.f};
        int stableFrames{0};
        float watchSecs{0.f};   // time since the last equip
        int repairs{0};
    };

    struct SessionState {
        bool active{false};
        int activeSlot{-1};
        bool isDualCasting{false};
        // Spec 020: the same spell in both hands without the dual-cast perk (two separate casts). Skip Channeling
        // forces both charges in the same frame, so both hands release and fire together.
        bool pairedHands{false};
        bool wasHandsDown{false};
        float activeTimeoutSecs{0.f};

        RE::SpellItem* modeSpellLeft{nullptr};
        RE::SpellItem* modeSpellRight{nullptr};

        RE::FormID activeLeftID{0};
        RE::FormID activeRightID{0};
        RE::FormID activeShoutID{0};

        // Spec 019: a two-spell slot activated sheathed draws with the left spell only; the slot's right spell waits
        // here until the hands are drawn, then is equipped (skip equip animation) and both hands are pressed together.
        RE::SpellItem* deferredRightSpell{nullptr};
        float deferredRightWaitSecs{0.f};

        HandSwap handSwap{};

        void ClearDeferredRight() {
            deferredRightSpell = nullptr;
            deferredRightWaitSecs = 0.f;
        }

        void Reset() { *this = {}; }
    };

    struct RestoreContext {
        HandSnapshot snapshot{};
        std::vector<ExtraEquippedItem> prevExtraEquipped;
        bool dirtyLeft{false};
        bool dirtyRight{false};
        bool dirtyShout{false};
        bool pendingRestore{false};
        bool pendingRestoreAfterSheathe{false};
        bool sheatheAnimComplete{false};
        bool pendingPowerRestore{false};
        float pendingPowerRestoreDelaySecs{0.f};
        static constexpr float kPowerRestoreDelaySec = 0.05f;
        float sheatheWaitSecs{0.f};
        static constexpr float kSheatheWaitTimeoutSec = 3.0f;

        void ClearDirty() { dirtyLeft = dirtyRight = dirtyShout = false; }
        void ClearPending() { pendingRestore = pendingRestoreAfterSheathe = pendingPowerRestore = false; }
        void Reset() { *this = {}; }
    };

    struct AutoAttackState {
        bool heldLeft{false};
        bool heldRight{false};
        float secsLeft{0.f};
        float secsRight{0.f};

        bool& Held(Hand h) noexcept { return h == Hand::Left ? heldLeft : heldRight; }
        float& Secs(Hand h) noexcept { return h == Hand::Left ? secsLeft : secsRight; }

        void Reset() { *this = {}; }
    };

    struct ShoutState {
        std::uint32_t modeShoutID{0};
        bool finished{false};
        bool dirty{false};
        bool held{false};
        float heldSecs{0.f};
        bool isPower{false};
        float powerAutoSecs{0.f};
        bool waitingStopEvent{false};
        // Spec 018 (research R6): the voice started this slot's shout or power; until then startWaitSecs counts
        // unpaused time, and at kMaxShoutStartSecs the slot ends.
        bool started{false};
        float startWaitSecs{0.f};

        bool Active() const noexcept { return modeShoutID != 0; }
        void Reset() { *this = {}; }
    };

    class MagicState {
    public:
        static MagicState& Get();

        [[nodiscard]] SlotPressAction OnSlotPressed(int slot);
        StateExitResult OnSlotReleased(int slot);
        [[nodiscard]] EquipCompleteResult OnEquipComplete();
        void NotifyUnexpectedUnequip(RE::TESBoundObject* base);

        StateExitResult OnCastStop();
        StateExitResult OnShoutStop();
        StateExitResult ForceExit();
        [[nodiscard]] StateExitResult ForceExitNoRestore();

        PumpAutomaticResult PumpAutomatic(float dt);
        PumpResult PumpAutoAttack(float dt);
        StateExitResult TryFinalizeExit();

        bool IsActive() const noexcept { return _session.active; }
        int ActiveSlot() const noexcept { return _session.activeSlot; }
        RE::FormID ActiveLeftID() const noexcept { return _session.activeLeftID; }
        RE::FormID ActiveRightID() const noexcept { return _session.activeRightID; }
        RE::FormID ActiveShoutID() const noexcept { return _session.activeShoutID; }
        bool IsDualCasting() const noexcept { return _session.isDualCasting; }
        bool IsWaitingSheatheRestore() const noexcept {
            return _restore.pendingRestoreAfterSheathe && !_restore.sheatheAnimComplete;
        }
        bool IsPressMode() const noexcept { return _left.pressActive || _right.pressActive; }
        // The plugin drives this hand's cast input in the active session (spec 005, research R4).
        [[nodiscard]] bool IsHandPluginCast(Hand h) const noexcept {
            return _session.active && IsPluginCast(ModeFor(h));
        }
        void NotifySheatheComplete() noexcept { _restore.sheatheAnimComplete = true; }
        SpellFiredResult OnSpellFired(Hand hand);
        // Spec 020 (US2): what became of the plugin's attack inputs. A press or held repeat of a plugin-cast hand
        // that the game will not take (FR-016a) ends the session: the forced exit is returned. An accepted expected
        // action marks the hand (actionAccepted). Menu and pause refusals change nothing yet (User Story 3).
        [[nodiscard]] std::optional<StateExitResult> OnAttackOutcomes(std::span<const AttackOutcome> outcomes);
        // Spec 020 (US3, research R10): the frame's state-change signals, first in the frame. Resets the quiet time of
        // the starting hands, blocks a pressed hand its caster interrupted, and frees or sends the retries of blocked
        // and paused hands. The flags describe this frame and are kept for PumpCastPhase and the interruptions:
        // the game holds the player (R11), an equip or draw animation plays (R12), the game's own equip runs (R9).
        [[nodiscard]] CastSignalResult OnCastSignals(std::span<const CastSignal> signals, std::uint64_t frame,
                                                     bool heldByGame, bool equipOrDraw, bool gameEquip);
        const HandMode& LeftMode() const noexcept { return _left; }
        const HandMode& RightMode() const noexcept { return _right; }
        // Also while the game may still change the hands after a two-handed weapon left them: what it equips then is
        // not the player's choice.
        bool IsInSlotSetup() const { return _inSlotSetup || IsHandSwapWatched(); }
        [[nodiscard]] bool IsShoutActive() const noexcept { return _shout.modeShoutID != 0; }
        void ScheduleSpellFireFinalize(Hand hand);
        void FinalizeRestoreSnapshotPlan(bool resetShout = false);
        void ResetShoutState() { _shout.Reset(); }
        // What the hands held before the slot and still have to get back; nothing when no restore is owed.
        [[nodiscard]] std::optional<OwedHandGear> GearOwed() const;
        // The slot's bound weapon is summoned and no hand is still casting: a menu does not end the session.
        [[nodiscard]] bool StaysActiveInMenus() const;
        void OnCasterStartCast(Hand hand, const RE::MagicItem* spell, RE::MagicSystem::CastingType type);
        [[nodiscard]] CastInterruptResult OnCasterInterrupt(Hand hand, const RE::MagicItem* spell, bool depleteEnergy);

        // Spell cooldowns (spec 012).
        // The active session's slot when `spell` is this hand's session spell; otherwise no slot (research R4).
        [[nodiscard]] std::optional<int> AttributeRelease(Hand hand, const RE::MagicItem* spell) const;
        // A slot spell left the hand: starts its cooldown and the slot cooldown. It never ends the hand (spec 020).
        void OnSpellReleased(std::uint32_t spellID, int slot);
        // The cooldown that ends last among the slot's own cooldown (spec 015) and its spells' cooldowns (spec 012),
        // for the gate, the HUD and the popup.
        [[nodiscard]] SlotSpellCooldownInfo SlotSpellCooldown(int slot) const;
        // Separate shout cooldowns (spec 013): the running cooldown of the slot's shout (gate and HUD). Off when the
        // patch is not effective, the slot is not a shout slot, or it holds a power or nothing.
        [[nodiscard]] SlotShoutCooldownInfo SlotShoutCooldown(int slot) const;
        void BeginCooldownStream(Hand hand, std::uint32_t spellID, int slot);
        [[nodiscard]] std::optional<std::uint32_t> CooldownStream(Hand hand) const;
        // The watched stream stopped: the release of a concentration spell.
        void OnCooldownStreamEnded(Hand hand);
        // Spec 017 (R10): the game unequipped a weapon summoned by a bound weapon spell of the active slot; ends the
        // hand(s) that cast it, unless it is still held or the hand still holds its spell.
        StateExitResult OnBoundWeaponDismissed(RE::FormID weapon);
        // Load, new game, patch off: drops both watches with no cooldown; returns how many there were.
        int DropCooldownStreams();

    private:
        MagicState() = default;

        struct SlotEntry {
            RE::PlayerCharacter* player{nullptr};
            std::uint32_t leftID{0};
            std::uint32_t rightID{0};
            RE::SpellItem* leftSpell{nullptr};
            RE::SpellItem* rightSpell{nullptr};
            SpellSettings leftSettings{};
            SpellSettings rightSettings{};
            bool hasLeft{false};
            bool hasRight{false};
            bool isShout{false};
            std::uint32_t shoutID{0};
            RE::TESForm* shoutForm{nullptr};
            SpellSettings shoutSettings{};
            bool needsSkipEquipVars{false};
        };

        void ResetHandStates() {
            ResetHandMode(Hand::Left);
            ResetHandMode(Hand::Right);
            _aa.Reset();
            _session.isDualCasting = false;
            _session.pairedHands = false;
            _session.activeTimeoutSecs = 0.f;
            _session.modeSpellLeft = nullptr;
            _session.modeSpellRight = nullptr;
        }

        void ResetSessionState() {
            ResetHandStates();
            ResetShoutState();
            _restore.ClearDirty();
            _session.active = false;
            _session.activeSlot = -1;
            _session.ClearDeferredRight();
            _session.handSwap = {};
            _inSlotSetup = false;
        }

        static RE::PlayerCharacter* GetPlayer() { return RE::PlayerCharacter::GetSingleton(); }

        HandMode& ModeFor(Hand hand) noexcept { return hand == Hand::Left ? _left : _right; }
        const HandMode& ModeFor(Hand hand) const noexcept { return hand == Hand::Left ? _left : _right; }

        static bool IsLeft(Hand h) noexcept { return h == Hand::Left; }

        // Same eligibility as RequestAutoAttackStart and OnCasterInterrupt (spec 005, R4).
        [[nodiscard]] static bool IsPluginCast(const HandMode& hm) noexcept {
            return !hm.finished && (hm.autoActive || (hm.holdActive && hm.wantAutoAttack));
        }

        void MarkDirty(Hand h) {
            if (IsLeft(h))
                _restore.dirtyLeft = true;
            else
                _restore.dirtyRight = true;
        }

        [[nodiscard]] bool EnsureActiveWithSnapshot(RE::PlayerCharacter const* player, int slot,
                                                    bool raiseHandsIfSheathed = true);
        void CaptureSnapshot(RE::PlayerCharacter const* player);
        [[nodiscard]] RestoreSnapshotPlan BuildRestoreSnapshotPlan(RE::PlayerCharacter* player);
        void FinalizeExitAfterController();

        bool HandIsRelevant(Hand h) const;
        bool AllRelevantHandsFinished() const;
        bool CanOverwriteNow() const;
        bool ShouldForceInterrupt() const;

        StateExitResult ExitAllNow();
        PrepareOverwriteResult PrepareForOverwriteToSlot(int newSlot);
        DisableHandResult DisableHand(Hand hand);

        bool PrepareSlotEntry(int slot, SlotEntry& out);
        // The equips of the session's spells for what the hands hold now. May defer the right spell (spec 019).
        [[nodiscard]] SlotEquipPlan PlanSlotEquip(bool handsDown, bool freshSession, RE::MagicItem* handRight,
                                                  RE::MagicItem* handLeft);
        void StartHandSwapWait(bool reequip);
        // One frame of the wait; fills result.equipSlot when the hands are settled.
        void PumpHandSwapWait(float dt, PumpAutomaticResult& result);
        // The start of a slot activated with a two-handed weapon is not over: its spells may still vanish.
        [[nodiscard]] bool IsHandSwapWatched() const;
        // A slot spell vanished before its cast started: releases the hands and waits again. False when the repairs
        // are used up.
        [[nodiscard]] bool RepairHandSwap(PumpAutomaticResult& result);
        // The hand holds its session spell, or the weapon that spell summoned. True for a hand without a spell.
        [[nodiscard]] bool HandHoldsSlotSpell(Hand hand) const;
        void EnterHand(Hand hand, const SpellSettings& ss, bool skipAnim);
        void TogglePressHand(Hand hand, const SpellSettings& ss);
        float FinishHand(Hand hand);
        // FinishHand + the spell-fire finalize, so the session ends once nothing is left (spec 005, R12).
        void FinishAndFinalize(Hand hand, CastInterruptResult& result);
        void SetModeSpellsFromHand(Hand hand, RE::SpellItem* spell);

        // Spell cooldowns (spec 012).
        // Resolves and starts the spell's cooldown; true when a cooldown above 0 now runs for it.
        bool StartSpellCooldown(std::uint32_t spellID, int slot);
        // Spec 015: a two-spell slot's own cooldown, started at its first release (research R2).
        void StartSlotCooldown(int slot);
        // Spec 017 (R9, R11): a hand of the session holds the weapon its bound weapon spell summoned.
        [[nodiscard]] bool IsBoundWeaponHeld() const;
        // A watch still pending when its hand ends: start its cooldown and clear it.
        void FlushCooldownStream(Hand hand);
        // Every value reset of a HandMode goes through here, so a pending stream watch is never lost (R2).
        void ResetHandMode(Hand hand) {
            FlushCooldownStream(hand);
            ModeFor(hand) = {};
        }
        [[nodiscard]] static std::uint32_t SpellIDOf(const RE::SpellItem* spell) noexcept {
            return spell ? spell->GetFormID() : 0u;
        }

        // Dual cast with the dual-cast perk: the game casts through one caster, flagged kDualCasting, while the other
        // hand's caster stays idle. True for that idle hand while its partner carries the cast (spec 014 R2, spec 015).
        [[nodiscard]] bool PartnerCarriesDualCast(Hand hand) const;
        [[nodiscard]] PumpCastPhaseResult PumpCastPhase(Hand hand, float dt);
        StateExitResult PumpSpellFireFinalize(float dt);
        bool RequestAutoAttackStart(Hand hand, bool clearWaitAfterEquip);
        void ConfirmAutoCastStarted(Hand hand);
        // Spec 020: a starting hand goes to Blocked; only a signal observed after `frame` frees its retry.
        void BlockStart(Hand hand, std::uint64_t frame, bool equipHold, std::string_view why);
        // Spec 020: the retry of a blocked or paused hand: release now (when held), press on a later frame.
        void RetryStart(Hand hand, bool& release);

        HandMode _left{};
        HandMode _right{};

        SessionState _session{};
        RestoreContext _restore{};
        AutoAttackState _aa{};
        ShoutState _shout{};
        bool _inSlotSetup{false};

        // Spec 020: what OnCastSignals was told about the current frame (frame clock and game state flags).
        struct FrameFacts {
            std::uint64_t frame{0};
            bool heldByGame{false};
            bool equipOrDraw{false};
            bool gameEquip{false};
        };
        FrameFacts _frameFacts{};

        static constexpr float kMaxActiveTimeoutSecs = 30.f;
        static constexpr float kMaxShoutStartSecs = 1.5f;
        // Spec 019: the longest wait for the left-hand draw before the deferred right spell is equipped anyway.
        static constexpr float kMaxDeferredRightEquipSecs = 1.5f;
        // Settled hands after a two-handed weapon left them: unchanged for this long and this many frames. The game's
        // late change came 3 frames (0.1 s) after the weapon left.
        static constexpr float kHandSwapStableSecs = 0.15f;
        static constexpr int kHandSwapStableFrames = 5;
        static constexpr float kMaxHandSwapWaitSecs = 0.8f;
        // How long the spells of a hand the plugin does not cast are watched after the equip.
        static constexpr float kHandSwapWatchSecs = 1.0f;
        static constexpr int kMaxHandSwapRepairs = 2;
        // Safety limits of a start (spec 020, research R12; replace the spec 005 retry bound and the spec 007 equip
        // pause). Quiet time: no signal, the game not holding the player, no equip or draw animation, not Paused.
        static constexpr float kMaxCastStartSecs = 1.0f;
        // Total time of the attempt without a confirmed cast, everything included (clarification Q4).
        static constexpr float kMaxCastStartTotalSecs = 3.0f;
    };

}
