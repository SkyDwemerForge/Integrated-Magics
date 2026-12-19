#pragma once
#include <optional>

#include "Shared/StanceType.h"

namespace Application {
    // The player's current stance for preset auto-switch (spec 022, data-model §9), ported from the fork's
    // DetectCurrentStance: werewolf, vampire lord, sheathed, then the right-hand rules, plus sneaking.
    // nullopt when there is no player, or while the weapons are being drawn or sheathed (no sample). Main thread.
    [[nodiscard]] std::optional<IntegratedMagic::StanceCondition> DetectCurrentStance();
}
