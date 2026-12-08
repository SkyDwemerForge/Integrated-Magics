#include "Domain/SlotOwnership.h"

#include "Config/Slots.h"
#include "PCH.h"
#include "Shared/Hand.h"

namespace IntegratedMagic {

    const char* ToString(OwnershipKind kind) {
        switch (kind) {
            case OwnershipKind::Spell:
                return "spell";
            case OwnershipKind::Shout:
                return "shout";
            case OwnershipKind::Power:
                return "power";
        }
        return "?";
    }

    SlotOwnership ComputeSlotOwnership(int slot) {
        SlotOwnership out{};
        const auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || !Slots::IsValidSlot(slot)) return out;

        auto markMissing = [&](const RE::TESForm* form, OwnershipKind kind, OwnershipReason reason) {
            if (reason == OwnershipReason::Owned) return false;
            out.owned = false;
            out.missingID = form->GetFormID();
            out.kind = kind;
            out.reason = reason;
            return true;
        };

        if (Slots::IsShoutSlot(slot)) {
            const auto id = Slots::GetSlotShout(slot);
            const auto* form = id ? RE::TESForm::LookupByID(id) : nullptr;
            if (!form) return out;
            if (const auto* shout = form->As<RE::TESShout>()) {
                out.assigned = true;
                markMissing(shout, OwnershipKind::Shout, PlayerCanUseShout(player, shout));
            } else if (const auto* power = form->As<RE::SpellItem>()) {
                out.assigned = true;
                markMissing(power, OwnershipKind::Power, PlayerHasSpell(player, power));
            }
            return out;
        }

        const auto rightID = Slots::GetSlotSpell(slot, Hand::Right);
        const auto leftID = Slots::GetSlotSpell(slot, Hand::Left);
        const auto* right = rightID ? RE::TESForm::LookupByID<RE::SpellItem>(rightID) : nullptr;
        const auto* left = leftID ? RE::TESForm::LookupByID<RE::SpellItem>(leftID) : nullptr;
        if (!right && !left) return out;
        out.assigned = true;

        // Every assigned spell must be owned (spec Q1); a spell in both hands is checked once.
        if (right && markMissing(right, OwnershipKind::Spell, PlayerHasSpell(player, right))) return out;
        if (left && left != right) markMissing(left, OwnershipKind::Spell, PlayerHasSpell(player, left));
        return out;
    }
}
