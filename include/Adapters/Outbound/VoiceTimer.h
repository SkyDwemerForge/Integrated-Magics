#pragma once
#include <optional>

#include "PCH.h"

// The player's voice recovery timer and voice slot (separate shout cooldowns, spec 013, research R1-R2).
// Only SpellSystemController calls Write.
namespace IntegratedMagic::VoiceTimer {

    struct UsedShout {
        RE::FormID shoutID{0};
        int words{-1};                 // -1 if unknown
        bool fromCurrentShout{false};  // high->currentShout (true) or the voice slot (false), for the logs
    };

    // high->voiceRecoveryTime; 0 without a high process.
    float Read(RE::PlayerCharacter* player);
    // high->voiceRecoveryTime = max(secs, 0); no-op without a high process.
    void Write(RE::PlayerCharacter* player, float secs);
    // The shout that started the timer: high->currentShout (with its word count) when set, else the voice slot when
    // it holds a shout (words -1), else nullopt.
    std::optional<UsedShout> CurrentShout(RE::PlayerCharacter* player);
    // The voice slot form (selectedPower): a shout, a power or nullptr.
    RE::TESForm* VoiceForm(RE::PlayerCharacter* player);
    // The word count whose recovery time (x Shout Recovery multiplier) is closest to totalSecs; -1 if not found.
    int InferWords(RE::FormID shoutID, float totalSecs);
    // The closest recovery time (x multiplier) that is >= remaining, for a running timer; remaining if not found.
    float InferTotal(RE::FormID shoutID, float remaining);
}
