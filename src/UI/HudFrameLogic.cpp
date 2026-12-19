#include "UI/HudFrameLogic.h"

#include <algorithm>
#include <array>

#include "Config/ConfigAdapter.h"
#include "Config/Slots.h"
#include "Domain/SpellCooldowns.h"
#include "PCH.h"
#include "Shared/AssignService.h"
#include "Shared/Hand.h"
#include "Shared/HoveredFormState.h"
#include "Shared/HudIntents.h"
#include "Shared/KnownForms.h"
#include "Shared/SlotMutation.h"
#include "Shared/SpellClassify.h"
#include "UI/HudState.h"
#include "UI/HudView.h"

namespace IntegratedMagic::HUD {

    namespace {
        using Modifiers = Config::IInputBindings::Modifiers;
        using ViewCodes = std::array<int, kMaxViewModifiers>;

        bool HasCode(const ViewCodes& codes, int code) { return std::ranges::find(codes, code) != codes.end(); }

        // Every modifier code of a device, and the widget's one: the first whole-HUD modifier (spec 022, R4).
        void FillModifierCodes(const Modifiers& mods, int& widgetCode, ViewCodes& all) {
            widgetCode = -1;
            all.fill(-1);
            std::size_t k = 0;
            for (const auto& m : mods) {
                if (!m.Used()) continue;
                if (widgetCode < 0 && m.WholeHud()) widgetCode = m.code;
                if (!HasCode(all, m.code) && k < all.size()) all[k++] = m.code;
            }
        }

        // The modifiers that gate `slot`, other than the widget's, for the gold keycaps. None when the slot has no own
        // key on the device: it has no combo there (contracts/input-gating.md §1).
        int FillGatingCodes(const Modifiers& mods, int widgetCode, const ViewCodes& all, const std::array<int, 3>& own,
                            int slot, int slotCount, ViewCodes& out) {
            out.fill(-1);
            const bool hasOwn = std::ranges::any_of(own, [&](int c) { return c >= 0 && !HasCode(all, c); });
            if (!hasOwn) return 0;
            int count = 0;
            for (const auto& m : mods) {
                if (!m.Used() || m.code == widgetCode || !m.InRange(slot, slotCount) || HasCode(out, m.code)) continue;
                if (count < kMaxViewModifiers) out[static_cast<std::size_t>(count++)] = m.code;
            }
            return count;
        }

        void ApplySlotMutation(const SlotMutation& m) {
            if (m.leftSpell) Slots::SetSlotSpell(m.slot, Hand::Left, *m.leftSpell, true);
            if (m.rightSpell) Slots::SetSlotSpell(m.slot, Hand::Right, *m.rightSpell, true);
            if (m.shout) Slots::SetSlotShout(m.slot, *m.shout, true);
#ifdef MAGIC_DEBUG_LOGGING
            // Spec 015 (FR-004): the slot cooldown is keyed by slot number, so a reassignment keeps it. Read only.
            if (const auto s = SpellCooldowns::Get().GetSlot(m.slot)) {
                MAGIC_DEBUG_LOG("[Cooldown] slot={} spells changed -> slot cooldown kept remaining={:.1f}s/{:.1f}s",
                                m.slot, s->remainingSecs, s->totalSecs);
            }
#endif
        }
    }

    void RefreshSlotCount() { g_slotCount.store(static_cast<int>(Slots::GetSlotCount())); }

    void EvaluateAndStoreHudVisibility(bool isSlotActive) {
        const auto& hud = Config::MagicConfigAdapter::Get();
        using enum Config::HudVisibilityFlag;

        if (hud.FlagSet(Always)) {
            g_hudShouldDraw.store(true);
            return;
        }

        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) {
            g_hudShouldDraw.store(false);
            return;
        }

        bool should = false;
        if (hud.FlagSet(SlotActive) && isSlotActive) should = true;
        if (!should && hud.FlagSet(InCombat) && player->IsInCombat()) should = true;
        if (!should && hud.FlagSet(WeaponDrawn)) {
            using enum RE::WEAPON_STATE;
            const auto ws = player->AsActorState()->GetWeaponState();
            if (ws == kDrawn || ws == kWantToDraw || ws == kDrawing) should = true;
        }
        g_hudShouldDraw.store(should);
    }

    void ExecutePopupIntents() {
        for (const auto& it : DrainIntents()) {
            using HM = HoveredForm::MagicType;
            switch (it.kind) {
                case SlotIntentKind::AssignHovered: {
                    const auto t = HoveredForm::GetHoveredMagicType();
                    std::optional<SlotMutation> mutation;
                    if (t == HM::Shout || t == HM::Power) {
                        mutation = MagicAssign::ComputeShoutAssignment(it.slot);
                    } else if (t == HM::TwoHandedSpell) {
                        mutation = MagicAssign::ComputeSpellAssignment(it.slot, Hand::Left, 0u);
                    } else if (t == HM::RightOnlySpell) {
                        const auto existingLeft = Slots::GetSlotSpell(it.slot, Hand::Left);
                        mutation = MagicAssign::ComputeSpellAssignment(it.slot, Hand::Right, existingLeft);
                    } else if (t == HM::LeftOnlySpell) {
                        mutation = MagicAssign::ComputeSpellAssignment(it.slot, Hand::Left, 0u);
                    } else {
                        const auto hand = it.hoverRight ? Hand::Right : Hand::Left;
                        const auto existingLeft = (hand == Hand::Right) ? Slots::GetSlotSpell(it.slot, Hand::Left) : 0u;
                        mutation = MagicAssign::ComputeSpellAssignment(it.slot, hand, existingLeft);
                    }
                    if (mutation) ApplySlotMutation(*mutation);
                    break;
                }
                case SlotIntentKind::ClearSlot: {
                    const auto shID = Slots::GetSlotShout(it.slot);
                    const auto rID = Slots::GetSlotSpell(it.slot, Hand::Right);
                    const auto lID = Slots::GetSlotSpell(it.slot, Hand::Left);
                    const bool slotIs2H = !shID && !rID && lID &&
                                          SpellClassify::IsTwoHandedSpell(RE::TESForm::LookupByID<RE::SpellItem>(lID));

                    if (shID) {
                        ApplySlotMutation(MagicAssign::ComputeClearShout(it.slot));
                    } else if (slotIs2H) {
                        ApplySlotMutation(MagicAssign::ComputeClearHand(it.slot, Hand::Right));
                        ApplySlotMutation(MagicAssign::ComputeClearHand(it.slot, Hand::Left));
                    } else {
                        const auto hand = it.hoverRight ? Hand::Right : Hand::Left;
                        ApplySlotMutation(MagicAssign::ComputeClearHand(it.slot, hand));
                    }
                    break;
                }
                case SlotIntentKind::ClosePopup:
                    Config::MagicConfigAdapter::Get().FlushSpellSettingsIfDirty();
                    g_popupOpen.store(false);
                    break;
            }
        }
    }

    void ExecuteHotkeyAssignment(std::uint64_t justPressedMask, int slotCount) {
        if (!justPressedMask) return;
        const int n = std::min(slotCount, kMaxViewSlots);
        const auto t = HoveredForm::GetHoveredMagicType();
        using HM = HoveredForm::MagicType;
        for (int i = 0; i < n; ++i) {
            if (!(justPressedMask & (1uLL << static_cast<std::uint64_t>(i)))) continue;
            std::optional<SlotMutation> mutation;
            if (t == HM::Shout || t == HM::Power) {
                mutation = MagicAssign::ComputeShoutAssignment(i);
            } else if (t == HM::TwoHandedSpell || t == HM::LeftOnlySpell) {
                mutation = MagicAssign::ComputeSpellAssignment(i, Hand::Left, 0u);
            } else if (t == HM::RightOnlySpell) {
                const auto existingLeft = Slots::GetSlotSpell(i, Hand::Left);
                mutation = MagicAssign::ComputeSpellAssignment(i, Hand::Right, existingLeft);
            } else if (t != HM::None) {
                mutation = MagicAssign::ComputeSpellAssignment(i, Hand::Left, 0u);
            }
            if (mutation) ApplySlotMutation(*mutation);
        }
    }

    void FillHudViewFromConfig(HudView& v) {
        const auto& cfg = Config::MagicConfigAdapter::Get();
        const auto modKb = cfg.ModifierKb();
        const auto modGp = cfg.ModifierGp();
        FillModifierCodes(modKb, v.modifierKbCode, v.modifierKbCodes);
        FillModifierCodes(modGp, v.modifierGpCode, v.modifierGpCodes);

        // The lock mark per form (spec 022): the same ownership test as the slot gate (spec 018).
        const auto* player = RE::PlayerCharacter::GetSingleton();
        const auto spellOwned = [player](const RE::SpellItem* spell) {
            return !spell || !player || PlayerHasSpell(player, spell) == OwnershipReason::Owned;
        };

        const int n = std::min(v.slotCount, kMaxViewSlots);
        for (int i = 0; i < n; ++i) {
            auto& s = v.slots[i];

            const auto rID = Slots::GetSlotSpell(i, Hand::Right);
            const auto lID = Slots::GetSlotSpell(i, Hand::Left);
            const auto shID = Slots::GetSlotShout(i);

            s.rightSpellID = rID;
            s.leftSpellID = lID;
            s.shoutFormID = shID;
            s.rightSpell = rID ? RE::TESForm::LookupByID<RE::SpellItem>(rID) : nullptr;
            s.leftSpell = lID ? RE::TESForm::LookupByID<RE::SpellItem>(lID) : nullptr;
            s.isTwoHanded = !shID && !rID && s.leftSpell && SpellClassify::IsTwoHandedSpell(s.leftSpell);

            if (shID) {
                s.labelForm = RE::TESForm::LookupByID(shID);
            } else if (s.isTwoHanded) {
                s.labelForm = s.leftSpell;
            }

            s.leftOwned = spellOwned(s.leftSpell);
            s.rightOwned = spellOwned(s.rightSpell);
            s.shoutOwned = true;
            if (shID && player) {
                if (const auto* shout = s.labelForm ? s.labelForm->As<RE::TESShout>() : nullptr)
                    s.shoutOwned = PlayerCanUseShout(player, shout) == OwnershipReason::Owned;
                else if (const auto* power = s.labelForm ? s.labelForm->As<RE::SpellItem>() : nullptr)
                    s.shoutOwned = spellOwned(power);
            }

            const auto b = cfg.GetSlotBinding(i);
            s.kbCodes = {b.kb[0], b.kb[1], b.kb[2]};
            s.gpCodes = {b.gp[0], b.gp[1], b.gp[2]};
            s.gatingKbCount = FillGatingCodes(modKb, v.modifierKbCode, v.modifierKbCodes, s.kbCodes, i, v.slotCount,
                                              s.gatingKbCodes);
            s.gatingGpCount = FillGatingCodes(modGp, v.modifierGpCode, v.modifierGpCodes, s.gpCodes, i, v.slotCount,
                                              s.gatingGpCodes);
        }

        StoreHudView(v);
    }

}
