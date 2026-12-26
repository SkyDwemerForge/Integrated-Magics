#ifdef GetObject
    #undef GetObject
#endif

#include "Shared/InventoryUtil.h"

#include "PCH.h"

namespace IntegratedMagic {

    InventoryIndex BuildInventoryIndex(RE::PlayerCharacter* player) {
        InventoryIndex idx{};
        if (!player) return idx;

        auto inv = player->GetInventory([](RE::TESBoundObject&) { return true; });
        for (auto const& [obj, data] : inv) {
            auto* base = obj;
            auto const* entry = data.second.get();
            if (base) idx.counts[base] = data.first;
            if (!base || !entry || !entry->extraLists) continue;

            auto& vec = idx.extrasByBase[base];
            for (auto* extra : *entry->extraLists) {
                if (!extra) continue;
                vec.push_back(extra);
                if (extra->HasType(RE::ExtraDataType::kWorn) || extra->HasType(RE::ExtraDataType::kWornLeft)) {
                    idx.wornBases.insert(base);
                }
            }
        }
        return idx;
    }

    bool IsOwned(const InventoryIndex& idx, RE::TESBoundObject* base) {
        const auto it = idx.counts.find(base);
        return it != idx.counts.end() && it->second > 0;
    }

    void DropUnownedHands(const InventoryIndex& idx, ObjSnapshot& right, ObjSnapshot& left) {
        for (auto* hand : {&right, &left}) {
            if (!hand->base || IsOwned(idx, hand->base)) continue;
            MAGIC_DEBUG_LOG("[State] Restore: item {:#010x} is no longer in the inventory -> hand left empty",
                            hand->formID);
            *hand = {};
        }
        // The same one-handed weapon in both hands takes two; a two-handed one is a single item in both hands.
        if (!right.base || right.base != left.base || idx.counts.at(right.base) >= 2) return;
        const auto* weapon = right.base->As<RE::TESObjectWEAP>();
        if (!weapon || weapon->IsTwoHandedSword() || weapon->IsTwoHandedAxe() || weapon->IsBow() ||
            weapon->IsCrossbow())
            return;
        MAGIC_DEBUG_LOG("[State] Restore: only one {:#010x} left -> left hand left empty", left.formID);
        left = {};
    }

    RE::ExtraDataList* GetWornExtraForHand(RE::InventoryEntryData const* entry, bool leftHand) {
        using enum RE::ExtraDataType;
        if (!entry || !entry->extraLists) return nullptr;

        const auto preferred = leftHand ? kWornLeft : kWorn;
        RE::ExtraDataList* firstNonNull = nullptr;
        RE::ExtraDataList* anyWorn = nullptr;

        for (auto* x : *entry->extraLists) {
            if (!x) continue;
            if (!firstNonNull) firstNonNull = x;
            if (x->HasType(preferred)) return x;
            if (!anyWorn && (x->HasType(kWorn) || x->HasType(kWornLeft))) anyWorn = x;
        }
        return anyWorn ? anyWorn : firstNonNull;
    }

    RE::TESObjectWEAP* GetEquippedTwoHandedWeapon(const RE::PlayerCharacter* player) {
        if (!player) return nullptr;
        for (const bool leftHand : {false, true}) {
            auto* form = player->GetEquippedObject(leftHand);
            auto* weapon = form ? form->As<RE::TESObjectWEAP>() : nullptr;
            if (weapon && (weapon->IsBow() || weapon->IsCrossbow() || weapon->IsTwoHandedSword() ||
                           weapon->IsTwoHandedAxe()))
                return weapon;
        }
        return nullptr;
    }

    bool HasQueuedEquips(const RE::PlayerCharacter* player) {
        const auto* process = player ? player->GetActorRuntimeData().currentProcess : nullptr;
        return process && process->middleHigh && process->middleHigh->itemstoEquipUnequip;
    }

    float GetPlayerMagicka(RE::PlayerCharacter* player) {
        if (!player) return 0.0f;
        auto const* avo = player->AsActorValueOwner();
        return avo ? avo->GetActorValue(RE::ActorValue::kMagicka) : 0.0f;
    }

    float GetSpellMagickaCost(RE::PlayerCharacter* player, RE::SpellItem const* spell) {
        if (!player || !spell) return 0.0f;
        return spell->CalculateMagickaCost(player);
    }

    float GetDualCastCostMultiplier(RE::PlayerCharacter const* player, RE::SpellItem const* spell) {
        if (!player || !spell) return 2.0f;

        RE::FormID dualCastPerkID = 0;
        switch (spell->GetAssociatedSkill()) {
            using enum RE::ActorValue;
            case kAlteration:
                dualCastPerkID = 0x000153CD;
                break;
            case kConjuration:
                dualCastPerkID = 0x000153CE;
                break;
            case kDestruction:
                dualCastPerkID = 0x000153CF;
                break;
            case kIllusion:
                dualCastPerkID = 0x000153D0;
                break;
            case kRestoration:
                dualCastPerkID = 0x000153D1;
                break;
            default:
                return 2.0f;
        }
        auto* perk = RE::TESForm::LookupByID<RE::BGSPerk>(dualCastPerkID);
        return (perk && player->HasPerk(perk)) ? 2.8f : 2.0f;
    }

    RE::ActorMagicCaster* GetMagicCaster(RE::PlayerCharacter* player, RE::MagicSystem::CastingSource source) {
        if (!player) return nullptr;
        auto* mc = player->GetMagicCaster(source);
        return mc ? skyrim_cast<RE::ActorMagicCaster*>(mc) : nullptr;
    }
}
