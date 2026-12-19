#include "UI/HudManager.h"

#include <imgui.h>

#ifdef MAGIC_DEBUG_LOGGING
#    include <algorithm>
#    include <chrono>
#endif

#include "PCH.h"
#include "UI/HudState.h"
#include "UI/PopupDrawer.h"
#include "UI/SlotDrawer.h"

namespace IntegratedMagic::HUD {

#ifdef MAGIC_DEBUG_LOGGING
    namespace {
        // Draw time of the HUD, logged every 600 frames (spec 022, quickstart section 7.8, SC-007). Debug build only.
        struct FrameTimer {
            std::chrono::steady_clock::time_point t0{std::chrono::steady_clock::now()};
            ~FrameTimer() {
                static double sum = 0.0;
                static double worst = 0.0;
                static int frames = 0;
                const double ms =
                    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
                sum += ms;
                worst = std::max(worst, ms);
                if (++frames < 600) return;
                MAGIC_DEBUG_LOG("[HUD] frame time avg={:.3f}ms max={:.3f}ms over 600 frames", sum / frames, worst);
                sum = 0.0;
                worst = 0.0;
                frames = 0;
            }
        };
    }
#endif

    void DrawHudFrame() {
#ifdef MAGIC_DEBUG_LOGGING
        const FrameTimer timer;
#endif
        if (g_hardBlocked.load()) {
            if (g_popupOpen.load()) g_popupOpen.store(false);
            return;
        }
        if (g_slotCount.load() == 0) return;

        // The Magic Menu always shows the small HUD, whatever the visibility flags, so a quick bind is seen at once.
        const bool inMagicMenu = g_inMagicMenu.load();
        if (g_hudShouldDraw.load() || inMagicMenu) {
            ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.f, 0.f});
            const bool showSmall = (!g_softBlocked.load() || inMagicMenu) && !g_popupOpen.load();
            if (showSmall) SlotDrawer::DrawSmallHUD(ImGui::GetIO());
            ImGui::PopStyleVar(2);
        }

        if (g_popupOpen.load()) PopupDrawer::DrawDetailPopup();
    }

    bool IsDetailPopupOpen() { return g_popupOpen.load(std::memory_order_relaxed); }

    void FeedMouseDelta(float dx, float dy) {
        const ImGuiIO& io = ImGui::GetIO();
        g_mousePos.x = std::clamp(g_mousePos.x + dx, 0.f, io.DisplaySize.x);
        g_mousePos.y = std::clamp(g_mousePos.y + dy, 0.f, io.DisplaySize.y);
    }

    void FeedMouseClick() { g_mouseClicked.store(true, std::memory_order_relaxed); }
    void FeedMouseRightClick() { g_mouseRightClicked.store(true, std::memory_order_relaxed); }

    bool IsHudVisible() { return g_hudVisible.load(std::memory_order_relaxed); }
    void SetHudVisible(bool v) { g_hudVisible.store(v, std::memory_order_relaxed); }
}