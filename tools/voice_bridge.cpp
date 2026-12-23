// Small ctypes-friendly bridge around the dependency-free DrumVoice DSP.
// Measurement/fitting tool only; not linked into the shipped plugin.
#include "DrumVoice.h"

#include <algorithm>

namespace
{
DrumVoice::Params decodeParams (const float* v)
{
    DrumVoice::Params p;
    p.oscWave       = v[0];
    p.oscFreqHz     = v[1];
    p.pitchModShape = (int) v[2];
    p.pitchModAmt   = v[3];
    p.pitchModRate  = v[4];
    p.oscAttackMs   = v[5];
    p.oscDecayMs    = v[6];
    p.noiseFiltMode = v[7];
    p.noiseFiltFreq = v[8];
    p.noiseQ        = v[9];
    p.noiseEnvShape = (int) v[10];
    p.noiseAttackMs = v[11];
    p.noiseDecayMs  = v[12];
    p.noiseStereo   = v[13] >= 0.5f;
    p.mix           = v[14];
    p.eqFreq        = v[15];
    p.eqGainDb      = v[16];
    p.distort       = v[17];
    p.levelDb       = v[18];
    p.pan           = v[19];
    p.velOsc        = v[20];
    p.velNoise      = v[21];
    p.velMod        = v[22];
    return p;
}
}

namespace
{
void renderVoice (const float* values, int numSamples, int warmupSamples, float velocity,
                  double sampleRate, float* out, const uint32_t* noiseSeeds)
{
    if (values == nullptr || out == nullptr || numSamples <= 0)
        return;

    DrumVoice voice;
    voice.prepare (sampleRate);
    voice.setParams (decodeParams (values));
    if (noiseSeeds != nullptr)
        voice.setNoiseSeeds (noiseSeeds[0], noiseSeeds[1], noiseSeeds[2]);

    float discardL[512];
    float discardR[512];
    int warmLeft = std::max (0, warmupSamples);
    while (warmLeft > 0)
    {
        const int n = std::min (warmLeft, 512);
        voice.process (discardL, discardR, n);
        warmLeft -= n;
    }

    voice.noteOn (60, velocity);

    float* outL = out;
    float* outR = out + numSamples;
    int done = 0;
    while (done < numSamples)
    {
        const int n = std::min (numSamples - done, 512);
        voice.process (outL + done, outR + done, n);
        done += n;
    }
}
}

extern "C"
{
#if defined (_WIN32)
#define FONIC_EXPORT __declspec(dllexport)
#else
#define FONIC_EXPORT
#endif

FONIC_EXPORT
void fonic_render (const float* values, int numSamples, int warmupSamples, float velocity,
                   double sampleRate, float* out)
{
    renderVoice (values, numSamples, warmupSamples, velocity, sampleRate, out, nullptr);
}

FONIC_EXPORT
void fonic_render_seeded (const float* values, int numSamples, int warmupSamples, float velocity,
                          double sampleRate, float* out, uint32_t noiseSeedL, uint32_t noiseSeedR,
                          uint32_t modNoiseSeed)
{
    const uint32_t seeds[3] = { noiseSeedL, noiseSeedR, modNoiseSeed };
    renderVoice (values, numSamples, warmupSamples, velocity, sampleRate, out, seeds);
}
}
