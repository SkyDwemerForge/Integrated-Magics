#include "Domain/SlotCooldownTracker.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "Config/Slots.h"
#include "PCH.h"

namespace IntegratedMagic {

    namespace {
        constexpr float kCooldownEpsilon = 0.001f;
        // A rise of the game's timer while it already runs (the same threshold as spec 013, R2).
        constexpr float kVoiceRiseSecs = 0.05f;

        float GetRemainingShoutCooldown() {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player) return 0.0f;
            return player->GetVoiceRecoveryTime();
        }

        float GetShoutRecoveryMult() {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player) return 1.0f;

            if (auto* avo = player->AsActorValueOwner(); avo) {
                return avo->GetActorValue(RE::ActorValue::kShoutRecoveryMult);
            }
            return 1.0f;
        }

        struct VoiceSlotResult {
            int slot{-1};
            RE::FormID formID{0};
            bool isPower{false};
        };

        VoiceSlotResult FindEquippedVoiceSlot() {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player) return {};

            RE::FormID equippedID = 0;
            bool isPower = false;

            const auto& rd = player->GetActorRuntimeData();
            if (auto* selected = rd.selectedPower; selected) {
                if (auto* shout = selected->As<RE::TESShout>()) {
                    equippedID = shout->GetFormID();
                } else if (auto* power = selected->As<RE::SpellItem>()) {
                    using ST = RE::MagicSystem::SpellType;
                    const auto t = power->GetSpellType();
                    if (t == ST::kPower || t == ST::kLesserPower) {
                        equippedID = power->GetFormID();
                        isPower = true;
                    }
                }
            }

            if (!equippedID) return {};

            const int slotCount = static_cast<int>(Slots::GetSlotCount());
            for (int i = 0; i < slotCount; ++i) {
                if (Slots::GetSlotShout(i) == equippedID) return {i, equippedID, isPower};
            }

            return {};
        }

        // The shout that set the game's timer: the one being shouted, else the shout in the voice slot. 0 = none.
        RE::FormID UsedShoutID() {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player) return 0;
            const auto& rd = player->GetActorRuntimeData();
            if (const auto* process = rd.currentProcess; process && process->high && process->high->currentShout)
                return process->high->currentShout->GetFormID();
            if (const auto* selected = rd.selectedPower; selected) {
                if (const auto* shout = selected->As<RE::TESShout>()) return shout->GetFormID();
            }
            return 0;
        }

        struct UsedVariationResult {
            int index = -1;
            float totalCooldown = 0.0f;
            float rawRecovery = 0.0f;
        };

        // The variation whose recovery time the timer is counting down: the shortest one not below the remaining
        // time (the timer only goes down from the value the game set), else the closest one.
        UsedVariationResult InferUsedVariation(RE::FormID shoutID, float remainingCooldown) {
            UsedVariationResult out{};

            auto* shout = RE::TESForm::LookupByID<RE::TESShout>(shoutID);
            if (!shout || remainingCooldown <= 0.0f) return out;

            const float mult = GetShoutRecoveryMult();
            UsedVariationResult closest{};
            float bestDelta = std::numeric_limits<float>::max();
            float bestAbove = std::numeric_limits<float>::max();

            int i = 0;
            for (const auto& variation : shout->variations) {
                const float expected = variation.recoveryTime * mult;
                const float delta = std::abs(expected - remainingCooldown);

                if (delta < bestDelta) {
                    bestDelta = delta;
                    closest = {i, expected, variation.recoveryTime};
                }
                if (expected >= remainingCooldown - kVoiceRiseSecs && expected < bestAbove) {
                    bestAbove = expected;
                    out = {i, expected, variation.recoveryTime};
                }
                i++;
            }

            return out.index >= 0 ? out : closest;
        }

        float ComputeProgress(float remaining, float total) {
            if (total <= kCooldownEpsilon) return 1.0f;
            return std::clamp(1.0f - (remaining / total), 0.0f, 1.0f);
        }
    }

    SlotCooldownTracker& SlotCooldownTracker::Get() {
        static SlotCooldownTracker instance;
        return instance;
    }

    void SlotCooldownTracker::Reset() {
        _prevRemainingCooldown = 0.0f;
        _voice = {};
        for (auto& s : _slots) {
            s = {};
        }
    }

    void SlotCooldownTracker::StartVoiceCooldown(float currentRemaining) {
        _voice = {};
        _voice.shoutID = UsedShoutID();
        _voice.totalCooldown = currentRemaining;
        if (_voice.shoutID) {
            const auto used = InferUsedVariation(_voice.shoutID, currentRemaining);
            if (used.index >= 0) {
                _voice.variationIndex = used.index;
                _voice.totalCooldown = std::max(used.totalCooldown, currentRemaining);
            }
        }
        MAGIC_DEBUG_LOG(
            "[Cooldown] voice cooldown start: shout={:#010x} variation={} remaining={:.3f}s total={:.3f}s "
            "(every shout slot)",
            _voice.shoutID, _voice.variationIndex, currentRemaining, _voice.totalCooldown);
    }

    void SlotCooldownTracker::StartFromVoiceTimer(float currentRemaining, bool powersOnly) {
        const auto found = FindEquippedVoiceSlot();
        MAGIC_DEBUG_LOG(
            "[Cooldown] justStarted: voiceTimer={:.1f}s found.slot={} found.formID={:#010x} found.isPower={}",
            currentRemaining, found.slot, found.formID, found.isPower);
        // The game's single timer blocks every shout, so every shout slot follows it (see Update).
        if (!powersOnly) StartVoiceCooldown(currentRemaining);
        if (!found.isPower) return;
        if (found.slot >= 0 && found.slot < kMaxTrackedSlots) {
            auto& st = _slots[found.slot];
            st.trackedFormID = found.formID;
            st.isPower = true;
            st.onCooldown = true;
            st.justFinished = false;
            st.variationIndex = -1;
            st.totalCooldown = currentRemaining;
            st.remainingCooldown = currentRemaining;
            MAGIC_DEBUG_LOG("[Cooldown] power start: slot={} formID={:#010x} total={:.1f}s", found.slot, found.formID,
                            currentRemaining);
        }
    }

    void SlotCooldownTracker::NoteVoiceRise(float value) {
        if (value > kCooldownEpsilon) StartFromVoiceTimer(value, true);
    }

    void SlotCooldownTracker::Update(float dt, bool trackVoiceTimer) {
        const float currentRemaining = GetRemainingShoutCooldown();
        const bool wasCoolingDown = _prevRemainingCooldown > kCooldownEpsilon;
        const bool isCoolingDown = currentRemaining > kCooldownEpsilon;
        const bool justStarted = !wasCoolingDown && isCoolingDown;
        const bool roseWhileRunning = wasCoolingDown && currentRemaining > _prevRemainingCooldown + kVoiceRiseSecs;

        for (auto& s : _slots) {
            s.justFinished = false;
        }

        if (trackVoiceTimer) {
            if (justStarted || roseWhileRunning) {
                StartFromVoiceTimer(currentRemaining, false);
            } else if (isCoolingDown && _voice.totalCooldown < currentRemaining - kCooldownEpsilon) {
                // A timer already running that this tracker did not see start (separate shout cooldowns just
                // turned off, spec 013): give it a length so the shout slots fill from the right point.
                StartVoiceCooldown(currentRemaining);
            }
        } else {
            // With separate shout cooldowns (spec 013, R6) the timer holds plugin writes: no start from it here.
            _voice = {};
        }

        const int slotCount = std::min(static_cast<int>(Slots::GetSlotCount()), kMaxTrackedSlots);
        for (int i = 0; i < kMaxTrackedSlots; ++i) {
            auto& st = _slots[i];
            const RE::FormID slotForm = i < slotCount ? Slots::GetSlotShout(i) : 0;

            if (st.trackedFormID && slotForm != st.trackedFormID) {
                MAGIC_DEBUG_LOG("[Cooldown] slot={} shout changed old={:#010x} new={:#010x} -> clear", i,
                                st.trackedFormID, slotForm);
                st = {};
            }

            if (st.trackedFormID && st.isPower) {
                if (st.onCooldown) {
                    const float prevRemaining = st.remainingCooldown;
                    st.remainingCooldown -= dt;
                    const int prevBucket = static_cast<int>(prevRemaining / 30.0f);
                    const int currBucket = static_cast<int>(st.remainingCooldown / 30.0f);
                    if (currBucket != prevBucket) {
                        MAGIC_DEBUG_LOG(
                            "[Cooldown] power tick: slot={} formID={:#010x} remaining={:.0f}s/{:.0f}s progress={:.1f}%",
                            i, st.trackedFormID, st.remainingCooldown, st.totalCooldown,
                            ComputeProgress(st.remainingCooldown, st.totalCooldown) * 100.0f);
                    }
                    if (st.remainingCooldown <= kCooldownEpsilon) {
                        st.justFinished = true;
                        st.remainingCooldown = 0.0f;
                        st.onCooldown = false;
                        MAGIC_DEBUG_LOG("[Cooldown] power finish: slot={} formID={:#010x} total={:.1f}s", i,
                                        st.trackedFormID, st.totalCooldown);
                    }
                }
                continue;
            }

            // Separate shout cooldowns (spec 013, R6): shout slots take their look from the per-shout store.
            if (!trackVoiceTimer || !slotForm) {
                st = {};
                continue;
            }

            // Every slot holding a shout follows the game's single timer: using one shout blocks them all.
            if (!st.trackedFormID) {
                if (!RE::TESForm::LookupByID<RE::TESShout>(slotForm)) continue;
                st.trackedFormID = slotForm;
                st.isPower = false;
            }

            if (isCoolingDown) {
                st.remainingCooldown = currentRemaining;
                st.totalCooldown = std::max(_voice.totalCooldown, currentRemaining);
                st.variationIndex = slotForm == _voice.shoutID ? _voice.variationIndex : -1;
                st.onCooldown = true;
            } else {
                if (st.onCooldown) {
                    st.justFinished = true;
                    MAGIC_DEBUG_LOG("[Cooldown] finish: slot={} shoutID={:#010x} variation={} total={:.3f}", i,
                                    st.trackedFormID, st.variationIndex, st.totalCooldown);
                }

                st.remainingCooldown = 0.0f;
                st.onCooldown = false;
            }
        }

        _prevRemainingCooldown = currentRemaining;
    }

    void SlotCooldownTracker::StartPowerCooldown(int slot, RE::FormID formID, float totalCooldown) {
        if (slot < 0 || slot >= kMaxTrackedSlots || !formID || totalCooldown <= kCooldownEpsilon) return;
        auto& st = _slots[slot];
        if (st.onCooldown && st.trackedFormID == formID) return;
        st.trackedFormID = formID;
        st.isPower = true;
        st.onCooldown = true;
        st.justFinished = false;
        st.variationIndex = -1;
        st.totalCooldown = totalCooldown;
        st.remainingCooldown = totalCooldown;
        MAGIC_DEBUG_LOG("[Cooldown] power start (restore-path): slot={} formID={:#010x} total={:.1f}s", slot, formID,
                        totalCooldown);
    }

    SlotCooldownInfo SlotCooldownTracker::GetSlotInfo(int slot) const {
        SlotCooldownInfo out{};

        if (slot < 0 || slot >= kMaxTrackedSlots) return out;

        const auto& st = _slots[slot];
        out.formID = st.trackedFormID;
        out.variationIndex = st.variationIndex;
        out.totalCooldown = st.totalCooldown;
        out.remainingCooldown = st.remainingCooldown;
        out.onCooldown = st.onCooldown;
        out.justFinished = st.justFinished;
        out.isPower = st.isPower;
        out.progress = ComputeProgress(st.remainingCooldown, st.totalCooldown);

        return out;
    }

}
