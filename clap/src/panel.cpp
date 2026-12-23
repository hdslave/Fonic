// SPDX-License-Identifier: MIT
#include "panel.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace fonic::panel
{
namespace
{
constexpr float pi = 3.14159265f;
constexpr uint32_t steel = 0xff7893b5;
float unit(float v) { return std::clamp(v, 0.0f, 1.0f); }
uint32_t mix(uint32_t a, uint32_t b, float t)
{
    const auto u = static_cast<unsigned>(unit(t) * 256);
    const auto v = 256 - u;
    return 0xff000000 | ((((a & 0xff00ff) * v + (b & 0xff00ff) * u) >> 8) & 0xff00ff)
                      | ((((a & 0xff00) * v + (b & 0xff00) * u) >> 8) & 0xff00);
}

void fade(Canvas& c, Rect r, uint32_t top, uint32_t bottom)
{
    for (int i = 0; i < r.h; ++i)
        c.fill({r.x, r.y + i, r.w, 1}, mix(top, bottom, float(i) / std::max(1, r.h - 1)));
}

Rect inner(Rect r, int n) { return {r.x + n, r.y + n, r.w - 2*n, r.h - 2*n}; }

// One horizontal span per row. Only the two ends need partial coverage.
void lens(Canvas& c, Rect r, int radius, uint32_t top, uint32_t bottom, bool gloss = false)
{
    radius = std::min({radius, r.w / 2, r.h / 2});
    for (int i = 0; i < r.h; ++i)
    {
        const float t = float(i) / std::max(1, r.h - 1);
        auto color = mix(top, bottom, t);
        if (gloss && t < 0.48f) color = mix(color, snow, 0.44f - 0.55f * t);
        const float dy = std::max(0.0f, radius - 0.5f - std::min(i, r.h - 1 - i));
        const float inset = radius - std::sqrt(float(radius * radius) - dy * dy);
        const int n = int(inset);
        const unsigned alpha = unsigned(256 * (1.0f - (inset - n)));
        c.fill({r.x + n + 1, r.y + i, r.w - 2*n - 2, 1}, color);
        c.tint(r.x + n, r.y + i, color, alpha);
        c.tint(r.x + r.w - n - 1, r.y + i, color, alpha);
    }
}

void star(Canvas& c, int x, int y, int size, uint32_t color)
{
    for (int i = 1-size; i < size; ++i)
    {
        const float t = 1.0f - std::sqrt(std::fabs(float(i)) / size);
        const int w = int(size * t * t);
        c.fill({x - w, y + i, 2*w + 1, 1}, color);
    }
}

// The lens, polished rim and cast shadow are independent of the control.
// Rasterize them once on the screen thread. A turn changes only the pointer.
struct Dial
{
    static constexpr int radius = 24;
    struct Pixel { uint32_t color; unsigned alpha; };
    Pixel tile[2*radius+1][2*radius+1]{};
    static Pixel sample(float x, float y)
    {
        const float u = x / 16.0f, v = y / 16.0f;
        const float d = std::sqrt(u*u + v*v);
        const float light = 0.5f - 0.38f*v - 0.16f*u;
        if (d > 1.29f)
        {
            const float shadow = unit(0.4f*(24.0f - std::sqrt(x*x + (y-2)*(y-2))));
            return {ink, unsigned(shadow * 80)};
        }
        if (d > 1.21f) return {mix(0xff435578, snow, 1.0f-light),256};
        if (d > 1.10f) return {mix(0xff6c85a6, snow, light),256};
        if (d > 1.02f) return {0xff061637,256};

        const float glow = unit(1.0f - 1.1f*u*u - 1.4f*(v-0.79f)*(v-0.79f));
        auto color = mix(0xff042082, 0xff0851f9, 1.0f-d*d);
        color = mix(color, 0xff04efff, glow*glow);
        color = mix(color, 0xff00133e, (d-0.79f)*3.1f);
        const float shine = 1.0f - 1.32f*u*u - 5.1f*(v+0.51f)*(v+0.51f);
        color = mix(color, snow, unit(shine*10) * unit(0.14f - v*0.80f - u*0.14f));
        color = mix(color, snow, 1.2f - 20*(u+0.40f)*(u+0.40f) - 116*(v+0.72f)*(v+0.72f));
        return {mix(color, aqua, unit((d-0.87f)*7) * unit(-u-v)),256};
    }

    explicit Dial(int size)
    {
        const float scale = 21.0f / size;
        for (int y = -radius; y <= radius; ++y)
            for (int x = -radius; x <= radius; ++x)
            {
                unsigned a = 0, r = 0, g = 0, b = 0;
                for (int j=-1; j<=1; ++j)
                    for (int i=-1; i<=1; ++i)
                    {
                        const Pixel p = sample((x+i/3.0f)*scale,(y+j/3.0f)*scale);
                        a += p.alpha;
                        r += p.alpha * ((p.color>>16)&255);
                        g += p.alpha * ((p.color>>8)&255);
                        b += p.alpha * (p.color&255);
                    }
                if (a) tile[radius+y][radius+x] = {0xff000000 | (r/a<<16) | (g/a<<8) | (b/a), a/9};
            }
    }
};
} // namespace

int width(const char* s) { return int(std::strlen(s)) * 6; }
void center(Canvas& c, int x, int y, const char* s, uint32_t color)
{
    c.text(x - width(s)/2, y, s, 1, color);
}

void plate(Canvas& c, Rect r)
{
    fade(c, r, 0xfff5faff, 0xffc4d4e6);
    c.fill({r.x, r.y, 1, r.h}, snow);
    c.fill({r.x+r.w-1, r.y, 1, r.h}, 0xff8ba1bc);
}

void tab(Canvas& c, Rect r, int index, bool selected)
{
    static const char* const names[] = {"OUTPUT", "OSCILLATOR", "NOISE", "VELOCITY"};
    const int x = r.x, y = r.y + r.h - 24;
    const auto color = selected ? ink : snow;
    fade(c, {x,y,r.w,24}, selected ? 0xffe8ff77 : 0xff365178, selected ? lime : night);
    c.fill({x,y,r.w,1}, selected ? snow : 0xff7086a2);
    if (index < 3)
    {
        char num[] = {'0', char('1'+index), '\0'};
        c.text(x+10, y+9, num, 1, selected ? blue : aqua);
        c.title(x+31, y+7, names[index], color);
        for (int i = 0; i < 4; ++i)
            c.line(x+r.w-29+5*i,y+16,x+r.w-24+5*i,y+7,selected ? blue : steel,2);
    }
    else
        c.title(x + (r.w - 80)/2, y+7, names[index], color);
    c.fill({x+r.w-1,y,1,24}, ink);
}

void signature(Canvas& c, int x, int y)
{
    // Tilt the orbit around the star.
    for (int j = -14; j <= 14; ++j)
        for (int i = -31; i <= 31; ++i)
        {
            const float a = i / 29.0f, b = (j + i*0.28f) / 9.0f;
            const float distance = std::fabs(a*a+b*b - 1);
            if (distance < 0.17f)
                c.tint(x+i, y+j, blue, unsigned(unit(1-distance*6)*182));
        }
    c.disc(x+20,y-6,6,lime);
    star(c,x+20,y-6,6,blue);
}

void logo(Canvas& c, int x, int y)
{
    for (int i = 0; i < 21; ++i)
        for (int j = 0; j < 79; ++j)
        {
            const float u = j + (i-12)*0.26f, v = float(i);
            const auto ellipse = [&](float cx, float cy, float rx, float ry) {
                const float a = (u-cx)/rx, b = (v-cy)/ry;
                return unit((1.0f-a*a-b*b)*std::min(rx,ry)*0.5f + 0.5f);
            };
            const float o = ellipse(32,12,7.4f,6.3f) - ellipse(32,12,3.1f,3.2f);
            const float n = ellipse(47,12,7,6.3f) - ellipse(47,12,2.7f,3.2f);
            const float arc = ellipse(69,12,7,6.3f) - ellipse(69,12,3.1f,3.2f);
            const bool f = (u>=18 && u<22 && v>=5 && v<=18) ||
                           (u>=19 && u<27 && v>=2 && v<5) || (u>=16 && u<25 && v>=7 && v<10);
            const bool stem = (u>=56 && u<60 && v>=6 && v<=18) ||
                              (v>=12 && v<=18 && ((u>=40 && u<44.4f) || (u>=49.6f && u<54)));
            const float a = std::max({o, v<12 ? n : 0.0f, (u>69 && std::fabs(v-12)<1.9f) ? 0.0f : arc});
            if (a>0 || f || stem) c.tint(x+j,y+i,ink, f || stem ? 256 : unsigned(a*256));
            if (u>=56 && u<60 && v>=1 && v<5) c.tint(x+j,y+i,blue,256);
        }
    c.disc(x+8,y+11,8,blue);
    star(c,x+8,y+11,7,lime);
}

void key(Canvas& c, Rect r, const char* label, bool on, bool dark)
{
    lens(c,r,9,on ? 0xff749b02 : ink, dark ? steel : snow);
    lens(c,inner(r,1),8,on ? 0xffdcff41 : dark ? 0xff123585 : snow,
                      on ? 0xffadf100 : dark ? 0xff0057d8 : 0xffa6bad4, true);
    center(c,r.x+r.w/2,r.y+(r.h-7)/2,label,dark && !on ? snow : ink);
}

void arrow(Canvas& c, int x, int y, bool up, uint32_t color)
{
    for (int i=0; i<4; ++i)
        c.fill({x-3+i,y+(up ? 1-i : i-2),7-2*i,1},color);
}

void field(Canvas& c, Rect r, const char* name, const char* value, bool on)
{
    lens(c,r,7,steel,snow);
    lens(c,inner(r,1),6,on ? lime : 0xffc1d2e5,on ? 0xffecff93 : snow);
    const int y = r.y+(r.h-7)/2;
    c.text(r.x+7,y,name,1,dim);
    c.text(r.x+r.w-width(value)-19,y,value,1,ink);
    arrow(c,r.x+r.w-10,y+4,false,blue);
}

void listRow(Canvas& c, Rect r, const char* label, bool on, int index)
{
    if (on) lens(c, r, 9, 0xffe6ff63, lime);
    else c.fill({r.x+6,r.y+r.h-1,r.w-12,1},0xff9eb4cc);
    const int y = r.y+(r.h-10)/2;
    if (index >= 0)
    {
        char n[12];
        std::snprintf(n,sizeof n,"%03d",index+1);
        c.text(r.x+10,y+2,n,1,blue);
    }
    c.title(r.x+(index>=0 ? 42 : 10),y,label,ink);
    if (on) star(c,r.x+r.w-14,y+5,7,blue);
}

void knob(Canvas& c, Rect r, double norm, bool display)
{
    static const Dial sizes[] = {Dial(16), Dial(19), Dial(22)};
    const int x = r.x+r.w/2, y = r.y+r.h/2;
    const int size = r.w <= 32 ? 0 : r.w <= 36 ? 1 : 2;
    const int radius = 16+3*size;
    const auto& dial = sizes[size];
    for (int j = -Dial::radius; j <= Dial::radius; ++j)
        for (int i = -Dial::radius; i <= Dial::radius; ++i)
        {
            const auto p = dial.tile[Dial::radius+j][Dial::radius+i];
            if (p.alpha) c.tint(x+i,y+j,p.color,p.alpha);
        }
    const auto a = (float(norm)-0.5f) * 1.5f*pi;
    const auto u = std::sin(a), v = -std::cos(a);
    for (int i=0; i<=12; ++i)
    {
        const float angle = (i-6)*pi/8;
        const int xx = int(std::lround((radius+3)*std::sin(angle)));
        const int yy = int(std::lround(-(radius+3)*std::cos(angle)));
        c.fill({x+xx-1,y+yy-1,2,2}, angle <= a ? (display ? lime : blue) : steel);
    }
    const float tip = 0.61f*radius;
    const int span = int(tip)+4;
    for (int j=-span; j<=span; ++j)
        for (int i=-span; i<=span; ++i)
        {
            const float along = std::clamp(i*u+j*v, 3.0f, tip);
            const float dx = i-along*u, dy = j-along*v;
            const float d = dx*dx + dy*dy;
            if (d >= 7.0f) continue;
            c.tint(x+i,y+j,ink,unsigned(206*unit(2.4f-0.35f*d)));
            c.tint(x+i,y+j,lime,unsigned(256*unit(1.3f-0.45f*d)));
        }
}

void fader(Canvas& c, Rect r, double norm, bool vertical)
{
    const int cx = r.x+r.w/2, cy = r.y+r.h/2;
    const int x = vertical ? cx : r.x + 7 + int(std::lround(norm*(r.w-14)));
    const int y = vertical ? r.y + 7 + int(std::lround((1.0-norm)*(r.h-14))) : cy;
    const Rect slot = vertical ? Rect{cx-4,r.y,8,r.h} : Rect{r.x,cy-4,r.w,8};
    lens(c,slot,4,steel,snow);
    lens(c,inner(slot,1),3,night,0xff1b3761);
    if (vertical)
        fade(c,{x-2,y,4,r.y+r.h-y-3},aqua,blue);
    else
        fade(c,{r.x+3,y-2,x-r.x-3,4},aqua,0xff036aff);
    const Rect thumb = vertical ? Rect{x-11,y-6,22,13} : Rect{x-8,y-8,17,17};
    lens(c,thumb,8,ink,snow);
    lens(c,inner(thumb,1),7,0xff1542c7,0xff02ceff,true);
    if (vertical) c.fill({x-7,y,14,2},lime);
    else c.fill({x-1,y-5,3,11},lime);
}

void inset(Canvas& c, Rect r)
{
    lens(c,r,15,steel,snow);
    lens(c,inner(r,1),14,0xff020c2c,0xff003471);
    lens(c,{r.x+3,r.y+2,r.w-6,12},9,0xff243f78,0xff091b43);
}

void scope(Canvas& c, Rect r, bool filter, double shape, double cutoff, double q)
{
    for (int x=0;x<r.w;x+=6)
        for (int y=0;y<r.h;y+=6)
            c.fill({r.x+x,r.y+y,1,1},0xff436282);
    const float blend = float(shape);
    int last = 0;
    for (int i=0;i<r.w;++i)
    {
        const float t = float(i)/(r.w-1);
        float v;
        if (filter)
        {
            const float d = (t-0.16f-0.68f*float(cutoff)) * 6;
            const float low = unit(0.5f - d);
            const float peak = 1/(1+d*d*6);
            const float band = 1/(1+d*d*(1+float(q)*4));
            const float level = blend <= 1 ? low + blend*(band-low) : band + (blend-1)*(1-low-band);
            v = 1.45f*level + 0.65f*float(q)*peak - 0.84f;
        }
        else
        {
            const float phase = t*2;
            const float sine = std::sin(2*pi*phase);
            const float tri = 4*std::fabs(phase-std::floor(phase+0.5f))-1;
            const float saw = 1-2*(phase-std::floor(phase));
            v = blend<=1 ? sine+(tri-sine)*blend : tri+(saw-tri)*(blend-1);
        }
        const float yf = r.y+(r.h-1)*(0.5f-0.41f*std::clamp(v,-1.0f,1.0f));
        const int y = int(yf);
        if (i && std::abs(y-last)>1) c.line(r.x+i-1,last,r.x+i,y,aqua,1);
        c.tint(r.x+i,y-1,aqua,unsigned((1-(yf-y))*145));
        c.tint(r.x+i,y,aqua,256);
        c.tint(r.x+i,y+1,aqua,unsigned(100+(yf-y)*156));
        last=y;
    }
}
} // namespace fonic::panel
