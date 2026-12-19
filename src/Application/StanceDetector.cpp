#include "Application/StanceDetector.h"

namespace Application {

    namespace {
        using IntegratedMagic::StanceCondition;

        // Function-local statics, looked up on first use (never at DLL load). A missing Dawnguard never matches.
        const RE::TESRace* WerewolfRace() {
            static const RE::TESRace* race = [] {
                auto* dh = RE::TESDataHandler::GetSingleton();
                return dh ? dh->LookupForm<RE::TESRace>(0x0CDD84, "Skyrim.esm") : nullptr;
            }();
            return race;
        }

        const RE::TESRace* VampireLordRace() {
            static const RE::TESRace* race = [] {
                auto* dh = RE::TESDataHandler::GetSingleton();
                return dh ? dh->LookupForm<RE::TESRace>(0x00283A, "Dawnguard.esm") : nullptr;
            }();
            return race;
        }

        // The right hand decides (the fork's rule, as SpellHotbar 2 does).
        StanceCondition DetectBaseStance(RE::PlayerCharacter* pc) {
            auto* right = pc->GetEquippedObject(false);
            auto* left = pc->GetEquippedObject(true);
            if (!right) return StanceCondition::Fist;

            if (right->Is(RE::FormType::Spell)) return StanceCondition::DualSpell;

            const auto* weapon = right->As<RE::TESObjectWEAP>();
            if (!weapon) return StanceCondition::Fist;

            switch (weapon->GetWeaponType()) {
                case RE::WEAPON_TYPE::kTwoHandSword:
                case RE::WEAPON_TYPE::kTwoHandAxe:
                    return StanceCondition::TwoHanded;
                case RE::WEAPON_TYPE::kStaff:
                    return StanceCondition::Staff;
                case RE::WEAPON_TYPE::kBow:
                case RE::WEAPON_TYPE::kCrossbow:
                    return StanceCondition::Bow;
                case RE::WEAPON_TYPE::kOneHandSword:
                case RE::WEAPON_TYPE::kOneHandDagger:
                case RE::WEAPON_TYPE::kOneHandAxe:
                case RE::WEAPON_TYPE::kOneHandMace: {
                    if (!left) return StanceCondition::DualWield;
                    if (const auto* leftWeapon = left->As<RE::TESObjectWEAP>())
                        return leftWeapon->IsMelee() ? StanceCondition::DualWield : StanceCondition::SpellSword;
                    if (left->Is(RE::FormType::Armor)) return StanceCondition::SwordShield;
                    if (left->Is(RE::FormType::Spell)) return StanceCondition::SpellSword;
                    return StanceCondition::DualWield;
                }
                case RE::WEAPON_TYPE::kHandToHandMelee:
                default:
                    return StanceCondition::Fist;
            }
        }
    }

    std::optional<StanceCondition> DetectCurrentStance() {
        auto* pc = RE::PlayerCharacter::GetSingleton();
        if (!pc) return std::nullopt;

        if (const auto* race = pc->GetRace()) {
            if (race == WerewolfRace()) return StanceCondition::Werewolf;
            if (race == VampireLordRace()) return StanceCondition::VampireLord;
        }

        const auto* state = pc->AsActorState();
        if (!state) return std::nullopt;
        switch (state->GetWeaponState()) {
            case RE::WEAPON_STATE::kSheathed:
                return StanceCondition::Sheathed;
            case RE::WEAPON_STATE::kDrawn:
                break;
            default:
                // Drawing or sheathing: no stance yet. A weapon swap with the weapons out draws again (drawn ->
                // drawing -> drawn); read as Sheathed, it applied the Sheathed preset before the new weapon's.
                return std::nullopt;
        }

        const auto base = DetectBaseStance(pc);
        return pc->IsSneaking() ? IntegratedMagic::WithSneak(base) : base;
    }
}
