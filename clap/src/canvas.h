// SPDX-License-Identifier: MIT
//
// Drawing into the host's canvas: 32-bit 0xAARRGGBB pixels, rows `stride` pixels apart (SPEC 9, The plug-in's
// screen). Every call is clipped, first to the canvas and then to the clip rectangle, so a panel drawn with its own
// rectangle as the clip never touches a pixel outside it. That is what makes the dirty rectangles of version 2 honest.
#pragma once

#include <cstdint>

namespace tpl
{

struct Rect
{
    int x = 0, y = 0, w = 0, h = 0;
    bool contains(int px, int py) const { return px >= x && py >= y && px < x + w && py < y + h; }
    bool empty() const { return w <= 0 || h <= 0; }
    Rect intersect(const Rect& o) const;
    Rect unite(const Rect& o) const;
};

enum class Font { Small, Body, Title, ClassicTitle };
enum class Skin { Classic, Desktop };

class Canvas
{
  public:
    Canvas(uint32_t* pixels, int width, int height, int stride);
    int width() const { return w_; }
    int height() const { return h_; }
    void setSkin(Skin skin) { skin_ = skin; }
    bool classic() const { return skin_ == Skin::Classic; }
    void setClip(const Rect& r) { clip_ = r.intersect({0, 0, w_, h_}); }

    // Alpha blend into an opaque host surface, respecting the current dirty panel.
    void tint(int x, int y, uint32_t color, unsigned opacity)
    {
        if (!clip_.contains(x, y)) return;
        auto& dst = px_[y * stride_ + x];
        if (opacity >= 256) { dst = color; return; }
        const unsigned a = 256 - opacity;
        const auto rb = ((dst & 0xff00ff) * a + (color & 0xff00ff) * opacity) >> 8;
        const auto g = ((dst & 0xff00) * a + (color & 0xff00) * opacity) >> 8;
        dst = 0xff000000 | (rb & 0xff00ff) | (g & 0xff00);
    }
    void fill(const Rect& r, uint32_t argb);
    void outline(const Rect& r, uint32_t argb, int thickness = 2);
    // y is the cap line. Masks are baked at the panel's native resolution.
    void text(int x, int y, const char* s, uint32_t color, Font face = Font::Small);
    static int textWidth(const char* s, Font face = Font::Small);
    static int textHeight(Font face);

  private:
    uint32_t* px_;
    int w_, h_, stride_;
    Rect clip_;
    Skin skin_ = Skin::Classic;
};

} // namespace tpl
