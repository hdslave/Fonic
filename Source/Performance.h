// SPDX-License-Identifier: MIT
#pragma once
#include "AdvancedControls.h"
#include "DrumVoice.h"
#include <algorithm>

namespace fonic
{
// One hit and one output chain. Nothing here changes the host's stored dials.
class Performance
{
public:
    Settings controls;
    DrumVoice::Params patch;
    float pressure = 0, bend = 0, velocity = 1;
    int key = 60;
    bool held = false;

    void prepare(double rate)
    {
        rate_ = rate;
        reset();
    }

    void reset()
    {
        held = false;
        velocity = 1;
        pressure = bend = 0;
        key = origin_ = 60;
        age_ = gateLeft_ = attack_ = decay_ = slideLeft_ = 0;
        slide_ = 0;
        filterEnv_ = cutoffOffset_ = 0;
    }

    void adopt(int noteNumber, float vel)
    {
        key = origin_ = noteNumber;
        velocity = vel;
        held = true;
    }

    // The trigger and every live edit use the same unsmoothed targets.
    void update(DrumVoice& voice, bool strike = false)
    {
        auto p = patch;
        const float at = pressure * controls[PressureDepth] * 0.01f;
        const int target = (int)controls[PressureTarget];
        if (target == 2) p.pitchModAmt = std::clamp(p.pitchModAmt + 48 * at, -96.f, 96.f);
        if (target == 3) p.mix = std::clamp(p.mix + at, 0.f, 1.f);
        p.noiseFiltMode = std::clamp(p.noiseFiltMode + controls[Blend], 0.f, 2.f);
        const float note = float(key - 60);
        const float transpose = note * (controls[OscTrack] * 0.01f) - float(origin_ - 60)
                              + (controls[Bend] ? bend : 0.f) + slide_;
        if (transpose) p.oscFreqHz *= DrumVoice::ratioForOctaves(transpose / 12.f);
        baseCut_ = note * (controls[FilterTrack] / 1200.f) + cutoffOffset_ + (target == 1 ? at * 6 : 0);
        p.noiseFiltFreq = cutoff();
        voice.setParams(p);
        if (!strike) voice.updateSecond(controls);
    }

    // True only when the envelopes restart, including note-off followed
    // by a new hit while the previous one is still audible.
    bool note(DrumVoice& voice, int next, float vel, bool overlapping)
    {
        const auto& a = controls;
        const bool join = overlapping && held && voice.isActive();
        const bool legato = join && a[Legato] != 0;
        slide_ = join && a[Glide] ? slide_ + (key - next) * (a[OscTrack] * 0.01f) : 0;
        slideLeft_ = slide_ ? samples(a[Glide]) : 0;
        if (slideLeft_) step_ = slide_ / slideLeft_;
        key = next;
        held = true;
        velocity = vel > 0 ? std::min(1.f,vel) : 0;
        cutoffOffset_ = (velocity - 1) * a[VelCut];
        gateLeft_ = 0;
        if (!legato)
        {
            origin_ = key;
            age_ = 0;
            attack_ = a[FilterDepth] ? samples(a[FilterAttack]) : 0;
            if (attack_) attack_ = std::max(32,attack_);
            decay_ = a[FilterDepth] ? samples(a[FilterDecay]) : 0;
            filterEnv_ = decay_ && !attack_ ? 1.f : 0.f;
        }
        update(voice,!legato);
        if (legato) return false;
        if (velocity != 1 && (a[VelBody] || a[VelTail]))
        {
            voice.updateParams([&](DrumVoice::Params& p) {
                if (a[VelBody]) p.oscDecayMs = decay(p.oscDecayMs, a[VelBody]);
                if (a[VelTail]) p.noiseDecayMs = decay(p.noiseDecayMs, a[VelTail]);
            });
        }
        voice.noteOn(key, velocity);
        voice.startStrike(a);
        return true;
    }

    void off()
    {
        if (held && controls[Gate])
        {
            gateLeft_ = std::max(2, samples(controls[Release]));
            gateStep_ = 1.f / (gateLeft_ - 1);
        }
        held = false;
    }

    bool moving() const { return gateLeft_ || slideLeft_ || attack_ || decay_; }

    int process(DrumVoice& voice, float* l, float* r, int frames)
    {
        int pos = 0;
        while (pos < frames)
        {
            const bool timed = attack_ || decay_ || slideLeft_;
            int n = timed ? std::min(frames-pos, 32 - (age_ & 31)) : frames-pos;
            if (gateLeft_) n = std::min(n, gateLeft_);
            const int got = voice.process(l+pos,r+pos,n);
            if (gateLeft_)
            {
                for (int i=0; i<got; ++i)
                {
                    const float x = (--gateLeft_) * gateStep_;
                    const float gain = x*x*(3.f-2.f*x);
                    l[pos+i] *= gain;
                    if (r != l) r[pos+i] *= gain;
                }
                if (!gateLeft_) voice.reset();
            }
            pos += got;
            if (!voice.isActive())
            {
                held = false;
                gateLeft_ = 0;
                std::fill(l+pos,l+frames,0.f);
                std::fill(r+pos,r+frames,0.f);
                break;
            }
            if (timed)
            {
                age_ += got;
                if (!(age_ & 31))
                {
                    const bool pitch = slideLeft_ != 0;
                    if (pitch)
                    {
                        slideLeft_ = std::max(0,slideLeft_-32);
                        slide_ = step_*slideLeft_;
                    }
                    if (decay_)
                    {
                        if (age_ < attack_) filterEnv_ = float(age_)/attack_;
                        else if (age_ < attack_+decay_) filterEnv_ = 1.f - float(age_-attack_)/decay_;
                        else { filterEnv_ = 0; attack_ = decay_ = 0; }
                    }
                    if (pitch) update(voice);
                    else voice.setCutoff(cutoff());
                }
            }
        }
        return pos;
    }

private:
    float baseCut_ = 0;
    float cutoff() const
    {
        const float oct = baseCut_ + filterEnv_ * controls[FilterDepth];
        return oct ? std::clamp(patch.noiseFiltFreq * DrumVoice::ratioForOctaves(oct), 20.f, 20000.f) : patch.noiseFiltFreq;
    }
    int samples(float ms) const { return (int)std::ceil(rate_ * 0.001 * ms); }
    float decay(float ms,float depth) const
    {
        return std::clamp(ms * DrumVoice::ratioForOctaves(depth * (velocity-1)), 1.f, 10000.f);
    }
    double rate_ = 44100;
    int age_ = 0, origin_ = 60, attack_ = 0, decay_ = 0, slideLeft_ = 0, gateLeft_ = 0;
    float gateStep_ = 0, step_ = 0, slide_ = 0, filterEnv_ = 0, cutoffOffset_ = 0;
};
}
