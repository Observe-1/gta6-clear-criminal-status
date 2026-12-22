#pragma once

#include "../include/vise.h"
#include "config.hpp"
#include "reason_tracker.hpp"

#include <algorithm>
#include <cstddef>
#include <string>

namespace ccp::overlay {

inline void measure_str(
    const vise_draw_api_v1* draw,
    const std::string& text,
    float size_px,
    int32_t weight,
    float& out_w,
    float& out_h
) {
    out_w = 0.0f;
    out_h = 0.0f;
    if (!draw || text.empty()) return;
    vise_str_view_t sv{text.data(), text.size()};
    constexpr uint32_t kMinPxSize = static_cast<uint32_t>(offsetof(vise_draw_api_v1, measure_text_px) + sizeof(void*));
    if (draw->size >= kMinPxSize && draw->measure_text_px) {
        draw->measure_text_px(draw->ctx, sv, size_px, weight, &out_w, &out_h);
    } else if (draw->measure_text) {
        float scale = std::max(0.5f, size_px / 14.0f);
        draw->measure_text(draw->ctx, sv, scale, &out_w, &out_h);
    }
    if (out_h <= 0.0f) out_h = size_px * 1.25f;
}

inline void draw_str(
    const vise_draw_api_v1* draw,
    float x, float y,
    const std::string& text,
    float size_px,
    int32_t weight,
    float r, float g, float b, float a,
    int32_t align
) {
    if (!draw || text.empty() || a <= 0.004f) return;
    vise_str_view_t sv{text.data(), text.size()};
    constexpr uint32_t kMinPxSize = static_cast<uint32_t>(offsetof(vise_draw_api_v1, draw_text_px) + sizeof(void*));
    if (draw->size >= kMinPxSize && draw->draw_text_px) {
        draw->draw_text_px(draw->ctx, x, y, sv, size_px, weight, r, g, b, a, align);
    } else if (draw->draw_text) {
        float scale = std::max(0.5f, size_px / 14.0f);
        draw->draw_text(draw->ctx, x, y, sv, scale, r, g, b, a, align);
    }
}

inline void render(
    const vise_draw_api_v1* draw,
    const OverlaySnapshot& snap,
    const ReasonOverlayConfig& cfg
) {
    if (!draw || !snap.visible || snap.alpha <= 0.005f || (snap.header.empty() && snap.lines.empty())) {
        return;
    }

    const float vw = draw->viewport_width;
    const float vh = draw->viewport_height;
    if (vw < 320.0f || vh < 240.0f) return;

    const float font_px = static_cast<float>(cfg.font_size_px);
    const float header_px = font_px + 0.5f;
    const float line_gap = std::max(3.0f, font_px * 0.28f);

    float max_w = 0.0f;
    float header_h = 0.0f;
    if (!snap.header.empty()) {
        float hw = 0.0f;
        measure_str(draw, snap.header, header_px, VISE_TEXT_WEIGHT_SEMIBOLD, hw, header_h);
        max_w = std::max(max_w, hw);
    }

    float rows_h = 0.0f;
    std::vector<float> line_hs;
    line_hs.reserve(snap.lines.size());
    for (const auto& ln : snap.lines) {
        float lw = 0.0f, lh = 0.0f;
        measure_str(draw, ln, font_px, VISE_TEXT_WEIGHT_REGULAR, lw, lh);
        max_w = std::max(max_w, lw);
        line_hs.push_back(lh);
        rows_h += lh;
    }
    if (!snap.lines.empty()) {
        rows_h += line_gap * static_cast<float>(snap.lines.size() - 1);
    }

    const float pad_x = 12.0f;
    const float pad_y = 7.0f;
    const float total_h = (header_h > 0.0f ? (header_h + line_gap + 2.0f) : 0.0f) + rows_h;
    const float box_w = std::min(vw - 32.0f, max_w + pad_x * 2.0f + 10.0f);
    const float box_h = total_h + pad_y * 2.0f;

    const bool right_side = (cfg.position == "bottom_right" || cfg.position == "top_right");
    const bool bottom_side = (cfg.position == "bottom_right" || cfg.position == "bottom_left");

    const float ox = static_cast<float>(cfg.offset_x);
    const float oy = static_cast<float>(cfg.offset_y);

    float bx = right_side ? (vw - ox - box_w) : ox;
    float by = bottom_side ? (vh - oy - box_h) : oy;
    bx = std::clamp(bx, 12.0f, std::max(12.0f, vw - box_w - 12.0f));
    by = std::clamp(by, 12.0f, std::max(12.0f, vh - box_h - 12.0f));

    const float a = snap.alpha;
    const float ar = snap.accent.r / 255.0f;
    const float ag = snap.accent.g / 255.0f;
    const float ab = snap.accent.b / 255.0f;

    // Subtle faded gradient strip behind the text (zero harsh box!)
    if (cfg.show_backdrop && cfg.backdrop_opacity > 0.005) {
        const float ba = static_cast<float>(cfg.backdrop_opacity) * a;
        constexpr uint32_t kMinGradSize = static_cast<uint32_t>(offsetof(vise_draw_api_v1, draw_rect_gradient) + sizeof(void*));
        if (draw->size >= kMinGradSize && draw->draw_rect_gradient) {
            if (right_side) {
                draw->draw_rect_gradient(draw->ctx, bx - 16.0f, by, box_w + 16.0f, box_h,
                                         0.03f, 0.04f, 0.06f, 0.0f,
                                         0.03f, 0.04f, 0.06f, ba,
                                         VISE_GRADIENT_HORIZONTAL);
            } else {
                draw->draw_rect_gradient(draw->ctx, bx, by, box_w + 16.0f, box_h,
                                         0.03f, 0.04f, 0.06f, ba,
                                         0.03f, 0.04f, 0.06f, 0.0f,
                                         VISE_GRADIENT_HORIZONTAL);
            }
        } else if (draw->draw_rect) {
            draw->draw_rect(draw->ctx, bx, by, box_w, box_h, 0.03f, 0.04f, 0.06f, ba * 0.7f, 4.0f);
        }
    }

    // Thin faded tier-colored accent bar on the anchor edge
    if (draw->draw_rect) {
        const float bar_x = right_side ? (bx + box_w - 2.0f) : bx;
        draw->draw_rect(draw->ctx, bar_x, by + 3.0f, 2.0f, std::max(4.0f, box_h - 6.0f), ar, ag, ab, a * 0.85f, 1.0f);
    }

    const int32_t align = right_side ? VISE_TEXT_ALIGN_RIGHT : VISE_TEXT_ALIGN_LEFT;
    const float tx = right_side ? (bx + box_w - pad_x) : (bx + pad_x);
    float cy = by + pad_y;

    // Subtle 1px drop shadow keeps faded text legible against bright Vice City skies/beaches
    if (!snap.header.empty()) {
        draw_str(draw, tx + 1.0f, cy + 1.0f, snap.header, header_px, VISE_TEXT_WEIGHT_SEMIBOLD,
                 0.0f, 0.0f, 0.0f, a * 0.72f, align);
        draw_str(draw, tx, cy, snap.header, header_px, VISE_TEXT_WEIGHT_SEMIBOLD,
                 ar * 0.55f + 0.45f, ag * 0.55f + 0.45f, ab * 0.55f + 0.45f, a * 0.98f, align);
        cy += header_h + line_gap + 2.0f;
    }

    for (size_t i = 0; i < snap.lines.size(); ++i) {
        const float row_fade = (i == 0) ? 1.0f : std::max(0.72f, 1.0f - static_cast<float>(i) * 0.07f);
        draw_str(draw, tx + 1.0f, cy + 1.0f, snap.lines[i], font_px, VISE_TEXT_WEIGHT_REGULAR,
                 0.0f, 0.0f, 0.0f, a * 0.68f * row_fade, align);
        draw_str(draw, tx, cy, snap.lines[i], font_px, VISE_TEXT_WEIGHT_REGULAR,
                 0.93f, 0.95f, 0.98f, a * 0.92f * row_fade, align);
        cy += line_hs[i] + line_gap;
    }
}

} // namespace ccp::overlay
