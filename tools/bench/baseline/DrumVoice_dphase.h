#pragma once

// One-voice drum synth following the Microtonic voice architecture:
// oscillator (3 waveforms, pitch-mod section, exponential attack/decay),
// noise (LP/BP/HP filter, shaped envelope, optional independent stereo noise),
// osc/noise mix -> proprietary-style distortion -> EQ -> level/pan.
// Plain C++ with no framework dependencies, so the SP-16 CLAP port can use it as-is.

#include <cmath>
#include <cstdint>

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
        smoothCoef = 1.0f - (float) std::exp (-1.0 / (0.005 * sr));
        noiseLevelComp = (float) std::sqrt (sr / 44100.0); // constant noise spectral density; 44.1 kHz is Microtonic's reference
        reset();
    }

    void setParams (const Params& p) { params = p; }

    void noteOn (int noteNumber, float velocity)
    {
        note = noteNumber;
        vel = velocity;

        oscPhase = 0.125f;
        modEnv = 1.0f;
        modLfoS = 1.0f; // sine modulation starts at maximum excursion
        modLfoC = 0.0f;
        modLfoRenormCounter = 0;

        if (pitchMode() == 2 && effectiveModRate() <= 0.0f)
            randomModState = nextNoise (modNoiseState);

        startExpEnv (oscEnv, params.oscAttackMs, params.oscDecayMs);
        startNoiseEnv();

        oscVelGain = velocityGain (vel, params.velOsc);
        noiseVelGain = velocityGain (vel, params.velNoise);
        modVelGain = std::pow (velocityBase (vel, params.velMod), 2.1f);

        // Noise source and filter state persist across hits, but advance only while
        // the voice renders; silent gaps freeze them. EQ state is not part of that memory.
        for (int ch = 0; ch < 2; ++ch)
            eqZ1[ch] = eqZ2[ch] = 0.0f;

        // a new hit uses the current parameter values immediately; smoothing is
        // only for continuous knob movements while the voice is already sounding
        sFreq = params.oscFreqHz;
        sWave = params.oscWave;
        sFiltMode = params.noiseFiltMode;
        sModAmt = params.pitchModAmt;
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

    void noteOff() {} // one-shot drum voice: envelopes ignore note-off, like Microtonic

    bool isActive() const { return active; }

    void process (float* outL, float* outR, int numSamples)
    {
        int done = 0;
        while (done < numSamples)
        {
            const int n = jminLocal (numSamples - done, controlBlockSize);
            prepareControlBlock();
            renderBlock (outL + done, outR + done, n);
            done += n;
        }
    }

    float getTailSeconds() const
    {
        float longest = params.oscAttackMs + params.oscDecayMs;
        const float noiseTotal = params.noiseAttackMs + params.noiseDecayMs;
        if (noiseTotal > longest) longest = noiseTotal;
        return longest / 1000.0f + 0.1f;
    }

    void reset()
    {
        active = false;
        oscEnv = {};
        noiseEnv = {};
        clap = {};
        oscPhase = 0.0f;
        modEnv = 0.0f;
        modLfoS = 1.0f;
        modLfoC = 0.0f;
        randomModState = 0.0f;
        resetFilterStates();
        noiseStateL = 22222u;
        noiseStateR = 0x6d2b79f5u;
        vel = 0.0f;

        sFreq = params.oscFreqHz;
        sWave = params.oscWave;
        sFiltMode = params.noiseFiltMode;
        sModAmt = params.pitchModAmt;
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
    static constexpr float kNoiseGain = 0.368f; // measured vs original stationary noise-only patch
    static constexpr float envFloor = 0.001f;
    static constexpr float pi = 3.14159265358979323846f;
    static constexpr float twoPi = 2.0f * pi;

    struct ExpEnv
    {
        float value = 0.0f;
        float attackCoef = 1.0f;
        float decayCoef = 1.0f;
        bool attacking = false;
        bool done = true;
    };

    struct NoiseEnvState
    {
        int shape = 0;
        int sample = 0;
        int attackSamples = 0;
        int decaySamples = 0;
        bool done = true;
    };

    struct ClapState
    {
        float burstValue = 0.0f;
        float burstPhase = 0.0f;
        float burstInc = 0.0f;
        float burstDecayCoef = 1.0f;
    };

    static int jminLocal (int a, int b) { return a < b ? a : b; }
    static float jminFloat (float a, float b) { return a < b ? a : b; }
    static float clampLocal (float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }
    static float dbToGain (float db) { return (float) std::pow (10.0f, db / 20.0f); }

    // Degree-5 exp2 approximation over the fractional interval, with ldexp for the integer part.
    static float fastExp2 (float x)
    {
        x = clampLocal (x, -60.0f, 60.0f);
        const int i = (int) std::floor (x);
        const float f = x - (float) i;
        const float c1 = 0.6931471805599453f;
        const float c2 = 0.2402265069591007f;
        const float c3 = 0.05550410866482158f;
        const float c4 = 0.00961812910762848f;
        const float c5 = 0.00133335581464284f;
        const float p = 1.0f + f * (c1 + f * (c2 + f * (c3 + f * (c4 + f * c5))));
        return (float) std::ldexp (p, i);
    }

    // Accurate sine for a phase in turns, without calling libm per sample.
    static float fastSinTurns (float phase)
    {
        phase -= (float) std::floor (phase);
        float x = twoPi * phase;
        if (x > pi) x -= twoPi;

        if (x > 0.5f * pi) { x = pi - x; }
        else if (x < -0.5f * pi) { x = -pi - x; }

        const float x2 = x * x;
        const float s = x * (1.0f + x2 * (-1.0f / 6.0f + x2 * (1.0f / 120.0f
                     + x2 * (-1.0f / 5040.0f + x2 * (1.0f / 362880.0f
                     + x2 * (-1.0f / 39916800.0f))))));
        return s;
    }

    static float polyBlep (float t, float dt)
    {
        if (dt <= 0.0f) return 0.0f;
        if (t < dt)
        {
            const float x = t / dt;
            return x + x - x * x - 1.0f;
        }
        if (t > 1.0f - dt)
        {
            const float x = (t - 1.0f) / dt;
            return x * x + x + x + 1.0f;
        }
        return 0.0f;
    }

    static float blamp (float t, float dt)
    {
        if (dt <= 0.0f) return 0.0f;
        if (t < dt)
        {
            const float x = t / dt - 1.0f;
            return -x * x * x / 3.0f;
        }
        if (t > 1.0f - dt)
        {
            const float x = (t - 1.0f) / dt + 1.0f;
            return x * x * x / 3.0f;
        }
        return 0.0f;
    }

    // Band-limited triangle adapted from the PolyBLAMP formulation.
    static float triangleWave (float phase, float dt)
    {
        float t1 = phase + 0.25f;
        t1 -= (float) std::floor (t1);
        float t2 = phase + 0.75f;
        t2 -= (float) std::floor (t2);

        float y = phase * 4.0f;
        if (y >= 3.0f) y -= 4.0f;
        else if (y > 1.0f) y = 2.0f - y;

        y += 4.0f * dt * (blamp (t1, dt) - blamp (t2, dt));
        return y;
    }

    static float nextNoise (uint32_t& state)
    {
        state = state * 1664525u + 1013904223u;
        return (float) (state >> 9) * (1.0f / 4194304.0f) - 1.0f;
    }

    // Reverse-engineered Microtonic/PO-32-style nonlinear velocity response.
    // Input sensitivity is 0..2 where 1 is the manual's 100%.
    static float velocityBase (float velocity01, float sensitivity)
    {
        const float velocity = clampLocal (velocity01, 0.0f, 1.0f) * 127.0f;
        const float sens = clampLocal (sensitivity, 0.0f, 2.0f) * 0.5f;
        const float inverse = (127.0f - velocity) / 63.0f;
        return clampLocal (1.0f - inverse * sens, 0.0f, 1.0f);
    }

    static float velocityGain (float velocity01, float sensitivity)
    {
        const float x = velocityBase (velocity01, sensitivity);
        return x * dbToGain (37.0f * (x - 1.0f));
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

    void startExpEnv (ExpEnv& e, float attackMs, float decayMs) const
    {
        e = {};
        e.done = false;
        const double atkSec = jmaxDouble (0.0, attackMs * 0.001);
        const double decSec = jmaxDouble (0.001, decayMs * 0.001);
        const int atkSamples = (int) std::ceil (atkSec * sr);
        const int decSamples = jmaxInt (1, (int) std::ceil (decSec * sr));

        e.attacking = atkSamples > 0;
        e.value = e.attacking ? envFloor : 1.0f;
        if (e.attacking)
            e.attackCoef = (float) std::pow (1.0f / envFloor, 1.0f / (float) atkSamples);
        e.decayCoef = (float) std::pow (envFloor, 1.0f / (float) decSamples);
    }

    static double jmaxDouble (double a, double b) { return a > b ? a : b; }
    static int jmaxInt (int a, int b) { return a > b ? a : b; }

    float processExpEnv (ExpEnv& e)
    {
        const float out = e.value;
        if (e.attacking)
        {
            e.value *= e.attackCoef;
            if (e.value >= 1.0f)
            {
                e.value = 1.0f;
                e.attacking = false;
            }
        }
        else
        {
            e.value *= e.decayCoef;
            // the original does not truncate at the -60 dB point: the same slope
            // continues to roughly -126 dB before the voice is retired
            if (e.value < 5.0e-7f)
            {
                e.value = 0.0f;
                e.done = true;
            }
        }
        return out;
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
        noiseEnv.attackSamples = (int) std::ceil (jmaxDouble (0.0, params.noiseAttackMs * 0.001) * sr);
        noiseEnv.decaySamples = jmaxInt (1, (int) std::ceil (jmaxDouble (0.001, params.noiseDecayMs * 0.001) * sr));
        // Linear-mode parameter values are already the displayed musical times;
        // the original's two-thirds factor belongs only to its normalized VST mapping.
        noiseEnv.done = false;

        if (noiseEnv.shape == 0)
            startExpEnv (noiseExpEnv, params.noiseAttackMs, params.noiseDecayMs);
        else if (noiseEnv.shape == 2)
            startExpEnv (noiseExpEnv, 0.0f, params.noiseDecayMs);

        if (noiseEnv.shape == 2)
        {
            clap = {};
            const float atkMs = clampLocal (params.noiseAttackMs, 0.0f, 10000.0f);
            const float intervals = atkMs > 0.0f ? clapBurstIntervals (atkMs) : 0.0f;
            const float periodSamples = intervals > 0.0f ? (float) noiseEnv.attackSamples / intervals : 1.0f;
            clap.burstInc = periodSamples > 0.0f ? 1.0f / periodSamples : 0.0f;
            // Each clap burst falls at a fixed rate of roughly 0.95 dB/ms,
            // independent of the retrigger spacing and the main noise decay.
            clap.burstDecayCoef = (float) std::pow (std::pow (10.0, -0.95 / 20.0), 1000.0 / sr);
            clap.burstValue = 1.0f;
        }
    }

    float processNoiseEnv()
    {
        if (noiseEnv.shape == 1)
        {
            const int t = noiseEnv.sample++;
            float v = 0.0f;
            if (noiseEnv.attackSamples <= 0)
            {
                const int dt = t;
                v = dt < noiseEnv.decaySamples ? 1.0f - (float) dt / (float) noiseEnv.decaySamples : 0.0f;
            }
            else if (t < noiseEnv.attackSamples)
            {
                v = (float) t / (float) noiseEnv.attackSamples;
            }
            else
            {
                const int dt = t - noiseEnv.attackSamples;
                v = dt < noiseEnv.decaySamples ? 1.0f - (float) dt / (float) noiseEnv.decaySamples : 0.0f;
            }
            if (v <= 0.0f) noiseEnv.done = true;
            return v;
        }

        if (noiseEnv.shape == 2)
        {
            const int t = noiseEnv.sample++;
            if (t < noiseEnv.attackSamples)
            {
                clap.burstPhase += clap.burstInc;
                if (clap.burstPhase >= 1.0f)
                {
                    clap.burstPhase -= (float) std::floor (clap.burstPhase);
                    clap.burstValue = 1.0f;
                }
                const float out = clap.burstValue;
                clap.burstValue *= clap.burstDecayCoef;
                return out;
            }

            const float decay = processExpEnv (noiseExpEnv);
            if (noiseExpEnv.done) noiseEnv.done = true;
            return decay;
        }

        ++noiseEnv.sample;
        const float v = processExpEnv (noiseExpEnv);
        if (noiseExpEnv.done) noiseEnv.done = true;
        return v;
    }

    void resetFilterStates()
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            nfZ1[ch] = nfZ2[ch] = 0.0f;
            eqZ1[ch] = eqZ2[ch] = 0.0f;
        }
    }

    // Exact white-noise power of one RBJ/TPT-equivalent filter mode, from the
    // denominator autocorrelation. Used for per-mode power normalization.
    static double noisePowerForMode (int mode, double freq, double q, double sampleRate)
    {
        const double w0 = 6.2831853071795864769 * freq / sampleRate;
        const double alpha = std::sin (w0) / (2.0 * q);
        const double cw = std::cos (w0);
        const double a0 = 1.0 + alpha;
        double b0, b1, b2;

        if (mode == 1) { b0 = alpha / a0; b1 = 0.0; b2 = -alpha / a0; }
        else if (mode == 2) { b0 = ((1.0 + cw) * 0.5) / a0; b1 = -(1.0 + cw) / a0; b2 = b0; }
        else { b0 = ((1.0 - cw) * 0.5) / a0; b1 = (1.0 - cw) / a0; b2 = b0; }

        const double a1 = (-2.0 * cw) / a0;
        const double a2 = (1.0 - alpha) / a0;
        const double r0den = (1.0 - a2) * ((1.0 + a2) * (1.0 + a2) - a1 * a1);
        const double r0 = (1.0 + a2) / jmaxDouble (r0den, 1.0e-12);
        const double r1 = -a1 / (1.0 + a2) * r0;
        const double r2 = -a1 * r1 - a2 * r0;
        return (b0 * b0 + b1 * b1 + b2 * b2) * r0
             + 2.0 * (b0 * b1 + b1 * b2) * r1
             + 2.0 * b0 * b2 * r2;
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
        svfG = std::tan (3.14159265358979323846 * (double) freq / sr);
        svfK = 1.0 / (double) q;
        svfA1 = 1.0 / (1.0 + svfG * (svfG + svfK));
        svfA2 = svfG * svfA1;
        svfA3 = svfG * svfA2;

        morphWeights (sFiltMode, filtW0, filtW1, filtW2);

        // Power normalization: the original keeps filtered noise at roughly constant
        // loudness whatever the cutoff/mode. Per-mode gains are exact; in-between
        // morph positions interpolate them (the outputs are correlated, so exact
        // power compensation of a blend is not meaningful anyway).
        double gain = 0.0;
        const float weights[3] = { filtW0, filtW1, filtW2 };
        for (int mode = 0; mode < 3; ++mode)
            if (weights[mode] > 0.0f)
                gain += weights[mode] / std::sqrt (jmaxDouble (noisePowerForMode (mode, freq, q, sr), 1.0e-6));
        noiseFiltGain = (float) gain;

        // The original under-compensated low-Q noise when most of the bandwidth is
        // ultrasonic. Measured total-noise power drops by roughly 5 dB at q=0.1
        // near 10 kHz, half that near q=0.2, and is negligible below a few hundred Hz.
        if (q < 0.5f)
        {
            const float highBand = (float) std::sqrt (clampLocal (freq / 9500.0f, 0.0f, 1.0f));
            const float deficitDb = 0.5f * (float) std::pow (0.5f / q, 1.5f) * highBand;
            noiseFiltGain *= dbToGain (-deficitDb);
        }

        // shortcut: empirical low-frequency resonance compensation; replace once
        // the original noise-filter topology is reverse-engineered exactly.
        if (q > 30.0f && freq < 200.0f)
        {
            const float lowBand = clampLocal ((200.0f - freq) / 100.0f, 0.0f, 1.0f);
            const float resonance = clampLocal ((float) std::log2 (q / 30.0f) / 6.0f, 0.0f, 1.0f);
            noiseFiltGain *= dbToGain (4.5f * resonance * lowBand);
        }
    }

    // TPT SVF step; writes the morphed LP/BP/HP blend. Double state keeps
    // high-resonance noise power honest, as with the previous biquad.
    double processNoiseFilter (double in, double& ic1, double& ic2) const
    {
        const double v3 = in - ic2;
        const double v1 = svfA1 * ic1 + svfA2 * v3;
        const double v2 = ic2 + svfA2 * ic1 + svfA3 * v3;
        ic1 = 2.0 * v1 - ic1;
        ic2 = 2.0 * v2 - ic2;
        const double hp = in - svfK * v1 - v2;
        // TPT bandpass peaks at gain Q; scaling by k gives the constant-peak
        // response the power normalization assumes.
        return filtW0 * v2 + filtW1 * (svfK * v1) + filtW2 * hp;
    }

    void designEq (float freq, float gainDb)
    {
        freq = clampLocal (freq, 20.0f, (float) sr * 0.45f);
        gainDb = clampLocal (gainDb, -40.0f, 40.0f);
        const float A = dbToGain (gainDb * 0.5f); // amplitude gain for the RBJ peaking filter
        const float w0 = twoPi * freq / (float) sr;
        // Boosts measure as Q=0.5, while cuts measure as a narrower Q=2.
        const float q = gainDb < 0.0f ? 2.0f : 0.5f;
        const float alpha = (float) std::sin (w0) / (2.0f * q);
        const float cw = (float) std::cos (w0);
        const float a0 = 1.0f + alpha / A;

        eqB0 = (1.0f + alpha * A) / a0;
        eqB1 = (-2.0f * cw) / a0;
        eqB2 = (1.0f - alpha * A) / a0;
        eqA1 = (-2.0f * cw) / a0;
        eqA2 = (1.0f - alpha / A) / a0;
    }

    static float processBiquad (float in, float b0, float b1, float b2, float a1, float a2,
                                float& z1, float& z2)
    {
        const float out = b0 * in + z1;
        z1 = b1 * in - a1 * out + z2;
        z2 = b2 * in - a2 * out;
        return out;
    }

    void updateDistortion (float amount)
    {
        distAmount = clampLocal (amount, 0.0f, 1.0f);
        const float a3 = distAmount * distAmount * distAmount;
        distDrive = 170.0f * a3;
    }

    float applyDistortion (float x) const
    {
        if (distAmount <= 0.01f)
            return x;

        // The original shapes an approximately unity-level oscillator before the
        // fixed oscillator output scaling. This asymmetric cubic is the PO/Microtonic
        // shaper topology; its high-drive rails measure +0.310/-0.131 after scaling.
        constexpr float inputScale = 1.0f / 0.303f;
        constexpr float outputScale = 0.303f;
        const float in = x * inputScale;
        const float drive = distDrive;
        float shaped;

        if (drive < 1.0f)
        {
            const float gain = 1.0f - drive * (1.0f / 30.0f);
            const float clipLimit = (1.0f + std::sqrt ((drive + 3.0f) / drive)) * (1.0f / 3.0f);
            const float dcBias = (-2.0f / 27.0f) * drive + (-9.0f / 27.0f);
            const float xc = clampLocal (in - (1.0f / 3.0f), -clipLimit, clipLimit);
            shaped = (xc * (drive * (std::fabs (xc) - xc * xc) + 1.0f) - dcBias) * gain;
        }
        else
        {
            const float xc = clampLocal (in * drive - (1.0f / 3.0f), -1.0f, 1.0f);
            shaped = xc * (std::fabs (xc) - xc * xc + 1.0f) + (11.0f / 27.0f);
            shaped *= (8.0f / 11.0f) + (3.0f / 11.0f) / drive;
        }

        return shaped * outputScale;
    }

    void prepareControlBlock()
    {
        designNoiseFilter (sCutoff, sQ);
        designEq (sEqFreq, sEqGain);
        updateDistortion (sDist);

        oscMixGain = mixOscGain (sMix);
        noiseMixGain = mixNoiseGain (sMix);

        const float eqGain = clampLocal (sEqGain, -40.0f, 40.0f);
        levelGain = sLevel <= -60.0f ? 0.0f : dbToGain (clampLocal (sLevel, -60.0f, 10.0f));
        if (eqGain > 0.0f)
            levelGain *= dbToGain (-0.5f * eqGain);

        const float panAngle = (clampLocal (sPan, -1.0f, 1.0f) + 1.0f) * 0.25f * pi;
        panLGain = (float) std::cos (panAngle) * 1.41421356f; // centre pan is unity
        panRGain = (float) std::sin (panAngle) * 1.41421356f;

        const float rate = sModRate;
        if (pitchMode() == 0)
        {
            if (rate <= 0.0f)
                modDecayCoef = 1.0f; // infinite rate setting: hold maximum excursion
            else
            {
                const float samples = (float) jmaxDouble (1.0, rate * 0.001 * sr);
                modDecayCoef = (float) std::pow (envFloor, 1.0f / samples);
            }
        }
        else if (pitchMode() == 1)
        {
            const float w = twoPi * clampLocal (rate, 0.0f, 2000.0f) / (float) sr;
            modRotS = (float) std::sin (w);
            modRotC = (float) std::cos (w);
        }
        else
        {
            const float r = clampLocal (rate, 0.0f, 20000.0f);
            randomModAlpha = r <= 0.0f ? 0.0f : 1.0f;
            randomModGain = 1.0f;
            if (r > 0.0f)
            {
                const float w0 = twoPi * r / (float) sr;
                const float alpha = (float) std::sin (w0) / 1.41421356f;
                const float cw = (float) std::cos (w0);
                const float a0 = 1.0f + alpha;
                mfB0 = ((1.0f - cw) * 0.5f) / a0;
                mfB1 = (1.0f - cw) / a0;
                mfB2 = mfB0;
                mfA1 = (-2.0f * cw) / a0;
                mfA2 = (1.0f - alpha) / a0;

                const double a1 = mfA1, a2 = mfA2;
                const double r0den = (1.0 - a2) * ((1.0 + a2) * (1.0 + a2) - a1 * a1);
                const double r0 = (1.0 + a2) / jmaxDouble (r0den, 1.0e-12);
                const double r1 = -a1 / (1.0 + a2) * r0;
                const double r2 = -a1 * r1 - a2 * r0;
                const double b0 = mfB0, b1 = mfB1, b2 = mfB2;
                const double power = (b0 * b0 + b1 * b1 + b2 * b2) * r0
                                   + 2.0 * (b0 * b1 + b1 * b2) * r1
                                   + 2.0 * b0 * b2 * r2;
                randomModGain = 0.825f * (float) (1.0 / std::sqrt (jmaxDouble (power, 1.0e-12)));
            }
        }
    }

    float processPitchMod()
    {
        if (pitchMode() == 0)
        {
            const float out = modEnv;
            modEnv *= modDecayCoef;
            return out;
        }

        if (pitchMode() == 1)
        {
            const float out = modLfoS;
            float ns = modLfoS * modRotC + modLfoC * modRotS;
            float nc = modLfoC * modRotC - modLfoS * modRotS;
            if (++modLfoRenormCounter >= 256)
            {
                modLfoRenormCounter = 0;
                const float gain = 1.5f - 0.5f * (ns * ns + nc * nc);
                ns *= gain;
                nc *= gain;
            }
            modLfoS = ns;
            modLfoC = nc;
            return out;
        }

        if (randomModAlpha > 0.0f)
        {
            const float n = nextNoise (modNoiseState);
            randomModState = processBiquad (n, mfB0, mfB1, mfB2, mfA1, mfA2, mfZ1, mfZ2);
        }
        return randomModState * randomModGain;
    }

    float processOscillator (float freqHz)
    {
        // The original documents oversampled oscillators. Eight cheap internal
        // steps plus boxcar decimation reproduce its measured high-frequency
        // sine droop closely while keeping the non-oscillator engine at base rate.
        constexpr int oversample = 8;
        const float f = clampLocal (freqHz, 0.0f, (float) sr * 64.0f);
        const double phaseInc = (double) f / (sr * (double) oversample);
        float dt = (float) (phaseInc - std::floor (phaseInc));
        if (dt <= 0.0f) dt = 1.0e-6f;
        dt = clampLocal (dt, 1.0e-6f, 0.5f);

        // The decimator supplies part of the high-frequency loss; these small
        // pitch-dependent correction widths reproduce the remaining measured
        // harmonic decay without sacrificing the fundamental like the old fit did.
        const float sawWidth = 0.79f + f * (1.0f / 5600.0f);
        static constexpr float triFreqs[] = { 1000.0f, 2000.0f, 3000.0f, 5000.0f };
        static constexpr float triWidths[] = { 0.31f, 0.44f, 0.81f, 1.13f };
        float triWidth = triWidths[3];
        if (f <= triFreqs[0]) triWidth = triWidths[0];
        else for (int i = 0; i < 3; ++i)
        {
            if (f <= triFreqs[i + 1])
            {
                const float u = (f - triFreqs[i]) / (triFreqs[i + 1] - triFreqs[i]);
                triWidth = triWidths[i] + (triWidths[i + 1] - triWidths[i]) * u;
                break;
            }
        }

        float wSine, wTri, wSaw;
        morphWeights (sWave, wSine, wTri, wSaw);
        const float triDt = clampLocal (dt * (float) oversample * triWidth, 1.0e-6f, 0.5f);
        const float sawDt = clampLocal (dt * (float) oversample * sawWidth, 1.0e-6f, 0.5f);

        float sum = 0.0f;
        for (int k = 0; k < oversample; ++k)
        {
            oscPhase += phaseInc;
            oscPhase -= std::floor (oscPhase);

            if (wSine > 0.0f) sum += wSine * fastSinTurns ((float) oscPhase);
            if (wTri > 0.0f)  sum += wTri * triangleWave ((float) oscPhase, triDt);
            if (wSaw > 0.0f)  sum += wSaw * (1.0f - 2.0f * (float) oscPhase + polyBlep ((float) oscPhase, sawDt));
        }

        const float nyquist = (float) sr * 0.5f;
        const float fadeStart = (float) sr * 0.48f;
        const float x = clampLocal ((f - fadeStart) / (nyquist * 1.1f - fadeStart), 0.0f, 1.0f);
        const float compDb = wSine * oscillatorFundamentalCompDb (0, f)
                           + wTri * oscillatorFundamentalCompDb (1, f)
                           + wSaw * oscillatorFundamentalCompDb (2, f);
        return (sum / (float) oversample) * dbToGain (compDb)
             * (1.0f - x * x * (3.0f - 2.0f * x));
    }

    static float oscillatorFundamentalCompDb (int wave, float freqHz)
    {
        static constexpr float freqs[] = { 300.0f, 1000.0f, 3000.0f, 5000.0f, 8000.0f, 12000.0f, 16000.0f, 20000.0f };
        static constexpr float sineDb[] = { 0.07f, 0.07f, 0.06f, 0.06f, 0.06f, 0.07f, 0.11f, 0.18f };
        static constexpr float triDb[]  = { 0.06f, 0.06f, 0.43f, 0.94f, 1.33f, 2.74f, 5.12f, 7.91f };
        static constexpr float sawDb[]  = { 0.15f, 0.42f, 1.56f, 3.43f, 5.21f, 7.10f, 7.15f, 7.21f };
        const float* table = wave == 1 ? triDb : (wave == 2 ? sawDb : sineDb);
        const float f = clampLocal (freqHz, freqs[0], freqs[7]);
        if (f <= freqs[0]) return table[0];
        for (int i = 0; i < 7; ++i)
        {
            if (f <= freqs[i + 1])
            {
                const float x0 = std::log (freqs[i]);
                const float x1 = std::log (freqs[i + 1]);
                const float t = (std::log (f) - x0) / (x1 - x0);
                return table[i] + (table[i + 1] - table[i]) * t;
            }
        }
        return table[7];
    }

    void renderBlock (float* outL, float* outR, int numSamples)
    {
        const float noteTranspose = (float) std::pow (2.0, (note - 60) / 12.0);

        for (int i = 0; i < numSamples; ++i)
        {
            // one-pole control smoothing; coefficient calculations remain at control-block rate
            const float freq   = smooth (sFreq, params.oscFreqHz);
            smooth (sWave, params.oscWave);
            smooth (sFiltMode, params.noiseFiltMode);
            const float modAmt = smooth (sModAmt, effectiveModAmount());
            smooth (sModRate, effectiveModRate());
            smooth (sCutoff, params.noiseFiltFreq);
            smooth (sQ, params.noiseQ);
            smooth (sMix, params.mix);
            smooth (sDist, params.distort);
            smooth (sEqFreq, params.eqFreq);
            smooth (sEqGain, params.eqGainDb);
            smooth (sLevel, params.levelDb);
            smooth (sPan, params.pan);

            float l = 0.0f, r = 0.0f;
            if (active)
            {
                const float oscEnvV = processExpEnv (oscEnv);
                const bool noiseWasActive = ! noiseEnv.done;
                const float noiseEnvV = processNoiseEnv();
                const float modSig = processPitchMod();

                const float pitchSemitones = modAmt * modVelGain * modSig;
                const float pitchMult = fastExp2 (pitchSemitones * (1.0f / 12.0f));
                const float osc = processOscillator (freq * noteTranspose * pitchMult) * oscEnvV * oscVelGain;

                float noiseL = 0.0f, noiseR = 0.0f;
                if (noiseWasActive)
                {
                    if (params.noiseStereo)
                    {
                        noiseL = (float) processNoiseFilter (nextNoise (noiseStateL), nfZ1[0], nfZ2[0]);
                        noiseR = (float) processNoiseFilter (nextNoise (noiseStateR), nfZ1[1], nfZ2[1]);
                    }
                    else
                    {
                        noiseL = noiseR = (float) processNoiseFilter (nextNoise (noiseStateL), nfZ1[0], nfZ2[0]);
                    }
                }
                noiseL *= noiseEnvV * noiseVelGain * noiseLevelComp;
                noiseR *= noiseEnvV * noiseVelGain * noiseLevelComp;

                // measured against original: sine peaks at 0.303 full-scale with level 0;
                // triangle/saw are RMS-matched to the sine in the original, noise is scaled separately
                float wSine, wTri, wSaw;
                morphWeights (sWave, wSine, wTri, wSaw);
                const float oscNorm = 0.303f * (wSine + 1.225f * (wTri + wSaw));
                const float nGain = kNoiseGain * noiseFiltGain;
                l = osc * oscNorm * oscMixGain + noiseL * nGain * noiseMixGain;
                r = osc * oscNorm * oscMixGain + noiseR * nGain * noiseMixGain;

                // Microtonic order: mix -> distortion -> EQ.
                l = applyDistortion (l);
                r = applyDistortion (r);

                if (std::fabs (clampLocal (sEqGain, -40.0f, 40.0f)) >= 0.5f)
                {
                    l = processBiquad (l, eqB0, eqB1, eqB2, eqA1, eqA2, eqZ1[0], eqZ2[0]);
                    r = processBiquad (r, eqB0, eqB1, eqB2, eqA1, eqA2, eqZ1[1], eqZ2[1]);
                }

                l *= levelGain * panLGain;
                r *= levelGain * panRGain;

                if ((oscEnv.done || oscEnvV <= 0.0f) && noiseEnv.done)
                {
                    active = false;
                    l = r = 0.0f;
                }
            }

            outL[i] = l;
            outR[i] = r;
        }
    }

    float smooth (float& state, float target) const
    {
        state += (target - state) * smoothCoef;
        if (state > -1e-20f && state < 1e-20f) state = 0.0f;
        return state;
    }

    double sr = 44100.0;
    Params params;

    int note = 60;
    float vel = 0.0f;
    bool active = false;

    float noiseLevelComp = 1.0f;
    double oscPhase = 0.0;
    float modEnv = 0.0f;
    float modLfoS = 1.0f, modLfoC = 0.0f;
    int modLfoRenormCounter = 0;
    float randomModState = 0.0f;
    float randomModGain = 1.0f;

    ExpEnv oscEnv;
    ExpEnv noiseExpEnv;
    NoiseEnvState noiseEnv;
    ClapState clap;

    uint32_t noiseStateL = 22222u;
    uint32_t noiseStateR = 0x6d2b79f5u;
    uint32_t modNoiseState = 0x12345678u;

    float oscVelGain = 1.0f, noiseVelGain = 1.0f, modVelGain = 1.0f;

    // noise SVF coefficients/state (nfZ = integrator ic1/ic2) and EQ biquad
    double svfG = 0.0, svfK = 1.0, svfA1 = 1.0, svfA2 = 0.0, svfA3 = 0.0;
    float filtW0 = 1.0f, filtW1 = 0.0f, filtW2 = 0.0f;
    float eqB0 = 1.0f, eqB1 = 0.0f, eqB2 = 0.0f, eqA1 = 0.0f, eqA2 = 0.0f;
    double nfZ1[2] = {}, nfZ2[2] = {};
    float eqZ1[2] = {}, eqZ2[2] = {};

    // control-block derived state
    float oscMixGain = 1.0f, noiseMixGain = 0.0f;
    float noiseFiltGain = 1.0f;
    float levelGain = 1.0f, panLGain = 0.70710678f, panRGain = 0.70710678f;
    float modDecayCoef = 1.0f, modRotS = 0.0f, modRotC = 1.0f, randomModAlpha = 0.0f;
    float mfB0 = 1.0f, mfB1 = 0.0f, mfB2 = 0.0f, mfA1 = 0.0f, mfA2 = 0.0f;
    float mfZ1 = 0.0f, mfZ2 = 0.0f;
    float distOutCorr = 1.0f;
    float distAmount = 0.0f, distDrive = 0.0f, distGain = 1.0f;
    float distClipLimit = 0.0f, distDcBias = 0.0f;
    bool distStrong = false;

    float smoothCoef = 0.01f;
    float sFreq = 100.0f, sModAmt = 0.0f, sModRate = 353.33f;
    float sWave = 0.0f, sFiltMode = 0.0f;
    float sCutoff = 20000.0f, sQ = 0.70710683f, sMix = 0.5f, sDist = 0.0f;
    float sEqFreq = 632.46f, sEqGain = 0.0f, sLevel = 0.0f, sPan = 0.0f;
};
