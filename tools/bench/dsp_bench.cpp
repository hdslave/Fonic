// A/B + timing harness: tools/bench/baseline/DrumVoice.h (pre-optimization) vs Source/DrumVoice.h.
// Build/run: tools/bench/run_bench.bat
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>
#include <cstring>
#include <cstdlib>

namespace base { // pre-optimization reference
#include "baseline/DrumVoice.h"
}
namespace ref { // pre-optimization engine with a double-precision oscillator phase
#include "baseline/DrumVoice_dphase.h"
}
namespace cur {
#include "../../Source/DrumVoice.h"
}

bool gMove = true;
namespace
{
struct Rng
{
    uint64_t s;
    float f() { s ^= s << 13; s ^= s >> 7; s ^= s << 17; return (float) ((s >> 40) & 0xffffff) / 16777216.0f; }
    float range (float a, float b) { return a + (b - a) * f(); }
    float logRange (float a, float b) { return a * std::pow (b / a, f()); }
    int   pick (int n) { return (int) (f() * n) % n; }
};

template <class P> void randomPatch (P& p, Rng& r)
{
    p.oscWave = r.f() < 0.5f ? (float) r.pick (3) : r.range (0, 2);
    p.oscFreqHz = r.logRange (20, 12000);
    p.pitchModShape = r.pick (3);
    const float lim = p.pitchModShape == 0 ? 96.0f : 48.0f;
    p.pitchModAmt = r.f() < 0.2f ? 0.0f : r.range (-lim, lim);
    p.pitchModRate = p.pitchModShape == 1 ? r.range (0.1f, 400.0f) : r.logRange (1, 4000);
    p.oscAttackMs = r.f() < 0.6f ? 0.0f : r.logRange (1, 300);
    p.oscDecayMs = r.logRange (10, 3000);
    p.noiseFiltMode = r.f() < 0.5f ? (float) r.pick (3) : r.range (0, 2);
    p.noiseFiltFreq = r.logRange (40, 20000);
    p.noiseQ = r.logRange (0.1f, 200);
    p.noiseEnvShape = r.pick (3);
    p.noiseAttackMs = r.f() < 0.5f ? 0.0f : r.logRange (1, 200);
    p.noiseDecayMs = r.logRange (10, 2000);
    p.noiseStereo = r.f() < 0.5f;
    p.mix = r.f();
    p.distort = r.f() < 0.5f ? 0.0f : r.f();
    p.eqFreq = r.logRange (30, 15000);
    p.eqGainDb = r.f() < 0.4f ? 0.0f : r.range (-30, 30);
    p.levelDb = r.range (-12, 3);
    p.pan = r.range (-1, 1);
    p.velOsc = r.range (0, 2);
    p.velNoise = r.range (0, 2);
    p.velMod = r.range (0, 2);
}

template <class V, class P> std::vector<float> render (const P& p0, const P& p1, double sr, int totalSamples, int block)
{
    V v;
    v.prepare (sr);
    v.setParams (p0);
    std::vector<float> out ((size_t) totalSamples * 2);
    std::vector<float> l ((size_t) block), r ((size_t) block);
    for (int pos = 0; pos < totalSamples; pos += block)
    {
        const int n = std::min (block, totalSamples - pos);
        if (pos == 0) v.noteOn (60, 0.9f);
        if (pos <= totalSamples / 2 && pos + n > totalSamples / 2) { v.setParams (p1); v.noteOn (64, 0.5f); }
        else if (gMove && pos == totalSamples / 3) v.setParams (p1); // knob move while sounding
        v.process (l.data(), r.data(), n);
        for (int i = 0; i < n; ++i) { out[(size_t) (pos + i) * 2] = l[(size_t) i]; out[(size_t) (pos + i) * 2 + 1] = r[(size_t) i]; }
    }
    return out;
}

static double snrDb (const std::vector<float>& ref, const std::vector<float>& x, bool& finite)
{
    double sig = 1e-30, err = 1e-30;
    for (size_t k = 0; k < ref.size(); ++k)
    {
        if (! std::isfinite (x[k])) finite = false;
        sig += (double) ref[k] * ref[k]; const double d = (double) ref[k] - x[k]; err += d * d;
    }
    return 10.0 * std::log10 (sig / err);
}

// Reference = the pre-optimization engine with a double-precision oscillator phase (baseline/DrumVoice_dphase.h).
// The old float phase accumulator itself drifts up to ~0.16 cent at low pitches, which would swamp the comparison.
void abTest (int patches, double sr)
{
    Rng rng { 0x9e3779b97f4a7c15ull };
    double worstNew = 1e9, sumNew = 0, worstOld = 1e9, sumOld = 0; int worstIdx = -1, bad = 0;
    for (int i = 0; i < patches; ++i)
    {
        base::DrumVoice::Params b0, b1; randomPatch (b0, rng); randomPatch (b1, rng); if (gMove) b1.noiseStereo = b0.noiseStereo; // a mono/stereo toggle mid-note is excluded (see DrumVoice mono path)
        cur::DrumVoice::Params c0, c1; ref::DrumVoice::Params r0, r1;
        std::memcpy (&c0, &b0, sizeof c0); std::memcpy (&c1, &b1, sizeof c1);
        std::memcpy (&r0, &b0, sizeof r0); std::memcpy (&r1, &b1, sizeof r1);
        static_assert (sizeof (b0) == sizeof (c0) && sizeof (b0) == sizeof (r0), "params layout");
        const int total = (int) (sr * 1.5);
        const auto rr = render<ref::DrumVoice> (r0, r1, sr, total, 64);
        const auto a = render<base::DrumVoice> (b0, b1, sr, total, 64);
        const auto c = render<cur::DrumVoice> (c0, c1, sr, total, 64);
        bool finite = true, f2 = true;
        const double snrOld = snrDb (rr, a, f2), snrNew = snrDb (rr, c, finite);
        sumNew += std::min (snrNew, 200.0); sumOld += std::min (snrOld, 200.0);
        worstOld = std::min (worstOld, snrOld);
        if (snrNew < worstNew) { worstNew = snrNew; worstIdx = i; }
        if (snrNew < 60.0 || ! finite) { ++bad; std::printf ("  patch %d: new SNR %.1f dB (old %.1f)%s (osc %.2f shape %d noise %d mod %d)\n", i, snrNew, snrOld, finite ? "" : " NONFINITE", b0.oscWave, b0.pitchModShape, b0.noiseEnvShape, (int) b0.noiseFiltMode); }
    }
    std::printf ("A/B vs double-phase reference, %d random patches @%.0f Hz:\n  new engine: mean SNR %.1f dB, worst %.1f dB (patch %d), %d below 60 dB\n  old engine: mean SNR %.1f dB, worst %.1f dB\n",
                 patches, sr, sumNew / patches, worstNew, worstIdx, bad, sumOld / patches, worstOld);
}

template <class V, class P> double timeIt (const P& p, double sr, int reps, bool idle)
{
    V v; v.prepare (sr); v.setParams (p);
    std::vector<float> l (64), r (64);
    volatile float sink = 0;
    const int blocksPerHit = (int) (sr * 1.5 / 64);
    const auto t0 = std::chrono::steady_clock::now();
    long long samples = 0;
    for (int h = 0; h < reps; ++h)
    {
        if (! idle) v.noteOn (60, 1.0f);
        for (int b = 0; b < blocksPerHit; ++b) { v.process (l.data(), r.data(), 64); sink = sink + l[0] + r[63]; samples += 64; }
    }
    const double ns = std::chrono::duration<double, std::nano> (std::chrono::steady_clock::now() - t0).count();
    return ns / (double) samples;
}

template <class P> P scenario (int id)
{
    P p; p.oscDecayMs = 1400; p.noiseDecayMs = 1400; p.mix = 0.5f; p.oscFreqHz = 220;
    switch (id)
    {
        case 0: p.oscWave = 0; p.mix = 0; break;                                   // sine kick
        case 1: p.oscWave = 0; p.pitchModAmt = 48; p.mix = 0.3f; break;           // sine + pitch sweep + noise
        case 2: p.oscWave = 1; p.noiseFiltMode = 1; p.noiseQ = 4; p.distort = 0.6f; p.eqGainDb = 8; break; // tri
        case 3: p.oscWave = 2; p.noiseStereo = true; p.distort = 0.7f; p.eqGainDb = -12; p.noiseFiltMode = 2; break; // saw, stereo
        case 4: p.oscWave = 0.5f; p.pitchModShape = 2; p.pitchModAmt = 24; p.pitchModRate = 50; p.noiseFiltMode = 0.5f; p.noiseStereo = true; p.distort = 0.3f; p.eqGainDb = 6; break; // worst-ish
    }
    return p;
}
}

void debugPatch (int idx, double sr)
{
    Rng rng { 0x9e3779b97f4a7c15ull };
    base::DrumVoice::Params b0, b1;
    for (int i = 0; i <= idx; ++i) { randomPatch (b0, rng); randomPatch (b1, rng); }
    cur::DrumVoice::Params c0, c1; std::memcpy (&c0, &b0, sizeof c0); std::memcpy (&c1, &b1, sizeof c1);
    const int total = (int) (sr * 1.5);
    const auto a = render<base::DrumVoice> (b0, b1, sr, total, 64), c = render<cur::DrumVoice> (c0, c1, sr, total, 64);
    std::printf ("p0: wave %.2f f %.1f shape %d amt %.1f rate %.1f atk %.1f dec %.1f | nmode %.2f nf %.1f q %.2f env %d natk %.1f ndec %.1f st %d | mix %.2f dist %.2f eq %.0f/%.1f lvl %.1f\n",
        b0.oscWave, b0.oscFreqHz, b0.pitchModShape, b0.pitchModAmt, b0.pitchModRate, b0.oscAttackMs, b0.oscDecayMs, b0.noiseFiltMode, b0.noiseFiltFreq, b0.noiseQ, b0.noiseEnvShape, b0.noiseAttackMs, b0.noiseDecayMs, (int) b0.noiseStereo, b0.mix, b0.distort, b0.eqFreq, b0.eqGainDb, b0.levelDb);
    std::printf ("p1: wave %.2f f %.1f shape %d amt %.1f rate %.1f atk %.1f dec %.1f | nmode %.2f nf %.1f q %.2f env %d natk %.1f ndec %.1f st %d | mix %.2f dist %.2f eq %.0f/%.1f lvl %.1f vel %.2f %.2f %.2f\n",
        b1.oscWave, b1.oscFreqHz, b1.pitchModShape, b1.pitchModAmt, b1.pitchModRate, b1.oscAttackMs, b1.oscDecayMs, b1.noiseFiltMode, b1.noiseFiltFreq, b1.noiseQ, b1.noiseEnvShape, b1.noiseAttackMs, b1.noiseDecayMs, (int) b1.noiseStereo, b1.mix, b1.distort, b1.eqFreq, b1.eqGainDb, b1.levelDb, b1.velOsc, b1.velNoise, b1.velMod);
    for (int w = 0; w < total; w += (int) (sr * 0.05))
    {
        double sig = 1e-30, err = 1e-30;
        for (int k = w * 2; k < std::min (total, w + (int) (sr * 0.05)) * 2; ++k) { sig += (double) a[(size_t) k] * a[(size_t) k]; const double d = (double) a[(size_t) k] - c[(size_t) k]; err += d * d; }
        std::printf ("  t=%4d ms  rms %.5f  err %.5f  SNR %.1f\n", (int) (w * 1000 / sr), std::sqrt (sig / (sr * 0.1)), std::sqrt (err / (sr * 0.1)), 10 * std::log10 (sig / err));
    }
}

template <class V, class P> double measuredHz (double f, double sr)
{
    P p; p.oscWave = 0; p.mix = 0; p.oscFreqHz = (float) f; p.oscDecayMs = 10000; p.oscAttackMs = 0; p.levelDb = 0;
    V v; v.prepare (sr); v.setParams (p); v.noteOn (60, 1.0f);
    const int total = (int) (sr * 3.0);
    std::vector<float> l ((size_t) total), r ((size_t) total);
    v.process (l.data(), r.data(), total);
    // zero-crossing based frequency over the whole render (rising crossings, linear interpolation)
    double first = -1, last = -1; int n = 0;
    for (int i = 1; i < total; ++i)
        if (l[(size_t) i - 1] < 0.0f && l[(size_t) i] >= 0.0f)
        {
            const double t = (i - 1) + (double) (-l[(size_t) i - 1]) / ((double) l[(size_t) i] - l[(size_t) i - 1]);
            if (first < 0) first = t; last = t; ++n;
        }
    return (n - 1) * sr / (last - first);
}

void freqAccuracy (double sr)
{
    std::printf ("measured sine frequency over 3 s (sr %.0f):\n", sr);
    for (double f : { 41.2, 59.9, 110.0, 440.0, 3000.0 })
    {
        const double hb = measuredHz<base::DrumVoice, base::DrumVoice::Params> (f, sr);
        const double hc = measuredHz<cur::DrumVoice, cur::DrumVoice::Params> (f, sr);
        std::printf ("  target %8.2f Hz  base %10.4f (%+.3f cent)  new %10.4f (%+.3f cent)\n", f, hb, 1200 * std::log2 (hb / f), hc, 1200 * std::log2 (hc / f));
    }
}

int main (int argc, char** argv)
{
    if (argc > 1 && ! std::strcmp (argv[1], "freq")) { freqAccuracy (44100.0); return 0; }
    if (argc > 2 && ! std::strcmp (argv[1], "dbg")) { debugPatch (std::atoi (argv[2]), argc > 3 ? std::atof (argv[3]) : 44100.0); return 0; }
    const int patches = argc > 1 ? std::atoi (argv[1]) : 300;
    gMove = argc <= 2;
    abTest (patches, 44100.0);
    abTest (patches / 3, 48000.0);

    std::printf ("\nns per sample (lower is better), 44.1 kHz, 64-frame blocks, voice sounding for 1.5 s\n");
    static const char* names[] = { "sine kick", "sine+sweep+noise", "tri+bp noise+dist+eq", "saw+stereo noise+dist+eq", "morph+random mod+stereo" };
    for (int s = 0; s < 5; ++s)
    {
        const auto pb = scenario<base::DrumVoice::Params> (s);
        cur::DrumVoice::Params pc; std::memcpy (&pc, &pb, sizeof pc);
        double tb = 1e9, tc = 1e9;
        for (int k = 0; k < 5; ++k) { tb = std::min (tb, timeIt<base::DrumVoice> (pb, 44100, 20, false)); tc = std::min (tc, timeIt<cur::DrumVoice> (pc, 44100, 20, false)); }
        std::printf ("  %-28s base %7.1f  new %7.1f  speedup %.2fx   (64-frame block: %.1f us -> %.1f us of 1451 us)\n", names[s], tb, tc, tb / tc, tb * 64 / 1000, tc * 64 / 1000);
    }
    {
        const auto pb = scenario<base::DrumVoice::Params> (3);
        cur::DrumVoice::Params pc; std::memcpy (&pc, &pb, sizeof pc);
        const double tb = timeIt<base::DrumVoice> (pb, 44100, 20, true), tc = timeIt<cur::DrumVoice> (pc, 44100, 20, true);
        std::printf ("  %-28s base %7.1f  new %7.1f\n", "idle (no note playing)", tb, tc);
    }
    return 0;
}
