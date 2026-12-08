#include "Shared/KnownForms.h"

namespace IntegratedMagic {

    namespace {
        template <class T>
        bool InSpellList(const RE::TESSpellList* list, const T* form) {
            return list && list->actorEffects && list->actorEffects->GetIndex(form).has_value();
        }

        // The player base's and race's spell lists (research R2): the engine's own test may read added spells only.
        template <class T>
        bool InBaseOrRaceList(const RE::PlayerCharacter* player, const T* form) {
            if (InSpellList(player->GetActorBase(), form)) return true;
            return InSpellList(player->GetRace(), form);
        }
    }

    const char* ToString(OwnershipReason reason) {
        switch (reason) {
            case OwnershipReason::Owned:
                return "owned";
            case OwnershipReason::NotKnown:
                return "not known";
            case OwnershipReason::NoFirstWord:
                return "no first word";
            case OwnershipReason::WordNotLearned:
                return "word not learned";
            case OwnershipReason::WordNotUnlocked:
                return "word not unlocked";
        }
        return "?";
    }

    OwnershipReason PlayerHasSpell(const RE::PlayerCharacter* player, const RE::SpellItem* spell) {
        if (!player || !spell) return OwnershipReason::NotKnown;
        if (player->HasSpell(const_cast<RE::SpellItem*>(spell))) return OwnershipReason::Owned;
        return InBaseOrRaceList(player, spell) ? OwnershipReason::Owned : OwnershipReason::NotKnown;
    }

    OwnershipReason PlayerCanUseShout(const RE::PlayerCharacter* player, const RE::TESShout* shout) {
        if (!player || !shout) return OwnershipReason::NotKnown;
        if (!player->HasShout(const_cast<RE::TESShout*>(shout)) && !InBaseOrRaceList(player, shout))
            return OwnershipReason::NotKnown;

        // The game shouts with the learned and unlocked words, starting from the first (research R3).
        const auto* word = shout->variations[RE::TESShout::VariationIDs::kOne].word;
        if (!word) return OwnershipReason::NoFirstWord;
        if (!word->GetKnown()) return OwnershipReason::WordNotLearned;
        if ((word->GetFormFlags() & RE::TESForm::RecordFlags::kUnlocked) == 0) return OwnershipReason::WordNotUnlocked;
        return OwnershipReason::Owned;
    }
}
