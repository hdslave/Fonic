// SPDX-License-Identifier: MIT
//
// Pitch and time snapping, ported unchanged from the JUCE plug-in (Source/PluginProcessor.cpp) so both plug-ins
// quantize identically. Pitch snap moves a frequency to the nearest note of the key/mode's scale, restricted to the
// degrees the degree mask allows. Time snap moves a millisecond value to the nearest musical duration of the tempo:
// beat divisions 1/2..1/512 and multi-beat lengths up to 32 beats, each plain, dotted and triplet.
#pragma once

#include <cmath>
#include <initializer_list>

namespace fonic
{
constexpr int kModeIntervals[7][7] = {
    {0, 2, 4, 5, 7, 9, 11}, // Ionian
    {0, 2, 3, 5, 7, 9, 10}, // Dorian
    {0, 1, 3, 5, 7, 8, 10}, // Phrygian
    {0, 2, 4, 6, 7, 9, 11}, // Lydian
    {0, 2, 4, 5, 7, 9, 10}, // Mixolydian
    {0, 2, 3, 5, 7, 8, 10}, // Aeolian
    {0, 1, 3, 5, 6, 8, 10}  // Locrian
};
inline constexpr const char* kKeyNames[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
inline constexpr const char* kModeNames[] = {"Ionian", "Dorian", "Phrygian", "Lydian", "Mixolydian", "Aeolian", "Locrian"};

// The frequency of every note the search can return, worked out when the plug-in loads. The unit's C library
// needs far longer than usual for a few results of pow, and a hit or a knob move asks for one on the audio thread.
struct NoteFrequencies
{
    static constexpr int kFirst = 16, kLast = 135;
    double hz[kLast - kFirst + 1];
    NoteFrequencies()
    {
        for (int m = kFirst; m <= kLast; ++m)
            hz[m - kFirst] = 440.0 * std::pow(2.0, (m - 69) / 12.0);
    }
};
inline const NoteFrequencies kNoteFrequencies;

inline double snapFrequency(double frequency, int key, int mode, int degreeMask)
{
    if (degreeMask == 0)
        return frequency;
    key = ((key % 12) + 12) % 12;
    mode = mode < 0 ? 0 : mode > 6 ? 6 : mode;
    bool allowed[12] = {};
    for (int degree = 0; degree < 7; ++degree)
        if ((degreeMask & (1 << degree)) != 0)
            allowed[(key + kModeIntervals[mode][degree]) % 12] = true;

    const double targetMidi = 69.0 + 12.0 * std::log2(frequency / 440.0);
    // Search outwards in the original MIDI range. Stop at the first
    // allowed note on each side, preferring the lower one on a tie.
    if (!std::isfinite(targetMidi)) return frequency;
    const int centre = targetMidi < 16.0 ? 16 : targetMidi > 135.0 ? 135 : (int) targetMidi;
    int bestMidi = -1;
    for (int m = centre; m >= 16; --m)
        if (allowed[m % 12])
        {
            bestMidi = m;
            break;
        }
    for (int m = centre + 1; m <= 135; ++m)
        if (allowed[m % 12])
        {
            if (bestMidi < 0 || std::fabs(m - targetMidi) < std::fabs(bestMidi - targetMidi))
                bestMidi = m;
            break;
        }
    return bestMidi < 0 ? frequency : kNoteFrequencies.hz[bestMidi - NoteFrequencies::kFirst];
}

// The mapper is used by four parameters and the display. Keep a
// single copy on the unit when the compiler unrolls the search.
#if defined(__arm__) && defined(__GNUC__)
__attribute__((noinline))
#endif
inline double snapTime(double ms, double bpm)
{
    if (ms <= 0.0)
        return 0.0;
    bpm = bpm < 20.0 ? 20.0 : bpm > 999.0 ? 999.0 : bpm;
    const double beat = 60000.0 / bpm;
    double best = ms, bestDistance = 1.0e18;
    // Exact powers of two, longest first to preserve the original tie order.
    double len = beat * 32.0;
    for (int e = -5; e <= 9; ++e, len *= 0.5)
    {
        // Skip an octave only if even its shortest triplet is
        // farther away than the next triplet. Keep the final octave.
        if (e < 9 && len > 3.0 * ms)
            continue;
        for (double variant : {1.0, 1.5, 2.0 / 3.0})
        {
            const double candidate = len * variant;
            const double distance = std::fabs(candidate - ms);
            if (distance < bestDistance)
            {
                bestDistance = distance;
                best = candidate;
            }
        }
        if (len * 1.5 <= ms) break; // all later candidates are shorter
    }
    return best;
}
} // namespace fonic
