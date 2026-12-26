#pragma once

// One-voice drum synth following the Microtonic voice architecture:
// oscillator (3 waveforms, pitch-mod section, exponential attack/decay),
// noise (LP/BP/HP filter, shaped envelope, optional independent stereo noise),
// osc/noise mix -> proprietary-style distortion -> EQ -> level/pan.
// Plain C++ with no framework dependencies, so the SP-16 CLAP port can use it as-is.

#include "AdvancedControls.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#if defined(__arm__) && defined(__ARM_NEON)
#include <arm_neon.h>
#endif

class DrumVoice
{
public:
    struct Params
    {
        // oscillator
        float oscWave       = 0.0f;    // morph: 0 = sine, 1 = triangle, 2 = saw
        float oscFreqHz     = 100.0f;  // 20..20000, MIDI note transposes it
        int   pitchModShape = 0;       // 0 = decaying sweep, 1 = sine, 2 = filtered noise
        float pitchModAmt   = 0.0f;    // semitones: +/-96 decay, +/-48 sine/noise
        float pitchModRate  = 353.33f; // decay: ms (0 = infinite), sine: Hz, noise: Hz
        float oscAttackMs   = 0.0f;
        float oscDecayMs    = 316.23f;

        // noise
        float noiseFiltMode  = 0.0f;   // morph: 0 = lp, 1 = bp, 2 = hp
        float noiseFiltFreq  = 20000.0f;
        float noiseQ         = 0.70710683f; // 0.1..10000
        int   noiseEnvShape  = 0;      // 0 = exponential, 1 = linear, 2 = modulated clap
        float noiseAttackMs  = 0.0f;
        float noiseDecayMs   = 316.23f;
        bool  noiseStereo    = false;

        // mix / output
        float mix       = 0.5f;        // 0 = osc only, 1 = noise only
        float distort   = 0.0f;        // 0..1
        float eqFreq    = 632.46f;
        float eqGainDb  = 0.0f;        // -40..+40
        float levelDb   = 0.0f;        // -60..+10
        float pan       = 0.0f;        // -1..1

        // velocity routing: 0..2, where 1 = 100% and 2 = 200%
        float velOsc   = 0.0f;
        float velNoise = 0.0f;
        float velMod   = 0.0f;
    };

    void prepare (double sampleRate)
    {
        sr = sampleRate > 1000.0 ? sampleRate : 44100.0;
        // Clap bursts fall at 0.95 dB/ms independently of retrigger spacing.
        automaticFall = (float) std::pow (std::pow (10.0, -0.95 / 20.0), 1000.0 / sr);
        stereoRamp = (int) std::ceil (0.0015 * sr);
        invStereoRamp = 1.0f / (float) stereoRamp;
        smoothCoef = 1.0f - (float) std::exp (-1.0 / (0.005 * sr));
        smoothCoefBlock = 1.0f - (float) std::pow (1.0 - (double) smoothCoef, (double) controlBlockSize);
        // Only the last 4% of the usable band fades. Above Nyquist, keep
        // phase running without folding the fundamental back into the mix.
        maxOscFreq = (float) sr * 64.0f;
        fadeStart = (float) sr * 0.48f;
        fadeDenom = (float) sr * 0.5f - fadeStart; // fully silent at Nyquist
        invSrOversample = (float) (1.0 / (sr * 8.0));
        invSrOversampleD = 1.0 / (sr * 8.0);
        noiseLevelComp = (float) std::sqrt (sr / 44100.0); // constant noise spectral density; 44.1 kHz is Microtonic's reference
        reset();
    }

    // Same bounded polynomial as the oscillator. Used on control-rate
    // targets only, never to re-map a stored legacy dial.
    static float ratioForOctaves (float x) { return fastExp2 (x); }
    static float octavesForRatio (float x) { return fastLog2 (x); }

    void setParams (const Params& p)
    {
        updateParams ([&p](Params& target) { target = p; });
    }

    // Let a host map its controls directly into the voice. Refresh
    // derived targets once, after all the mapped values are in place.
    template <typename Map>
    void updateParams (Map map)
    {
        map (params);
        panOnly = false;
        liveEdit = edited = true;
        modAmtTarget = effectiveModAmount();
    }

    // The host can change pan independently without remapping the patch.
    void setCutoff (float hz)
    {
        if (params.noiseFiltFreq == hz) return;
        params.noiseFiltFreq = hz;
        panOnly = false;
        liveEdit = edited = true;
    }

    void setPan (float pan)
    {
        if (! liveEdit) panOnly = true;
        params.pan = pan;
        liveEdit = edited = true;
    }

    // Measurement/fitting hook: deterministic noise offsets emulate successive hits.
    void setNoiseSeeds (uint32_t left, uint32_t right, uint32_t modulation)
    {
        noiseStateL = left != 0u ? left : 1u;
        noiseStateR = right != 0u ? right : 1u;
        modNoiseState = modulation != 0u ? modulation : 1u;
    }

    void noteOn (int noteNumber, float velocity)
    {
        noteTranspose = noteNumber == 60 ? 1.0f : transposeRatio (noteNumber);
        // A hit restarts the tick grid, but identical control targets can reuse
        // the previous design. reset() invalidates it on sample-rate changes.
        ctlPhase = 0;
        liveEdit = false; // noteOn snaps the controls to their targets
        firstTick = true;

        stereoWidth = params.noiseStereo ? stereoRamp : 0;
        oscPhase = 0.125f;
        secondOn = false;
        attackLeft = sweepLeft = 0;
        modEnv = 1.0f;
        modLfoS = 1.0f; // sine modulation starts at maximum excursion
        modLfoC = 0.0f;

        if (pitchMode() == 2 && effectiveModRate() <= 0.0f)
            randomModState = nextNoise (modNoiseState);

        startExpEnv (oscEnv, attackSamples (params.oscAttackMs), decaySamples (params.oscDecayMs));
        burstDecayCoef = automaticFall;
        startNoiseEnv();

        // All three velocity routes use the same distance from full scale.
        // Round the scaled velocity before subtraction on FMA targets.
        // A velocity that is not a number counts as zero.
        const float scaled = (velocity > 0.0f ? (velocity < 1.0f ? velocity : 1.0f) : 0.0f) * 127.0f;
        const float inverse = (127.0f - scaled) / 63.0f;
        oscVelGain = velocityGain (inverse, params.velOsc);
        noiseVelGain = params.velOsc == params.velNoise ? oscVelGain : velocityGain (inverse, params.velNoise);
        const float modBase = velocityBase (inverse, params.velMod);
        modVelGain = modBase == 1.0f ? 1.0f : std::pow (modBase, 2.1f);

        // Noise source and filter state persist across hits, but advance only while
        // the voice renders; silent gaps freeze them. EQ state is not part of that memory.
        for (int ch = 0; ch < 2; ++ch)
            eqZ1[ch] = eqZ2[ch] = 0.0f;

        // a new hit uses the current parameter values immediately; smoothing is
        // only for continuous knob movements while the voice is already sounding
        sFreq = params.oscFreqHz;
        sWave = params.oscWave;
        sFiltMode = params.noiseFiltMode;
        sModAmt = effectiveModAmount();
        sModRate = effectiveModRate();
        sCutoff = params.noiseFiltFreq;
        sQ = params.noiseQ;
        sMix = params.mix;
        sDist = params.distort;
        sEqFreq = params.eqFreq;
        sEqGain = params.eqGainDb;
        sLevel = params.levelDb;
        sPan = params.pan;
        active = true;
    }

    // Called only after an extended trigger. The last burst starts the normal tail.
    void startStrike (const fonic::Settings& a)
    {
        using namespace fonic;
        oscPhase = a[Phase] * (1.0 / 360.0);
        if (a[Jitter]) oscPhase += nextNoise (phaseSeed) * (0.005 * a[Jitter]);
        oscPhase -= std::floor (oscPhase);
        updateSecond (a, true);
        if (a[Sweep])
        {
            sweepLeft = attackSamples (a[SweepTime]);
            sweepScale = 1.f / std::max (1, sweepLeft);
            sweepDepth = a[Sweep] * (1.f / 12.f);
        }
        if (a[Click] || a[Punch])
        {
            attackLeft = attackSamples (a[Length]);
            attackScale = 1.f / std::max (1, attackLeft - 1);
            impulse = 0;
            brightness = 1.f - std::exp (-twoPi * a[Tone] / (float) sr);
            tickGain = a[Click] * 0.003f;
            punchGain = a[Punch] * 0.01f;
        }
        if (noiseEnv.shape == 2 && a[Bursts] > 0)
        {
            clap = {};
            clap.period = std::max (1.0, sr * 0.001 * a[Spacing]);
            noiseEnv.attackSamples = (int) ((a[Bursts]-1)*clap.period + 0.5);
            burstDecayCoef = dbToGain (-a[Fall] * (float) (1000.0 / sr));
        }
    }

    void updateSecond (const fonic::Settings& a, bool strike = false)
    {
        using namespace fonic;
        const float mix = a[Second]*0.01f;
        const float fm = a[FM]*0.01f;
        if (!secondOn && !mix && !fm) return;
        const float ratio = a[Ratio] * fastExp2 (a[Fine] / 1200.f);
        if (strike || !secondOn)
        {
            phase2 = oscPhase;
            secondMix = strike ? mix : 0;
            secondFM = strike ? fm : 0;
            secondRatio = ratio;
            secondRamp = 0;
            secondOn = true;
        }
        else if (targetMix == mix && targetRatio == ratio && targetFM == fm) return;
        targetFM = fm;
        targetMix = mix;
        targetRatio = ratio;
        if (!strike)
        {
            secondRamp = 32;
            fmStep = (fm - secondFM) * (1.f/32);
            mixStep = (mix - secondMix) * (1.f/32);
            ratioStep = (ratio - secondRatio) * (1.f/32);
        }
    }

    // Only read on the audio thread, immediately after a trigger.
    const Params& hitTargets() const { return params; }

    void noteOff() {} // one-shot drum voice: envelopes ignore note-off, like Microtonic

    bool isActive() const { return active; }

    // Return the number of frames through the end of the hit. The host
    // can then timestamp NOTE_END independently of control-event splits.
    int process (float* outL, float* outR, int numSamples)
    {
        if (! active) // idle voice costs a memset; noteOn re-snaps every smoothed control and restarts the tick grid
        {
            std::fill (outL, outL + numSamples, 0.0f);
            std::fill (outR, outR + numSamples, 0.0f);
            ctlPhase = 0;
            return 0;
        }

        // Control ticks of controlBlockSize samples, anchored at noteOn. Everything control-rate
        // (smoothing, coefficient design) advances only on ticks, so the rendered audio depends
        // on the sample position in the hit, never on how the host split its blocks. The tick
        // grid is the same one the old 32-sample control blocks fell on for 64-frame hosts.

        // A trigger snaps all controls, including stereo width. Until
        // the first edit, a short host block needs only one render span.
        if (! liveEdit && numSamples > 0 && numSamples <= renderCapacity)
        {
            if (firstTick)
            {
                prepareControlBlock();
                firstTick = false;
            }
            const int rendered = renderBlock (outL, outR, numSamples);
            ctlPhase = active ? (ctlPhase + numSamples) & (controlBlockSize - 1) : 0;
            return rendered;
        }
        // Pan alone leaves the level and stereo width at their
        // note-on values. Keep the same tick grid for the next edit.
        if (liveEdit && panOnly && ! firstTick)
            return processSpans<true> (outL, outR, numSamples);
        return processSpans<false> (outL, outR, numSamples);
    }

    float getTailSeconds (const fonic::Settings* strike = nullptr) const
    {
        const double osc = params.oscAttackMs + params.oscDecayMs * tailRatio;
        const bool manual = strike && params.noiseEnvShape == 2 && (*strike)[fonic::Bursts] > 0;
        const double intro = manual ? ((*strike)[fonic::Bursts]-1)*(*strike)[fonic::Spacing] : params.noiseAttackMs;
        const double noise = intro + params.noiseDecayMs *
                             (params.noiseEnvShape == 1 ? 1.0 : tailRatio);
        return (float) (std::max (osc, noise) * 0.001 + 0.1);
    }

    void reset()
    {
        secondOn = false;
        attackLeft = sweepLeft = 0;
        phaseSeed = 0x51ed270bu;
        clickSeed = 0xc12c3021u;
        active = false;
        controlKeyValid = false;
        step.freq = compCacheF = -1.0f;
        ctlPhase = 0;
        oscEnv = {};
        noiseExpEnv = {};
        noiseEnv = {};
        clap = {};
        oscPhase = 0.0f;
        modEnv = 0.0f;
        modLfoS = 1.0f;
        modLfoC = 0.0f;
        randomModState = 0.0f;
        modNoiseState = 0x12345678u;
        mfZ1 = mfZ2 = 0.0f;
        resetFilterStates();
        noiseStateL = 22222u;
        noiseStateR = 0x6d2b79f5u;

        sFreq = params.oscFreqHz;
        sWave = params.oscWave;
        sFiltMode = params.noiseFiltMode;
        sModAmt = effectiveModAmount();
        sModRate = effectiveModRate();
        sCutoff = params.noiseFiltFreq;
        sQ = params.noiseQ;
        sMix = params.mix;
        sDist = params.distort;
        sEqFreq = params.eqFreq;
        sEqGain = params.eqGainDb;
        sLevel = params.levelDb;
        sPan = params.pan;
    }

    // Debug self-check: render after a trigger, output must be finite, audible and decaying.
    static bool selfTest()
    {
        for (int wave = 0; wave < 3; ++wave)
        {
            DrumVoice v;
            v.prepare (44100.0);
            Params p;
            p.oscWave = wave;
            p.mix = 0.5f;
            p.distort = 0.5f;
            p.eqGainDb = 6.0f;
            p.pitchModAmt = 24.0f;
            p.velOsc = p.velNoise = 1.0f;
            v.setParams (p);
            float warmL[256], warmR[256];
            v.process (warmL, warmR, 256);
            v.noteOn (48, 0.9f);

            float l[256], r[256];
            float peak = 0.0f, tail = 0.0f;
            for (int b = 0; b < 200; ++b)
            {
                v.process (l, r, 256);
                for (int i = 0; i < 256; ++i)
                {
                    if (! std::isfinite (l[i]) || ! std::isfinite (r[i])) return false;
                    const float a = std::fabs (l[i]);
                    if (b < 10 && a > peak) peak = a;
                    if (b >= 190 && a > tail) tail = a;
                }
            }
            if (peak < 0.05f || tail > peak * 0.5f) return false;
        }

        // Stereo noise must really be independent.
        {
            DrumVoice v;
            v.prepare (44100.0);
            Params p;
            p.mix = 1.0f;
            p.noiseStereo = true;
            p.noiseFiltFreq = 8000.0f;
            v.setParams (p);
            float warmL[64], warmR[64];
            v.process (warmL, warmR, 64);
            v.noteOn (60, 1.0f);
            float l[64], r[64];
            v.process (l, r, 64);
            bool different = false;
            for (int i = 0; i < 64; ++i)
                if (std::fabs (l[i] - r[i]) > 1e-5f) { different = true; break; }
            if (! different) return false;
        }

        // Clap envelope and very high filter Q must remain finite.
        {
            DrumVoice v;
            v.prepare (44100.0);
            Params p;
            p.mix = 1.0f;
            p.noiseEnvShape = 2;
            p.noiseAttackMs = 80.0f;
            p.noiseQ = 10000.0f;
            p.noiseFiltMode = 1;
            v.setParams (p);
            float warmL[128], warmR[128];
            v.process (warmL, warmR, 128);
            v.noteOn (60, 1.0f);
            float l[128], r[128];
            for (int b = 0; b < 20; ++b)
            {
                v.process (l, r, 128);
                for (int i = 0; i < 128; ++i)
                    if (! std::isfinite (l[i]) || ! std::isfinite (r[i])) return false;
            }
        }
        return true;
    }

private:
    static constexpr int controlBlockSize = 32;
    static_assert ((controlBlockSize & (controlBlockSize - 1)) == 0, "Control phase wraps with a mask");
    static constexpr int renderCapacity = 2 * controlBlockSize;
    static constexpr float kNoiseGain = 0.368f; // measured vs original stationary noise-only patch
    static constexpr double logRange = 6.907755278982137; // ln(1000) for a 60 dB ramp
    static constexpr float pi = 3.14159265358979323846f;
    static constexpr float twoPi = 2.0f * pi;

    // A 60 dB decay reaches the voice retirement threshold (5e-7)
    // after log(5e-7) / log(0.001) times the displayed decay.
    static constexpr double tailRatio = 2.1003433318879937;
    struct ExpEnv
    {
        double value = 0.0, attackCoef = 1.0, decayCoef = 1.0;
        int attackSamples = 0, decaySamples = 0; // cached coefficient inputs
        int attackLeft = 0, decayLeft = 0;
    };

    struct NoiseEnvState
    {
        int shape = 0;
        int sample = 0;
        int attackSamples = 0;
        int decaySamples = 0;
        float invAttack = 0.0f, invDecay = 0.0f;
        bool done = true;
    };

    struct ClapState
    {
        float burstValue = 0.0f;
        double period = 0.0;
        int next = 0, index = 0;
    };

    // One waveform: the weights of its shapes, its level and the curve its gain follows.
    struct Blend
    {
        float sine = 1.0f, tri = 0.0f, saw = 0.0f, norm = 0.303f;
        float primaryWeight = 1.0f, flatLimit = 999.0f;
        unsigned char primaryCurve = 0;
        bool single = true, edges = false;
    };

    enum class DriveMode : uint8_t { dry, light, strong };
    struct Shaper
    {
        float drive = 0.0f, correction = 1.0f;          // strong
        float gain = 1.0f, limit = 0.0f, bias = 0.0f;   // light
        DriveMode mode = DriveMode::dry;
    };

    static float transposeRatio (int key)
    {
        // The octave factor is an exact power of two. The twelve ratios
        // are 2^(n/12) rounded once to float, as in the original note-on.
        if (key < 0 || key > 127)
            return (float) std::pow (2.0, (key - 60.0) / 12.0);
        static constexpr float ratios[] = {
            1.0000000000f, 1.0594630944f, 1.1224620483f, 1.1892071150f,
            1.2599210499f, 1.3348398542f, 1.4142135624f, 1.4983070769f,
            1.5874010520f, 1.6817928305f, 1.7817974363f, 1.8877486254f
        };
        const unsigned midi = (unsigned) key;
        return ratios[midi % 12] * ((1u << (midi / 12)) * (1.0f / 32.0f));
    }

    static int jminLocal (int a, int b) { return a < b ? a : b; }
    static float clampLocal (float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }
    static float dbToGain (float db) { return fastExp2 (db * 0.16609640f); } // 10^(db/20) = 2^(db*log2(10)/20)

    // Interpolate 2^f at the seven Chebyshev extrema of [-0.5, 0.5].
    // The scalar and NEON paths must use the same polynomial.
    static constexpr float expC1 = 0.693147225f, expC2 = 0.240226511f, expC3 = 0.0555029731f;
    static constexpr float expC4 = 0.00961803078f, expC5 = 0.0013410001f, expC6 = 0.00015469732f;

    static float exp2Fraction (float f)
    {
        return 1.0f + f * (expC1 + f * (expC2 + f * (expC3 + f * (expC4 + f * (expC5 + f * expC6)))));
    }

    // Range reduction around the nearest octave avoids a pitch step just
    // below integer octaves, especially as a negative sweep settles to zero.
    static float fastExp2 (float x)
    {
        x = clampLocal (x, -60.0f, 60.0f);
        const int i = (int) (x + std::copysign (0.5f, x));
        const float f = x - (float) i;
        const float p = exp2Fraction (f);
        // The polynomial stays near unity. Scaling by up to 60 octaves
        // always gives a normal float, so shift its exponent directly.
        uint32_t bits;
        std::memcpy (&bits, &p, sizeof bits);
        bits += (uint32_t) i << 23;
        float result;
        std::memcpy (&result, &bits, sizeof result);
        return result;
    }

    // log2 for normal positive floats: exponent bits + atanh series on the mantissa (abs error ~2e-6).
    static float fastLog2 (float x)
    {
        uint32_t bits;
        std::memcpy (&bits, &x, sizeof bits);
        const int e = (int) ((bits >> 23) & 255u) - 127;
        bits = (bits & 0x007fffffu) | 0x3f800000u;
        float m;
        std::memcpy (&m, &bits, sizeof m);
        const float z = (m - 1.0f) / (m + 1.0f);
        const float z2 = z * z;
        return (float) e + 2.88539008f * z * (1.0f + z2 * (1.0f / 3.0f + z2 * (0.2f + z2 * (1.0f / 7.0f + z2 * (1.0f / 9.0f)))));
    }

    // Eight terms of the tangent continued fraction, evaluated as one
    // rational function. The input is at most 0.49 * pi. Keep the control
    // calculation in double to avoid detuning narrow resonances.
    double prewarp (float hz) const
    {
        const double x = 3.14159265358979323846 * hz / sr;
        const double z = x * x;
        const double num = 2027025.0 + z * (-270270.0 + z * (6930.0 - 36.0 * z));
        const double den = 2027025.0 + z * (-945945.0 + z * (51975.0 + z * (z - 630.0)));
        return x * num / den;
    }

    static constexpr float sineC1 = -0.166666611f, sineC2 = 0.00833308428f,
                           sineC3 = -0.000198099554f, sineC4 = 0.00000260516628f;

    static float sinUnitPhase (float phase)
    {
        // Fold in turns before converting to radians, preserving the zeros
        // at 0, 0.5 and 1. Interpolate sinc at five extrema in x squared.
        const float t = phase > 0.75f ? phase - 1.0f : (phase > 0.25f ? 0.5f - phase : phase);
        const float x = twoPi * t;
        const float x2 = x * x;
        return x * (1.0f + x2 * (sineC1 + x2 * (sineC2 + x2 * (sineC3 + x2 * sineC4))));
    }

    // Both corrected shapes have odd symmetry around the cycle reset.
    // Evaluate the positive half once, sharing the fold between them.
    static float sawRamp (float p, float dt, float invDt)
    {
        if (p >= dt) return 1.0f - 2.0f * p;
        const float x = p * invDt;
        return 2.0f * (x - p) - x * x;
    }

    static float triangleRamp (float p, float dt, float invDt)
    {
        const float d = std::fabs (p - 0.25f);
        float y = 1.0f - 4.0f * d;
        if (d < dt)
        {
            const float x = 1.0f - d * invDt;
            float correction = x * x * x;
            // Wide corners overlap the opposite peak.
            if (0.5f - d < dt)
            {
                const float z = 1.0f - (0.5f - d) * invDt;
                correction -= z * z * z;
            }
            y -= (4.0f / 3.0f) * dt * correction;
        }
        return y;
    }

    static float nextNoise (uint32_t& state)
    {
        state = state * 1664525u + 1013904223u;
#if defined(__arm__) && defined(__ARM_NEON)
        // The high 23 bits index [2,4) in exact steps of 2^-22.
        // Translating by three gives the same samples without a conversion.
        const uint32_t bits = 0x40000000u | (state >> 9);
        float sample;
        std::memcpy (&sample, &bits, sizeof sample);
        return sample - 3.0f;
#else
        return (float) (state >> 9) * (1.0f / 4194304.0f) - 1.0f;
#endif
    }

    // Reverse-engineered Microtonic/PO-32-style nonlinear velocity response.
    // Input sensitivity is 0..2 where 1 is the manual's 100%.
    static float velocityBase (float inverse, float sensitivity)
    {
        const float sens = clampLocal (sensitivity, 0.0f, 2.0f) * 0.5f;
        return clampLocal (1.0f - inverse * sens, 0.0f, 1.0f);
    }

    static float velocityGain (float inverse, float sensitivity)
    {
        const float x = velocityBase (inverse, sensitivity);
        return x == 1.0f ? 1.0f : x * dbToGain (37.0f * (x - 1.0f));
    }

    static float mixOscGain (float mix)
    {
        const float pan = clampLocal (mix, 0.0f, 1.0f) * 2.0f - 1.0f;
        return pan < 0.0f ? 1.0f : (1.0f - pan) * dbToGain (-25.0f * pan);
    }

    static float mixNoiseGain (float mix)
    {
        const float pan = clampLocal (mix, 0.0f, 1.0f) * 2.0f - 1.0f;
        return pan >= 0.0f ? 1.0f : (1.0f + pan) * dbToGain (25.0f * pan);
    }

    int pitchMode() const { return params.pitchModShape < 0 ? 0 : (params.pitchModShape > 2 ? 2 : params.pitchModShape); }

    float effectiveModRate() const
    {
        if (pitchMode() == 0) return clampLocal (params.pitchModRate, 0.0f, 20000.0f); // ms; zero represents infinity
        if (pitchMode() == 1) return clampLocal (params.pitchModRate, 0.0f, 2000.0f);
        return clampLocal (params.pitchModRate, 0.0f, 20000.0f);
    }

    float effectiveModAmount() const
    {
        const float limit = pitchMode() == 0 ? 96.0f : 48.0f;
        return clampLocal (params.pitchModAmt, -limit, limit);
    }

    // Times are nonnegative. Keep the original double multiplication
    // order and round upward only if there is a fractional frame.
    static int frameCeil (double frames)
    {
        const int whole = (int) frames;
        return whole + (frames > (double) whole);
    }

    int attackSamples (float ms) const { return frameCeil (jmaxDouble (0.0, ms * 0.001) * sr); }
    int decaySamples (float ms) const { return jmaxInt (1, frameCeil (jmaxDouble (0.001, ms * 0.001) * sr)); }

    static void startExpEnv (ExpEnv& e, int attack, int decay)
    {
        // Trigger the peak by sample count. A float threshold can move
        // the peak by milliseconds on very long attacks.
        e.value = attack ? 0.001 : 1.0;
        e.attackLeft = attack;
        e.decayLeft = (int) (decay * tailRatio) + 1;
        if (attack && attack != e.attackSamples)
        {
            e.attackSamples = attack;
            e.attackCoef = std::exp (logRange / attack);
        }
        if (decay != e.decaySamples)
        {
            e.decaySamples = decay;
            e.decayCoef = std::exp (-logRange / decay);
        }
    }

    static double jmaxDouble (double a, double b) { return a > b ? a : b; }
    static int jmaxInt (int a, int b) { return a > b ? a : b; }

    // Keep the exact double recurrence. On ARMv7, collect eight rounded
    // outputs in VFP registers and store them together. Only the noise
    // envelope needs a gain multiplication, after conversion to float.
    template <bool scaled>
    static double renderGeometric (float* dst, int n, double v, double coef, float gain)
    {
#if defined(__arm__) && defined(__ARM_NEON) && defined(__GNUC__) && !defined(__clang__)
        // Scale the eight rounded samples in two vectors. The envelope
        // recurrence still runs in double. NEON multiplies require
        // round-to-nearest with flush-to-zero, unlike scalar VFP.
        if constexpr (!scaled)
        {
            // No gain lane needed. Use sixteen VFP lanes for a full half tick.
            for (; n >= 16; n -= 16)
            {
                __asm__ volatile (
                    ".irp lane,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15\n\t"
                    "vcvt.f32.f64 s\\lane, %P[value]\n\t"
                    "vmul.f64 %P[value], %P[value], %P[coef]\n\t"
                    ".endr\n\t"
                    "vstmia %[ptr]!, {s0-s15}"
                    : [ptr] "+&r" (dst), [value] "+&w" (v)
                    : [coef] "w" (coef)
                    : "q0", "q1", "q2", "q3", "memory");
            }
        }
        const bool vectorGain = ! scaled || (n >= 8 && neonMode());
        for (; vectorGain && n >= 8; n -= 8)
        {
            __asm__ volatile (
                ".irp lane,0,1,2,3,4,5,6,7\n\t"
                "vcvt.f32.f64 s\\lane, %P[value]\n\t"
                "vmul.f64 %P[value], %P[value], %P[coef]\n\t"
                ".endr\n\t"
                ".if %c[scaled]\n\t"
                "vmul.f32 q0, q0, %y[gain]\n\t"
                "vmul.f32 q1, q1, %y[gain]\n\t"
                ".endif\n\t"
                "vstmia %[ptr]!, {s0-s7}"
                : [ptr] "+&r" (dst), [value] "+&w" (v)
                : [coef] "w" (coef), [gain] "t" (gain), [scaled] "i" (int (scaled))
                : "s0", "s1", "s2", "s3", "s4", "s5", "s6", "s7", "memory");
        }
#endif
        for (int i = 0; i < n; ++i)
        {
            dst[i] = (float) v * gain;
            v *= coef;
        }
        return v;
    }

    // Process each stage as a span. Double accumulation keeps the envelope
    // accurate over long fades. Only the output samples are rounded to float.
    template <bool scaled>
    static int renderExp (ExpEnv& e, float* dst, int frames, float scale)
    {
        int count = 0;
        double value = e.value;
        if (e.attackLeft)
        {
            count = jminLocal (frames, e.attackLeft);
            value = renderGeometric<scaled> (dst, count, value, e.attackCoef, scale);
            e.attackLeft -= count;
            if (! e.attackLeft) value = 1.0;
        }

        const int n = jminLocal (frames - count, e.decayLeft);
        e.value = renderGeometric<scaled> (dst + count, n, value, e.decayCoef, scale);
        e.decayLeft -= n;
        return count + n;
    }

    static float clapBurstIntervals (float attackMs)
    {
        // Measured from the original: the clap retriggers are evenly distributed
        // over the attack time, with the integer interval count depending on attack length.
        static constexpr float ms[] =   { 10.0f, 20.0f, 64.0f, 118.0f, 176.0f, 241.0f, 300.0f, 400.0f, 500.0f, 638.0f, 800.0f, 1000.0f, 1250.0f, 1583.0f };
        static constexpr float count[] = {  2.0f,  3.0f,  4.0f,   5.0f,   6.0f,   7.0f,   7.0f,   9.0f,  10.0f,  12.0f,  14.0f,   16.0f,   19.0f,   23.0f };
        constexpr int n = (int) (sizeof (ms) / sizeof (ms[0]));
        if (attackMs <= ms[0]) return count[0];
        for (int i = 1; i < n; ++i)
        {
            if (attackMs <= ms[i])
            {
                const float t = (attackMs - ms[i - 1]) / (ms[i] - ms[i - 1]);
                return std::max (1.0f, std::floor (count[i - 1] + (count[i] - count[i - 1]) * t));
            }
        }
        return count[n - 1] + (attackMs - ms[n - 1]) * (count[n - 1] - count[n - 2]) / (ms[n - 1] - ms[n - 2]);
    }

    void startNoiseEnv()
    {
        noiseEnv = {};
        noiseEnv.shape = params.noiseEnvShape < 0 ? 0 : (params.noiseEnvShape > 2 ? 2 : params.noiseEnvShape);
        noiseEnv.sample = 0;
        noiseEnv.attackSamples = attackSamples (params.noiseAttackMs);
        noiseEnv.decaySamples = decaySamples (params.noiseDecayMs);
        // Linear-mode parameter values are already the displayed musical times;
        // the original's two-thirds factor belongs only to its normalized VST mapping.
        noiseEnv.done = false;

        if (noiseEnv.shape == 1)
        {
            if (noiseEnv.attackSamples > 0)
                noiseEnv.invAttack = 1.0f / noiseEnv.attackSamples;
            noiseEnv.invDecay = 1.0f / noiseEnv.decaySamples;
            return;
        }
        startExpEnv (noiseExpEnv, noiseEnv.shape == 0 ? noiseEnv.attackSamples : 0, noiseEnv.decaySamples);
        if (noiseEnv.shape == 2 && noiseEnv.attackSamples)
        {
            clap = {};
            const float ms = clampLocal (params.noiseAttackMs, 0.0f, 10000.0f);
            clap.period = noiseEnv.attackSamples / (double) clapBurstIntervals (ms);
        }
    }

    int renderNoiseEnv (float* dst, int frames)
    {
        if (noiseEnv.done) return 0;
        int n = 0;
        int& t = noiseEnv.sample;
        const int attack = noiseEnv.attackSamples;
        if (noiseEnv.shape == 1)
        {
            const int end = attack + noiseEnv.decaySamples;
            const int rise = jminLocal (frames, attack - t);
            for (; n < rise; ++n)
                dst[n] = ((float) (t + n) * noiseEnv.invAttack) * noiseScale;
            t += n;
            // Count down to zero to retain precision at the end of a long
            // fade. Include the final silent draw in the noise history.
            if (n < frames && t == attack)
            {
                dst[n++] = noiseScale;
                ++t;
            }
#if defined(__arm__) && defined(__ARM_NEON)
            if (n + 4 <= frames && t + 3 <= end && neonMode())
            {
                int32x4_t steps = { end - t, end - t - 1, end - t - 2, end - t - 3 };
                const auto inv = vdupq_n_f32 (noiseEnv.invDecay);
                const auto scale = vdupq_n_f32 (noiseScale);
                const int stop = n + jminLocal (frames - n, end + 1 - t);
                for (; n + 4 <= stop; n += 4, t += 4)
                {
                    const auto level = vmulq_f32 (vcvtq_f32_s32 (steps), inv);
                    vst1q_f32 (dst + n, vmulq_f32 (level, scale));
                    steps = vsubq_s32 (steps, vdupq_n_s32 (4));
                }
            }
#endif
            while (n < frames && t <= end)
            {
                const float level = (float) (end - t) * noiseEnv.invDecay;
                dst[n++] = level * noiseScale;
                ++t;
            }
            noiseEnv.done = t > end;
            return n;
        }

        if (noiseEnv.shape == 2)
        {
            // Schedule each burst from the start of the hit. Frame zero is
            // the first burst and the decay starts exactly at the attack time.
            while (n < frames && t < attack)
            {
                if (t >= clap.next)
                {
                    clap.burstValue = 1.0f;
                    clap.next = (int) (++clap.index * clap.period + 0.5);
                }
                const int span = jminLocal (frames - n, jminLocal (attack, clap.next) - t);
                const int stop = n + jmaxInt (1, span);
                t += stop - n;
                float burst = clap.burstValue;
                for (; n < stop; ++n)
                {
                    dst[n] = burst * noiseScale;
                    burst *= burstDecayCoef;
                }
                clap.burstValue = burst;
            }
        }
        n += renderExp<true> (noiseExpEnv, dst + n, frames - n, noiseScale);
        noiseEnv.done = noiseExpEnv.decayLeft == 0;
        return n;
    }

    void resetFilterStates()
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            nfZ1[ch] = nfZ2[ch] = 0.0f;
            eqZ1[ch] = eqZ2[ch] = 0.0f;
        }
    }

    static void morphWeights (float morph, float& w0, float& w1, float& w2)
    {
        morph = clampLocal (morph, 0.0f, 2.0f);
        w0 = jmaxDouble (0.0, 1.0 - morph);
        w2 = jmaxDouble (0.0, morph - 1.0);
        w1 = 1.0f - w0 - w2;
    }

    void designNoiseFilter (float freq, float q)
    {
        freq = clampLocal (freq, 20.0f, (float) sr * 0.45f);
        q = clampLocal (q, 0.1f, 10000.0f);

        // TPT (Zavalishin) state-variable filter: LP/BP/HP are simultaneous outputs,
        // which makes the filter-mode morph a simple weighted mix of the three.
        // Its magnitude responses match the RBJ shapes at the exact positions.
        const double g = prewarp (freq);
        const float k = 1.0f / q;
        svfG = (float) g;
        svfDamping = (float) (g + k);
        const double inv = 1.0 / (1.0 + g * (g + k));
        svfA2 = (float) (g * inv);

        // White-noise powers of the three outputs. Use the same gain at
        // each fixed mode as at the corresponding end of a transition.
        const auto normalize = [](float power) {
            return 1.0f / std::sqrt (std::max (power, 1.0e-6f));
        };
        const auto lp = [&] { return normalize ((float) (svfA2 * (q + g))); };
        const auto bp = [&] { return normalize (svfA2 * k); };
        const auto hp = [&] { return normalize ((float) (inv * (1.0 + g * q))); };
        if (sFiltMode <= 0.0f)
        {
            noiseFiltGain = lp();
            svfCIn = svfCV1 = 0.0f;
            svfCV2 = 1.0f;
        }
        else if (sFiltMode == 1.0f)
        {
            noiseFiltGain = bp();
            svfCIn = svfCV2 = 0.0f;
            svfCV1 = k;
        }
        else if (sFiltMode >= 2.0f)
        {
            noiseFiltGain = hp();
            svfCIn = 1.0f;
            svfCV1 = -k;
            svfCV2 = -1.0f;
        }
        else
        {
            // Interpolate the normalized outputs. Mixing the raw outputs
            // and then their gains lets the band-pass compensation amplify
            // the resonant low/high-pass signal during a mode switch.
            float low, band, high;
            morphWeights (sFiltMode, low, band, high);
            if (low > 0.0f) low *= lp();
            if (high > 0.0f) high *= hp();
            band *= bp();
            // Fold into the same dot product using hp = in - k*v1 - v2.
            noiseFiltGain = 1.0f;
            svfCIn = high;
            svfCV1 = (band - high) * k;
            svfCV2 = low - high;
        }

        // The original under-compensated low-Q noise when most of the bandwidth is
        // ultrasonic. Measured total-noise power drops by roughly 5 dB at q=0.1
        // near 10 kHz, half that near q=0.2, and is negligible below a few hundred Hz.
        if (q < 0.5f)
        {
            const float highBand = std::sqrt (clampLocal (freq / 9500.0f, 0.0f, 1.0f));
            const float deficitDb = 0.5f * fastExp2 (1.5f * fastLog2 (0.5f / q)) * highBand;
            noiseFiltGain *= dbToGain (-deficitDb);
        }

        // shortcut: empirical low-frequency resonance compensation; replace once
        // the original noise-filter topology is reverse-engineered exactly.
        if (q > 30.0f && freq < 200.0f)
        {
            const float lowBand = clampLocal ((200.0f - freq) / 100.0f, 0.0f, 1.0f);
            const float resonance = clampLocal (fastLog2 (q / 30.0f) / 6.0f, 0.0f, 1.0f);
            noiseFiltGain *= dbToGain (4.5f * resonance * lowBand);
        }
    }

    // TPT SVF step (float throughout). v1 is the band-pass, v2 the low-pass output.
    void stepNoiseFilter (float in, float& ic1, float& ic2, float& v1, float& v2) const
    {
        // Accumulate increments rather than subtracting two nearly equal
        // states. This retains the damping of low bass resonances at high Q.
        const float delta = svfA2 * (in - ic2 - svfDamping * ic1);
        v1 = ic1 + delta;
        const float lowDelta = svfG * v1;
        v2 = ic2 + lowDelta;
        ic1 += 2.0f * delta;
        ic2 += 2.0f * lowDelta;
    }

    // Writes the morphed LP/BP/HP blend.
    float processNoiseFilter (float in, float& ic1, float& ic2) const
    {
        float v1, v2;
        stepNoiseFilter (in, ic1, ic2, v1, v2);
        // TPT bandpass peaks at gain Q; the k scaling (folded into svfCV1) gives the
        // constant-peak response the power normalization assumes.
        return svfCIn * in + svfCV1 * v1 + svfCV2 * v2;
    }

    void designEq (float freq, float gainDb)
    {
        freq = clampLocal (freq, 20.0f, (float) sr * 0.45f);
        gainDb = clampLocal (gainDb, -40.0f, 40.0f);
        // Same peaking response as the RBJ biquad. Integrate the bandpass
        // directly so the bass pole pair does not depend on 1 - cos(w) in
        // float. At the centre the output gain is 1 + eqWet / k = A^2.
        const float A = dbToGain (gainDb * 0.5f);
        const float invQ = gainDb < 0.0f ? 0.5f : 2.0f;
        const float g = (float) prewarp (freq);
        const float k = invQ / A;
        eqDamping = g + k;
        eqA2 = g / (1.0f + g * eqDamping);
        eqStep = 2.0f * g;
        eqWet = invQ * A - k;
    }

    float processEq (float in, float& z1, float& z2) const
    {
        const float delta = eqA2 * (in - z2 - eqDamping * z1);
        const float band = z1 + delta;
        z1 += 2.0f * delta;
        z2 += eqStep * band;
        return in + eqWet * band;
    }
    // The same step between two designs. g and the damping may move from sample to sample.
    static float processEq (float in, float& z1, float& z2, float wet, float g, float damping, float a2)
    {
        const float delta = a2 * (in - z2 - damping * z1);
        const float band = z1 + delta;
        z1 += 2.0f * delta;
        z2 += 2.0f * g * band;
        return in + wet * band;
    }

    void updateDistortion (float amount)
    {
        const float distAmount = clampLocal (amount, 0.0f, 1.0f);
        if (distAmount <= 0.01f)
        {
            shaper.mode = DriveMode::dry;
            return;
        }
        const float a3 = distAmount * distAmount * distAmount;
        shaper.drive = 170.0f * a3;
        shaper.mode = shaper.drive >= 1.0f ? DriveMode::strong : DriveMode::light;
        if (shaper.mode == DriveMode::strong)
            shaper.correction = (8.0f / 11.0f) + (3.0f / 11.0f) / shaper.drive;
        else
        {
            shaper.gain = 1.0f - shaper.drive * (1.0f / 30.0f);
            shaper.limit = (1.0f + std::sqrt ((shaper.drive + 3.0f) / shaper.drive)) * (1.0f / 3.0f);
            shaper.bias = (-2.0f / 27.0f) * shaper.drive + (-9.0f / 27.0f);
        }
    }

    float applyDistortion (float x) const { return applyDistortion (x, shaper); }
    static float applyDistortion (float x, const Shaper& s)
    {
        if (s.mode == DriveMode::dry)
            return x;

        // The original shapes an approximately unity-level oscillator before the
        // fixed oscillator output scaling. This asymmetric cubic is the PO/Microtonic
        // shaper topology; its high-drive rails measure +0.310/-0.131 after scaling.
        constexpr float inputScale = 1.0f / 0.303f;
        constexpr float outputScale = 0.303f;
        const float in = x * inputScale;
        const float drive = s.drive;
        float shaped;

        if (s.mode == DriveMode::light)
        {
            const float xc = clampLocal (in - (1.0f / 3.0f), -s.limit, s.limit);
            shaped = (xc * (drive * (std::fabs (xc) - xc * xc) + 1.0f) - s.bias) * s.gain;
        }
        else
        {
            const float xc = clampLocal (in * drive - (1.0f / 3.0f), -1.0f, 1.0f);
            shaped = xc * (std::fabs (xc) - xc * xc + 1.0f) + (11.0f / 27.0f);
            shaped *= s.correction;
        }

        return shaped * outputScale;
    }

    // A new hit changes velocity even when the cached filter design is still valid.
    void updateNoiseScale()
    {
        noiseScale = noiseVelGain * noiseLevelComp * kNoiseGain * noiseFiltGain * noiseMixGain;
    }

#if defined(__arm__) && defined(__ARM_NEON) && !defined(__ARM_FEATURE_FMA)
    // The unit's soft-float sincosf is expensive for moving pan. Evaluate
    // the same single-precision sine and cosine series on the VFP, sharing
    // one square and one range reduction for the whole quadrant.
    static void panGains (float angle, float& left, float& right)
    {
        // Pick the two reduction constants together so the entire
        // first quadrant shares one path across the pan centre.
        const float32x2_t input = vdup_n_f32 (angle);
        const uint32x2_t mask = vcgt_f32 (input, vdup_n_f32 (0.785398006439209f));
        const bool swap = vget_lane_u32 (mask, 0) != 0;
        const float32x2_t halfPi = { 1.5707855224609375f, 1.0804334124259185e-5f };
        const auto reduction = vbsl_f32 (mask, halfPi, vdup_n_f32 (0.0f));
        float mid = angle - vget_lane_f32 (reduction, 0);
        float low = vget_lane_f32 (reduction, 1);
        if (angle >= 1.5707950592041016f)
        {
            mid -= 1.0804273188114166e-5f;
            low = 6.07709993438732e-11f;
        }
        const float x = mid - low;
        const float residual = (mid - x) - low;

        const float u = x * x;
        const float cube = x * u;
        const float sinc = 0.008333333768f + u * (-0.0001984127011f + u * (2.75573143e-6f
                         + u * (-2.50507597e-8f + u * 1.58969102e-10f)));
        const float sine = swap
            ? x - ((u * (0.5f * residual - cube * sinc) - residual) + cube * 0.1666666716f)
            : x + cube * (u * sinc - 0.1666666716f);

        const float even = u * (0.04166666791f + u * (-0.001388888923f + u * (2.480158764e-5f
                         + u * (-2.75573143e-7f + u * (2.08757256e-9f - u * 1.13596476e-11f)))));
        // Split the constant so the last subtraction keeps low-order bits.
        const float a = std::fabs (x);
        const float split = a < 0.3f ? 0.0f : (a > 0.78125f ? 0.28125f : 0.25f * a);
        const float cosine = (1.0f - split) - ((0.5f * u - split) - (u * even - x * residual));
        left = (swap ? -sine : cosine) * 1.41421356f;
        right = (swap ? cosine : sine) * 1.41421356f;
    }

    // Share the reduction and polynomial code across both control paths.
    __attribute__((noinline))
#endif
    void designPan()
    {
        // The rounded float angle at hard right is slightly past pi/2.
        // Give the disabled channel the same exact zero as at hard left.
        if (sPan >= 1.0f)
        {
            panLGain = 0.0f;
            panRGain = 1.41421356f;
            return;
        }
        const float panAngle = (clampLocal (sPan, -1.0f, 1.0f) + 1.0f) * 0.25f * pi;
#if defined(__arm__) && defined(__ARM_NEON) && !defined(__ARM_FEATURE_FMA)
        if (neonMode())
        {
            panGains (panAngle, panLGain, panRGain);
            return;
        }
#endif
        panLGain = (float) std::cos (panAngle) * 1.41421356f; // centre pan is unity
        panRGain = (float) std::sin (panAngle) * 1.41421356f;
    }

    void setWave (float wave)
    {
        Blend b;
        morphWeights (wave, b.sine, b.tri, b.saw);
        // Select the primary correction curve once per wave change.
        // Between the endpoints the second curve is always triangle.
        b.single = b.tri == 0.0f || b.tri == 1.0f;
        b.primaryCurve = b.tri == 1.0f ? 1 : (b.saw > 0.0f ? 2 : 0);
        b.primaryWeight = b.sine + b.saw;
        b.edges = b.tri > 0.0f || b.saw > 0.0f;
        b.norm = 0.303f * (b.sine + 1.225f * (b.tri + b.saw));
        // The first two sine/triangle knots are equal. Leave a margin at
        // 1 kHz for log2 rounding. The saw starts changing above 300 Hz.
        b.flatLimit = b.saw > 0.0f ? 300.0f : 999.0f;
        useBlend (b);
    }

    void useBlend (const Blend& b)
    {
        blend = b;
        step.freq = compCacheF = -1.0f; // a new blend changes the gain even at constant pitch
    }

    void endEq()
    {
        eqOn = eqEnding = false;
        eqZ1[0] = eqZ1[1] = eqZ2[0] = eqZ2[1] = 0.0f;
    }

    // The last tick step left every control where it was, and nothing was edited
    // since: from here on each step would do the same. Render like an unedited hit.
    void settle()
    {
        if (edited || stereoWidth != (params.noiseStereo ? stereoRamp : 0)) return;
        liveEdit = panOnly = false;
    }

    void prepareControlBlock()
    {
        // Everything below is a pure function of these values: once the smoothers settle
        // (the common case) the whole block of transcendental maths is skipped.
        if (eqEnding) endEq();
        outputGlides = sourceGlides = chainGlides = shaperGlides = waveGlides = false;
        const ControlKey key = { sCutoff, sQ, sFiltMode, sEqFreq, sEqGain, sDist, sMix, sLevel, sPan, sModRate, sWave, (float) pitchMode() };
        if (controlKeyValid && std::memcmp (&key, &controlKey, sizeof key) == 0)
        {
            // Velocity can change on a retrigger even when the filter
            // and mixer are unchanged. Otherwise the cached gain holds.
            if (firstTick) updateNoiseScale();
            settle();
            return;
        }
        // A moving pan knob, for example, must not rebuild two filters every tick.
        const bool all = ! controlKeyValid;
        const Gains before = gains();
        if (all || sWave != controlKey.wave)
        {
            heldBlend = blend;
            waveGlides = ! all && ! firstTick;
            setWave (sWave);
        }

        if (all || sCutoff != controlKey.cutoff || sQ != controlKey.q || sFiltMode != controlKey.mode)
            designNoiseFilter (sCutoff, sQ);
        if (all || sEqFreq != controlKey.eqFreq || sEqGain != controlKey.eqGain)
        {
            if (std::fabs (sEqGain) >= 0.5f)
            {
                eqOn = true;
                designEq (sEqFreq, sEqGain);
            }
            else if (eqOn && ! firstTick)
            {
                // Glide the last of the boost or cut away before the bypass.
                eqWet = 0.0f;
                eqEnding = true;
            }
            else endEq();
        }
        if (all || sDist != controlKey.distortion)
        {
            heldShaper = shaper;
            updateDistortion (sDist);
            shaperGlides = ! firstTick && (heldShaper.mode != DriveMode::dry || shaper.mode != DriveMode::dry);
        }
        if (all || sMix != controlKey.mix)
        {
            oscMixGain = mixOscGain (sMix);
            noiseMixGain = mixNoiseGain (sMix);
        }
        if (all || sLevel != controlKey.level || sEqGain != controlKey.eqGain)
        {
            const float eqGain = clampLocal (sEqGain, -40.0f, 40.0f);
            levelGain = sLevel <= -60.0f ? 0.0f : dbToGain (clampLocal (sLevel, -60.0f, 10.0f));
            if (eqGain > 0.0f)
                levelGain *= dbToGain (-0.5f * eqGain);
        }
        if (all || sPan != controlKey.pan) designPan();

        oscGain = blend.norm * oscMixGain;
        updateNoiseScale();
        gainL = levelGain * panLGain;
        gainR = levelGain * panRGain;
        if (! firstTick) findGlides (before);

        const bool modChanged = all || sModRate != controlKey.modRate || key.modShape != controlKey.modShape;
        controlKey = key;
        controlKeyValid = true;
        if (! modChanged) return;

        const float rate = sModRate;
        if (pitchMode() == 0)
        {
            if (rate <= 0.0f)
                modDecayCoef = 1.0f; // infinite rate setting: hold maximum excursion
            else
            {
                const double samples = jmaxDouble (1.0, rate * 0.001 * sr);
                modDecayCoef = std::exp (-logRange / samples);
            }
        }
        else if (pitchMode() == 1)
        {
            const double w = 6.28318530717958647692 * clampLocal (rate, 0.0f, 2000.0f) / sr;
            modRotS = std::sin (w);
            modRotC = std::cos (w);
        }
        else
        {
            // Same two-pole low-pass response as the biquad. TPT avoids
            // 1-cos(w) rounding to zero at slow random modulation rates.
            const float r = clampLocal (rate, 0.0f, (float) sr * 0.49f);
            filterModNoise = r > 0.0f;
            if (filterModNoise)
            {
                const float g = (float) prewarp (r);
                mfA1 = 1.0f / (1.0f + g * (g + 1.41421356f));
                mfA2 = g * mfA1;
                mfA3 = g * mfA2;
                const float power = mfA2 * (0.70710678f + g);
                randomModGain = 0.825f / std::sqrt (std::max (power, 1.0e-12f));
            }
        }
    }

    // The modulation shape stays fixed within an event span. Keep each
    // recurrence local and advance it even when the pitch depth is zero.
    void renderPitchMod (float* dst, int count)
    {
        if (pitchMode() == 0)
        {
            modEnv = renderGeometric<false> (dst, count, modEnv, modDecayCoef, 1.0f);
        }
        else if (pitchMode() == 1)
        {
            double s = modLfoS, c = modLfoC;
            for (int i = 0; i < count; ++i)
            {
                const double out = s;
                dst[i] = (float) out;
                s = s * modRotC + c * modRotS;
                c = c * modRotC - out * modRotS;
            }
            modLfoS = s;
            modLfoC = c;
        }
        else if (filterModNoise)
        {
            // Normalize the input so a rate change cannot amplify old filter state.
            float z1 = mfZ1, z2 = mfZ2;
            uint32_t state = modNoiseState;
            for (int i = 0; i < count; ++i)
            {
                const float v3 = nextNoise (state) * randomModGain - z2;
                const float v1 = mfA1 * z1 + mfA2 * v3;
                const float v2 = z2 + mfA2 * z1 + mfA3 * v3;
                z1 = 2.0f * v1 - z1;
                z2 = 2.0f * v2 - z2;
                dst[i] = v2;
            }
            mfZ1 = z1;
            mfZ2 = z2;
            modNoiseState = state;
            randomModState = dst[count - 1];
        }
        else
            std::fill (dst, dst + count, randomModState);
    }

    // Recompute only when pitch or waveform changes. Advance phase once
    // per sample in double, independently of how many edges need substeps.
    static constexpr int oversample = 8;
    struct OscStep
    {
        double inc = 0;
        float freq = -1.0f, sineScale = 0;
        float triDt = 0, sawDt = 0, triMargin = 0, sawMargin = 0, fade = 1.0f;
        bool silent = false;
    };
    OscStep step;
    static constexpr float triWidths[] = { 0.31f, 0.44f, 0.81f, 1.13f }; // at 1, 2, 3 and 5 kHz

    static constexpr float sineBassDb = 0.07f;
    static constexpr float scaleC1 = -10.5f, scaleC2 = 32.374989f,
                           scaleC3 = -46.527995f, scaleC4 = 38.155405f, scaleC5 = 19.132585f;

    static float sineScale (float phaseInc)
    {
        // Eight-sample sine boxcar attenuation, sin(8h) / (8 sin h).
        const float h = pi * phaseInc;
        const float h2 = h * h;
        // Fit the mean of cos(h), cos(3h), cos(5h), cos(7h) directly
        // in h² at six Chebyshev extrema for phaseInc up to 0.55/8.
        // This avoids cancellation when cos(h) rounds close to one.
        return 1.0f + h2 * (scaleC1 + h2 * (scaleC2 + h2 * (scaleC3 + h2 * (scaleC4 - h2 * scaleC5))));
    }

    // Keep the coefficient design out of the fixed-pitch path on Cortex-A9.
#if defined(__arm__) && defined(__GNUC__)
    // Separate oscillator code from the retrigger path in the A9 instruction cache.
    __attribute__((noinline, aligned(128)))
#endif
    void updateOscStep (float f)
    {
        step.freq = f;
        step.inc = (double) f * invSrOversampleD;
        step.silent = false;
        step.fade = 1.0f;
        if (f > fadeStart)
        {
            const float x = (f - fadeStart) / fadeDenom;
            step.silent = x >= 1.0f;
            if (step.silent) return;
            step.fade = 1.0f - x * x * (3.0f - 2.0f * x);
        }

        const float phaseInc = f * invSrOversample;
        if (blend.sine > 0.0f) step.sineScale = sineScale (phaseInc);

        if (blend.edges)
        {
            // The silent branch has already excluded frequencies at
            // Nyquist and above. At 8x the phase increment is at most
            // 1/16 here. Both width factors below exceed 1/8, so the
            // floor on dt also guarantees a width above 1e-6.
            const float dt = std::max (phaseInc, 1.0e-6f);

            // The decimator supplies part of the high-frequency loss; these small
            // pitch-dependent correction widths reproduce the remaining measured
            // harmonic decay without sacrificing the fundamental like the old fit did.
            if (blend.saw > 0.0f)
            {
                step.sawDt = std::min (dt * (float) oversample * (0.79f + f * (1.0f / 5600.0f)), 0.5f);
                step.sawMargin = step.sawDt + 3.5f * phaseInc;
            }
            if (blend.tri > 0.0f)
            {
                float triWidth;
                if (f <= 1000.0f) triWidth = triWidths[0];
                else if (f < 5000.0f)
                {
                    // Only the middle band needs interpolation.
                    const int i = (f > 2000.0f) + (f > 3000.0f);
                    const float start = 1000.0f * (float) (i + 1);
                    const float u = (f - start) / (i == 2 ? 2000.0f : 1000.0f);
                    triWidth = triWidths[i] + (triWidths[i + 1] - triWidths[i]) * u;
                }
                else triWidth = triWidths[3];
                step.triDt = std::min (dt * (float) oversample * triWidth, 0.5f);
                step.triMargin = step.triDt + 3.5f * phaseInc;
            }
        }

        // Sweeps through the flat bass region share one correction. The
        // sample-rate-dependent fade is independent of this frequency key.
        const float key = f < blend.flatLimit ? blend.flatLimit : f;
        if (key != compCacheF)
        {
            compCacheGain = fundamentalGain (blend, key);
            compCacheF = key;
        }
    }

#if defined(__arm__) && defined(__ARM_NEON) && !defined(__ARM_FEATURE_FMA)
    // Lanes of nonnegative floats. Comparing their bit patterns
    // keeps the mask in NEON on ARMv7.
    static uint32x4_t below (float32x4_t a, float32x4_t b)
    {
        return vcltq_u32 (vreinterpretq_u32_f32 (a), vreinterpretq_u32_f32 (b));
    }
    static float32x4_t only (uint32x4_t mask, float32x4_t x)
    {
        return vreinterpretq_f32_u32 (vandq_u32 (mask, vreinterpretq_u32_f32 (x)));
    }

    // ARMv7 NEON has no division. Its first eight vectors are also VFP registers.
    static float32x4_t divide (float32x4_t a, float32x4_t b)
    {
        register float32x4_t x __asm__ ("q0") = a;
        register float32x4_t y __asm__ ("q1") = b;
        __asm__ ("vdiv.f32 s0, s0, s4\n\tvdiv.f32 s1, s1, s5\n\tvdiv.f32 s2, s2, s6\n\tvdiv.f32 s3, s3, s7" : "+w" (x) : "w" (y));
        return x;
    }

    // Four samples of the oscillator, for those that need substeps. While
    // the waveform moves, `held` is the same sample of the earlier blend.
    struct Group
    {
        double phase[4], inc[4];
        float triDt[4], sawDt[4], sum[4], held[4];
        uint32_t loopTri[4], loopSaw[4];
    };

    // Advance phase and accumulate the correction in their original order.
    // Only the four independent polynomial evaluations run in parallel.
    template <bool moving>
    __attribute__((noinline))
    void sumEdges (Group& q, int k, int end) const
    {
        const float32x4_t one = vdupq_n_f32 (1.0f);
        const float32x4_t half = vdupq_n_f32 (0.5f);
        const auto zero = vdupq_n_f32 (0.0f);
        const auto cube = [](float32x4_t a) { return vmulq_f32 (vmulq_f32 (a, a), a); };
        for (; k < end; ++k)
        {
            const bool loopTri = q.loopTri[k] != 0, loopSaw = q.loopSaw[k] != 0;
            if (! loopTri && ! loopSaw) continue;
            const auto tri = vld1q_dup_f32 (&q.triDt[k]);
            const auto saw = vld1q_dup_f32 (&q.sawDt[k]);
            const auto triScale = vmulq_f32 (tri, vdupq_n_f32 (4.0f / 3.0f));
            const auto invTri = vdupq_n_f32 (loopTri ? 1.0f / q.triDt[k] : 0.0f);
            const auto invSaw = vdupq_n_f32 (loopSaw ? 1.0f / q.sawDt[k] : 0.0f);
            const double inc = q.inc[k];
            double pd = q.phase[k];
            float sum = q.sum[k];
            float32x2_t sums = { sum, moving ? q.held[k] : 0.0f };
            if (pd >= 0.5) pd -= 1.0;
            for (int j = 0; j < oversample; j += 4)
            {
                // Reserve one extra substep for rounding at the seam.
                const bool nearWrap = pd + 5.0 * inc >= 0.5;
                const auto advance = [&](bool wrap) {
                    pd += inc;
                    if (wrap && pd >= 0.5) pd -= 1.0;
                    return (float) pd;
                };
                const float32x4_t phase = nearWrap
                    ? float32x4_t { advance (true), advance (true), advance (true), advance (true) }
                    : float32x4_t { advance (false), advance (false), advance (false), advance (false) };
                const auto p = vabsq_f32 (phase);
                const auto sign = veorq_u32 (vreinterpretq_u32_f32 (phase), vreinterpretq_u32_f32 (p));
                const auto signedBy = [sign](float32x4_t x) { return vreinterpretq_f32_u32 (veorq_u32 (sign, vreinterpretq_u32_f32 (x))); };
                auto triangle = zero, ramp = zero;
                if (loopTri)
                {
                    const auto d = vabsq_f32 (vsubq_f32 (p, vdupq_n_f32 (0.25f)));
                    const auto opposite = vsubq_f32 (half, d);
                    const auto x = vmlsq_f32 (one, d, invTri);
                    const auto z = vmlsq_f32 (one, opposite, invTri);
                    const auto correction = vsubq_f32 (cube (x), only (below (opposite, tri), cube (z)));
                    const auto line = vmlsq_f32 (one, d, vdupq_n_f32 (4.0f));
                    triangle = vbslq_f32 (below (d, tri), vmlsq_f32 (line, correction, triScale), line);
                }
                if (loopSaw)
                {
                    const auto x = vmulq_f32 (p, invSaw);
                    const auto delta = vsubq_f32 (x, p);
                    const auto curve = vmlsq_f32 (vaddq_f32 (delta, delta), x, x);
                    ramp = vbslq_f32 (below (p, saw), curve, vsubq_f32 (one, vaddq_f32 (p, p)));
                }
                const auto weigh = [&](const Blend& b) {
                    auto term = loopTri ? vmulq_f32 (triangle, vld1q_dup_f32 (&b.tri)) : zero;
                    if (loopSaw) term = vmlaq_f32 (term, ramp, vld1q_dup_f32 (&b.saw));
                    return signedBy (term);
                };
                const auto y = weigh (blend);
                if (moving)
                {
                    const auto both = vzipq_f32 (y, weigh (heldBlend));
                    sums = vadd_f32 (sums, vget_low_f32 (both.val[0]));
                    sums = vadd_f32 (sums, vget_high_f32 (both.val[0]));
                    sums = vadd_f32 (sums, vget_low_f32 (both.val[1]));
                    sums = vadd_f32 (sums, vget_high_f32 (both.val[1]));
                }
                else
                {
                    sum += vgetq_lane_f32 (y, 0);
                    sum += vgetq_lane_f32 (y, 1);
                    sum += vgetq_lane_f32 (y, 2);
                    sum += vgetq_lane_f32 (y, 3);
                }
            }
            if (moving)
            {
                vst1_lane_f32 (&q.sum[k], sums, 0);
                vst1_lane_f32 (&q.held[k], sums, 1);
            }
            else q.sum[k] = sum;
        }
    }

#define FONIC_STEP(x, by, to) \
    "vadd.f64 " x ", " x ", " by "\n\tvcmpe.f64 " x ", d24\n\tvmrs APSR_nzcv, fpscr\n\tit ge\n\tvsubge.f64 " x ", " x ", d25\n\tvcvt.f32.f64 " to ", " x "\n\t"
#define FONIC_SEAM(x, by, at, s0, s1, s2, s3) \
    "vcmpe.f64 " x ", d24\n\tvmrs APSR_nzcv, fpscr\n\tblt 1f\n\tvldr " x ", [%[phase], " at "]\n\t" \
    FONIC_STEP (x, by, s0) FONIC_STEP (x, by, s1) FONIC_STEP (x, by, s2) FONIC_STEP (x, by, s3) "1:\n\t"
    // Four substeps of the phases of four samples, a vector for each step. The samples
    // take turns, because each addition has to wait for the one before it. The fixed
    // registers let a conversion write its lane without a trip through memory.
    static __attribute__((always_inline)) inline void substeps (double* phase, const double* inc, float32x4_t (&p)[4])
    {
        register float32x4_t a __asm__ ("q0");
        register float32x4_t b __asm__ ("q1");
        register float32x4_t c __asm__ ("q2");
        register float32x4_t d __asm__ ("q3");
        uint32_t last;
        __asm__ (".syntax unified\n\t"
                 "vldmia %[inc], {d20-d23}\n\t"
                 "vldmia %[phase], {d16-d19}\n\t"
                 "vadd.f64 d16, d16, d20\n\t" "vadd.f64 d17, d17, d21\n\t" "vadd.f64 d18, d18, d22\n\t" "vadd.f64 d19, d19, d23\n\t"
                 "vcvt.f32.f64 s0, d16\n\t" "vcvt.f32.f64 s1, d17\n\t" "vcvt.f32.f64 s2, d18\n\t" "vcvt.f32.f64 s3, d19\n\t"
                 "vadd.f64 d16, d16, d20\n\t" "vadd.f64 d17, d17, d21\n\t" "vadd.f64 d18, d18, d22\n\t" "vadd.f64 d19, d19, d23\n\t"
                 "vcvt.f32.f64 s4, d16\n\t" "vcvt.f32.f64 s5, d17\n\t" "vcvt.f32.f64 s6, d18\n\t" "vcvt.f32.f64 s7, d19\n\t"
                 "vadd.f64 d16, d16, d20\n\t" "vadd.f64 d17, d17, d21\n\t" "vadd.f64 d18, d18, d22\n\t" "vadd.f64 d19, d19, d23\n\t"
                 "vcvt.f32.f64 s8, d16\n\t" "vcvt.f32.f64 s9, d17\n\t" "vcvt.f32.f64 s10, d18\n\t" "vcvt.f32.f64 s11, d19\n\t"
                 "vadd.f64 d16, d16, d20\n\t" "vadd.f64 d17, d17, d21\n\t" "vadd.f64 d18, d18, d22\n\t" "vadd.f64 d19, d19, d23\n\t"
                 "vcvt.f32.f64 s12, d16\n\t" "vcvt.f32.f64 s13, d17\n\t" "vcvt.f32.f64 s14, d18\n\t" "vcvt.f32.f64 s15, d19\n\t"
                 // Only a phase that ends beyond the seam has crossed it. Go back and test every step.
                 "vpmax.f32 d24, d6, d7\n\tvpmax.f32 d24, d24, d24\n\tvmov.32 %[last], d24[0]\n\t"
                 "cmp %[last], #0x3f000000\n\tblt 2f\n\t"
                 "vmov.f64 d24, #0.5\n\tvmov.f64 d25, #1.0\n\t"
                 FONIC_SEAM ("d16", "d20", "#0", "s0", "s4", "s8", "s12")
                 FONIC_SEAM ("d17", "d21", "#8", "s1", "s5", "s9", "s13")
                 FONIC_SEAM ("d18", "d22", "#16", "s2", "s6", "s10", "s14")
                 FONIC_SEAM ("d19", "d23", "#24", "s3", "s7", "s11", "s15")
                 "2: vstmia %[phase], {d16-d19}\n\t"
                 : "=w" (a), "=w" (b), "=w" (c), "=w" (d), [last] "=&r" (last)
                 : [phase] "r" (phase), [inc] "r" (inc)
                 : "d16", "d17", "d18", "d19", "d20", "d21", "d22", "d23", "d24", "d25", "cc", "memory");
        p[0] = a; p[1] = b; p[2] = c; p[3] = d;
    }
#undef FONIC_SEAM
#undef FONIC_STEP

    // sumEdges for a group in which most samples have a corner in reach. At a
    // high pitch all of them do. The substeps of the four samples run side by side.
    template <bool moving>
    __attribute__((noinline))
    void sumGroup (Group& q, bool useTri, bool useSaw) const
    {
        const auto one = vdupq_n_f32 (1.0f), half = vdupq_n_f32 (0.5f);
        const auto tri = vld1q_f32 (q.triDt), saw = vld1q_f32 (q.sawDt);
        const auto triMask = vld1q_u32 (q.loopTri), sawMask = vld1q_u32 (q.loopSaw);
        const auto invTri = useTri ? divide (one, tri) : one, invSaw = useSaw ? divide (one, saw) : one;
        const auto triScale = vmulq_n_f32 (tri, 4.0f / 3.0f);
        const auto cube = [](float32x4_t a) { return vmulq_f32 (vmulq_f32 (a, a), a); };
        auto sum = vld1q_f32 (q.sum), held = moving ? vld1q_f32 (q.held) : one;
        for (int k = 0; k < 4; ++k)
            if (q.phase[k] >= 0.5) q.phase[k] -= 1.0;
        float32x4_t steps[4];
        for (int part = 0; part < 2; ++part)
        {
            substeps (q.phase, q.inc, steps);
            for (int j = 0; j < 4; ++j)
            {
                const auto phase = steps[j];
                const auto p = vabsq_f32 (phase);
                const auto sign = veorq_u32 (vreinterpretq_u32_f32 (phase), vreinterpretq_u32_f32 (p));
                auto triangle = one, ramp = one;
                if (useTri)
                {
                    const auto d = vabdq_f32 (p, vdupq_n_f32 (0.25f));
                    const auto opposite = vsubq_f32 (half, d);
                    const auto x = vmlsq_f32 (one, d, invTri);
                    const auto z = vmlsq_f32 (one, opposite, invTri);
                    const auto correction = vsubq_f32 (cube (x), only (below (opposite, tri), cube (z)));
                    const auto line = vmlsq_f32 (one, d, vdupq_n_f32 (4.0f));
                    triangle = only (triMask, vbslq_f32 (below (d, tri), vmlsq_f32 (line, correction, triScale), line));
                }
                if (useSaw)
                {
                    const auto twice = vaddq_f32 (p, p);
                    const auto x = vmulq_f32 (p, invSaw);
                    const auto delta = vsubq_f32 (x, p);
                    const auto curve = vmlsq_f32 (vaddq_f32 (delta, delta), x, x);
                    ramp = only (sawMask, vbslq_f32 (below (p, saw), curve, vsubq_f32 (one, twice)));
                }
                const auto weigh = [&](const Blend& b) {
                    auto term = useTri ? vmulq_f32 (triangle, vld1q_dup_f32 (&b.tri)) : vmulq_f32 (ramp, vld1q_dup_f32 (&b.saw));
                    if (useTri && useSaw) term = vmlaq_f32 (term, ramp, vld1q_dup_f32 (&b.saw));
                    return vreinterpretq_f32_u32 (veorq_u32 (sign, vreinterpretq_u32_f32 (term)));
                };
                sum = vaddq_f32 (sum, weigh (blend));
                if (moving) held = vaddq_f32 (held, weigh (heldBlend));
            }
        }
        vst1q_f32 (q.sum, sum);
        if (moving) vst1q_f32 (q.held, held);
    }
#endif

    // Keep the scalar fallback compact on ARM to limit instruction
    // cache conflicts with the retrigger and pan paths.
    float edgeSum (double pd, float sum, bool loopTri, bool loopSaw) const
    {
#if defined(__arm__) && defined(__ARM_NEON) && !defined(__ARM_FEATURE_FMA)
        if (neonMode())
        {
            Group q;
            q.phase[0] = pd;
            q.inc[0] = step.inc;
            q.triDt[0] = step.triDt;
            q.sawDt[0] = step.sawDt;
            q.sum[0] = sum;
            q.loopTri[0] = loopTri;
            q.loopSaw[0] = loopSaw;
            sumEdges<false> (q, 0, 1);
            return q.sum[0];
        }
#endif
        const float triDt = step.triDt, sawDt = step.sawDt;
        const double incD = step.inc;
        const float invTriDt = loopTri ? 1.0f / triDt : 0.0f;
        const float invSawDt = loopSaw ? 1.0f / sawDt : 0.0f;
        // Reduce before rounding to float. Narrow saw corrections would
        // otherwise magnify a tiny phase error just below one full turn.
        if (pd >= 0.5) pd -= 1.0;
        // At the widest saw correction the two half-cycle parabolas
        // cover the whole period. There is no uncorrected ramp to test.
        if (loopTri && loopSaw && sawDt == 0.5f)
        {
#if defined(__arm__) && defined(__ARM_NEON) && defined(__GNUC__) && !defined(__clang__)
#pragma GCC unroll 1
#endif
            for (int k = 0; k < oversample; ++k)
            {
                pd += incD;
                if (pd >= 0.5) pd -= 1.0;
                const float p = std::fabs ((float) pd);
                const float x = p + p;
                const float term = blend.tri * triangleRamp (p, triDt, invTriDt) + blend.saw * (x - x * x);
                sum += pd < 0.0 ? -term : term;
            }
            return sum;
        }
#if defined(__arm__) && defined(__ARM_NEON) && defined(__GNUC__) && !defined(__clang__)
#pragma GCC unroll 1
#endif
        for (int k = 0; k < oversample; ++k)
        {
            pd += incD;
            if (pd >= 0.5) pd -= 1.0;
            const float p = std::fabs ((float) pd);
            float term = 0.0f;
            if (loopTri) term = blend.tri * triangleRamp (p, triDt, invTriDt);
            if (loopSaw) term += blend.saw * sawRamp (p, sawDt, invSawDt);
            sum += pd < 0.0 ? -term : term;
        }
        return sum;
    }

#if defined(__arm__) && defined(__ARM_NEON) && !defined(__ARM_FEATURE_FMA)
    // The folded sine of sinUnitPhase and the boxcar loss of sineScale.
    static float32x4_t sineOf (float32x4_t c)
    {
        const auto constant = [](float x) { return vdupq_n_f32 (x); };
        const auto one = constant (1.0f);
        const auto folded = vbslq_f32 (below (constant (0.25f), c), vsubq_f32 (constant (0.5f), c), c);
        const auto t = vbslq_f32 (below (constant (0.75f), c), vsubq_f32 (c, one), folded);
        const auto x = vmulq_n_f32 (t, twoPi);
        const auto x2 = vmulq_f32 (x, x);
        auto a = vmlaq_f32 (constant (sineC3), x2, constant (sineC4));
        a = vmlaq_f32 (constant (sineC2), x2, a);
        a = vmlaq_f32 (constant (sineC1), x2, a);
        return vmulq_f32 (x, vmlaq_f32 (one, x2, a));
    }

    static float32x4_t scaleOf (float32x4_t turns)
    {
        const auto constant = [](float x) { return vdupq_n_f32 (x); };
        const auto h = vmulq_n_f32 (turns, pi);
        const auto u = vmulq_f32 (h, h);
        auto b = vmlsq_f32 (constant (scaleC4), u, constant (scaleC5));
        b = vmlaq_f32 (constant (scaleC3), u, b);
        b = vmlaq_f32 (constant (scaleC2), u, b);
        b = vmlaq_f32 (constant (scaleC1), u, b);
        return vmlaq_f32 (constant (1.0f), u, b);
    }

    // One sample of phase, and its centre. Below this phase nothing wraps within
    // four samples up to hz. One substep in reserve covers the rounding.
    double roomFor (float hz) const { return 1.0 - (double) hz * invSrOversampleD * (4 * oversample + 1); }
    static float advancePhase (double& phase, double inc, bool wrap)
    {
        const double mid = phase + 4.5 * inc;
        const double end = phase + inc * (double) oversample;
        phase = wrap && end >= 1.0 ? end - 1.0 : end;
        return (float) (wrap && mid >= 1.0 ? mid - 1.0 : mid);
    }

    // Phase is sequential in double. Evaluate the folded sine and
    // eight-step boxcar polynomials for four centres at a time.
    int renderBassGroup (float* dst, const float* freq, int count, float limit, float gain)
    {
        const auto zero = vdupq_n_f32 (0.0f);
        uint32_t limitBits;
        std::memcpy (&limitBits, &limit, sizeof limitBits);
        const double room = roomFor (limit);
        int i = 0;
        double phase = oscPhase;
        for (; i + 4 <= count; i += 4)
        {
            const auto hz = vld1q_f32 (freq + i);
            const auto bits = vreinterpretq_u32_f32 (hz);
            const auto most = vpmax_u32 (vget_low_u32 (bits), vget_high_u32 (bits));
            if (vget_lane_u32 (vpmax_u32 (most, most), 0) > limitBits) break;
            const auto advance = [&](int k, bool wrap) { return advancePhase (phase, (double) freq[i + k] * invSrOversampleD, wrap); };
            float32x4_t c;
            if (phase < room) c = float32x4_t { advance (0, false), advance (1, false), advance (2, false), advance (3, false) };
            else c = float32x4_t { advance (0, true), advance (1, true), advance (2, true), advance (3, true) };
            const auto avg = vmlaq_f32 (zero, sineOf (c), scaleOf (vmulq_n_f32 (hz, invSrOversample)));
            const auto mixed = vmulq_f32 (vmulq_n_f32 (avg, gain), vld1q_f32 (dst + i));
            vst1q_f32 (dst + i, vmulq_n_f32 (vmulq_n_f32 (mixed, oscVelGain), oscGain));
        }
        oscPhase = phase;
        return i;
    }

    // The triangle's correction width of updateOscStep.
    static float32x4_t triWidthOf (float32x4_t f)
    {
        const auto constant = [](float x) { return vdupq_n_f32 (x); };
        const auto one = constant (1000.0f);
        const auto second = below (constant (2000.0f), f), third = below (constant (3000.0f), f);
        const auto start = vaddq_f32 (vaddq_f32 (one, only (second, one)), only (third, one));
        const auto u = divide (vsubq_f32 (f, start), vaddq_f32 (one, only (third, one)));
        const auto base = vbslq_f32 (third, constant (triWidths[2]), vbslq_f32 (second, constant (triWidths[1]), constant (triWidths[0])));
        const auto rise = vbslq_f32 (third, constant (triWidths[3] - triWidths[2]),
                                     vbslq_f32 (second, constant (triWidths[2] - triWidths[1]), constant (triWidths[1] - triWidths[0])));
        const auto between = vbslq_f32 (below (one, f), vmlaq_f32 (base, rise, u), constant (triWidths[0]));
        return vbslq_f32 (below (f, constant (5000.0f)), between, constant (triWidths[3]));
    }

    // fundamentalGain for four pitches, and for both blends while the waveform moves. They share the logarithm
    // and the place on the curves. Forced inline, because the SP-16's GCC otherwise calls it for every group.
    template <bool moving>
    __attribute__((always_inline)) inline
    void gainsOf (float32x4_t f, float32x4_t& gain, float32x4_t& held) const
    {
        const auto constant = [](float x) { return vdupq_n_f32 (x); };
        const auto one = constant (1.0f);
        const auto bits = vreinterpretq_u32_f32 (vmaxq_f32 (constant (300.0f), vminq_f32 (f, constant (20000.0f))));
        const auto exponent = vcvtq_f32_s32 (vsubq_s32 (vreinterpretq_s32_u32 (vshrq_n_u32 (bits, 23)), vdupq_n_s32 (127)));
        const auto m = vreinterpretq_f32_u32 (vorrq_u32 (vandq_u32 (bits, vdupq_n_u32 (0x007fffffu)), vdupq_n_u32 (0x3f800000u)));
        const auto z = divide (vsubq_f32 (m, one), vaddq_f32 (m, one));
        const auto z2 = vmulq_f32 (z, z);
        auto series = vmlaq_f32 (constant (1.0f / 7.0f), z2, constant (1.0f / 9.0f));
        series = vmlaq_f32 (constant (0.2f), z2, series);
        series = vmlaq_f32 (constant (1.0f / 3.0f), z2, series);
        series = vmlaq_f32 (one, z2, series);
        const auto lf = vmlaq_f32 (exponent, vmulq_n_f32 (z, 2.88539008f), series);

        // The logarithm lies between 8 and 16. Compare it and read its
        // quarter octave as an integer, with one transfer for both ends.
        const auto bitsOf = vreinterpretq_u32_f32 (lf);
        auto low = vpmin_u32 (vget_low_u32 (bitsOf), vget_high_u32 (bitsOf));
        auto high = vpmax_u32 (vget_low_u32 (bitsOf), vget_high_u32 (bitsOf));
        const auto ends = vreinterpret_u64_u32 (vtrn_u32 (vpmin_u32 (low, low), vpmax_u32 (high, high)).val[0]);
        const uint64_t range = vget_lane_u64 (ends, 0);
        const uint32_t first = (uint32_t) range, last = (uint32_t) (range >> 32);
        const GainCurves& table = gainCurves();
        const auto knot = [&](int i) { uint32_t b; std::memcpy (&b, &table.span.points[i].value, sizeof b); return b; };
        int i = table.start[(first & 0x007fffffu) >> 18];
        if (first > knot (i + 1)) ++i;
        float32x4_t primary, second = one, primaryHeld = one;
        if (i < 7 && last > knot (i + 1))
        {
            // A knot falls between these pitches. Each reads its own piece of the curves.
            uint32_t at[4];
            vst1q_u32 (at, bitsOf);
            for (auto& a : at)
            {
                const uint32_t start = table.start[(a & 0x007fffffu) >> 18];
                a = start + (a > knot ((int) start + 1));
            }
            const auto pieces = [&at](const GainCurves::Curve& c) {
                return vuzpq_f32 (vcombine_f32 (vld1_f32 (&c.points[at[0]].value), vld1_f32 (&c.points[at[1]].value)),
                                  vcombine_f32 (vld1_f32 (&c.points[at[2]].value), vld1_f32 (&c.points[at[3]].value)));
            };
            const auto span = pieces (table.span);
            const auto t = divide (vmaxq_f32 (vsubq_f32 (lf, span.val[0]), constant (0.0f)), span.val[1]);
            const auto lookup = [&](int curve) { const auto p = pieces (table.curves[curve]); return vmlaq_f32 (p.val[0], p.val[1], t); };
            primary = lookup (blend.primaryCurve);
            if (moving) primaryHeld = lookup (heldBlend.primaryCurve);
            if (! blend.single || (moving && ! heldBlend.single)) second = lookup (1);
        }
        else
        {
            const auto& span = table.span.points[i];
            const auto t = divide (vmaxq_f32 (vsubq_f32 (lf, vld1q_dup_f32 (&span.value)), constant (0.0f)), vld1q_dup_f32 (&span.delta));
            const auto lookup = [&](int curve) {
                const auto p = vld1_f32 (&table.curves[curve].points[i].value);
                return vmlaq_lane_f32 (vdupq_lane_f32 (p, 0), t, p, 1);
            };
            primary = lookup (blend.primaryCurve);
            if (moving) primaryHeld = lookup (heldBlend.primaryCurve);
            if (! blend.single || (moving && ! heldBlend.single)) second = lookup (1);
        }
        const auto gainOf = [&](const Blend& b, float32x4_t db) {
            if (! b.single) db = vmlaq_n_f32 (vmulq_n_f32 (second, b.tri), db, b.primaryWeight);
            const auto x = vmulq_n_f32 (db, 0.16609640f);
            const auto octave = vcgeq_u32 (vreinterpretq_u32_f32 (vaddq_f32 (x, constant (0.5f))), vreinterpretq_u32_f32 (one));
            const auto e = vsubq_f32 (x, only (octave, one));
            auto g = vmlaq_f32 (constant (expC5), e, constant (expC6));
            g = vmlaq_f32 (constant (expC4), e, g);
            g = vmlaq_f32 (constant (expC3), e, g);
            g = vmlaq_f32 (constant (expC2), e, g);
            g = vmlaq_f32 (constant (expC1), e, g);
            g = vmlaq_f32 (one, e, g);
            return vaddq_f32 (g, only (octave, g));
        };
        gain = gainOf (blend, primary);
        if (moving) held = gainOf (heldBlend, primaryHeld);
    }

    // The oscillator, four samples at a time. The phase advances in order and in
    // double, everything else runs in lanes with the operations of updateOscStep
    // and processOscillator. Only a sample within reach of a corner needs substeps.
    // While the waveform moves, one pass renders both blends and glides between them.
    // The last octave before Nyquist, where the level fades out, has its own copy.
    template <bool moving, bool fading = false>
    __attribute__((noinline))
    int renderGroups (float* dst, const float* freq, int count, float gainNow, float gainHeld)
    {
        const auto constant = [](float x) { return vdupq_n_f32 (x); };
        const auto zero = constant (0.0f);
        auto least = vld1q_f32 (freq), most = least;
        for (int i = 4; i + 4 <= count; i += 4)
        {
            const auto f = vld1q_f32 (freq + i);
            least = vminq_f32 (least, f);
            most = vmaxq_f32 (most, f);
        }
        const auto low = vpmin_f32 (vget_low_f32 (least), vget_high_f32 (least)), high = vpmax_f32 (vget_low_f32 (most), vget_high_f32 (most));
        const float lowest = vget_lane_f32 (vpmin_f32 (low, low), 0), highest = vget_lane_f32 (vpmax_f32 (high, high), 0);
        if (! (lowest >= 0.0f)) return 0;
        if (! fading && highest > fadeStart) return renderGroups<moving, true> (dst, freq, count, gainNow, gainHeld);

        const Blend& before = moving ? heldBlend : blend;
        const bool useSine = blend.sine > 0.0f || before.sine > 0.0f;
        const bool useTri = blend.tri > 0.0f || before.tri > 0.0f;
        const bool useSaw = blend.saw > 0.0f || before.saw > 0.0f;
        const bool steady = lowest == highest;
        const bool flat = highest <= std::min (blend.flatLimit, before.flatLimit);
        auto curve = zero, heldCurve = zero;
        if (flat)
        {
            curve = constant (fundamentalGain (blend, blend.flatLimit));
            if (moving) heldCurve = constant (fundamentalGain (before, before.flatLimit));
        }
        auto scale = zero, triDt = zero, triMargin = zero, sawDt = zero, sawMargin = zero, fade = zero;
        auto heard = vdupq_n_u32 (0u);
        double inc0 = 0.0, inc1 = 0.0, inc2 = 0.0, inc3 = 0.0;
        double phase = oscPhase;
        const double room = roomFor (highest);
        int i = 0;
        for (; i + 4 <= count; i += 4)
        {
            if (i == 0 || ! steady)
            {
                const auto incOf = [&](int k) { return (double) (fading ? std::min (freq[i + k], maxOscFreq) : freq[i + k]) * invSrOversampleD; };
                inc0 = incOf (0);
                inc1 = incOf (1);
                inc2 = incOf (2);
                inc3 = incOf (3);
                auto hz = vld1q_f32 (freq + i);
                if (fading)
                {
                    hz = vminq_f32 (hz, constant (maxOscFreq));
                    const auto x = divide (vmaxq_f32 (vsubq_f32 (hz, constant (fadeStart)), zero), constant (fadeDenom));
                    heard = below (x, constant (1.0f));
                    fade = only (heard, vmlsq_f32 (constant (1.0f), vmulq_f32 (x, x), vsubq_f32 (constant (3.0f), vaddq_f32 (x, x))));
                }
                const auto turns = vmulq_n_f32 (hz, invSrOversample);
                if (useSine) scale = scaleOf (turns);
                const auto width = vmulq_n_f32 (vmaxq_f32 (turns, constant (1.0e-6f)), (float) oversample);
                if (useSaw)
                {
                    sawDt = vminq_f32 (vmulq_f32 (width, vmlaq_f32 (constant (0.79f), hz, constant (1.0f / 5600.0f))), constant (0.5f));
                    sawMargin = vmlaq_f32 (sawDt, turns, constant (3.5f));
                }
                if (useTri)
                {
                    triDt = vminq_f32 (vmulq_f32 (width, highest <= 1000.0f ? constant (triWidths[0]) : triWidthOf (hz)), constant (0.5f));
                    triMargin = vmlaq_f32 (triDt, turns, constant (3.5f));
                }
                if (! flat) gainsOf<moving> (hz, curve, heldCurve);
            }

            const double phase0 = phase;
            double phase1, phase2, phase3;
            const auto advance = [&phase](double inc, bool wrap) { return advancePhase (phase, inc, wrap); };
            float32x4_t centre;
            if (fading)
            {
                // The inaudible band can span up to 64 turns in one sample.
                const auto turn = [&phase](double inc) {
                    const double mid = phase + 4.5 * inc;
                    const double end = phase + inc * (double) oversample;
                    phase = end - (double) (int) end;
                    return (float) (mid >= 1.0 ? mid - 1.0 : mid);
                };
                const float a = turn (inc0); phase1 = phase;
                const float b = turn (inc1); phase2 = phase;
                const float c = turn (inc2); phase3 = phase;
                centre = float32x4_t { a, b, c, turn (inc3) };
            }
            else if (phase < room)
            {
                const float a = advance (inc0, false); phase1 = phase;
                const float b = advance (inc1, false); phase2 = phase;
                const float c = advance (inc2, false); phase3 = phase;
                centre = float32x4_t { a, b, c, advance (inc3, false) };
            }
            else
            {
                const float a = advance (inc0, true); phase1 = phase;
                const float b = advance (inc1, true); phase2 = phase;
                const float c = advance (inc2, true); phase3 = phase;
                centre = float32x4_t { a, b, c, advance (inc3, true) };
            }

            // A linear ramp averages exactly to its centre.
            auto sum = zero, held = zero;
            if (useTri || useSaw)
            {
                const auto distance = vabdq_f32 (centre, constant (0.5f));
                auto loopSaw = vdupq_n_u32 (0u), loopTri = loopSaw;
                if (useSaw)
                {
                    loopSaw = below (vsubq_f32 (constant (0.5f), distance), sawMargin);
                    const auto line = vreinterpretq_f32_u32 (vbicq_u32 (vreinterpretq_u32_f32 (vsubq_f32 (constant (1.0f), vaddq_f32 (centre, centre))), loopSaw));
                    sum = vmlaq_n_f32 (sum, line, blend.saw * 8.0f);
                    if (moving) held = vmlaq_n_f32 (held, line, before.saw * 8.0f);
                }
                if (useTri)
                {
                    loopTri = below (vabdq_f32 (distance, constant (0.25f)), triMargin);
                    const auto up = vmulq_n_f32 (centre, 4.0f);
                    auto line = vbslq_f32 (below (centre, constant (0.75f)), vsubq_f32 (constant (2.0f), up), vsubq_f32 (up, constant (4.0f)));
                    line = vbslq_f32 (below (centre, constant (0.25f)), up, line);
                    line = vreinterpretq_f32_u32 (vbicq_u32 (vreinterpretq_u32_f32 (line), loopTri));
                    sum = vmlaq_n_f32 (sum, line, blend.tri * 8.0f);
                    if (moving) held = vmlaq_n_f32 (held, line, before.tri * 8.0f);
                }
                if (fading)
                {
                    loopSaw = vandq_u32 (loopSaw, heard);
                    loopTri = vandq_u32 (loopTri, heard);
                }
                const auto reached = vmovn_u32 (vorrq_u32 (loopSaw, loopTri));
                if (uint32_t lanes = vget_lane_u32 (vreinterpret_u32_u8 (vmovn_u16 (vcombine_u16 (reached, reached))), 0))
                {
                    Group q;
                    q.phase[0] = phase0; q.phase[1] = phase1; q.phase[2] = phase2; q.phase[3] = phase3;
                    q.inc[0] = inc0; q.inc[1] = inc1; q.inc[2] = inc2; q.inc[3] = inc3;
                    vst1q_f32 (q.triDt, triDt);
                    vst1q_f32 (q.sawDt, sawDt);
                    vst1q_f32 (q.sum, sum);
                    if (moving) vst1q_f32 (q.held, held);
                    vst1q_u32 (q.loopTri, loopTri);
                    vst1q_u32 (q.loopSaw, loopSaw);
                    // One bit for each sample. One or two samples cost less by themselves.
                    lanes &= 0x01010101u;
                    lanes &= lanes - 1u;
                    if (lanes & (lanes - 1u)) sumGroup<moving> (q, useTri, useSaw);
                    else sumEdges<moving> (q, 0, 4);
                    sum = vld1q_f32 (q.sum);
                    if (moving) held = vld1q_f32 (q.held);
                }
            }

            const auto sine = useSine ? sineOf (centre) : zero;
            const auto envelope = vld1q_f32 (dst + i);
            const auto finish = [&](const Blend& b, float32x4_t edges, float32x4_t correction, float gain) {
                const auto average = useSine ? vmulq_f32 (vmulq_n_f32 (sine, b.sine), scale) : zero;
                auto y = vmulq_f32 (vmlaq_n_f32 (average, edges, 1.0f / (float) oversample), correction);
                if (fading) y = vreinterpretq_f32_u32 (vandq_u32 (heard, vreinterpretq_u32_f32 (vmulq_f32 (y, fade))));
                return vmulq_n_f32 (vmulq_n_f32 (vmulq_f32 (y, envelope), oscVelGain), gain);
            };
            auto out = finish (blend, sum, curve, gainNow);
            if (moving)
            {
                const auto earlier = finish (before, held, heldCurve, gainHeld);
                out = vmlaq_f32 (earlier, tickRamp (i), vsubq_f32 (out, earlier));
            }
            vst1q_f32 (dst + i, out);
        }
        oscPhase = phase;
        return i;
    }

    // Four samples' places in the current control tick, from 0 to 1.
    float32x4_t tickRamp (int i) const
    {
        const float32x4_t steps = { 0.0f, 1.0f, 2.0f, 3.0f };
        return vmulq_n_f32 (vaddq_f32 (vdupq_n_f32 ((float) (ctlPhase + i)), steps), 1.0f / controlBlockSize);
    }
#endif

    // A sine in the flat bass region needs neither edge design nor a
    // frequency-dependent gain lookup. Leave the general step cache intact
    // for a sweep that crosses the boundary in either direction.
#if defined(__arm__) && defined(__ARM_NEON) && !defined(__ARM_FEATURE_FMA)
    __attribute__((noinline))
#endif
    int renderBassSine (float* dst, const float* freq, int count)
    {
        const float limit = std::min (blend.flatLimit, fadeStart);
        const float gain = dbToGain (sineBassDb);
        int i = 0;
#if defined(__arm__) && defined(__ARM_NEON) && !defined(__ARM_FEATURE_FMA)
        if (count >= 4 && freq[0] <= limit && neonMode())
            i = renderBassGroup (dst, freq, count, limit, gain);
#endif
        double phase = oscPhase;
        for (; i < count && freq[i] <= limit; ++i)
        {
            const float f = std::max (0.0f, freq[i]);
            const double inc = (double) f * invSrOversampleD;
            const double mid = phase + 4.5 * inc;
            const double end = phase + inc * (double) oversample;
            phase = end >= 1.0 ? end - 1.0 : end;
            const float centre = (float) (mid >= 1.0 ? mid - 1.0 : mid);
            const float avg = sinUnitPhase (centre) * sineScale (f * invSrOversample);
            dst[i] = (avg + 0.0f) * gain * dst[i] * oscVelGain * oscGain;
        }
        oscPhase = phase;
        return i;
    }

    float processOscillator (float freqHz)
    {
        if (step.freq != freqHz) updateOscStep (clampLocal (freqHz, 0.0f, maxOscFreq));
        const double p0d = oscPhase;
        const double incD = step.inc;
        const double end = p0d + incD * (double) oversample;
        // The inaudible band can span up to 64 turns in one sample.
        if (step.silent)
        {
            oscPhase = end - (double) (int) end;
            return 0.0f;
        }
        oscPhase = end >= 1.0 ? end - 1.0 : end;

        // A boxcar spans +/- 3.5 steps about the midpoint. Reduce in
        // double before rounding so wraparound does not lose phase bits.
        const double mid = p0d + 4.5 * incD;
        const float centre = (float) (mid >= 1.0 ? mid - 1.0 : mid);
        const float sineAvg = blend.sine > 0.0f ? blend.sine * sinUnitPhase (centre) * step.sineScale : 0.0f;

        float sum = 0.0f;
        if (blend.edges)
        {
            // A linear ramp averages exactly to its centre. Only the shapes
            // whose eight samples can reach a correction need substeps.
            const float distance = std::fabs (centre - 0.5f);
            bool loopSaw = blend.saw > 0.0f, loopTri = blend.tri > 0.0f;
            if (loopSaw && 0.5f - distance >= step.sawMargin)
            {
                sum = blend.saw * 8.0f * (1.0f - 2.0f * centre);
                loopSaw = false;
            }
            if (loopTri && std::fabs (distance - 0.25f) >= step.triMargin)
            {
                const float ramp = centre < 0.25f ? 4.0f * centre :
                                   (centre < 0.75f ? 2.0f - 4.0f * centre : 4.0f * centre - 4.0f);
                sum += blend.tri * 8.0f * ramp;
                loopTri = false;
            }
            if (loopSaw || loopTri)
                sum = edgeSum (p0d, sum, loopTri, loopSaw);
        }

        return (sineAvg + sum * (1.0f / (float) oversample)) * compCacheGain * step.fade;
    }

    // Fundamental-level correction in dB, interpolated over log2(frequency) between the measured points.
    struct GainCurves
    {
        // Keep a gain and its slope together. One 32-byte line
        // covers four intervals. The last interval has unit width.
        struct Curve
        {
            struct { float value, delta; } points[8];
        };
        Curve curves[3], span; // sine, triangle, saw; and the knots
        // Each quarter octave from log2 8 to 14.5 contains at most
        // one boundary. Build the starting intervals from the knots.
        unsigned char start[26];
    };

    static const GainCurves& gainCurves()
    {
        alignas (32) static constexpr GainCurves table = [] {
            constexpr float knots[] = { 8.2288187f, 9.9657843f, 11.5507468f, 12.2877124f, 12.9657843f, 13.5507468f, 13.9657843f, 14.2877124f }; // log2 of 300..20000 Hz
            constexpr float sineDb[] = { sineBassDb, sineBassDb, 0.06f, 0.06f, 0.06f, 0.07f, 0.11f, 0.18f };
            constexpr float triDb[]  = { 0.06f, 0.06f, 0.43f, 0.94f, 1.33f, 2.74f, 5.12f, 7.91f };
            constexpr float sawDb[]  = { 0.15f, 0.42f, 1.56f, 3.43f, 5.21f, 7.10f, 7.15f, 7.21f };
            GainCurves t {};
            const auto fill = [] (GainCurves::Curve& c, const float* values, float last) {
                for (int k = 0; k < 8; ++k)
                {
                    c.points[k].value = values[k];
                    c.points[k].delta = k < 7 ? values[k + 1] - values[k] : last;
                }
            };
            fill (t.curves[0], sineDb, 0.0f);
            fill (t.curves[1], triDb, 0.0f);
            fill (t.curves[2], sawDb, 0.0f);
            fill (t.span, knots, 1.0f);
            for (int j = 0; j < 26; ++j)
                while (t.start[j] < 6 && 8.0f + 0.25f * (float) j > knots[t.start[j] + 1])
                    ++t.start[j];
            return t;
        }();
        return table;
    }

    static float fundamentalGain (const Blend& b, float freq)
    {
        const GainCurves& table = gainCurves();
        const auto& knots = table.span.points;
        const float lf = fastLog2 (std::max (300.0f, std::min (freq, 20000.0f)));
        // Below the 3 kHz knot, sine and triangle each have just
        // one slope after their flat bass segment. No table search or
        // octave shift is needed for the sub-decibel correction.
        if (b.single && b.primaryCurve < 2 && lf <= knots[2].value)
        {
            const float t = std::max (lf - knots[1].value, 0.0f) / knots[1].delta;
            const auto& p = table.curves[b.primaryCurve].points[1];
            return exp2Fraction ((p.value + p.delta * t) * 0.16609640f);
        }
        int i = table.start[(int) (lf * 4.0f) - 32];
        if (lf > knots[i + 1].value) ++i;

        const float t = std::max (lf - knots[i].value, 0.0f) / knots[i].delta;
        const auto lookup = [&, i, t] (int curve) { const auto& p = table.curves[curve].points[i]; return p.value + p.delta * t; };
#if defined(__arm__) && !defined(__ARM_FEATURE_FMA)
        // ARMv7 VFPv3 rounds both products separately.
        float db = lookup (b.primaryCurve);
        if (! b.single) db = b.tri * lookup (1) + b.primaryWeight * db;
#else
        // Preserve the original accumulation order when a compiler
        // can fuse the second product with the running sum.
        float db = 0.0f;
        if (b.sine > 0.0f) db += b.sine * lookup (0);
        if (b.tri > 0.0f)  db += b.tri * lookup (1);
        if (b.saw > 0.0f)  db += b.saw * lookup (2);
#endif
        // All corrections are positive and at most 7.91 dB. The
        // nearest octave is 0 or 1. Use fastExp2's exact rounding.
        const float x = db * 0.16609640f;
        const bool octave = x + 0.5f >= 1.0f;
        const float gain = exp2Fraction (octave ? x - 1.0f : x);
        return octave ? gain + gain : gain;
    }

    static void smoothBlock (float& state, float target, float coef)
    {
        if (state == target) return;
        state += (target - state) * coef;
        if (state > -1e-20f && state < 1e-20f) state = 0.0f;
    }

    // When a control pole stalls just short of a hard pan or noise
    // solo, use the exact endpoint. Keep the normal glide until then.
    static void smoothBalance (float& state, float target, float coef)
    {
        const float before = state;
        smoothBlock (state, target, coef);
        if (state == before && std::fabs (target) == 1.0f) state = target;
    }

    // One control-tick step of every block-smoothed parameter, with the precomputed
    // whole-tick coefficient (the old end-of-block step, now tick-aligned so odd host
    // splits cannot change the trajectory).
    void advanceControlTick()
    {
        const float coef = smoothCoefBlock;
        smoothBlock (sWave, params.oscWave, coef);
        smoothBlock (sFiltMode, params.noiseFiltMode, coef);
        smoothBlock (sModRate, effectiveModRate(), coef);
        smoothBlock (sCutoff, params.noiseFiltFreq, coef);
        smoothBlock (sQ, params.noiseQ, coef);
        smoothBalance (sMix, params.mix, coef);
        // A glide down to 1% can stall just above the bypass
        // threshold. Take the final step when the float stops moving.
        const float oldDist = sDist;
        smoothBlock (sDist, params.distort, coef);
        if (sDist == oldDist) sDist = params.distort;
        smoothBlock (sEqFreq, params.eqFreq, coef);
        // Landing just below the half-dB threshold would leave the
        // equalizer bypassed indefinitely after a live edit.
        const float before = sEqGain;
        smoothBlock (sEqGain, params.eqGainDb, coef);
        if (sEqGain == before) sEqGain = params.eqGainDb;
        smoothBlock (sLevel, params.levelDb, coef);
        // The finite-precision pole can stall just above the mute detent.
        if (params.levelDb <= -60.0f && sLevel < -59.99f) sLevel = -60.0f;
        smoothBalance (sPan, params.pan, coef);
        // Pitch targets are chased per sample in renderFrequencies straight from params (as the
        // pre-tick engine did): a per-sample pole is split-invariant by construction, and
        // chasing the live target keeps knob moves sample-aligned with the reference.
    }

#if defined(__arm__) && defined(__ARM_NEON)
    // One lane per channel. ARMv7 NEON always rounds to nearest and flushes
    // subnormals, so other FP modes use the scalar mixer.
    static bool neonMode()
    {
        uint32_t fpscr;
        __asm__ volatile ("vmrs %0, fpscr" : "=r" (fpscr));
        return (fpscr & (7u << 22)) == (1u << 24);
    }

    template <bool driveOn, bool strong>
    void mixStereo (float* outL, float* outR, int count, const float* oscillator, const float* noiseGain)
    {
        uint32x2_t rng = { noiseStateL, noiseStateR };
        float32x2_t ic1 = vld1_f32 (nfZ1), ic2 = vld1_f32 (nfZ2);
        float32x2_t z1 = vld1_f32 (eqZ1), z2 = vld1_f32 (eqZ2);
        const float32x2_t gains = { gainL, gainR };
        const auto one = vdup_n_f32 (1.0f);
        // Load both lanes once. Vector operands let the A9 compiler
        // keep coefficients in NEON registers across the sample loop.
        const bool useEq = eqOn;
        const float limit = strong ? 1.0f : shaper.limit;
        const auto high = vdup_n_f32 (limit), low = vdup_n_f32 (-limit);
        const auto damping = vld1_dup_f32 (&svfDamping);
        const auto a2 = vld1_dup_f32 (&svfA2);
        const auto g = vld1_dup_f32 (&svfG);
        const auto inputWeight = vld1_dup_f32 (&svfCIn);
        const auto bandWeight = vld1_dup_f32 (&svfCV1);
        const auto lowWeight = vld1_dup_f32 (&svfCV2);
        const auto eqDamp = vld1_dup_f32 (&eqDamping);
        const auto eqCoef = vld1_dup_f32 (&eqA2);
        const auto eqInc = vld1_dup_f32 (&eqStep);
        const auto wet = vld1_dup_f32 (&eqWet);
        const auto correction = vld1_dup_f32 (&shaper.correction);
        const auto drive = vld1_dup_f32 (&shaper.drive);
        const auto makeup = vld1_dup_f32 (&shaper.gain);
        const auto bias = vld1_dup_f32 (&shaper.bias);
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC unroll 2
#endif
        for (int i = 0; i < count; ++i)
        {
            rng = vmla_u32 (vdup_n_u32 (1013904223u), rng, vdup_n_u32 (1664525u));
            const auto noise = vsub_f32 (vcvt_n_f32_u32 (vshr_n_u32 (rng, 9), 22), one);
            const auto delta = vmul_f32 (vmls_f32 (vsub_f32 (noise, ic2), ic1, damping), a2);
            const auto v1 = vadd_f32 (ic1, delta);
            const auto lowDelta = vmul_f32 (v1, g);
            const auto v2 = vadd_f32 (ic2, lowDelta);
            ic1 = vadd_f32 (ic1, vadd_f32 (delta, delta));
            ic2 = vadd_f32 (ic2, vadd_f32 (lowDelta, lowDelta));
            const auto filtered = vmla_f32 (vmla_f32 (vmul_f32 (noise, inputWeight), v1, bandWeight), v2, lowWeight);
            auto x = vmla_f32 (vld1_dup_f32 (oscillator + i), filtered, vld1_dup_f32 (noiseGain + i));

            if (driveOn)
            {
                const auto in = vmul_f32 (x, vdup_n_f32 (1.0f / 0.303f));
                const auto offset = vdup_n_f32 (1.0f / 3.0f);
                const auto biased = vsub_f32 (strong ? vmul_f32 (in, drive) : in, offset);
                const auto xc = vmax_f32 (low, vmin_f32 (biased, high));
                const auto curve = vmls_f32 (vabs_f32 (xc), xc, xc);
                if (strong)
                    x = vmul_f32 (vmla_f32 (vdup_n_f32 (11.0f / 27.0f), xc, vadd_f32 (curve, one)), correction);
                else
                    x = vmul_f32 (vsub_f32 (vmul_f32 (xc, vmla_f32 (one, curve, drive)), bias), makeup);
                x = vmul_f32 (x, vdup_n_f32 (0.303f));
            }
            if (useEq)
            {
                const auto eqDelta = vmul_f32 (vmls_f32 (vsub_f32 (x, z2), z1, eqDamp), eqCoef);
                const auto band = vadd_f32 (z1, eqDelta);
                z1 = vadd_f32 (z1, vadd_f32 (eqDelta, eqDelta));
                z2 = vmla_f32 (z2, band, eqInc);
                x = vmla_f32 (x, band, wet);
            }
            x = vmul_f32 (x, gains);
            vst1_lane_f32 (outL + i, x, 0);
            vst1_lane_f32 (outR + i, x, 1);
        }
        noiseStateL = vget_lane_u32 (rng, 0);
        noiseStateR = vget_lane_u32 (rng, 1);
        vst1_f32 (nfZ1, ic1);
        vst1_f32 (nfZ2, ic2);
        vst1_f32 (eqZ1, z1);
        vst1_f32 (eqZ2, z2);
    }

    // The chain of the mixers below, one stage at a time over the span and in
    // place: the filter and the equalizer feed back from sample to sample and
    // take one lane per channel, the drive and the gains take four samples.
    // With `gliding`, the weights of each stage move through the control tick.
    template <bool stereo, bool gliding>
    void addNoise (float* outL, float* outR, int count, const float* noiseGain)
    {
        uint32x2_t rng = { noiseStateL, noiseStateR };
        float32x2_t ic1 = vld1_f32 (nfZ1), ic2 = vld1_f32 (nfZ2);
        const auto one = vdup_n_f32 (1.0f);
        const auto damping = vld1_dup_f32 (&svfDamping);
        const auto a2 = vld1_dup_f32 (&svfA2);
        const auto g = vld1_dup_f32 (&svfG);
        const auto seed = vdup_n_u32 (1013904223u), factor = vdup_n_u32 (1664525u);
        float32x4_t weights = { svfCIn, svfCV1, svfCV2, 0.0f }, first = weights, change = weights;
        auto t = vdup_n_f32 ((float) ctlPhase * (1.0f / controlBlockSize));
        const auto tick = vdup_n_f32 (1.0f / controlBlockSize);
        if (gliding)
        {
            first = float32x4_t { held.input, held.band, held.low, 0.0f };
            change = vsubq_f32 (vmulq_n_f32 (weights, noiseFiltGain), first);
        }
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC unroll 2
#endif
        for (int i = 0; i < count; ++i)
        {
            rng = vmla_u32 (seed, rng, factor);
            const auto noise = vsub_f32 (vcvt_n_f32_u32 (vshr_n_u32 (rng, 9), 22), one);
            const auto delta = vmul_f32 (vmls_f32 (vsub_f32 (noise, ic2), ic1, damping), a2);
            const auto v1 = vadd_f32 (ic1, delta);
            const auto lowDelta = vmul_f32 (v1, g);
            const auto v2 = vadd_f32 (ic2, lowDelta);
            ic1 = vadd_f32 (ic1, vadd_f32 (delta, delta));
            ic2 = vadd_f32 (ic2, vadd_f32 (lowDelta, lowDelta));
            if (gliding)
            {
                weights = vmlaq_lane_f32 (first, change, t, 0);
                t = vadd_f32 (t, tick);
            }
            auto filtered = vmul_lane_f32 (noise, vget_low_f32 (weights), 0);
            filtered = vmla_lane_f32 (filtered, v1, vget_low_f32 (weights), 1);
            filtered = vmla_lane_f32 (filtered, v2, vget_high_f32 (weights), 0);
            const auto x = vmla_f32 (vld1_dup_f32 (outL + i), filtered, vld1_dup_f32 (noiseGain + i));
            vst1_lane_f32 (outL + i, x, 0);
            if (stereo) vst1_lane_f32 (outR + i, x, 1);
        }
        vst1_lane_u32 (&noiseStateL, rng, 0);
        vst1_lane_f32 (&nfZ1[0], ic1, 0);
        vst1_lane_f32 (&nfZ2[0], ic2, 0);
        if (! stereo) return;
        vst1_lane_u32 (&noiseStateR, rng, 1);
        vst1_lane_f32 (&nfZ1[1], ic1, 1);
        vst1_lane_f32 (&nfZ2[1], ic2, 1);
    }

    // Both drive modes are one curve with different constants. A factor of
    // one and a negated offset round like the operations they stand for.
    struct Drive
    {
        float32x4_t input, limit, lowest, curve, offset, gain;
        explicit Drive (const Shaper& s)
        {
            const bool strong = s.mode == DriveMode::strong;
            input = vdupq_n_f32 (strong ? s.drive : 1.0f);
            limit = vdupq_n_f32 (strong ? 1.0f : s.limit);
            lowest = vdupq_n_f32 (strong ? -1.0f : -s.limit); // the SP-16 compiler negates vectors one lane at a time
            curve = vdupq_n_f32 (strong ? 1.0f : s.drive);
            offset = vdupq_n_f32 (strong ? 11.0f / 27.0f : -s.bias);
            gain = vdupq_n_f32 (strong ? s.correction : s.gain);
        }
        float32x4_t operator() (float32x4_t in) const
        {
            const auto biased = vsubq_f32 (vmulq_f32 (in, input), vdupq_n_f32 (1.0f / 3.0f));
            const auto xc = vmaxq_f32 (lowest, vminq_f32 (biased, limit));
            const auto bend = vmlsq_f32 (vabsq_f32 (xc), xc, xc);
            const auto shaped = vmlaq_f32 (offset, xc, vmlaq_f32 (vdupq_n_f32 (1.0f), bend, curve));
            return vmulq_n_f32 (vmulq_f32 (shaped, gain), 0.303f);
        }
    };

    template <bool gliding>
    void distort (float* x, int count) const
    {
        const Drive now (shaper), before (gliding ? heldShaper : shaper);
        int i = 0;
        for (; i + 4 <= count; i += 4)
        {
            const auto dry = vld1q_f32 (x + i);
            const auto in = vmulq_n_f32 (dry, 1.0f / 0.303f);
            auto out = gliding && shaper.mode == DriveMode::dry ? dry : now (in);
            if (gliding)
            {
                const auto earlier = heldShaper.mode == DriveMode::dry ? dry : before (in);
                out = vmlaq_f32 (earlier, tickRamp (i), vsubq_f32 (out, earlier));
            }
            vst1q_f32 (x + i, out);
        }
        for (; i < count; ++i)
        {
            const float out = applyDistortion (x[i]);
            if (! gliding) x[i] = out;
            else
            {
                const float earlier = applyDistortion (x[i], heldShaper);
                x[i] = earlier + (float) (ctlPhase + i) * (1.0f / controlBlockSize) * (out - earlier);
            }
        }
    }

    // While the equalizer glides, its coefficients for every sample of the tick.
    struct EqSweep
    {
        float wet[controlBlockSize], step[controlBlockSize], damping[controlBlockSize], a2[controlBlockSize];
    };

    __attribute__((noinline))
    void sweepEq (EqSweep& e, int count) const
    {
        const auto constant = [](float x) { return vdupq_n_f32 (x); };
        const Gains now = gains();
        const auto wet = constant (held.wet), wetChange = constant (now.wet - held.wet);
        const auto g = constant (held.eqG), gChange = constant (now.eqG - held.eqG);
        const auto damp = constant (held.eqDamping), dampChange = constant (now.eqDamping - held.eqDamping);
        for (int i = 0; i < count; i += 4)
        {
            const auto t = tickRamp (i);
            vst1q_f32 (e.wet + i, vmlaq_f32 (wet, t, wetChange));
            if (! eqSweeps) continue;
            const auto gt = vmlaq_f32 (g, t, gChange), dt = vmlaq_f32 (damp, t, dampChange);
            vst1q_f32 (e.step + i, vaddq_f32 (gt, gt));
            vst1q_f32 (e.damping + i, dt);
            vst1q_f32 (e.a2 + i, divide (gt, vmlaq_f32 (constant (1.0f), gt, dt)));
        }
    }

    template <bool stereo, bool gliding, bool sweeping>
    void equalize (float* outL, float* outR, int count, const EqSweep* sweep)
    {
        float32x2_t z1 = vld1_f32 (eqZ1), z2 = vld1_f32 (eqZ2);
        auto damping = vld1_dup_f32 (&eqDamping), a2 = vld1_dup_f32 (&eqA2);
        auto step = vld1_dup_f32 (&eqStep), wet = vld1_dup_f32 (&eqWet);
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC unroll 2
#endif
        for (int i = 0; i < count; ++i)
        {
            if (gliding) wet = vld1_dup_f32 (sweep->wet + i);
            if (sweeping)
            {
                damping = vld1_dup_f32 (sweep->damping + i);
                a2 = vld1_dup_f32 (sweep->a2 + i);
                step = vld1_dup_f32 (sweep->step + i);
            }
            auto x = vld1_dup_f32 (outL + i);
            if (stereo) x = vld1_lane_f32 (outR + i, x, 1);
            const auto delta = vmul_f32 (vmls_f32 (vsub_f32 (x, z2), z1, damping), a2);
            const auto band = vadd_f32 (z1, delta);
            z1 = vadd_f32 (z1, vadd_f32 (delta, delta));
            z2 = vmla_f32 (z2, band, step);
            x = vmla_f32 (x, band, wet);
            vst1_lane_f32 (outL + i, x, 0);
            if (stereo) vst1_lane_f32 (outR + i, x, 1);
        }
        // Mirror the mono history for stereo edits.
        vst1_f32 (eqZ1, stereo ? z1 : vdup_lane_f32 (z1, 0));
        vst1_f32 (eqZ2, stereo ? z2 : vdup_lane_f32 (z2, 0));
    }

    static void scaleTo (float* out, const float* in, int count, float gain)
    {
        int i = 0;
        for (; i + 4 <= count; i += 4) vst1q_f32 (out + i, vmulq_n_f32 (vld1q_f32 (in + i), gain));
        for (; i < count; ++i) out[i] = in[i] * gain;
    }

    // The oscillator is already in outL.
    template <bool stereo, bool gliding>
    __attribute__((noinline))
    void mixStages (float* outL, float* outR, int count, int noiseCount, const float* noiseGain)
    {
        addNoise<stereo, gliding> (outL, outR, noiseCount, noiseGain);
        // The settled mixers add a silent noise part, which turns -0 into 0.
        if (! gliding && shaper.mode == DriveMode::dry)
            for (int i = noiseCount; i < count; ++i) outL[i] += 0.0f;
        if (stereo) std::copy (outL + noiseCount, outL + count, outR + noiseCount);
        if (gliding && shaperGlides)
        {
            distort<true> (outL, count);
            if (stereo) distort<true> (outR, count);
        }
        else if (shaper.mode != DriveMode::dry)
        {
            distort<false> (outL, count);
            if (stereo) distort<false> (outR, count);
        }
        if (eqOn)
        {
            if (gliding && (eqSweeps || held.wet != eqWet))
            {
                EqSweep sweep;
                sweepEq (sweep, count);
                if (eqSweeps) equalize<stereo, true, true> (outL, outR, count, &sweep);
                else equalize<stereo, true, false> (outL, outR, count, &sweep);
            }
            else equalize<stereo, false, false> (outL, outR, count, nullptr);
        }
        else if (gliding && ! stereo)
        {
            eqZ1[1] = eqZ1[0];
            eqZ2[1] = eqZ2[0];
        }
        scaleTo (outR, stereo ? outR : outL, count, gainR);
        scaleTo (outL, outL, count, gainL);
    }

    // The same octave reduction and polynomial as fastExp2, four
    // independent pitch samples at a time. No horizontal rounding.
    static float32x4_t octaveRatios (float32x4_t x, float32x4_t half)
    {
        const auto i = vcvtq_s32_f32 (vaddq_f32 (x, half));
        const auto f = vsubq_f32 (x, vcvtq_f32_s32 (i));
        auto p = vmlaq_f32 (vdupq_n_f32 (expC5), f, vdupq_n_f32 (expC6));
        p = vmlaq_f32 (vdupq_n_f32 (expC4), f, p);
        p = vmlaq_f32 (vdupq_n_f32 (expC3), f, p);
        p = vmlaq_f32 (vdupq_n_f32 (expC2), f, p);
        p = vmlaq_f32 (vdupq_n_f32 (expC1), f, p);
        p = vmlaq_f32 (vdupq_n_f32 (1.0f), f, p);
        return vreinterpretq_f32_s32 (vaddq_s32 (vreinterpretq_s32_f32 (p), vshlq_n_s32 (i, 23)));
    }

    static float32x4_t pitchRatios (float32x4_t octaves)
    {
        const auto x = vmaxq_f32 (vdupq_n_f32 (-60.0f), vminq_f32 (octaves, vdupq_n_f32 (60.0f)));
        const auto sign = vandq_u32 (vreinterpretq_u32_f32 (x), vdupq_n_u32 (0x80000000u));
        const auto half = vreinterpretq_f32_u32 (vorrq_u32 (sign, vreinterpretq_u32_f32 (vdupq_n_f32 (0.5f))));
        return octaveRatios (x, half);
    }
#endif

#if defined(__arm__) && defined(__ARM_NEON)
    // A decay runs from one towards zero. Its sign is fixed by
    // depth and the +/-96 st limit bounds it to eight octaves.
    __attribute__((noinline))
    static int decayFrequencies (float* freq, int n, float base, float depth)
    {
        const auto half = vdupq_n_f32 (std::copysign (0.5f,depth));
        int i = 0;
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC unroll 2
#endif
        for (; i+4 <= n; i+=4)
        {
            const auto st = vmulq_n_f32 (vld1q_f32 (freq+i),depth);
            const auto ratio = octaveRatios (vmulq_n_f32 (st,1.f/12.f),half);
            vst1q_f32 (freq+i,vmulq_n_f32 (ratio,base));
        }
        return i;
    }

    // A pitch or depth edit in flight. The poles run in order, and only a
    // control that moves needs one. Returns the samples done, four at a time.
    __attribute__((noinline))
    int glideFrequencies (float* freq, int oscCount)
    {
        const int groups = oscCount & ~3;
        const float freqTarget = params.oscFreqHz;
        const bool turning = sFreq != freqTarget;
        float base[renderCapacity];
        if (turning)
            for (int i = 0; i < groups; ++i) base[i] = smoothPitch (sFreq, freqTarget) * noteTranspose;
        if (sModAmt != modAmtTarget)
            for (int i = 0; i < groups; ++i) freq[i] *= smoothPitch (sModAmt, modAmtTarget) * modVelGain;
        else
        {
            const float depth = modAmtTarget * modVelGain;
            for (int i = 0; i < groups; ++i) freq[i] *= depth;
        }
        auto hz = vdupq_n_f32 (freqTarget * noteTranspose);
        const auto octave = vdupq_n_f32 (1.0f / 12.0f);
        for (int i = 0; i < groups; i += 4)
        {
            if (turning) hz = vld1q_f32 (base + i);
            vst1q_f32 (freq + i, vmulq_f32 (pitchRatios (vmulq_f32 (vld1q_f32 (freq + i), octave)), hz));
        }
        return groups;
    }
#endif

    // A finite quadratic sweep in octaves, added before the pitch conversion.
    // The existing modulator and the new contour share one exponential.
    void sweepFrequencies (float* freq, int n, float base, float depth, bool moving)
    {
        int i = 0;
#if defined(__arm__) && defined(__ARM_NEON)
        if (!moving && n >= 4 && neonMode())
        {
            for (; i+4 <= n && sweepLeft >= 4; i+=4)
            {
                const auto time = vsubq_f32 (vdupq_n_f32 ((float)sweepLeft),float32x4_t{0,1,2,3});
                const auto x = vmulq_n_f32 (time,sweepScale);
                const auto st = vmulq_n_f32 (vld1q_f32 (freq+i),depth);
                const auto offset = vmlaq_n_f32 (vmulq_n_f32 (st,1.f/12.f),vmulq_f32 (x,x),sweepDepth);
                vst1q_f32 (freq+i,vmulq_n_f32 (pitchRatios (offset),base));
                sweepLeft -= 4;
            }
        }
#endif
        for (; i < n; ++i)
        {
            if (moving)
            {
                base = smoothPitch (sFreq, params.oscFreqHz) * noteTranspose;
                depth = smoothPitch (sModAmt, modAmtTarget) * modVelGain;
            }
            const float x = sweepLeft ? sweepLeft-- * sweepScale : 0;
            const float offset = (depth * freq[i]) * (1.f/12.f) + sweepDepth * (x*x);
            freq[i] = base * fastExp2 (offset);
        }
    }

#if defined(__arm__) && defined(__GNUC__)
    __attribute__((noinline))
#endif
    void renderFrequencies (float* freq, int oscCount)
    {
        const float freqTarget = params.oscFreqHz;
        const bool moving = sFreq != freqTarget || sModAmt != modAmtTarget;
        float baseHz = freqTarget * noteTranspose;
        float depth = modAmtTarget * modVelGain;
        if (!oscCount) return;
        renderPitchMod (freq, oscCount);
        if (sweepLeft) return sweepFrequencies (freq, oscCount, baseHz, depth, moving);

        int i = 0;
        if (!moving)
        {
            if (depth == 0.0f)
            {
                std::fill (freq, freq + oscCount, baseHz);
                return;
            }
#if defined(__arm__) && defined(__ARM_NEON)
            if (oscCount >= 4 && neonMode())
            {
                const auto amount = vdupq_n_f32 (depth);
                const auto octave = vdupq_n_f32 (1.0f / 12.0f);
                const auto base = vdupq_n_f32 (baseHz);
                if (pitchMode() == 0)
                    i = decayFrequencies (freq,oscCount,baseHz,depth);
                for (; i + 4 <= oscCount; i += 4)
                {
                    const auto st = vmulq_f32 (vld1q_f32 (freq + i), amount);
                    const auto ratio = pitchRatios (vmulq_f32 (st, octave));
                    vst1q_f32 (freq + i, vmulq_f32 (ratio, base));
                }
            }
#endif
        }
#if defined(__arm__) && defined(__ARM_NEON)
        else if (oscCount >= 4 && neonMode()) i = glideFrequencies (freq, oscCount);
#endif
        for (; i < oscCount; ++i)
        {
            if (moving)
            {
                // A tiny edit step can round back to the previous float
                // indefinitely. Finish that glide on the requested pitch.
                baseHz = smoothPitch (sFreq, freqTarget) * noteTranspose;
                depth = smoothPitch (sModAmt, modAmtTarget) * modVelGain;
            }
            const float st = depth * freq[i];
            freq[i] = baseHz * fastExp2 (st * (1.0f / 12.0f));
        }
    }

    // A full parameter update cancels pan-only processing for the
    // rest of the hit, including any pending gain or width ramp.
    template <bool balanceOnly>
    int processSpans (float* outL, float* outR, int numSamples)
    {
        int done = 0;
        while (done < numSamples)
        {
            if (ctlPhase == 0 && (balanceOnly || firstTick || liveEdit))
            {
                if constexpr (! balanceOnly)
                {
                    prepareControlBlock();
                    firstTick = false;
                }
                else
                {
                    outputGlides = false;
                    if (sPan != controlKey.pan)
                    {
                        const Gains before = gains();
                        designPan();
                        controlKey.pan = sPan;
                        gainL = levelGain * panLGain;
                        gainR = levelGain * panRGain;
                        findGlides (before);
                    }
                    else settle();
                }
            }
            // With no edit in flight, two ticks share the same coefficients.
            // Still keep the grid so the next event lands on its original tick.
            const int limit = balanceOnly || liveEdit ? controlBlockSize - ctlPhase : renderCapacity;
            int n = jminLocal (numSamples - done, limit);
            // End the span exactly where the fade completes so even a
            // split host block consumes the same right-channel noise draws.
            const int target = params.noiseStereo ? stereoRamp : 0;
            if (! balanceOnly && stereoWidth != target)
                n = jminLocal (n, std::abs (target - stereoWidth));
            const int rendered = outputGlides
                ? renderGainRamp (outL + done, outR + done, n)
                : renderBlock (outL + done, outR + done, n);
            done += n;
            ctlPhase = (ctlPhase + n) & (controlBlockSize - 1);
            if (! active) // voice ended inside this segment: idle state is canonical from here
            {
                std::fill (outL + done, outL + numSamples, 0.0f);
                std::fill (outR + done, outR + numSamples, 0.0f);
                ctlPhase = 0;
                return done - n + rendered;
            }
            if (ctlPhase == 0 && (balanceOnly || liveEdit))
            {
                edited = false;
                if constexpr (balanceOnly) smoothBalance (sPan, params.pan, smoothCoefBlock);
                else advanceControlTick();
            }
        }
        return numSamples;
    }

    // A live edit moves the controls once per tick. The rendered gains run
    // from the held values to the new ones over that tick, so an edit bends
    // the sound instead of stepping it. A trigger starts at the targets.
    struct Gains
    {
        float level, panL, panR, oscMix, noiseMix, wet;
        float input, band, low; // the noise filter's outputs, normalized
        float eqG, eqDamping;
    };

    Gains gains() const
    {
        return { levelGain, panLGain, panRGain, oscMixGain, noiseMixGain, eqOn ? eqWet : 0.0f,
                 svfCIn * noiseFiltGain, svfCV1 * noiseFiltGain, svfCV2 * noiseFiltGain,
                 0.5f * eqStep, eqDamping };
    }

    void findGlides (const Gains& before)
    {
        const Gains now = gains();
        held = before;
        outputGlides = held.level != now.level || held.panL != now.panL || held.panR != now.panR;
        if (held.wet == 0.0f) // it comes out of the bypass at rest, so it can start where it is going
        {
            held.eqG = now.eqG;
            held.eqDamping = now.eqDamping;
        }
        eqSweeps = held.eqG != now.eqG || held.eqDamping != now.eqDamping;
        chainGlides = shaperGlides || eqSweeps || held.wet != now.wet ||
                      held.input != now.input || held.band != now.band || held.low != now.low;
        sourceGlides = chainGlides || held.oscMix != now.oscMix || held.noiseMix != now.noiseMix;
    }

    // Use the tick phase, so that a glide is the same across host event splits.
    void glide (float* dst, int n, float from, float to) const
    {
        const float slope = (to - from) / controlBlockSize;
        int i = 0;
#if defined(__arm__) && defined(__ARM_NEON) && !defined(__ARM_FEATURE_FMA)
        if (n >= 4 && neonMode())
            for (auto steps = tickSteps(); i + 4 <= n; i += 4, steps = vaddq_f32 (steps, vdupq_n_f32 (4.0f)))
                vst1q_f32 (dst + i, vmulq_f32 (vld1q_f32 (dst + i), vmlaq_n_f32 (vdupq_n_f32 (from), steps, slope)));
#endif
        for (; i < n; ++i)
            dst[i] *= from + (float) (ctlPhase + i) * slope;
    }

#if defined(__arm__) && defined(__ARM_NEON) && !defined(__ARM_FEATURE_FMA)
    float32x4_t tickSteps() const
    {
        const float32x4_t steps = { 0.0f, 1.0f, 2.0f, 3.0f };
        return vaddq_f32 (vdupq_n_f32 ((float) ctlPhase), steps);
    }

    // Both channels through their pan and level in one pass. A gain at
    // rest is a ramp without a slope.
    void rampOutputs (float* outL, float* outR, int n) const
    {
        const auto slope = [](float from, float to) { return (to - from) / controlBlockSize; };
        const float32x4_t slopes = { slope (held.panL, panLGain), slope (held.panR, panRGain), slope (held.level, levelGain), 0.0f };
        const auto left = vdupq_n_f32 (held.panL), right = vdupq_n_f32 (held.panR), loudness = vdupq_n_f32 (held.level);
        auto steps = tickSteps();
        for (int i = 0; i < n; i += 4, steps = vaddq_f32 (steps, vdupq_n_f32 (4.0f)))
        {
            const auto level = vmlaq_lane_f32 (loudness, steps, vget_high_f32 (slopes), 0);
            const auto l = vmulq_f32 (vld1q_f32 (outL + i), vmlaq_lane_f32 (left, steps, vget_low_f32 (slopes), 0));
            const auto r = vmulq_f32 (vld1q_f32 (outR + i), vmlaq_lane_f32 (right, steps, vget_low_f32 (slopes), 1));
            vst1q_f32 (outL + i, vmulq_f32 (l, level));
            vst1q_f32 (outR + i, vmulq_f32 (r, level));
        }
    }
#endif

    int renderGainRamp (float* outL, float* outR, int n)
    {
        const bool panning = held.panL != panLGain || held.panR != panRGain;
#if defined(__arm__) && defined(__ARM_NEON) && !defined(__ARM_FEATURE_FMA)
        // A whole number of vectors, all of it inside the span.
        if ((n & 3) == 0 && outL != outR && neonMode())
        {
            gainL = gainR = 1.0f;
            const int rendered = renderBlock (outL, outR, n);
            gainL = levelGain * panLGain;
            gainR = levelGain * panRGain;
            const int whole = (rendered + 3) & ~3;
            rampOutputs (outL, outR, whole);
            if (! active)
            {
                // The silence that ends a hit stays 0. Near hard right a gain
                // can round to just below zero and would make it -0. Only a
                // moving pan reaches the last sample.
                const int silent = rendered - (panning ? 0 : 1);
                std::fill (outL + silent, outL + whole, 0.0f);
                std::fill (outR + silent, outR + whole, 0.0f);
            }
            return rendered;
        }
#endif
        gainL = panning ? 1.0f : panLGain;
        gainR = panning ? 1.0f : panRGain;
        const int rendered = renderBlock (outL, outR, n);
        gainL = levelGain * panLGain;
        gainR = levelGain * panRGain;
        if (panning)
        {
            if (outR != outL) glide (outL, rendered, held.panL, panLGain);
            glide (outR, rendered, held.panR, panRGain);
        }
        glide (outL, rendered, held.level, levelGain);
        if (outR != outL) glide (outR, rendered, held.level, levelGain);
        return rendered;
    }

    // Crossfade the right channel while the noise changes between mono and
    // stereo. The first sample continues the old signal, even on a reversal.
    float fadeWidth (float l, float r)
    {
        if (stereoWidth < stereoRamp)
        {
            const float x = (float) stereoWidth * invStereoRamp;
            const float width = x * x * (3.0f - 2.0f * x);
            r = l + (r - l) * width;
        }
        stereoWidth += params.noiseStereo ? 1 : -1;
        return r;
    }

    // The mixers below hold their coefficients in registers for a whole span.
    // While the noise filter, drive or equalizer moves, run the same chain with
    // output weights, and an equalizer, that glide from sample to sample.
#if defined(__arm__) && defined(__GNUC__)
    __attribute__((noinline))
#endif
    void mixGliding (float* outL, float* outR, int count, int noiseCount, const float* oscillator, const float* noiseGain)
    {
        const Gains now = gains();
        const bool stereo = params.noiseStereo || stereoWidth != 0;
        const bool changingWidth = stereoWidth != (params.noiseStereo ? stereoRamp : 0);
        for (int i = 0; i < count; ++i)
        {
            const float t = (float) (ctlPhase + i) * (1.0f / controlBlockSize);
            const auto at = [t](float from, float to) { return from + t * (to - from); };
            const float osc = oscillator[i];
            float l = osc, r = osc;
            if (i < noiseCount)
            {
                const float input = at (held.input, now.input), band = at (held.band, now.band), low = at (held.low, now.low);
                const auto filtered = [&](uint32_t& state, int ch) {
                    const float in = nextNoise (state);
                    float v1, v2;
                    stepNoiseFilter (in, nfZ1[ch], nfZ2[ch], v1, v2);
                    return input * in + band * v1 + low * v2;
                };
                l += filtered (noiseStateL, 0) * noiseGain[i];
                if (stereo) r += filtered (noiseStateR, 1) * noiseGain[i];
            }
            const auto distorted = [&](float x) {
                return shaperGlides ? at (applyDistortion (x, heldShaper), applyDistortion (x)) : applyDistortion (x);
            };
            l = distorted (l);
            r = stereo && i < noiseCount ? distorted (r) : l;
            if (eqOn)
            {
                const float wet = at (held.wet, now.wet);
                float g = now.eqG, damping = eqDamping, a2 = eqA2;
                if (eqSweeps)
                {
                    g = at (held.eqG, now.eqG);
                    damping = at (held.eqDamping, now.eqDamping);
                    a2 = g / (1.0f + g * damping);
                }
                l = processEq (l, eqZ1[0], eqZ2[0], wet, g, damping, a2);
                if (stereo) r = processEq (r, eqZ1[1], eqZ2[1], wet, g, damping, a2);
            }
            if (! stereo) r = l;
            if (changingWidth) r = fadeWidth (l, r);
            outL[i] = l * gainL;
            outR[i] = r * gainR;
        }
        if (! stereo)
        {
            eqZ1[1] = eqZ1[0];
            eqZ2[1] = eqZ2[0];
        }
    }

    // In both renderBlock and mixMono the output buffers are external
    // to the voice. Qualify only this, so the compiler can keep gains and
    // filter coefficients in registers without assuming separate outputs.
    // Keeping the mono mixer out of line also limits register pressure.
    template <bool useEq>
#if defined(__arm__) && defined(__GNUC__)
    __attribute__((noinline))
#endif
    void mixMono (float* outL, float* outR, int count, int noiseCount, const float* oscillator, const float* noiseGain)
#if defined(__arm__) && defined(__GNUC__)
        __restrict__
#endif
    {
        // Run the mono chain once. Keep integrators local until the
        // span is complete, then mirror EQ history for stereo edits.
        float ic1 = nfZ1[0], ic2 = nfZ2[0], z1 = eqZ1[0], z2 = eqZ2[0];
        uint32_t state = noiseStateL;
        const auto output = [&](int i, float input) {
            float x = applyDistortion (input);
            if (useEq) x = processEq (x, z1, z2);
            outL[i] = x * gainL;
            outR[i] = x * gainR;
        };
        for (int i = 0; i < noiseCount; ++i)
        {
            const float noise = processNoiseFilter (nextNoise (state), ic1, ic2);
            output (i, oscillator[i] + noise * noiseGain[i]);
        }
        for (int i = noiseCount; i < count; ++i)
            output (i, oscillator[i] + 0.0f);
        noiseStateL = state;
        nfZ1[0] = ic1;
        nfZ2[0] = ic2;
        if (useEq)
        {
            eqZ1[0] = eqZ1[1] = z1;
            eqZ2[0] = eqZ2[1] = z2;
        }
    }

    // One waveform over the envelope in dst.
    void renderWave (float* dst, const float* freq, int count)
    {
        int i = 0;
        if (! blend.edges && count && freq[0] <= blend.flatLimit)
            i = renderBassSine (dst, freq, count);
#if defined(__arm__) && defined(__ARM_NEON) && !defined(__ARM_FEATURE_FMA)
        if (count - i >= 4 && neonMode())
            i += renderGroups<false> (dst + i, freq + i, count - i, oscGain, 0.0f);
#endif
        const float velocity = oscVelGain, gain = oscGain;
        for (; i < count; ++i)
            dst[i] = processOscillator (freq[i]) * dst[i] * velocity * gain;
    }

    // A tick in which the waveform moves: from the held blend to the new one, at the same phase.
#if defined(__arm__) && defined(__GNUC__)
    __attribute__((noinline))
#endif
    void renderWaveGlide (float* dst, const float* freq, int count, float mixGain)
    {
        int first = 0;
#if defined(__arm__) && defined(__ARM_NEON) && !defined(__ARM_FEATURE_FMA)
        if (count >= 4 && neonMode())
            first = renderGroups<true> (dst, freq, count, blend.norm * mixGain, heldBlend.norm * mixGain);
#endif
        dst += first;
        freq += first;
        count -= first;
        if (! count) return;
        float earlier[controlBlockSize]; // a live edit renders no more than one tick at a time
        std::copy (dst, dst + count, earlier);
        const double phase = oscPhase;
        const Blend target = blend;
        useBlend (heldBlend);
        oscGain = blend.norm * mixGain;
        renderWave (earlier, freq, count);
        oscPhase = phase;
        useBlend (target);
        oscGain = blend.norm * mixGain;
        renderWave (dst, freq, count);
        for (int i = 0; i < count; ++i)
            dst[i] = earlier[i] + (float) (ctlPhase + first + i) * (1.0f / controlBlockSize) * (dst[i] - earlier[i]);
    }

    // The original oscillator still owns the pitch modulator and envelope.
    // Sample the sine at the centre of its eight subsamples, in turns.
#if defined(__arm__) && defined(__GNUC__)
    __attribute__((noinline))
#endif
    void secondSource (const float* envelope, float* freq, int n)
    {
        const float invRate = (float) (1.0 / sr);
        const float gain = oscVelGain * 0.303f;
        direct = secondMix || targetMix;
        int i = 0;
#if defined(__arm__) && defined(__ARM_NEON)
        // Phase is serial in double. Fold the sine and calculate the
        // sideband limit in groups of four while the controls are steady.
        if (!secondRamp && n >= 4 && neonMode())
        {
            const auto half = vdupq_n_f32 (0.5f), one = vdupq_n_f32 (1.f);
            for (; i + 4 <= n; i += 4)
            {
                const auto hz = vld1q_f32 (freq+i);
                const auto carrier = vmulq_n_f32 (hz, invRate);
                const auto inc = vminq_f32 (half, vmulq_n_f32 (carrier,secondRatio));
                auto sample = [this](float step2) {
                    const float start = (float)phase2;
                    phase2 += step2;
                    if (phase2 >= 1.) phase2 -= 1.;
                    return start;
                };
                const float32x4_t start = {sample(inc[0]),sample(inc[1]),sample(inc[2]),sample(inc[3])};
                const auto mid = vmlaq_n_f32 (start,inc,0.5625f);
                const auto phase = vbslq_f32 (vcgeq_f32 (mid,one),vsubq_f32 (mid,one),mid);
                const auto spare = vsubq_f32 (half,inc);
                const auto fade = vminq_f32 (one,vmulq_n_f32 (spare,50.f));
                const auto sine = vmulq_f32 (sineOf (phase),fade);
                if (secondFM)
                {
                    const auto room = vmulq_n_f32 (vsubq_f32 (spare,carrier),5.f);
                    const auto depth = vmulq_n_f32 (vmaxq_f32 (vdupq_n_f32 (0.f),vminq_f32 (one,room)),secondFM);
                    vst1q_f32 (freq+i,vmulq_f32 (hz,vmlaq_f32 (one,depth,sine)));
                }
                if (direct)
                {
                    vst1q_f32 (secondAudio+i,vmulq_n_f32 (vmulq_f32 (sine,vld1q_f32 (envelope+i)),gain));
                    vst1q_f32 (secondAmount+i,vdupq_n_f32 (secondMix));
                }
            }
        }
#endif
        for (; i < n; ++i)
        {
            if (secondRamp)
            {
                secondRatio += ratioStep;
                secondMix += mixStep;
                secondFM += fmStep;
                if (!--secondRamp)
                {
                    secondRatio = targetRatio;
                    secondMix = targetMix;
                    secondFM = targetFM;
                }
            }
            const float inc = std::min (0.5f, freq[i]*invRate*secondRatio);
            const float phase = (float) phase2 + inc * 0.5625f;
            const float fade = std::min (1.f, (0.5f-inc)*50.f);
            const float sine = sinUnitPhase (phase >= 1.f ? phase-1.f : phase) * fade;
            phase2 += inc;
            if (phase2 >= 1.0) phase2 -= 1.0;
            if (secondFM)
            {
                // Limit deviation to one carrier and taper sidebands as the
                // first upper sideband approaches the Nyquist frequency.
                const float room = (0.5f - inc) - freq[i]*invRate;
                const float depth = std::clamp (room * 5.f, 0.f, 1.f) * secondFM;
                freq[i] *= 1.f + depth * sine;
            }
            if (direct)
            {
                secondAudio[i] = sine * envelope[i] * gain;
                secondAmount[i] = secondMix;
            }
        }
    }

    void mixSecond (float* osc, int n, float gain)
    {
        if (direct)
        {
            int i = 0;
#if defined(__arm__) && defined(__ARM_NEON)
            if (n >= 4 && neonMode())
                for (; i+4 <= n; i += 4)
                {
                    const auto x = vld1q_f32 (osc+i);
                    const auto y = vmulq_n_f32 (vld1q_f32 (secondAudio+i),gain);
                    vst1q_f32 (osc+i,vmlaq_f32 (x,vsubq_f32 (y,x),vld1q_f32 (secondAmount+i)));
                }
#endif
            for (; i < n; ++i) osc[i] += (secondAudio[i] * gain - osc[i]) * secondAmount[i];
        }
        if (!secondRamp && !secondMix && !secondFM) secondOn = false;
    }

    // An independent click feeds the existing drive and EQ. Only a click
    // can extend the note, punch is gain on the two original layers.
    int attackStage (float* osc, float* noise, int noiseCount, int count, int frames)
    {
        const int n = std::min (tickGain ? frames : count, attackLeft);
        if (n > count) std::fill (osc + count, osc + n, 0.f);
        for (int i = 0; i < n; ++i)
        {
            float x = --attackLeft * attackScale;
            x *= x;
            const float gain = 1.f + punchGain * x;
            osc[i] *= gain;
            if (i < noiseCount) noise[i] *= gain;
            if (tickGain)
            {
                impulse += brightness * (nextNoise (clickSeed) - impulse);
                osc[i] += impulse * x * tickGain;
            }
        }
        return std::max (count,n);
    }

    int renderBlock (float* outL, float* outR, int numSamples)
#if defined(__arm__) && defined(__GNUC__)
        __restrict__
#endif
    {
        // Stage the independent pitch/oscillator and noise paths separately.
        // The last active sample consumes all its noise draws even when
        // the output is then forced to zero.
        // The mixers consume each oscillator sample before replacing
        // that same frame. Stage it in the left output so a 64-frame
        // span needs only one temporary buffer for pitch and noise.
        float* const oscillator = outL;
        float scratch[renderCapacity];
        const int oscCount = renderExp<false> (oscEnv, oscillator, numSamples, 1.0f);
        float* const freq = scratch;
        renderFrequencies (freq, oscCount);
        if (secondOn) secondSource (oscillator, freq, oscCount);
        const float oscTarget = oscGain, noiseTarget = noiseScale;
        const bool glideOsc = sourceGlides && held.oscMix != oscMixGain;
        if (glideOsc) oscGain = blend.norm; // the mix is applied below
        if (oscGain == 0.0f)
        {
            // Preserve the phase a mix edit may reveal. No waveform,
            // correction width or output gain is needed while muted.
            for (int i = 0; i < oscCount; ++i)
            {
                const double inc = clampLocal (freq[i], 0.0f, maxOscFreq) * invSrOversampleD;
                const double end = oscPhase + inc * (double) oversample;
                oscPhase = end - (double) (int) end;
            }
            std::fill (oscillator, oscillator + oscCount, 0.0f);
        }
        else if (waveGlides)
            renderWaveGlide (oscillator, freq, oscCount, glideOsc ? 1.0f : oscMixGain);
        else
            renderWave (oscillator, freq, oscCount);
        if (secondOn) mixSecond (oscillator, oscCount, glideOsc ? 1.f : oscMixGain);
        if (glideOsc)
        {
            glide (oscillator, oscCount, held.oscMix, oscMixGain);
            oscGain = oscTarget;
        }
        // Pitch samples have been consumed. Reuse those lines for the
        // noise envelope. Only the filtered random modulator carries its
        // history past the oscillator tail into the next hit.
        float* const noiseGain = scratch;
        // The gliding chain below applies the filter's own gain.
        if (sourceGlides) noiseScale = noiseVelGain * noiseLevelComp * kNoiseGain * (chainGlides ? 1.0f : noiseFiltGain);
        const int noiseCount = renderNoiseEnv (noiseGain, numSamples);
        if (sourceGlides)
        {
            glide (noiseGain, noiseCount, held.noiseMix, noiseMixGain);
            noiseScale = noiseTarget;
        }
        int count = std::max (oscCount, noiseCount);
        if (noiseCount > oscCount)
        {
            if (pitchMode() == 2 && filterModNoise)
                renderPitchMod (oscillator + oscCount, noiseCount - oscCount);
            std::fill (oscillator + oscCount, oscillator + noiseCount, 0.0f);
        }
        active = oscEnv.decayLeft > 0 || ! noiseEnv.done;
        if (attackLeft)
        {
            count = attackStage (oscillator, noiseGain, noiseCount, count, numSamples);
            if (tickGain && attackLeft) active = true;
        }

        const bool stereo = params.noiseStereo || stereoWidth != 0;
        const bool changingWidth = stereoWidth != (params.noiseStereo ? stereoRamp : 0);
#if defined(__arm__) && defined(__ARM_NEON) && !defined(__ARM_FEATURE_FMA)
        // The stages write one output before they read the other. A settled stereo
        // or clean sound is quicker in one loop.
        const bool staged = chainGlides || (! stereo && (eqOn || shaper.mode != DriveMode::dry));
        if (staged && count >= 4 && ! changingWidth && outL != outR && neonMode())
        {
            if (! chainGlides) mixStages<false, false> (outL, outR, count, noiseCount, noiseGain);
            else if (stereo) mixStages<true, true> (outL, outR, count, noiseCount, noiseGain);
            else mixStages<false, true> (outL, outR, count, noiseCount, noiseGain);
        }
        else
#endif
        if (chainGlides)
            mixGliding (outL, outR, count, noiseCount, oscillator, noiseGain);
        else if (stereo)
        {
            int i = 0;
#if defined(__arm__) && defined(__ARM_NEON)
            // Preserve the vector path through the last noise sample, even
            // when an oscillator tail continues to the end of this span.
            if (! changingWidth && noiseCount >= 4 && neonMode())
            {
                if (shaper.mode == DriveMode::dry)
                    mixStereo<false, false> (outL, outR, noiseCount, oscillator, noiseGain);
                else if (shaper.mode == DriveMode::strong)
                    mixStereo<true, true> (outL, outR, noiseCount, oscillator, noiseGain);
                else
                    mixStereo<true, false> (outL, outR, noiseCount, oscillator, noiseGain);
                i = noiseCount;
            }
#endif
            const int mixed = changingWidth ? count : noiseCount;
            for (; i < mixed; ++i)
            {
                const bool noiseWasActive = i < noiseCount;
                const float oscPart = oscillator[i], nS = noiseWasActive ? noiseGain[i] : 0.0f;
                float noiseL = 0.0f, noiseR = 0.0f;
                if (noiseWasActive)
                {
                    noiseL = processNoiseFilter (nextNoise (noiseStateL), nfZ1[0], nfZ2[0]);
                    noiseR = processNoiseFilter (nextNoise (noiseStateR), nfZ1[1], nfZ2[1]);
                }
                float l = applyDistortion (oscPart + noiseL * nS);
                // Once noise ends the shapers share an input, but EQ histories may differ.
                float r = noiseWasActive ? applyDistortion (oscPart + noiseR * nS) : l;
                if (eqOn)
                {
                    l = processEq (l, eqZ1[0], eqZ2[0]);
                    r = processEq (r, eqZ1[1], eqZ2[1]);
                }
                if (changingWidth) r = fadeWidth (l, r);
                outL[i] = l * gainL;
                outR[i] = r * gainR;
            }
            // The oscillator feeds both channels after the stereo noise
            // ends. Their EQ histories can still differ.
            for (; i < count; ++i)
            {
                const float x = applyDistortion (oscillator[i] + 0.0f);
                const float l = eqOn ? processEq (x, eqZ1[0], eqZ2[0]) : x;
                const float r = eqOn ? processEq (x, eqZ1[1], eqZ2[1]) : x;
                outL[i] = l * gainL;
                outR[i] = r * gainR;
            }
        }
        else
        {
            if (eqOn) mixMono<true> (outL, outR, count, noiseCount, oscillator, noiseGain);
            else mixMono<false> (outL, outR, count, noiseCount, oscillator, noiseGain);
        }
        if (! active)
        {
            std::fill (outL + count - 1, outL + numSamples, 0.0f);
            std::fill (outR + count - 1, outR + numSamples, 0.0f);
        }
        return count;
    }

    float smoothPitch (float& state, float target) const
    {
        const float previous = state;
        state += (target - state) * smoothCoef;
        if (state == previous) state = target;
        return state;
    }

    double sr = 44100.0;
    Params params;

    bool active = false;

    float noiseLevelComp = 1.0f;
    float noteTranspose = 1.0f;
    float invSrOversample = 1.0f / (44100.0f * 8.0f);
    float maxOscFreq = 44100.0f * 64.0f;
    float fadeStart = 21168.0f, fadeDenom = 882.0f; // set in prepare()
    float compCacheF = -1.0f, compCacheGain = 1.0f;
    double invSrOversampleD = 1.0 / (44100.0 * 8.0);
    float smoothCoefBlock = 0.01f;
    int stereoWidth = 0, stereoRamp = 67;
    float invStereoRamp = 1.0f / 67.0f;
    int ctlPhase = 0; // samples into the current control tick; 0 at noteOn/reset/idle
    struct ControlKey
    {
        float cutoff, q, mode, eqFreq, eqGain, distortion, mix, level, pan, modRate, wave, modShape;
    };
    ControlKey controlKey {};
    bool controlKeyValid = false;
    bool firstTick = true, liveEdit = false, panOnly = false;
    bool edited = false; // since the last tick step
    Blend blend, heldBlend; // heldBlend is valid while waveGlides
    float svfCIn = 0.0f, svfCV1 = 0.0f, svfCV2 = 1.0f;
    double oscPhase = 0.0;
    double modEnv = 0.0;
    double modLfoS = 1.0, modLfoC = 0.0;
    float randomModState = 0.0f;
    float randomModGain = 1.0f;

    ExpEnv oscEnv;
    ExpEnv noiseExpEnv;
    NoiseEnvState noiseEnv;
    ClapState clap;
    float burstDecayCoef = 1.0f, automaticFall = 1.0f;

    uint32_t noiseStateL = 22222u;
    uint32_t noiseStateR = 0x6d2b79f5u;
    uint32_t modNoiseState = 0x12345678u;

    float oscVelGain = 1.0f, noiseVelGain = 1.0f, modVelGain = 1.0f;

    // noise SVF coefficients/state (nfZ = integrator ic1/ic2) and peaking EQ
    float svfG = 0.0f, svfDamping = 0.0f, svfA2 = 0.0f;
    float eqDamping = 1.0f, eqA2 = 0.0f, eqStep = 0.0f, eqWet = 0.0f;
    float nfZ1[2] = {}, nfZ2[2] = {};
    float eqZ1[2] = {}, eqZ2[2] = {};

    // control-block derived state
    float oscMixGain = 1.0f, noiseMixGain = 0.0f;
    float noiseFiltGain = 1.0f;
    float levelGain = 1.0f, panLGain = 0.70710678f, panRGain = 0.70710678f;
    double modDecayCoef = 1.0, modRotS = 0.0, modRotC = 1.0;
    bool filterModNoise = false;
    float mfA1 = 1.0f, mfA2 = 0.0f, mfA3 = 0.0f;
    float mfZ1 = 0.0f, mfZ2 = 0.0f;
    Shaper shaper, heldShaper;

    float modAmtTarget = 0.0f;
    float oscGain = 0.0f, noiseScale = 0.0f, gainL = 1.0f, gainR = 1.0f;
    bool eqOn = false, eqEnding = false;
    bool outputGlides = false, sourceGlides = false, chainGlides = false, shaperGlides = false, waveGlides = false;
    bool eqSweeps = false; // valid while chainGlides
    Gains held {};

    float smoothCoef = 0.01f;
    float sFreq = 100.0f, sModAmt = 0.0f, sModRate = 353.33f;
    float sWave = 0.0f, sFiltMode = 0.0f;
    float sCutoff = 20000.0f, sQ = 0.70710683f, sMix = 0.5f, sDist = 0.0f;
    float sEqFreq = 632.46f, sEqGain = 0.0f, sLevel = 0.0f, sPan = 0.0f;

    bool secondOn = false, direct = false;
    float secondFM = 0, targetFM = 0, fmStep = 0;
    int secondRamp = 0;
    double phase2 = 0;
    float secondRatio = 1, secondMix = 0, targetRatio = 1, targetMix = 0;
    float ratioStep = 0, mixStep = 0;
    float secondAudio[renderCapacity], secondAmount[renderCapacity];
    int sweepLeft = 0, attackLeft = 0;
    float sweepScale = 0, sweepDepth = 0;
    float attackScale = 0, brightness = 0, impulse = 0, tickGain = 0, punchGain = 0;
    uint32_t phaseSeed = 0x51ed270bu, clickSeed = 0xc12c3021u;
};
