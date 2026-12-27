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
// Desktop home panel finishes. Use darker blue for small numbers on the grey plate.
constexpr uint32_t accent = 0xff3f6fd0, litTop = 0xffd2e2ff, litBottom = 0xff8fb0f0,
                   ivory = 0xffc4c4c0, graphite = 0xff293439, highlight = 0xffe8e8e5;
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

void capsule(Canvas& c, Rect r, bool on)
{
    lens(c, {r.x, r.y+1, r.w, r.h}, 7, 0xffaaa9a5, 0xff979793);
    lens(c, r, 7, on ? accent : 0xff949490, on ? blue : shade);
    lens(c, inner(r,1), 6, on ? litTop : snow, on ? litBottom : ivory);
    lens(c, inner(r,2), 5, on ? 0xffdae8ff : snow, on ? 0xffadcaff : 0xffe1e1df);
    lens(c, inner(r,3), 4, on ? litTop : snow, on ? litBottom : ivory);
}

// Bake the fixed face, rim and shadow once for each size in the active skin.
struct Dial
{
    static constexpr int radius = 21 + 7; // largest dial plus its shadow
    const int size;
    struct Pixel { uint32_t color; unsigned alpha; };
    uint32_t tile[2*radius+1][2*radius+1]{}; // straight ARGB, four bytes per cached pixel
    static Pixel glass(float x, float y)
    {
        const float u = x / 16.0f, v = y / 16.0f;
        const float d = std::sqrt(u*u + v*v);
        const float light = 0.5f - 0.38f*v - 0.16f*u;
        if (d > 1.29f)
        {
            const float shadow = unit(0.4f*(24.0f - std::sqrt(x*x + (y-2)*(y-2))));
            return {navy, unsigned(shadow * 80)};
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

    static Pixel ivoryFace(float x, float y, float size)
    {
        const float distance = std::sqrt(x*x + y*y);
        if (distance > size)
        {
            const float dx = std::fabs(x) - (size+4)*0.67f;
            const float dy = y - (size+4)*0.74f;
            const float top = y+size+3.5f;
            if ((std::fabs(dy) < 0.6f && std::fabs(dx) < 2.2f) ||
                (x > 0 && std::fabs(dx) < 0.6f && std::fabs(dy) < 2.2f) ||
                std::fabs(x*x + top*top - 2.9f) < 1.7f)
                return {0xff6e6e6b,256};
            const float shadow = unit(1-(std::sqrt(x*x + (y-2)*(y-2))-size+1)/6);
            return {ink, unsigned(100 * shadow * shadow)};
        }
        if (distance > size-1.0f) return {0xff878783,256};
        if (distance > size-2.0f) return {snow,256};
        const float u = x/size + 0.32f, v = y/size + 0.42f;
        return {mix(snow, ivory, std::sqrt(u*u+v*v)*0.68f),256};
    }

    Dial(int size, bool classic) : size(size)
    {
        const float scale = 21.0f / size;
        const int extent = size+7;
        for (int y = -extent; y <= extent; ++y)
            for (int x = -extent; x <= extent; ++x)
            {
                unsigned a = 0, r = 0, g = 0, b = 0;
                for (int j=-1; j<=1; ++j)
                    for (int i=-1; i<=1; ++i)
                    {
                        const float u = x+i/3.0f, v = y+j/3.0f;
                        const Pixel p = classic ? glass(u*scale,v*scale) : ivoryFace(u,v,float(size));
                        a += p.alpha;
                        r += p.alpha * ((p.color>>16)&255);
                        g += p.alpha * ((p.color>>8)&255);
                        b += p.alpha * (p.color&255);
                    }
                if (a) tile[radius+y][radius+x] = (std::min(255u,a/9)<<24) | (r/a<<16) | (g/a<<8) | (b/a);
            }
    }
};

template <bool classic>
const Dial& dialFor(int size)
{
    static const Dial dials[] = {Dial(14,classic), Dial(17,classic), Dial(21,classic)};
    return dials[size];
}
} // namespace

void center(Canvas& c, int x, int y, const char* s, uint32_t color, Font face)
{
    const int left = x - Canvas::textWidth(s,face)/2;
    if (!c.classic() && color == ink) c.text(left,y+1,s,highlight,face);
    c.text(left,y,s,color,face);
}

void plate(Canvas& c, Rect r)
{
    if (c.classic())
    {
        fade(c, r, 0xfff5faff, 0xffc4d4e6);
        c.fill({r.x, r.y, 1, r.h}, snow);
        c.fill({r.x+r.w-1, r.y, 1, r.h}, 0xff8ba1bc);
        return;
    }
    fade(c, r, 0xffcbcbc8, 0xffb3b3b0);
    c.fill({r.x, r.y, 1, r.h}, highlight);
    c.fill({r.x+r.w-1, r.y, 1, r.h}, 0xff969692);
}

void tab(Canvas& c, Rect r, int index, bool selected)
{
    if (c.classic())
    {
        static const char* const names[] = {"OUTPUT", "OSCILLATOR", "NOISE", "VELOCITY"};
        const int x = r.x, y = r.y+r.h-24;
        const auto color = selected ? navy : snow;
        fade(c,{x,y,r.w,24},selected ? 0xffe8ff77 : 0xff365178,selected ? lime : night);
        c.fill({x,y,r.w,1},selected ? snow : 0xff7086a2);
        if (index < 3)
        {
            char num[] = {'0',char('1'+index),0};
            c.text(x+10,y+8,num,selected ? cobalt : aqua);
            c.text(x+32,y+5,names[index],color,Font::ClassicTitle);
            for (int i=0; i<4; ++i)
                for (int j=0; j<10; ++j)
                {
                    const int px = x+r.w-24+5*i-j/2;
                    const auto stripe = selected ? cobalt : steel;
                    c.fill({px-1,y+7+j,2,1},stripe);
                    if (j%2) c.tint(px-2,y+7+j,stripe,128);
                }
        }
        else center(c,x+r.w/2,y+5,names[index],color,Font::ClassicTitle);
        c.fill({x+r.w-1,y,1,24},navy);
        return;
    }
    static const char* const names[] = {"output", "oscillator", "noise", "velocity"};
    const int y = r.y + r.h - 24;
    const Rect bar{r.x+1,y,r.w-2,24};
    fade(c,bar,selected ? litTop : 0xffd5d5d1,selected ? litBottom : 0xffbfbfbc);
    c.fill({bar.x,y,bar.w,1},selected ? accent : 0xff969692);
    c.fill({bar.x,y+1,bar.w,1},highlight);
    const int cx = r.x+r.w/2+5;
    const auto color = selected ? blue : ink;
    const int x = cx - Canvas::textWidth(names[index],Font::Title)/2 - 6;
    for (int i=0; i<7; ++i)
    {
        const int h = (i*2)/3;
        c.fill({x-6+i,y+12-h,1,2*h+1},color);
    }
    center(c,cx,y+5,names[index],color,Font::Title);
}

namespace
{
void star(Canvas& c, int x, int y, int radius, uint32_t disc, uint32_t sparkle)
{
    for (int j=-radius; j<=radius; ++j)
        for (int i=-radius; i<=radius; ++i)
        {
            const float dx = float(i), dy = float(j);
            c.tint(x+i,y+j,disc,unsigned(256*unit(radius+0.5f-std::sqrt(dx*dx+dy*dy))));
            const float edge = std::sqrt(std::fabs(dx)) + std::sqrt(std::fabs(dy));
            c.tint(x+i,y+j,sparkle,unsigned(256*unit((std::sqrt(float(radius))-0.08f-edge)*3)));
        }
}
} // namespace

void signature(Canvas& c, int x, int y)
{
    // Tilt the orbit around the star.
    for (int j = -14; j <= 14; ++j)
        for (int i = -31; i <= 31; ++i)
        {
            const float a = i / 29.0f, b = (j + i*0.28f) / 9.0f;
            const float distance = std::fabs(a*a+b*b - 1);
            if (distance < 0.17f)
                c.tint(x+i, y+j, cobalt, unsigned(unit(1-distance*6)*182));
        }
    star(c,x+20,y-6,6,lime,cobalt);
}

// Keep the slant of the Fonic mark, including the stems and dot, at fractional coverage.
void logo(Canvas& c, int x, int y)
{
    const auto mark = c.classic() ? cobalt : accent;
    for (int i = 0; i < 21; ++i)
        for (int j = 0; j < 79; ++j)
        {
            const float u = j + (i-12)*0.26f, v = float(i);
            const auto ellipse = [&](float cx, float cy, float rx, float ry) {
                const float a = (u-cx)/rx, b = (v-cy)/ry;
                return unit((1.0f-a*a-b*b)*std::min(rx,ry)*0.5f + 0.5f);
            };
            const auto stem = [&](float left, float right) { return unit(std::min(u-left+1,right-u)); };
            const float o = ellipse(32,12,7.4f,6.3f) - ellipse(32,12,3.1f,3.2f);
            const float n = ellipse(47,12,7,6.3f) - ellipse(47,12,2.7f,3.2f);
            const float arc = ellipse(69,12,7,6.3f) - ellipse(69,12,3.1f,3.2f);
            float a = std::max({o, v<12 ? n : 0.0f, (u>69 && std::fabs(v-12)<1.9f) ? 0.0f : arc});
            if (i>=2 && i<=5) a = std::max(a,stem(19,27));
            if (i>=5 && i<=18) a = std::max(a,stem(18,22));
            if (i>=7 && i<=9) a = std::max(a,stem(16,25));
            if (i>=12 && i<=18) a = std::max({a,stem(40,44.4f),stem(49.6f,54)});
            if (i>=6 && i<=18) a = std::max(a,stem(56,60));
            if (a>0) c.tint(x+j,y+i,c.classic() ? navy : ink,unsigned(a*256));
            if (i>=1 && i<5) c.tint(x+j,y+i,mark,unsigned(256*stem(56,60)));
        }
    star(c,x+8,y+11,8,mark,c.classic() ? lime : snow);
}

void key(Canvas& c, Rect r, const char* label, bool on, bool dark)
{
    if (c.classic())
    {
        lens(c,r,9,on ? 0xff749b02 : navy,dark ? steel : snow);
        lens(c,inner(r,1),8,on ? 0xffdcff41 : dark ? 0xff123585 : snow,
                          on ? 0xffadf100 : dark ? 0xff0057d8 : 0xffa6bad4,true);
    }
    else if (dark && !on)
    {
        lens(c,r,5,shade,highlight);
        lens(c,inner(r,1),4,graphite,0xff3d494e);
    }
    else capsule(c,r,on);

    const Font face = r.h >= 22 && Canvas::textWidth(label,Font::Body) <= r.w-10 ? Font::Body : Font::Small;
    const auto color = dark && !on ? snow : c.classic() ? navy : on ? blue : ink;
    const int cx = r.x+r.w/2;
    // The Advanced category key has room for two lines, e.g. Hi-hats And Cymbal.
    if (r.h >= 28 && Canvas::textWidth(label,face) > r.w-8)
    {
        const char* space = std::strchr(label,' ');
        if (space)
        {
            char first[32];
            std::snprintf(first,sizeof first,"%.*s",int(space-label),label);
            center(c,cx,r.y+3,first,color);
            center(c,cx,r.y+15,space+1,color);
            return;
        }
    }
    center(c,cx,r.y+(r.h-Canvas::textHeight(face))/2,label,color,face);
}

void arrow(Canvas& c, int x, int y, bool up, uint32_t color)
{
    for (int i=0; i<4; ++i)
        c.fill({x-3+i,y+(up ? 1-i : i-2),7-2*i,1},color);
}

void field(Canvas& c, Rect r, const char* name, const char* value, bool on)
{
    if (c.classic())
    {
        lens(c,r,7,steel,snow);
        lens(c,inner(r,1),6,on ? lime : 0xffc1d2e5,on ? 0xffecff93 : snow);
        const int y = r.y+(r.h-Canvas::textHeight(Font::Small))/2;
        c.text(r.x+7,y,name,0xff374e68);
        const int right = r.x+r.w-(r.w <= 60 ? 15 : 20);
        c.text(right-Canvas::textWidth(value),y,value,navy);
        arrow(c,r.x+r.w-9,y+5,false,cobalt);
        return;
    }
    const int y = r.y+(r.h-Canvas::textHeight(Font::Small))/2;
    const int left = r.x+7;
    const int split = left+Canvas::textWidth(name)+4;
    const Rect well{split,r.y,r.x+r.w-split,r.h};
    lens(c,well,4,shade,highlight);
    lens(c,inner(well,1),3,on ? accent : graphite,on ? blue : 0xff3d494e);
    c.text(left,y+1,name,highlight);
    c.text(left,y,name,ink);
    c.text(split+3,y,value,snow);
    arrow(c,r.x+r.w-8,y+5,false,snow);
}

void listRow(Canvas& c, Rect r, const char* label, bool on, int index)
{
    if (on && c.classic()) lens(c,r,9,0xffe6ff63,lime);
    else if (on) lens(c,r,5,litTop,litBottom);
    else c.fill({r.x+6,r.y+r.h-1,r.w-12,1},c.classic() ? 0xff9eb4cc : 0xffa4a4a0);
    const Font face = c.classic() ? Font::ClassicTitle : Font::Body;
    const int y = r.y+(r.h-Canvas::textHeight(face))/2;
    if (index >= 0)
    {
        char n[12];
        std::snprintf(n,sizeof n,"%03d",index+1);
        c.text(r.x+10,r.y+(r.h-9)/2,n,c.classic() ? cobalt : blue);
    }
    c.text(r.x+(index>=0 ? 46 : 10),y,label,c.classic() ? navy : ink,face);
    if (on && c.classic()) star(c,r.x+r.w-14,r.y+r.h/2,6,cobalt,lime);
    else if (on) c.fill({r.x+1,r.y+3,3,r.h-6},accent);
}

void knob(Canvas& c, Rect r, double norm, bool display)
{
    const int x = r.x+r.w/2, y = r.y+r.h/2;
    const int size = r.w <= 32 ? 0 : r.w <= 36 ? 1 : 2;
    const auto& dial = c.classic() ? dialFor<true>(size) : dialFor<false>(size);
    const int extent = dial.size+7;
    for (int j = -extent; j <= extent; ++j)
        for (int i = -extent; i <= extent; ++i)
        {
            const auto p = dial.tile[Dial::radius+j][Dial::radius+i];
            const auto alpha = p >> 24;
            if (alpha) c.tint(x+i,y+j,p,alpha == 255 ? 256 : alpha);
        }
    if (c.classic())
    {
        const int radius = dial.size;
        const auto a = (float(norm)-0.5f) * 1.5f*pi;
        const auto u = std::sin(a), v = -std::cos(a);
        for (int i=0; i<=12; ++i)
        {
            const float angle = (i-6)*pi/8;
            const int xx = int(std::lround((radius+3)*std::sin(angle)));
            const int yy = int(std::lround(-(radius+3)*std::cos(angle)));
            c.fill({x+xx-1,y+yy-1,2,2}, angle <= a ? (display ? lime : cobalt) : steel);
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
                c.tint(x+i,y+j,navy,unsigned(206*unit(2.4f-0.35f*d)));
                c.tint(x+i,y+j,lime,unsigned(256*unit(1.3f-0.45f*d)));
            }
        return;
    }
    const auto a = (float(norm)-0.5f) * 1.6f*pi;
    const auto u = std::sin(a), v = -std::cos(a);
    const float tip = 0.78f*dial.size;
    const int span = int(tip)+3;
    for (int j=-span; j<=span; ++j)
        for (int i=-span; i<=span; ++i)
        {
            const float along = std::clamp(i*u+j*v, 0.0f, tip);
            const float dx = i-along*u, dy = j-along*v;
            const float d2 = dx*dx + dy*dy;
            const float hub = i*i+j*j;
            const float opacity = unit(std::max(1.14f-0.36f*d2, 2.1f-0.15f*hub));
            if (!opacity) continue;
            c.tint(x+i,y+j,accent,unsigned(256*opacity));
            c.tint(x+i,y+j,snow,unsigned(120*unit(1-0.35f*((i+1)*(i+1)+(j+1)*(j+1)))));
        }
}

void fader(Canvas& c, Rect r, double norm, bool vertical)
{
    const int cx = r.x+r.w/2, cy = r.y+r.h/2;
    const int x = vertical ? cx : r.x + 7 + int(std::lround(norm*(r.w-14)));
    const int y = vertical ? r.y + 7 + int(std::lround((1.0-norm)*(r.h-14))) : cy;
    if (c.classic())
    {
        const Rect slot = vertical ? Rect{cx-4,r.y,8,r.h} : Rect{r.x,cy-4,r.w,8};
        lens(c,slot,4,steel,snow);
        lens(c,inner(slot,1),3,night,0xff1b3761);
        if (vertical)
            fade(c,{x-2,y,4,r.y+r.h-y-3},aqua,cobalt);
        else
            fade(c,{r.x+3,y-2,x-r.x-3,4},aqua,0xff036aff);
        const Rect thumb = vertical ? Rect{x-11,y-6,22,13} : Rect{x-8,y-8,17,17};
        lens(c,thumb,8,navy,snow);
        lens(c,inner(thumb,1),7,0xff1542c7,0xff02ceff,true);
        if (vertical) c.fill({x-7,y,14,2},lime);
        else c.fill({x-1,y-5,3,11},lime);
        return;
    }
    const Rect slot = vertical ? Rect{cx-10,r.y,20,r.h} : Rect{r.x,cy-7,r.w,14};
    lens(c,{slot.x,slot.y+1,slot.w,slot.h},10,shade,highlight);
    lens(c,slot,10,shade,0xff9c9c97);
    lens(c,inner(slot,2),8,0xff94948f,0xffbdbdb9);
    c.fill(vertical ? Rect{cx,r.y+6,1,r.h-12} : Rect{r.x+7,cy,r.w-14,1},shade);
    capsule(c, vertical ? Rect{x-12,y-8,25,17} : Rect{x-11,y-8,23,17}, false);
    c.fill(vertical ? Rect{x-6,y,13,1} : Rect{x,y-4,1,9},ink);
}

void inset(Canvas& c, Rect r)
{
    if (c.classic())
    {
        lens(c,r,15,steel,snow);
        lens(c,inner(r,1),14,0xff020c2c,0xff003471);
        lens(c,{r.x+3,r.y+2,r.w-6,12},9,0xff243f78,0xff091b43);
        return;
    }
    lens(c,{r.x,r.y+1,r.w,r.h},9,shade,highlight);
    lens(c,r,9,0xff90908b,0xffa2a29e);
    lens(c,inner(r,1),8,0xffa6a6a2,0xffb8b8b4);
}

void scope(Canvas& c, Rect r, bool filter, double shape, double cutoff, double q)
{
    if (c.classic())
        for (int x=0;x<r.w;x+=6)
            for (int y=0;y<r.h;y+=6)
                c.fill({r.x+x,r.y+y,1,1},0xff436282);
    const float blend = float(shape);
    float last = 0;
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
        if (!i) last = yf;
        const float lo = std::min(yf,last), hi = std::max(yf,last);
        for (int y = int(lo)-1; y <= int(hi)+2; ++y)
        {
            const float distance = std::max(lo-y, y-hi);
            c.tint(r.x+i,y,c.classic() ? aqua : ink,unsigned(256*unit(1.28f-distance)));
        }
        last = yf;
    }
}
} // namespace fonic::panel
