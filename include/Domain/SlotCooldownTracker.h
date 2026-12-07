#pragma once

#include "PCH.h"

namespace IntegratedMagic {

    struct SlotCooldownInfo {
        bool onCooldown{false};
        float progress{1.0f};
        bool justFinished{false};
        RE::FormID formID{0};
        int variationIndex{-1};
        float totalCooldown{0.0f};
        float remainingCooldown{0.0f};
        bool isPower{false};
    };

    class SlotCooldownTracker {
    public:
        static SlotCooldownTracker& Get();

        // trackVoiceTimer = false while separate shout cooldowns are effective (spec 013, research R6): the game's
        // timer then holds plugin writes, so shout slots are not tracked and nothing starts from its rise and fall
        // here; powers still tick and finish, and a real power rise comes through NoteVoiceRise.
        void Update(float dt, bool trackVoiceTimer = true);
        // A rise of the game's timer the shout cooldown sync saw while no shout was in the voice slot (spec 013):
        // starts the power branch of the "timer just started" step, as Update does when it tracks the timer.
        void NoteVoiceRise(float value);
        void Reset();
        void StartPowerCooldown(int slot, RE::FormID formID, float totalCooldown);

        [[nodiscard]] SlotCooldownInfo GetSlotInfo(int slot) const;

    private:
        SlotCooldownTracker() = default;
        // The "timer just started" step: the voice cooldown every shout slot follows, and the power slot in the voice
        // slot. powersOnly does only the power part (spec 013).
        void StartFromVoiceTimer(float currentRemaining, bool powersOnly);
        // Sets _voice from the shout that set the game's timer: its length, for every shout slot's fill.
        void StartVoiceCooldown(float currentRemaining);

        static constexpr int kMaxTrackedSlots = 64;

        // The game's single voice timer, which blocks every shout: shout slots all show it.
        struct VoiceCooldown {
            RE::FormID shoutID{0};
            int variationIndex{-1};
            float totalCooldown{0.0f};
        };

        struct SlotState {
            RE::FormID trackedFormID{0};
            int variationIndex{-1};
            float totalCooldown{0.0f};
            float remainingCooldown{0.0f};
            bool onCooldown{false};
            bool justFinished{false};
            bool isPower{false};
        };

        float _prevRemainingCooldown{0.0f};
        VoiceCooldown _voice{};
        SlotState _slots[kMaxTrackedSlots]{};
    };

}