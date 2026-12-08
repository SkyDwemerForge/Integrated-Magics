#include "Domain/CasterUtil.h"

#include "PCH.h"

namespace IntegratedMagic {

    bool IsChargeComplete(RE::ActorMagicCaster const* caster, RE::SpellItem const* spell) {
        if (!spell) return false;
        const float charge = spell->GetChargeTime();
        if (charge <= 0.0f) return true;
        if (!caster) return false;

        const auto st = caster->state.get();
        if (st == RE::MagicCaster::State::kReady) return true;
        if (st == RE::MagicCaster::State::kCharging) return (caster->castingTimer + 1e-3f) >= charge;
        return false;
    }

    namespace {
        RE::MagicCaster* VoiceCaster(RE::PlayerCharacter* player) {
            return player ? player->GetMagicCaster(RE::MagicSystem::CastingSource::kOther) : nullptr;
        }
    }

    bool IsVoiceStarted(RE::PlayerCharacter* player, const RE::TESForm* form) {
        const auto* caster = VoiceCaster(player);
        if (!caster || !form || caster->state.get() == RE::MagicCaster::State::kNone) return false;
        const auto* current = caster->currentSpell;
        if (!current) return false;
        if (current == form) return true;
        // Never HighProcessData::currentShout: it stays set after a shout ends (research R6).
        if (const auto* shout = form->As<RE::TESShout>()) {
            for (const auto& variation : shout->variations) {
                if (variation.spell && variation.spell == current) return true;
            }
        }
        return false;
    }

    RE::MagicCaster::State VoiceCasterState(RE::PlayerCharacter* player) {
        const auto* caster = VoiceCaster(player);
        return caster ? caster->state.get() : RE::MagicCaster::State::kNone;
    }

    RE::FormID VoiceCasterSpell(RE::PlayerCharacter* player) {
        const auto* caster = VoiceCaster(player);
        return caster && caster->currentSpell ? caster->currentSpell->GetFormID() : 0;
    }

    bool CasterSpellMismatch(RE::ActorMagicCaster* caster, RE::SpellItem const* expected) {
        if (!caster || !expected) return false;
        auto const* cur = caster->currentSpell ? caster->currentSpell->As<RE::SpellItem>() : nullptr;
        if (!cur) return false;
        return cur != expected;
    }
}
