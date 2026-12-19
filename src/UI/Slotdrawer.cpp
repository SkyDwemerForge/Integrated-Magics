#include "UI/SlotDrawer.h"

#include <imgui.h>

#include <chrono>
#include <cmath>
#include <numbers>

#include "Config/StyleConfig.h"
#include "PCH.h"
#include "Shared/Hand.h"
#include "UI/HudState.h"
#include "UI/HudTextUtil.h"
#include "UI/HudView.h"
#include "UI/KeyBadge.h"
#include "UI/PolyFill.h"
#include "UI/SlotAnimator.h"
#include "UI/SlotLayout.h"
#include "UI/TextureManager.h"
#include "imgui_internal.h"

namespace IntegratedMagic::HUD::SlotDrawer {

    namespace {
        constexpr float kPI = std::numbers::pi_v<float>;
        constexpr float kGlowPad = 16.f;

        constexpr const char* kHudWindowID = "##IMAGIC_HUD";

        inline const StyleConfig& Style() { return StyleConfig::Get(); }

        inline float Length2D(float x, float y) { return std::sqrt(x * x + y * y); }

        inline void Normalize2D(float& x, float& y) {
            const float len = Length2D(x, y);
            if (len > 0.0001f) {
                x /= len;
                y /= len;
            }
        }

        inline ImVec2 ClampCrackPointToSlotShape(ImVec2 p, float insetScale = 0.86f) {
            const auto& st = Style();

            if (st.slotShape.useCustomShape && st.slotShape.vertices.size() >= 3) {
                float dx = p.x;
                float dy = p.y;
                const float len = Length2D(dx, dy);
                if (len <= 0.0001f) return {0.f, 0.f};

                const float ux = dx / len;
                const float uy = dy / len;

                float bestT = 1.0e9f;
                const auto& verts = st.slotShape.vertices;
                const int n = static_cast<int>(verts.size());

                for (int i = 0; i < n; ++i) {
                    const auto& a = verts[i];
                    const auto& b = verts[(i + 1) % n];

                    const float ex = b.x - a.x;
                    const float ey = b.y - a.y;

                    const float det = ex * (-uy) - ey * (-ux);
                    if (std::abs(det) < 1e-6f) continue;

                    const float rhsx = -a.x;
                    const float rhsy = -a.y;

                    const float s = (rhsx * (-uy) - rhsy * (-ux)) / det;
                    const float t = (ex * rhsy - ey * rhsx) / det;

                    if (s >= 0.f && s <= 1.f && t > 0.f) {
                        bestT = std::min(bestT, t);
                    }
                }

                if (bestT < 1.0e8f) {
                    const float maxLen = bestT * insetScale;
                    if (len > maxLen) {
                        dx = ux * maxLen;
                        dy = uy * maxLen;
                    }
                }

                return {dx, dy};
            }

            switch (st.slotCornerStyle) {
                using enum IntegratedMagic::CornerStyle;

                case Square: {
                    const float m = insetScale;
                    return {std::clamp(p.x, -m, m), std::clamp(p.y, -m, m)};
                }

                case Notched:
                case Chamfered: {
                    const float m = insetScale * 0.82f;
                    return {std::clamp(p.x, -m, m), std::clamp(p.y, -m, m)};
                }

                case Round:
                default: {
                    const float len = Length2D(p.x, p.y);
                    const float maxLen = insetScale;
                    if (len > maxLen && len > 0.0001f) {
                        const float k = maxLen / len;
                        return {p.x * k, p.y * k};
                    }
                    return p;
                }
            }
        }

        ImU32 SchoolGlow(RE::ActorValue av) {
            const auto& st = Style();
            switch (av) {
                using enum RE::ActorValue;
                case kAlteration:
                    return st.alterationGlow;
                case kConjuration:
                    return st.conjurationGlow;
                case kDestruction:
                    return st.destructionGlow;
                case kIllusion:
                    return st.illusionGlow;
                case kRestoration:
                    return st.restorationGlow;
                default:
                    return st.defaultGlow;
            }
        }

        // The active-slot glow color of a spell's school; transparent for an empty hand.
        ImU32 SpellGlow(RE::SpellItem const* spell) {
            if (!spell) return IM_COL32(0, 0, 0, 0);
            const auto* fx = spell->GetCostliestEffectItem();
            if (!fx || !fx->baseEffect) return SchoolGlow(RE::ActorValue::kNone);
            auto av = fx->baseEffect->GetMagickSkill();
            if (av == RE::ActorValue::kNone) av = fx->baseEffect->data.primaryAV;
            return SchoolGlow(av);
        }

        ImVec2 ComputeHudCenter(const ImGuiIO& io, ImVec2 halfSize) {
            const float W = io.DisplaySize.x;
            const float H = io.DisplaySize.y;
            const auto& st = Style();
            const float mx = halfSize.x + 4.f;
            const float my = halfSize.y + 4.f;
            const float ox = st.hudOffsetX;
            const float oy = st.hudOffsetY;

            switch (st.hudAnchor) {
                using enum HudAnchor;
                case TopLeft:
                    return {mx + ox, my + oy};
                case TopCenter:
                    return {W * 0.5f + ox, my + oy};
                case TopRight:
                    return {W - mx + ox, my + oy};
                case MiddleLeft:
                    return {mx + ox, H * 0.5f + oy};
                case Center:
                    return {W * 0.5f + ox, H * 0.5f + oy};
                case MiddleRight:
                    return {W - mx + ox, H * 0.5f + oy};
                case BottomLeft:
                    return {mx + ox, H - my + oy};
                case BottomCenter:
                    return {W * 0.5f + ox, H - my + oy};
                case BottomRight:
                default:
                    return {W - mx + ox, H - my + oy};
            }
        }

        const TextureManager::Image& ResolveModifierIcon(const HudView& v) {
            static const TextureManager::Image kEmpty{};
            const auto& st = StyleConfig::Get();

            if (st.buttonIconType == ButtonIconType::Keyboard) {
                if (v.modifierKbCode < 0) return kEmpty;
                return TextureManager::GetKeyboardIcon(v.modifierKbCode);
            }
            if (v.modifierGpCode < 0) return kEmpty;
            return TextureManager::GetGamepadButtonIcon(v.modifierGpCode, st.buttonIconType);
        }

        // One keycap of a slot's hotkey row: up to 4 gating modifiers and 3 own keys (spec 022).
        struct Keycap {
            bool isGamepad{};
            int code{-1};
            bool gold{};
            const TextureManager::Image* image{};  // nullptr: drawn as text (keyboard/mouse only)
        };
        constexpr int kMaxKeycaps = 7;

        // Adds a keycap. A keyboard/mouse key without an image keeps its place and is drawn as its name (FR-006); a
        // gamepad button without an image is left out, as before.
        void AddKeycap(Keycap (&out)[kMaxKeycaps], int& count, bool isGamepad, int code, bool gold,
                       ButtonIconType iconType) {
            if (code < 0 || count >= kMaxKeycaps) return;
            const auto& img = isGamepad ? TextureManager::GetGamepadButtonIcon(code, iconType)
                                        : TextureManager::GetKeyboardIcon(code);
            if (!img.valid() && isGamepad) return;
            out[count++] = {isGamepad, code, gold, img.valid() ? &img : nullptr};
        }

        void DrawKeycap(ImDrawList* dl, const Keycap& k, ImVec2 mn, ImVec2 mx, ImU32 tint) {
            if (k.image) {
                dl->AddImage(reinterpret_cast<ImTextureID>(k.image->texture), mn, mx, {k.image->u0, k.image->v0},
                             {k.image->u1, k.image->v1}, tint);
                return;
            }
            const auto compact = KeyBadge::CompactName(k.code);
            if (!compact.empty()) {
                KeyBadge::DrawKeyText(dl, mn, mx, compact, tint);
            } else {
                KeyBadge::DrawKeyText(dl, mn, mx, KeyBadge::KeyName(k.code, !k.isGamepad), tint);
            }
        }

        // Gold tint of the modifier keycaps, with the row's alpha.
        ImU32 KeycapTint(bool gold, int alpha) {
            return gold ? IM_COL32(255, 180, 0, alpha) : IM_COL32(255, 255, 255, alpha);
        }

        // A slot's keycap row on the displayed device (spec 022, R4): its gating modifiers in gold, then its own keys.
        // A modifier is never drawn among the own keys. The widget's whole-HUD modifier is drawn on the slot too
        // (gold) when the widget does not show it: in the popup, or with the widget set to Never.
        int CollectSlotKeycaps(const SlotView& s, const HudView& v, bool includeWidgetModifier,
                               Keycap (&out)[kMaxKeycaps]) {
            const auto iconType = StyleConfig::Get().buttonIconType;
            const bool kb = (iconType == ButtonIconType::Keyboard);
            const auto& own = kb ? s.kbCodes : s.gpCodes;
            const auto& modifiers = kb ? v.modifierKbCodes : v.modifierGpCodes;
            const auto isModifier = [&](int c) { return std::ranges::find(modifiers, c) != modifiers.end(); };

            if (!std::ranges::any_of(own, [&](int c) { return c >= 0 && !isModifier(c); })) return 0;

            int count = 0;
            const int widgetCode = kb ? v.modifierKbCode : v.modifierGpCode;
            if (includeWidgetModifier) AddKeycap(out, count, !kb, widgetCode, true, iconType);
            const auto& gating = kb ? s.gatingKbCodes : s.gatingGpCodes;
            const int gatingCount = kb ? s.gatingKbCount : s.gatingGpCount;
            for (int k = 0; k < gatingCount; ++k)
                AddKeycap(out, count, !kb, gating[static_cast<std::size_t>(k)], true, iconType);
            for (const int c : own)
                if (!isModifier(c)) AddKeycap(out, count, !kb, c, false, iconType);
            return count;
        }
    }

    inline ImU32 LerpColor(ImU32 a, ImU32 b, float t) {
        const auto l8 = [](ImU32 ca, ImU32 cb, float tt) {
            return ca + static_cast<int>((static_cast<int>(cb) - static_cast<int>(ca)) * tt);
        };
        return IM_COL32(l8(a & 0xFF, b & 0xFF, t), l8((a >> 8) & 0xFF, (b >> 8) & 0xFF, t),
                        l8((a >> 16) & 0xFF, (b >> 16) & 0xFF, t), l8((a >> 24) & 0xFF, (b >> 24) & 0xFF, t));
    }

    void FillSlotShapeGradient(ImDrawList* dl, ImVec2 center, float r) {
        const auto& st = Style();
        const ImU32 gStart = st.slotGradientStart;
        const ImU32 gEnd = st.slotGradientEnd;

        const auto& shape = st.slotShape;
        std::vector<ImVec2> pts;
        if (shape.vertices.size() >= 3) {
            pts.reserve(shape.vertices.size());
            for (const auto& v : shape.vertices) pts.push_back({center.x + v.x * r, center.y + v.y * r});
        } else {
            constexpr int kSeg = 48;
            pts.reserve(kSeg);
            for (int i = 0; i < kSeg; ++i) {
                const float a = 2.f * kPI * static_cast<float>(i) / kSeg;
                pts.push_back({center.x + std::cos(a) * r, center.y + std::sin(a) * r});
            }
        }
        const auto n = static_cast<int>(pts.size());
        if (n < 3) return;

        ImU32 centerCol;
        std::vector<ImU32> edgeCol(n);

        if (st.slotGradientType == GradientType::Radial) {
            const ImVec2 gc = {center.x, center.y - st.slotGradientRadialOffset * r};
            centerCol = gStart;
            for (int i = 0; i < n; ++i) {
                const float dx = pts[i].x - gc.x;
                const float dy = pts[i].y - gc.y;
                const float dist = std::sqrt(dx * dx + dy * dy);
                const float t = std::clamp(dist / r, 0.f, 1.f);
                edgeCol[i] = LerpColor(gStart, gEnd, t);
            }

            const ImVec2 uv = dl->_Data->TexUvWhitePixel;
            dl->PrimReserve(n * 3, n * 3);
            for (int i = 0; i < n; ++i) {
                const int j = (i + 1) % n;
                dl->PrimVtx(gc, uv, centerCol);
                dl->PrimVtx(pts[i], uv, edgeCol[i]);
                dl->PrimVtx(pts[j], uv, edgeCol[j]);
            }
        } else {
            const float rad = st.slotGradientAngle * kPI / 180.f;
            const float ax = std::cos(rad);
            const float ay = std::sin(rad);
            float minP = 0.f;
            float maxP = 0.f;
            std::vector<float> proj(n);
            for (int i = 0; i < n; ++i) {
                proj[i] = (pts[i].x - center.x) * ax + (pts[i].y - center.y) * ay;
                minP = std::min(minP, proj[i]);
                maxP = std::max(maxP, proj[i]);
            }
            const float range = maxP - minP;
            const float centerProj = 0.f;
            const float ct = (range > 0.f) ? (centerProj - minP) / range : 0.5f;
            centerCol = LerpColor(gStart, gEnd, std::clamp(ct, 0.f, 1.f));
            for (int i = 0; i < n; ++i) {
                const float t = (range > 0.f) ? (proj[i] - minP) / range : 0.5f;
                edgeCol[i] = LerpColor(gStart, gEnd, std::clamp(t, 0.f, 1.f));
            }
            const ImVec2 uv = dl->_Data->TexUvWhitePixel;
            dl->PrimReserve(n * 3, n * 3);
            for (int i = 0; i < n; ++i) {
                const int j = (i + 1) % n;
                dl->PrimVtx(center, uv, centerCol);
                dl->PrimVtx(pts[i], uv, edgeCol[i]);
                dl->PrimVtx(pts[j], uv, edgeCol[j]);
            }
        }
    }

    ImU32 ComputeIconTint() {
        const auto& st = Style();
        const float alpha = st.iconAlpha / 255.f;
        return IM_COL32(255, 255, 255, static_cast<int>(alpha * 255.f));
    }

    void PathSlotShape(ImDrawList* dl, ImVec2 center, float r) {
        const auto& st = Style();
        const auto& shape = st.slotShape;
        if (shape.useCustomShape && shape.vertices.size() >= 3) {
            for (const auto& v : shape.vertices) dl->PathLineTo({center.x + v.x * r, center.y + v.y * r});
        } else {
            switch (st.slotCornerStyle) {
                using enum IntegratedMagic::CornerStyle;
                case Square:
                    dl->PathRect({center.x - r, center.y - r}, {center.x + r, center.y + r}, 0.f);
                    break;
                case Notched:
                case Chamfered: {
                    const float c = std::clamp(st.slotCornerSize, 0.f, r * 0.8f);
                    dl->PathLineTo({center.x - r + c, center.y - r});
                    dl->PathLineTo({center.x + r - c, center.y - r});
                    dl->PathLineTo({center.x + r, center.y - r + c});
                    dl->PathLineTo({center.x + r, center.y + r - c});
                    dl->PathLineTo({center.x + r - c, center.y + r});
                    dl->PathLineTo({center.x - r + c, center.y + r});
                    dl->PathLineTo({center.x - r, center.y + r - c});
                    dl->PathLineTo({center.x - r, center.y - r + c});
                    break;
                }
                case Round:
                default: {
                    // Stop one segment short of 2*pi, as ImGui's AddCircle does: an arc to 2*pi repeats the first
                    // point, and the closed stroke's zero-length last segment drew a notch on the right side.
                    constexpr int kSegs = 48;
                    constexpr float kMax = 2.f * kPI * static_cast<float>(kSegs - 1) / static_cast<float>(kSegs);
                    dl->PathArcTo(center, r, 0.f, kMax, kSegs - 1);
                    break;
                }
            }
        }
    }

    void FillSlotShape(ImDrawList* dl, ImVec2 center, float r, ImU32 col) {
        const auto& st = Style();

        if (st.slotGradientType != GradientType::None) {
            FillSlotShapeGradient(dl, center, r);
            return;
        }
        const auto& shape = st.slotShape;
        if (shape.useCustomShape && shape.vertices.size() >= 3) {
            if (PolyFill::IsConvex(shape.vertices)) {
                for (const auto& v : shape.vertices) dl->PathLineTo({center.x + v.x * r, center.y + v.y * r});
                dl->PathFillConvex(col);
            } else {
                for (const auto& t : PolyFill::Triangulate(shape.vertices, center.x, center.y, r))
                    dl->AddTriangleFilled({t.ax, t.ay}, {t.bx, t.by}, {t.cx, t.cy}, col);
            }
        } else {
            PathSlotShape(dl, center, r);
            dl->PathFillConvex(col);
        }
    }

    void StrokeSlotShape(ImDrawList* dl, ImVec2 center, float r, ImU32 col, float thickness) {
        PathSlotShape(dl, center, r);
        dl->PathStroke(col, ImDrawFlags_Closed, thickness);
    }

    void DrawGlowShape(ImDrawList* dl, ImVec2 c, float r, ImU32 glowCol) {
        const auto& st = Style();
        const ImU32 base = glowCol & 0x00FFFFFFu;
        const auto baseA = static_cast<int>(((glowCol >> 24) & 0xFF) * std::clamp(st.glowIntensity, 0.f, 2.f));
        if (baseA == 0) return;

        const int n = std::clamp(static_cast<int>(st.glowLayers), 1, 5);
        const float step = std::max(0.5f, st.glowRadius);
        const bool custom = st.slotShape.useCustomShape && st.slotShape.vertices.size() >= 3;

        if (st.glowStyle == GlowStyle::Fill || st.glowStyle == GlowStyle::Both) {
            const ImU32 fillCol = base | (static_cast<ImU32>(baseA / 4) << 24);
            const float fillR = r + step * static_cast<float>(n);
            if (custom) {
                for (const auto& t : PolyFill::Triangulate(st.slotShape.vertices, c.x, c.y, fillR))
                    dl->AddTriangleFilled({t.ax, t.ay}, {t.bx, t.by}, {t.cx, t.cy}, fillCol);
            } else {
                PathSlotShape(dl, c, fillR);
                dl->PathFillConvex(fillCol);
            }
        }

        if (st.glowStyle == GlowStyle::Ring || st.glowStyle == GlowStyle::Both) {
            for (int i = n; i >= 1; --i) {
                const ImU32 layer = base | (static_cast<ImU32>(baseA / (i + 1)) << 24);
                const float layerR = r + static_cast<float>(i) * step;
                if (custom)
                    StrokeSlotShape(dl, c, layerR, layer, 1.2f);
                else
                    dl->AddCircle(c, layerR, layer, 48, 1.2f);
            }
        }
    }

    void DrawGlow(ImDrawList* dl, ImVec2 c, float r, ImU32 glowCol) {
        const ImU32 base = glowCol & 0x00FFFFFFu;
        const auto baseA = static_cast<int>((glowCol >> 24) & 0xFF);
        for (int i = 5; i >= 1; --i) {
            const ImU32 layer = base | (static_cast<ImU32>(baseA / (i + 1)) << 24);
            dl->AddCircle(c, r + static_cast<float>(i) * 2.5f, layer, 48, 1.2f);
        }
    }

    void DrawSpellIcon(ImDrawList* dl, const RE::SpellItem* spell, float cx, float cy, float iconSize) {
        const auto& img = TextureManager::GetSpellIcon(spell);
        if (!img.valid()) return;
        const float half = iconSize * 0.5f;
        dl->AddImage(reinterpret_cast<ImTextureID>(img.texture), {cx - half, cy - half}, {cx + half, cy + half},
                     {img.u0, img.v0}, {img.u1, img.v1}, ComputeIconTint());
    }

    void DrawCrackOverlay(ImDrawList* dl, ImVec2 center, float r) {
        struct CrackPoint {
            float x, y;
        };

        struct Crack {
            CrackPoint pts[8];
            int count;
            float thickness;
            ImU32 color;
        };

        static constexpr ImU32 kStrong = IM_COL32(255, 255, 255, 95);
        static constexpr ImU32 kMedium = IM_COL32(255, 255, 255, 72);
        static constexpr ImU32 kFaint = IM_COL32(255, 255, 255, 42);

        static constexpr Crack kCracks[] = {
            {{{0.00f, 0.00f},
              {-0.05f, -0.09f},
              {-0.02f, -0.18f},
              {0.06f, -0.16f},
              {0.10f, -0.06f},
              {0.07f, 0.02f},
              {0.00f, 0.00f}},
             7,
             1.6f,
             kStrong},
            {{{0.00f, 0.00f}, {-0.09f, -0.02f}, {-0.14f, -0.09f}, {-0.11f, -0.17f}, {-0.04f, -0.19f}},
             5,
             1.4f,
             kStrong},
            {{{0.00f, 0.00f}, {0.10f, -0.02f}, {0.16f, -0.09f}, {0.13f, -0.17f}, {0.06f, -0.19f}}, 5, 1.4f, kStrong},
            {{{0.00f, 0.00f}, {-0.05f, 0.09f}, {-0.03f, 0.18f}, {0.05f, 0.20f}, {0.10f, 0.12f}, {0.07f, 0.04f}},
             6,
             1.4f,
             kStrong},
            {{{0.00f, 0.00f}, {-0.05f, -0.16f}, {-0.12f, -0.32f}, {-0.22f, -0.50f}, {-0.32f, -0.66f}, {-0.41f, -0.82f}},
             6,
             1.5f,
             kStrong},
            {{{0.00f, 0.00f}, {0.08f, -0.16f}, {0.18f, -0.31f}, {0.30f, -0.48f}, {0.41f, -0.64f}, {0.51f, -0.84f}},
             6,
             1.5f,
             kStrong},
            {{{0.00f, 0.00f}, {-0.17f, -0.01f}, {-0.34f, -0.02f}, {-0.53f, -0.05f}, {-0.70f, -0.08f}, {-0.88f, -0.12f}},
             6,
             1.5f,
             kStrong},
            {{{0.00f, 0.00f}, {0.16f, 0.03f}, {0.33f, 0.08f}, {0.51f, 0.15f}, {0.68f, 0.22f}, {0.87f, 0.30f}},
             6,
             1.5f,
             kStrong},
            {{{0.00f, 0.00f}, {-0.03f, 0.16f}, {-0.06f, 0.33f}, {-0.10f, 0.50f}, {-0.13f, 0.68f}, {-0.16f, 0.88f}},
             6,
             1.5f,
             kStrong},
            {{{0.00f, 0.00f}, {0.08f, 0.13f}, {0.17f, 0.26f}, {0.27f, 0.40f}, {0.38f, 0.56f}, {0.49f, 0.73f}},
             6,
             1.5f,
             kStrong},
            {{{0.00f, 0.00f}, {-0.10f, 0.12f}, {-0.21f, 0.25f}, {-0.34f, 0.39f}, {-0.46f, 0.53f}, {-0.58f, 0.69f}},
             6,
             1.5f,
             kStrong},
            {{{0.00f, 0.00f}, {0.03f, -0.17f}, {0.07f, -0.34f}, {0.11f, -0.52f}, {0.16f, -0.69f}, {0.20f, -0.88f}},
             6,
             1.5f,
             kStrong},
            {{{-0.12f, -0.32f}, {-0.22f, -0.35f}, {-0.31f, -0.39f}, {-0.40f, -0.45f}}, 4, 1.2f, kMedium},
            {{{-0.12f, -0.32f}, {-0.08f, -0.42f}, {-0.04f, -0.51f}, {0.00f, -0.60f}}, 4, 1.1f, kMedium},
            {{{0.18f, -0.31f}, {0.28f, -0.35f}, {0.37f, -0.40f}, {0.46f, -0.47f}}, 4, 1.2f, kMedium},
            {{{0.18f, -0.31f}, {0.15f, -0.42f}, {0.13f, -0.51f}, {0.12f, -0.60f}}, 4, 1.1f, kMedium},
            {{{-0.34f, -0.02f}, {-0.43f, -0.10f}, {-0.51f, -0.18f}, {-0.60f, -0.25f}}, 4, 1.2f, kMedium},
            {{{-0.53f, -0.05f}, {-0.62f, 0.02f}, {-0.72f, 0.09f}, {-0.81f, 0.15f}}, 4, 1.1f, kMedium},
            {{{0.33f, 0.08f}, {0.42f, 0.00f}, {0.51f, -0.06f}, {0.61f, -0.12f}}, 4, 1.2f, kMedium},
            {{{0.51f, 0.15f}, {0.57f, 0.24f}, {0.64f, 0.33f}, {0.72f, 0.41f}}, 4, 1.1f, kMedium},
            {{{-0.06f, 0.33f}, {-0.15f, 0.40f}, {-0.24f, 0.48f}, {-0.33f, 0.56f}}, 4, 1.2f, kMedium},
            {{{-0.10f, 0.50f}, {-0.05f, 0.60f}, {-0.02f, 0.69f}, {0.02f, 0.79f}}, 4, 1.1f, kMedium},
            {{{0.17f, 0.26f}, {0.28f, 0.24f}, {0.39f, 0.23f}, {0.50f, 0.23f}}, 4, 1.2f, kMedium},
            {{{0.38f, 0.56f}, {0.35f, 0.65f}, {0.32f, 0.74f}, {0.30f, 0.83f}}, 4, 1.1f, kMedium},
            {{{-0.21f, 0.25f}, {-0.31f, 0.22f}, {-0.40f, 0.17f}, {-0.49f, 0.11f}}, 4, 1.2f, kMedium},
            {{{-0.34f, 0.39f}, {-0.42f, 0.46f}, {-0.49f, 0.53f}, {-0.56f, 0.62f}}, 4, 1.1f, kMedium},
            {{{0.07f, -0.34f}, {-0.01f, -0.38f}, {-0.09f, -0.42f}, {-0.17f, -0.47f}}, 4, 1.2f, kMedium},
            {{{0.11f, -0.52f}, {0.19f, -0.58f}, {0.27f, -0.64f}, {0.35f, -0.71f}}, 4, 1.1f, kMedium},
            {{{-0.05f, -0.09f}, {-0.11f, -0.13f}, {-0.16f, -0.18f}}, 3, 1.0f, kMedium},
            {{{-0.05f, -0.09f}, {-0.06f, -0.16f}, {-0.08f, -0.23f}}, 3, 1.0f, kMedium},
            {{{0.06f, -0.16f}, {0.13f, -0.20f}, {0.19f, -0.25f}}, 3, 1.0f, kMedium},
            {{{0.06f, -0.16f}, {0.08f, -0.24f}, {0.10f, -0.31f}}, 3, 1.0f, kMedium},
            {{{-0.05f, 0.09f}, {-0.12f, 0.15f}, {-0.18f, 0.21f}}, 3, 1.0f, kMedium},
            {{{0.05f, 0.20f}, {0.11f, 0.27f}, {0.17f, 0.33f}}, 3, 1.0f, kMedium},
            {{{0.07f, 0.04f}, {0.15f, 0.06f}, {0.23f, 0.09f}}, 3, 1.0f, kMedium},
            {{{-0.09f, -0.02f}, {-0.16f, -0.04f}, {-0.24f, -0.06f}}, 3, 1.0f, kMedium},
            {{{-0.03f, 0.18f}, {-0.05f, 0.25f}, {-0.07f, 0.32f}}, 3, 1.0f, kMedium},
            {{{0.10f, 0.12f}, {0.17f, 0.15f}, {0.24f, 0.20f}}, 3, 1.0f, kMedium},
            {{{-0.41f, -0.82f}, {-0.48f, -0.90f}, {-0.54f, -0.98f}}, 3, 0.9f, kFaint},
            {{{0.51f, -0.84f}, {0.58f, -0.92f}, {0.65f, -1.00f}}, 3, 0.9f, kFaint},
            {{{-0.88f, -0.12f}, {-0.98f, -0.16f}, {-1.08f, -0.20f}}, 3, 0.9f, kFaint},
            {{{0.87f, 0.30f}, {0.97f, 0.35f}, {1.08f, 0.40f}}, 3, 0.9f, kFaint},
            {{{-0.16f, 0.88f}, {-0.18f, 0.98f}, {-0.20f, 1.08f}}, 3, 0.9f, kFaint},
            {{{0.49f, 0.73f}, {0.56f, 0.82f}, {0.63f, 0.92f}}, 3, 0.9f, kFaint},
            {{{-0.58f, 0.69f}, {-0.65f, 0.78f}, {-0.72f, 0.88f}}, 3, 0.9f, kFaint},
            {{{0.20f, -0.88f}, {0.23f, -0.98f}, {0.26f, -1.08f}}, 3, 0.9f, kFaint},
        };

        for (const auto& crack : kCracks) {
            ImVec2 pts[8];

            for (int i = 0; i < crack.count; ++i) {
                ImVec2 local = {crack.pts[i].x, crack.pts[i].y};
                local = ClampCrackPointToSlotShape(local, 0.84f);
                pts[i] = {center.x + local.x * r, center.y + local.y * r};
            }

            const float thicknessScale = std::clamp(r / 32.0f, 0.85f, 1.75f);
            dl->AddPolyline(pts, crack.count, crack.color, 0, crack.thickness * thicknessScale);
        }
    }

    static ImU32 MulAlpha(ImU32 col, float alphaMul) {
        alphaMul = std::clamp(alphaMul, 0.0f, 1.0f);
        const auto a = static_cast<int>(((col >> 24) & 0xFF) * alphaMul);
        return (col & 0x00FFFFFFu) | (static_cast<ImU32>(a) << 24);
    }

    void DrawSpellIconTinted(ImDrawList* dl, const RE::SpellItem* spell, float cx, float cy, float iconSize,
                             ImU32 tint) {
        const auto& img = TextureManager::GetSpellIcon(spell);
        if (!img.valid()) return;
        const float half = iconSize * 0.5f;
        dl->AddImage(reinterpret_cast<ImTextureID>(img.texture), {cx - half, cy - half}, {cx + half, cy + half},
                     {img.u0, img.v0}, {img.u1, img.v1}, tint);
    }

    SlotLocks LocksFor(const SlotView& s) {
        // A two-handed spell is drawn as the full-slot icon (its ID goes in the shout argument).
        return {!s.leftOwned, !s.rightOwned, s.isTwoHanded ? !s.leftOwned : !s.shoutOwned};
    }

    void DrawLockedOverlay(ImDrawList* dl, ImVec2 center, float size, ImU32 color) {
        const float r = size;
        dl->AddCircleFilled(center, r, IM_COL32(0, 0, 0, 70));

        const ImU32 body = IM_COL32(56, 40, 18, 245);
        const ImU32 keyhole = IM_COL32(22, 16, 8, 255);

        dl->AddRectFilled({center.x - r * 0.55f, center.y - r * 0.02f}, {center.x + r * 0.55f, center.y + r * 0.62f},
                          body, r * 0.16f);
        dl->AddRect({center.x - r * 0.55f, center.y - r * 0.02f}, {center.x + r * 0.55f, center.y + r * 0.62f}, color,
                    r * 0.16f, 0, r * 0.08f);

        dl->PathArcTo({center.x, center.y - r * 0.02f}, r * 0.40f, std::numbers::pi_v<float>,
                      2.f * std::numbers::pi_v<float>, 24);
        dl->PathStroke(color, 0, r * 0.16f);

        dl->AddCircleFilled({center.x, center.y + r * 0.28f}, r * 0.09f, keyhole, 12);
        dl->AddLine({center.x, center.y + r * 0.28f}, {center.x, center.y + r * 0.45f}, keyhole, r * 0.05f);
    }

    namespace {
        constexpr ImU32 kLockColor = IM_COL32(232, 196, 120, 255);

        // Where the icons of a slot are drawn; DrawSlotContent and DrawSlotLocks share it.
        struct IconCells {
            enum class Kind { Empty, Full, Single, Offset, Grid } kind{Kind::Empty};
            const RE::SpellItem* single{};
        };

        IconCells SlotIconCells(RE::SpellItem const* rSpell, RE::SpellItem const* lSpell, RE::FormID shoutFormID,
                                bool forceOffset) {
            using enum IconCells::Kind;
            if (shoutFormID) return {Full, nullptr};
            if (!rSpell && !lSpell) return {Empty, nullptr};
            const bool sameSpell = rSpell && lSpell && (rSpell->GetFormID() == lSpell->GetFormID());
            const bool onlyOne = (rSpell != nullptr) != (lSpell != nullptr);
            // Two different spells as a 2x2 grid (spec 022, opt-in); off = the 1.7.2 drawing.
            if (Style().twoSpellGrid && rSpell && lSpell && !sameSpell) return {Grid, nullptr};
            if (!forceOffset && (sameSpell || onlyOne)) return {Single, rSpell ? rSpell : lSpell};
            return {Offset, nullptr};
        }

        void DrawSlotLocks(ImDrawList* dl, ImVec2 center, float r, RE::SpellItem const* rSpell,
                           RE::SpellItem const* lSpell, RE::FormID shoutFormID, bool forceOffset,
                           const SlotLocks& locks) {
            if (!locks.left && !locks.right && !locks.shout) return;
            const auto& st = Style();
            const float iconSize = r * st.iconSizeFactor;
            const auto cells = SlotIconCells(rSpell, lSpell, shoutFormID, forceOffset);
            switch (cells.kind) {
                case IconCells::Kind::Full:
                    if (locks.shout) DrawLockedOverlay(dl, center, iconSize * 0.6f, kLockColor);
                    break;
                case IconCells::Kind::Single:
                    if (cells.single == rSpell ? locks.right : locks.left)
                        DrawLockedOverlay(dl, center, iconSize * 0.5f, kLockColor);
                    break;
                case IconCells::Kind::Offset: {
                    const float off = r * st.iconOffsetFactor;
                    if (rSpell && locks.right)
                        DrawLockedOverlay(dl, {center.x + off, center.y}, iconSize * 0.4f, kLockColor);
                    if (lSpell && locks.left)
                        DrawLockedOverlay(dl, {center.x - off, center.y}, iconSize * 0.4f, kLockColor);
                    break;
                }
                case IconCells::Kind::Grid: {
                    const float half = r * 0.5f;
                    const float lockR = r * st.iconSizeFactor * 0.4f;
                    if (locks.left) DrawLockedOverlay(dl, {center.x - half, center.y - half}, lockR, kLockColor);
                    if (locks.right) DrawLockedOverlay(dl, {center.x + half, center.y - half}, lockR, kLockColor);
                    break;
                }
                case IconCells::Kind::Empty:
                    break;
            }
        }
    }

    static void DrawSlotContent(ImDrawList* dl, ImVec2 center, float r, bool isActive, RE::SpellItem const* rSpell,
                                RE::SpellItem const* lSpell, RE::FormID shoutFormID, bool forceOffset, float alphaMul) {
        const auto& st = Style();
        TextureManager::UpdateIconColorGrading();

        if (st.useTextureForSlotBg) {
            const bool isEmpty = (!rSpell && !lSpell && !shoutFormID);
            const auto& bgImg = [&]() -> const TextureManager::Image& {
                if (isEmpty) {
                    const auto& e = TextureManager::GetUiTexture(UiTextureType::slot_bg_empty);
                    if (e.valid()) return e;
                } else if (isActive) {
                    const auto& a = TextureManager::GetUiTexture(UiTextureType::slot_bg_active);
                    if (a.valid()) return a;
                }
                return TextureManager::GetUiTexture(UiTextureType::slot_bg);
            }();

            if (bgImg.valid()) {
                dl->AddImage(reinterpret_cast<ImTextureID>(bgImg.texture), {center.x - r, center.y - r},
                             {center.x + r, center.y + r}, {bgImg.u0, bgImg.v0}, {bgImg.u1, bgImg.v1},
                             IM_COL32(255, 255, 255, static_cast<int>(255.0f * alphaMul)));
            } else {
                FillSlotShape(dl, center, r, MulAlpha(isActive ? st.slotBgActive : st.slotBgInactive, alphaMul));
            }
        } else {
            FillSlotShape(dl, center, r, MulAlpha(isActive ? st.slotBgActive : st.slotBgInactive, alphaMul));
        }

        const ImU32 iconTint = MulAlpha(ComputeIconTint(), alphaMul);
        const float iconSize = r * st.iconSizeFactor;

        if (shoutFormID) {
            const auto& img = TextureManager::GetIconForForm(shoutFormID);
            if (img.valid()) {
                const float half = iconSize * 0.6f;
                dl->AddImage(reinterpret_cast<ImTextureID>(img.texture), {center.x - half, center.y - half},
                             {center.x + half, center.y + half}, {img.u0, img.v0}, {img.u1, img.v1}, iconTint);
            }
        } else {
            const float off = r * st.iconOffsetFactor;
            const auto cells = SlotIconCells(rSpell, lSpell, shoutFormID, forceOffset);

            if (cells.kind == IconCells::Kind::Grid) {
                // Each cell a quarter of the slot: spell icons on top (left hand, right hand), their type icons below.
                const float half = r * 0.5f;
                const float cellIcon = r * st.iconSizeFactor;
                DrawSpellIconTinted(dl, lSpell, center.x - half, center.y - half, cellIcon, iconTint);
                DrawSpellIconTinted(dl, rSpell, center.x + half, center.y - half, cellIcon, iconTint);
                const auto drawType = [&](const RE::SpellItem* spell, float cx, float cy) {
                    const auto& img = TextureManager::GetTypeIcon(spell);
                    if (!img.valid()) return;
                    const float h = cellIcon * 0.5f;
                    dl->AddImage(reinterpret_cast<ImTextureID>(img.texture), {cx - h, cy - h}, {cx + h, cy + h},
                                 {img.u0, img.v0}, {img.u1, img.v1}, iconTint);
                };
                drawType(lSpell, center.x - half, center.y + half);
                drawType(rSpell, center.x + half, center.y + half);
            } else if (cells.kind == IconCells::Kind::Single) {
                DrawSpellIconTinted(dl, cells.single, center.x, center.y, iconSize, iconTint);
            } else {
                if (rSpell) DrawSpellIconTinted(dl, rSpell, center.x + off, center.y, iconSize, iconTint);
                if (lSpell) DrawSpellIconTinted(dl, lSpell, center.x - off, center.y, iconSize, iconTint);
            }
        }
    }

    void DrawSlotVisual(ImDrawList* dl, ImVec2 center, float r, bool isActive, RE::SpellItem const* rSpell,
                        RE::SpellItem const* lSpell, RE::FormID shoutFormID, bool forceOffset, bool canCast,
                        bool onCooldown, float cooldownProgress, const SlotLocks& locks) {
        if (isActive) {
            DrawGlowShape(dl, center, r, SpellGlow(rSpell));
            DrawGlowShape(dl, center, r, SpellGlow(lSpell));
        }

        if (onCooldown) {
            const float p = std::clamp(cooldownProgress, 0.0f, 1.0f);

            DrawSlotContent(dl, center, r, isActive, rSpell, lSpell, shoutFormID, forceOffset, 0.25f);

            const float fillTopY = center.y + r - (2.0f * r * p);

            dl->PushClipRect({center.x - r - 2.0f, fillTopY}, {center.x + r + 2.0f, center.y + r + 2.0f}, true);

            DrawSlotContent(dl, center, r, isActive, rSpell, lSpell, shoutFormID, forceOffset, 1.0f);

            dl->PopClipRect();
        } else {
            DrawSlotContent(dl, center, r, isActive, rSpell, lSpell, shoutFormID, forceOffset, 1.0f);
        }

        // The lock over each form the character does not have, on top of the unavailable look (spec 022).
        DrawSlotLocks(dl, center, r, rSpell, lSpell, shoutFormID, forceOffset, locks);

        const auto& st = Style();

        if (isActive) {
            const double t = ImGui::GetTime();
            const double pulse = 0.65 + 0.35 * std::sin(t * static_cast<double>(st.pulseSpeed));
            const ImU32 baseRGB = st.slotRingActive & 0x00FFFFFFu;
            const auto pulseAlpha = static_cast<int>(st.slotRingActiveAlpha * pulse);
            const ImU32 ring = baseRGB | (static_cast<ImU32>(pulseAlpha) << 24);

            StrokeSlotShape(dl, center, r, ring, st.slotRingWidthActive);

            const ImU32 halo = baseRGB | (static_cast<ImU32>(static_cast<int>(pulseAlpha * 0.28f)) << 24);
            StrokeSlotShape(dl, center, r + st.slotRingWidthActive + 0.5f, halo, 1.0f);
        } else {
            StrokeSlotShape(dl, center, r, st.slotRingInactive, st.slotRingWidth);
        }

        if ((st.slotOuterRingColor >> 24) > 0) {
            const float activeW = isActive ? st.slotRingWidthActive : st.slotRingWidth;
            const float outerR = r + activeW + 1.5f;
            StrokeSlotShape(dl, center, outerR, st.slotOuterRingColor, st.slotOuterRingWidth);
        }

        if (!rSpell && !lSpell && !shoutFormID) {
            const float d = r * 0.32f;
            const ImU32 xc = st.emptySlotColor;
            dl->AddLine({center.x - d, center.y - d}, {center.x + d, center.y + d}, xc, 1.f);
            dl->AddLine({center.x + d, center.y - d}, {center.x - d, center.y + d}, xc, 1.f);
        }

        if (!canCast) {
            DrawCrackOverlay(dl, center, r);
        }
    }

    void DrawRingCenter(ImDrawList* dl, ImVec2 c, float r) {
        const auto& st = Style();
        dl->AddCircleFilled(c, r, st.ringCenterFill, 16);
        dl->AddCircle(c, r, st.ringCenterBorder, 16, 1.f);
    }

    void DrawModifierWidget(ImDrawList* dl, ImVec2 c, bool modHeld, const HudView& v) {
        const auto& st = StyleConfig::Get();

        std::uint8_t alpha = 0;
        switch (st.modifierWidgetVisibility) {
            case ModifierWidgetVisibility::Never:
                alpha = 0;
                break;
            case ModifierWidgetVisibility::HideOnPress:
                alpha = modHeld ? 0 : 255;
                break;
            case ModifierWidgetVisibility::Always:
            default:
                alpha = 255;
                break;
        }
        if (alpha == 0) return;

        const auto& icon = ResolveModifierIcon(v);
        if (!icon.valid()) return;

        const float r = st.modifierWidgetRadius;
        const float iconSz = r * 2.f;
        const ImVec2 pos = {c.x + st.modifierWidgetOffsetX, c.y + st.modifierWidgetOffsetY};
        dl->AddImage(reinterpret_cast<ImTextureID>(icon.texture), {pos.x - iconSz * 0.5f, pos.y - iconSz * 0.5f},
                     {pos.x + iconSz * 0.5f, pos.y + iconSz * 0.5f}, {icon.u0, icon.v0}, {icon.u1, icon.v1},
                     IM_COL32(255, 255, 255, alpha));
    }

    void DrawSlotHotkeyIcons(ImDrawList* dl, ImVec2 center, float slotR, const SlotView& s, const HudView& v,
                             float extraUpOffset) {
        constexpr float kIconSize = 28.f;
        constexpr float kSpacing = 2.f;
        constexpr float kMarginY = 4.f;

        // The popup has no modifier widget: the whole-HUD modifier is drawn on each slot.
        Keycap keys[kMaxKeycaps]{};
        const int count = CollectSlotKeycaps(s, v, true, keys);
        if (count == 0) return;

        const float totalW = count * kIconSize + (count - 1) * kSpacing;
        const float startX = center.x - totalW * 0.5f;
        const float startY = center.y - slotR - kMarginY - kIconSize - extraUpOffset;

        for (int k = 0; k < count; ++k) {
            const float x = startX + k * (kIconSize + kSpacing);
            DrawKeycap(dl, keys[k], {x, startY}, {x + kIconSize, startY + kIconSize}, KeycapTint(keys[k].gold, 255));
        }
    }

    void DrawSlotButtonLabel(ImDrawList* dl, ImVec2 center, float slotR, const SlotView& s, const HudView& v,
                             ImVec2 hudOrigin, float alpha) {
        if (alpha <= 0.f) return;

        const auto& st = StyleConfig::Get();

        Keycap keys[kMaxKeycaps]{};
        const int validCount =
            CollectSlotKeycaps(s, v, st.modifierWidgetVisibility == ModifierWidgetVisibility::Never, keys);
        if (validCount == 0) return;

        const float iconSize = st.buttonLabelIconSize;
        const float spacing = st.buttonLabelIconSpacing;
        const float margin = st.buttonLabelMargin;
        const float totalW = validCount * iconSize + (validCount - 1) * spacing;

        const ImVec2 labelDir = [&]() -> ImVec2 {
            switch (st.buttonLabelCorner) {
                case ButtonLabelCorner::Top:
                    return {0.f, -1.f};
                case ButtonLabelCorner::Bottom:
                    return {0.f, 1.f};
                case ButtonLabelCorner::Left:
                    return {-1.f, 0.f};
                case ButtonLabelCorner::Right:
                    return {1.f, 0.f};
                case ButtonLabelCorner::TowardCenter: {
                    const float dx = hudOrigin.x - center.x, dy = hudOrigin.y - center.y;
                    const float len = std::sqrt(dx * dx + dy * dy);
                    return len > 0.5f ? ImVec2{dx / len, dy / len} : ImVec2{0.f, -1.f};
                }
                case ButtonLabelCorner::AwayFromCenter:
                default: {
                    const float dx = center.x - hudOrigin.x, dy = center.y - hudOrigin.y;
                    const float len = std::sqrt(dx * dx + dy * dy);
                    return len > 0.5f ? ImVec2{dx / len, dy / len} : ImVec2{0.f, 1.f};
                }
            }
        }();

        float startX = 0.f;
        float startY = 0.f;
        switch (st.buttonLabelCorner) {
            case ButtonLabelCorner::Top:
                startX = center.x - totalW * 0.5f;
                startY = center.y - slotR - margin - iconSize;
                break;
            case ButtonLabelCorner::Bottom:
                startX = center.x - totalW * 0.5f;
                startY = center.y + slotR + margin;
                break;
            case ButtonLabelCorner::Left:
                startX = center.x - slotR - margin - totalW;
                startY = center.y - iconSize * 0.5f;
                break;
            case ButtonLabelCorner::Right:
                startX = center.x + slotR + margin;
                startY = center.y - iconSize * 0.5f;
                break;
            case ButtonLabelCorner::TowardCenter:
            case ButtonLabelCorner::AwayFromCenter:
            default: {
                const float dist = slotR + margin + iconSize * 0.5f;
                const float ax = center.x + labelDir.x * dist;
                const float ay = center.y + labelDir.y * dist;
                startX = ax - totalW * 0.5f;
                startY = ay - iconSize * 0.5f;
                break;
            }
        }
        startX += st.buttonLabelOffsetX;
        startY += st.buttonLabelOffsetY;

        const int alpha255 = static_cast<int>(alpha * 255.f);
        for (int k = 0; k < validCount; ++k) {
            const float x = startX + k * (iconSize + spacing);
            DrawKeycap(dl, keys[k], {x, startY}, {x + iconSize, startY + iconSize}, KeycapTint(keys[k].gold, alpha255));
        }
    }

    void DrawSmallHUD(const ImGuiIO& io) {
        const HudView v = SnapshotHudView();

        const auto& st = Style();
        const int n = std::min(v.slotCount, static_cast<int>(v.slots.size()));
        const int activeSlot = v.activeSlot;
        // Spec 022: only the slots whose modifiers are held grow and show their "On modifier" labels.
        std::uint64_t modifierMask = 0;
        if (!v.spellSystemActive)
            for (int i = 0; i < n; ++i)
                if (v.slots[i].modifierDown) modifierMask |= (1ull << static_cast<unsigned>(i));

        SlotAnimator::Update(n, activeSlot, modifierMask, st.hudLayout, st.gridColumns);

        static float s_labelAlpha[SlotLayout::kMaxSlots]{};
        {
            using clock = std::chrono::steady_clock;
            static clock::time_point s_last = clock::now();
            const auto now = clock::now();
            float dt = std::chrono::duration<float>(now - s_last).count();
            s_last = now;
            if (dt < 0.f || dt > 0.25f) dt = 0.f;

            const bool slotActive = v.spellSystemActive;
            const float fadeSpeed = st.buttonLabelFadeTime > 0.f ? 1.f / st.buttonLabelFadeTime : 9999.f;

            for (int i = 0; i < n; ++i) {
                float target = 0.f;
                switch (st.buttonLabelVisibility) {
                    case ButtonLabelVisibility::Never:
                        target = 0.f;
                        break;
                    case ButtonLabelVisibility::Always:
                        target = 1.f;
                        break;
                    case ButtonLabelVisibility::OnModifier:
                        target = (v.slots[i].modifierDown && !slotActive) ? 1.f : 0.f;
                        break;
                }
                s_labelAlpha[i] += (target - s_labelAlpha[i]) * std::min(dt * fadeSpeed, 1.f);
                s_labelAlpha[i] = std::clamp(s_labelAlpha[i], 0.f, 1.f);
            }
            for (int i = n; i < SlotLayout::kMaxSlots; ++i) s_labelAlpha[i] = 0.f;
        }

        struct SlotManaAnim {
            bool wasCastable = true;
            float pulseT = -1.f;
        };
        struct SlotCooldownAnim {
            bool wasOnCooldown = false;
            float pulseT = -1.f;
        };
        static SlotCooldownAnim s_cooldownAnim[SlotLayout::kMaxSlots]{};
        static SlotManaAnim s_manaAnim[SlotLayout::kMaxSlots]{};
        {
            using clock = std::chrono::steady_clock;
            static clock::time_point s_manaLast = clock::now();
            const auto now = clock::now();
            float dt = std::chrono::duration<float>(now - s_manaLast).count();
            s_manaLast = now;
            if (dt < 0.f || dt > 0.25f) dt = 0.f;

            constexpr float kPulseDuration = 0.30f;

            for (int i = 0; i < n; ++i) {
                const auto& sv = v.slots[i];
                // Spec 018: a slot whose shout, power or spell the character lacks looks like one it cannot pay for.
                const bool castable = sv.owned && (!sv.hasSpells || sv.canCast);
                auto& anim = s_manaAnim[i];

                if (castable && !anim.wasCastable && anim.pulseT < 0.f) anim.pulseT = 0.f;

                anim.wasCastable = castable;

                if (anim.pulseT >= 0.f) {
                    anim.pulseT += dt / kPulseDuration;
                    if (anim.pulseT >= 1.f) anim.pulseT = -1.f;
                }
            }
            for (int i = n; i < SlotLayout::kMaxSlots; ++i) s_manaAnim[i] = {};
        }

        auto GetManaPulseScale = [](int i) -> float {
            const float t = s_manaAnim[i].pulseT;
            if (t < 0.f) return 1.f;
            return 1.f + 0.28f * std::sin(t * kPI);
        };

        {
            using clock = std::chrono::steady_clock;
            static clock::time_point s_cdLast = clock::now();
            const auto now = clock::now();
            float dt = std::chrono::duration<float>(now - s_cdLast).count();
            s_cdLast = now;
            if (dt < 0.f || dt > 0.25f) dt = 0.f;

            constexpr float kPulseDuration = 0.30f;

            for (int i = 0; i < n; ++i) {
                const auto& sv = v.slots[i];
                auto& anim = s_cooldownAnim[i];

                if (sv.justFinishedCooldown && anim.pulseT < 0.f) {
                    anim.pulseT = 0.f;
                }

                anim.wasOnCooldown = sv.onCooldown;

                if (anim.pulseT >= 0.f) {
                    anim.pulseT += dt / kPulseDuration;
                    if (anim.pulseT >= 1.f) anim.pulseT = -1.f;
                }
            }

            for (int i = n; i < SlotLayout::kMaxSlots; ++i) {
                s_cooldownAnim[i] = {};
            }
        }

        auto GetCooldownPulseScale = [](int i) -> float {
            const float t = s_cooldownAnim[i].pulseT;
            if (t < 0.f) return 1.f;
            return 1.f + 0.28f * std::sin(t * kPI);
        };

        float maxScale = SlotAnimator::MaxPossibleScale();
        for (int i = 0; i < n; ++i) maxScale = std::max(maxScale, SlotAnimator::GetScale(i));

        const float scalePad = (SlotAnimator::MaxPossibleScale() - 1.f) * st.slotRadius + kGlowPad;
        const LayoutVec2 baseHalf =
            SlotLayout::BoundingHalf(st.hudLayout, n, st.slotRadius, st.slotSpacing, st.slotSpacingX, st.slotSpacingY,
                                     st.gridColumns);

        // The slot layout alone determines the HUD anchor. Spell labels use a full-screen clip rect and may extend
        // past the display edge, so changing their padding or font size never moves the slots themselves.
        const LayoutVec2 stableHalf = {baseHalf.x + scalePad, baseHalf.y + scalePad};

        ImGuiIO fakeIo = io;
        fakeIo.DisplaySize = IntegratedMagic::HUD::GetDisplaySize();
        const ImVec2 hudOrigin = ComputeHudCenter(fakeIo, {stableHalf.x, stableHalf.y});

        LayoutVec2 relPos[SlotLayout::kMaxSlots]{};
        SlotLayout::Compute(st.hudLayout, n, st.slotRadius, st.slotSpacing, st.slotSpacingX, st.slotSpacingY,
                            st.gridColumns, relPos);

        float slotScale[SlotLayout::kMaxSlots]{};
        float slotRadiusFinal[SlotLayout::kMaxSlots]{};
        ImVec2 slotCenter[SlotLayout::kMaxSlots]{};

        for (int i = 0; i < n; ++i) {
            slotScale[i] = SlotAnimator::GetScale(i) * std::max(GetManaPulseScale(i), GetCooldownPulseScale(i));
            slotRadiusFinal[i] = st.slotRadius * slotScale[i];
        }

        switch (st.hudLayout) {
            case HudLayoutType::Horizontal: {
                float totalW = 0.f;
                for (int i = 0; i < n; ++i) {
                    totalW += slotRadiusFinal[i] * 2.f;
                }
                totalW += (n - 1) * st.slotSpacing;

                float x = hudOrigin.x - totalW * 0.5f;
                for (int i = 0; i < n; ++i) {
                    x += slotRadiusFinal[i];
                    slotCenter[i] = {x, hudOrigin.y};
                    x += slotRadiusFinal[i] + st.slotSpacing;
                }
                break;
            }

            case HudLayoutType::Vertical: {
                float totalH = 0.f;
                for (int i = 0; i < n; ++i) {
                    totalH += slotRadiusFinal[i] * 2.f;
                }
                totalH += (n - 1) * st.slotSpacing;

                float y = hudOrigin.y - totalH * 0.5f;
                for (int i = 0; i < n; ++i) {
                    y += slotRadiusFinal[i];
                    slotCenter[i] = {hudOrigin.x, y};
                    y += slotRadiusFinal[i] + st.slotSpacing;
                }
                break;
            }

            case HudLayoutType::Circular:
            case HudLayoutType::Grid:
            default: {
                for (int i = 0; i < n; ++i) {
                    const float rx = relPos[i].x;
                    const float ry = relPos[i].y;
                    const float len = std::sqrt(rx * rx + ry * ry);

                    if (len <= 0.5f) {
                        slotCenter[i] = {hudOrigin.x + rx, hudOrigin.y + ry};
                    } else {
                        const float extra = slotRadiusFinal[i] - st.slotRadius;
                        const float finalLen = len + extra;
                        slotCenter[i] = {hudOrigin.x + (rx / len) * finalLen, hudOrigin.y + (ry / len) * finalLen};
                    }
                }
                break;
            }
        }

        ImGui::SetNextWindowPos({hudOrigin.x - stableHalf.x, hudOrigin.y - stableHalf.y}, ImGuiCond_Always);
        ImGui::SetNextWindowSize({stableHalf.x * 2.f, stableHalf.y * 2.f}, ImGuiCond_Always);
        ImGui::SetNextWindowBgAlpha(0.f);
        ImGui::Begin(kHudWindowID, nullptr,
                     ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoScrollbar |
                         ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav |
                         ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBringToFrontOnFocus |
                         ImGuiWindowFlags_NoInputs);

        ImDrawList* dl = ImGui::GetWindowDrawList();

        if (SlotLayout::HasCenter(st.hudLayout)) DrawRingCenter(dl, hudOrigin);

        auto DrawSlot = [&](int i, bool active) {
            const auto& sv = v.slots[i];
            const ImVec2 center = slotCenter[i];
            const float slotR = slotRadiusFinal[i];

            const bool canCast = s_manaAnim[i].wasCastable;

            DrawSlotVisual(dl, center, slotR, active, sv.isTwoHanded ? nullptr : sv.rightSpell,
                           sv.isTwoHanded ? nullptr : sv.leftSpell, sv.isTwoHanded ? sv.leftSpellID : sv.shoutFormID,
                           false, canCast, sv.onCooldown, sv.cooldownProgress, LocksFor(sv));

            if (st.showSpellNamesInHud && !v.spellSystemActive) {
                const ImVec2 toCenter = [&]() -> ImVec2 {
                    const float dx = hudOrigin.x - center.x;
                    const float dy = hudOrigin.y - center.y;
                    const float len = std::sqrt(dx * dx + dy * dy);
                    return len > 0.5f ? ImVec2{dx / len, dy / len} : ImVec2{0.f, -1.f};
                }();

                const ImVec2 nameDir = [&]() -> ImVec2 {
                    switch (st.spellNamePosition) {
                        case ButtonLabelCorner::Top:
                            return {0.f, -1.f};
                        case ButtonLabelCorner::Bottom:
                            return {0.f, 1.f};
                        case ButtonLabelCorner::Left:
                            return {-1.f, 0.f};
                        case ButtonLabelCorner::Right:
                            return {1.f, 0.f};
                        case ButtonLabelCorner::TowardCenter:
                            return toCenter;
                        case ButtonLabelCorner::AwayFromCenter:
                            return {-toCenter.x, -toCenter.y};
                        default:
                            return {0.f, 0.f};
                    }
                }();

                const ImVec2 labelDir = [&]() -> ImVec2 {
                    switch (st.buttonLabelCorner) {
                        case ButtonLabelCorner::Top:
                            return {0.f, -1.f};
                        case ButtonLabelCorner::Bottom:
                            return {0.f, 1.f};
                        case ButtonLabelCorner::Left:
                            return {-1.f, 0.f};
                        case ButtonLabelCorner::Right:
                            return {1.f, 0.f};
                        case ButtonLabelCorner::TowardCenter:
                            return toCenter;
                        case ButtonLabelCorner::AwayFromCenter:
                            return {-toCenter.x, -toCenter.y};
                        default:
                            return {0.f, 0.f};
                    }
                }();

                const float dot = labelDir.x * nameDir.x + labelDir.y * nameDir.y;
                const float extraNamePad = (dot > 0.1f) ? (st.buttonLabelIconSize + st.buttonLabelMargin) : 0.f;

                auto drawLabel = [&](const char* name) {
                    DrawSpellLabel(name, center, slotR, toCenter, st.spellNamePosition,
                                   st.spellNamePadding + extraNamePad);
                };

                if (sv.shoutFormID || sv.isTwoHanded) {
                    drawLabel(sv.labelForm ? sv.labelForm->GetName() : "");
                } else if (sv.rightSpell || sv.leftSpell) {
                    const bool same =
                        sv.rightSpell && sv.leftSpell && (sv.rightSpell->GetFormID() == sv.leftSpell->GetFormID());
                    const bool onlyOne = (sv.rightSpell != nullptr) != (sv.leftSpell != nullptr);
                    if (same || onlyOne) {
                        drawLabel((sv.rightSpell ? sv.rightSpell : sv.leftSpell)->GetName());
                    } else {
                        std::string combined = std::string(sv.leftSpell->GetName()) + " | " + sv.rightSpell->GetName();
                        drawLabel(combined.c_str());
                    }
                }
            }
        };

        for (int i = 0; i < n; ++i)
            if (i != activeSlot) DrawSlot(i, false);
        if (activeSlot >= 0 && activeSlot < n) DrawSlot(activeSlot, true);

        for (int i = 0; i < n; ++i)
            if (i != activeSlot)
                DrawSlotButtonLabel(dl, slotCenter[i], slotRadiusFinal[i], v.slots[i], v, hudOrigin, s_labelAlpha[i]);

        if (activeSlot >= 0 && activeSlot < n)
            DrawSlotButtonLabel(dl, slotCenter[activeSlot], slotRadiusFinal[activeSlot], v.slots[activeSlot], v,
                                hudOrigin, s_labelAlpha[activeSlot]);

        DrawModifierWidget(dl, hudOrigin, v.modifierHeld || v.spellSystemActive, v);

        ImGui::End();
    }
}
