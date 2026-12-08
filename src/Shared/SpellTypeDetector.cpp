#include "Shared/SpellTypeDetector.h"

namespace IntegratedMagic {

    SpellType DetectSpellType(const RE::TESForm* form) {
        if (!form) return SpellType::Unknown;

        if (form->Is(RE::FormType::Shout)) return SpellType::Shout;

        const auto* spell = form->As<RE::MagicItem>();
        if (!spell) return SpellType::Unknown;

        if (const auto* si = form->As<RE::SpellItem>()) {
            using ST = RE::MagicSystem::SpellType;
            if (si->GetSpellType() == ST::kPower || si->GetSpellType() == ST::kLesserPower)
                return SpellType::Power;
        }

        using CT = RE::MagicSystem::CastingType;
        if (spell->GetCastingType() == CT::kConcentration) return SpellType::Concentration;

        for (const auto& entry : spell->effects) {
            if (!entry || !entry->baseEffect) continue;
            using Arch = RE::EffectArchetypes::ArchetypeID;
            if (entry->baseEffect->GetArchetype() == Arch::kBoundWeapon) return SpellType::Bound;
        }

        return SpellType::Cast;
    }

    SpellLevel DetectSpellLevel(const RE::MagicItem* spell) {
        if (!spell) return SpellLevel::Novice;
        const auto* effect = spell->GetCostliestEffectItem();
        if (!effect || !effect->baseEffect) return SpellLevel::Novice;
        return SpellLevelFromMinimumSkill(static_cast<int>(effect->baseEffect->GetMinimumSkillLevel()));
    }

    bool SummonsWeapon(const RE::MagicItem* spell, RE::FormID weapon) {
        if (!spell || weapon == 0) return false;
        using Arch = RE::EffectArchetypes::ArchetypeID;
        for (const auto* entry : spell->effects) {
            if (!entry || !entry->baseEffect || entry->baseEffect->GetArchetype() != Arch::kBoundWeapon) continue;
            if (const auto* summoned = entry->baseEffect->data.associatedForm;
                summoned && summoned->GetFormID() == weapon)
                return true;
        }
        return false;
    }
}
