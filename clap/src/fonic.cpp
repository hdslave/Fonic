// SPDX-License-Identifier: MIT
//
// Fonic as a CLAP instrument for the SP-16 (sp16plugins standard). The sound is
// Source/DrumVoice.h, shared unchanged with the JUCE plug-in. One monophonic drum voice: the last note-on
// retriggers it, like Microtonic.
//
// Threads: everything here runs on the host's audio thread (process) or main thread (state, params); nothing in
// process allocates, locks or logs. Parameters that are not linear store 0..1 and are mapped through the same curves
// as the JUCE plug-in, so each encoder step moves them evenly by ear.
#include "fonic.h"

#include "plugin_base.h"
#include "canvas.h"
#include "panel.h"
#include "skin_preference.h"
#include "presets.h"

#include "DrumVoice.h"
#include "Performance.h"
#include "Morph.h"
#include "snap.h"

#include <sixteen/screen.h>
#include <sixteen/screen-v1.h>

#include <clap/clap.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <new>

#if defined(__SSE__) || defined(_M_X64) || defined(_M_IX86)
#include <xmmintrin.h>
#endif

namespace fonic
{
using tpl::ParamInfo;

namespace
{
enum Param : clap_id
{
    kOscWave, kOscFreq, kPitchModShape, kPitchModAmt, kPitchModRate, kOscAttack, kOscDecay,
    kNoiseFiltMode, kNoiseFiltFreq, kNoiseQ, kNoiseEnvShape, kNoiseAttack, kNoiseDecay, kNoiseStereo,
    kMix, kEqFreq, kEqGain, kDistort, kLevel, kPan,
    kVelOsc, kVelNoise, kVelMod,
    kSnapKey, kSnapMode, kSnapOsc, kSnapOscDeg, kSnapNoise, kSnapNoiseDeg,
    kSnapOscAtk, kSnapOscDec, kSnapNoiseAtk, kSnapNoiseDec,
    kParamCount = ParameterCount
};

// ---- Stored 0..1 value -> value in the DrumVoice's units (same curves as the JUCE parameter layout) ----------------
double rFreq(double x) { return 20.0 * std::pow(1000.0, x); }                 // 20 Hz .. 20 kHz
double rModAmt(double x) { const double b = 2.0 * x - 1.0; return b * std::fabs(b) * 96.0; } // semitones
double rRate(double x) { return 20000.0 * std::pow(x, 1.0 / 0.3); }           // ms or Hz by shape
double rAttack(double x) { return x <= 0.0 ? 0.0 : x * std::pow(10.0, (12.0 * x - 7.0) / 5.0) * 1000.0; } // ms
double rDecay(double x) { return std::pow(10.0, 3.0 * x + 1.0); }             // 10 ms .. 10 s
double rQ(double x) { return 0.1 * std::pow(100000.0, x); }
double rNoiseDecay(double x) { return 6.6667 + (10000.0 - 6.6667) * std::pow(x, 1.0 / 0.3); }
// The curve falls without limit towards zero. -60 dB is silence, also for a value just above zero.
double rLevel(double x) { return x <= 0.0 ? -60.0 : std::clamp(60.0 * x - 49.0 - 1.0 / x, -60.0, 10.0); } // dB

// Audio-thread mapping: same curves in float via exp2/log2 identities (~1e-4 relative
// moves a frequency by <0.2 cents; the double r* above remain for value-to-text).
float rFreqF(float x) { return 20.0f * std::exp2 (x * 9.96578428f); }                    // 20 * 1000^x, log2(1000)
float rAttackF(float x) { return x <= 0.0f ? 0.0f : x * std::exp2 (((12.0f * x - 7.0f) / 5.0f) * 3.32192809f) * 1000.0f; } // log2(10)
float rDecayF(float x) { return std::exp2 ((3.0f * x + 1.0f) * 3.32192809f); }
float rQF(float x) { return 0.1f * std::exp2 (x * 16.60964047f); }                       // log2(100000)
float rRateF(float x) { return x <= 0.0f ? 0.0f : 20000.0f * std::exp2 (std::log2 (x) * (1.0f / 0.3f)); }
float rNoiseDecayF(float x) { return x <= 0.0f ? 6.6667f : 6.6667f + (10000.0f - 6.6667f) * std::exp2 (std::log2 (x) * (1.0f / 0.3f)); }

// The larger unit starts where the smaller one would round up to 1000.0.
void showHz(double f, char* o, uint32_t n)
{
    f >= 999.95 ? std::snprintf(o, n, "%.2f kHz", f / 1000.0) : std::snprintf(o, n, "%.1f Hz", f);
}
void showMs(double t, char* o, uint32_t n)
{
    t >= 999.95 ? std::snprintf(o, n, "%.2f s", t / 1000.0) : std::snprintf(o, n, "%.1f ms", t);
}
double noMinusZero(double x) { return std::fabs(x) < 0.05 ? 0.0 : x; } // for one decimal
void showSigned(double x, const char* unit, char* o, uint32_t n) { std::snprintf(o, n, "%+.1f %s", noMinusZero(x), unit); }
template <double (*F)(double)> void hzText(double v, char* o, uint32_t n) { showHz(F(v), o, n); }
template <double (*F)(double)> void msText(double v, char* o, uint32_t n) { showMs(F(v), o, n); }
template <double (*F)(double)> void stText(double v, char* o, uint32_t n) { showSigned(F(v), "st", o, n); }
template <double (*F)(double)> void plainText(double v, char* o, uint32_t n) { std::snprintf(o, n, "%.2f", F(v)); }
template <double (*F)(double)> void dbText(double v, char* o, uint32_t n) { std::snprintf(o, n, "%.1f dB", noMinusZero(F(v))); }
void dbLinText(double v, char* o, uint32_t n) { showSigned(v, "dB", o, n); }
void pctText(double v, char* o, uint32_t n) { std::snprintf(o, n, "%.0f %%", v * 100.0); }
void panText(double v, char* o, uint32_t n)
{
    std::snprintf(o, n, v < -0.005 ? "L%.0f" : (v > 0.005 ? "R%.0f" : "C"), std::fabs(v) * 100.0);
}
void velText(double v, char* o, uint32_t n) { std::snprintf(o, n, "%.0f %%", v * 100.0); }
void morphText(double v, char* o, uint32_t n) { std::snprintf(o, n, "%.2f", v); }
// Choices by name. The value is a whole number within the names (PluginBase::valueText).
struct Shapes { static constexpr const char* names[] = {"Decaying", "Sine", "Random"}; };
struct Envelopes { static constexpr const char* names[] = {"Exponential", "Linear", "Clap"}; };
struct Modes { static constexpr const char* names[] = {"Lowpass", "Bandpass", "Highpass"}; };
struct OffOn { static constexpr const char* names[] = {"Off", "On"}; };
struct Keys { static constexpr const char* const (&names)[12] = kKeyNames; };
struct Scales { static constexpr const char* const (&names)[7] = kModeNames; };
template <class List> void nameText(double v, char* o, uint32_t n)
{
    std::snprintf(o, n, "%s", List::names[std::lround(v)]);
}
void degText(double v, char* o, uint32_t n)
{
    char bits[8] = {};
    for (int d = 0; d < 7; ++d)
        bits[d] = ((int) std::lround(v) & (1 << d)) ? '1' + d : '-';
    std::snprintf(o, n, "%s", bits);
}

// ---- What the user typed: every text above reads back as the value it shows ------------------------------------------
bool same(const char* a, const char* b) // ignoring case, and spaces around a
{
    while (*a == ' ') ++a;
    for (; *b; ++a, ++b)
        if (std::tolower((unsigned char) *a) != std::tolower((unsigned char) *b))
            return false;
    while (*a == ' ') ++a;
    return ! *a;
}

// A number with one of these units, or none. A unit in thousands (kHz, s) multiplies.
using Units = std::initializer_list<const char*>;
bool readNumber(const char* s, double& number, Units units, Units thousands = {})
{
    char* end = nullptr;
    number = std::strtod(s, &end);
    if (end == s || ! std::isfinite(number))
        return false;
    if (same(end, ""))
        return true;
    for (const char* unit : units)
        if (same(end, unit))
            return true;
    for (const char* unit : thousands)
        if (same(end, unit))
        {
            number *= 1000.0;
            return true;
        }
    return false;
}

// The stored value whose rising curve F reaches the target.
template <double (*F)(double)> double stored(double target)
{
    if (target <= F(0.0)) return 0.0;
    if (target >= F(1.0)) return 1.0;
    double lo = 0.0, hi = 1.0;
    for (int i = 0; i < 60; ++i)
    {
        const double mid = 0.5 * (lo + hi);
        (F(mid) < target ? lo : hi) = mid;
    }
    return hi;
}

template <double (*F)(double)> bool curveFrom(const char* s, double* v, Units units, Units thousands = {})
{
    double number;
    if (! readNumber(s, number, units, thousands))
        return false;
    *v = stored<F>(number);
    return true;
}
bool scaledFrom(const char* s, double* v, Units units, double scale = 1.0)
{
    double number;
    if (! readNumber(s, number, units))
        return false;
    *v = number * scale;
    return true;
}
template <double (*F)(double)> bool hzFrom(const char* s, double* v) { return curveFrom<F>(s, v, {"hz"}, {"khz", "k"}); }
template <double (*F)(double)> bool msFrom(const char* s, double* v) { return curveFrom<F>(s, v, {"ms"}, {"s"}); }
bool amountFrom(const char* s, double* v) { return curveFrom<rModAmt>(s, v, {"st"}); }
bool qFrom(const char* s, double* v) { return curveFrom<rQ>(s, v, {}); }
bool levelFrom(const char* s, double* v) { return curveFrom<rLevel>(s, v, {"db"}); }
bool numberFrom(const char* s, double* v) { return scaledFrom(s, v, {}); }
bool dbFrom(const char* s, double* v) { return scaledFrom(s, v, {"db"}); }
bool pctFrom(const char* s, double* v) { return scaledFrom(s, v, {"%"}, 0.01); }
bool rateFrom(const char* s, double* v) // a time or a frequency by shape, on one curve
{
    double number;
    if (same(s, "hold") || (readNumber(s, number, {}) && number == 0.0))
    {
        *v = 0.0;
        return true;
    }
    // A zero with a unit is the shortest time or the slowest movement, not none at all.
    const bool read = curveFrom<rRate>(s, v, {"ms", "hz"}, {"s", "khz", "k"});
    *v = std::max(*v, 0.001);
    return read;
}
bool panFrom(const char* s, double* v)
{
    while (*s == ' ') ++s;
    const int side = std::tolower((unsigned char) *s);
    if (same(s, "c"))
    {
        *v = 0.0;
        return true;
    }
    return scaledFrom(side == 'l' || side == 'r' ? s + 1 : s, v, {"%"}, side == 'l' ? -0.01 : 0.01);
}
template <class List> bool nameFrom(const char* s, double* v)
{
    int i = 0;
    for (const char* name : List::names)
    {
        if (same(s, name))
        {
            *v = i;
            return true;
        }
        ++i;
    }
    return numberFrom(s, v);
}
bool degFrom(const char* s, double* v) // the degrees that are in, such as 1-3-5--
{
    if (same(s, ""))
        return false;
    int mask = 0;
    for (; *s; ++s)
        if (*s >= '1' && *s <= '7')
            mask |= 1 << (*s - '1');
        else if (*s != '-' && *s != ' ')
            return false;
    *v = mask;
    return true;
}

constexpr uint32_t kAuto = CLAP_PARAM_IS_AUTOMATABLE;
constexpr uint32_t kEnum = kAuto | CLAP_PARAM_IS_STEPPED | CLAP_PARAM_IS_ENUM;

template<AdvancedId Id>
void controlText(double v, char* out, uint32_t n)
{
    if constexpr (toggle(Id)) nameText<OffOn>(v, out, n);
    else if constexpr (Id == PressureTarget) std::snprintf(out, n, "%s", targets[(int)v]);
    else if constexpr (Id == Bursts)
    {
        if (v == 0) std::snprintf(out,n,"Auto");
        else std::snprintf(out,n,"%d",(int)v);
    }
    else
    {
        const auto& spec = advanced[Id - VelBody];
        std::snprintf(out, n, "%.5g%s%s", v, *spec.unit ? " " : "", spec.unit);
    }
}

template<AdvancedId Id>
bool controlFrom(const char* text, double* value)
{
    if constexpr (toggle(Id)) return nameFrom<OffOn>(text,value);
    if constexpr (Id == PressureTarget)
        for (unsigned i=0; i<5; ++i)
            if (same(text,targets[i])) { *value = i; return true; }
    if constexpr (Id == Bursts)
        if (same(text,"Auto")) { *value = 0; return true; }
    return readNumber(text,*value,{advanced[Id-VelBody].unit});
}

template<AdvancedId Id>
constexpr ParamInfo control()
{
    constexpr auto p = advanced[Id-VelBody];
    return {Id,p.name,p.low,p.high,p.initial, steppedControl(Id) ? kEnum : kAuto, controlText<Id>,controlFrom<Id>};
}

// Defaults are the JUCE plug-in's, expressed as stored 0..1 values. Ids are the parameter order: never change them.
const ParamInfo kParams[kParamCount] = {
    {kOscWave, "OSC Waveform", 0, 2, 0, kAuto, morphText, numberFrom},
    {kOscFreq, "OSC Freq", 0, 1, 0.5, kAuto, hzText<rFreq>, hzFrom<rFreq>},
    {kPitchModShape, "Pitch Mod Shape", 0, 2, 0, kEnum, nameText<Shapes>, nameFrom<Shapes>},
    {kPitchModAmt, "Pitch Mod Amount", 0, 1, 0.5, kAuto, stText<rModAmt>, amountFrom},
    {kPitchModRate, "Pitch Mod Rate", 0, 1, 0.2979512, kAuto, msText<rRate>, rateFrom},
    {kOscAttack, "OSC Attack", 0, 1, 0, kAuto, msText<rAttack>, msFrom<rAttack>},
    {kOscDecay, "OSC Decay", 0, 1, 0.5, kAuto, msText<rDecay>, msFrom<rDecay>},
    {kNoiseFiltMode, "Filter Mode", 0, 2, 0, kEnum, nameText<Modes>, nameFrom<Modes>},
    {kNoiseFiltFreq, "Filter Freq", 0, 1, 1, kAuto, hzText<rFreq>, hzFrom<rFreq>},
    {kNoiseQ, "Filter Q", 0, 1, 0.1698962, kAuto, plainText<rQ>, qFrom},
    {kNoiseEnvShape, "Noise Env Shape", 0, 2, 0, kEnum, nameText<Envelopes>, nameFrom<Envelopes>},
    {kNoiseAttack, "Noise Attack", 0, 1, 0, kAuto, msText<rAttack>, msFrom<rAttack>},
    {kNoiseDecay, "Noise Decay", 0, 1, 0.3526239, kAuto, msText<rNoiseDecay>, msFrom<rNoiseDecay>},
    {kNoiseStereo, "Noise Stereo", 0, 1, 0, kEnum, nameText<OffOn>, nameFrom<OffOn>},
    {kMix, "Mix", 0, 1, 0.5, kAuto, pctText, pctFrom},
    {kEqFreq, "EQ Freq", 0, 1, 0.5, kAuto, hzText<rFreq>, hzFrom<rFreq>},
    {kEqGain, "EQ Gain", -40, 40, 0, kAuto, dbLinText, dbFrom},
    {kDistort, "Distort", 0, 1, 0, kAuto, pctText, pctFrom},
    {kLevel, "Level", 0, 1, 0.8365888, kAuto, dbText<rLevel>, levelFrom},
    {kPan, "Pan", -1, 1, 0, kAuto, panText, panFrom},
    {kVelOsc, "Vel > OSC", 0, 2, 0, kAuto, velText, pctFrom},
    {kVelNoise, "Vel > Noise", 0, 2, 0, kAuto, velText, pctFrom},
    {kVelMod, "Vel > Mod", 0, 2, 0, kAuto, velText, pctFrom},
    {kSnapKey, "Snap Key", 0, 11, 0, kEnum, nameText<Keys>, nameFrom<Keys>},
    {kSnapMode, "Snap Scale", 0, 6, 0, kEnum, nameText<Scales>, nameFrom<Scales>},
    {kSnapOsc, "Pitch Snap OSC", 0, 1, 0, kEnum, nameText<OffOn>, nameFrom<OffOn>},
    {kSnapOscDeg, "OSC Snap Degrees", 0, 127, 127, kEnum, degText, degFrom},
    {kSnapNoise, "Pitch Snap Noise", 0, 1, 0, kEnum, nameText<OffOn>, nameFrom<OffOn>},
    {kSnapNoiseDeg, "Noise Snap Degrees", 0, 127, 127, kEnum, degText, degFrom},
    {kSnapOscAtk, "Snap OSC Attack", 0, 1, 0, kEnum, nameText<OffOn>, nameFrom<OffOn>},
    {kSnapOscDec, "Snap OSC Decay", 0, 1, 0, kEnum, nameText<OffOn>, nameFrom<OffOn>},
    {kSnapNoiseAtk, "Snap Noise Attack", 0, 1, 0, kEnum, nameText<OffOn>, nameFrom<OffOn>},
    {kSnapNoiseDec, "Snap Noise Decay", 0, 1, 0, kEnum, nameText<OffOn>, nameFrom<OffOn>},
    control<VelBody>(),
    control<VelTail>(),
    control<VelCut>(),
    control<Blend>(),
    control<FilterDepth>(),
    control<FilterAttack>(),
    control<FilterDecay>(),
    control<FilterTrack>(),
    control<OscTrack>(),
    control<Gate>(),
    control<Release>(),
    control<Bend>(),
    control<Legato>(),
    control<Glide>(),
    control<PressureTarget>(),
    control<PressureDepth>(),
    control<Morph>(),
    control<VelMorph>(),
    control<Sweep>(),
    control<SweepTime>(),
    control<Bursts>(),
    control<Spacing>(),
    control<Fall>(),
    control<Phase>(),
    control<Jitter>(),
    control<Click>(),
    control<Tone>(),
    control<Length>(),
    control<Punch>(),
    control<Ratio>(),
    control<Fine>(),
    control<Second>(),
    control<FM>()
};
static_assert(sizeof(kParams) / sizeof(kParams[0]) == kParamCount, "parameter table out of step with the enum");

constexpr clap_id kNone = CLAP_INVALID_ID;
// Slots 1-6 are the six encoders; 7 and 8 sit under SHIFT. Each page follows its section on the screen from top to
// bottom, so encoder 1 is its first control and the last encoder in use its last (SPEC 6.2). Output goes along each
// row. Below the frequency slider, Oscillator and Noise go down each column in turn.
const tpl::RemotePage kPages[] = {
    {"Output", {kMix, kEqFreq, kDistort, kEqGain, kLevel, kPan, kNone, kNone}},
    {"Oscillator", {kOscWave, kOscFreq, kPitchModAmt, kPitchModRate, kOscAttack, kOscDecay, kPitchModShape, kNone}},
    {"Noise", {kNoiseFiltMode, kNoiseFiltFreq, kNoiseQ, kNoiseEnvShape, kNoiseAttack, kNoiseDecay, kNoiseStereo, kNone}},
    {"Velocity", {kVelOsc, kVelNoise, kVelMod, VelBody, VelTail, VelCut, kNone, kNone}},
    {"Snap Pitch", {kSnapKey, kSnapMode, kSnapOsc, kSnapOscDeg, kSnapNoise, kSnapNoiseDeg, kNone, kNone}},
    {"Snap Time", {kSnapOscAtk, kSnapOscDec, kSnapNoiseAtk, kSnapNoiseDec, kNone, kNone, kNone, kNone}},
    {"Filter", {Blend, FilterDepth, FilterAttack, FilterDecay, FilterTrack, OscTrack, kNone, kNone}},
    {"Play", {Gate, Release, Bend, Legato, Glide, PressureTarget, kNone, kNone}},
    {"Perform", {PressureDepth, Morph, VelMorph, kNone, kNone, kNone, kNone, kNone}},
    {"Pitch + Clap", {Sweep, SweepTime, Bursts, Spacing, Fall, kNone, kNone, kNone}},
    {"Attack", {Phase, Jitter, Click, Tone, Length, Punch, kNone, kNone}},
    {"Oscillator 2", {Ratio, Fine, Second, FM, kNone, kNone, kNone, kNone}},
};

const char* const kFeatures[] = {CLAP_PLUGIN_FEATURE_INSTRUMENT, CLAP_PLUGIN_FEATURE_DRUM_MACHINE,
                                 CLAP_PLUGIN_FEATURE_SYNTHESIZER, CLAP_PLUGIN_FEATURE_STEREO, nullptr};
} // namespace

// The id never changes once released: projects store it (SPEC 1, Format and binary). The vendor credits the author
// of the plug-in Fonic was forked from.
const clap_plugin_descriptor_t kDescriptor = {CLAP_VERSION_INIT, "io.github.minitonic.minitonic", "Fonic",
                                              "hdslave x nicokaniak", "", "", "", "0.2.1",
                                              "Microtonic-style drum voice: oscillator, noise, distortion, EQ",
                                              kFeatures};

namespace
{
const tpl::PluginDef kDef = {&kDescriptor, kParams, tpl::paramCountOf(kParams), kPages,
                             sizeof(kPages) / sizeof(kPages[0]), false, 2};

constexpr uint32_t kChokeFrames = 64; // a choke fades over 1.5 ms: short enough to be "at once", long enough not to click

class Fonic;

// The plug-in's own page (SPEC 9, The plug-in's screen): org.sixteen.screen/2, and /1 for hosts that only have
// version 1. Panels: a touch pad for the noise filter (frequency left to right, Q bottom to top), the oscillator
// with its waveform and envelope, the noise section, and the output settings. Method bodies follow Fonic below.
class FonicScreen
{
  public:
    explicit FonicScreen(Fonic& m) : m_(m) {}
    void open(int width, int height);
    void close();
    uint32_t paint(tpl::Canvas& c, bool full, sixteen_screen_rect_t* dirty, uint32_t maxDirty);
    bool touch(int32_t phase, int32_t x, int32_t y);
    bool selectorTurn(int32_t delta);
    bool push();
    // An encoder was turned on the host's page (any thread): the lit tab follows that page.
    void followParam(uint32_t index);
    // A preset or state set every parameter: the finger no longer holds the control it was dragging. [main]
    void cancelDrag();
    void invalidate() { valid_ = false; }

    static const sixteen_plugin_screen_t kVersion2;
    static const sixteen_plugin_screen_v1_t kVersion1;

  private:
    enum Panel
    {
        kColOut, // the four sections, in the order of the remote-controls pages
        kColOsc,
        kColNoise,
        kColVel,
        kBrowse, // the preset browser, which covers the sections while it is open
        kPopup,  // a drop-down menu (key, scale, snap), modal while it is open
        kPanels
    };
    static constexpr int kSections = 4, kMaxCtl = 64, kMaxCats = 8;
    enum Kind
    {
        kKnob,
        kHSlider,
        kVSlider,
        kButton, // one step of a stepped parameter
        kDegree, // one bit of a degree mask
        kDropdown, // opens a drop-down menu; step = which popup
        kToggle
    };
    struct Ctl
    {
        clap_id id;
        Kind kind;
        tpl::Rect r;
        const char* label;
        int section;
        int step;
    };
    struct Cat
    {
        const char* name;
        int start, count;
    };
    struct View // what the page shows; a panel is repainted when its part of this changes
    {
        double v[kParamCount] = {};
        int page = 0, preset = -1, cat = 0, top = 0, popup = 0;
        double bpm = 0;
        std::array<float,3> hit{};
        bool browse = false;
    };
    void layout();
    void add(clap_id id, Kind kind, const tpl::Rect& r, const char* label, int section, int step = 0);
    bool differs(int panel, const View& a, const View& b) const;
    void draw(tpl::Canvas& c, int panel, const View& v);
    void drawAdvanced(tpl::Canvas& c, const View& v);
    void touchAdvanced(int phase, int x, int y);
    void drawBrowse(tpl::Canvas& c, const View& v);
    bool touchBrowse(int32_t phase, int32_t x, int32_t y);
    bool touchPopup(int32_t x, int32_t y);
    void drawPopup(tpl::Canvas& c, const View& v);
    double valueAt(const Ctl& k, const tpl::ParamInfo& p, int x, int y) const;
    int categoryOf(int preset) const;
    void showPreset(int preset);
    void takeHostPage();
    void selectPage(uint32_t page);
    void endDrag();

    Fonic& m_;
    int width_ = 0, height_ = 0;
    tpl::Rect rect_[kPanels], presetBtn_;
    Ctl ctl_[kMaxCtl];
    int nctl_ = 0;
    Cat cats_[kMaxCats];
    int ncat_ = 0, bcat_ = 0, btop_ = 0;
    appearance::Preference appearance_;
    View shown_{};
    bool valid_ = false; // false: the canvas holds nothing of ours yet
    bool browse_ = false, advanced_ = false, choosingB_ = false;
    int bPreset_ = -1, amount_ = 25;
    clap_id activeDial_ = kNone;
    uint32_t returnPage_ = 0;
    int popup_ = 0; // 0 none, 1 key, 2 scale, 3 osc snap, 4 noise snap
    uint32_t page_ = 0; // the encoders' page: a section, or one of the two snap pages, which light no tab
    std::atomic<uint32_t> hostPage_{0}, hostPageSerial_{0};
    uint32_t hostPageSeen_ = 0;
    int drag_ = -1; // the control being dragged
    int dragY0_ = 0;
    double dragV0_ = 0;
};

// Flush-to-zero for the audio thread (SPEC performance guide: handle either FPSCR setting). Restores the caller's mode.
struct ScopedFlushToZero
{
#if defined(__SSE__) || defined(_M_X64) || defined(_M_IX86)
    unsigned saved = _mm_getcsr();
    ScopedFlushToZero() { _mm_setcsr(saved | 0x8040u); } // FTZ | DAZ
    ~ScopedFlushToZero() { _mm_setcsr(saved); }
#elif defined(__arm__)
    unsigned saved;
    ScopedFlushToZero()
    {
        __asm__ volatile("vmrs %0, fpscr" : "=r"(saved));
        __asm__ volatile("vmsr fpscr, %0" ::"r"(saved | (1u << 24)));
    }
    ~ScopedFlushToZero() { __asm__ volatile("vmsr fpscr, %0" ::"r"(saved)); }
#elif defined(__aarch64__)
    unsigned long saved;
    ScopedFlushToZero()
    {
        __asm__ volatile("mrs %0, fpcr" : "=r"(saved));
        __asm__ volatile("msr fpcr, %0" ::"r"(saved | (1ul << 24)));
    }
    ~ScopedFlushToZero() { __asm__ volatile("msr fpcr, %0" ::"r"(saved)); }
#endif
};

class Fonic final : public tpl::PluginBase
{
  public:
    explicit Fonic(const clap_host_t* host) : PluginBase(host, kDef), screen_(*this) {}

    // The voice limits the pitch modulation by its shape: 48 st for Sine and Random, 2 kHz for Sine. The rate is a
    // decay time for Decaying and a frequency for the other two. At zero the pitch stays where the hit put it.
    void valueText(uint32_t index, double v, char* out, uint32_t size) const override
    {
        const int shape = (int) value(kPitchModShape);
        if (index == kPitchModRate && clamp(index, v) <= 0.0)
            std::snprintf(out, size, "Hold");
        else if (index == kPitchModAmt && shape != 0)
            showSigned(std::clamp(rModAmt(clamp(index, v)), -48.0, 48.0), "st", out, size);
        else if (index == kPitchModRate && shape != 0)
            showHz(std::min(rRate(clamp(index, v)), shape == 1 ? 2000.0 : 20000.0), out, size);
        else
            PluginBase::valueText(index, v, out, size);
    }

    FonicScreen& screen() { return screen_; }
    std::array<float,3> hit() const
    {
        return {hitValues_[0].load(),hitValues_[1].load(),hitValues_[2].load()};
    }
    int currentPreset() const { return preset_; }
    double bpm() const { return bpm_.load(std::memory_order_relaxed); }

    // Amount and Rate read differently for each shape (valueText): a host that keeps texts has to ask again. Tell it
    // once for each new shape, because a host may read every parameter again each time. Any thread.
    bool newShape()
    {
        const int shape = (int) value(kPitchModShape);
        return textShape_.exchange(shape, std::memory_order_acq_rel) != shape;
    }
    void textsChanged()
    {
        if (! newShape())
            return;
        textsChanged_.store(true, std::memory_order_release);
        if (host_->request_callback)
            host_->request_callback(host_);
    }

    using Dials = std::array<double,kParamCount>;
    const tpl::Extras& pair() const { return extras_; }
    bool canUndo() const { return undo_.valid; }

    Dials current() const
    {
        Dials a;
        for (unsigned i = 0; i < kParamCount; ++i) a[i] = value(i);
        return a;
    }

    Dials factory(int row) const
    {
        Dials a;
        for (unsigned i = 0; i < kParamCount; ++i)
            a[i] = i < kPresetValues ? clamp(i,kPresets[row].values[i]) : kParams[i].def;
        for (auto setting : kPresets[row].advanced)
            a[setting.id] = clamp(setting.id, setting.value);
        return a;
    }

    Dials factoryB(int row) const
    {
        auto b = factory(row);
        for (auto setting : kPresets[row].b)
            b[setting.id] = clamp(setting.id, setting.value);
        return b;
    }

    void remember()
    {
        undo_ = {current(),extras_,preset_,true};
        undo_.extra.audition = extras_.audition = 0;
    }

    void replace(const Dials& a)
    {
        setAllFromMain(a.data());
        markDirty();
        if (hostParams_ && hostParams_->rescan)
            hostParams_->rescan(host_,CLAP_PARAM_RESCAN_VALUES | (newShape() ? CLAP_PARAM_RESCAN_TEXT : 0));
    }

    void revert()
    {
        if (!undo_.valid) return;
        extras_ = undo_.extra;
        preset_ = undo_.name;
        undo_.valid = false;
        replace(undo_.a);
    }

    void capture(int row = -1)
    {
        remember();
        extras_.b = row < 0 ? undo_.a : factory(row);
        extras_.hasB = true;
        publishOnly();
    }

    void discard()
    {
        if (!extras_.hasB) return;
        remember();
        extras_.hasB = false;
        publishOnly();
    }

    void swapSides()
    {
        if (!extras_.hasB) return;
        remember();
        auto a = undo_.a;
        for (unsigned i = 0; i < kParamCount; ++i)
            if (!extras_.locks[i] && (i < kPresetValues || (i >= VelBody && i < Gate) || i >= Sweep))
                std::swap(a[i],extras_.b[i]);
        if (!extras_.locks[Morph]) a[Morph] = 100 - a[Morph];
        preset_ = -1;
        replace(a);
    }

    void audition(int side)
    {
        if (!extras_.hasB || extras_.audition == side) return;
        extras_.audition = side;
        publishOnly(false);
    }

    void lock(const tpl::Rows& rows)
    {
        if ((extras_.locks & rows) == rows) extras_.locks &= ~rows;
        else extras_.locks |= rows;
        publishOnly();
    }

    void vary(unsigned first, unsigned size, int percent, bool random)
    {
        if (percent == 0 || !size || first + size > kPresetCount) return;
        remember();
        auto a = undo_.a;
        auto draw = [this]() {
            uint32_t x = extras_.seed ? extras_.seed : 0x5a17bd1u;
            x ^= x << 13; x ^= x >> 17; x ^= x << 5;
            extras_.seed = x;
            return x;
        };
        // A whole donor keeps pitch shape/rate and noise envelopes together.
        const auto donor = factory(first + draw() % size);
        const double t = random ? 1.0 : 0.01 * percent;
        const bool takeModes = random || (int)(draw()%100) < percent;
        for (unsigned i = 0; i < kPresetValues; ++i)
        {
            if (extras_.locks[i] || i == kLevel || i == kPan) continue;
            if ((i == kPitchModShape || i == kPitchModRate) &&
                (extras_.locks[kPitchModShape] || extras_.locks[kPitchModRate])) continue;
            const bool group = (kParams[i].flags & CLAP_PARAM_IS_STEPPED) || i == kPitchModRate;
            if (group && !takeModes) continue;
            a[i] = group ? donor[i] : a[i] + t*(donor[i]-a[i]);
            if (i == kNoiseQ) a[i] = std::min(a[i],std::max(undo_.a[i],0.53));
        }
        preset_ = -1;
        replace(a);
    }

    // clap.preset-load: the host passes back the load key it got from the preset-discovery factory. [main]
    bool loadPreset(const char* key)
    {
        if (! key)
            return false;
        for (uint32_t i = 0; i < kPresetCount; ++i)
            if (! std::strcmp(kPresets[i].key, key))
            {
                remember();
                auto vals = factory((int)i);
                // A supplied pair replaces both sides. Leave a player's own B in
                // place when browsing singles, but don't carry a factory B over.
                if (kPresets[i].b.size())
                {
                    extras_.b = factoryB((int)i);
                    extras_.hasB = true;
                }
                else if (extras_.hasB && preset_ >= 0 && kPresets[preset_].b.size()
                         && extras_.b == factoryB(preset_))
                    extras_.hasB = false;
                for (unsigned j = 0; j < kParamCount; ++j)
                    if (extras_.locks[j]) vals[j] = undo_.a[j];
                preset_ = (int)i;
                replace(vals);
                if (hostPresetLoad_)
                    hostPresetLoad_->loaded(host_, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, key);
                return true;
            }
        if (hostPresetLoad_)
            hostPresetLoad_->on_error(host_, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, key, 0, "no such preset");
        return false;
    }

  protected:
    void onReplaceAll() override { screen_.cancelDrag(); screen_.invalidate(); }

    void onMainThread() override
    {
        if (textsChanged_.exchange(false, std::memory_order_acquire) && hostParams_ && hostParams_->rescan)
            hostParams_->rescan(host_, CLAP_PARAM_RESCAN_TEXT);
    }

    // The name on the screen belongs to the state. An unedited preset is known by its values; keep the key's hash with
    // an edited one, so that its name returns with the project too.
    uint64_t stateNote() const override
    {
        return preset_ >= 0 && presetByValues() != preset_ ? keyHash(kPresets[preset_].key) : 0;
    }

    void onStateLoaded(uint64_t note) override
    {
        undo_.valid = false;
        screen_.invalidate();
        preset_ = presetByValues();
        for (uint32_t i = 0; note && i < kPresetCount; ++i)
            if (keyHash(kPresets[i].key) == note)
            {
                preset_ = (int) i;
                break;
            }
        textsChanged();
    }

    bool onActivate(double sampleRate) override
    {
        voice_.prepare(sampleRate);
        playing_.prepare(sampleRate);
        for (unsigned i = VelBody; i < kParamCount; ++i)
            updateControl(i, audioValue(i));
        pushParams();
        onReset();
        return true;
    }

    void onReset() override
    {
        voice_.reset();
        playing_.reset();
        bends_.fill(0);
        pressures_.fill(0);
        extendedHit_ = false;
        live_ = false;
        chokeLeft_ = 0;
        dirty_ = true;
    }

    void onHostGesture(uint32_t index) override { screen_.followParam(index); }

    void updateControl(unsigned index, double v)
    {
        const auto id = static_cast<AdvancedId>(index);
        playing_.controls[id] = (float)v;
        const auto bit = uint64_t(1) << (index - VelBody);
        if (v == kParams[index].def) mode_ &= ~bit;
        else mode_ |= bit;
    }

    void onParamChanged(uint32_t index, double v) override
    {
        if ((mode_ & hasPair) && index != Morph && index != VelMorph) rebuild_ = true;
        // A pending group of edits is mapped together at the next slice.
        if (index >= VelBody)
        {
            updateControl(index,v);
            if (live_ && mode_) extendedHit_ = true;
        }
        if (!dirty_ && index == kPan && !mode_ && !extendedHit_)
            voice_.setPan((float) v);
        else
            dirty_ = true;
        if (index == kPitchModShape)
            textsChanged();
        screenChanged(); // a host-side edit shows on the page
    }

    clap_process_status onProcess(const clap_process_t* p) override
    {
        if (!p || p->audio_outputs_count < 1 || !p->audio_outputs || p->audio_outputs[0].channel_count < 1 ||
            !p->audio_outputs[0].data32 || !p->audio_outputs[0].data32[0] ||
            (p->audio_outputs[0].channel_count > 1 && !p->audio_outputs[0].data32[1]))
            return CLAP_PROCESS_ERROR;
        float* left = p->audio_outputs[0].data32[0];
        float* right = p->audio_outputs[0].channel_count > 1 ? p->audio_outputs[0].data32[1] : left;

        if (p->transport)
            updateTempo(*p->transport);
        ScopedFlushToZero ftz;
        slices(
            p, [&](uint32_t from, uint32_t to) { render(left + from, right + from, to - from, to, p); },
            [&](const clap_event_header_t* e) { handle(e, p->out_events); },
            [this] { return playing_.controls[Bend] || playing_.controls[PressureTarget]; });

        // Silent output and nothing pending: the host may stop calling process until the next note or edit (SPEC 11).
        return live_ || chokeLeft_ ? CLAP_PROCESS_CONTINUE : CLAP_PROCESS_SLEEP;
    }

  private:
    static uint64_t keyHash(const char* key) // FNV-1a
    {
        uint64_t h = 14695981039346656037ull;
        for (; *key; ++key)
            h = (h ^ (unsigned char) *key) * 1099511628211ull;
        return h;
    }

    int presetByValues() const
    {
        // Only legacy patches are identified by 23 values. Extended
        // presets have a saved key even if the main dials are unchanged.
        for (uint32_t i = 0; i < kOriginalPresets; ++i)
        {
            uint32_t j = 0;
            while (j < kPresetValues && value(j) == clamp(j, kPresets[i].values[j]))
                ++j;
            if (j == kPresetValues)
                return (int) i;
        }
        return -1;
    }

    void updateTempo(const clap_event_transport_t& t)
    {
        if ((t.flags & CLAP_TRANSPORT_HAS_TEMPO) && t.tempo > 0.0 && std::isfinite(t.tempo))
        {
            if (bpm_.load(std::memory_order_relaxed) == t.tempo) return;
            bpm_.store(t.tempo, std::memory_order_relaxed);
            if (timeSnap_) screenChanged();
        }
    }

    // Only remap a nonlinear curve when its own input changes. Keep the unsnapped
    // result here so key, scale and tempo always apply to the original value.
    struct Curve
    {
        float input = -1.0f; // stored controls are normalized
        float result = 0.0f;
        float map(float x, float (*convert)(float))
        {
            if (x != input)
            {
                input = x;
                result = convert(x);
            }
            return result;
        }
    };
    Curve oscFreq_, modRate_, oscAttack_, oscDecay_, noiseFreq_, noiseQ_, noiseAttack_, noiseDecay_, eqFreq_;

    static constexpr uint64_t hasPair = 1ull << 40;
    void onExtrasChanged() override
    {
        if (audioExtras().hasB) mode_ |= hasPair;
        else if (mode_ & hasPair)
        {
            mode_ &= ~hasPair;
            for (unsigned i = VelBody; i < kParamCount; ++i) updateControl(i,audioValue(i));
        }
        else return; // locks and the variation seed alone are editor-only
        rebuild_ = dirty_ = true;
        if (live_) extendedHit_ = true;
    }

    void pushParams(bool strike = false)
    {
        if (mode_ || extendedHit_)
        {
            if (mode_ & hasPair) mapPair(strike);
            else mapParams(playing_.patch);
            if (!strike) playing_.update(voice_);
        }
        else voice_.updateParams([this](DrumVoice::Params& q) { mapParams(q); });
        dirty_ = false;
    }

    void mapPair(bool strike)
    {
        const auto& x = audioExtras();
        if (rebuild_)
        {
            DrumVoice::Params a,b;
            Settings left,right;
            raw(a,[this](unsigned i) { return audioValue(i); });
            raw(b,[&x](unsigned i) { return x.b[i]; });
            for (unsigned i = VelBody; i < kParamCount; ++i)
            {
                left[(AdvancedId)i] = (float)audioValue(i);
                right[(AdvancedId)i] = (float)x.b[i];
            }
            pairPlan_.prepare(a,b,left,right,x.locks);
            rebuild_ = false;
        }
        pairPlan_.apply(playing_.patch,playing_.controls,playing_.velocity,playing_.pressure,strike,x.audition);
        quantize(playing_.patch);
    }

    void mapParams(DrumVoice::Params& q)
    {
        raw(q,[this](unsigned i) { return audioValue(i); });
        quantize(q);
    }

    template <class Values>
    void raw(DrumVoice::Params& q, Values v)
    {
        q.oscWave = (float) v(kOscWave);
        q.oscFreqHz = oscFreq_.map((float) v(kOscFreq), rFreqF);
        q.pitchModShape = (int) v(kPitchModShape);
        q.pitchModAmt = (float) rModAmt(v(kPitchModAmt));
        q.pitchModRate = modRate_.map((float) v(kPitchModRate), rRateF);
        q.oscAttackMs = oscAttack_.map((float) v(kOscAttack), rAttackF);
        q.oscDecayMs = oscDecay_.map((float) v(kOscDecay), rDecayF);
        q.noiseFiltMode = (float) v(kNoiseFiltMode);
        q.noiseFiltFreq = noiseFreq_.map((float) v(kNoiseFiltFreq), rFreqF);
        q.noiseQ = noiseQ_.map((float) v(kNoiseQ), rQF);
        q.noiseEnvShape = (int) v(kNoiseEnvShape);
        q.noiseAttackMs = noiseAttack_.map((float) v(kNoiseAttack), rAttackF);
        q.noiseDecayMs = noiseDecay_.map((float) v(kNoiseDecay), rNoiseDecayF);
        q.noiseStereo = v(kNoiseStereo) >= 0.5;
        q.mix = (float) v(kMix);
        q.eqFreq = eqFreq_.map((float) v(kEqFreq), rFreqF);
        q.eqGainDb = (float) v(kEqGain);
        q.distort = (float) v(kDistort);
        q.levelDb = (float) rLevel(v(kLevel));
        q.pan = (float) v(kPan);
        q.velOsc = (float) v(kVelOsc);
        q.velNoise = (float) v(kVelNoise);
        q.velMod = (float) v(kVelMod);
    }

    void quantize(DrumVoice::Params& q)
    {
        const auto v = [this](clap_id id) { return audioValue(id); };
        const int key = (int) v(kSnapKey), mode = (int) v(kSnapMode); // stepped params are already integral (clamp rounds them)
        if (v(kSnapOsc) >= 0.5)
            q.oscFreqHz = (float) snapFrequency(q.oscFreqHz, key, mode, (int) v(kSnapOscDeg));
        if (v(kSnapNoise) >= 0.5)
            q.noiseFiltFreq = (float) snapFrequency(q.noiseFiltFreq, key, mode, (int) v(kSnapNoiseDeg));
        timeSnap_ = v(kSnapOscAtk) >= 0.5 || v(kSnapOscDec) >= 0.5 ||
                    v(kSnapNoiseAtk) >= 0.5 || v(kSnapNoiseDec) >= 0.5;
        if (!timeSnap_) return;
        snappedBpm_ = bpm_.load(std::memory_order_relaxed);
        if (v(kSnapOscAtk) >= 0.5)
            q.oscAttackMs = (float) snapTime(q.oscAttackMs, snappedBpm_);
        if (v(kSnapOscDec) >= 0.5)
            q.oscDecayMs = (float) snapTime(q.oscDecayMs, snappedBpm_);
        if (v(kSnapNoiseAtk) >= 0.5)
            q.noiseAttackMs = (float) snapTime(q.noiseAttackMs, snappedBpm_);
        if (v(kSnapNoiseDec) >= 0.5)
            q.noiseDecayMs = (float) snapTime(q.noiseDecayMs, snappedBpm_);
    }

    void endNote(uint32_t time, const clap_output_events_t* out)
    {
        clap_event_note_t e{};
        e.header = {sizeof e, time, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_NOTE_END, 0};
        e.port_index = port_;
        e.channel = channel_;
        e.key = key_;
        e.note_id = noteId_;
        if (out && out->try_push) out->try_push(out, &e.header);
        live_ = false;
    }

    int processVoice(float* left, float* right, int frames)
    {
        if (extendedHit_ && playing_.moving()) return playing_.process(voice_,left,right,frames);
        return voice_.process(left,right,frames);
    }

    // The advertised port is stereo. If a host supplies a single
    // buffer, fold down the two rendered channels at unity centre gain.
    uint32_t renderMono(float* out, uint32_t frames)
    {
        constexpr uint32_t capacity = 64;
        float right[capacity];
        uint32_t done = 0;
        while (done < frames)
        {
            const uint32_t n = std::min(capacity, frames - done);
            const auto rendered = (uint32_t) processVoice(out + done, right, (int) n);
            for (uint32_t i = 0; i < rendered; ++i)
                out[done + i] = (out[done + i] + right[i]) * 0.5f;
            done += rendered;
            if (rendered < n || !voice_.isActive())
            {
                std::fill(out + done, out + frames, 0.0f);
                break;
            }
        }
        return done;
    }

    void render(float* left, float* right, uint32_t frames, uint32_t endFrame, const clap_process_t* p)
    {
        if (dirty_)
            pushParams();
        const uint32_t n = chokeLeft_ ? std::min(frames, chokeLeft_) : frames;
        const auto rendered = left == right ? renderMono(left, n)
                                            : (uint32_t) processVoice(left, right, (int) n);

        if (chokeLeft_)
        {
            // Flat slope at both ends. Reach zero on the final frame
            // and keep NOTE_END at its original sample across host slices.
            static constexpr auto fade = [] {
                std::array<float, kChokeFrames> gain{};
                for (uint32_t i = 0; i < kChokeFrames; ++i)
                {
                    const float x = (float) i / (kChokeFrames - 1);
                    gain[i] = x * x * (3.0f - 2.0f * x);
                }
                return gain;
            }();
            for (uint32_t i = 0; i < rendered; ++i)
            {
                const float g = fade[chokeLeft_ - 1 - i];
                left[i] *= g;
                if (right != left) right[i] *= g;
            }
            chokeLeft_ -= rendered;
            if (!chokeLeft_ || !voice_.isActive())
            {
                voice_.reset();
                chokeLeft_ = 0;
            }
            std::fill(left + n, left + frames, 0.0f);
            std::fill(right + n, right + frames, 0.0f);
        }

        if (live_ && !voice_.isActive())
            endNote(endFrame - frames + (rendered ? rendered - 1 : 0), p->out_events);
    }

    void expression(const clap_event_note_expression_t& e)
    {
        const bool tuning = e.expression_id == CLAP_NOTE_EXPRESSION_TUNING;
        if ((!tuning && e.expression_id != CLAP_NOTE_EXPRESSION_PRESSURE) || !std::isfinite(e.value) ||
            e.port_index > 0 || e.channel < -1 || e.channel > 15) return;
        const float v = (float)(tuning ? std::clamp(e.value,-120.,120.) : std::clamp(e.value,0.,1.));
        if (e.key == -1 && e.note_id == -1)
        {
            auto& dest = tuning ? bends_ : pressures_;
            if (e.channel < 0) dest.fill(v);
            else dest[e.channel] = v;
        }
        if (!live_ || (e.channel >= 0 && e.channel != channel_) || (e.key >= 0 && e.key != key_) ||
            (e.note_id >= 0 && e.note_id != noteId_)) return;
        (tuning ? playing_.bend : playing_.pressure) = v;
        if (mode_ && (tuning ? playing_.controls[Bend] : playing_.controls[PressureTarget])) dirty_ = true;
    }

    void handle(const clap_event_header_t* e, const clap_output_events_t* out)
    {
        if (paramEvent(e) || e->space_id != CLAP_CORE_EVENT_SPACE_ID)
            return;
        switch (e->type)
        {
        case CLAP_EVENT_NOTE_ON:
        {
            const auto& n = *reinterpret_cast<const clap_event_note_t*>(e);
            if (n.key < 0 || n.key > 127 || n.channel < 0 || n.channel > 15 || n.port_index != 0 ||
                !std::isfinite(n.velocity) || n.velocity < 0 || n.velocity > 1)
                return;
            const bool join = live_ && !chokeLeft_ && extendedHit_;
            if (live_)
                endNote(e->time, out); // the retrigger ends the previous note
            // The envelopes latch at note-on. Follow tempo-only changes
            // here without touching an ongoing hit or remapping every block.
            const bool map = dirty_ || (timeSnap_ && snappedBpm_ != bpm_.load(std::memory_order_relaxed));
            if (mode_)
            {
                extendedHit_ = true;
                playing_.bend = bends_[n.channel];
                playing_.pressure = pressures_[n.channel];
                playing_.velocity = (float)n.velocity;
                if (map || (mode_ & hasPair)) pushParams(true);
                const bool struck = playing_.note(voice_, n.key, (float)n.velocity, join);
                const auto& controls = playing_.controls;
                if (struck && (controls[VelBody] || controls[VelTail] || controls[VelCut]))
                {
                    const auto& hit = voice_.hitTargets();
                    hitValues_[0].store(hit.oscDecayMs,std::memory_order_relaxed);
                    hitValues_[1].store(hit.noiseDecayMs,std::memory_order_relaxed);
                    hitValues_[2].store(hit.noiseFiltFreq,std::memory_order_relaxed);
                    screenChanged();
                }
            }
            else
            {
                if (extendedHit_)
                {
                    extendedHit_ = false;
                    playing_.reset();
                    pushParams();
                }
                else if (map) pushParams();
                playing_.adopt(n.key, (float)n.velocity);
                playing_.pressure = pressures_[n.channel];
                playing_.bend = bends_[n.channel];
                voice_.noteOn(n.key, (float)n.velocity);
            }
            live_ = true;
            chokeLeft_ = 0;
            port_ = n.port_index;
            channel_ = n.channel;
            key_ = n.key;
            noteId_ = n.note_id;
            break;
        }
        case CLAP_EVENT_NOTE_EXPRESSION:
            expression(*reinterpret_cast<const clap_event_note_expression_t*>(e));
            break;
        case CLAP_EVENT_NOTE_OFF:
        case CLAP_EVENT_NOTE_CHOKE:
        {
            // -1 in port, channel, key or note_id matches everything (CLAP wildcards, SPEC 4).
            const auto& n = *reinterpret_cast<const clap_event_note_t*>(e);
            if (live_ && ! chokeLeft_ && (n.port_index < 0 || n.port_index == port_) &&
                (n.channel < 0 || n.channel == channel_) && (n.key < 0 || n.key == key_) &&
                (n.note_id < 0 || n.note_id == noteId_))
            {
                if (e->type == CLAP_EVENT_NOTE_CHOKE) chokeLeft_ = kChokeFrames;
                else playing_.off();
            }
            break;
        }
        case CLAP_EVENT_TRANSPORT:
            // Keep event order for a tempo change followed by a snapped
            // hit at the same frame. The current hit already latched its times.
            if (e->size >= sizeof(clap_event_transport_t))
                updateTempo(*reinterpret_cast<const clap_event_transport_t*>(e));
            break;
        default:
            break;
        }
    }

    const void* onExtension(const char* id) override
    {
        static const clap_plugin_note_ports_t kNotePorts = {
            [](const clap_plugin_t*, bool input) -> uint32_t { return input ? 1 : 0; },
            [](const clap_plugin_t*, uint32_t index, bool input, clap_note_port_info_t* info) -> bool
            {
                if (! input || index != 0)
                    return false;
                *info = {};
                info->id = 0;
                info->supported_dialects = CLAP_NOTE_DIALECT_CLAP;
                info->preferred_dialect = CLAP_NOTE_DIALECT_CLAP;
                std::snprintf(info->name, sizeof info->name, "Notes");
                return true;
            }};
        if (! std::strcmp(id, CLAP_EXT_NOTE_PORTS))
            return &kNotePorts;
        if (! std::strcmp(id, CLAP_EXT_PRESET_LOAD) || ! std::strcmp(id, CLAP_EXT_PRESET_LOAD_COMPAT))
        {
            static const clap_plugin_preset_load_t kPresetLoad = {
                [](const clap_plugin_t* p, uint32_t kind, const char* location, const char* key) -> bool
                {
                    if (kind != CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN || location || ! key)
                        return false;
                    return static_cast<Fonic*>(PluginBase::from(p))->loadPreset(key);
                }};
            return &kPresetLoad;
        }
        if (! std::strcmp(id, SIXTEEN_EXT_SCREEN))
            return &FonicScreen::kVersion2;
        if (! std::strcmp(id, SIXTEEN_EXT_SCREEN_V1))
            return &FonicScreen::kVersion1;
        return nullptr;
    }

    struct History { Dials a; tpl::Extras extra; int name; bool valid; } undo_{};
    std::atomic<float> hitValues_[3]{{0},{0},{0}};
    MorphPlan pairPlan_;
    bool rebuild_ = true;
    FonicScreen screen_;
    int preset_ = -1; // the bundled preset loaded last, for the screen
    std::atomic<bool> textsChanged_{false};
    std::atomic<int> textShape_{0}; // the shape the host was last told about; a new instance has the default, Decaying
    std::atomic<double> bpm_{120.0}; // the host transport's tempo; snapTime's reference
    DrumVoice voice_;
    Performance playing_;
    uint64_t mode_ = 0;
    bool extendedHit_ = false;
    std::array<float,16> bends_{}, pressures_{};
    bool dirty_ = true;
    bool timeSnap_ = false;
    double snappedBpm_ = 120.0;
    bool live_ = false;
    uint32_t chokeLeft_ = 0;
    int16_t port_ = 0, channel_ = 0, key_ = 0;
    int32_t noteId_ = -1;
};

// ---- The screen page ---------------------------------------------------------------------------------------------
// Four sections as in the desktop editor (OUTPUT, OSCILLATOR, NOISE, VELOCITY), which are also the four
// remote-controls pages: tapping a section lights its tab and asks the host to put its six encoders on that page
// (SPEC 6.2); turning an encoder lights its section. Painting follows the template: each section is compared with
// what it showed and repainted alone, clipped to its own rectangle, which is then reported as dirty (SPEC 9).
namespace
{
bool stepped(const tpl::ParamInfo& p) { return (p.flags & CLAP_PARAM_IS_STEPPED) != 0; }

double normOf(const tpl::ParamInfo& p, double v)
{
    const double span = p.max - p.min;
    return span > 0 ? std::min(1.0, std::max(0.0, (v - p.min) / span)) : 0.0;
}

// The remote-controls page that holds a parameter.
uint32_t pageOf(clap_id id)
{
    uint32_t page = 0;
    for (const auto& p : kPages)
    {
        for (clap_id slot : p.params)
            if (slot == id)
                return page;
        ++page;
    }
    return 0;
}

tpl::Rect grow(const tpl::Rect& r, int dx, int dy) { return {r.x - dx, r.y - dy, r.w + 2 * dx, r.h + 2 * dy}; }

// The preset browser's geometry (a canvas of 780 x 285).
constexpr int kBrowseRows = 10, kBrowseRowH = 24, kBrowseTop = 40;
constexpr tpl::Rect classicKey{346,6,82,26}, desktopKey{432,6,92,26}, advancedKey{532,6,128,26};
tpl::Rect closeRect() { return {668, 6, 106, 26}; }
tpl::Rect catRect(int i, int n)
{
    const int pitch = std::min(34, 240 / std::max(1, n));
    return {6, kBrowseTop + i * pitch, 170, pitch - 4};
}
tpl::Rect rowRect(int k) { return {184, kBrowseTop + k * kBrowseRowH, 540, kBrowseRowH - 2}; }
tpl::Rect popupRect(int rows, int rowH)
{
    const int h = rows * rowH + 8;
    return {290, std::max(2, (285 - h) / 2), 200, h};
}
tpl::Rect upRect() { return {732, kBrowseTop, 42, 110}; }
tpl::Rect downRect() { return {732, kBrowseTop + 120, 42, 110}; }
} // namespace

int FonicScreen::categoryOf(int preset) const
{
    for (int i = 0; i < ncat_; ++i)
        if (preset >= cats_[i].start && preset < cats_[i].start + cats_[i].count)
            return i;
    return 0;
}

void FonicScreen::showPreset(int preset)
{
    bcat_ = categoryOf(preset);
    const int local = preset - cats_[bcat_].start;
    if (local < btop_)
        btop_ = local;
    else if (local >= btop_ + kBrowseRows)
        btop_ = local - kBrowseRows + 1;
}

void FonicScreen::add(clap_id id, Kind kind, const tpl::Rect& r, const char* label, int section, int step)
{
    if (nctl_ < kMaxCtl)
        ctl_[nctl_++] = {id, kind, r, label, section, step};
}

void FonicScreen::layout()
{
    const int gap = 0;
    const int widths[3] = {199, 246, 246};
    int x = gap;
    for (int s = 0; s < kSections; ++s)
    {
        const int w = s < 3 ? widths[s] : width_ - gap - x;
        rect_[s] = {x, gap, w, height_ - 2 * gap};
        x += w + gap;
    }
    rect_[kBrowse] = {0, 0, width_, height_};
    rect_[kPopup] = popupRect(12, 20).intersect({0, 0, width_, height_}); // the largest menu, the key's twelve rows
    nctl_ = 0;

    auto knobAt = [&](clap_id id, int cx, int cy, int rad, const char* label, int s) {
        add(id, kKnob, {cx - rad, cy - rad, 2 * rad, 2 * rad}, label, s);
    };

    {
        presetBtn_ = {88, 5, 104, 22};
        add(kSnapKey, kDropdown, {9, 34, 60, 21}, "key", kColOut, 1);
        add(kSnapMode, kDropdown, {71, 34, 120, 21}, "scale", kColOut, 2);
        add(kMix, kHSlider, {12, 74, 175, 16}, "mix", kColOut);
        add(kEqFreq, kHSlider, {12, 106, 175, 16}, "eq freq", kColOut);
        knobAt(kDistort, 51, 154, 17, "distort", kColOut);
        knobAt(kEqGain, 148, 154, 17, "eq gain", kColOut);
        knobAt(kLevel, 51, 217, 17, "level", kColOut);
        knobAt(kPan, 148, 217, 17, "pan", kColOut);
    }
    {
        const tpl::Rect s = rect_[kColOsc];
        knobAt(kOscWave, s.x + 123, 42, 20, "waveform", kColOsc);
        add(kOscFreq, kHSlider, {s.x + 14, 87, s.w - 28, 16}, "osc freq", kColOsc);
        add(kSnapOsc, kDropdown, {s.x + 11, 121, 124, 20}, "snap", kColOsc, 3);
        add(kPitchModShape, kButton, {s.x + 11, 155, 60, 22}, "decay", kColOsc, 0);
        add(kPitchModShape, kButton, {s.x + 11, 180, 60, 22}, "sine", kColOsc, 1);
        add(kPitchModShape, kButton, {s.x + 11, 205, 60, 22}, "random", kColOsc, 2);
        knobAt(kPitchModAmt, s.x + 105, 164, 16, "amount", kColOsc);
        knobAt(kPitchModRate, s.x + 105, 222, 16, "rate", kColOsc);
        add(kSnapOscAtk, kToggle, {s.x + 146, 123, 36, 19}, "sync", kColOsc);
        add(kSnapOscDec, kToggle, {s.x + 196, 123, 36, 19}, "sync", kColOsc);
        add(kOscAttack, kVSlider, {s.x + 156, 151, 16, 79}, "attack", kColOsc);
        add(kOscDecay, kVSlider, {s.x + 206, 151, 16, 79}, "decay", kColOsc);
    }
    {
        const tpl::Rect s = rect_[kColNoise];
        knobAt(kNoiseFiltMode, s.x + 123, 42, 20, "filter mode", kColNoise);
        add(kNoiseStereo, kToggle, {s.x + 155, 37, 64, 23}, "stereo", kColNoise);
        add(kNoiseFiltFreq, kHSlider, {s.x + 14, 87, s.w - 28, 16}, "filter freq", kColNoise);
        add(kSnapNoise, kDropdown, {s.x + 11, 121, 124, 20}, "snap", kColNoise, 4);
        add(kNoiseEnvShape, kButton, {s.x + 75, 155, 60, 22}, "exp", kColNoise, 0);
        add(kNoiseEnvShape, kButton, {s.x + 75, 180, 60, 22}, "linear", kColNoise, 1);
        add(kNoiseEnvShape, kButton, {s.x + 75, 205, 60, 22}, "clap", kColNoise, 2);
        knobAt(kNoiseQ, s.x + 39, 189, 18, "filter q", kColNoise);
        add(kSnapNoiseAtk, kToggle, {s.x + 146, 123, 36, 19}, "sync", kColNoise);
        add(kSnapNoiseDec, kToggle, {s.x + 196, 123, 36, 19}, "sync", kColNoise);
        add(kNoiseAttack, kVSlider, {s.x + 156, 151, 16, 79}, "attack", kColNoise);
        add(kNoiseDecay, kVSlider, {s.x + 206, 151, 16, 79}, "decay", kColNoise);
    }
    {
        const tpl::Rect s = rect_[kColVel];
        knobAt(kVelOsc, s.x + s.w / 2, 43, 22, "osc", kColVel);
        knobAt(kVelNoise, s.x + s.w / 2, 128, 22, "noise", kColVel);
        knobAt(kVelMod, s.x + s.w / 2, 213, 22, "mod", kColVel);
    }

    cats_[0] = {};
    ncat_ = 0;
    for (uint32_t i = 0; i < kPresetCount && ncat_ <= kMaxCats; ++i)
        if (ncat_ == 0 || std::strcmp(kPresets[i].category, cats_[ncat_ - 1].name) != 0)
        {
            if (ncat_ == kMaxCats)
                break;
            cats_[ncat_++] = {kPresets[i].category, (int) i, 1};
        }
        else
            ++cats_[ncat_ - 1].count;
}

void FonicScreen::open(int width, int height)
{
    appearance_ = appearance::current();
    width_ = width;
    height_ = height;
    layout();
    valid_ = false;
    browse_ = choosingB_ = false;
    popup_ = 0;
    endDrag(); // a new canvas: the controls are somewhere else now
    m_.screenRendered();
    takeHostPage();        // an encoder may have lit another section while the screen was closed
    m_.suggestPage(page_); // the first page too: the host's page may have moved since the last time (SPEC 6.2)
}

void FonicScreen::close()
{
    endDrag();
    m_.audition(0);
    browse_ = choosingB_ = false;
    popup_ = 0;
}

void FonicScreen::followParam(uint32_t index)
{
    hostPage_.store(pageOf(index), std::memory_order_relaxed);
    hostPageSerial_.fetch_add(1, std::memory_order_release);
    m_.screenChanged();
}

void FonicScreen::takeHostPage()
{
    const uint32_t serial = hostPageSerial_.load(std::memory_order_acquire);
    if (serial == hostPageSeen_)
        return;
    hostPageSeen_ = serial;
    page_ = hostPage_.load(std::memory_order_relaxed); // an encoder was turned on the host's page
    if (page_ >= 6 && !advanced_ && !browse_ && !popup_)
    {
        endDrag();
        advanced_ = true;
        returnPage_ = 0;
        valid_ = false;
    }
}

void FonicScreen::selectPage(uint32_t page)
{
    if (page >= (advanced_ ? std::size(kPages) : kSections))
        return;
    takeHostPage(); // an encoder turned before this must not light its section over the one chosen now
    page_ = page;
    m_.suggestPage(page); // also for the lit section: a tap brings the encoders back when the host's page has moved
}

void FonicScreen::endDrag()
{
    // A drag ends with its gesture, also when the page closes or the canvas changes under the finger: after
    // on_close no touch UP arrives (SPEC 9.7).
    if (drag_ < 0 && activeDial_ == kNone) return;
    const clap_id id = activeDial_ != kNone ? activeDial_ : ctl_[drag_].id;
    activeDial_ = kNone;
    drag_ = -1;
    m_.editFromScreen(id, m_.value(id), tpl::PluginBase::Gesture::End);
}

void FonicScreen::cancelDrag()
{
    if (drag_ < 0 && activeDial_ == kNone) return;
    const clap_id id = activeDial_ != kNone ? activeDial_ : ctl_[drag_].id;
    activeDial_ = kNone;
    drag_ = -1;
    m_.endGesture(id);
}

bool FonicScreen::differs(int panel, const View& a, const View& b) const
{
    if (panel == kBrowse)
        return a.cat != b.cat || a.top != b.top || a.preset != b.preset;
    if (panel == kPopup)
    {
        if (a.popup != b.popup)
            return true;
        for (clap_id id : {kSnapKey, kSnapMode, kSnapOsc, kSnapOscDeg, kSnapNoise, kSnapNoiseDeg})
            if (a.v[id] != b.v[id])
                return true;
        return false;
    }
    if (a.bpm != b.bpm &&
        ((panel == kColOsc && (b.v[kSnapOscAtk] || b.v[kSnapOscDec])) ||
         (panel == kColNoise && (b.v[kSnapNoiseAtk] || b.v[kSnapNoiseDec]))))
        return true;
    if ((a.page == panel) != (b.page == panel))
        return true;
    if (panel == kColOut && a.preset != b.preset)
        return true;
    for (int i = 0; i < nctl_; ++i)
        if (ctl_[i].section == panel && a.v[ctl_[i].id] != b.v[ctl_[i].id])
            return true;
    if (panel == kColOsc || panel == kColNoise) // the snapped display depends on the output section's key/mode
        for (clap_id id : {kSnapKey, kSnapMode, kSnapOsc, kSnapOscDeg, kSnapNoise, kSnapNoiseDeg,
                           kSnapOscAtk, kSnapOscDec, kSnapNoiseAtk, kSnapNoiseDec})
            if (a.v[id] != b.v[id])
                return true;
    return false;
}

uint32_t FonicScreen::paint(tpl::Canvas& c, bool full, sixteen_screen_rect_t* dirty, uint32_t maxDirty)
{
    m_.screenRendered(); // from here on, a change asks for a new render
    if (maxDirty == 0)
    {
        if (full)
            valid_ = false;
        return 0;
    }
    if (c.width() != width_ || c.height() != height_)
        open(c.width(), c.height());
    takeHostPage();
    c.setSkin(appearance_.skin);
    View now{};
    for (uint32_t i = 0; i < kParamCount; ++i)
        now.v[i] = m_.value(i);
    now.page = (int) page_;
    now.preset = choosingB_ ? bPreset_ : m_.currentPreset();
    now.browse = browse_;
    now.cat = bcat_;
    now.top = btop_;
    now.popup = popup_;
    now.bpm = m_.bpm();
    if (advanced_ && page_ == 3) now.hit = m_.hit();

    full = full || ! valid_ || now.browse != shown_.browse || now.popup != shown_.popup;
    if (advanced_ && !browse_)
    {
        if (!full && now.page == shown_.page && now.bpm == shown_.bpm && now.hit == shown_.hit)
        {
            bool changed = false;
            for (const auto id : kPages[page_].params)
                if (id != kNone && now.v[id] != shown_.v[id]) changed = true;
            if (page_ == 1 || page_ == 2 || page_ == 3)
                for (unsigned i = 0; i < VelBody; ++i) changed |= now.v[i] != shown_.v[i];
            if (!changed) return 0;
        }
        c.setClip({0,0,c.width(),c.height()});
        if (c.width()>780 || c.height()>285)
            c.fill({0,0,c.width(),c.height()},panel::snow);
        drawAdvanced(c,now);
        shown_ = now;
        valid_ = true;
        dirty[0] = {0,0,(uint16_t)c.width(),(uint16_t)c.height()};
        return 1;
    }
    tpl::Rect painted[kPanels];
    uint32_t count = 0;
    if (full)
    {
        c.setClip({0, 0, c.width(), c.height()});
        c.fill({0, 0, c.width(), c.height()}, panel::snow);
    }
    for (int p = 0; p < kPanels; ++p)
    {
        if (p == kBrowse && ! browse_)
            continue;
        if (p == kPopup && ! popup_)
            continue;
        if (browse_ && p < kBrowse) // the browser covers the sections
            continue;
        // A host edit can repaint a section underneath an open menu.
        // Composite the menu last even when its selected row stayed put.
        if (!full && !(p == kPopup && count) && !differs(p, now, shown_))
            continue;
        const tpl::Rect r = rect_[p].intersect({0, 0, c.width(), c.height()});
        if (r.empty())
            continue;
        c.setClip(r); // this panel cannot paint outside its own rectangle
        draw(c, p, now);
        painted[count++] = r;
    }
    shown_ = now;
    valid_ = true;

    auto out = [&](const tpl::Rect& r) {
        return sixteen_screen_rect_t{static_cast<int16_t>(r.x), static_cast<int16_t>(r.y),
                                     static_cast<uint16_t>(r.w), static_cast<uint16_t>(r.h)};
    };
    if (full)
    {
        dirty[0] = out({0, 0, c.width(), c.height()});
        return 1;
    }
    if (count > maxDirty)
    {
        tpl::Rect all;
        for (uint32_t i = 0; i < count; ++i)
            all = all.unite(painted[i]);
        dirty[0] = out(all);
        return 1;
    }
    for (uint32_t i = 0; i < count; ++i)
        dirty[i] = out(painted[i]);
    return count;
}

namespace
{
// What a control shows. With a snap on, the display is the quantized value the voice really uses, not the raw knob
// position: the jump you hear is the jump you see.
void displayText(const tpl::PluginBase& m, char* out, uint32_t n, clap_id id, double value, double bpm)
{
    auto shown = [&](double (*range)(double), clap_id ena) {
        if (m.value(ena) < 0.5)
            return false;
        showMs(snapTime(range(value), bpm), out, n);
        return true;
    };
    auto shownHz = [&](clap_id ena, clap_id mask) {
        if (m.value(ena) < 0.5)
            return false;
        showHz(snapFrequency(rFreq(value), (int) std::lround(m.value(kSnapKey)), (int) std::lround(m.value(kSnapMode)),
                             (int) std::lround(m.value(mask))), out, n);
        return true;
    };
    if (id == kOscAttack && shown(rAttack, kSnapOscAtk))
        return;
    if (id == kOscDecay && shown(rDecay, kSnapOscDec))
        return;
    if (id == kNoiseAttack && shown(rAttack, kSnapNoiseAtk))
        return;
    if (id == kNoiseDecay && shown(rNoiseDecay, kSnapNoiseDec))
        return;
    if (id == kOscFreq && shownHz(kSnapOsc, kSnapOscDeg))
        return;
    if (id == kNoiseFiltFreq && shownHz(kSnapNoise, kSnapNoiseDeg))
        return;
    m.valueText(id, value, out, n);
}
} // namespace

void FonicScreen::draw(tpl::Canvas& c, int panel, const View& v)
{
    using namespace fonic::panel;
    if (panel == kBrowse) return drawBrowse(c, v);
    if (panel == kPopup) return drawPopup(c, v);
    const auto r = rect_[panel];
    const auto labelColor = c.classic() ? navy : ink;
    const auto valueColor = c.classic() ? cobalt : blue;
    plate(c, r);
    tab(c, r, panel, v.page == panel);
    if (panel == kColOut)
    {
        logo(c, 6, 5);
        const char* name = v.preset >= 0 ? kPresets[v.preset].name : "Presets";
        char preset[32];
        // Keep the identifying suffix on long names. The browser always shows the full name.
        if (Canvas::textWidth(name) > presetBtn_.w-10)
        {
            const auto length = std::strlen(name);
            int prefix = std::min(int(length)-4, int(sizeof preset)-7);
            do
                std::snprintf(preset,sizeof preset,"%.*s...%s",prefix--,name,name+length-3);
            while (prefix > 0 && Canvas::textWidth(preset) > presetBtn_.w-10);
            name = preset;
        }
        key(c,presetBtn_,name,false,true);
    }
    else if (panel == kColOsc || panel == kColNoise)
    {
        const bool filter = panel == kColNoise;
        const double shape = v.v[filter ? kNoiseFiltMode : kOscWave];
        if (c.classic()) inset(c,{r.x+8,6,r.w-16,72});
        scope(c, {r.x+20, 17, 65, 32}, filter, shape, v.v[kNoiseFiltFreq], v.v[kNoiseQ]);
        center(c,r.x+52,55,filter ? "filter" : "waveform",c.classic() ? snow : ink,Font::Body);
        if (!filter)
        {
            const int wave = shape < 0.5 ? 0 : shape < 1.5 ? 1 : 2;
            static constexpr const char* waves[][3] = {{"sine","tri","saw"},{"SINE","TRI","SAW"}};
            center(c,r.x+187,21,waves[c.classic()][wave],c.classic() ? lime : ink,
                   c.classic() ? Font::ClassicTitle : Font::Title);
        }
        if (!c.classic())
            inset(c,filter ? tpl::Rect{r.x+69,144,174,115} : tpl::Rect{r.x+5,144,131,115});
    }
    for (int i = 0; i < nctl_; ++i)
    {
        const Ctl& k = ctl_[i];
        if (k.section != panel) continue;
        const auto& p = m_.param(k.id);
        const double value = v.v[k.id];
        const int cx = k.r.x+k.r.w/2;
        char val[32];
        displayText(m_, val, sizeof val, k.id, value, v.bpm);
        switch (k.kind)
        {
        case kKnob:
            if (k.id == kOscWave || k.id == kNoiseFiltMode)
            {
                knob(c,k.r,normOf(p,value),true);
                center(c,r.x+187,k.id == kOscWave ? 45 : 15,val,c.classic() ? aqua : blue,Font::Body);
            }
            else
            {
                // Separate stacked readouts from the next scale mark without moving the touch targets.
                auto dial = k.r;
                if (k.id == kDistort || k.id == kEqGain) dial.y -= 3;
                if (k.id == kPitchModRate) --dial.y;
                knob(c,dial,normOf(p,value));
                const int cy = dial.y+dial.h/2;
                const int labelY = cy + (k.r.w <= 32 ? 16 : k.r.w <= 36 ? 20 : 23);
                center(c,cx,labelY,k.label,labelColor);
                center(c,cx,labelY+(k.r.w <= 32 ? 11 : 12),val,valueColor);
            }
            break;
        case kHSlider:
        {
            fader(c,k.r,normOf(p,value),false);
            const int y = panel == kColOut ? k.r.y-12 : k.r.y+k.r.h+3;
            c.text(k.r.x,y,k.label,labelColor);
            c.text(k.r.x+k.r.w-Canvas::textWidth(val),y,val,valueColor);
            break;
        }
        case kVSlider:
        {
            fader(c,k.r,normOf(p,value),true);
            center(c,cx,233,k.label,labelColor);
            const int offset = k.id == kOscAttack || k.id == kNoiseAttack ? -2 : 2;
            center(c,cx+offset,247,val,valueColor);
            break;
        }
        case kButton:
            key(c,k.r,k.label,std::lround(value)==k.step);
            break;
        case kDegree:
            key(c,k.r,k.label,((int)std::lround(value) & (1<<k.step))!=0);
            break;
        case kDropdown:
            if (k.step >= 3)
            {
                const auto mask = k.step == 3 ? kSnapOscDeg : kSnapNoiseDeg;
                m_.valueText(mask, v.v[mask], val, sizeof val);
                field(c,k.r,k.label,value < 0.5 ? "Off" : val,value >= 0.5);
            }
            else field(c,k.r,k.label,val);
            break;
        case kToggle:
            key(c,k.r,k.label,value >= 0.5,c.classic() && k.id == kNoiseStereo);
            break;
        }
    }
    if (panel == kColNoise && c.classic()) signature(c,r.x+38,242);
    if (panel == kColOsc) center(c,r.x+42,233,"pitch mod",labelColor);
    if (panel == kColNoise) center(c,r.x+105,233,"envelope",labelColor);
}

bool FonicScreen::push()
{
    endDrag();
    takeHostPage();
    browse_ = choosingB_ = false;
    popup_ = 0;
    if (advanced_)
    {
        m_.audition(0);
        advanced_ = false;
        page_ = returnPage_;
    }
    else
    {
        returnPage_ = page_ < 6 ? page_ : 0;
        advanced_ = true;
        page_ = 8;
    }
    valid_ = false;
    m_.suggestPage(page_);
    m_.screenChanged();
    return true;
}

namespace
{
tpl::Rect pageKey(int i) { return {4+129*(i%6),3+30*(i/6),125,27}; }
tpl::Rect toolKey(int i) { return {4+97*(i%8),219+32*(i/8),93,29}; }
tpl::Rect dialLock(int i) { return {12+129*i,183,108,29}; }
constexpr const char* labels[] = {
    "WAVE","OSC FREQ","MOD SHAPE","MOD AMT","MOD RATE","OSC ATTACK","OSC DECAY",
    "FILTER MODE","CUTOFF","Q","ENV SHAPE","NOISE ATK","NOISE DEC","STEREO",
    "MIX","EQ FREQ","EQ GAIN","DRIVE","LEVEL","PAN","VEL OSC","VEL NOISE","VEL MOD",
    "KEY","SCALE","SNAP OSC","OSC NOTES","SNAP NOISE","NOISE NOTES","OSC ATK","OSC DEC","NOISE ATK","NOISE DEC"
};
}

void FonicScreen::drawAdvanced(tpl::Canvas& c,const View& view)
{
    using namespace fonic::panel;
    plate(c,{0,0,780,285});
    const auto labelColor = c.classic() ? navy : ink;
    const auto valueColor = c.classic() ? cobalt : blue;
    for (int i = 0; i < (int)std::size(kPages); ++i)
        key(c,pageKey(i),kPages[i].name,(int)page_ == i,c.classic());
    const auto& x = m_.pair();
    const auto& page = kPages[page_];
    bool locked = true;
    for (clap_id id : page.params)
        if (id != kNone && !x.locks[id]) locked = false;
    for (int i = 0; i < 6; ++i)
    {
        const auto id = page.params[i];
        if (id == kNone) continue;
        const int cx = 66+129*i;
        center(c,cx,69,id < VelBody ? labels[id] : advanced[id-VelBody].label,labelColor,Font::Body);
        const double v = view.v[id];
        const bool route = id >= VelBody && id <= VelCut;
        knob(c,{cx-31,route ? 80 : 85,62,62},normOf(kParams[id],v));
        char text[64];
        displayText(m_,text,sizeof text,id,v,view.bpm);
        center(c,cx,route ? 142 : 155,text,valueColor,Font::Body);
        if (route)
        {
            const float last = view.hit[id - VelBody];
            char actual[40] = "HIT  --";
            if (last > 0 && v != 0)
            {
                if (id == VelCut) showHz(last,text,sizeof text);
                else showMs(last,text,sizeof text);
                std::snprintf(actual,sizeof actual,"HIT  %.20s",text);
            }
            center(c,cx,162,actual,labelColor);
        }
        key(c,dialLock(i),x.locks[id] ? "Locked" : "Lock",x.locks[id]);
    }
    if (page_ == 8)
    {
        inset(c,{400,69,368,143});
        const auto caption = c.classic() ? snow : ink;
        center(c,584,86,x.hasB ? "Editing A    /    B stored" : "Editing A    /    B empty",caption,Font::Title);
        center(c,584,118,x.audition == 1 ? "Listening to A" : x.audition == 2 ? "Listening to B" :
               x.hasB ? "Morph active" : "Copy A or load a preset into B",c.classic() ? lime : blue,Font::Body);
        center(c,584,149,"Swap to edit the other sound",c.classic() ? aqua : ink,Font::Body);
        center(c,584,180,"Push selector to return",caption,Font::Body);
    }
    char pct[16];
    std::snprintf(pct,sizeof pct,"%d%%",amount_);
    const char* tools[] = {"Copy A>B","Load B","Swap","Hear A","Hear B","Clear B","Revert","Back",
        locked ? "Free Page" : "Lock Page",page.params[6] == kNone ? "Presets" :
        x.locks[page.params[6]] ? "Shift Lock" : "Lock Shift",
        cats_[bcat_].name,"Random","Less",pct,"More","Mutate"};
    for (int i=0; i<16; ++i)
        key(c,toolKey(i),tools[i],(i==0 && x.hasB) || (i==3 && x.audition==1) ||
            (i==4 && x.audition==2) || (i==6 && m_.canUndo()) || (i==8 && locked) ||
            (i==9 && page.params[6] != kNone && x.locks[page.params[6]]),i<8);
}

void FonicScreen::touchAdvanced(int phase, int x, int y)
{
    using G = tpl::PluginBase::Gesture;
    if (phase != SIXTEEN_TOUCH_DOWN)
    {
        if (activeDial_ == kNone) return;
        if (phase == SIXTEEN_TOUCH_MOVE)
        {
            const auto& p = kParams[activeDial_];
            m_.editFromScreen(activeDial_,dragV0_+(dragY0_-y)*(p.max-p.min)/130.0,G::None);
        }
        else endDrag();
        return;
    }
    const auto& page = kPages[page_];
    valid_ = false;
    m_.screenChanged();
    for (int i=0; i<(int)std::size(kPages); ++i)
        if (pageKey(i).contains(x,y)) { selectPage(i); return; }
    for (int i=0; i<6; ++i)
    {
        const auto id = page.params[i];
        if (id == kNone) continue;
        if (dialLock(i).contains(x,y)) { m_.lock(tpl::Rows{}.set(id)); return; }
        if (!tpl::Rect{3+129*i,63,126,116}.contains(x,y)) continue;
        const auto& p = kParams[id];
        if (stepped(p) && p.max <= 12)
            m_.editFromScreen(id,m_.value(id) >= p.max ? p.min : m_.value(id)+1,G::Single);
        else
        {
            activeDial_ = id;
            dragY0_ = y;
            dragV0_ = m_.value(id);
            m_.editFromScreen(id,dragV0_,G::Begin);
        }
        return;
    }
    const auto& cat = cats_[bcat_];
    for (int i=0; i<16; ++i)
    {
        if (!toolKey(i).contains(x,y)) continue;
        switch (i)
        {
        case 0: m_.capture(); break;
        case 1: browse_ = choosingB_ = true; bPreset_ = -1; btop_ = 0; break;
        case 2: m_.swapSides(); break;
        case 3: case 4: m_.audition(m_.pair().audition == i-2 ? 0 : i-2); break;
        case 5: m_.discard(); break;
        case 6: m_.revert(); break;
        case 7: push(); break;
        case 8:
        {
            tpl::Rows rows;
            for (auto id : page.params) if (id != kNone) rows[id] = true;
            m_.lock(rows);
            break;
        }
        case 9:
            if (page.params[6] != kNone) m_.lock(tpl::Rows{}.set(page.params[6]));
            else { browse_ = true; btop_ = 0; }
            break;
        case 10: bcat_ = (bcat_+1)%ncat_; btop_ = 0; break;
        case 11: m_.vary(cat.start,cat.count,100,true); break;
        case 12: amount_ = std::max(0,amount_-5); break;
        case 13: amount_ = 25; break;
        case 14: amount_ = std::min(100,amount_+5); break;
        case 15: m_.vary(cat.start,cat.count,amount_,false); break;
        }
        return;
    }
}

void FonicScreen::drawBrowse(tpl::Canvas& c, const View& v)
{
    using namespace fonic::panel;
    plate(c,rect_[kBrowse]);
    logo(c,10,8);
    c.text(105,12,choosingB_ ? "Load B" : "Presets",c.classic() ? cobalt : ink,
           c.classic() ? Font::ClassicTitle : Font::Title);
    c.text(312,13,"Skin",c.classic() ? navy : ink,Font::Body);
    key(c,classicKey,"Classic",c.classic());
    key(c,desktopKey,"Desktop",!c.classic());
    if (!choosingB_) key(c,advancedKey,"Advanced",false);
    key(c,closeRect(),"Close",false,true);
    for (int i=0; i<ncat_; ++i)
        key(c,catRect(i,ncat_),cats_[i].name,i==v.cat,c.classic());

    const Cat& cat = cats_[v.cat];
    char info[48];
    std::snprintf(info,sizeof info,"%d - %d / %d",v.top+1,
                  std::min(cat.count,v.top+kBrowseRows),cat.count);
    c.text(184,13,appearance_.unsaved ? "Skin not saved" : info,c.classic() ? cobalt : blue,Font::Body);
    for (int k=0; k<kBrowseRows && v.top+k<cat.count; ++k)
    {
        const int idx=cat.start+v.top+k;
        listRow(c,rowRect(k),kPresets[idx].name,idx==v.preset,idx);
    }
    for (auto r : {upRect(),downRect()})
    {
        inset(c,r);
        arrow(c,r.x+r.w/2,r.y+r.h/2,r.y==upRect().y,c.classic() ? lime : ink);
    }
}

// ---- The drop-down menus (key, scale, snap) -----------------------------------------------------------------------
// Rows: key has the 12 note names, scale the 7 modes; a snap menu is OFF, ALL DEGREES, the seven degrees and DONE.
// A row is highlighted when it is the current choice. Tapping outside the menu closes it.

namespace
{
int popupRows(int popup) { return popup == 1 ? 12 : popup == 2 ? 7 : 10; }
int popupRowH(int popup) { return popup == 1 ? 20 : 22; }

tpl::Rect popupRowRect(const tpl::Rect& menu, int i, int rowH)
{
    return {menu.x + 4, menu.y + 4 + i * rowH, menu.w - 8, rowH - 2};
}

} // namespace

void FonicScreen::drawPopup(tpl::Canvas& c, const View& v)
{
    const int rows = popupRows(popup_), rowH = popupRowH(popup_);
    const tpl::Rect menu = popupRect(rows, rowH);
    panel::plate(c, menu);
    c.outline(menu, c.classic() ? panel::night : panel::shade, 2);
    char label[24];
    for (int i = 0; i < rows; ++i)
    {
        bool on = false;
        if (popup_ == 1)
        {
            std::snprintf(label, sizeof label, "%s", kKeyNames[i]);
            on = (int) std::lround(v.v[kSnapKey]) == i;
        }
        else if (popup_ == 2)
        {
            std::snprintf(label, sizeof label, "%s", kModeNames[i]);
            on = (int) std::lround(v.v[kSnapMode]) == i;
        }
        else
        {
            const clap_id ena = popup_ == 3 ? kSnapOsc : kSnapNoise;
            const clap_id mask = popup_ == 3 ? kSnapOscDeg : kSnapNoiseDeg;
            const int m = (int) std::lround(v.v[mask]);
            if (i == 0)
            {
                std::snprintf(label, sizeof label, "Off");
                on = v.v[ena] < 0.5;
            }
            else if (i == 1)
            {
                std::snprintf(label, sizeof label, "All degrees");
                on = v.v[ena] >= 0.5 && m == 127;
            }
            else if (i == rows - 1)
            {
                std::snprintf(label, sizeof label, "Done");
                on = false;
            }
            else
            {
                std::snprintf(label, sizeof label, "Degree %d", i - 1);
                on = (m & (1 << (i - 2))) != 0;
            }
        }
        panel::listRow(c, popupRowRect(menu, i, rowH), label, on);
    }
}

bool FonicScreen::touchPopup(int32_t x, int32_t y)
{
    using G = tpl::PluginBase::Gesture;
    const int rows = popupRows(popup_), rowH = popupRowH(popup_);
    const tpl::Rect menu = popupRect(rows, rowH);
    if (! menu.contains(x, y)) // a tap outside closes the menu
    {
        popup_ = 0;
        m_.screenChanged();
        return true;
    }
    for (int i = 0; i < rows; ++i)
        if (popupRowRect(menu, i, rowH).contains(x, y))
        {
            if (popup_ == 1)
            {
                m_.editFromScreen(kSnapKey, (double) i, G::Single);
                popup_ = 0;
            }
            else if (popup_ == 2)
            {
                m_.editFromScreen(kSnapMode, (double) i, G::Single);
                popup_ = 0;
            }
            else
            {
                const clap_id ena = popup_ == 3 ? kSnapOsc : kSnapNoise;
                const clap_id mask = popup_ == 3 ? kSnapOscDeg : kSnapNoiseDeg;
                if (i == 0)
                {
                    m_.editFromScreen(ena, 0.0, G::Single);
                    popup_ = 0;
                }
                else if (i == 1)
                {
                    m_.editFromScreen(ena, 1.0, G::Single);
                    m_.editFromScreen(mask, 127.0, G::Single);
                    popup_ = 0;
                }
                else if (i == rows - 1)
                    popup_ = 0;
                else
                {
                    // Tapping a degree while snap is off turns snap on with that degree in.
                    const int bit = 1 << (i - 2), old = (int) std::lround(m_.value(mask));
                    const int degrees = m_.value(ena) < 0.5 ? old | bit : old ^ bit;
                    m_.editFromScreen(ena, 1.0, G::Single);
                    m_.editFromScreen(mask, degrees, G::Single);
                }
            }
            m_.screenChanged();
            return true;
        }
    return true;
}

// ---- Screen input ------------------------------------------------------------------------------------------------

bool FonicScreen::touchBrowse(int32_t phase, int32_t x, int32_t y)
{
    if (phase != SIXTEEN_TOUCH_DOWN)
        return true; // the browser works on taps; the rest of the gesture is ours too
    const Cat& cat = cats_[bcat_];
    if (classicKey.contains(x,y) || desktopKey.contains(x,y))
    {
        const auto next = classicKey.contains(x,y) ? tpl::Skin::Classic : tpl::Skin::Desktop;
        const auto choice = appearance::choose(next);
        if (choice.skin != appearance_.skin || choice.unsaved != appearance_.unsaved)
        {
            appearance_ = choice;
            invalidate();
            m_.screenChanged();
        }
        return true;
    }
    if (!choosingB_ && advancedKey.contains(x,y)) return push();
    if (closeRect().contains((int) x, (int) y))
    {
        browse_ = choosingB_ = false;
        valid_ = false;
        m_.screenChanged();
        return true;
    }
    for (int i = 0; i < ncat_; ++i)
        if (catRect(i, ncat_).contains((int) x, (int) y))
        {
            bcat_ = i;
            btop_ = 0;
            m_.screenChanged();
            return true;
        }
    if (upRect().contains((int) x, (int) y))
        btop_ = std::max(0, btop_ - kBrowseRows / 2);
    else if (downRect().contains((int) x, (int) y))
        btop_ = std::max(0, std::min(btop_ + kBrowseRows / 2, cat.count - kBrowseRows));
    else
        for (int k = 0; k < kBrowseRows; ++k)
            if (rowRect(k).contains((int) x, (int) y) && btop_ + k < cat.count)
            {
                int row = cat.start + btop_ + k;
                if (choosingB_) { m_.capture(row); bPreset_ = row; }
                else m_.loadPreset(kPresets[row].key);
            }
    m_.screenChanged();
    return true;
}

bool FonicScreen::touch(int32_t phase, int32_t x, int32_t y)
{
    // A tap on a section selects it (lit tab, the host's encoders follow). A drag that starts on a control sets that
    // parameter until the finger lifts, even if it leaves the control; it is one gesture, so the host records one move
    // (SPEC 6).
    using G = tpl::PluginBase::Gesture;
    if (phase == SIXTEEN_TOUCH_DOWN)
        endDrag(); // the lift of the last drag never came
    if (popup_)
    {
        if (phase == SIXTEEN_TOUCH_DOWN)
            touchPopup((int) x, (int) y);
        return true; // modal: every touch is ours until it closes
    }
    if (browse_)
        return touchBrowse(phase, x, y);
    if (advanced_)
    {
        touchAdvanced(phase,x,y);
        return true;
    }
    if (phase == SIXTEEN_TOUCH_DOWN)
    {
        int section = -1;
        for (int s = 0; s < kSections; ++s)
            if (rect_[s].contains((int) x, (int) y))
                section = s;
        if (section < 0)
            return false;
        // Opening the menu to change skin should keep the current encoder page.
        if (section == kColOut && presetBtn_.contains((int) x, (int) y) && kPresetCount > 0)
        {
            browse_ = true;
            if (m_.currentPreset() >= 0)
                showPreset(m_.currentPreset());
            m_.screenChanged();
            return true;
        }
        selectPage((uint32_t) section);
        m_.screenChanged();
        for (int i = 0; i < nctl_; ++i)
        {
            const Ctl& k = ctl_[i];
            const tpl::Rect hitBox = k.kind == kKnob ? grow(k.r, 8, 8) : k.kind == kHSlider ? grow(k.r, 6, 8)
                                                                      : k.kind == kVSlider ? grow(k.r, 8, 6) : k.r;
            if (k.section != section || ! hitBox.contains((int) x, (int) y))
                continue;
            const tpl::ParamInfo& p = m_.param(k.id);
            if (k.kind == kDropdown)
            {
                popup_ = k.step;
                m_.screenChanged();
            }
            else if (k.kind == kDegree)
                m_.editFromScreen(k.id, (double) ((int) std::lround(m_.value(k.id)) ^ (1 << k.step)), G::Single);
            else if (k.kind == kButton)
            {
                m_.editFromScreen(k.id, k.step, G::Single);
                if (k.id == kPitchModShape)
                    m_.textsChanged(); // also while the plug-in does not process
            }
            else if (k.kind == kToggle)
                m_.editFromScreen(k.id, m_.value(k.id) >= 0.5 ? 0.0 : 1.0, G::Single);
            else
            {
                drag_ = i;
                dragY0_ = (int) y;
                dragV0_ = m_.value(k.id);
                m_.editFromScreen(k.id, k.kind == kKnob ? dragV0_ : valueAt(k, p, (int) x, (int) y), G::Begin);
            }
            return true;
        }
        return true; // a tap on the section's background
    }
    if (drag_ < 0)
        return false;
    if (phase == SIXTEEN_TOUCH_UP)
    {
        endDrag();
        return true;
    }
    const Ctl& k = ctl_[drag_];
    const tpl::ParamInfo& p = m_.param(k.id);
    double v;
    if (k.kind == kKnob)
        v = std::min(p.max, std::max(p.min, dragV0_ + (dragY0_ - (int) y) * (p.max - p.min) / 110.0));
    else
        v = valueAt(k, p, (int) x, (int) y);
    m_.editFromScreen(k.id, v, G::None);
    return true;
}

double FonicScreen::valueAt(const Ctl& k, const tpl::ParamInfo& p, int x, int y) const
{
    double f;
    if (k.kind == kVSlider)
        f = 1.0 - double(y - k.r.y - 7) / std::max(1, k.r.h - 14);
    else
        f = double(x - k.r.x - 7) / std::max(1, k.r.w - 14);
    f = std::min(1.0, std::max(0.0, f));
    double v = p.min + f * (p.max - p.min);
    if (stepped(p))
        v = p.min + std::floor(v - p.min + 0.5);
    return v;
}

bool FonicScreen::selectorTurn(int32_t delta)
{
    // The big knob steps through the sections, or through the presets while the browser is open.
    if (! delta || popup_)
        return false;
    delta = std::clamp(delta, -(int32_t) kPresetCount, (int32_t) kPresetCount);
    if (browse_)
    {
        const auto& cat = cats_[bcat_];
        const int current = choosingB_ ? bPreset_ : m_.currentPreset();
        int idx = current;
        if (idx < cat.start || idx >= cat.start + cat.count) // the first detent lands on the first row in view
            idx = cat.start + btop_ + delta - (delta > 0 ? 1 : -1);
        else
            idx += delta;
        idx = std::clamp(idx, 0, (int) kPresetCount - 1);
        showPreset(idx);
        m_.screenChanged();
        if (idx == current)
            return true; // at either end: loading it again would undo the edits made since
        if (choosingB_) { m_.capture(idx); bPreset_ = idx; }
        else m_.loadPreset(kPresets[idx].key);
        return true;
    }
    if (advanced_)
    {
        endDrag();
        selectPage(std::clamp((int)page_+delta,0,(int)std::size(kPages)-1));
        m_.screenChanged();
        return true;
    }
    const int from = std::min((int) page_, delta < 0 ? kSections : kSections - 1); // the snap pages follow the last section
    const int next = std::clamp(from + delta, 0, kSections - 1);
    if (next == (int) page_)
        return false;
    selectPage((uint32_t) next);
    m_.screenChanged();
    return true;
}

// ---- The two versions of the extension ---------------------------------------------------------------------------

namespace
{
FonicScreen& screenOf(const void* plugin)
{
    return static_cast<Fonic*>(tpl::PluginBase::from(plugin))->screen();
}

bool preferredSize(const void*, uint16_t* w, uint16_t* h)
{
    if (!w || !h) return false;
    *w = SIXTEEN_SCREEN_DEFAULT_WIDTH;
    *h = SIXTEEN_SCREEN_DEFAULT_HEIGHT;
    return true;
}
void open2(const void* p, uint16_t w, uint16_t h) { screenOf(p).open(w, h); }
void close2(const void* p) { screenOf(p).close(); }
uint32_t render2(const void* p, const sixteen_screen_surface_t* s, bool full, sixteen_screen_rect_t* dirty,
                 uint32_t max)
{
    if (!p || !s || !s->pixels || s->stride < s->width || (!dirty && max))
        return 0;
    tpl::Canvas c(s->pixels, s->width, s->height, s->stride);
    return screenOf(p).paint(c, full, dirty, max);
}
bool touch2(const void* p, int32_t phase, int32_t x, int32_t y) { return screenOf(p).touch(phase, x, y); }
bool push2(const void* p) { return screenOf(p).push(); }
bool turn2(const void* p, int32_t delta) { return screenOf(p).selectorTurn(delta); }

// Version 1: a fixed 780 x 285 canvas at the host's frame rate; the same painting with the dirty list thrown away.
void open1(const void* p) { screenOf(p).open(SIXTEEN_SCREEN_V1_WIDTH, SIXTEEN_SCREEN_V1_HEIGHT); }
bool render1(const void* p, const sixteen_screen_surface_v1_t* s, bool full)
{
    if (!p || !s || !s->pixels || s->stride < s->width)
        return false;
    tpl::Canvas c(s->pixels, s->width, s->height, s->stride);
    sixteen_screen_rect_t dirty[SIXTEEN_SCREEN_MAX_DIRTY];
    return screenOf(p).paint(c, full, dirty, SIXTEEN_SCREEN_MAX_DIRTY) > 0;
}
} // namespace

const sixteen_plugin_screen_t FonicScreen::kVersion2 = {sizeof(sixteen_plugin_screen_t),
                                                        SIXTEEN_SCREEN_VERSION,
                                                        preferredSize,
                                                        open2,
                                                        close2,
                                                        render2,
                                                        touch2,
                                                        turn2,
                                                        push2};

// knobs is null: a version 1 host pages through the parameters six at a time in their order, which the
// remote-controls pages already arrange (SPEC 6).
const sixteen_plugin_screen_v1_t FonicScreen::kVersion1 = {open1, close2, render1, touch2, turn2, push2, nullptr};

} // namespace

const clap_plugin_t* create(const clap_host_t* host)
{
    auto* s = new (std::nothrow) Fonic(host);
    return s ? s->clapPlugin() : nullptr;
}

} // namespace fonic
