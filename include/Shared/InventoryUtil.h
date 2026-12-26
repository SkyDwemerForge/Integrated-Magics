#pragma once

#include "PCH.h"
#include "Shared/InventoryType.h"

namespace IntegratedMagic {

    InventoryIndex BuildInventoryIndex(RE::PlayerCharacter* player);
    [[nodiscard]] bool IsOwned(const InventoryIndex& idx, RE::TESBoundObject* base);
    // Empties the hands whose item the player no longer has: a slot that stays active in menus lets it be stored, sold
    // or dropped before the restore, and equipping it again would act on an item that is gone.
    void DropUnownedHands(const InventoryIndex& idx, ObjSnapshot& right, ObjSnapshot& left);

    [[nodiscard]] RE::ExtraDataList* GetWornExtraForHand(RE::InventoryEntryData const* entry, bool leftHand);

    // The two-handed weapon (greatsword, battleaxe, bow or crossbow) in the player's hands; staves are one-handed.
    [[nodiscard]] RE::TESObjectWEAP* GetEquippedTwoHandedWeapon(const RE::PlayerCharacter* player);
    // The game still has equips or unequips of the player to process.
    [[nodiscard]] bool HasQueuedEquips(const RE::PlayerCharacter* player);

    [[nodiscard]] float GetPlayerMagicka(RE::PlayerCharacter* player);
    [[nodiscard]] float GetSpellMagickaCost(RE::PlayerCharacter* player, RE::SpellItem const* spell);
    [[nodiscard]] float GetDualCastCostMultiplier(RE::PlayerCharacter const* player, RE::SpellItem const* spell);

    [[nodiscard]] RE::ActorMagicCaster* GetMagicCaster(RE::PlayerCharacter* player,
                                                       RE::MagicSystem::CastingSource source);
}
