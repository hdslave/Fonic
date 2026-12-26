#pragma once

#include <JuceHeader.h>
#include "PluginProcessor.h"

//==============================================================================
class FonicLookAndFeel : public juce::LookAndFeel_V4
{
public:
    FonicLookAndFeel();

    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height,
                           float sliderPos, float startAngle, float endAngle,
                           juce::Slider&) override;

    void drawLinearSlider (juce::Graphics&, int x, int y, int width, int height,
                           float sliderPos, float minPos, float maxPos,
                           juce::Slider::SliderStyle, juce::Slider&) override;

    int getSliderThumbRadius (juce::Slider&) override;

    // shared drawing helpers, also used by the editor and the shape selectors
    static void roundButton (juce::Graphics&, juce::Rectangle<float>, bool lit);
    static void squareButton (juce::Graphics&, juce::Rectangle<float>, bool lit);
    static void groove (juce::Graphics&, juce::Rectangle<float>, float corner);
    static void recess (juce::Graphics&, juce::Rectangle<float>, float corner);
    static void embossText (juce::Graphics&, const juce::String&, juce::Rectangle<int>,
                            juce::Justification, float size, bool bold = false);
    static void rotatedText (juce::Graphics&, const juce::String&, int cx, int cy, float size);
    static juce::Font makeFont (float size, bool bold);

    static const juce::Colour panelTop, panelBottom, shade, capsuleHi, capsuleLo, blue, blueLight, text;
};

//==============================================================================
// Round icon buttons (waveform / mod shape / filter mode / env shape) with radio
// behaviour, bound to a choice parameter. Laid out evenly along the longer axis.
class ShapeSelector : public juce::Component
{
public:
    enum IconType { oscWave, modShape, filterMode, envShape, stereoMode };

    ShapeSelector (juce::RangedAudioParameter& param, IconType type, int numIcons, bool vertical);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;

    static void drawIcon (juce::Graphics&, IconType, int iconIndex,
                          juce::Rectangle<float> area, juce::Colour colour);

private:
    juce::Rectangle<float> cell (int i) const;

    juce::ParameterAttachment attachment;
    IconType iconType;
    int count;
    bool isVertical;
    std::atomic<int> selected { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ShapeSelector)
};

//==============================================================================
// Rotary morph knob (0..2 continuous) with a live glyph inside: the morphed
// oscillator waveform or the morphed LP/BP/HP filter response.
class MorphKnob : public juce::Slider
{
public:
    enum Glyph { waveform, filterResponse };

    explicit MorphKnob (Glyph g) : glyph (g)
    {
        setSliderStyle (juce::Slider::RotaryVerticalDrag);
        setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    }

    void paint (juce::Graphics& g) override
    {
        juce::Slider::paint (g);

        const auto b = getLocalBounds().toFloat();
        const auto c = b.getCentre();
        const float R = juce::jmin (b.getWidth(), b.getHeight()) * 0.5f - 10.0f;
        const auto area = juce::Rectangle<float> (c.x - R * 0.52f, c.y - R * 0.30f, R * 1.04f, R * 0.72f);
        const float morph = (float) getValue();
        const float w0 = juce::jmax (0.0f, 1.0f - morph);
        const float w2 = juce::jmax (0.0f, morph - 1.0f);
        const float w1 = 1.0f - w0 - w2;

        g.setColour (FonicLookAndFeel::text.withAlpha (0.85f));
        juce::Path path;
        constexpr int n = 28;
        for (int i = 0; i <= n; ++i)
        {
            const float u = (float) i / (float) n;
            float v;
            if (glyph == waveform)
            {
                const float sine = std::sin (juce::MathConstants<float>::twoPi * u);
                const float tri = u < 0.25f ? 4.0f * u : (u < 0.75f ? 2.0f - 4.0f * u : 4.0f * u - 4.0f);
                const float saw = 1.0f - 2.0f * u;
                v = w0 * sine + w1 * tri + w2 * saw;
            }
            else
            {
                const float x = std::pow (10.0f, -0.7f + 1.6f * u); // log freq sweep around cutoff
                constexpr float q = 1.5f;
                const float d = std::sqrt ((1.0f - x * x) * (1.0f - x * x) + (x / q) * (x / q)) + 1.0e-6f;
                v = (w0 / d + w1 * (x / q) / d + w2 * x * x / d) * 1.6f - 0.8f;
            }
            const float px = area.getX() + u * area.getWidth();
            const float py = area.getCentreY() - v * area.getHeight() * 0.45f;
            if (i == 0) path.startNewSubPath (px, py);
            else path.lineTo (px, py);
        }
        g.strokePath (path, juce::PathStrokeType (1.3f));
    }

private:
    Glyph glyph;
};

//==============================================================================
// Single noise-stereo toggle: lit = stereo, unlit = mono.
class StereoToggle : public juce::Component
{
public:
    explicit StereoToggle (juce::RangedAudioParameter& param)
        : attachment (param, [this] (float v) { on = v >= 0.5f; repaint(); })
    {
        attachment.sendInitialUpdate();
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (1.5f);
        FonicLookAndFeel::roundButton (g, r, on);
        const float w = r.getWidth() * 0.30f;
        const float cy = r.getCentreY();
        g.setColour (on ? FonicLookAndFeel::blue : FonicLookAndFeel::text);
        if (on)
        {
            g.fillEllipse (r.getCentreX() - w - 1.5f, cy - w * 0.5f, w, w);
            g.fillEllipse (r.getCentreX() + 1.5f, cy - w * 0.5f, w, w);
        }
        else
        {
            g.fillEllipse (r.getCentreX() - w * 0.5f, cy - w * 0.5f, w, w);
        }
    }

    void mouseDown (const juce::MouseEvent&) override
    {
        attachment.setValueAsCompleteGesture (on ? 0.0f : 1.0f);
    }

private:
    juce::ParameterAttachment attachment;
    std::atomic<bool> on { false};
};

//==============================================================================
// Metronome toggle enabling tempo snapping for one time slider.
class TimeSnapToggle : public juce::Component
{
public:
    TimeSnapToggle (FonicAudioProcessor& p, TimeSnapSettings::Slot s) : processor (p), slot (s) {}

    void paint (juce::Graphics& g) override
    {
        const bool on = processor.timeSnap.enabled[slot].load();
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        FonicLookAndFeel::squareButton (g, r, on);

        // metronome: tapered body with a pendulum arm
        auto icon = r.reduced (r.getWidth() * 0.22f, r.getHeight() * 0.14f);
        g.setColour (on ? FonicLookAndFeel::blue : FonicLookAndFeel::text);
        juce::Path body;
        const float inset = icon.getWidth() * 0.18f;
        body.startNewSubPath (icon.getX(), icon.getBottom());
        body.lineTo (icon.getX() + inset, icon.getY());
        body.lineTo (icon.getRight() - inset, icon.getY());
        body.lineTo (icon.getRight(), icon.getBottom());
        body.closeSubPath();
        g.strokePath (body, juce::PathStrokeType (1.1f));
        const float cx = icon.getCentreX();
        g.drawLine (cx, icon.getBottom() - 1.5f, cx + icon.getWidth() * 0.22f, icon.getY() + 1.0f, 1.2f);
        g.fillEllipse (cx + icon.getWidth() * 0.13f, icon.getY() + icon.getHeight() * 0.34f, 2.6f, 2.6f);
    }

    void mouseDown (const juce::MouseEvent&) override
    {
        processor.timeSnap.enabled[slot].store (! processor.timeSnap.enabled[slot].load());
        processor.resnapParameters();
        repaint();
    }

private:
    FonicAudioProcessor& processor;
    TimeSnapSettings::Slot slot;
};

//==============================================================================
// Small note toggle plus arrow opening the per-voice scale-degree menu.
class PitchSnapControl : public juce::Component
{
public:
    PitchSnapControl (FonicAudioProcessor&, bool noise);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    juce::Rectangle<float> noteArea() const;
    juce::Rectangle<float> arrowArea() const;

    FonicAudioProcessor& processor;
    bool isNoise;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PitchSnapControl)
};

//==============================================================================
class FonicAudioProcessorEditor  : public juce::AudioProcessorEditor,
                                   private juce::ChangeListener
{
public:
    FonicAudioProcessorEditor (FonicAudioProcessor&);
    ~FonicAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    FonicAudioProcessor& audioProcessor;
    FonicLookAndFeel lookAndFeel;

    struct Control
    {
        juce::String paramID;
        juce::Slider slider;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    juce::OwnedArray<Control> controls;
    juce::LookAndFeel_V4 advancedStyle;
    juce::Component advancedPanel;
    juce::OwnedArray<Control> advancedControls;
    juce::OwnedArray<juce::Label> advancedLabels;
    juce::TextButton advancedButton {"Advanced"}, captureButton {"Copy A to B"}, clearButton {"Clear B"};
    juce::OwnedArray<ShapeSelector> shapeSelectors;
    juce::ComboBox keySelector, modeSelector;
    std::unique_ptr<PitchSnapControl> oscSnapControl, noiseSnapControl;
    std::unique_ptr<MorphKnob> waveKnob, filtModeKnob;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> waveKnobAttachment, filtModeKnobAttachment;
    std::unique_ptr<StereoToggle> stereoToggle;
    std::unique_ptr<TimeSnapToggle> timeSnapToggles[TimeSnapSettings::numSlots];

    void changeListenerCallback (juce::ChangeBroadcaster*) override; // the host loaded a state
    void showSnap();
    void addControl (const juce::String& paramID, juce::Slider::SliderStyle style);
    void addShapes (const juce::String& paramID, ShapeSelector::IconType type, int numIcons, bool vertical);
    Control* findControl (const juce::String& paramID);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FonicAudioProcessorEditor)
};
