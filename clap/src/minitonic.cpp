// SPDX-License-Identifier: MIT
//
// Minitonic as a CLAP instrument for the SP-16 (sp16plugins standard). The sound is Source/DrumVoice.h, shared
// unchanged with the JUCE plug-in. One monophonic drum voice: the last note-on retriggers it, like Microtonic.
//
// Threads: everything here runs on the host's audio thread (process) or main thread (state, params); nothing in
// process allocates, locks or logs. Parameters that are not linear store 0..1 and are mapped through the same curves
// as the JUCE plug-in, so each encoder step moves them evenly by ear.
#include "minitonic.h"

#include "plugin_base.h"
#include "canvas.h"
#include "presets.h"

#include "DrumVoice.h"
#include "snap.h"

#include <sixteen/screen.h>
#include <sixteen/screen-v1.h>

#include <clap/clap.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <new>

#if defined(__SSE__) || defined(_M_X64) || defined(_M_IX86)
#include <xmmintrin.h>
#endif

namespace mini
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
    kParamCount
};

// ---- Stored 0..1 value -> value in the DrumVoice's units (same curves as the JUCE parameter layout) ----------------
double rFreq(double x) { return 20.0 * std::pow(1000.0, x); }                 // 20 Hz .. 20 kHz
double rModAmt(double x) { const double b = 2.0 * x - 1.0; return b * std::fabs(b) * 96.0; } // semitones
double rRate(double x) { return 20000.0 * std::pow(x, 1.0 / 0.3); }           // ms or Hz by shape
double rAttack(double x) { return x <= 0.0 ? 0.0 : x * std::pow(10.0, (12.0 * x - 7.0) / 5.0) * 1000.0; } // ms
double rDecay(double x) { return std::pow(10.0, 3.0 * x + 1.0); }             // 10 ms .. 10 s
double rQ(double x) { return 0.1 * std::pow(100000.0, x); }
double rNoiseDecay(double x) { return 6.6667 + (10000.0 - 6.6667) * std::pow(x, 1.0 / 0.3); }
double rLevel(double x) { return x <= 0.0 ? -60.0 : std::min(10.0, 60.0 * x - 49.0 - 1.0 / x); } // dB

// Audio-thread mapping: same curves in float via exp2/log2 identities (~1e-4 relative
// moves a frequency by <0.2 cents; the double r* above remain for value-to-text).
float rFreqF(float x) { return 20.0f * std::exp2 (x * 9.96578428f); }                    // 20 * 1000^x, log2(1000)
float rAttackF(float x) { return x <= 0.0f ? 0.0f : x * std::exp2 (((12.0f * x - 7.0f) / 5.0f) * 3.32192809f) * 1000.0f; } // log2(10)
float rDecayF(float x) { return std::exp2 ((3.0f * x + 1.0f) * 3.32192809f); }
float rQF(float x) { return 0.1f * std::exp2 (x * 16.60964047f); }                       // log2(100000)
float rRateF(float x) { return x <= 0.0f ? 0.0f : 20000.0f * std::exp2 (std::log2 (x) * (1.0f / 0.3f)); }
float rNoiseDecayF(float x) { return x <= 0.0f ? 6.6667f : 6.6667f + (10000.0f - 6.6667f) * std::exp2 (std::log2 (x) * (1.0f / 0.3f)); }

template <double (*F)(double)> void hzText(double v, char* o, uint32_t n)
{
    const double f = F(v);
    f >= 1000.0 ? std::snprintf(o, n, "%.2f kHz", f / 1000.0) : std::snprintf(o, n, "%.1f Hz", f);
}
template <double (*F)(double)> void msText(double v, char* o, uint32_t n)
{
    const double t = F(v);
    t >= 1000.0 ? std::snprintf(o, n, "%.2f s", t / 1000.0) : std::snprintf(o, n, "%.1f ms", t);
}
template <double (*F)(double)> void stText(double v, char* o, uint32_t n) { std::snprintf(o, n, "%+.1f st", F(v)); }
template <double (*F)(double)> void plainText(double v, char* o, uint32_t n) { std::snprintf(o, n, "%.2f", F(v)); }
template <double (*F)(double)> void dbText(double v, char* o, uint32_t n) { std::snprintf(o, n, "%.1f dB", F(v)); }
void dbLinText(double v, char* o, uint32_t n) { std::snprintf(o, n, "%+.1f dB", v); }
void pctText(double v, char* o, uint32_t n) { std::snprintf(o, n, "%.0f %%", v * 100.0); }
void panText(double v, char* o, uint32_t n)
{
    std::snprintf(o, n, v < -0.005 ? "L%.0f" : (v > 0.005 ? "R%.0f" : "C"), std::fabs(v) * 100.0);
}
void velText(double v, char* o, uint32_t n) { std::snprintf(o, n, "%.0f %%", v * 100.0); }
void morphText(double v, char* o, uint32_t n) { std::snprintf(o, n, "%.2f", v); }
void shapeText(double v, char* o, uint32_t n)
{
    static const char* const names[] = {"Decaying", "Sine", "Random"};
    std::snprintf(o, n, "%s", names[static_cast<int>(std::lround(v)) % 3]);
}
void envText(double v, char* o, uint32_t n)
{
    static const char* const names[] = {"Exponential", "Linear", "Clap"};
    std::snprintf(o, n, "%s", names[static_cast<int>(std::lround(v)) % 3]);
}
void onOffText(double v, char* o, uint32_t n) { std::snprintf(o, n, "%s", v < 0.5 ? "Off" : "On"); }
void modeText(double v, char* o, uint32_t n)
{
    static const char* const names[] = {"Lowpass", "Bandpass", "Highpass"};
    std::snprintf(o, n, "%s", names[static_cast<int>(std::lround(v)) % 3]);
}

void keyText(double v, char* o, uint32_t n) { std::snprintf(o, n, "%s", keyNames()[(int) std::lround(v) % 12]); }
void scaleText(double v, char* o, uint32_t n) { std::snprintf(o, n, "%s", modeNames()[(int) std::lround(v) % 7]); }
void degText(double v, char* o, uint32_t n)
{
    char bits[8] = {};
    for (int d = 0; d < 7; ++d)
        bits[d] = ((int) std::lround(v) & (1 << d)) ? '1' + d : '-';
    std::snprintf(o, n, "%s", bits);
}

constexpr uint32_t kAuto = CLAP_PARAM_IS_AUTOMATABLE;
constexpr uint32_t kEnum = kAuto | CLAP_PARAM_IS_STEPPED | CLAP_PARAM_IS_ENUM;

// Defaults are the JUCE plug-in's, expressed as stored 0..1 values. Ids are the parameter order: never change them.
const ParamInfo kParams[kParamCount] = {
    {kOscWave, "OSC Waveform", 0, 2, 0, kAuto, morphText, nullptr},
    {kOscFreq, "OSC Freq", 0, 1, 0.5, kAuto, hzText<rFreq>, nullptr},
    {kPitchModShape, "Pitch Mod Shape", 0, 2, 0, kEnum, shapeText, nullptr},
    {kPitchModAmt, "Pitch Mod Amount", 0, 1, 0.5, kAuto, stText<rModAmt>, nullptr},
    {kPitchModRate, "Pitch Mod Rate", 0, 1, 0.2979512, kAuto, plainText<rRate>, nullptr},
    {kOscAttack, "OSC Attack", 0, 1, 0, kAuto, msText<rAttack>, nullptr},
    {kOscDecay, "OSC Decay", 0, 1, 0.5, kAuto, msText<rDecay>, nullptr},
    {kNoiseFiltMode, "Filter Mode", 0, 2, 0, kEnum, modeText, nullptr},
    {kNoiseFiltFreq, "Filter Freq", 0, 1, 1, kAuto, hzText<rFreq>, nullptr},
    {kNoiseQ, "Filter Q", 0, 1, 0.1698962, kAuto, plainText<rQ>, nullptr},
    {kNoiseEnvShape, "Noise Env Shape", 0, 2, 0, kEnum, envText, nullptr},
    {kNoiseAttack, "Noise Attack", 0, 1, 0, kAuto, msText<rAttack>, nullptr},
    {kNoiseDecay, "Noise Decay", 0, 1, 0.3526239, kAuto, msText<rNoiseDecay>, nullptr},
    {kNoiseStereo, "Noise Stereo", 0, 1, 0, kEnum, onOffText, nullptr},
    {kMix, "Mix", 0, 1, 0.5, kAuto, pctText, nullptr},
    {kEqFreq, "EQ Freq", 0, 1, 0.5, kAuto, hzText<rFreq>, nullptr},
    {kEqGain, "EQ Gain", -40, 40, 0, kAuto, dbLinText, nullptr},
    {kDistort, "Distort", 0, 1, 0, kAuto, pctText, nullptr},
    {kLevel, "Level", 0, 1, 0.8365888, kAuto, dbText<rLevel>, nullptr},
    {kPan, "Pan", -1, 1, 0, kAuto, panText, nullptr},
    {kVelOsc, "Vel > OSC", 0, 2, 0, kAuto, velText, nullptr},
    {kVelNoise, "Vel > Noise", 0, 2, 0, kAuto, velText, nullptr},
    {kVelMod, "Vel > Mod", 0, 2, 0, kAuto, velText, nullptr},
    {kSnapKey, "Snap Key", 0, 11, 0, kEnum, keyText, nullptr},
    {kSnapMode, "Snap Scale", 0, 6, 0, kEnum, scaleText, nullptr},
    {kSnapOsc, "Pitch Snap OSC", 0, 1, 0, kEnum, onOffText, nullptr},
    {kSnapOscDeg, "OSC Snap Degrees", 0, 127, 127, kEnum, degText, nullptr},
    {kSnapNoise, "Pitch Snap Noise", 0, 1, 0, kEnum, onOffText, nullptr},
    {kSnapNoiseDeg, "Noise Snap Degrees", 0, 127, 127, kEnum, degText, nullptr},
    {kSnapOscAtk, "Snap OSC Attack", 0, 1, 0, kEnum, onOffText, nullptr},
    {kSnapOscDec, "Snap OSC Decay", 0, 1, 0, kEnum, onOffText, nullptr},
    {kSnapNoiseAtk, "Snap Noise Attack", 0, 1, 0, kEnum, onOffText, nullptr},
    {kSnapNoiseDec, "Snap Noise Decay", 0, 1, 0, kEnum, onOffText, nullptr},
};
static_assert(sizeof(kParams) / sizeof(kParams[0]) == kParamCount, "parameter table out of step with the enum");

constexpr clap_id kNone = CLAP_INVALID_ID;
// Slots 1-6 are the six encoders; 7 and 8 sit under SHIFT.
const tpl::RemotePage kPages[] = {
    {"Output", {kMix, kEqFreq, kDistort, kEqGain, kLevel, kPan, kNone, kNone}},
    {"Oscillator", {kOscWave, kOscFreq, kOscDecay, kPitchModAmt, kPitchModRate, kOscAttack, kPitchModShape, kNone}},
    {"Noise", {kNoiseFiltMode, kNoiseFiltFreq, kNoiseQ, kNoiseEnvShape, kNoiseAttack, kNoiseDecay, kNoiseStereo, kNone}},
    {"Velocity", {kVelOsc, kVelNoise, kVelMod, kNone, kNone, kNone, kNone, kNone}},
    {"Snap Pitch", {kSnapKey, kSnapMode, kSnapOsc, kSnapOscDeg, kSnapNoise, kSnapNoiseDeg, kNone, kNone}},
    {"Snap Time", {kSnapOscAtk, kSnapOscDec, kSnapNoiseAtk, kSnapNoiseDec, kNone, kNone, kNone, kNone}},
};

const char* const kFeatures[] = {CLAP_PLUGIN_FEATURE_INSTRUMENT, CLAP_PLUGIN_FEATURE_DRUM_MACHINE,
                                 CLAP_PLUGIN_FEATURE_SYNTHESIZER, CLAP_PLUGIN_FEATURE_STEREO, nullptr};
} // namespace

// The id never changes once released: projects store it (SPEC 1, Format and binary).
const clap_plugin_descriptor_t kDescriptor = {CLAP_VERSION_INIT, "io.github.minitonic.minitonic", "Minitonic",
                                              "Minitonic", "", "", "", "0.1.12",
                                              "Microtonic-style drum voice: oscillator, noise, distortion, EQ",
                                              kFeatures};

namespace
{
const tpl::PluginDef kDef = {&kDescriptor, kParams, tpl::paramCountOf(kParams), kPages,
                             sizeof(kPages) / sizeof(kPages[0]), false, 1};

constexpr uint32_t kChokeFrames = 64; // a choke fades over 1.5 ms: short enough to be "at once", long enough not to click

class Mini;

// The plug-in's own page (SPEC 9, The plug-in's screen): org.sixteen.screen/2, and /1 for hosts that only have
// version 1. Panels: a touch pad for the noise filter (frequency left to right, Q bottom to top), the oscillator
// with its waveform and envelope, the noise section, and the output settings. Method bodies follow Mini below.
class MiniScreen
{
  public:
    explicit MiniScreen(Mini& m) : m_(m) {}
    void open(int width, int height);
    void close();
    uint32_t paint(tpl::Canvas& c, bool full, sixteen_screen_rect_t* dirty, uint32_t maxDirty);
    bool touch(int32_t phase, int32_t x, int32_t y);
    bool selectorTurn(int32_t delta);
    // An encoder was turned on the host's page (any thread): the red frame moves to that parameter's section.
    void followParam(uint32_t index);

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
        bool browse = false;
    };
    void layout();
    void add(clap_id id, Kind kind, const tpl::Rect& r, const char* label, int section, int step = 0);
    bool differs(int panel, const View& a, const View& b) const;
    void draw(tpl::Canvas& c, int panel, const View& v);
    void drawBrowse(tpl::Canvas& c, const View& v);
    bool touchBrowse(int32_t phase, int32_t x, int32_t y);
    bool touchPopup(int32_t x, int32_t y);
    void drawPopup(tpl::Canvas& c, const View& v);
    double valueAt(const Ctl& k, const tpl::ParamInfo& p, int x, int y) const;
    int categoryOf(int preset) const;
    void showPreset(int preset);
    void selectPage(uint32_t page);
    void endDrag();

    Mini& m_;
    int width_ = 0, height_ = 0;
    tpl::Rect rect_[kPanels], presetBtn_;
    Ctl ctl_[kMaxCtl];
    int nctl_ = 0;
    Cat cats_[kMaxCats];
    int ncat_ = 0, bcat_ = 0, btop_ = 0;
    View shown_{};
    bool valid_ = false; // false: the canvas holds nothing of ours yet
    bool browse_ = false;
    int popup_ = 0; // 0 none, 1 key, 2 scale, 3 osc snap, 4 noise snap
    uint32_t page_ = 0; // the section the encoders are on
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

class Mini final : public tpl::PluginBase
{
  public:
    explicit Mini(const clap_host_t* host) : PluginBase(host, kDef), screen_(*this) {}

    MiniScreen& screen() { return screen_; }
    int currentPreset() const { return preset_; }
    double bpm() const { return bpm_.load(std::memory_order_relaxed); }

    // clap.preset-load: the host passes back the load key it got from the preset-discovery factory. [main]
    bool loadPreset(const char* key)
    {
        if (! key)
            return false;
        for (uint32_t i = 0; i < kPresetCount; ++i)
            if (! std::strcmp(kPresets[i].key, key))
            {
                double vals[kParamCount];
                for (uint32_t j = 0; j < kParamCount; ++j)
                    vals[j] = j < 23 ? kPresets[i].values[j] : kParams[j].def; // presets predate the snap parameters
                setAllFromMain(vals);
                preset_ = (int) i;
                if (hostParams_)
                    hostParams_->rescan(host_, CLAP_PARAM_RESCAN_VALUES); // the values changed: let the host re-read them
                if (hostPresetLoad_)
                    hostPresetLoad_->loaded(host_, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, key);
                return true;
            }
        if (hostPresetLoad_)
            hostPresetLoad_->on_error(host_, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, key, 0, "no such preset");
        return false;
    }

  protected:
    bool onActivate(double sampleRate) override
    {
        voice_.prepare(sampleRate);
        pushParams();
        onReset();
        return true;
    }

    void onReset() override
    {
        voice_.reset();
        live_ = false;
        chokeLeft_ = 0;
        dirty_ = true;
    }

    void onHostGesture(uint32_t index) override { screen_.followParam(index); }

    void onParamChanged(uint32_t index, double v) override
    {
        // A pending group of edits is mapped together at the next slice.
        if (!dirty_ && index == kPan)
            voice_.setPan((float) v);
        else
            dirty_ = true;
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
            [&](const clap_event_header_t* e) { handle(e, p->out_events); });

        // Silent output and nothing pending: the host may stop calling process until the next note or edit (SPEC 11).
        return live_ || chokeLeft_ ? CLAP_PROCESS_CONTINUE : CLAP_PROCESS_SLEEP;
    }

  private:
    void updateTempo(const clap_event_transport_t& t)
    {
        if ((t.flags & CLAP_TRANSPORT_HAS_TEMPO) && t.tempo > 0.0 && std::isfinite(t.tempo))
            bpm_.store(t.tempo, std::memory_order_relaxed);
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

    void pushParams()
    {
        voice_.updateParams([this](DrumVoice::Params& q) { mapParams(q); });
        dirty_ = false;
    }

    void mapParams(DrumVoice::Params& q)
    {
        const auto v = [this](clap_id id) { return audioValue(id); };
        q.oscWave = (float) v(kOscWave);
        q.oscFreqHz = oscFreq_.map((float) v(kOscFreq), rFreqF);
        const int key = (int) v(kSnapKey), mode = (int) v(kSnapMode); // stepped params are already integral (clamp rounds them)
        if (v(kSnapOsc) >= 0.5)
            q.oscFreqHz = (float) snapFrequency(q.oscFreqHz, key, mode, (int) v(kSnapOscDeg));
        q.pitchModShape = (int) v(kPitchModShape);
        q.pitchModAmt = (float) rModAmt(v(kPitchModAmt));
        q.pitchModRate = modRate_.map((float) v(kPitchModRate), rRateF);
        q.oscAttackMs = oscAttack_.map((float) v(kOscAttack), rAttackF);
        q.oscDecayMs = oscDecay_.map((float) v(kOscDecay), rDecayF);
        q.noiseFiltMode = (float) v(kNoiseFiltMode);
        q.noiseFiltFreq = noiseFreq_.map((float) v(kNoiseFiltFreq), rFreqF);
        if (v(kSnapNoise) >= 0.5)
            q.noiseFiltFreq = (float) snapFrequency(q.noiseFiltFreq, key, mode, (int) v(kSnapNoiseDeg));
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
        out->try_push(out, &e.header);
        live_ = false;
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
            const auto rendered = (uint32_t) voice_.process(out + done, right, (int) n);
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
                                            : (uint32_t) voice_.process(left, right, (int) n);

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

    void handle(const clap_event_header_t* e, const clap_output_events_t* out)
    {
        if (paramEvent(e) || e->space_id != CLAP_CORE_EVENT_SPACE_ID)
            return;
        switch (e->type)
        {
        case CLAP_EVENT_NOTE_ON:
        {
            const auto& n = *reinterpret_cast<const clap_event_note_t*>(e);
            if (n.key < 0 || n.key > 127)
                return;
            if (live_)
                endNote(e->time, out); // the retrigger ends the previous note
            // The envelopes latch at note-on. Follow tempo-only changes
            // here without touching an ongoing hit or remapping every block.
            if (dirty_ || (timeSnap_ && snappedBpm_ != bpm_.load(std::memory_order_relaxed)))
                pushParams();
            voice_.noteOn(n.key, (float) n.velocity);
            live_ = true;
            chokeLeft_ = 0;
            port_ = n.port_index;
            channel_ = n.channel;
            key_ = n.key;
            noteId_ = n.note_id;
            break;
        }
        case CLAP_EVENT_NOTE_CHOKE:
        {
            // -1 in port, channel, key or note_id matches everything (CLAP wildcards, SPEC 4).
            const auto& n = *reinterpret_cast<const clap_event_note_t*>(e);
            if (live_ && ! chokeLeft_ && (n.port_index < 0 || n.port_index == port_) &&
                (n.channel < 0 || n.channel == channel_) && (n.key < 0 || n.key == key_) &&
                (n.note_id < 0 || n.note_id == noteId_))
                chokeLeft_ = kChokeFrames;
            break;
        }
        case CLAP_EVENT_TRANSPORT:
            // Keep event order for a tempo change followed by a snapped
            // hit at the same frame. The current hit already latched its times.
            if (e->size >= sizeof(clap_event_transport_t))
                updateTempo(*reinterpret_cast<const clap_event_transport_t*>(e));
            break;
        default: // One-shot drums ignore note-off, MIDI and expressions.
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
                    return static_cast<Mini*>(PluginBase::from(p))->loadPreset(key);
                }};
            return &kPresetLoad;
        }
        if (! std::strcmp(id, SIXTEEN_EXT_SCREEN))
            return &MiniScreen::kVersion2;
        if (! std::strcmp(id, SIXTEEN_EXT_SCREEN_V1))
            return &MiniScreen::kVersion1;
        return nullptr;
    }

    MiniScreen screen_;
    int preset_ = -1; // the bundled preset loaded last, for the screen
    std::atomic<double> bpm_{120.0}; // the host transport's tempo; snapTime's reference
    DrumVoice voice_;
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
// remote-controls pages: tapping a section frames it in red and asks the host to put its six encoders on that page
// (SPEC 6.2); turning an encoder moves the frame there. Painting follows the template: each section is compared with
// what it showed and repainted alone, clipped to its own rectangle, which is then reported as dirty (SPEC 9).
namespace
{
constexpr uint32_t kGround = 0xFF8A8A85, kSection = 0xFFC9C9C3, kSectionLine = 0xFF9A9A94, kInk = 0xFF2E2E2C,
                   kDim = 0xFF5E5E5A, kBlue = 0xFF3366D6, kFrame = 0xFFE5533C, kFace = 0xFFE8E8E3, kRim = 0xFF76766F,
                   kTrough = 0xFFA6A6A0, kThumb = 0xFFF1F1ED, kBtnOn = 0xFFBBD0F7;

void text(char* out, uint32_t size, const tpl::ParamInfo& p, double v)
{
    if (p.toText)
        p.toText(v, out, size);
    else
        std::snprintf(out, size, "%g", v);
}

int textW(const char* s) { return (int) std::strlen(s) * 6; }
void centered(tpl::Canvas& c, int cx, int y, const char* s, uint32_t color) { c.text(cx - textW(s) / 2, y, s, 1, color); }

bool stepped(const tpl::ParamInfo& p) { return (p.flags & CLAP_PARAM_IS_STEPPED) != 0; }

double normOf(const tpl::ParamInfo& p, double v)
{
    const double span = p.max - p.min;
    return span > 0 ? std::min(1.0, std::max(0.0, (v - p.min) / span)) : 0.0;
}

// The section (= remote-controls page) a parameter belongs to; the enum order groups them.
int sectionOf(clap_id id)
{
    if (id == kSnapKey || id == kSnapMode)
        return 0;
    if (id == kSnapOsc || id == kSnapOscDeg || id == kSnapOscAtk || id == kSnapOscDec)
        return 1;
    if (id == kSnapNoise || id == kSnapNoiseDeg || id == kSnapNoiseAtk || id == kSnapNoiseDec)
        return 2;
    return id <= kOscDecay ? 1 : id <= kNoiseStereo ? 2 : id <= kPan ? 0 : 3;
}

void knob(tpl::Canvas& c, const tpl::Rect& r, double norm)
{
    const int cx = r.x + r.w / 2, cy = r.y + r.h / 2, rad = r.w / 2;
    c.disc(cx, cy, rad, kRim);
    c.disc(cx, cy, rad - 2, kFace);
    const double a = (-135.0 + norm * 270.0) * 3.14159265358979 / 180.0;
    const double sx = std::sin(a), sy = -std::cos(a);
    c.line(cx + (int) std::lround(sx * rad * 0.25), cy + (int) std::lround(sy * rad * 0.25),
           cx + (int) std::lround(sx * (rad - 4)), cy + (int) std::lround(sy * (rad - 4)), kBlue, 3);
}

void hslider(tpl::Canvas& c, const tpl::Rect& r, double norm)
{
    const int cy = r.y + r.h / 2;
    c.fill({r.x, cy - 4, r.w, 8}, kTrough);
    c.outline({r.x, cy - 4, r.w, 8}, kRim, 1);
    const int tx = r.x + (int) std::lround(norm * (r.w - 14));
    c.fill({tx, r.y, 14, r.h}, kThumb);
    c.outline({tx, r.y, 14, r.h}, kRim, 1);
    c.fill({tx + 6, r.y + 3, 2, r.h - 6}, kBlue);
}

void vslider(tpl::Canvas& c, const tpl::Rect& r, double norm)
{
    const int cx = r.x + r.w / 2;
    c.fill({cx - 4, r.y, 8, r.h}, kTrough);
    c.outline({cx - 4, r.y, 8, r.h}, kRim, 1);
    const int ty = r.y + (int) std::lround((1.0 - norm) * (r.h - 14));
    c.fill({r.x, ty, r.w, 14}, kThumb);
    c.outline({r.x, ty, r.w, 14}, kRim, 1);
    c.fill({r.x + 3, ty + 6, r.w - 6, 2}, kBlue);
}

void button(tpl::Canvas& c, const tpl::Rect& r, const char* label, bool on)
{
    c.fill(r, on ? kBtnOn : kFace);
    c.outline(r, on ? kBlue : kRim, on ? 2 : 1);
    c.text(r.x + (r.w - textW(label)) / 2, r.y + (r.h - 7) / 2, label, 1, kInk);
}

void upper(char* out, uint32_t size, const char* s, int maxChars)
{
    std::snprintf(out, size, "%.*s", maxChars, s);
}

tpl::Rect grow(const tpl::Rect& r, int dx, int dy) { return {r.x - dx, r.y - dy, r.w + 2 * dx, r.h + 2 * dy}; }

// The preset browser's geometry (a canvas of 780 x 285).
constexpr int kBrowseRows = 10, kBrowseRowH = 24, kBrowseTop = 40;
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

int MiniScreen::categoryOf(int preset) const
{
    for (int i = 0; i < ncat_; ++i)
        if (preset >= cats_[i].start && preset < cats_[i].start + cats_[i].count)
            return i;
    return 0;
}

void MiniScreen::showPreset(int preset)
{
    bcat_ = categoryOf(preset);
    const int local = preset - cats_[bcat_].start;
    if (local < btop_)
        btop_ = local;
    else if (local >= btop_ + kBrowseRows)
        btop_ = local - kBrowseRows + 1;
}

void MiniScreen::add(clap_id id, Kind kind, const tpl::Rect& r, const char* label, int section, int step)
{
    if (nctl_ < kMaxCtl)
        ctl_[nctl_++] = {id, kind, r, label, section, step};
}

void MiniScreen::layout()
{
    const int gap = 6;
    const int widths[3] = {190, 240, 240};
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
        const tpl::Rect s = rect_[kColOut];
        add(kSnapKey, kDropdown, {s.x + 10, s.y + 26, s.w - 20, 16}, "KEY", kColOut, 1);
        add(kSnapMode, kDropdown, {s.x + 10, s.y + 48, s.w - 20, 16}, "SCALE", kColOut, 2);
        add(kMix, kHSlider, {s.x + 10, s.y + 74, s.w - 20, 16}, "MIX", kColOut);
        add(kEqFreq, kHSlider, {s.x + 10, s.y + 102, s.w - 20, 16}, "EQ FREQ", kColOut);
        knobAt(kDistort, s.x + s.w / 4, s.y + 154, 17, "DISTORT", kColOut);
        knobAt(kEqGain, s.x + s.w * 3 / 4, s.y + 154, 17, "EQ GAIN", kColOut);
        knobAt(kLevel, s.x + s.w / 4, s.y + 216, 17, "LEVEL", kColOut);
        knobAt(kPan, s.x + s.w * 3 / 4, s.y + 216, 17, "PAN", kColOut);
        presetBtn_ = {s.x + 58, s.y + 4, s.w - 64, 18};
    }
    {
        const tpl::Rect s = rect_[kColOsc];
        knobAt(kOscWave, s.x + s.w / 2, s.y + 40, 18, "WAVEFORM", kColOsc);
        add(kOscFreq, kHSlider, {s.x + 10, s.y + 88, s.w - 20, 16}, "OSC FREQ", kColOsc);
        add(kSnapOsc, kDropdown, {s.x + 10, s.y + 122, 130, 15}, "SNAP", kColOsc, 3);
        add(kPitchModShape, kButton, {s.x + 10, s.y + 152, 58, 21}, "DECAY", kColOsc, 0);
        add(kPitchModShape, kButton, {s.x + 10, s.y + 177, 58, 21}, "SINE", kColOsc, 1);
        add(kPitchModShape, kButton, {s.x + 10, s.y + 202, 58, 21}, "RANDOM", kColOsc, 2);
        knobAt(kPitchModAmt, s.x + 105, s.y + 162, 16, "AMOUNT", kColOsc);
        knobAt(kPitchModRate, s.x + 105, s.y + 220, 16, "RATE", kColOsc);
        add(kSnapOscAtk, kToggle, {s.x + 150, s.y + 141, 16, 11}, "S", kColOsc);
        add(kSnapOscDec, kToggle, {s.x + 198, s.y + 141, 16, 11}, "S", kColOsc);
        add(kOscAttack, kVSlider, {s.x + 150, s.y + 156, 16, 74}, "ATTACK", kColOsc);
        add(kOscDecay, kVSlider, {s.x + 198, s.y + 156, 16, 74}, "DECAY", kColOsc);
    }
    {
        const tpl::Rect s = rect_[kColNoise];
        knobAt(kNoiseFiltMode, s.x + s.w / 2 - 20, s.y + 40, 18, "FILTER MODE", kColNoise);
        add(kNoiseStereo, kToggle, {s.x + s.w - 62, s.y + 28, 52, 20}, "STEREO", kColNoise);
        add(kNoiseFiltFreq, kHSlider, {s.x + 10, s.y + 88, s.w - 20, 16}, "FILTER FREQ", kColNoise);
        add(kSnapNoise, kDropdown, {s.x + 10, s.y + 122, 130, 15}, "SNAP", kColNoise, 4);
        add(kNoiseEnvShape, kButton, {s.x + 76, s.y + 152, 58, 21}, "EXP", kColNoise, 0);
        add(kNoiseEnvShape, kButton, {s.x + 76, s.y + 177, 58, 21}, "LINEAR", kColNoise, 1);
        add(kNoiseEnvShape, kButton, {s.x + 76, s.y + 202, 58, 21}, "CLAP", kColNoise, 2);
        knobAt(kNoiseQ, s.x + 36, s.y + 192, 18, "FILTER Q", kColNoise);
        add(kSnapNoiseAtk, kToggle, {s.x + 150, s.y + 141, 16, 11}, "S", kColNoise);
        add(kSnapNoiseDec, kToggle, {s.x + 198, s.y + 141, 16, 11}, "S", kColNoise);
        add(kNoiseAttack, kVSlider, {s.x + 150, s.y + 156, 16, 74}, "ATTACK", kColNoise);
        add(kNoiseDecay, kVSlider, {s.x + 198, s.y + 156, 16, 74}, "DECAY", kColNoise);
    }
    {
        const tpl::Rect s = rect_[kColVel];
        knobAt(kVelOsc, s.x + s.w / 2, s.y + 44, 22, "OSC", kColVel);
        knobAt(kVelNoise, s.x + s.w / 2, s.y + 128, 22, "NOISE", kColVel);
        knobAt(kVelMod, s.x + s.w / 2, s.y + 212, 22, "MOD", kColVel);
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

void MiniScreen::open(int width, int height)
{
    width_ = width;
    height_ = height;
    layout();
    valid_ = false;
    browse_ = false;
    popup_ = 0;
    endDrag(); // a new canvas: the controls are somewhere else now
    m_.screenRendered();
    if (page_ != 0)
        m_.suggestPage(page_); // opening on a page other than the first: the encoders follow (SPEC 6.2)
}

void MiniScreen::close()
{
    endDrag();
    browse_ = false;
    popup_ = 0;
}

void MiniScreen::followParam(uint32_t index)
{
    hostPage_.store(sectionOf(index), std::memory_order_relaxed);
    hostPageSerial_.fetch_add(1, std::memory_order_release);
    m_.screenChanged();
}

void MiniScreen::selectPage(uint32_t page)
{
    if (page >= kSections || page == page_)
        return;
    page_ = page;
    m_.suggestPage(page);
}

void MiniScreen::endDrag()
{
    // A drag ends with its gesture, also when the page closes or the canvas changes under the finger: after
    // on_close no touch UP arrives (SPEC 9.7).
    if (drag_ < 0)
        return;
    const clap_id id = ctl_[drag_].id;
    drag_ = -1;
    m_.editFromScreen(id, m_.value(id), tpl::PluginBase::Gesture::End);
}

bool MiniScreen::differs(int panel, const View& a, const View& b) const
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

uint32_t MiniScreen::paint(tpl::Canvas& c, bool full, sixteen_screen_rect_t* dirty, uint32_t maxDirty)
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
    const uint32_t serial = hostPageSerial_.load(std::memory_order_acquire);
    if (serial != hostPageSeen_)
    {
        hostPageSeen_ = serial;
        page_ = hostPage_.load(std::memory_order_relaxed); // an encoder was turned on the host's page
    }
    View now{};
    for (uint32_t i = 0; i < kParamCount; ++i)
        now.v[i] = m_.value(i);
    now.page = (int) page_;
    now.preset = m_.currentPreset();
    now.browse = browse_;
    now.cat = bcat_;
    now.top = btop_;
    now.popup = popup_;

    full = full || ! valid_ || now.browse != shown_.browse || now.popup != shown_.popup;
    tpl::Rect painted[kPanels];
    uint32_t count = 0;
    if (full)
    {
        c.setClip({0, 0, c.width(), c.height()});
        c.fill({0, 0, c.width(), c.height()}, kGround);
    }
    for (int p = 0; p < kPanels; ++p)
    {
        if (p == kBrowse && ! browse_)
            continue;
        if (p == kPopup && ! popup_)
            continue;
        if (browse_ && p < kBrowse) // the browser covers the sections
            continue;
        if (! full && ! differs(p, now, shown_))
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
void displayText(const tpl::PluginBase& m, char* out, uint32_t n, clap_id id, const tpl::ParamInfo& p, double value, double bpm)
{
    auto shown = [&](double (*range)(double), clap_id ena) {
        if (m.value(ena) < 0.5)
            return false;
        const double ms = snapTime(range(value), bpm);
        ms >= 1000.0 ? std::snprintf(out, n, "%.2f s", ms / 1000.0) : std::snprintf(out, n, "%.1f ms", ms);
        return true;
    };
    auto shownHz = [&](clap_id ena, clap_id mask) {
        if (m.value(ena) < 0.5)
            return false;
        const double hz = snapFrequency(20.0 * std::pow(1000.0, value), (int) std::lround(m.value(kSnapKey)),
                                        (int) std::lround(m.value(kSnapMode)), (int) std::lround(m.value(mask)));
        hz >= 1000.0 ? std::snprintf(out, n, "%.2f kHz", hz / 1000.0) : std::snprintf(out, n, "%.1f Hz", hz);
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
    text(out, n, p, value);
}
} // namespace

void MiniScreen::draw(tpl::Canvas& c, int panel, const View& v)
{
    if (panel == kBrowse)
        return drawBrowse(c, v);
    if (panel == kPopup)
        return drawPopup(c, v);
    static const char* const titles[kSections] = {"OUTPUT", "OSCILLATOR", "NOISE", "VELOCITY"};
    const tpl::Rect r = rect_[panel];
    const bool active = v.page == panel;
    c.fill(r, kSection);
    c.outline(r, kSectionLine, 1);
    c.text(r.x + 8, r.y + 6, titles[panel], 1, active ? kFrame : kDim);
    char val[32];
    for (int i = 0; i < nctl_; ++i)
    {
        const Ctl& k = ctl_[i];
        if (k.section != panel)
            continue;
        const tpl::ParamInfo& p = m_.param(k.id);
        const double value = v.v[k.id];
        displayText(m_, val, sizeof val, k.id, p, value, m_.bpm());
        switch (k.kind)
        {
        case kKnob:
            knob(c, k.r, normOf(p, value));
            centered(c, k.r.x + k.r.w / 2, k.r.y + k.r.h + 4, k.label, kInk);
            centered(c, k.r.x + k.r.w / 2, k.r.y + k.r.h + 13, val, kDim);
            break;
        case kHSlider:
            hslider(c, k.r, normOf(p, value));
            c.text(k.r.x, k.r.y + k.r.h + 4, k.label, 1, kInk);
            c.text(k.r.x + k.r.w - textW(val), k.r.y + k.r.h + 4, val, 1, kDim);
            break;
        case kVSlider:
            vslider(c, k.r, normOf(p, value));
            centered(c, k.r.x + k.r.w / 2, k.r.y + k.r.h + 4, k.label, kInk);
            centered(c, k.r.x + k.r.w / 2, k.r.y + k.r.h + 13, val, kDim);
            break;
        case kButton:
            button(c, k.r, k.label, std::lround(value) == k.step);
            break;
        case kDegree:
            button(c, k.r, k.label, ((int) std::lround(value) & (1 << k.step)) != 0);
            break;
        case kDropdown:
        {
            button(c, k.r, "", false);
            char dd[24];
            if (k.step >= 3 && value < 0.5) // a snap drop-down that is off
                std::snprintf(dd, sizeof dd, "%s: OFF", k.label);
            else if (k.step >= 3) // on: the degrees of its mask
            {
                const clap_id mask = k.step == 3 ? kSnapOscDeg : kSnapNoiseDeg;
                char bits[16];
                text(bits, sizeof bits, m_.param(mask), v.v[mask]);
                std::snprintf(dd, sizeof dd, "%s: %s", k.label, bits);
            }
            else
                std::snprintf(dd, sizeof dd, "%s: %s", k.label, val);
            c.text(k.r.x + 6, k.r.y + (k.r.h - 7) / 2, dd, 1, kInk);
            c.text(k.r.x + k.r.w - 12, k.r.y + (k.r.h - 7) / 2, ">", 1, kDim);
            break;
        }
        case kToggle:
            button(c, k.r, k.label, value >= 0.5);
            break;
        }
    }
    if (panel == kColOut)
    {
        char name[24];
        const int cur = v.preset;
        upper(name, sizeof name, cur >= 0 ? kPresets[cur].name : "PRESETS", 19);
        button(c, presetBtn_, name, false);
    }
    if (panel == kColOsc)
        c.text(r.x + 10, r.y + 236, "PITCH MOD", 1, kDim);
    if (panel == kColNoise)
        c.text(r.x + 76, r.y + 236, "ENVELOPE", 1, kDim);
    if (active)
        c.outline(r, kFrame, 3);
}

void MiniScreen::drawBrowse(tpl::Canvas& c, const View& v)
{
    char line[40];
    c.fill(rect_[kBrowse], kSection);
    c.text(14, 12, "PRESETS", 2, kInk);
    button(c, closeRect(), "CLOSE", false);
    for (int i = 0; i < ncat_; ++i)
    {
        const tpl::Rect r = catRect(i, ncat_);
        const bool on = i == v.cat;
        c.fill(r, on ? kBtnOn : kFace);
        c.outline(r, on ? kBlue : kRim, on ? 2 : 1);
        c.text(r.x + 8, r.y + (r.h - 14) / 2, cats_[i].name, 2, kInk);
    }
    const Cat& cat = cats_[v.cat];
    for (int k = 0; k < kBrowseRows; ++k)
    {
        const int local = v.top + k;
        if (local >= cat.count)
            break;
        const int idx = cat.start + local;
        const tpl::Rect r = rowRect(k);
        const bool on = idx == v.preset;
        c.fill(r, on ? kBtnOn : (k & 1 ? kSection : kFace));
        c.outline(r, on ? kBlue : kSectionLine, 1);
        c.text(r.x + 8, r.y + (r.h - 14) / 2, kPresets[idx].name, 2, kInk);
    }
    button(c, upRect(), "UP", false);
    button(c, downRect(), "DOWN", false);
    std::snprintf(line, sizeof line, "%d-%d / %d", v.top + 1, std::min(cat.count, v.top + kBrowseRows), cat.count);
    c.text(184, 14, line, 1, kDim);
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

void popupRow(tpl::Canvas& c, const tpl::Rect& r, const char* label, bool on)
{
    c.fill(r, on ? kBtnOn : kFace);
    c.outline(r, on ? kBlue : kSectionLine, on ? 2 : 1);
    c.text(r.x + 8, r.y + (r.h - 7) / 2, label, 1, kInk);
}
} // namespace

void MiniScreen::drawPopup(tpl::Canvas& c, const View& v)
{
    const int rows = popupRows(popup_), rowH = popupRowH(popup_);
    const tpl::Rect menu = popupRect(rows, rowH);
    c.fill(menu, kSection);
    c.outline(menu, kInk, 2);
    char label[24];
    for (int i = 0; i < rows; ++i)
    {
        bool on = false;
        if (popup_ == 1)
        {
            std::snprintf(label, sizeof label, "%s", keyNames()[i]);
            on = (int) std::lround(v.v[kSnapKey]) == i;
        }
        else if (popup_ == 2)
        {
            std::snprintf(label, sizeof label, "%s", modeNames()[i]);
            on = (int) std::lround(v.v[kSnapMode]) == i;
        }
        else
        {
            const clap_id ena = popup_ == 3 ? kSnapOsc : kSnapNoise;
            const clap_id mask = popup_ == 3 ? kSnapOscDeg : kSnapNoiseDeg;
            const int m = (int) std::lround(v.v[mask]);
            if (i == 0)
            {
                std::snprintf(label, sizeof label, "OFF");
                on = v.v[ena] < 0.5;
            }
            else if (i == 1)
            {
                std::snprintf(label, sizeof label, "ALL DEGREES");
                on = v.v[ena] >= 0.5 && m == 127;
            }
            else if (i == rows - 1)
            {
                std::snprintf(label, sizeof label, "DONE");
                on = false;
            }
            else
            {
                std::snprintf(label, sizeof label, "DEGREE %d", i - 1);
                on = (m & (1 << (i - 2))) != 0;
            }
        }
        popupRow(c, popupRowRect(menu, i, rowH), label, on);
    }
}

bool MiniScreen::touchPopup(int32_t x, int32_t y)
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
                    m_.editFromScreen(ena, 1.0, G::Single);
                    m_.editFromScreen(mask, (double) ((int) std::lround(m_.value(mask)) ^ (1 << (i - 2))), G::Single);
                }
            }
            m_.screenChanged();
            return true;
        }
    return true;
}

// ---- Screen input ------------------------------------------------------------------------------------------------

bool MiniScreen::touchBrowse(int32_t phase, int32_t x, int32_t y)
{
    if (phase != SIXTEEN_TOUCH_DOWN)
        return true; // the browser works on taps; the rest of the gesture is ours too
    const Cat& cat = cats_[bcat_];
    if (closeRect().contains((int) x, (int) y))
    {
        browse_ = false;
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
                m_.loadPreset(kPresets[cat.start + btop_ + k].key);
    m_.screenChanged();
    return true;
}

bool MiniScreen::touch(int32_t phase, int32_t x, int32_t y)
{
    // A tap on a section selects it (red frame, the host's encoders follow). A drag that starts on a control sets that
    // parameter until the finger lifts, even if it leaves the control; it is one gesture, so the host records one move
    // (SPEC 6).
    using G = tpl::PluginBase::Gesture;
    if (popup_)
    {
        if (phase == SIXTEEN_TOUCH_DOWN)
            touchPopup((int) x, (int) y);
        return true; // modal: every touch is ours until it closes
    }
    if (browse_)
        return touchBrowse(phase, x, y);
    if (phase == SIXTEEN_TOUCH_DOWN)
    {
        int section = -1;
        for (int s = 0; s < kSections; ++s)
            if (rect_[s].contains((int) x, (int) y))
                section = s;
        if (section < 0)
            return false;
        selectPage((uint32_t) section);
        m_.screenChanged();
        if (section == kColOut && presetBtn_.contains((int) x, (int) y) && kPresetCount > 0)
        {
            browse_ = true;
            if (m_.currentPreset() >= 0)
                showPreset(m_.currentPreset());
            return true;
        }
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
                m_.editFromScreen(k.id, k.step, G::Single);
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

double MiniScreen::valueAt(const Ctl& k, const tpl::ParamInfo& p, int x, int y) const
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

bool MiniScreen::selectorTurn(int32_t delta)
{
    // The big knob steps through the sections, or through the presets while the browser is open.
    if (! delta || popup_)
        return false;
    const int dir = delta > 0 ? 1 : -1;
    if (browse_)
    {
        int idx = m_.currentPreset();
        idx = idx < 0 ? cats_[bcat_].start : std::min((int) kPresetCount - 1, std::max(0, idx + dir));
        showPreset(idx);
        m_.loadPreset(kPresets[idx].key);
        m_.screenChanged();
        return true;
    }
    const int next = std::min(kSections - 1, std::max(0, (int) page_ + dir));
    if (next == (int) page_)
        return false;
    selectPage((uint32_t) next);
    m_.screenChanged();
    return true;
}

// ---- The two versions of the extension ---------------------------------------------------------------------------

namespace
{
MiniScreen& screenOf(const void* plugin)
{
    return static_cast<Mini*>(tpl::PluginBase::from(plugin))->screen();
}

bool preferredSize(const void*, uint16_t* w, uint16_t* h)
{
    *w = SIXTEEN_SCREEN_DEFAULT_WIDTH;
    *h = SIXTEEN_SCREEN_DEFAULT_HEIGHT;
    return true;
}
void open2(const void* p, uint16_t w, uint16_t h) { screenOf(p).open(w, h); }
void close2(const void* p) { screenOf(p).close(); }
uint32_t render2(const void* p, const sixteen_screen_surface_t* s, bool full, sixteen_screen_rect_t* dirty,
                 uint32_t max)
{
    if (!p || !s || !s->pixels)
        return 0;
    tpl::Canvas c(s->pixels, s->width, s->height, s->stride);
    return screenOf(p).paint(c, full, dirty, max);
}
bool touch2(const void* p, int32_t phase, int32_t x, int32_t y) { return screenOf(p).touch(phase, x, y); }
bool turn2(const void* p, int32_t delta) { return screenOf(p).selectorTurn(delta); }

// Version 1: a fixed 780 x 285 canvas at the host's frame rate; the same painting with the dirty list thrown away.
void open1(const void* p) { screenOf(p).open(SIXTEEN_SCREEN_V1_WIDTH, SIXTEEN_SCREEN_V1_HEIGHT); }
bool render1(const void* p, const sixteen_screen_surface_v1_t* s, bool full)
{
    if (!p || !s || !s->pixels)
        return false;
    tpl::Canvas c(s->pixels, s->width, s->height, s->stride);
    sixteen_screen_rect_t dirty[SIXTEEN_SCREEN_MAX_DIRTY];
    return screenOf(p).paint(c, full, dirty, SIXTEEN_SCREEN_MAX_DIRTY) > 0;
}
} // namespace

const sixteen_plugin_screen_t MiniScreen::kVersion2 = {sizeof(sixteen_plugin_screen_t),
                                                        SIXTEEN_SCREEN_VERSION,
                                                        preferredSize,
                                                        open2,
                                                        close2,
                                                        render2,
                                                        touch2,
                                                        turn2,
                                                        nullptr}; // the selector's push does nothing here

// knobs is null: a version 1 host pages through the parameters six at a time in their order, which the
// remote-controls pages already arrange (SPEC 6).
const sixteen_plugin_screen_v1_t MiniScreen::kVersion1 = {open1, close2, render1, touch2, turn2, nullptr, nullptr};

} // namespace

const clap_plugin_t* create(const clap_host_t* host)
{
    auto* s = new (std::nothrow) Mini(host);
    return s ? s->clapPlugin() : nullptr;
}

} // namespace mini
