// SPDX-License-Identifier: MIT
#pragma once
#include "canvas.h"

namespace fonic::panel
{
using tpl::Canvas;
using tpl::Font;
using tpl::Rect;
constexpr uint32_t ink = 0xff333330, blue = 0xff234a91, snow = 0xfffafaf8, shade = 0xff7c7c78;
constexpr uint32_t navy = 0xff0b1934, cobalt = 0xff003ab0, lime = 0xffc1ff18,
                   aqua = 0xff66fbff, night = 0xff061335;
void signature(Canvas&, int x, int y);
void center(Canvas&, int cx, int y, const char*, uint32_t color, Font face = Font::Small);
void plate(Canvas&, Rect r);
void tab(Canvas&, Rect r, int index, bool selected);
void logo(Canvas&, int x, int y);
void key(Canvas&, Rect r, const char*, bool on, bool dark = false);
void field(Canvas&, Rect r, const char* name, const char* value, bool on = false);
void listRow(Canvas&, Rect r, const char*, bool on, int index = -1);
void knob(Canvas&, Rect r, double norm, bool display = false);
void fader(Canvas&, Rect r, double norm, bool vertical);
void scope(Canvas&, Rect r, bool filter, double shape, double cutoff, double q);
void inset(Canvas&, Rect r);
void arrow(Canvas&, int x, int y, bool up, uint32_t color);
}
