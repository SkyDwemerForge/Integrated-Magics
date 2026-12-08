#pragma once

#include "PCH.h"

namespace IntegratedMagic {

    [[nodiscard]] bool IsChargeComplete(RE::ActorMagicCaster const* caster, RE::SpellItem const* spell);
    [[nodiscard]] bool CasterSpellMismatch(RE::ActorMagicCaster* caster, RE::SpellItem const* expected);
    // Spec 018 (research R6): the voice caster is casting `form` (a power, or one of a shout's variation spells).
    [[nodiscard]] bool IsVoiceStarted(RE::PlayerCharacter* player, const RE::TESForm* form);
    // Debug: the voice caster's state and spell, for the ShoutStart lines.
    [[nodiscard]] RE::MagicCaster::State VoiceCasterState(RE::PlayerCharacter* player);
    [[nodiscard]] RE::FormID VoiceCasterSpell(RE::PlayerCharacter* player);
}
