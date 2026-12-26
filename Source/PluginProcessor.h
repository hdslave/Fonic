#pragma once

#include <JuceHeader.h>
#include "DrumVoice.h"
#include "Performance.h"
#include "Morph.h"

//==============================================================================
struct PitchSnapSettings
{
    std::atomic<int> key { 0 };          // 0 = C .. 11 = B
    std::atomic<int> mode { 0 };         // 0 = Ionian .. 6 = Locrian
    std::atomic<bool> oscEnabled { false };
    std::atomic<bool> noiseEnabled { false };
    std::atomic<int> oscDegrees { 0x7f };
    std::atomic<int> noiseDegrees { 0x7f };
};

//==============================================================================
// Per-instance tempo snapping for the four time sliders. BPM follows the host
// playhead; 120 is the fallback when no tempo is reported (e.g. standalone).
struct TimeSnapSettings
{
    enum Slot { oscAttack = 0, oscDecay, noiseAttack, noiseDecay, numSlots };

    std::atomic<bool> enabled[numSlots] {};
    std::atomic<double> bpm { 120.0 };
};

//==============================================================================
class FonicAudioProcessor  : public juce::AudioProcessor
{
public:
    //==============================================================================
    FonicAudioProcessor();
    ~FonicAudioProcessor() override;

    //==============================================================================
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;

   #ifndef JucePlugin_PreferredChannelConfigurations
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
   #endif

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    //==============================================================================
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;

    //==============================================================================
    const juce::String getName() const override;

    bool acceptsMidi() const override;
    bool producesMidi() const override;
    bool isMidiEffect() const override;
    double getTailLengthSeconds() const override;

    //==============================================================================
    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int index, const juce::String& newName) override;

    //==============================================================================
    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    PitchSnapSettings pitchSnap;
    TimeSnapSettings timeSnap;
    juce::ChangeBroadcaster snapRestored; // a loaded state replaced the snap settings: an open editor follows
    juce::AudioProcessorValueTreeState apvts;

    void resnapParameters();
    void captureB();
    void clearB();
    bool hasB() const { return stored.load(); }

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout (PitchSnapSettings&, TimeSnapSettings&);

private:
    //==============================================================================
    DrumVoice voice;
    std::atomic<float> tailSeconds{voice.getTailSeconds()};
    juce::AudioBuffer<float> voiceBuffer; // the voice's left and right
    double noteBpm = 120.0;               // the tempo of the last hit

    // JUCE stores real parameter units, with the snap switches outside APVTS.
    static constexpr int dialCount = 23 + (fonic::ParameterCount - fonic::VelBody);
    using PatchValues = std::array<float,dialCount>;
    std::array<std::atomic<float>*,dialCount> dials{};
    std::array<std::atomic<float>,dialCount> endpoint{};
    std::atomic<bool> stored{false};
    std::atomic<unsigned> generation{0};
    fonic::Performance playing;
    fonic::MorphPlan pair;
    std::array<float,17> bends{}, pressures{};
    int playingChannel = 0;
    bool extended = false;
    void pushParamsToVoice (bool strike = false);
    void setEndpoint (const PatchValues*);
    void saveSnap (juce::ValueTree&) const;
    void restoreSnap (const juce::ValueTree&);

    // shared logger, refcounted across plugin instances (hosts can create several)
    static std::unique_ptr<juce::FileLogger> logger;
    static int loggerRefCount;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FonicAudioProcessor)
};
