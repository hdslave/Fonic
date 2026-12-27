// SPDX-License-Identifier: MIT
#include "canvas.h"

#include <algorithm>

namespace tpl
{

Rect Rect::intersect(const Rect& o) const
{
    const int x0 = std::max(x, o.x), y0 = std::max(y, o.y);
    const int x1 = std::min(x + w, o.x + o.w), y1 = std::min(y + h, o.y + o.h);
    return x1 > x0 && y1 > y0 ? Rect{x0, y0, x1 - x0, y1 - y0} : Rect{};
}

Rect Rect::unite(const Rect& o) const
{
    if (empty())
        return o;
    if (o.empty())
        return *this;
    const int x0 = std::min(x, o.x), y0 = std::min(y, o.y);
    const int x1 = std::max(x + w, o.x + o.w), y1 = std::max(y + h, o.y + o.h);
    return {x0, y0, x1 - x0, y1 - y0};
}

Canvas::Canvas(uint32_t* pixels, int width, int height, int stride)
    : px_(pixels), w_(width), h_(height), stride_(stride), clip_{0, 0, width, height}
{
}

void Canvas::fill(const Rect& r, uint32_t c)
{
    const Rect a = r.intersect(clip_);
    for (int y = a.y; y < a.y + a.h; ++y)
        std::fill_n(px_ + y * stride_ + a.x, a.w, c);
}

void Canvas::outline(const Rect& r, uint32_t c, int t)
{
    fill({r.x, r.y, r.w, t}, c);
    fill({r.x, r.y + r.h - t, r.w, t}, c);
    fill({r.x, r.y, t, r.h}, c);
    fill({r.x + r.w - t, r.y, t, r.h}, c);
}

namespace
{
struct Glyph
{
    uint16_t offset;
    int8_t x, y;
    uint8_t w, h, advance;
};

#include "panel_font.inc"

const Glyph& glyph(Font face, unsigned char ch)
{
    return glyphs[static_cast<int>(face)][(ch >= 32 && ch <= 126 ? ch : '?') - 32];
}
} // namespace

int Canvas::textHeight(Font face)
{
    return caps[static_cast<int>(face)];
}

int Canvas::textWidth(const char* s, Font face)
{
    int width = 0;
    for (; *s; ++s)
        width += glyph(face, *s).advance;
    return width;
}

void Canvas::text(int x, int y, const char* s, uint32_t color, Font face)
{
    for (; *s; ++s)
    {
        const auto& g = glyph(face, *s);
        const auto* mask = coverage + g.offset;
        int i = 0;
        for (int row = 0; row < g.h; ++row)
            for (int col = 0; col < g.w; ++col, ++i)
            {
                const unsigned a = (mask[i / 2] >> ((i & 1) * 4)) & 15;
                if (a) tint(x + g.x + col, y + g.y + row, color, a == 15 ? 256 : a * 17);
            }
        x += g.advance;
    }
}

} // namespace tpl
