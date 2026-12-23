// SPDX-License-Identifier: MIT
#pragma once
#include "canvas.h"

namespace fonic::panel
{
using tpl::Canvas;
using tpl::Rect;
constexpr uint32_t ink = 0xff0b1934, dim = 0xff374e68, blue = 0xff003ab0, lime = 0xffc1ff18,
                   aqua = 0xff66fbff, snow = 0xfff8ffff, night = 0xff061335;
int width(const char* label);
void center(Canvas&, int cx, int y, const char*, uint32_t color);
void plate(Canvas&, Rect r);
void tab(Canvas&, Rect r, int index, bool selected);
void signature(Canvas&, int x, int y);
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
