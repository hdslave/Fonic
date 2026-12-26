#include "PluginProcessor.h"
#include "PluginEditor.h"

const juce::Colour FonicLookAndFeel::panelTop    { 0xffcbcbc8 };
const juce::Colour FonicLookAndFeel::panelBottom { 0xffb3b3b0 };
const juce::Colour FonicLookAndFeel::shade       { 0xff7c7c78 };
const juce::Colour FonicLookAndFeel::capsuleHi   { 0xfffafaf8 };
const juce::Colour FonicLookAndFeel::capsuleLo   { 0xffc4c4c0 };
const juce::Colour FonicLookAndFeel::blue        { 0xff3f6fd0 };
const juce::Colour FonicLookAndFeel::blueLight   { 0xffd2e2ff };
const juce::Colour FonicLookAndFeel::text        { 0xff3a3a36 };

//==============================================================================
FonicLookAndFeel::FonicLookAndFeel()
{
    setColour (juce::Label::textColourId, text);
}

juce::Font FonicLookAndFeel::makeFont (float size, bool bold)
{
    return juce::Font (juce::FontOptions ("Segoe UI", size, bold ? juce::Font::bold : juce::Font::plain));
}

void FonicLookAndFeel::embossText (juce::Graphics& g, const juce::String& s, juce::Rectangle<int> r,
                                        juce::Justification j, float size, bool bold)
{
    g.setFont (makeFont (size, bold));
    g.setColour (juce::Colours::white.withAlpha (0.7f));
    g.drawText (s, r.translated (0, 1), j, false);
    g.setColour (text);
    g.drawText (s, r, j, false);
}

void FonicLookAndFeel::rotatedText (juce::Graphics& g, const juce::String& s, int cx, int cy, float size)
{
    juce::Graphics::ScopedSaveState state (g);
    g.addTransform (juce::AffineTransform::rotation (-juce::MathConstants<float>::halfPi, (float) cx, (float) cy));
    embossText (g, s, { cx - 50, cy - 8, 100, 16 }, juce::Justification::centred, size);
}

void FonicLookAndFeel::groove (juce::Graphics& g, juce::Rectangle<float> r, float corner)
{
    g.setColour (juce::Colours::white.withAlpha (0.6f));
    g.fillRoundedRectangle (r.translated (0.0f, 1.3f), corner);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff94948f), r.getX(), r.getY(),
                                             juce::Colour (0xffbdbdb9), r.getX(), r.getBottom(), false));
    g.fillRoundedRectangle (r, corner);
    g.setColour (shade.withAlpha (0.55f));
    g.drawRoundedRectangle (r, corner, 1.0f);
    g.setColour (juce::Colours::black.withAlpha (0.14f));
    g.drawRoundedRectangle (r.reduced (1.5f), corner - 1.0f, 1.4f);
}

void FonicLookAndFeel::recess (juce::Graphics& g, juce::Rectangle<float> r, float corner)
{
    g.setColour (juce::Colours::white.withAlpha (0.55f));
    g.fillRoundedRectangle (r.translated (0.0f, 1.3f), corner);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xffa6a6a2), r.getX(), r.getY(),
                                             juce::Colour (0xffb8b8b4), r.getX(), r.getBottom(), false));
    g.fillRoundedRectangle (r, corner);
    g.setColour (shade.withAlpha (0.45f));
    g.drawRoundedRectangle (r, corner, 1.0f);
}

void FonicLookAndFeel::roundButton (juce::Graphics& g, juce::Rectangle<float> r, bool lit)
{
    juce::Path p;
    p.addEllipse (r);
    juce::DropShadow (juce::Colours::black.withAlpha (0.35f), 5, { 0, 2 }).drawForPath (g, p);
    if (lit)
        juce::DropShadow (blue.withAlpha (0.6f), 9, { 0, 0 }).drawForPath (g, p);

    g.setGradientFill (lit ? juce::ColourGradient (blueLight, r.getX(), r.getY(),
                                                   juce::Colour (0xff8fb0f0), r.getX(), r.getBottom(), false)
                           : juce::ColourGradient (capsuleHi, r.getX(), r.getY(),
                                                   capsuleLo, r.getX(), r.getBottom(), false));
    g.fillEllipse (r);
    g.setColour (juce::Colours::white.withAlpha (0.55f));
    g.drawEllipse (r.reduced (2.0f), 1.0f);
    g.setColour (lit ? blue.withAlpha (0.8f) : shade.withAlpha (0.7f));
    g.drawEllipse (r, 1.2f);
}

void FonicLookAndFeel::squareButton (juce::Graphics& g, juce::Rectangle<float> r, bool lit)
{
    juce::Path p;
    p.addRoundedRectangle (r, 7.0f);
    juce::DropShadow (juce::Colours::black.withAlpha (0.35f), 5, { 0, 2 }).drawForPath (g, p);
    if (lit)
        juce::DropShadow (blue.withAlpha (0.6f), 9, { 0, 0 }).drawForPath (g, p);

    g.setGradientFill (lit ? juce::ColourGradient (blueLight, r.getX(), r.getY(),
                                                   juce::Colour (0xff8fb0f0), r.getX(), r.getBottom(), false)
                           : juce::ColourGradient (capsuleHi, r.getX(), r.getY(),
                                                   capsuleLo, r.getX(), r.getBottom(), false));
    g.fillRoundedRectangle (r, 7.0f);
    g.setColour (juce::Colours::white.withAlpha (0.55f));
    g.drawRoundedRectangle (r.reduced (2.0f), 5.0f, 1.0f);
    g.setColour (lit ? blue.withAlpha (0.8f) : shade.withAlpha (0.7f));
    g.drawRoundedRectangle (r, 7.0f, 1.2f);
}

void FonicLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                                              float, float, float, juce::Slider& slider)
{
    // sliderPos is recomputed from the slider so the arc ends stay exact
    const float pos = (float) slider.valueToProportionOfLength (slider.getValue());
    const float startAngle = juce::MathConstants<float>::pi * 1.2f;
    const float endAngle   = juce::MathConstants<float>::pi * 2.8f;
    const float angle = startAngle + pos * (endAngle - startAngle);

    const auto b = juce::Rectangle<int> (x, y, width, height).toFloat();
    const auto c = b.getCentre();
    const float R = juce::jmin (b.getWidth(), b.getHeight()) * 0.5f - 10.0f;

    // scale marks: open circle at top, minus at the start, plus at the end
    g.setColour (shade);
    g.drawEllipse (c.x - 2.5f, c.y - R - 11.0f, 5.0f, 5.0f, 1.1f);
    auto markPos = [&] (float a) { return juce::Point<float> (c.x + std::sin (a) * (R + 7.5f), c.y - std::cos (a) * (R + 7.5f)); };
    const auto m = markPos (startAngle), p = markPos (endAngle);
    g.drawLine (m.x - 3.5f, m.y, m.x + 3.5f, m.y, 1.4f);
    g.drawLine (p.x - 3.5f, p.y, p.x + 3.5f, p.y, 1.4f);
    g.drawLine (p.x, p.y - 3.5f, p.x, p.y + 3.5f, 1.4f);

    // body with drop shadow and soft radial highlight
    juce::Path body;
    body.addEllipse (c.x - R, c.y - R, R * 2.0f, R * 2.0f);
    juce::DropShadow (juce::Colours::black.withAlpha (0.4f), 6, { 0, 3 }).drawForPath (g, body);
    g.setGradientFill (juce::ColourGradient (capsuleHi, c.x - R * 0.3f, c.y - R * 0.4f,
                                             capsuleLo, c.x + R * 0.6f, c.y + R * 0.8f, true));
    g.fillPath (body);
    g.setColour (shade.withAlpha (0.75f));
    g.strokePath (body, juce::PathStrokeType (1.1f));
    g.setColour (juce::Colours::white.withAlpha (0.6f));
    g.drawEllipse (c.x - R + 2.0f, c.y - R + 2.0f, (R - 2.0f) * 2.0f, (R - 2.0f) * 2.0f, 1.0f);

    if (slider.getProperties()["arcIndicator"])
    {
        // morph knobs: no needle crossing the glyph, just a blue arc sweeping
        // from the start position to the current one around the knob
        g.setColour (shade.withAlpha (0.5f));
        juce::Path track;
        track.addCentredArc (c.x, c.y, R + 4.5f, R + 4.5f, 0.0f, startAngle, endAngle, true);
        g.strokePath (track, juce::PathStrokeType (2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        juce::Path arc;
        arc.addCentredArc (c.x, c.y, R + 4.5f, R + 4.5f, 0.0f, startAngle, angle, true);
        g.setColour (blue);
        g.strokePath (arc, juce::PathStrokeType (3.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        return;
    }

    // blue needle with centre hub
    juce::Path needle;
    needle.startNewSubPath (0.0f, 0.0f);
    needle.lineTo (0.0f, -R * 0.82f);
    needle.applyTransform (juce::AffineTransform::rotation (angle).translated (c.x, c.y));
    g.setColour (blue);
    g.strokePath (needle, juce::PathStrokeType (3.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.fillEllipse (c.x - 4.5f, c.y - 4.5f, 9.0f, 9.0f);
    g.setColour (juce::Colours::white.withAlpha (0.35f));
    g.fillEllipse (c.x - 2.5f, c.y - 3.5f, 4.0f, 3.5f);
}

int FonicLookAndFeel::getSliderThumbRadius (juce::Slider& s)
{
    return s.isHorizontal() ? 20 : 16;
}

void FonicLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height,
                                              float sliderPos, float, float,
                                              juce::Slider::SliderStyle style, juce::Slider&)
{
    const bool horizontal = (style == juce::Slider::LinearHorizontal);
    const auto area = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height);

    // the groove fills the slider bounds, the thumb travels inside it
    const auto groovePill = area.reduced (1.0f);
    groove (g, groovePill, juce::jmin (groovePill.getWidth(), groovePill.getHeight()) * 0.5f);

    g.setColour (shade.withAlpha (0.7f));
    if (horizontal)
        g.fillRoundedRectangle (groovePill.getX() + 12.0f, area.getCentreY() - 1.0f, groovePill.getWidth() - 24.0f, 2.0f, 1.0f);
    else
        g.fillRoundedRectangle (area.getCentreX() - 1.0f, groovePill.getY() + 10.0f, 2.0f, groovePill.getHeight() - 20.0f, 1.0f);

    const auto thumb = horizontal ? juce::Rectangle<float> (40.0f, 27.0f).withCentre ({ sliderPos, area.getCentreY() })
                                  : juce::Rectangle<float> (33.0f, 27.0f).withCentre ({ area.getCentreX(), sliderPos });

    juce::Path tp;
    tp.addRoundedRectangle (thumb, 10.0f);
    juce::DropShadow (juce::Colours::black.withAlpha (0.4f), 5, { 0, 2 }).drawForPath (g, tp);
    g.setGradientFill (juce::ColourGradient (capsuleHi, thumb.getX(), thumb.getY(),
                                             capsuleLo, thumb.getX(), thumb.getBottom(), false));
    g.fillPath (tp);
    g.setColour (shade.withAlpha (0.8f));
    g.strokePath (tp, juce::PathStrokeType (1.1f));
    g.setColour (juce::Colours::white.withAlpha (0.6f));
    g.drawRoundedRectangle (thumb.reduced (2.0f), 8.0f, 1.0f);

    g.setColour (text.withAlpha (0.85f));
    if (horizontal)
        g.fillRect (thumb.getCentreX() - 0.9f, thumb.getY() + 6.0f, 1.8f, thumb.getHeight() - 12.0f);
    else
        g.fillRect (thumb.getX() + 6.0f, thumb.getCentreY() - 0.9f, thumb.getWidth() - 12.0f, 1.8f);
}

//==============================================================================
ShapeSelector::ShapeSelector (juce::RangedAudioParameter& param, IconType type, int numIcons, bool vertical)
    : attachment (param, [this] (float v) { selected = (int) v; repaint(); }),
      iconType (type), count (numIcons), isVertical (vertical)
{
    attachment.sendInitialUpdate();
}

juce::Rectangle<float> ShapeSelector::cell (int i) const
{
    const float d = isVertical ? (float) getWidth() : (float) getHeight();
    const float span = isVertical ? (float) getHeight() - d : (float) getWidth() - d;
    const float step = count > 1 ? span / (float) (count - 1) : 0.0f;
    return isVertical ? juce::Rectangle<float> (0.0f, (float) i * step, d, d)
                      : juce::Rectangle<float> ((float) i * step, 0.0f, d, d);
}

void ShapeSelector::drawIcon (juce::Graphics& g, IconType type, int iconIndex,
                              juce::Rectangle<float> area, juce::Colour colour)
{
    g.setColour (colour);
    juce::Path p;
    const float x0 = area.getX(), x1 = area.getRight();
    const float y0 = area.getY(), y1 = area.getBottom();
    const float cx = area.getCentreX(), cy = area.getCentreY();
    const float w = area.getWidth(), h = area.getHeight();

    if (type == oscWave)
    {
        if (iconIndex == 0) // sine
        {
            p.startNewSubPath (x0, cy);
            for (float px = 0.0f; px <= w; px += 1.0f)
                p.lineTo (x0 + px, cy - (float) std::sin (px / w * 6.28318f) * h * 0.42f);
        }
        else if (iconIndex == 1) // triangle
        {
            p.startNewSubPath (x0, cy);
            p.lineTo (x0 + w * 0.25f, y0 + 1.0f);
            p.lineTo (x0 + w * 0.75f, y1 - 1.0f);
            p.lineTo (x1, cy);
        }
        else // saw
        {
            p.startNewSubPath (x0, y0 + 1.0f);
            p.lineTo (x1 - 2.0f, y1 - 1.0f);
            p.lineTo (x1 - 2.0f, y0 + 1.0f);
        }
    }
    else if (type == modShape)
    {
        if (iconIndex == 0) // decaying envelope
        {
            p.startNewSubPath (x0, y1 - 1.0f);
            p.lineTo (x0 + 1.0f, y0 + 1.0f);
            for (float px = 1.0f; px <= w; px += 1.0f)
                p.lineTo (x0 + px, y0 + 1.0f + (1.0f - (float) std::exp (-px / w * 5.0f)) * (h - 2.0f));
        }
        else if (iconIndex == 1) // lfo sine
        {
            p.startNewSubPath (x0, cy);
            for (float px = 0.0f; px <= w; px += 1.0f)
                p.lineTo (x0 + px, cy - (float) std::sin (px / w * 12.56637f) * h * 0.38f);
        }
        else // noise scribble
        {
            juce::Random r (42);
            p.startNewSubPath (x0, cy);
            for (float px = 0.0f; px <= w; px += 2.0f)
                p.lineTo (x0 + px, y0 + 1.0f + r.nextFloat() * (h - 2.0f));
        }
    }
    else if (type == filterMode)
    {
        if (iconIndex == 0) // lowpass: flat then rolling off
        {
            p.startNewSubPath (x0, y0 + 2.0f);
            p.lineTo (cx - 1.0f, y0 + 2.0f);
            p.quadraticTo (cx + w * 0.2f, y0 + 2.0f, x1, y1 - 1.0f);
        }
        else if (iconIndex == 1) // bandpass: peak in the middle
        {
            p.startNewSubPath (x0, y1 - 1.0f);
            p.quadraticTo (cx - w * 0.15f, y1 - 1.0f, cx, y0 + 1.0f);
            p.quadraticTo (cx + w * 0.15f, y1 - 1.0f, x1, y1 - 1.0f);
        }
        else // highpass: rising then flat
        {
            p.startNewSubPath (x0, y1 - 1.0f);
            p.quadraticTo (cx - w * 0.2f, y0 + 2.0f, cx + 1.0f, y0 + 2.0f);
            p.lineTo (x1, y0 + 2.0f);
        }
    }
    else if (type == stereoMode)
    {
        if (iconIndex == 0)
        {
            g.fillEllipse (cx - w * 0.18f, cy - w * 0.18f, w * 0.36f, w * 0.36f);
        }
        else
        {
            g.fillEllipse (cx - w * 0.36f, cy - w * 0.16f, w * 0.32f, w * 0.32f);
            g.fillEllipse (cx + w * 0.04f, cy - w * 0.16f, w * 0.32f, w * 0.32f);
        }
    }
    else // envShape
    {
        p.startNewSubPath (x0, y1 - 1.0f);
        p.lineTo (x0 + 1.0f, y0 + 1.0f);
        if (iconIndex == 1) // linear
        {
            p.lineTo (x1, y1 - 1.0f);
        }
        else if (iconIndex == 2) // modulated clap bursts
        {
            for (int burst = 0; burst < 4; ++burst)
            {
                const float bx = x0 + 1.0f + burst * w * 0.18f;
                p.lineTo (bx + w * 0.07f, y0 + 1.0f + (float) burst * h * 0.13f);
                p.lineTo (bx + w * 0.16f, y0 + 1.0f + (float) burst * h * 0.13f);
            }
            p.lineTo (x1, y1 - 1.0f);
        }
        else // exponential
        {
            for (float px = 1.0f; px <= w; px += 1.0f)
                p.lineTo (x0 + px, y0 + 1.0f + (1.0f - (float) std::exp (-px / w * 5.0f)) * (h - 2.0f));
        }
    }

    g.strokePath (p, juce::PathStrokeType (1.9f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void ShapeSelector::paint (juce::Graphics& g)
{
    for (int i = 0; i < count; ++i)
    {
        const auto c = cell (i);
        const bool active = (selected == i);
        FonicLookAndFeel::roundButton (g, c.reduced (2.0f), active);
        drawIcon (g, iconType, i, c.reduced (c.getWidth() * 0.27f),
                  active ? FonicLookAndFeel::blue : FonicLookAndFeel::text);
    }
}

void ShapeSelector::mouseDown (const juce::MouseEvent& e)
{
    for (int i = 0; i < count; ++i)
        if (cell (i).contains (e.position))
        {
            attachment.setValueAsCompleteGesture ((float) i);
            return;
        }
}

//==============================================================================
class DegreeMenuItem : public juce::PopupMenu::CustomComponent
{
public:
    DegreeMenuItem (FonicAudioProcessor& p, bool noise)
        : juce::PopupMenu::CustomComponent (false), processor (p), isNoise (noise)
    {
        static const char* degreeNames[7] = { "I", "II", "III", "IV", "V", "VI", "VII" };
        const int mask = isNoise ? processor.pitchSnap.noiseDegrees.load()
                                 : processor.pitchSnap.oscDegrees.load();

        for (int i = 0; i < 7; ++i)
        {
            auto* button = buttons.add (new juce::ToggleButton (degreeNames[i]));
            button->setToggleState ((mask & (1 << i)) != 0, juce::dontSendNotification);
            button->onClick = [this, i]
            {
                int newMask = isNoise ? processor.pitchSnap.noiseDegrees.load()
                                      : processor.pitchSnap.oscDegrees.load();
                if (buttons[i]->getToggleState())
                    newMask |= 1 << i;
                else
                    newMask &= ~(1 << i);

                if (isNoise)
                    processor.pitchSnap.noiseDegrees.store (newMask);
                else
                    processor.pitchSnap.oscDegrees.store (newMask);

                processor.resnapParameters();
            };
            addAndMakeVisible (*button);
        }

        setSize (96, 7 * 24);
    }

    void getIdealSize (int& idealWidth, int& idealHeight) override
    {
        idealWidth = 96;
        idealHeight = 7 * 24;
    }

    void resized() override
    {
        auto r = getLocalBounds();
        for (auto* button : buttons)
            button->setBounds (r.removeFromTop (24).reduced (5, 1));
    }

private:
    FonicAudioProcessor& processor;
    bool isNoise;
    juce::OwnedArray<juce::ToggleButton> buttons;
};

//==============================================================================
PitchSnapControl::PitchSnapControl (FonicAudioProcessor& p, bool noise)
    : processor (p), isNoise (noise)
{
}

juce::Rectangle<float> PitchSnapControl::noteArea() const
{
    return { 0.0f, 0.0f, (float) getWidth() - 16.0f, (float) getHeight() };
}

juce::Rectangle<float> PitchSnapControl::arrowArea() const
{
    return { (float) getWidth() - 16.0f, 0.0f, 16.0f, (float) getHeight() };
}

void PitchSnapControl::paint (juce::Graphics& g)
{
    using LF = FonicLookAndFeel;
    const bool enabled = isNoise ? processor.pitchSnap.noiseEnabled.load()
                                 : processor.pitchSnap.oscEnabled.load();
    const auto noteButton = noteArea().reduced (2.0f);
    const auto arrowButton = arrowArea().reduced (2.0f);
    const auto colour = enabled ? LF::blue : LF::text;

    LF::squareButton (g, noteButton, enabled);
    LF::squareButton (g, arrowButton, false);

    // five-line staff with a small note head, stem, and flag
    auto icon = noteButton.reduced (5.0f, 7.0f);
    g.setColour (colour);
    for (int line = 0; line < 5; ++line)
    {
        const float y = icon.getY() + line * icon.getHeight() / 4.0f;
        g.drawLine (icon.getX(), y, icon.getRight(), y, 0.7f);
    }

    const float noteX = icon.getCentreX() - 1.5f;
    const float noteY = icon.getY() + icon.getHeight() * 0.66f;
    g.fillEllipse (noteX - 2.7f, noteY - 1.8f, 5.4f, 3.8f);
    g.drawLine (noteX + 2.2f, noteY - 0.5f, noteX + 2.2f, noteY - 9.5f, 1.3f);

    juce::Path flag;
    flag.startNewSubPath (noteX + 2.2f, noteY - 9.5f);
    flag.quadraticTo (noteX + 7.0f, noteY - 7.0f, noteX + 4.0f, noteY - 3.7f);
    g.strokePath (flag, juce::PathStrokeType (1.2f));

    const float cx = arrowButton.getCentreX();
    const float cy = arrowButton.getCentreY();
    juce::Path arrow;
    arrow.addTriangle (cx - 3.5f, cy - 1.8f, cx + 3.5f, cy - 1.8f, cx, cy + 3.0f);
    g.setColour (LF::text);
    g.fillPath (arrow);
}

void PitchSnapControl::mouseDown (const juce::MouseEvent& e)
{
    if (noteArea().contains (e.position))
    {
        if (isNoise)
            processor.pitchSnap.noiseEnabled.store (! processor.pitchSnap.noiseEnabled.load());
        else
            processor.pitchSnap.oscEnabled.store (! processor.pitchSnap.oscEnabled.load());

        processor.resnapParameters();
        repaint();
        return;
    }

    if (arrowArea().contains (e.position))
    {
        juce::PopupMenu menu;
        menu.addCustomItem (1, std::make_unique<DegreeMenuItem> (processor, isNoise), nullptr, "Scale degrees");
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this));
    }
}

//==============================================================================
FonicAudioProcessorEditor::FonicAudioProcessorEditor (FonicAudioProcessor& p)
    : AudioProcessorEditor (&p), audioProcessor (p)
{
    setLookAndFeel (&lookAndFeel);

    addControl ("mix",          juce::Slider::LinearHorizontal);
    addControl ("eqFreq",       juce::Slider::LinearHorizontal);
    addControl ("distort",      juce::Slider::RotaryVerticalDrag);
    addControl ("eqGain",       juce::Slider::RotaryVerticalDrag);
    addControl ("level",        juce::Slider::RotaryVerticalDrag);
    addControl ("pan",          juce::Slider::RotaryVerticalDrag);

    waveKnob = std::make_unique<MorphKnob> (MorphKnob::waveform);
    waveKnob->getProperties().set ("arcIndicator", true);
    waveKnob->setLookAndFeel (&lookAndFeel);
    waveKnob->setPopupDisplayEnabled (true, true, this);
    addAndMakeVisible (*waveKnob);
    waveKnobAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
                             audioProcessor.apvts, "oscWave", *waveKnob);
    addControl ("oscFreq",      juce::Slider::LinearHorizontal);
    addShapes  ("pitchModShape", ShapeSelector::modShape, 3, true);
    addControl ("pitchModAmt",  juce::Slider::RotaryVerticalDrag);
    addControl ("pitchModRate", juce::Slider::RotaryVerticalDrag);
    addControl ("oscAttack",    juce::Slider::LinearVertical);
    addControl ("oscDecay",     juce::Slider::LinearVertical);

    filtModeKnob = std::make_unique<MorphKnob> (MorphKnob::filterResponse);
    filtModeKnob->getProperties().set ("arcIndicator", true);
    filtModeKnob->setLookAndFeel (&lookAndFeel);
    filtModeKnob->setPopupDisplayEnabled (true, true, this);
    addAndMakeVisible (*filtModeKnob);
    filtModeKnobAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
                                 audioProcessor.apvts, "noiseFiltMode", *filtModeKnob);
    addControl ("noiseFiltFreq", juce::Slider::LinearHorizontal);
    addControl ("noiseQ",       juce::Slider::RotaryVerticalDrag);
    addShapes  ("noiseEnvShape", ShapeSelector::envShape, 3, true);
    stereoToggle = std::make_unique<StereoToggle> (*audioProcessor.apvts.getParameter ("noiseStereo"));
    addAndMakeVisible (*stereoToggle);
    addControl ("noiseAttack",  juce::Slider::LinearVertical);
    addControl ("noiseDecay",   juce::Slider::LinearVertical);

    addControl ("velOsc",   juce::Slider::RotaryVerticalDrag);
    addControl ("velNoise", juce::Slider::RotaryVerticalDrag);
    addControl ("velMod",   juce::Slider::RotaryVerticalDrag);

    keySelector.addItemList (juce::StringArray { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }, 1);
    modeSelector.addItemList (juce::StringArray { "Ionian", "Dorian", "Phrygian", "Lydian", "Mixolydian", "Aeolian", "Locrian" }, 1);
    showSnap();
    keySelector.onChange = [this]
    {
        audioProcessor.pitchSnap.key.store (keySelector.getSelectedItemIndex());
        audioProcessor.resnapParameters();
    };
    modeSelector.onChange = [this]
    {
        audioProcessor.pitchSnap.mode.store (modeSelector.getSelectedItemIndex());
        audioProcessor.resnapParameters();
    };
    addAndMakeVisible (keySelector);
    addAndMakeVisible (modeSelector);

    oscSnapControl = std::make_unique<PitchSnapControl> (audioProcessor, false);
    noiseSnapControl = std::make_unique<PitchSnapControl> (audioProcessor, true);
    addAndMakeVisible (*oscSnapControl);
    addAndMakeVisible (*noiseSnapControl);

    for (int slot = 0; slot < TimeSnapSettings::numSlots; ++slot)
    {
        timeSnapToggles[slot] = std::make_unique<TimeSnapToggle> (audioProcessor, (TimeSnapSettings::Slot) slot);
        addAndMakeVisible (*timeSnapToggles[slot]);
    }

    audioProcessor.snapRestored.addChangeListener (this);
    juce::Array<juce::Component*> mainControls;
    for (auto* child : getChildren())
        if (child->isVisible()) mainControls.add (child);
    advancedPanel.setLookAndFeel (&advancedStyle);
    addChildComponent (advancedPanel);
    int row = 0;
    for (const auto& spec : fonic::advanced)
    {
        auto* control = advancedControls.add (new Control());
        auto* label = advancedLabels.add (new juce::Label (spec.key, spec.name));
        const int x = 6 + (row/11)*339, y = 5 + (row%11)*33;
        label->setBounds (x,y,132,30);
        auto& slider = control->slider;
        slider.setBounds (x+132,y,200,30);
        slider.setSliderStyle (juce::Slider::LinearHorizontal);
        slider.setTextBoxStyle (juce::Slider::TextBoxRight,false,80,24);
        advancedPanel.addAndMakeVisible (*label);
        advancedPanel.addAndMakeVisible (slider);
        control->attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
            audioProcessor.apvts,spec.key,slider);
        const auto id = (unsigned)row + fonic::VelBody;
        if (id == fonic::Bursts)
            slider.textFromValueFunction = [](double v) { return v > 0 ? juce::String ((int)v) : juce::String ("Auto"); };
        else if (! fonic::steppedControl (id))
            slider.textFromValueFunction = [spec, id](double v) {
                const int places = id == fonic::Ratio ? 3 : std::abs (v) >= 100 ? 0 : 2;
                return juce::String (v, places) + (spec.unit[0] ? " " : "") + spec.unit;
            };
        slider.updateText();
        slider.setDoubleClickReturnValue (true,spec.initial);
        ++row;
    }
    for (auto* button : { &advancedButton,&captureButton,&clearButton }) addAndMakeVisible (*button);
    advancedButton.onClick = [this, mainControls] {
        const bool showAdvanced = !advancedPanel.isVisible();
        for (auto* child : mainControls) child->setVisible (!showAdvanced);
        advancedPanel.setVisible (showAdvanced);
        advancedButton.setButtonText (advancedPanel.isVisible() ? "Main" : "Advanced");
        repaint();
    };
    captureButton.onClick = [this] { audioProcessor.captureB(); repaint(); };
    clearButton.onClick = [this] { audioProcessor.clearB(); repaint(); };
    setSize (1024, 414);
}

FonicAudioProcessorEditor::~FonicAudioProcessorEditor()
{
    audioProcessor.snapRestored.removeChangeListener (this);
    advancedPanel.setLookAndFeel (nullptr);
    setLookAndFeel (nullptr);
}

void FonicAudioProcessorEditor::showSnap()
{
    keySelector.setSelectedItemIndex (audioProcessor.pitchSnap.key.load(), juce::dontSendNotification);
    modeSelector.setSelectedItemIndex (audioProcessor.pitchSnap.mode.load(), juce::dontSendNotification);
}

void FonicAudioProcessorEditor::changeListenerCallback (juce::ChangeBroadcaster*)
{
    showSnap();
    repaint(); // the snap and sync buttons read their settings when they paint
}

void FonicAudioProcessorEditor::addControl (const juce::String& paramID, juce::Slider::SliderStyle style)
{
    auto* c = controls.add (new Control());
    c->paramID = paramID;
    c->slider.setSliderStyle (style);
    c->slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    c->slider.setLookAndFeel (&lookAndFeel);
    c->slider.setPopupDisplayEnabled (true, true, this);
    addAndMakeVisible (c->slider);

    c->attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
                        audioProcessor.apvts, paramID, c->slider);
}

void FonicAudioProcessorEditor::addShapes (const juce::String& paramID, ShapeSelector::IconType type,
                                                int numIcons, bool vertical)
{
    auto* param = audioProcessor.apvts.getParameter (paramID);
    jassert (param != nullptr);
    addAndMakeVisible (shapeSelectors.add (new ShapeSelector (*param, type, numIcons, vertical)));
}

FonicAudioProcessorEditor::Control* FonicAudioProcessorEditor::findControl (const juce::String& paramID)
{
    for (auto* c : controls)
        if (c->paramID == paramID)
            return c;
    jassertfalse;
    return nullptr;
}

//==============================================================================
void FonicAudioProcessorEditor::paint (juce::Graphics& g)
{
    using LF = FonicLookAndFeel;
    const int H = 377;
    g.fillAll (juce::Colour (0xff0a1833));
    g.setColour (juce::Colours::white);
    g.drawText (audioProcessor.hasB() ? "Editing A     /     B stored" : "Editing A     /     B empty",
                174,380,390,28,juce::Justification::centredLeft);
    if (advancedPanel.isVisible()) return;
    g.reduceClipRegion (0,0,1024,H);

    g.setGradientFill (juce::ColourGradient (LF::panelTop, 0.0f, 0.0f, LF::panelBottom, 0.0f, (float) H, false));
    g.fillAll();

    // column dividers: dark line + light line, like a pressed seam
    for (int sx : { 296, 607, 918 })
    {
        g.setColour (LF::shade.withAlpha (0.55f));
        g.fillRect (sx, 3, 1, H - 6);
        g.setColour (juce::Colours::white.withAlpha (0.55f));
        g.fillRect (sx + 1, 3, 1, H - 6);
    }

    // outer bevel
    g.setColour (juce::Colours::white.withAlpha (0.5f));
    g.drawRect (getLocalBounds(), 1);
    g.setColour (LF::shade.withAlpha (0.6f));
    g.drawRect (getLocalBounds().reduced (1), 1);

    // ---- pitch snap selectors ----
    LF::embossText (g, "key",  { 8, 11, 26, 14 },  juce::Justification::centredLeft, 11.0f);
    LF::embossText (g, "mode", { 101, 11, 38, 14 }, juce::Justification::centredLeft, 11.0f);

    // ---- left strip captions ----
    LF::embossText (g, "osc",   { 32, 74, 60, 14 },  juce::Justification::centredLeft, 11.0f);
    LF::embossText (g, "noise", { 202, 74, 60, 14 }, juce::Justification::centredRight, 11.0f);
    LF::embossText (g, "mix",   { 96, 77, 98, 16 }, juce::Justification::centred, 13.0f);
    LF::embossText (g, "20Hz",  { 32, 134, 60, 14 },  juce::Justification::centredLeft, 11.0f);
    LF::embossText (g, "20kHz", { 202, 134, 60, 14 }, juce::Justification::centredRight, 11.0f);
    LF::embossText (g, "eq freq", { 96, 137, 98, 16 }, juce::Justification::centred, 13.0f);

    const char* leftKnobNames[4] = { "distort", "eq gain", "level", "pan" };
    for (int i = 0; i < 4; ++i)
    {
        const int kx = 58 + (i % 2) * 92, ky = 226 + (i / 2) * 96;
        LF::embossText (g, leftKnobNames[i], { kx - 40, ky + 36, 80, 16 }, juce::Justification::centred, 13.0f);
    }

    // ---- section titles with the small left-pointing arrow ----
    auto sectionTitle = [&] (const juce::String& title, int x)
    {
        juce::Path tri;
        tri.addTriangle ((float) x, 19.0f, (float) x + 7.0f, 14.5f, (float) x + 7.0f, 23.5f);
        g.setColour (LF::text);
        g.fillPath (tri);
        LF::embossText (g, title, { x + 12, 8, 160, 22 }, juce::Justification::centredLeft, 19.0f);
    };
    sectionTitle ("oscillator", 311);
    sectionTitle ("noise", 622);
    sectionTitle ("vel", 932);

    // ---- oscillator + noise captions and recessed groups ----
    LF::embossText (g, "waveform",    { 372, 92, 160, 16 }, juce::Justification::centred, 13.0f);
    LF::embossText (g, "filter mode", { 683, 92, 160, 16 }, juce::Justification::centred, 13.0f);
    LF::embossText (g, "20Hz",  { 340, 154, 60, 14 }, juce::Justification::centredLeft, 11.0f);
    LF::embossText (g, "20kHz", { 504, 154, 60, 14 }, juce::Justification::centredRight, 11.0f);
    LF::embossText (g, "osc freq", { 402, 157, 100, 16 }, juce::Justification::centred, 13.0f);
    LF::embossText (g, "20Hz",  { 651, 154, 60, 14 }, juce::Justification::centredLeft, 11.0f);
    LF::embossText (g, "20kHz", { 815, 154, 60, 14 }, juce::Justification::centredRight, 11.0f);
    LF::embossText (g, "filter freq", { 713, 157, 100, 16 }, juce::Justification::centred, 13.0f);
    LF::embossText (g, "stereo", { 850, 84, 62, 14 }, juce::Justification::centred, 11.0f);

    LF::recess (g, { 308.0f, 180.0f, 178.0f, 188.0f }, 9.0f);
    LF::recess (g, { 718.0f, 180.0f, 197.0f, 188.0f }, 9.0f);

    LF::rotatedText (g, "pitch mod", 322, 274, 12.0f);
    LF::embossText (g, "amount", { 387, 256, 80, 16 }, juce::Justification::centred, 13.0f);
    LF::embossText (g, "rate",   { 387, 350, 80, 16 }, juce::Justification::centred, 13.0f);
    LF::rotatedText (g, "attack", 497, 276, 13.0f);
    LF::rotatedText (g, "decay",  553, 276, 13.0f);

    LF::embossText (g, "filter q", { 625, 258, 80, 16 }, juce::Justification::centred, 13.0f);
    LF::rotatedText (g, "envelope", 732, 274, 12.0f);
    LF::rotatedText (g, "attack", 811, 276, 13.0f);
    LF::rotatedText (g, "decay",  865, 276, 13.0f);

    // ---- vel strip captions ----
    const char* velNames[3] = { "osc", "noise", "mod" };
    for (int i = 0; i < 3; ++i)
        LF::embossText (g, velNames[i], { 931, 118 + i * 110, 80, 16 }, juce::Justification::centred, 13.0f);
}

void FonicAudioProcessorEditor::resized()
{
    advancedPanel.setBounds (0,0,1024,377);
    advancedButton.setBounds (12,381,143,28);
    captureButton.setBounds (716,381,145,28);
    clearButton.setBounds (867,381,144,28);
    auto place = [this] (const char* id, int x, int y, int w, int h) { findControl (id)->slider.setBounds (x, y, w, h); };

    // pitch snap global selectors
    keySelector.setBounds (36, 6, 62, 24);
    modeSelector.setBounds (140, 6, 130, 24);

    // left strip
    place ("mix",     28, 40, 236, 34);
    place ("eqFreq",  28, 100, 236, 34);
    place ("distort", 26, 194, 64, 64);
    place ("eqGain",  118, 194, 64, 64);
    place ("level",   26, 290, 64, 64);
    place ("pan",     118, 290, 64, 64);

    // oscillator
    waveKnob->setBounds (420, 26, 64, 64);
    place ("oscFreq", 336, 120, 216, 34);
    oscSnapControl->setBounds (557, 120, 44, 34);
    shapeSelectors[0]->setBounds (329, 196, 46, 150);
    place ("pitchModAmt",  398, 192, 58, 58);
    place ("pitchModRate", 398, 284, 58, 58);
    place ("oscAttack", 506, 196, 36, 170);
    place ("oscDecay",  562, 196, 36, 170);
    timeSnapToggles[TimeSnapSettings::oscAttack]->setBounds (514, 172, 20, 20);
    timeSnapToggles[TimeSnapSettings::oscDecay]->setBounds (570, 172, 20, 20);

    // noise
    filtModeKnob->setBounds (731, 26, 64, 64);
    place ("noiseFiltFreq", 647, 120, 216, 34);
    noiseSnapControl->setBounds (868, 120, 44, 34);
    place ("noiseQ", 636, 192, 58, 58);
    shapeSelectors[1]->setBounds (741, 196, 46, 150);
    stereoToggle->setBounds (870, 52, 28, 28);
    place ("noiseAttack", 820, 196, 36, 170);
    place ("noiseDecay",  874, 196, 36, 170);
    timeSnapToggles[TimeSnapSettings::noiseAttack]->setBounds (828, 172, 20, 20);
    timeSnapToggles[TimeSnapSettings::noiseDecay]->setBounds (884, 172, 20, 20);

    // vel strip
    place ("velOsc",   939, 44, 64, 64);
    place ("velNoise", 939, 154, 64, 64);
    place ("velMod",   939, 264, 64, 64);
}
