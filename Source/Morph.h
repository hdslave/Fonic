// SPDX-License-Identifier: MIT
#pragma once
#include "AdvancedControls.h"
#include "DrumVoice.h"
#include <bitset>

namespace fonic
{
// Work in physical units, before applying key and tempo quantization.
// Build the small list of ramps only when an endpoint or a lock changes.
class MorphPlan
{
    using Patch = DrumVoice::Params;
    using Field = float Patch::*;
    struct Ramp
    {
        float from, to, delta;
        bool logarithmic;
        void prepare(float a, float b, bool log)
        {
            from = a;
            to = b;
            logarithmic = log && a > 1e-10f && b > 1e-10f;
            delta = logarithmic ? DrumVoice::octavesForRatio(b/a) : b-a;
        }
        float at(float t) const
        {
            if (t >= 1) return to;
            if (t <= 0) return from;
            return logarithmic ? from * DrumVoice::ratioForOctaves(delta*t) : from + delta*t;
        }
    };
    struct Destination { Field field; Ramp ramp; };
    struct Extension { AdvancedId id; Ramp ramp; };
    Destination changes_[23];
    Extension advanced_[ParameterCount - VelBody];
    int count_ = 0, extra_ = 0;
    bool right_ = false;
    Patch left_, stepped_;
    Settings initial_;
    float bursts_ = 0;
public:
    void prepare(const Patch& a, const Patch& b, const Settings& x, const Settings& y,
                 const std::bitset<ParameterCount>& locks)
    {
        initial_ = x;
        left_ = stepped_ = a;
        count_ = extra_ = 0;
        auto add = [&](int i, Field field, bool log = false)
        {
            if (locks[i] || a.*field == b.*field) return;
            auto& change = changes_[count_++];
            change.field = field;
            change.ramp.prepare(a.*field, b.*field, log);
        };
        add(0,&Patch::oscWave);
        add(1,&Patch::oscFreqHz,true);
        if (!locks[2]) stepped_.pitchModShape = b.pitchModShape;
        add(3,&Patch::pitchModAmt);
        if (a.pitchModShape == b.pitchModShape) add(4,&Patch::pitchModRate,true);
        else if (!locks[2] && !locks[4]) stepped_.pitchModRate = b.pitchModRate;
        add(5,&Patch::oscAttackMs,true);
        add(6,&Patch::oscDecayMs,true);
        add(7,&Patch::noiseFiltMode);
        add(8,&Patch::noiseFiltFreq,true);
        add(9,&Patch::noiseQ,true);
        if (!locks[10]) stepped_.noiseEnvShape = b.noiseEnvShape;
        add(11,&Patch::noiseAttackMs,true);
        add(12,&Patch::noiseDecayMs,true);
        if (!locks[13]) stepped_.noiseStereo = b.noiseStereo;
        add(14,&Patch::mix);
        add(15,&Patch::eqFreq,true);
        add(16,&Patch::eqGainDb);
        add(17,&Patch::distort);
        add(18,&Patch::levelDb);
        add(19,&Patch::pan);
        add(20,&Patch::velOsc);
        add(21,&Patch::velNoise);
        add(22,&Patch::velMod);
        bursts_ = locks[Bursts] ? x[Bursts] : y[Bursts];
        for (unsigned i = VelBody; i < ParameterCount; ++i)
        {
            const auto id = (AdvancedId)i;
            if ((i >= Gate && i <= VelMorph) || id == Bursts || locks[i] || x[id] == y[id]) continue;
            auto& change = advanced_[extra_++];
            change.id = id;
            change.ramp.prepare(x[id],y[id],id == FilterAttack || id == FilterDecay ||
                                id == SweepTime || id == Spacing || id == Tone || id == Length || id == Ratio);
        }
    }

    void apply(Patch& p, Settings& s, float velocity, float pressure, bool strike, int audition = 0)
    {
        const float at = s[PressureTarget] == 4 ? pressure * s[PressureDepth] : 0;
        const float t = audition ? float(audition == 2)
            : std::clamp((s[Morph] + (velocity - 1)*s[VelMorph] + at)*0.01f,0.f,1.f);
        if (strike) right_ = t >= 0.5f;
        p = right_ ? stepped_ : left_;
        // Routing, playback and the position remain under the player's control.
        for (unsigned i = VelBody; i < ParameterCount; ++i)
            if (i < Gate || i > VelMorph) s[(AdvancedId)i] = initial_[(AdvancedId)i];
        if (right_) s[Bursts] = bursts_;
        for (int i = 0; i < count_; ++i)
            p.*changes_[i].field = changes_[i].ramp.at(t);
        for (int i = 0; i < extra_; ++i)
            s[advanced_[i].id] = advanced_[i].ramp.at(t);
    }
};
}
