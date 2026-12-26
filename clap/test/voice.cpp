// SPDX-License-Identifier: MIT
// Exercise the shared voice through its public interface, including history across hits.
#include "DrumVoice.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace
{
int failures = 0;

void check(bool ok, const char* name, double value)
{
    std::printf("%s %s %.9g\n", ok ? "PASS" : "FAIL", name, value);
    if (!ok) ++failures;
}

using Params = DrumVoice::Params;
using Samples = std::vector<float>;

Samples hit(DrumVoice& voice, const Params& params, int frames, int block = 64)
{
    Samples left(frames), right(frames);
    voice.setParams(params);
    voice.noteOn(60, 1.0f);
    for (int i = 0; i < frames; i += block)
        voice.process(left.data() + i, right.data() + i, std::min(block, frames - i));
    return left;
}

double difference(const Samples& a, const Samples& b)
{
    double peak = 0;
    for (size_t i = 0; i < a.size(); ++i)
    {
        if (!std::isfinite(a[i]) || !std::isfinite(b[i])) return 1e9;
        peak = std::max(peak, std::fabs(double(a[i]) - b[i]));
    }
    return peak;
}

void linearNoise()
{
    DrumVoice voice;
    voice.prepare(44100);
    Params p;
    p.noiseEnvShape = 1;
    p.noiseAttackMs = 50;
    p.noiseDecayMs = 150;
    p.oscDecayMs = 10;
    p.mix = 1;
    const auto x = hit(voice, p, 12000);
    double energy = 0;
    for (int i = 1700; i < 3700; ++i) energy += x[i] * x[i];
    const double rms = std::sqrt(energy / 2000);
    check(x[0] == 0 && rms > 0.05 && rms < 1, "linear attack and decay RMS", rms);
    check(!voice.isActive() && x.back() == 0, "linear tail stops", x.back());
    voice.reset();
    const double error = difference(x, hit(voice, p, 12000, 1));
    check(error == 0, "linear attack split error", error);
}

void envelopeTiming()
{
    // Divide out the free-running carrier by using the same hit without
    // attack as a reference. Test a one-sample rise and long fades.
    for (int sr : {44100, 96000})
    {
        DrumVoice v;
        v.prepare(sr);
        Params p;
        p.mix = 0;
        p.oscDecayMs = 5000;
        const auto dry = hit(v, p, sr * 2);
        for (float ms : {0.001f, 10.0f, 1000.0f})
        {
            p.oscAttackMs = ms;
            const int n = int(std::ceil(ms * 0.001 * sr));
            const auto x = hit(v, p, n + 64, 37);
            double error = 0;
            for (int i = 0; i < n + 64; ++i)
            {
                const double rise = std::pow(0.001, std::max(0, n - i) / double(n));
                const double decay = std::pow(0.001, -std::min(i, n) / (5.0 * sr));
                error = std::max(error, std::fabs(x[i] - dry[i] * rise * decay));
            }
            check(error < 0.000001, "oscillator attack and exact start of decay", error);
        }
        check(v.getTailSeconds() >= 11.5, "reported tail includes full exponential release", v.getTailSeconds());
    }

    // At 48 kHz a 20 ms clap has bursts at 0, 320 and 640. At 960
    // the final exponential decay begins. Reset to replay the same noise.
    DrumVoice v;
    v.prepare(48000);
    Params p;
    p.mix = 1;
    p.noiseDecayMs = 1000;
    const auto dry = hit(v, p, 1300);
    v.reset();
    p.noiseEnvShape = 2;
    p.noiseAttackMs = 20;
    const auto clap = hit(v, p, 1300, 37);
    double error = 0;
    for (int i = 0; i < 1300; ++i)
    {
        const double db = i < 960 ? -0.95 * (i % 320) / 48.0 : -60.0 * (i - 960) / 48000;
        const double ratio = std::pow(10.0, (db + 60.0 * i / 48000) / 20);
        error = std::max(error, std::fabs(clap[i] - dry[i] * ratio));
    }
    check(error < 0.00001, "clap burst and decay timing", error);
}

void repeatability()
{
    DrumVoice a, b;
    a.prepare(44100);
    b.prepare(44100);
    Params p;
    p.mix = 0;
    p.oscFreqHz = 11000;
    hit(a, p, 512);
    p.oscWave = 2;
    double error = difference(hit(a, p, 512), hit(b, p, 512));
    check(error == 0, "saw after sine vs fresh saw", error);

    p.oscFreqHz = 22000;
    hit(a, p, 64);
    a.prepare(48000);
    b.prepare(48000);
    error = difference(hit(a, p, 512), hit(b, p, 512));
    check(error == 0, "Nyquist fade after sample-rate change", error);

    p.oscFreqHz = 140;
    p.pitchModShape = 2;
    p.pitchModAmt = 24;
    p.pitchModRate = 500;
    a.reset();
    const auto x = hit(a, p, 2048);
    a.reset();
    error = difference(x, hit(a, p, 2048, 37));
    check(error == 0, "reset restores random pitch and filter history", error);
}

void pitchTail()
{
    DrumVoice v;
    v.prepare(44100);
    Params p;
    p.mix = 0;
    p.oscFreqHz = 440;
    p.oscDecayMs = 10000;
    const auto reference = hit(v, p, 44100);
    p.pitchModAmt = -0.0000001f;
    p.pitchModRate = 0;
    const double error = difference(reference, hit(v, p, 44100));
    check(error < 0.0001, "peak error near zero negative pitch modulation", error);
}

void liveTuning()
{
    // At 4800 Hz the carrier repeats every ten samples. Compare ten
    // periods after the edit, correcting only for the amplitude decay.
    for (float start : {40.0f, 11500.0f})
    {
        DrumVoice v;
        v.prepare(48000);
        Params p;
        p.mix = 0;
        p.oscDecayMs = 10000;
        p.oscFreqHz = start;
        hit(v, p, 19);
        p.oscFreqHz = 4800;
        v.setParams(p);
        float left[200], right[200];
        for (int i = 0; i < 150; ++i) v.process(left, right, 64);
        v.process(left, right, 200);
        const double fade = std::pow(0.001, 100.0 / 480000.0);
        double error = 0, peak = 0;
        for (int i = 0; i < 100; ++i)
        {
            error = std::max(error, std::fabs(left[i + 100] - left[i] * fade));
            peak = std::max(peak, std::fabs(double(left[i])));
        }
        check(peak > 0.05 && error < 1e-6, "live tuning reaches target", error);
    }
}

void livePitchDepth()
{
    // A held two-octave shift gives a period of 20 or 320 samples.
    // After the glide settles, both repeat over 320 frames. Account
    // for the amplitude envelope and leave the carrier phase free.
    for (int rate : {44100, 48000, 96000, 192000})
        for (float amount : {-24.0f, 24.0f})
        {
            const auto render = [&](int block) {
                DrumVoice v;
                v.prepare(rate);
                Params p;
                p.oscFreqHz = rate / 80.0f;
                p.pitchModRate = 0;
                p.oscDecayMs = 10000;
                p.mix = 0;
                hit(v, p, 19);
                p.pitchModAmt = amount;
                v.setParams(p);
                const int settle = rate / 5;
                Samples l(settle + 640), r(l.size());
                for (int i = 0; i < (int) l.size(); i += block)
                    v.process(l.data() + i, r.data() + i, std::min(block, (int) l.size() - i));
                return l;
            };
            auto l = render(37);
            check(difference(l, render(64)) == 0, "live pitch depth block splits", rate);
            const int half = amount > 0 ? 10 : 160;
            const double halfFade = std::pow(0.001, half / (10.0 * rate));
            const double fade = std::pow(0.001, 320.0 / (10.0 * rate));
            double error = 0, peak = 0;
            for (size_t i = l.size() - 320; i < l.size(); ++i)
            {
                error = std::max(error, std::fabs(l[i] - l[i - 320] * fade));
                error = std::max(error, std::fabs(l[i] + l[i - half] * halfFade));
                peak = std::max(peak, std::fabs(double(l[i])));
            }
            check(peak > 0.05 && error < 1e-6, "live pitch depth reaches target", error);
        }
}

void randomPitchTail()
{
    // A longer noise tail keeps the random pitch filter running even
    // after the oscillator ends. The next hit must hear the same history.
    DrumVoice a, b;
    a.prepare(44100);
    b.prepare(44100);
    Params p;
    p.pitchModShape = 2;
    p.pitchModAmt = 20;
    p.pitchModRate = 100;
    p.noiseDecayMs = 1000;
    p.oscDecayMs = 1;
    hit(a, p, 2719, 37);
    p.oscDecayMs = 1000;
    hit(b, p, 2719);
    p.mix = 0;
    const double error = difference(hit(a, p, 500), hit(b, p, 500));
    check(error == 0, "random pitch history after oscillator ends", error);
}

void liveDistortionBypass()
{
    // One percent is the upper end of the dry range. Turning down
    // from a driven hit must eventually give the same dry samples.
    for (int rate : {44100, 48000, 96000, 192000})
    {
        const auto response = [&](float start, int block) {
            DrumVoice v;
            v.prepare(rate);
            Params p;
            p.oscFreqHz = 430;
            p.oscDecayMs = 5000;
            p.mix = 0;
            p.distort = start;
            hit(v, p, 19);
            p.distort = 0.01f;
            v.setParams(p);
            float l[64], r[64];
            for (int i = 0; i < rate / 5; i += block)
                v.process(l, r, std::min(block, rate / 5 - i));
            v.process(l, r, 64);
            return Samples(l, l + 64);
        };
        const auto live = response(0.7f, 37);
        const double error = difference(live, response(0.0f, 64));
        check(error == 0 && *std::max_element(live.begin(), live.end()) > 0.05f,
              "live distortion reaches bypass", error);
        check(difference(live, response(0.7f, 64)) == 0, "live distortion split at frame 37", rate);
    }
}

void liveEqThreshold()
{
    // Approaching the first active gain from bypass should reach the
    // same response as starting the hit at that setting.
    for (int rate : {44100, 48000, 96000, 192000})
        for (float gain : {-0.5f, 0.5f})
        {
            const auto response = [&](bool change, int block) {
                DrumVoice v;
                v.prepare(rate);
                Params p;
                p.oscFreqHz = p.eqFreq = 1500;
                p.oscDecayMs = 5000;
                p.mix = 0;
                p.eqGainDb = change ? 0 : gain;
                hit(v, p, 19);
                p.eqGainDb = gain;
                v.setParams(p);
                float l[64], r[64];
                for (int i = 0; i < rate / 4; i += block)
                    v.process(l, r, std::min(block, rate / 4 - i));
                v.process(l, r, 64);
                return Samples(l, l + 64);
            };
            auto live = response(true, 37);
            const auto error = difference(live, response(false, 64));
            check(error < 1e-5 && *std::max_element(live.begin(), live.end()) > 0.05f,
                  "EQ at half a dB after a live edit", error);
            check(difference(live, response(true, 64)) == 0, "live EQ split at frame 37", error);
        }
}

void bassEq()
{
    // Compare the actual voice with a double-precision peaking biquad driven
    // by the dry render. Pole rounding matters most near DC at high rates.
    double worst = 0;
    for (double sr : {44100., 48000., 96000., 192000.})
    {
        DrumVoice v;
        v.prepare(sr);
        Params p;
        p.mix = 0;
        p.oscFreqHz = p.eqFreq = 20;
        p.oscDecayMs = 5000;
        const auto dry = hit(v, p, int(0.4 * sr));
        for (float gain : {-30.0f, 24.0f})
        {
            p.eqGainDb = gain;
            const auto wet = hit(v, p, int(dry.size()));
            const double a = std::pow(10.0, gain / 40.0);
            const double w = 2 * std::acos(-1.0) * p.eqFreq / sr;
            const double alpha = std::sin(w) / (gain < 0 ? 4 : 1);
            const double a0 = 1 + alpha / a;
            const double b0 = (1 + alpha * a) / a0, b1 = -2 * std::cos(w) / a0;
            const double b2 = (1 - alpha * a) / a0, a2 = (1 - alpha / a) / a0;
            double z1 = 0, z2 = 0, signal = 0, error = 0;
            for (size_t i = 0; i < dry.size(); ++i)
            {
                const double y = b0 * dry[i] + z1;
                z1 = b1 * (dry[i] - y) + z2;
                z2 = b2 * dry[i] - a2 * y;
                const double delta = wet[i] * (gain > 0 ? a : 1.0) - y;
                signal += y * y;
                error += delta * delta;
            }
            if (!(signal > 0 && std::isfinite(error))) ++failures;
            worst = std::max(worst, std::sqrt(error / signal));
        }
    }
    check(worst < 0.0001, "20 Hz EQ relative RMS error", worst);
}

void filterTransitions()
{
    // One filter state produces all three modes. Independently render
    // their normalized outputs with the same seed and excitation.
    double worst = 0;
    for (float q : {0.25f, 1.0f, 100.0f, 10000.0f})
    {
        DrumVoice voice;
        voice.prepare(44100);
        Params p;
        p.mix = 1;
        p.noiseFiltFreq = 1000;
        p.noiseDecayMs = 3000;
        p.noiseQ = q;
        Samples fixed[3];
        for (int mode = 0; mode < 3; ++mode)
        {
            voice.reset();
            p.noiseFiltMode = (float) mode;
            fixed[mode] = hit(voice, p, 4096);
        }
        for (int from : {0, 1})
        {
            voice.reset();
            p.noiseFiltMode = from + 0.25f;
            const auto mix = hit(voice, p, 4096);
            for (size_t i = 0; i < mix.size(); ++i)
            {
                const double target = 0.75 * fixed[from][i] + 0.25 * fixed[from + 1][i];
                worst = std::max(worst, std::fabs(mix[i] - target));
            }
        }
        for (int from : {0, 1, 2})
        {
            voice.reset();
            p.noiseFiltMode = (float) from;
            hit(voice, p, 1024);
            p.noiseFiltMode = (float) ((from + 1) % 3);
            voice.setParams(p);
            Samples left(3072), right(3072);
            voice.process(left.data(), right.data(), 3072);
            for (size_t i = 0; i < left.size(); ++i)
            {
                const size_t n = 1024 + i;
                const double bound = std::max({std::fabs(fixed[0][n]), std::fabs(fixed[1][n]), std::fabs(fixed[2][n])});
                worst = std::max(worst, std::fabs(left[i]) - bound);
            }
        }
    }
    check(worst < 0.00001, "normalized resonant filter transitions", worst);
}

void noteRatios()
{
    double worst = 0;
    for (int note = 0; note < 128; ++note)
    {
        DrumVoice v;
        v.prepare(44100);
        Params p;
        p.mix = 0;
        p.oscFreqHz = 110;
        v.setParams(p);
        v.noteOn(note, 1);
        Samples x(1024), right(1024);
        v.process(x.data(), right.data(), 1024);
        p.oscFreqHz *= (float) std::pow(2.0, (note - 60) / 12.0);
        worst = std::max(worst, difference(x, hit(v, p, 1024)));
    }
    check(worst == 0, "all MIDI keys match original transposition", worst);
}

void mixReveal()
{
    // A muted oscillator must still advance while the noise side is solo.
    // After the mix settles both hits should agree in phase.
    for (float wave : {0.0f, 1.0f, 1.6f, 2.0f})
    {
        DrumVoice a, b;
        a.prepare(44100);
        b.prepare(44100);
        Params p;
        p.oscWave = wave;
        p.oscFreqHz = 6291;
        p.oscDecayMs = 2000;
        p.pitchModShape = 2;
        p.pitchModAmt = 6;
        p.pitchModRate = 40;
        p.mix = 1;
        hit(a, p, 1111, 37);
        p.mix = 0;
        hit(b, p, 1111);
        a.setParams(p);
        Samples x(6144), y(6144), right(6144);
        a.process(x.data(), right.data(), int(x.size()));
        b.process(y.data(), right.data(), int(y.size()));
        const auto error = difference(Samples(x.end() - 1024, x.end()), Samples(y.end() - 1024, y.end()));
        check(error < 0.00001, "phase when revealing oscillator", error);
    }
}

void bandLimits()
{
    DrumVoice v;
    for (double sr : {32000., 44100., 48000., 96000.})
    {
        v.prepare(sr);
        Params p;
        p.mix = 0;
        p.oscFreqHz = (float) sr * 0.26f;
        v.setParams(p);
        v.noteOn(72, 1.0f); // fundamental above Nyquist
        Samples left(128), right(128);
        v.process(left.data(), right.data(), 128);
        const double fold = difference(left, Samples(128));
        check(fold == 0, "folded fundamental peak", fold);

        p.oscFreqHz = 220;
        const auto plain = hit(v, p, 16384);
        p.pitchModShape = 2;
        p.pitchModAmt = 24;
        for (float rate : {0.5f, 20000.0f})
        {
            v.reset();
            p.pitchModRate = rate;
            const auto modulated = hit(v, p, 16384);
            const double change = difference(plain, modulated);
            check(change > 0.001 && change < 1, "random pitch response", change);
        }
    }
}

Samples sequence(int block)
{
    DrumVoice v;
    v.prepare(44100);
    Params p;
    p.oscWave = 0.5f;
    p.pitchModShape = 2;
    p.pitchModAmt = 18;
    p.pitchModRate = 175;
    p.oscDecayMs = 12;
    p.noiseDecayMs = 45;
    p.noiseStereo = true;
    p.eqGainDb = 6;
    Samples result;
    float left[64], right[64];
    for (int part = 0; part < 8; ++part)
    {
        // Repeated hits, live changes between ticks, and both distortion curves.
        if (part == 2) p.distort = 0.12f;
        if (part == 3) p.noiseStereo = false;
        if (part == 4) p.noiseStereo = true;
        if (part == 5) p.distort = 0.7f;
        if (part == 6) p.noiseDecayMs = 3;
        if (part == 7) p.noiseFiltFreq = 300;
        if (part == 3) p.noiseFiltMode = 1;
        if (part == 5) p.noiseFiltMode = 2;
        v.setParams(p);
        if (part != 3 && part != 5 && part != 7)
            v.noteOn(60, 0.8f);
        for (int i = 0; i < 1697; i += block)
        {
            const int n = std::min(block, 1697 - i);
            v.process(left, right, n);
            for (int j = 0; j < n; ++j)
            {
                result.push_back(left[j]);
                result.push_back(right[j]);
            }
        }
    }
    return result;
}

void liveLevel()
{
    // The low sine exposes gain steps that would be masked by noise.
    for (int rate : {32000, 44100, 48000, 96000, 192000})
    {
        auto render = [&](int split) {
            DrumVoice voice;
            voice.prepare(rate);
            Params p;
            p.mix = 0;
            p.oscFreqHz = 55;
            p.oscDecayMs = 10000;
            p.levelDb = 0;
            hit(voice, p, rate / 8 + 13, split);
            const int n = rate / 8;
            Samples l(2 * n), r(2 * n);
            for (int pass = 0; pass < 2; ++pass)
            {
                p.levelDb = pass == 0 ? -60.0f : 0.0f;
                voice.setParams(p);
                for (int i = 0; i < n; i += split)
                {
                    const int offset = pass * n + i;
                    voice.process(l.data() + offset, r.data() + offset, std::min(n - i, split));
                }
            }
            return l;
        };
        const auto x = render(64);
        const int n = rate / 8;
        check(x == render(37), "live level is independent of block splits", rate);
        check(std::all_of(x.begin() + n / 2, x.begin() + n, [](float v) { return v == 0; }),
              "live level reaches silence", rate);
        double jump = 0;
        for (int i = 1; i < n; ++i)
            jump = std::max(jump, std::fabs((double) x[i] - x[i - 1]));
        check(jump < 0.01 && *std::max_element(x.begin() + n, x.end()) > 0.1f,
              "level ramp and recovery", jump);
    }
}

void stereoChanges()
{
    // Change width between control ticks. Compare against both a continued hit
    // and a fresh trigger, which must take the new width immediately.
    double worst = 0;
    for (int rate : {32000, 44100, 96000, 192000})
    for (bool initial : {false, true})
    {
        auto render = [&](bool startStereo, bool change, bool retrigger, bool reverse, int block) {
            DrumVoice voice;
            voice.prepare(rate);
            Params p;
            p.mix = 1;
            p.noiseFiltFreq = 180;
            p.noiseQ = 15;
            p.noiseDecayMs = 2000;
            p.noiseStereo = startStereo;
            voice.setParams(p);
            voice.noteOn(60, 0.8f);
            float left[512], right[512];
            voice.process(left, right, 501);
            if (change)
            {
                p.noiseStereo = !startStereo;
                voice.setParams(p);
            }
            if (retrigger) voice.noteOn(60, 0.8f);
            int i = 0;
            while (i < 512)
            {
                if (reverse && i == 23)
                {
                    p.noiseStereo = startStereo;
                    voice.setParams(p);
                }
                const int end = reverse && i < 23 ? 23 : 512;
                const int n = std::min(block, end - i);
                voice.process(left + i, right + i, n);
                i += n;
            }
            return Samples(right, right + 512);
        };
        // The sine and cosine pan gains can round differently even at
        // centre. Use the right channel of a mono render as the reference.
        const auto mono = render(false, false, false, false, 64);
        const auto monoHit = render(false, false, true, false, 64);
        const auto held = render(initial, false, false, false, 64);
        const auto switched = render(initial, true, false, false, 37);
        const auto reversed = render(initial, true, false, true, 64);
        const auto retrigger = render(initial, true, true, false, 37);
        worst = std::max(worst, std::fabs((double) held[0] - switched[0]));
        worst = std::max(worst, difference(switched, render(initial, true, false, false, 1)));
        worst = std::max(worst, difference(reversed, render(initial, true, false, true, 1)));
        check((switched.back() == mono.back()) == initial, "stereo switch reaches its target", rate);
        check((reversed.back() != mono.back()) == initial, "stereo reversal reaches its target", rate);
        check((retrigger[0] == monoHit[0]) == initial, "new hit starts at selected stereo width", rate);
    }
    check(worst == 0, "stereo switch continuity and block splits", worst);
}

void sineCrossings()
{
    // Cross the flat correction region repeatedly so long and short
    // spans use different combinations of the two oscillator paths.
    double worst = 0;
    for (int rate : {32000, 44100, 96000, 192000})
    {
        Params p;
        p.mix = 0;
        p.oscFreqHz = 999;
        p.pitchModShape = 1;
        p.pitchModAmt = 22;
        p.pitchModRate = 753;
        DrumVoice a, b;
        a.prepare(rate);
        b.prepare(rate);
        const auto x = hit(a, p, 4097, 1);
        const auto y = hit(b, p, 4097, 127);
        worst = std::max(worst, difference(x, y));
    }
    check(worst == 0, "bass sine crossings across host blocks", worst);
}

void panLaw()
{
    // Match a single oscillator sample against the equal-power law,
    // including the centre and the extra reduction near hard right.
    Params p;
    p.mix = 0;
    p.oscAttackMs = 0;
    DrumVoice voice;
    voice.prepare(44100);
    auto sample = [&](float pan, float& l, float& r) {
        p.pan = pan;
        voice.setParams(p);
        voice.noteOn(60, 1);
        voice.process(&l, &r, 1);
    };
    float ref, unused;
    sample(-1, ref, unused);
    double error = 0;
    const auto measure = [&](float pan) {
        float l, r;
        sample(pan, l, r);
        const double angle = (1.0 + pan) * 0.7853981633974483;
        error = std::max(error, std::fabs(l - ref * std::cos(angle)));
        error = std::max(error, std::fabs(r - ref * std::sin(angle)));
        if (!std::isfinite(l) || !std::isfinite(r)) error = 1;
    };
    for (int i = -512; i <= 512; ++i) measure(i / 512.0f);
    for (int i = 0; i < 64; ++i)
    {
        measure(1.0f - i * 0x1p-24f);
        measure(-i * 0x1p-24f);
    }
    check(std::fabs(ref) > 0.01 && error < 3e-7, "equal-power pan", error);
}

void panAutomation()
{
    // Exercise a pan edit on the trigger, during a tick and across
    // full parameter updates. Compare the dedicated path with setParams.
    const auto render = [](bool dedicated, int block) {
        DrumVoice v;
        v.prepare(44100);
        Params p;
        p.oscDecayMs = p.noiseDecayMs = 2000;
        p.noiseStereo = true;
        p.eqGainDb = 3;
        p.distort = 0.4f;
        v.setParams(p);
        Samples channels(4096);
        int pos = 0;
        for (int end : {7, 64, 179, 200, 456, 741, 816, 1246, 2048})
        {
            if (pos == 0 || pos == 741) v.noteOn(60, 0.82f);
            if (pos == 179 || pos == 816)
            {
                p.levelDb -= 4;
                p.noiseStereo = !p.noiseStereo;
                v.setParams(p);
            }
            p.pan = -0.75f * p.pan + 0.45f;
            if (dedicated) v.setPan(p.pan);
            else v.setParams(p);
            while (pos < end)
            {
                const int n = std::min(end - pos, block);
                v.process(channels.data() + pos, channels.data() + 2048 + pos, n);
                pos += n;
            }
        }
        return channels;
    };
    const auto ref = render(false, 64);
    for (int block : {1, 7, 37, 64, 111})
    {
        const double error = difference(ref, render(true, block));
        check(error == 0, "pan automation matches full control updates", error);
    }
}

void balanceEndpoints()
{
    // Keep the oscillator alive after a short noise burst. Once the
    // glide settles, a noise solo or the far channel must be silent.
    for (int rate : {44100, 192000})
    {
        double leak = 0;
        bool audible = true;
        for (int block : {37, 64})
            for (int mode : {-1, 0, 1})
            {
                DrumVoice voice;
                voice.prepare(rate);
                Params p;
                p.mix = 0;
                p.oscDecayMs = 2500;
                p.noiseDecayMs = 1;
                voice.setParams(p);
                voice.noteOn(60, 1);
                float left[64], right[64];
                voice.process(left, right, 13);
                audible &= std::fabs(left[0]) > 0.01f && std::fabs(right[0]) > 0.01f;
                if (mode == 0)
                {
                    p.mix = 1;
                    voice.setParams(p);
                }
                else
                    voice.setPan(float(mode));
                for (int i = 0; i < rate / 5; i += block)
                    voice.process(left, right, block);
                double peak = 0;
                for (int k = 0; k < 16; ++k)
                {
                    voice.process(left, right, block);
                    for (int j = 0; j < block; ++j)
                    {
                        const double l = std::fabs(left[j]), r = std::fabs(right[j]);
                        if (!std::isfinite(l + r)) leak = 1;
                        if (mode >= 0) leak = std::max(leak, l);
                        if (mode <= 0) leak = std::max(leak, r);
                        peak = std::max(peak, l + r);
                    }
                }
                audible &= voice.isActive() && (!mode || peak > 0.05);
            }
        check(audible && leak == 0, "live hard pan and noise solo reach silence", leak);
    }
}

// The sharpest corner in a stretch of audio. A step has a corner as high as itself.
double corner(const Samples& x, int from, int to)
{
    double peak = 0;
    for (int i = from; i < to; ++i)
        peak = std::max(peak, std::fabs(double(x[i]) - 2.0 * x[i - 1] + x[i - 2]));
    return peak;
}

void liveJumps()
{
    // A control turned at once must glide, not step every 32 samples. On a low, steady tone or rumble every step
    // stands out as a corner, about 30 times as sharp as those of a glide. The limits, in corners of the steady sound,
    // lie between the two. Start inside a tick too.
    struct Jump { const char* name; float Params::*value; float from, to; bool noise; double limit; float eqGain = 0; };
    for (const Jump& j : {Jump{"pan", &Params::pan, 0.0f, 1.0f, false, 200},
                          Jump{"pan back", &Params::pan, 1.0f, -1.0f, false, 500},
                          Jump{"mix", &Params::mix, 0.0f, 0.5f, false, 7},
                          Jump{"mix back", &Params::mix, 0.5f, 0.0f, false, 40},
                          Jump{"EQ gain up", &Params::eqGainDb, -12.0f, 12.0f, false, 250},
                          Jump{"EQ gain down", &Params::eqGainDb, 24.0f, 0.0f, false, 60},
                          Jump{"light distortion", &Params::distort, 0.0f, 0.2f, false, 35},
                          Jump{"distortion off", &Params::distort, 0.2f, 0.0f, false, 180},
                          Jump{"filter Q up", &Params::noiseQ, 0.7f, 8.0f, true, 35},
                          Jump{"filter Q down", &Params::noiseQ, 8.0f, 0.7f, true, 6},
                          Jump{"EQ frequency in a boost", &Params::eqFreq, 60.0f, 8000.0f, false, 440, 40},
                          Jump{"EQ frequency in a cut", &Params::eqFreq, 60.0f, 8000.0f, false, 200, -40},
                          Jump{"waveform to triangle", &Params::oscWave, 0.0f, 1.0f, false, 2},
                          Jump{"waveform to sine", &Params::oscWave, 1.0f, 0.0f, false, 1.5}})
    {
        Params p;
        p.oscFreqHz = 60;
        p.oscDecayMs = p.noiseDecayMs = 10000;
        p.noiseFiltFreq = 60;
        p.eqFreq = 60;
        p.mix = j.noise ? 1.0f : 0.0f;
        p.eqGainDb = j.eqGain;
        p.*j.value = j.from;
        DrumVoice voice;
        voice.prepare(44100);
        const auto before = hit(voice, p, 22063);
        p.*j.value = j.to;
        voice.setParams(p);
        Samples x(22052), right(22050);
        std::copy(before.end() - 2, before.end(), x.begin());
        for (int i = 0; i < 22050; i += 63)
            voice.process(x.data() + 2 + i, right.data() + i, 63);
        const double steady = std::max(corner(before, 11025, 22063), corner(x, 11025, 22052));
        check(corner(x, 2, 11025) < j.limit * steady, j.name, corner(x, 2, 11025) / steady);
    }
}

void glidingChain()
{
    // While a control glides, another mixer runs. A move too small to hear must leave both sides as they were, with
    // everything in the chain at work: noise in stereo, distortion, the equalizer, velocity.
    struct Move { const char* name; float Params::*value; float by; };
    for (const Move& move : {Move{"filter frequency", &Params::noiseFiltFreq, 1e-3f}, Move{"filter Q", &Params::noiseQ, 1e-6f},
                             Move{"EQ frequency", &Params::eqFreq, 1e-3f}, Move{"EQ gain", &Params::eqGainDb, 1e-5f},
                             Move{"distortion", &Params::distort, 1e-6f}, Move{"mix", &Params::mix, 1e-6f},
                             Move{"waveform", &Params::oscWave, 1e-6f}, Move{"pan", &Params::pan, 1e-6f}})
        for (int width : {0, 1, 2, 3}) // mono, stereo, mono to stereo during the glide, and after it
            for (float distort : {0.0f, 0.3f, 0.8f})
            {
                Params p;
                p.oscFreqHz = 90;
                p.oscWave = 0.6f;
                p.oscDecayMs = p.noiseDecayMs = 3000;
                p.noiseFiltFreq = 1500;
                p.noiseQ = 3;
                p.eqFreq = 400;
                p.eqGainDb = 15;
                p.mix = 0.65f;
                p.pan = 0.2f;
                p.distort = distort;
                p.velNoise = p.velOsc = 1;
                p.noiseStereo = width == 1;
                Samples out[2][2];
                for (int moved : {0, 1})
                {
                    Params q = p;
                    DrumVoice voice;
                    voice.prepare(44100);
                    voice.setParams(q);
                    voice.noteOn(60, 0.6f);
                    for (auto& side : out[moved]) side.assign(8192, 0.0f);
                    for (int i = 0; i < 8192; i += 64)
                    {
                        if (moved && i >= 1024 && i < 3072) q.*move.value += (i & 64) ? move.by : -move.by;
                        if ((width == 2 && i == 2048) || (width == 3 && i == 6016)) q.noiseStereo = true;
                        voice.setParams(q);
                        voice.process(out[moved][0].data() + i, out[moved][1].data() + i, 64);
                    }
                }
                for (int side : {0, 1})
                    check(difference(out[0][side], out[1][side]) < 2e-3, move.name, difference(out[0][side], out[1][side]));
            }
}

void hitAfterMove()
{
    // Whatever glided when the next hit comes, that hit sounds as if nothing had.
    struct Move { const char* name; float Params::*value; float from; };
    for (const Move& move : {Move{"hit after waveform", &Params::oscWave, 0.1f}, Move{"hit after EQ frequency", &Params::eqFreq, 4000.0f},
                             Move{"hit after EQ gain", &Params::eqGainDb, -20.0f}, Move{"hit after distortion", &Params::distort, 0.0f},
                             Move{"hit after mix", &Params::mix, 0.6f}, Move{"hit after pan", &Params::pan, -1.0f},
                             Move{"hit after level", &Params::levelDb, -30.0f}})
        for (int moved : {64, 2048 - 64, 2048 - 32, 2048}) // settled, on its way, its first tick, and with the hit
        {
            Params p;
            p.oscWave = 1.3f;
            p.oscDecayMs = 3000;
            p.eqFreq = 300;
            p.eqGainDb = 12;
            p.mix = 0;
            p.distort = 0.4f;
            Samples out[2][2];
            for (int moves : {0, 1})
            {
                Params q = p;
                if (moves) q.*move.value = move.from;
                DrumVoice voice;
                voice.prepare(44100);
                voice.setParams(q);
                voice.noteOn(60, 1);
                float l[64], r[64];
                for (int i = 0; i < 2048; i += 32)
                {
                    if (i == moved) voice.setParams(p);
                    voice.process(l, r, 32);
                }
                if (moved == 2048) voice.setParams(p);
                voice.noteOn(60, 1);
                for (int i = 0; i < 4096; i += 64)
                {
                    voice.process(l, r, 64);
                    out[moves][0].insert(out[moves][0].end(), l, l + 64);
                    out[moves][1].insert(out[moves][1].end(), r, r + 64);
                }
            }
            check(out[0][0] == out[1][0] && out[0][1] == out[1][1], move.name, difference(out[0][0], out[1][0]));
        }
}

void modulationLimit()
{
    // Sine and Random reach 48 st. A hit with more on the control starts there and does not slide down to it.
    for (int shape : {1, 2})
        for (float sign : {-1.0f, 1.0f})
        {
            Params p;
            p.mix = 0;
            p.oscFreqHz = 440;
            p.pitchModShape = shape;
            p.pitchModRate = 9;
            p.pitchModAmt = 48 * sign;
            DrumVoice limit, beyond;
            limit.prepare(44100);
            beyond.prepare(44100);
            const auto x = hit(limit, p, 4096);
            p.pitchModAmt = 96 * sign;
            check(difference(x, hit(beyond, p, 4096)) == 0, "modulation starts at its limit", shape);
        }
}

void brokenVelocity()
{
    // Not a number counts as zero, and anything else is limited to 0..1.
    const auto play = [](float velocity) {
        DrumVoice voice;
        voice.prepare(44100);
        Params p;
        p.velOsc = p.velNoise = p.velMod = 0.5f;
        p.pitchModAmt = 24;
        voice.setParams(p);
        voice.noteOn(60, velocity);
        Samples left(4096), right(4096);
        voice.process(left.data(), right.data(), 4096);
        return left;
    };
    for (float velocity : {NAN, -INFINITY, -1.0f})
        check(difference(play(velocity), play(0)) == 0, "a broken velocity counts as zero", velocity);
    check(difference(play(INFINITY), play(1)) == 0, "an endless velocity counts as full", 1);
}

#if defined(__arm__) && defined(__ARM_NEON)
void oscillatorPaths()
{
    // A short, normal-range signal is unaffected by flushing subnormals.
    // Compare the scalar and NEON kernels across a sweep and phase wraps.
    uint32_t saved;
    __asm__ volatile ("vmrs %0, fpscr" : "=r" (saved));
    for (float wave : {0.0f, 0.57f, 1.0f, 1.6f, 2.0f})
    {
        Params p;
        p.mix = 0;
        p.oscWave = wave;
        p.oscFreqHz = 440;
        p.pitchModAmt = 66;
        p.pitchModRate = 140;
        const auto render = [&](uint32_t mode, int block) {
            __asm__ volatile ("vmsr fpscr, %0" :: "r" (mode) : "memory");
            DrumVoice v;
            v.prepare(44100);
            return hit(v, p, 8193, block);
        };
        const auto scalar = render(0, 37);
        const auto vector = render(1u << 24, 64);
        check(difference(scalar, vector) == 0 && std::memcmp(scalar.data(), vector.data(),
              scalar.size() * sizeof(float)) == 0, "oscillator vector sweep matches scalar", wave);
    }
    __asm__ volatile ("vmsr fpscr, %0" :: "r" (saved) : "memory");
}
#endif

void stereoSplits()
{
    // A one-frame span always takes the scalar path. Exercise both ARM paths,
    // including a non-nearest mode where the vector mixer must be bypassed.
#if defined(__arm__) && defined(__ARM_NEON)
    uint32_t saved;
    __asm__ volatile ("vmrs %0, fpscr" : "=r" (saved));
    for (uint32_t mode : {0u, 1u << 24, (1u << 24) | (1u << 22)})
    {
        __asm__ volatile ("vmsr fpscr, %0" :: "r" (mode) : "memory");
#endif
        panLaw();
        const auto reference = sequence(1);
        for (int block : {3, 7, 37, 64})
        {
            const auto stereo = sequence(block);
            const double error = difference(stereo, reference);
            check(error == 0 && std::memcmp(stereo.data(), reference.data(), stereo.size() * sizeof(float)) == 0,
                  "stereo vs single-frame render", error);
        }
#if defined(__arm__) && defined(__ARM_NEON)
    }
    __asm__ volatile ("vmsr fpscr, %0" :: "r" (saved) : "memory");
#endif
}
// Compare pitch and transient shape against continuous sine modulation.
// A single fitted gain isolates tuning and shape from level compensation.
void secondOscillator()
{
    constexpr double rate = 44100, tau = 6.283185307179586;
    constexpr int n = 4096;
    auto render = [&](float hz, float mix, float fm, int block) {
        DrumVoice voice;
        voice.prepare(rate);
        Params p;
        p.oscFreqHz = hz;
        p.oscDecayMs = 1000;
        p.mix = 0;
        voice.setParams(p);
        voice.noteOn(60,1);
        fonic::Settings a;
        a[fonic::Second] = mix;
        a[fonic::FM] = fm;
        voice.startStrike(a);
        Samples l(n),r(n);
        for (int i=0; i<n; i+=block)
            voice.process(l.data()+i,r.data()+i,std::min(n-i,block));
        return l;
    };
    for (bool fm : {false,true})
    {
        const auto audio = render(220,fm ? 0 : 100,fm ? 75 : 0,64);
        double aa = 0, ab = 0, bb = 0;
        for (int i=0; i<n; ++i)
        {
            double average = 0;
            for (int j=0; j<64; ++j)
            {
                const double t = (i+(j+0.5)/64.0)*220/rate;
                const double delta = (std::cos(tau/8) - std::cos(tau*(0.125+2*t))) * 0.75/(2*tau);
                average += std::sin(tau*(0.125+(fm ? t+delta : 2*t)));
            }
            const double ref = average/64 * std::exp(-std::log(1000.)*i/rate);
            aa += audio[i]*audio[i]; ab += audio[i]*ref; bb += ref*ref;
        }
        const double error = std::sqrt(std::max(0.,1-ab*ab/(aa*bb)));
        check(ab > 0 && error < 0.012, fm ? "FM vs 64x reference" : "ratio vs 64x reference",error);
    }
    const auto dry = render(13000,0,0,64);
    check(dry == render(13000,0,100,64),"ultrasonic modulator suppressed",0);
    const auto both = render(313,55,83,64);
    check(both == render(313,55,83,1),"second source split invariance",0);
}

} // namespace

int main()
{
    secondOscillator();
    linearNoise();
    envelopeTiming();
    repeatability();
    pitchTail();
    liveTuning();
    livePitchDepth();
    randomPitchTail();
    bassEq();
    liveEqThreshold();
    liveDistortionBypass();
    filterTransitions();
    noteRatios();
    mixReveal();
    bandLimits();
    liveLevel();
    stereoChanges();
    sineCrossings();
    balanceEndpoints();
    panAutomation();
    liveJumps();
    glidingChain();
    hitAfterMove();
    modulationLimit();
    brokenVelocity();
#if defined(__arm__) && defined(__ARM_NEON)
    oscillatorPaths();
#endif
    stereoSplits();
    return failures ? 1 : 0;
}
