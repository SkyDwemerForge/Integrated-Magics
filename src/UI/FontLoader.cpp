#include "UI/FontLoader.h"

#include <imgui.h>
#include <imgui_impl_dx11.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "Config/StyleConfig.h"
#include "PCH.h"
#include "Shared/ConfigPath.h"
#include "UI/IconDecodeWorker.h"

namespace FontLoader {

    namespace {
        using Clock = std::chrono::steady_clock;

        // A settled size is rebuilt once, so a burst of clicks on the size control costs one rebuild (spec 011, R2).
        constexpr float kFontRebuildSettleSec = 0.25f;
        // D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION.
        constexpr int kMaxAtlasSide = 16384;
        // ImGui's built-in font (ProggyClean) size, used when the font file is missing.
        constexpr float kDefaultFontSizePx = 13.f;
        // The font the mod ships, the default [Font] Path of its styles.ini (spec 022, FR-032a).
        constexpr std::string_view kBundledFontPath = R"(.\Data\SKSE\Plugins\IntegratedMagics\resources\fonts\FuturaStd-Book.otf)";
        // Atlas width with many CJK glyphs (spec 022; spec 023: more than kCjkGlyphThreshold code points at or above
        // U+2E80).
        constexpr int kCjkAtlasWidth = 4096;
        constexpr int kCjkGlyphThreshold = 256;
        constexpr int kCjkFirstCodePoint = 0x2E80;

        // The [Font] Path (or bundled) font, read once at init: rebuilds add fonts from memory, with no file I/O (R3).
        std::vector<unsigned char> g_fontData;
        // Spec 023: the active language's font, merged after the base font for the characters the base lacks (the
        // base keeps Latin and digits); empty = none.
        std::vector<unsigned char> g_languageFontData;
        float g_baseSizePx = kDefaultFontSizePx;
        // The name font size in the current atlas, 0 = no name font. A size that failed the guard stays here too, so it
        // is not retried until the size changes.
        float g_builtNamePx = 0.f;
        float g_pendingNamePx = -1.f;
        Clock::time_point g_pendingSince{};
        ImFont* g_nameFont = nullptr;

        // Spec 023: the active language's font and glyphs (data-model "FontLoader additions").
        // Where the [Font] Path (or bundled) bytes came from.
        std::string g_baseFontLabel;
        bool g_baseLoaded = false;
        // Every character of the active language's name and values; the glyph ranges built from it with the default
        // range and the [Font] Range* options. The ranges live as long as the atlas.
        std::string g_glyphText;
        ImVector<ImWchar> g_glyphRanges;
        // The language font file the active language wants, and the path the worker is reading for it (empty = none).
        std::string g_wantedFontFile;
        std::string g_wantedFontPath;
        std::size_t g_wantedCandidate = 0;

        // A font waiting for the next RebuildIfNeeded (or LoadFontsFromConfig): the language's bytes, or the base.
        struct PendingFont {
            bool active{false};
            bool useBase{true};
            std::vector<unsigned char> bytes;
            std::string path;
        };
        PendingFont g_pendingFont;
        bool g_announceFont = false;
        std::string g_announceFile;
        std::string g_announcePath;

        // The characters of the game's spell, power and shout names (AddNameGlyphs): the HUD draws them in the game's
        // language, so the mod's own text does not cover them. Function-local: nothing is allocated at DLL load.
        ImFontGlyphRangesBuilder& NameGlyphs() {
            static ImFontGlyphRangesBuilder builder;
            return builder;
        }

        std::filesystem::path PathFromUtf8(std::string_view s) {
            return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(s.data()), s.size()));
        }

        // The font folders, first found wins (research R3): the mod's resources/fonts/ (where its fonts live), then
        // SKSE/Plugins/Fonts/.
        std::vector<std::string> FontCandidates(std::string_view file) {
            std::vector<std::string> out;
            const auto& dir = IntegratedMagic::GetThisDllDir();
            const auto name = PathFromUtf8(file);
            for (const auto& p : {dir / "IntegratedMagics" / "resources" / "fonts" / name, dir / "Fonts" / name}) {
                try {
                    out.push_back(p.string());
                } catch (...) {
                    // A name the code page cannot hold cannot be opened by the worker's narrow-path read either.
                }
            }
            return out;
        }

        bool ReadFontFile(const std::string& path, std::vector<unsigned char>& out) {
            std::error_code ec;
            if (!std::filesystem::is_regular_file(path, ec)) return false;
            std::ifstream file(path, std::ios::binary);
            if (!file) return false;
            out.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
            return !out.empty();
        }

        std::string BaseFontLabel() {
            return g_baseLoaded ? g_baseFontLabel : IntegratedMagic::StyleConfig::Get().font.path;
        }

        void SetPendingBase() {
            g_pendingFont = PendingFont{.active = true, .useBase = true};
        }

        void SetPendingBytes(std::vector<unsigned char> bytes, std::string path) {
            g_pendingFont = PendingFont{.active = true, .useBase = false, .bytes = std::move(bytes), .path = std::move(path)};
        }

        void LanguageFontMissing() {
            spdlog::warn("[HUD] FontLoader: language font '{}' not found, using '{}'", g_wantedFontFile,
                         BaseFontLabel());
            SetPendingBase();
        }

        // Queues the read of the font's candidate `index` on the worker; false when there is none left.
        bool SubmitCandidate(std::size_t index) {
            const auto candidates = FontCandidates(g_wantedFontFile);
            if (index >= candidates.size()) return false;
            g_wantedCandidate = index;
            g_wantedFontPath = candidates[index];
            IntegratedMagic::IconDecodeWorker::Submit(
                {.path = g_wantedFontPath, .kind = IntegratedMagic::IconDecodeWorker::RequestKind::FontFile});
            return true;
        }

        // Moves the pending language font in (none = the base font alone). The size stays [Font] Size (FR-015).
        void ApplyPendingFont() {
            if (g_pendingFont.useBase) {
                g_languageFontData.clear();
                g_announcePath = BaseFontLabel();
                g_announceFile = g_wantedFontFile.empty() ? std::string{"none"} : g_wantedFontFile;
            } else {
                g_languageFontData = std::move(g_pendingFont.bytes);
                g_announcePath = g_pendingFont.path;
                g_announceFile = g_wantedFontFile;
            }
            g_pendingFont = PendingFont{};
            g_announceFont = true;
        }

        // Default range + the language's characters + the game's spell names + the [Font] Range* options that are on, in
        // one range list.
        void BuildGlyphRanges() {
            const auto& fc = IntegratedMagic::StyleConfig::Get().font;
            g_glyphRanges.clear();
            ImFontGlyphRangesBuilder builder;
            builder.AddRanges(GetGlyphRangesDefault());
            if (!g_glyphText.empty()) builder.AddText(g_glyphText.data(), g_glyphText.data() + g_glyphText.size());
            const auto& names = NameGlyphs().UsedChars;
            for (int i = 0; i < names.Size && i < builder.UsedChars.Size; ++i) builder.UsedChars[i] |= names[i];
            const auto add = [&](bool on, const ImWchar* ranges) {
                if (on) builder.AddRanges(ranges);
            };
            add(fc.rangePolish, GetGlyphRangesPolish());
            add(fc.rangeCyrillic, GetGlyphRangesCyrillic());
            add(fc.rangeJapanese, GetGlyphRangesJapanese());
            add(fc.rangeChineseSimplified, GetGlyphRangesChineseSimplified());
            add(fc.rangeKorean, GetGlyphRangesKorean());
            add(fc.rangeGreek, GetGlyphRangesGreek());
            builder.BuildRanges(&g_glyphRanges);
        }

        // Code points in the ranges: all of them, and those at or above U+2E80.
        std::pair<int, int> CountGlyphs() {
            int total = 0;
            int cjk = 0;
            for (int i = 0; i + 1 < g_glyphRanges.Size; i += 2) {
                const int a = g_glyphRanges[i];
                const int b = g_glyphRanges[i + 1];
                if (a == 0) break;
                total += b - a + 1;
                const int lo = std::max(a, kCjkFirstCodePoint);
                if (b >= lo) cjk += b - lo + 1;
            }
            return {total, cjk};
        }

        float WantedNamePx() {
            const auto& st = IntegratedMagic::StyleConfig::Get();
            if (!st.showSpellNamesInHud || std::abs(st.spellNameScale - 1.f) < 0.001f) return 0.f;
            return std::round(g_baseSizePx * st.spellNameScale * 2.f) / 2.f;
        }

        // The base font family at `px` (spec 023): the base font with the glyph ranges of BuildGlyphRanges, then the
        // language font merged with the same ranges. A merge never replaces a glyph the base font already has, so the
        // base keeps Latin and digits and the language font adds only what the base lacks. Returns the font.
        ImFont* AddFamily(float px) {
            auto& io = ImGui::GetIO();
            ImFont* font = nullptr;
            if (g_fontData.empty()) {
                ImFontConfig cfg;
                cfg.SizePixels = px;
                font = io.Fonts->AddFontDefault(&cfg);
            } else {
                ImFontConfig mainCfg;
                mainCfg.FontDataOwnedByAtlas = false;
                font = io.Fonts->AddFontFromMemoryTTF(g_fontData.data(), static_cast<int>(g_fontData.size()), px,
                                                      &mainCfg, g_glyphRanges.Data);
            }
            if (!g_languageFontData.empty()) {
                ImFontConfig mergeCfg;
                mergeCfg.MergeMode = true;
                mergeCfg.FontDataOwnedByAtlas = false;
                io.Fonts->AddFontFromMemoryTTF(g_languageFontData.data(), static_cast<int>(g_languageFontData.size()),
                                               px, &mergeCfg, g_glyphRanges.Data);
            }
            return font;
        }

        bool AtlasFits() {
            const auto& atlas = *ImGui::GetIO().Fonts;
            return atlas.TexWidth <= kMaxAtlasSide && atlas.TexHeight <= kMaxAtlasSide;
        }

        // Rebuilds the whole atlas. The base font is always added first, with the same parameters, so it stays the
        // default font and every other text keeps its look. The next ImGui_ImplDX11_NewFrame uploads the atlas.
        void BuildAtlas(float namePx) {
            auto& io = ImGui::GetIO();
            [[maybe_unused]] const auto start = Clock::now();

            io.Fonts->Clear();
            BuildGlyphRanges();
            // Many CJK glyphs need a wide atlas, or it grows past the size guard in height (spec 022, spec 023).
            // Without them, ImGui picks the width as before.
            [[maybe_unused]] const auto [glyphCount, cjkCount] = CountGlyphs();
            io.Fonts->TexDesiredWidth = cjkCount > kCjkGlyphThreshold ? kCjkAtlasWidth : 0;
            if (g_announceFont) {
                g_announceFont = false;
                MAGIC_DEBUG_LOG("[HUD] FontLoader: language font '{}' from '{}', {} glyph code point(s)",
                                g_announceFile, g_announcePath, glyphCount);
            }
            AddFamily(g_baseSizePx);
            g_nameFont = namePx > 0.f ? AddFamily(namePx) : nullptr;
            const bool built = io.Fonts->Build();

            if (namePx > 0.f && (!built || !AtlasFits())) {
                if (!built)
                    spdlog::warn("[HUD] FontLoader: atlas build failed (names={} px), names use the base font", namePx);
                else
                    spdlog::warn("[HUD] FontLoader: spell name font too large ({}x{}), names use the base font",
                                 io.Fonts->TexWidth, io.Fonts->TexHeight);
                io.Fonts->Clear();
                AddFamily(g_baseSizePx);
                g_nameFont = nullptr;
                io.Fonts->Build();
            }
            g_builtNamePx = namePx;

            ImGui_ImplDX11_InvalidateDeviceObjects();

            [[maybe_unused]] const auto ms =
                std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count();
            [[maybe_unused]] const std::string names = g_nameFont ? std::format("{} px", namePx) : std::string("none");
            MAGIC_DEBUG_LOG("[HUD] FontLoader: atlas built (base={} px, names={}, scale={}) {}x{} in {} ms",
                            g_baseSizePx, names, IntegratedMagic::StyleConfig::Get().spellNameScale, io.Fonts->TexWidth,
                            io.Fonts->TexHeight, ms);
        }
    }

    void LoadFontsFromConfig() {
        const auto& fc = IntegratedMagic::StyleConfig::Get().font;

        g_fontData.clear();
        const auto readFont = [](std::string_view text) {
            std::error_code ec;
            const std::filesystem::path path{text};
            if (text.empty() || !std::filesystem::is_regular_file(path, ec)) return false;
            std::ifstream file(path, std::ios::binary);
            g_fontData.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
            return !g_fontData.empty();
        };
        // A missing [Font] Path falls back to the font the mod ships, then to ImGui's own (spec 022, FR-032a).
        g_baseFontLabel = fc.path;
        if (!readFont(fc.path)) {
            if (fc.path != kBundledFontPath && readFont(kBundledFontPath)) {
                spdlog::warn("[HUD] FontLoader: font '{}' not found, using '{}'", fc.path, kBundledFontPath);
                g_baseFontLabel = kBundledFontPath;
            } else {
                spdlog::warn("[HUD] FontLoader: font '{}' not found, nor '{}': using ImGui's default font", fc.path,
                             kBundledFontPath);
                g_baseFontLabel = "ImGui's default font";
            }
        }
        // Spec 023: a language font set before this (late D3D init) is used now.
        g_baseLoaded = true;
        if (g_pendingFont.active) ApplyPendingFont();

        if (g_fontData.empty()) {
            g_baseSizePx = kDefaultFontSizePx;
            MAGIC_DEBUG_LOG("[HUD] FontLoader::LoadFontsFromConfig: font not found, using default");
        } else {
            g_baseSizePx = fc.size;
            MAGIC_DEBUG_LOG("[HUD] FontLoader::LoadFontsFromConfig: loaded font '{}' size {}", fc.path, fc.size);
        }

        // A saved size is built now, with no settle time, so it shows from the first frame.
        BuildAtlas(WantedNamePx());
        g_pendingNamePx = -1.f;
    }

    void RebuildIfNeeded() {
        if (!ImGui::GetCurrentContext()) return;

        // Spec 023: a language font swaps in at once, with no settle time.
        if (g_pendingFont.active && g_baseLoaded) {
            ApplyPendingFont();
            BuildAtlas(WantedNamePx());
            g_pendingNamePx = -1.f;
            return;
        }

        const float wanted = WantedNamePx();
        if (wanted == g_builtNamePx) {
            g_pendingNamePx = -1.f;
            return;
        }

        const auto now = Clock::now();
        if (wanted != g_pendingNamePx) {
            g_pendingNamePx = wanted;
            g_pendingSince = now;
            return;
        }

        if (std::chrono::duration<float>(now - g_pendingSince).count() < kFontRebuildSettleSec) return;

        BuildAtlas(wanted);
        g_pendingNamePx = -1.f;
    }

    ImFont* SpellNameFont() { return g_nameFont; }

    void AddNameGlyphs(std::string_view name) {
        if (!name.empty()) NameGlyphs().AddText(name.data(), name.data() + name.size());
    }

    void SetLanguageFont(std::string_view fontFile, std::string_view glyphText, bool async) {
        g_glyphText.assign(glyphText);
        g_wantedFontFile.assign(fontFile);
        g_wantedFontPath.clear();  // a read still running for an older switch is dropped
        g_wantedCandidate = 0;
        if (fontFile.empty()) {
            SetPendingBase();
            return;
        }
        if (async) {
            if (!SubmitCandidate(0)) LanguageFontMissing();
            return;
        }
        for (const auto& path : FontCandidates(fontFile)) {
            std::vector<unsigned char> bytes;
            if (ReadFontFile(path, bytes)) {
                SetPendingBytes(std::move(bytes), path);
                return;
            }
        }
        LanguageFontMissing();
    }

    void OnFontBytes(const std::string& path, std::vector<std::uint8_t> bytes, bool ok) {
        if (g_wantedFontPath.empty() || path != g_wantedFontPath) return;  // a newer switch wants another font
        g_wantedFontPath.clear();
        if (ok && !bytes.empty()) {
            SetPendingBytes(std::move(bytes), path);
            return;
        }
        if (SubmitCandidate(g_wantedCandidate + 1)) return;
        LanguageFontMissing();
    }

    bool FontReadPending() { return !g_wantedFontPath.empty(); }

}
