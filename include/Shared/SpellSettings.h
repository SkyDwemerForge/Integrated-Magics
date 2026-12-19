#pragma once
#include <string>
#include <string_view>

#include "Shared/SpellType.h"

namespace IntegratedMagic {
    struct SpellSettings {
        ActivationMode mode{ActivationMode::Hold};
        bool autoAttack{true};
        // The chosen icon (spec 022): "" = automatic, "type:<stem>" = Wheeler's type icon <stem>.svg,
        // "atlas:<csvStem>/<iconName>" = an atlas sub-icon. The fork's "school:<stem>" is read as "type:<stem>".
        std::string icon;
    };

    // "school:" (fork files) becomes "type:"; every other key is kept as it is.
    inline std::string NormalizeIconKey(std::string_view key) {
        constexpr std::string_view kSchool = "school:";
        if (key.starts_with(kSchool)) return "type:" + std::string{key.substr(kSchool.size())};
        return std::string{key};
    }
}
