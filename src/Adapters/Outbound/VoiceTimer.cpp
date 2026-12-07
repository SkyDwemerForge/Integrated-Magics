#include "Adapters/Outbound/VoiceTimer.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace IntegratedMagic::VoiceTimer {
    namespace {
        RE::HighProcessData* High(RE::PlayerCharacter* player) {
            if (!player) return nullptr;
            auto* process = player->GetActorRuntimeData().currentProcess;
            return process ? process->high : nullptr;
        }

        float ShoutRecoveryMult(RE::PlayerCharacter* player) {
            if (player) {
                if (auto* avo = player->AsActorValueOwner(); avo)
                    return avo->GetActorValue(RE::ActorValue::kShoutRecoveryMult);
            }
            return 1.0f;
        }
    }

    float Read(RE::PlayerCharacter* player) {
        const auto* high = High(player);
        return high ? high->voiceRecoveryTime : 0.f;
    }

    void Write(RE::PlayerCharacter* player, float secs) {
        if (auto* high = High(player)) high->voiceRecoveryTime = std::max(secs, 0.f);
    }

    std::optional<UsedShout> CurrentShout(RE::PlayerCharacter* player) {
        if (const auto* high = High(player); high && high->currentShout) {
            const auto variation = std::to_underlying(high->currentShoutVariation);
            const int words = variation <= 2 ? static_cast<int>(variation) + 1 : -1;
            return UsedShout{high->currentShout->GetFormID(), words, true};
        }
        if (auto* voice = VoiceForm(player)) {
            if (const auto* shout = voice->As<RE::TESShout>()) return UsedShout{shout->GetFormID(), -1, false};
        }
        return std::nullopt;
    }

    RE::TESForm* VoiceForm(RE::PlayerCharacter* player) {
        return player ? player->GetActorRuntimeData().selectedPower : nullptr;
    }

    int InferWords(RE::FormID shoutID, float totalSecs) {
        const auto* shout = RE::TESForm::LookupByID<RE::TESShout>(shoutID);
        if (!shout || totalSecs <= 0.f) return -1;

        const float mult = ShoutRecoveryMult(RE::PlayerCharacter::GetSingleton());
        float bestDelta = std::numeric_limits<float>::max();
        int best = -1;
        int i = 0;
        for (const auto& variation : shout->variations) {
            const float delta = std::abs(variation.recoveryTime * mult - totalSecs);
            if (delta < bestDelta) {
                bestDelta = delta;
                best = i + 1;
            }
            ++i;
        }
        return best;
    }

    float InferTotal(RE::FormID shoutID, float remaining) {
        const auto* shout = RE::TESForm::LookupByID<RE::TESShout>(shoutID);
        if (!shout || remaining <= 0.f) return remaining;

        const float mult = ShoutRecoveryMult(RE::PlayerCharacter::GetSingleton());
        float best = std::numeric_limits<float>::max();
        for (const auto& variation : shout->variations) {
            const float total = variation.recoveryTime * mult;
            if (total >= remaining && total < best) best = total;
        }
        return best == std::numeric_limits<float>::max() ? remaining : best;
    }
}
