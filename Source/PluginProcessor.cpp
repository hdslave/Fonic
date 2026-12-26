#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>

std::unique_ptr<juce::FileLogger> FonicAudioProcessor::logger;
int FonicAudioProcessor::loggerRefCount = 0;

namespace
{
constexpr int modeIntervals[7][7] =
{
    { 0, 2, 4, 5, 7, 9, 11 }, // Ionian
    { 0, 2, 3, 5, 7, 9, 10 }, // Dorian
    { 0, 1, 3, 5, 7, 8, 10 }, // Phrygian
    { 0, 2, 4, 6, 7, 9, 11 }, // Lydian
    { 0, 2, 4, 5, 7, 9, 10 }, // Mixolydian
    { 0, 2, 3, 5, 7, 8, 10 }, // Aeolian
    { 0, 1, 3, 5, 6, 8, 10 }  // Locrian
};

float snapFrequencyForSettings (const PitchSnapSettings& settings, float frequency, bool noise)
{
    if (! (noise ? settings.noiseEnabled.load() : settings.oscEnabled.load()))
        return frequency;

    const int degreeMask = noise ? settings.noiseDegrees.load() : settings.oscDegrees.load();
    if (degreeMask == 0)
        return frequency;

    const int key = ((settings.key.load() % 12) + 12) % 12;
    const int mode = juce::jlimit (0, 6, settings.mode.load());

    bool allowedPitchClass[12] = {};
    for (int degree = 0; degree < 7; ++degree)
        if ((degreeMask & (1 << degree)) != 0)
            allowedPitchClass[(key + modeIntervals[mode][degree]) % 12] = true;

    const double targetMidi = 69.0 + 12.0 * std::log2 ((double) frequency / 440.0);
    double bestDistance = 1.0e9;
    int bestMidi = -1;

    // MIDI 16..135 exactly covers the slider's 20 Hz..20 kHz range
    for (int midi = 16; midi <= 135; ++midi)
    {
        if (! allowedPitchClass[midi % 12])
            continue;

        const double distance = std::abs (midi - targetMidi);
        if (distance < bestDistance)
        {
            bestDistance = distance;
            bestMidi = midi;
        }
    }

    return bestMidi < 0 ? frequency
                        : (float) (440.0 * std::pow (2.0, (bestMidi - 69) / 12.0));
}

bool pitchSnapSelfTest()
{
    PitchSnapSettings s;
    s.oscEnabled.store (true);

    auto near = [] (float a, float b, float tolerance) { return std::abs (a - b) <= tolerance; };
    if (! near (snapFrequencyForSettings (s, 445.0f, false), 440.0f, 0.5f))
        return false;

    s.oscDegrees.store (1); // C major, degree I only: 450 Hz is nearest C5
    if (! near (snapFrequencyForSettings (s, 450.0f, false), 523.25f, 1.0f))
        return false;

    s.oscEnabled.store (false);
    return snapFrequencyForSettings (s, 450.0f, false) == 450.0f;
}

// Snaps a millisecond value to the nearest musical duration derived from BPM.
// Candidates are computed, not tabled: beat divisions 1/2..1/512 and multi-beat
// lengths up to 32 beats, each in normal, dotted (x1.5) and triplet (x2/3) form.
float snapTimeMs (float ms, double bpm)
{
    if (ms <= 0.0f)
        return 0.0f;

    const double beat = 60000.0 / juce::jlimit (20.0, 999.0, bpm);
    double best = ms;
    double bestDistance = 1.0e18;

    for (int e = -5; e <= 9; ++e)
    {
        const double len = beat * std::pow (2.0, -(double) e);
        for (double variant : { 1.0, 1.5, 2.0 / 3.0 })
        {
            const double candidate = len * variant;
            const double distance = std::abs (candidate - (double) ms);
            if (distance < bestDistance)
            {
                bestDistance = distance;
                best = candidate;
            }
        }
    }

    return (float) best;
}

bool timeSnapSelfTest()
{
    // 120 BPM: beat = 500 ms. 510 -> 500 (quarter), 760 -> 750 (dotted quarter),
    // 340 -> 333.3 (triplet quarter), 12 -> 11.72 (1/256 triplet-ish), 0 stays 0.
    auto near = [] (float a, float b, float t) { return std::abs (a - b) <= t; };
    return near (snapTimeMs (510.0f, 120.0), 500.0f, 0.5f)
        && near (snapTimeMs (760.0f, 120.0), 750.0f, 0.5f)
        && near (snapTimeMs (340.0f, 120.0), 333.333f, 1.0f)
        && snapTimeMs (0.0f, 120.0) == 0.0f
        && snapTimeMs (7900.0f, 120.0) == 8000.0f; // 16 beats
}

juce::NormalisableRange<float> makeExponentialRange (
    float lo, float hi,
    juce::NormalisableRange<float>::ValueRemapFunction snapToLegalValue = {})
{
    return juce::NormalisableRange<float> (lo, hi,
        [] (float start, float end, float x) { return start * (float) std::pow (end / start, x); },
        [] (float start, float end, float y) { return (float) std::log (y / start) / (float) std::log (end / start); },
        std::move (snapToLegalValue));
}

juce::NormalisableRange<float> makeFrequencySnapRange (PitchSnapSettings& settings, bool noise)
{
    return makeExponentialRange (20.0f, 20000.0f,
        [&settings, noise] (float start, float end, float value)
        {
            return juce::jlimit (start, end, snapFrequencyForSettings (settings, value, noise));
        });
}
}

//==============================================================================
juce::AudioProcessorValueTreeState::ParameterLayout FonicAudioProcessor::createParameterLayout (PitchSnapSettings& pitchSnap, TimeSnapSettings& timeSnap)
{
    using APF = juce::AudioParameterFloat;
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    auto skewed = [] (float lo, float hi)
    {
        return juce::NormalisableRange<float> (lo, hi, 0.0f, 0.3f);
    };
    auto lin = [] (float lo, float hi)
    {
        return juce::NormalisableRange<float> (lo, hi);
    };

    // Microtonic/PO-32 control curves. Keeping these in the host parameters makes
    // automation and knob travel match the original instrument, not just the DSP values.
    auto attackRange = [&timeSnap] (TimeSnapSettings::Slot slot)
    {
        auto attackMs = [] (float x)
        {
            return x <= 0.0f ? 0.0f : x * (float) std::pow (10.0f, (12.0f * x - 7.0f) / 5.0f) * 1000.0f;
        };
        return juce::NormalisableRange<float> (0.0f, 10000.0f,
            [attackMs] (float, float, float x) { return attackMs (x); },
            [attackMs] (float, float, float y)
            {
                if (y <= 0.0f) return 0.0f;
                float lo = 0.0f, hi = 1.0f;
                for (int i = 0; i < 40; ++i)
                {
                    const float mid = 0.5f * (lo + hi);
                    if (attackMs (mid) < y) lo = mid; else hi = mid;
                }
                return 0.5f * (lo + hi);
            },
            [&timeSnap, slot] (float, float, float v)
            {
                return timeSnap.enabled[slot].load() ? snapTimeMs (v, timeSnap.bpm.load()) : v;
            });
    };
    auto decayRange = [&timeSnap] (TimeSnapSettings::Slot slot)
    {
        return juce::NormalisableRange<float> (10.0f, 10000.0f,
            [] (float, float, float x) { return (float) std::pow (10.0f, 3.0f * x + 1.0f); },
            [] (float, float, float y) { return ((float) std::log10 (y) - 1.0f) / 3.0f; },
            [&timeSnap, slot] (float, float, float v)
            {
                return timeSnap.enabled[slot].load() ? snapTimeMs (v, timeSnap.bpm.load()) : v;
            });
    };
    auto modAmountRange = []
    {
        return juce::NormalisableRange<float> (-96.0f, 96.0f,
            [] (float, float, float x)
            {
                const float bipolar = 2.0f * x - 1.0f;
                return bipolar * std::fabs (bipolar) * 96.0f;
            },
            [] (float, float, float y)
            {
                const float magnitude = std::sqrt (juce::jlimit (0.0f, 1.0f, std::fabs (y) / 96.0f));
                return 0.5f + (y < 0.0f ? -0.5f : 0.5f) * magnitude;
            });
    };
    auto levelRange = []
    {
        auto levelDb = [] (float x)
        {
            return x <= 0.0f ? -60.0f : 60.0f * x - 49.0f - 1.0f / x;
        };
        return juce::NormalisableRange<float> (-60.0f, 10.0f,
            [levelDb] (float, float, float x)
            {
                return juce::jlimit (-60.0f, 10.0f, levelDb (x));
            },
            [levelDb] (float, float, float y)
            {
                if (y <= -60.0f) return 0.0f;
                float lo = 1.0e-5f, hi = 1.0f;
                for (int i = 0; i < 48; ++i)
                {
                    const float mid = 0.5f * (lo + hi);
                    if (levelDb (mid) < y) lo = mid; else hi = mid;
                }
                return 0.5f * (lo + hi);
            });
    };

    // oscillator
    layout.add (std::make_unique<APF> ("oscWave", "OSC Waveform",
                                       juce::NormalisableRange<float> (0.0f, 2.0f), 0.0f));
    layout.add (std::make_unique<APF> ("oscFreq",     "OSC Freq",      makeFrequencySnapRange (pitchSnap, false), 632.46f));
    layout.add (std::make_unique<juce::AudioParameterChoice> ("pitchModShape", "Pitch Mod Shape",
                                                              juce::StringArray { "Decaying", "Sine", "Random" }, 0));
    layout.add (std::make_unique<APF> ("pitchModAmt", "Pitch Mod Amount", modAmountRange(), 0.0f));
    layout.add (std::make_unique<APF> ("pitchModRate", "Pitch Mod Rate",  skewed (0.0f, 20000.0f), 353.33f));
    layout.add (std::make_unique<APF> ("oscAttack",   "OSC Attack",     attackRange (TimeSnapSettings::oscAttack), 0.0f));
    layout.add (std::make_unique<APF> ("oscDecay",    "OSC Decay",      decayRange (TimeSnapSettings::oscDecay), 316.23f));

    // noise
    layout.add (std::make_unique<APF> ("noiseFiltMode", "Filter Mode",
                                       juce::NormalisableRange<float> (0.0f, 2.0f), 0.0f));
    layout.add (std::make_unique<APF> ("noiseFiltFreq", "Filter Freq",   makeFrequencySnapRange (pitchSnap, true), 20000.0f));
    layout.add (std::make_unique<APF> ("noiseQ",      "Filter Q",        makeExponentialRange (0.1f, 10000.0f), 0.7071f));
    layout.add (std::make_unique<juce::AudioParameterChoice> ("noiseEnvShape", "Noise Env Shape",
                                                              juce::StringArray { "Exponential", "Linear", "Clap" }, 0));
    layout.add (std::make_unique<APF> ("noiseAttack", "Noise Attack",    attackRange (TimeSnapSettings::noiseAttack), 0.0f));
    // same 0.3-skew curve as before, written out so the snap hook can use the conversion constructor
    auto noiseDecayRange = juce::NormalisableRange<float> (6.6667f, 10000.0f,
        [] (float start, float end, float x) { return start + (end - start) * (float) std::exp (std::log (x) / 0.3); },
        [] (float start, float end, float y) { return (float) std::pow ((y - start) / (end - start), 0.3); },
        [&timeSnap] (float, float, float v)
        {
            return timeSnap.enabled[TimeSnapSettings::noiseDecay].load()
                   ? snapTimeMs (v, timeSnap.bpm.load()) : v;
        });
    layout.add (std::make_unique<APF> ("noiseDecay",  "Noise Decay",     noiseDecayRange, 316.23f));
    layout.add (std::make_unique<juce::AudioParameterChoice> ("noiseStereo", "Noise Stereo",
                                                              juce::StringArray { "Off", "On" }, 0));

    // mix / output
    layout.add (std::make_unique<APF> ("mix",         "Mix",            lin (0.0f, 1.0f), 0.5f));
    layout.add (std::make_unique<APF> ("eqFreq",      "EQ Freq",        makeExponentialRange (20.0f, 20000.0f), 632.46f));
    layout.add (std::make_unique<APF> ("eqGain",      "EQ Gain",        lin (-40.0f, 40.0f), 0.0f));
    layout.add (std::make_unique<APF> ("distort",     "Distort",        lin (0.0f, 1.0f), 0.0f));
    layout.add (std::make_unique<APF> ("level",       "Level",          levelRange(), 0.0f));
    layout.add (std::make_unique<APF> ("pan",         "Pan",            lin (-1.0f, 1.0f), 0.0f));

    // velocity routing
    layout.add (std::make_unique<APF> ("velOsc",      "Vel > OSC",      lin (0.0f, 2.0f), 0.0f));
    layout.add (std::make_unique<APF> ("velNoise",    "Vel > Noise",    lin (0.0f, 2.0f), 0.0f));
    layout.add (std::make_unique<APF> ("velMod",      "Vel > Mod",      lin (0.0f, 2.0f), 0.0f));

    for (unsigned i = fonic::VelBody; i < fonic::ParameterCount; ++i)
    {
        const auto& c = fonic::advanced[i - fonic::VelBody];
        if (fonic::toggle (i))
            layout.add (std::make_unique<juce::AudioParameterBool> (c.key, c.name, false));
        else if (i == fonic::PressureTarget)
            layout.add (std::make_unique<juce::AudioParameterChoice> (c.key, c.name,
                juce::StringArray { "Off", "Cutoff", "Pitch Mod", "Mix", "Morph" }, 0));
        else
            layout.add (std::make_unique<APF> (c.key, c.name, juce::NormalisableRange<float>
                (c.low, c.high, fonic::steppedControl (i) ? 1.f : 0.f), c.initial,
                juce::AudioParameterFloatAttributes().withLabel (c.unit)));
    }
    return layout;
}

//==============================================================================
FonicAudioProcessor::FonicAudioProcessor()
     : AudioProcessor (BusesProperties()
                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
       apvts (*this, nullptr, "PARAMETERS", createParameterLayout (pitchSnap, timeSnap))
{
    for (int i = 0; i < dialCount; ++i)
    {
        auto* p = dynamic_cast<juce::AudioProcessorParameterWithID*> (getParameters()[i]);
        dials[i] = apvts.getRawParameterValue (p->paramID);
    }
    // bootstrap logging before anything else can fail silently
    if (loggerRefCount++ == 0)
    {
        auto logFile = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                           .getChildFile ("Fonic").getChildFile ("Fonic.log");
        logFile.getParentDirectory().createDirectory();
        logger = std::unique_ptr<juce::FileLogger> (juce::FileLogger::createDefaultAppLogger (
                                                        logFile.getParentDirectory().getFullPathName(),
                                                        logFile.getFileName(),
                                                        "Fonic log"));
        juce::Logger::setCurrentLogger (logger.get());
    }

    juce::Logger::writeToLog ("Fonic instance created");

    jassert (DrumVoice::selfTest()); // debug builds: fail loudly if the voice is broken
    jassert (pitchSnapSelfTest());
    jassert (timeSnapSelfTest());
}

FonicAudioProcessor::~FonicAudioProcessor()
{
    juce::Logger::writeToLog ("Fonic instance destroyed");

    if (--loggerRefCount == 0)
    {
        juce::Logger::setCurrentLogger (nullptr); // never leave a dangling logger behind
        logger.reset();
    }
}

//==============================================================================
const juce::String FonicAudioProcessor::getName() const
{
    return JucePlugin_Name;
}

bool FonicAudioProcessor::acceptsMidi() const
{
   #if JucePlugin_WantsMidiInput
    return true;
   #else
    return false;
   #endif
}

bool FonicAudioProcessor::producesMidi() const
{
   #if JucePlugin_ProducesMidiOutput
    return true;
   #else
    return false;
   #endif
}

bool FonicAudioProcessor::isMidiEffect() const
{
   #if JucePlugin_IsMidiEffect
    return true;
   #else
    return false;
   #endif
}

double FonicAudioProcessor::getTailLengthSeconds() const
{
    return tailSeconds.load (std::memory_order_relaxed);
}

int FonicAudioProcessor::getNumPrograms()
{
    return 1;   // NB: some hosts don't cope very well if you tell them there are 0 programs,
                // so this should be at least 1, even if you're not really implementing programs.
}

int FonicAudioProcessor::getCurrentProgram()
{
    return 0;
}

void FonicAudioProcessor::setCurrentProgram (int index)
{
}

const juce::String FonicAudioProcessor::getProgramName (int index)
{
    return {};
}

void FonicAudioProcessor::changeProgramName (int index, const juce::String& newName)
{
}

//==============================================================================
void FonicAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    voice.prepare (sampleRate);
    playing.prepare (sampleRate);
    pressures.fill (0);
    bends.fill (0);
    extended = false;
    playingChannel = 0;
    voiceBuffer.setSize (2, juce::jmax (64, samplesPerBlock));
    juce::Logger::writeToLog ("prepareToPlay: sr=" + juce::String (sampleRate)
                              + " block=" + juce::String (samplesPerBlock));
}

void FonicAudioProcessor::releaseResources()
{
    voice.reset();
    playing.reset();
}

#ifndef JucePlugin_PreferredChannelConfigurations
bool FonicAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    // synth: no inputs, mono or stereo out
    if (layouts.getMainInputChannelSet() != juce::AudioChannelSet::disabled())
        return false;

    if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::mono()
     && layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
        return false;

    return true;
}
#endif

void FonicAudioProcessor::resnapParameters()
{
    for (bool noise : { false, true })
    {
        auto* param = dynamic_cast<juce::AudioParameterFloat*> (
            apvts.getParameter (noise ? "noiseFiltFreq" : "oscFreq"));
        if (param == nullptr)
            continue;

        const float snapped = snapFrequencyForSettings (pitchSnap, param->get(), noise);
        if (std::abs (param->get() - snapped) > 0.001f)
            param->setValueNotifyingHost (param->convertTo0to1 (snapped));
    }

    static const char* timeIds[TimeSnapSettings::numSlots] = { "oscAttack", "oscDecay", "noiseAttack", "noiseDecay" };
    for (int slot = 0; slot < TimeSnapSettings::numSlots; ++slot)
    {
        if (! timeSnap.enabled[slot].load())
            continue;

        auto* param = dynamic_cast<juce::AudioParameterFloat*> (apvts.getParameter (timeIds[slot]));
        if (param == nullptr)
            continue;

        const float snapped = snapTimeMs (param->get(), timeSnap.bpm.load());
        if (std::abs (param->get() - snapped) > 0.001f)
            param->setValueNotifyingHost (param->convertTo0to1 (snapped));
    }
}

void FonicAudioProcessor::setEndpoint (const PatchValues* values)
{
    generation.fetch_add (1);
    if (values)
        for (int i = 0; i < dialCount; ++i) endpoint[i].store ((*values)[i], std::memory_order_relaxed);
    stored = values != nullptr;
    generation.fetch_add (1);
}

void FonicAudioProcessor::captureB()
{
    PatchValues values;
    for (int i = 0; i < dialCount; ++i) values[i] = dials[i]->load();
    setEndpoint (&values);
    updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
}

void FonicAudioProcessor::clearB()
{
    setEndpoint (nullptr);
    updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
}

void FonicAudioProcessor::pushParamsToVoice (bool strike)
{
    using namespace fonic;
    const auto revision = generation.load();
    if (revision & 1) return;
    PatchValues a,b;
    const bool morph = stored.load();
    for (int i = 0; i < dialCount; ++i)
    {
        a[i] = dials[i]->load (std::memory_order_relaxed);
        if (morph) b[i] = endpoint[i].load (std::memory_order_relaxed);
    }
    std::atomic_thread_fence (std::memory_order_acquire);
    if (revision != generation.load()) return;
    auto unpack = [] (const PatchValues& v) {
        DrumVoice::Params p;
        p.oscWave = v[0]; p.oscFreqHz = v[1]; p.pitchModShape = (int)v[2];
        p.pitchModAmt = v[3]; p.pitchModRate = v[4]; p.oscAttackMs = v[5]; p.oscDecayMs = v[6];
        p.noiseFiltMode = v[7]; p.noiseFiltFreq = v[8]; p.noiseQ = v[9]; p.noiseEnvShape = (int)v[10];
        p.noiseAttackMs = v[11]; p.noiseDecayMs = v[12]; p.noiseStereo = v[13] >= 0.5f;
        p.mix = v[14]; p.eqFreq = v[15]; p.eqGainDb = v[16]; p.distort = v[17];
        p.levelDb = v[18]; p.pan = v[19]; p.velOsc = v[20]; p.velNoise = v[21]; p.velMod = v[22];
        return p;
    };
    auto& p = playing.patch;
    auto& x = playing.controls;
    p = unpack (a);
    std::copy (a.begin()+23, a.end(), x.data.begin());
    extended = morph;
    for (unsigned i = 0; i < x.data.size(); ++i)
        extended |= x.data[i] != advanced[i].initial;
    if (morph)
    {
        Settings y;
        std::copy (b.begin()+23, b.end(), y.data.begin());
        pair.prepare (p, unpack (b), x, y, {});
        pair.apply (p, x, playing.velocity, playing.pressure, strike);
        p.oscFreqHz = snapFrequencyForSettings (pitchSnap, p.oscFreqHz, false);
        p.noiseFiltFreq = snapFrequencyForSettings (pitchSnap, p.noiseFiltFreq, true);
    }
    auto sync = [&] (float& ms, int slot) {
        if (timeSnap.enabled[slot].load()) ms = snapTimeMs (ms, noteBpm);
    };
    sync (p.oscAttackMs,0); sync (p.oscDecayMs,1);
    sync (p.noiseAttackMs,2); sync (p.noiseDecayMs,3);
    if (extended) playing.update (voice);
    else { voice.setParams (p); voice.updateSecond (x); }
    if (!strike && !voice.isActive())
        tailSeconds.store (voice.getTailSeconds (&x), std::memory_order_relaxed);
}

void FonicAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();

    if (auto* playHead = getPlayHead())
        if (const auto position = playHead->getPosition())
            if (const auto bpm = position->getBpm())
                timeSnap.bpm.store (*bpm);

    pushParamsToVoice();

    const int numSamples = buffer.getNumSamples();
    const int blockSize = voiceBuffer.getNumSamples();
    if (blockSize == 0)
        return; // not prepared yet

    // A host may send more samples than it announced, or none at all with a note.
    int done = 0;
    auto renderTo = [&] (int end)
    {
        while (done < end)
        {
            const int n = juce::jmin (end - done, blockSize);
            auto* l = voiceBuffer.getWritePointer (0);
            auto* r = voiceBuffer.getWritePointer (1);
            if (playing.moving()) playing.process (voice, l, r, n);
            else voice.process (l, r, n);
            if (buffer.getNumChannels() == 1) // a mono output carries both sides, so a panned hit is still heard
                for (int side : { 0, 1 })
                    buffer.addFrom (0, done, voiceBuffer, side, 0, n, 0.5f);
            else
                for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
                    buffer.copyFrom (ch, done, voiceBuffer, juce::jmin (ch, 1), 0, n);
            done += n;
        }
    };

    // render sample-accurately around note-on events; voice is mono, last note wins
    for (const auto metadata : midiMessages)
    {
        const auto msg = metadata.getMessage();
        renderTo (juce::jmin (numSamples - 1, metadata.samplePosition));

        const int ch = msg.getChannel();
        if (msg.isNoteOn())
        {
            noteBpm = timeSnap.bpm.load();
            playing.bend = bends[ch];
            playing.pressure = pressures[ch];
            playing.velocity = msg.getFloatVelocity();
            pushParamsToVoice (true);
            playingChannel = ch;
            bool struck = true;
            if (extended) struck = playing.note (voice, msg.getNoteNumber(), playing.velocity, true);
            else
            {
                playing.reset();
                playing.adopt (msg.getNoteNumber(), msg.getFloatVelocity());
                voice.noteOn (msg.getNoteNumber(), msg.getFloatVelocity());
            }
            // The envelope duration is latched at the strike, even during a morph.
            if (struck)
                tailSeconds.store (voice.getTailSeconds (&playing.controls), std::memory_order_relaxed);
        }
        else if (msg.isNoteOff() && ch == playingChannel && playing.key == msg.getNoteNumber())
            playing.off();
        else if (msg.isAllSoundOff() || msg.isAllNotesOff())
        {
            if (ch == playingChannel) { voice.reset(); playing.reset(); }
        }
        else if (msg.isPitchWheel() || msg.isChannelPressure() || msg.isAftertouch())
        {
            if (msg.isPitchWheel()) bends[ch] = (msg.getPitchWheelValue()-8192) / 4096.f;
            if (msg.isChannelPressure()) pressures[ch] = msg.getChannelPressureValue()/127.f;
            if (ch != playingChannel || (msg.isAftertouch() && playing.key != msg.getNoteNumber())) continue;
            if (msg.isPitchWheel()) playing.bend = bends[ch];
            else playing.pressure = msg.isAftertouch() ? msg.getAfterTouchValue()/127.f : pressures[ch];
            if (extended) pushParamsToVoice();
        }
    }

    renderTo (numSamples);
}

//==============================================================================
bool FonicAudioProcessor::hasEditor() const
{
    return true;
}

juce::AudioProcessorEditor* FonicAudioProcessor::createEditor()
{
    return new FonicAudioProcessorEditor (*this);
}

//==============================================================================
// Key, mode and the snap switches are not host parameters. They are kept as properties of the state, with the tempo
// the times were snapped at. A state without them has every snap off, as a new instance does.
namespace
{
constexpr const char* timeSnapIds[TimeSnapSettings::numSlots] = { "snapOscAttack", "snapOscDecay", "snapNoiseAttack", "snapNoiseDecay" };
}

void FonicAudioProcessor::saveSnap (juce::ValueTree& state) const
{
    auto set = [&state] (const char* id, const juce::var& value) { state.setProperty (id, value, nullptr); };
    set ("snapKey", pitchSnap.key.load());
    set ("snapMode", pitchSnap.mode.load());
    set ("snapOsc", pitchSnap.oscEnabled.load());
    set ("snapNoise", pitchSnap.noiseEnabled.load());
    set ("snapOscDegrees", pitchSnap.oscDegrees.load());
    set ("snapNoiseDegrees", pitchSnap.noiseDegrees.load());
    set ("snapBpm", timeSnap.bpm.load());
    for (int slot = 0; slot < TimeSnapSettings::numSlots; ++slot)
        set (timeSnapIds[slot], timeSnap.enabled[slot].load());
}

void FonicAudioProcessor::restoreSnap (const juce::ValueTree& state)
{
    auto number = [&state] (const char* id, int fallback, int max)
    {
        return juce::jlimit (0, max, (int) state.getProperty (id, fallback));
    };
    pitchSnap.key.store (number ("snapKey", 0, 11));
    pitchSnap.mode.store (number ("snapMode", 0, 6));
    pitchSnap.oscEnabled.store (number ("snapOsc", 0, 1) != 0);
    pitchSnap.noiseEnabled.store (number ("snapNoise", 0, 1) != 0);
    pitchSnap.oscDegrees.store (number ("snapOscDegrees", 0x7f, 0x7f));
    pitchSnap.noiseDegrees.store (number ("snapNoiseDegrees", 0x7f, 0x7f));
    for (int slot = 0; slot < TimeSnapSettings::numSlots; ++slot)
        timeSnap.enabled[slot].store (number (timeSnapIds[slot], 0, 1) != 0);
    // Until the host reports its tempo, the times keep the one they were saved at.
    if (const double bpm = state.getProperty ("snapBpm", 0.0); bpm > 0.0)
        timeSnap.bpm.store (bpm);
    snapRestored.sendChangeMessage();
}

void FonicAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    saveSnap (state);
    if (stored.load())
    {
        juce::ValueTree b ("FonicB");
        for (int i = 0; i < dialCount; ++i)
            b.setProperty ("dial" + juce::String (i),endpoint[i].load(),nullptr);
        state.addChild (b, -1, nullptr);
    }
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void FonicAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    // presets generated offline carry plain-text XML; host-saved states are binary XML
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr)
        xml = juce::XmlDocument::parse (juce::String::fromUTF8 ((const char*) data, sizeInBytes));

    if (xml != nullptr)
    {
        if (xml->hasTagName (apvts.state.getType()))
        {
            // Setting a parameter snaps it. The saved values are right as they are, also when the tempo was
            // changed after they were set: restore them with every snap off.
            auto state = juce::ValueTree::fromXml (*xml);
            const auto b = state.getChildWithName ("FonicB");
            PatchValues values{};
            if (b.isValid())
            {
                for (int i = 0; i < dialCount; ++i)
                {
                    const auto name = "dial" + juce::String (i);
                    const auto range = dynamic_cast<juce::RangedAudioParameter*> (getParameters()[i])->getNormalisableRange();
                    if (!b.hasProperty (name)) return;
                    values[i] = (float)b[name];
                    if (!std::isfinite (values[i]) || values[i] < range.start || values[i] > range.end) return;
                }
                state.removeChild (b, nullptr);
            }
            for (const auto& c : fonic::advanced)
                if (!state.getChildWithProperty ("id", c.key).isValid())
                {
                    juce::ValueTree missing ("PARAM");
                    missing.setProperty ("id", c.key, nullptr);
                    missing.setProperty ("value", c.initial, nullptr);
                    state.addChild (missing, -1, nullptr);
                }
            setEndpoint (b.isValid() ? &values : nullptr);
            restoreSnap (juce::ValueTree());
            apvts.replaceState (state);
            restoreSnap (state);
        }
        else
            juce::Logger::writeToLog ("setStateInformation: unexpected state XML, ignored");
    }
    else
    {
        juce::Logger::writeToLog ("setStateInformation: could not parse state, ignored");
    }
}

//==============================================================================
// This creates new instances of the plugin..
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new FonicAudioProcessor();
}
