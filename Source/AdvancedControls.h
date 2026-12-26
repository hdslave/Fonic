// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <cstdint>

namespace fonic
{
enum AdvancedId : uint32_t
{
    VelBody = 33, VelTail, VelCut, Blend, FilterDepth, FilterAttack, FilterDecay, FilterTrack,
    OscTrack, Gate, Release, Bend, Legato, Glide, PressureTarget, PressureDepth, Morph, VelMorph,
    Sweep, SweepTime, Bursts, Spacing, Fall, Phase, Jitter, Click, Tone, Length, Punch,
    Ratio, Fine, Second, FM, ParameterCount
};

struct Control
{
    const char* key;
    const char* name;
    const char* label;
    float low, high, initial;
    const char* unit;
};

inline constexpr Control advanced[] = {
    {"velBody", "Vel > OSC Decay", "OSC DECAY", -3,3,0,"oct"},
    {"velTail", "Vel > Noise Decay", "NOISE DECAY", -3,3,0,"oct"},
    {"velCut", "Vel > Filter", "FILTER", -6,6,0,"oct"},
    {"blend", "Filter Blend", "BLEND", -2,2,0,""},
    {"filterDepth", "Filter Env Depth", "DEPTH", -8,8,0,"oct"},
    {"filterAttack", "Filter Env Attack", "ATTACK", 0,500,0,"ms"},
    {"filterDecay", "Filter Env Decay", "DECAY", 1,3000,120,"ms"},
    {"filterTrack", "Filter Tracking", "FILTER KEY", -100,100,0,"%"},
    {"oscTrack", "OSC Tracking", "OSC KEY", -100,100,100,"%"},
    {"gate", "Gate", "GATE", 0,1,0,""},
    {"release", "Gate Release", "RELEASE", 1,2000,40,"ms"},
    {"bend", "Pitch Bend", "BEND", 0,1,0,""},
    {"legato", "Legato", "LEGATO", 0,1,0,""},
    {"glide", "Glide", "GLIDE", 0,1000,0,"ms"},
    {"pressureTarget", "Pressure Target", "PRESSURE", 0,4,0,""},
    {"pressureDepth", "Pressure Depth", "AT DEPTH", -100,100,0,"%"},
    {"morph", "Morph", "MORPH", 0,100,0,"%"},
    {"velMorph", "Vel > Morph", "VEL MORPH", -100,100,0,"%"},
    {"sweep", "Pitch Sweep", "SWEEP", -72,72,0,"st"},
    {"sweepTime", "Sweep Time", "TIME", 1,1500,75,"ms"},
    {"bursts", "Clap Bursts", "BURSTS", 0,16,0,""},
    {"spacing", "Clap Spacing", "SPACING", 1,80,14,"ms"},
    {"fall", "Clap Fall", "FALL", 0.05f,4,0.95f,"dB/ms"},
    {"phase", "Start Phase", "PHASE", 0,360,45,"deg"},
    {"jitter", "Phase Variation", "VARIATION", 0,100,0,"%"},
    {"click", "Click Level", "CLICK", 0,100,0,"%"},
    {"tone", "Click Tone", "TONE", 100,16000,4500,"Hz"},
    {"length", "Click Length", "LENGTH", 0.2f,60,4,"ms"},
    {"punch", "Attack Punch", "PUNCH", 0,100,0,"%"},
    {"ratio", "OSC 2 Ratio", "RATIO", 0.125f,16,2,"x"},
    {"fine", "OSC 2 Fine", "FINE", -100,100,0,"ct"},
    {"second", "OSC 2 Mix", "MIX", 0,100,0,"%"},
    {"fm", "FM Depth", "FM DEPTH", 0,100,0,"%"}
};
static_assert(sizeof(advanced)/sizeof(Control) == ParameterCount - VelBody);
constexpr bool toggle(uint32_t id) { return id == Gate || id == Bend || id == Legato; }
constexpr bool steppedControl(uint32_t id) { return toggle(id) || id == PressureTarget || id == Bursts; }
inline constexpr const char* targets[] = {"Off","Cutoff","Pitch Mod","Mix","Morph"};

struct Settings
{
    std::array<float, ParameterCount - VelBody> data{};
    Settings() { for (uint32_t i = VelBody; i < ParameterCount; ++i) data[i - VelBody] = advanced[i - VelBody].initial; }
    float& operator[](AdvancedId id) { return data[id - VelBody]; }
    float operator[](AdvancedId id) const { return data[id - VelBody]; }
};
}
