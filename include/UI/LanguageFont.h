#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// The active language's font for the HUD and popup (spec 023, contracts/menu-font.md "HUD and popup"). No ImGui
// types here, so the settings menu (SKSE Menu Framework's ImGui) and the texture pump can include it.
namespace FontLoader {

    // Sets the font and glyph text of the active language. fontFile = a file name looked up in
    // SKSE/Plugins/Fonts/, then IntegratedMagics/resources/fonts/; empty = the [Font] Path font kept from init.
    // async = false (kDataLoaded) reads the file now; async = true (a menu pick) queues the read on IconDecodeWorker
    // and does no file I/O. The next RebuildIfNeeded swaps the font in.
    void SetLanguageFont(std::string_view fontFile, std::string_view glyphText, bool async);

    // A FontFile read finished (TextureManager::PumpIconUploads). A result for a path no longer wanted is dropped.
    void OnFontBytes(const std::string& path, std::vector<std::uint8_t> bytes, bool ok);

    // True while a FontFile read is queued, so the pump keeps taking results.
    bool FontReadPending();
}
