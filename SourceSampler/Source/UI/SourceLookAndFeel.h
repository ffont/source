/*
  ==============================================================================

    SourceLookAndFeel.h

    Colours, look and feel and small reusable widgets for the native UI. The
    palette follows the one used by the legacy browser-based UI.

  ==============================================================================
*/

#pragma once

#include <JuceHeader.h>
#include "helpers_source.h"
#include "TouchSafeSlider.h"


namespace SourceColours
{
    const juce::Colour background   { 0xff000000 };
    const juce::Colour card         { 0xff141414 };
    const juce::Colour control      { 0xff404040 };
    const juce::Colour controlHover { 0xff777676 };
    const juce::Colour accent       { 0xff4eb8a4 };  // rgb(78,184,164)
    const juce::Colour text         { 0xffffffff };
    const juce::Colour dimText      { 0xffa0a0a0 };
    const juce::Colour warning      { 0xffe0a040 };
    const juce::Colour allSoundsAccent { 0xffe8749c };  // Pink: the sound editor when "All sounds" is selected
    const juce::Colour logoPink     { 0xfff2a0a6 };  // The pink of the SOURCE title

    /** Colour of a voice (by voice index), shared by all the views that show one signal per voice (modulator scopes,
        envelope graphs, spectra in the filter graph) so that a voice has the same colour everywhere. Distinct hues
        (golden ratio steps from the accent colour, which is not used so that voices stand out from the graphs). */
    inline juce::Colour voiceColour (int voiceIndex)
    {
        const float hue = std::fmod (accent.getHue() + 0.618034f * (float) (juce::jmax (0, voiceIndex) + 1), 1.0f);
        return juce::Colour::fromHSV (hue, 0.6f, 0.95f, 1.0f);
    }
}


namespace SourceControls
{
    /** Slider property that overrides whether a bar or knob fills from 0 (setFillFromZero). */
    inline const juce::Identifier fillFromZeroProperty { "fillFromZero" };

    inline bool isCentredOnZero (double min, double max)
    {
        return min < 0.0 && max > 0.0 && std::abs (min + max) <= 1.0e-6 * (max - min);
    }
}


class SourceLookAndFeel : public juce::LookAndFeel_V4
{
public:
    SourceLookAndFeel()
    {
        using namespace SourceColours;
        setColourScheme ({ background, card, card, control, text, accent, text, accent, text });

        setColour (juce::ResizableWindow::backgroundColourId, background);
        setColour (juce::TextButton::buttonColourId, control);
        setColour (juce::TextButton::buttonOnColourId, accent);
        setColour (juce::TextButton::textColourOffId, text);
        setColour (juce::TextButton::textColourOnId, juce::Colours::black);
        setColour (juce::ComboBox::backgroundColourId, control);
        setColour (juce::ComboBox::outlineColourId, juce::Colours::transparentBlack);
        setColour (juce::ComboBox::arrowColourId, dimText);
        setColour (juce::TextEditor::backgroundColourId, control);
        setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
        setColour (juce::TextEditor::focusedOutlineColourId, accent);
        setColour (juce::TextEditor::highlightColourId, accent.withAlpha (0.5f));
        setColour (juce::Slider::trackColourId, accent);
        setColour (juce::Slider::rotarySliderFillColourId, accent);
        setColour (juce::Slider::backgroundColourId, control);
        setColour (juce::Slider::thumbColourId, text);
        setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour (juce::Slider::textBoxTextColourId, dimText);
        setColour (juce::Label::textColourId, text);
        setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
        setColour (juce::ScrollBar::thumbColourId, control);
        setColour (juce::PopupMenu::backgroundColourId, card);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, accent);
        setColour (juce::ToggleButton::tickColourId, accent);
        setColour (juce::ToggleButton::tickDisabledColourId, dimText);
        setColour (juce::MidiKeyboardComponent::keyDownOverlayColourId, accent);
        setColour (juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, accent.withAlpha (0.4f));
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour& backgroundColour,
                               bool isMouseOver, bool isButtonDown) override
    {
        auto bounds = button.getLocalBounds().toFloat().reduced (0.5f);
        auto colour = button.getToggleState() ? button.findColour (juce::TextButton::buttonOnColourId) : backgroundColour;
        if (isButtonDown)
            colour = colour.brighter (0.2f);
        else if (isMouseOver)
            colour = SourceColours::controlHover;
        g.setColour (colour);
        g.fillRoundedRectangle (bounds, 4.0f);
    }

    juce::Component* getParentComponentForMenuOptions (const juce::PopupMenu::Options& options) override
    {
       #if JUCE_IOS
        // On iOS, menus (combo boxes, pop-up menus) are shown inside the editor: plugins (AUv3 app extensions) can't
        // open them as separate windows, so they would not appear
        if (options.getParentComponent() == nullptr)
            if (auto* target = options.getTargetComponent())
                if (auto* top = target->getTopLevelComponent())
                    return top;
       #endif
        return juce::LookAndFeel_V4::getParentComponentForMenuOptions (options);
    }

    juce::Label* createSliderTextBox (juce::Slider& slider) override
    {
        auto* label = LookAndFeel_V4::createSliderTextBox (slider);
        label->setColour (juce::Label::backgroundColourId, SourceColours::background.withAlpha (0.6f));
        label->setColour (juce::Label::textColourId, SourceColours::text);
        label->setColour (juce::Label::outlineColourId, juce::Colours::transparentBlack);
        label->setColour (juce::TextEditor::textColourId, SourceColours::text);
        label->setColour (juce::TextEditor::backgroundColourId, SourceColours::control);
        label->setFont (juce::Font (juce::FontOptions (12.0f)));
        if (slider.isBar())
            label->setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);  // The bar is drawn below it
        return label;
    }

    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override
    {
        return juce::Font (juce::FontOptions (juce::jmin (13.0f, (float) buttonHeight * 0.6f)));
    }

    /** Knobs: a track arc, the value arc (from the bottom, or from the centre for ranges centred on 0) and a pointer. */
    void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float sliderPos,
                           float startAngle, float endAngle, juce::Slider& slider) override
    {
        auto bounds = juce::Rectangle<int> (x, y, width, height).toFloat().reduced (3.0f);
        const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
        const auto centre = bounds.getCentre();
        const float lineWidth = juce::jmax (2.5f, radius * 0.16f);
        const float arcRadius = radius - lineWidth * 0.5f;
        const float angle = startAngle + sliderPos * (endAngle - startAngle);
        const bool bipolar = isCentredRange (slider);
        const float fromAngle = bipolar ? startAngle + (float) slider.valueToProportionOfLength (0.0) * (endAngle - startAngle) : startAngle;

        juce::Path track;
        track.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f, startAngle, endAngle, true);
        g.setColour (SourceColours::control);
        g.strokePath (track, juce::PathStrokeType (lineWidth, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        juce::Path value;
        value.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f, juce::jmin (fromAngle, angle), juce::jmax (fromAngle, angle), true);
        g.setColour (slider.isEnabled() ? slider.findColour (juce::Slider::rotarySliderFillColourId) : SourceColours::dimText);
        g.strokePath (value, juce::PathStrokeType (lineWidth, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        const auto tip = centre.getPointOnCircumference (arcRadius - lineWidth * 1.2f, angle);
        g.setColour (SourceColours::text);
        g.drawLine (juce::Line<float> (centre.getPointOnCircumference (arcRadius * 0.25f, angle), tip), juce::jmax (2.0f, lineWidth * 0.7f));

        // Modulated values: dots on the arc
        if (auto* touchSlider = dynamic_cast<TouchSafeSlider*> (&slider))
            for (const auto& dot : touchSlider->getModulationDots())
            {
                const float dotAngle = startAngle + (float) slider.valueToProportionOfLength (dot.value) * (endAngle - startAngle);
                drawModulationDot (g, centre.getPointOnCircumference (arcRadius, dotAngle), lineWidth * 1.5f, dot.colour);
            }
    }

    /** Sliders: JUCE's, plus the modulated values as dots on the track. */
    void drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height, float sliderPos, float minSliderPos,
                           float maxSliderPos, juce::Slider::SliderStyle style, juce::Slider& slider) override
    {
        auto* touchSlider = dynamic_cast<TouchSafeSlider*> (&slider);
        if (slider.isBar() && slider.isHorizontal())
        {
            drawBarSlider (g, juce::Rectangle<int> (x, y, width, height).toFloat(), sliderPos, slider, touchSlider);
            return;
        }
        juce::LookAndFeel_V4::drawLinearSlider (g, x, y, width, height, sliderPos, minSliderPos, maxSliderPos, style, slider);
        if (touchSlider == nullptr || slider.isBar() || slider.isTwoValue() || slider.isThreeValue())
            return;
        const float trackWidth = juce::jmin (6.0f, slider.isHorizontal() ? (float) height * 0.25f : (float) width * 0.25f);
        for (const auto& dot : touchSlider->getModulationDots())
        {
            const float position = slider.getPositionOfValue (dot.value);
            const auto point = slider.isHorizontal() ? juce::Point<float> (position, (float) y + (float) height * 0.5f)
                                                     : juce::Point<float> ((float) x + (float) width * 0.5f, position);
            drawModulationDot (g, point, juce::jmax (4.0f, trackWidth * 1.1f), dot.colour);  // Smaller than the thumb
        }
    }

    /** Bar sliders (SourceControls::makeBar): a dark bar filled up to the value (from 0 for ranges centred on 0, like pan),
        with the value written on it, and the modulated values as dots along its bottom edge. */
    static void drawBarSlider (juce::Graphics& g, juce::Rectangle<float> bounds, float sliderPos, juce::Slider& slider, TouchSafeSlider* touchSlider)
    {
        const float alpha = slider.isEnabled() ? 1.0f : 0.4f;
        g.setColour (SourceColours::background.withAlpha (0.6f * alpha));
        g.fillRoundedRectangle (bounds, 3.0f);
        const float from = isCentredRange (slider) ? (float) slider.getPositionOfValue (0.0) : bounds.getX();
        auto fill = juce::Rectangle<float>::leftTopRightBottom (juce::jmin (from, sliderPos), bounds.getY(), juce::jmax (from, sliderPos), bounds.getBottom());
        g.setColour (SourceColours::accent.withAlpha (0.4f * alpha));
        g.fillRoundedRectangle (fill.getIntersection (bounds), 3.0f);
        if (touchSlider == nullptr)
            return;
        for (const auto& dot : touchSlider->getModulationDots())
            drawModulationDot (g, { (float) slider.getPositionOfValue (dot.value), bounds.getBottom() - 3.0f }, 4.0f, dot.colour);
    }

    /** Ranges centred on 0 (pan, pitch) are filled from 0; others, like the gains (-80..12 dB), from their minimum.
        SourceControls::setFillFromZero overrides it (EQ gains: from the minimum; modulator min/max: from 0 only when
        their target's range is centred on 0). */
    static bool isCentredRange (const juce::Slider& slider)
    {
        const double min = slider.getMinimum(), max = slider.getMaximum();
        if (! (min < 0.0 && max > 0.0))
            return false;
        if (const auto* fillFromZero = slider.getProperties().getVarPointer (SourceControls::fillFromZeroProperty))
            return (bool) *fillFromZero;
        return SourceControls::isCentredOnZero (min, max);
    }

    static void drawModulationDot (juce::Graphics& g, juce::Point<float> centre, float diameter, juce::Colour colour)
    {
        const auto area = juce::Rectangle<float> (diameter, diameter).withCentre (centre);
        g.setColour (SourceColours::background);
        g.fillEllipse (area.expanded (1.5f));
        g.setColour (colour);
        g.fillEllipse (area);
    }
};


/** Shared set-up of controls. */
namespace SourceControls
{
    /** Bar sliders and knobs fill from 0 or from their minimum (see SourceLookAndFeel::isCentredRange). */
    inline void setFillFromZero (juce::Slider& slider, bool fillFromZero)
    {
        if ((bool) slider.getProperties().getWithDefault (fillFromZeroProperty, ! fillFromZero) != fillFromZero)
        {
            slider.getProperties().set (fillFromZeroProperty, fillFromZero);
            slider.repaint();
        }
    }

    /** Turns a slider into a knob (drag up/down or left/right, value below). */
    inline void makeKnob (juce::Slider& slider, int textBoxWidth = 56)
    {
        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, textBoxWidth, 16);
        slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
        slider.setMouseDragSensitivity (160);
        slider.setViewportIgnoreDragFlag (true);  // Dragging a knob must not scroll the panel it is in
    }

    /** Turns a slider into a bar: the value is written on it (drag to change it, click to type it). */
    inline void makeBar (juce::Slider& slider)
    {
        slider.setSliderStyle (juce::Slider::LinearBar);
        slider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 0, 0);  // The text fills the bar
        slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    }

    /** Envelope times (0..maxSeconds): exponential control (see SourceHelpers::envelopeTimeFromProportion), shown in
        ms below 1 s. */
    inline void setEnvelopeTimeRange (juce::Slider& slider, double maxSeconds)
    {
        slider.setNormalisableRange (juce::NormalisableRange<double> (
            0.0, maxSeconds,
            [] (double, double end, double proportion) { return SourceHelpers::envelopeTimeFromProportion (proportion, end); },
            [] (double, double end, double seconds) { return SourceHelpers::envelopeTimeToProportion (seconds, end); },
            [] (double start, double end, double seconds)
            {
                seconds = juce::jlimit (start, end, seconds);
                return seconds < 1.0 ? std::round (seconds * 1000.0) / 1000.0 : std::round (seconds * 100.0) / 100.0;
            }));
        slider.textFromValueFunction = [] (double seconds)
        {
            return seconds < 1.0 ? juce::String (juce::roundToInt (seconds * 1000.0)) + " ms" : juce::String (seconds, 2) + " s";
        };
        // "ms" and "s" can be typed; plain numbers (the iPad shows a numeric keyboard) are in the unit shown (ms below 1 s)
        slider.valueFromTextFunction = [&slider] (const juce::String& text)
        {
            const auto trimmed = text.trim().toLowerCase();
            const double number = trimmed.getDoubleValue();
            if (trimmed.endsWith ("ms"))
                return number / 1000.0;
            if (trimmed.endsWith ("s"))
                return number;
            return slider.getValue() < 1.0 ? number / 1000.0 : number;
        };
        slider.updateText();
    }
}


/** A rounded panel with a title, like the "cards" of the web UI. Child components are laid out by the owner. */
class CardComponent : public juce::Component
{
public:
    explicit CardComponent (const juce::String& cardTitle = {}, juce::Colour colour = SourceColours::card)
        : title (cardTitle), backgroundColour (colour) {}

    void setTitle (const juce::String& newTitle) { title = newTitle; repaint(); }

    void paint (juce::Graphics& g) override
    {
        g.setColour (backgroundColour);
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 5.0f);
        if (title.isNotEmpty())
        {
            g.setColour (SourceColours::text);
            g.setFont (juce::Font (juce::FontOptions (16.0f, juce::Font::bold)));
            g.drawText (title, getLocalBounds().reduced (10, 6).removeFromTop (20), juce::Justification::centredLeft);
        }
    }

    /** Area available for content (below the title). */
    juce::Rectangle<int> getContentBounds() const
    {
        auto b = getLocalBounds().reduced (10, 8);
        if (title.isNotEmpty())
            b.removeFromTop (26);
        return b;
    }

private:
    juce::String title;
    juce::Colour backgroundColour;
};


/** Spinning arc shown while something is loading (visible only while active). */
class LoadingIndicator : public juce::Component,
                         private juce::Timer
{
public:
    LoadingIndicator() { setInterceptsMouseClicks (false, false); }

    void setActive (bool shouldBeActive)
    {
        if (shouldBeActive == isTimerRunning())
            return;
        setVisible (shouldBeActive);
        if (shouldBeActive)
            startTimerHz (30);
        else
            stopTimer();
    }

    void paint (juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat().reduced (2.0f);
        const float size = juce::jmin (bounds.getWidth(), bounds.getHeight());
        const auto centre = bounds.getCentre();
        juce::Path arc;
        arc.addCentredArc (centre.x, centre.y, size * 0.5f, size * 0.5f, angle, 0.0f, juce::MathConstants<float>::pi * 1.4f, true);
        g.setColour (SourceColours::accent);
        g.strokePath (arc, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

private:
    void timerCallback() override
    {
        angle += 0.25f;
        repaint();
    }
    float angle = 0.0f;
};


/** A small piano keyboard icon (white keys with black keys on top), drawn in the current colour within the bounds. */
inline void drawPianoIcon (juce::Graphics& g, juce::Rectangle<float> bounds)
{
    const int numWhite = 4;
    const float keyWidth = bounds.getWidth() / (float) numWhite;
    g.drawRect (bounds, 1.0f);
    for (int i = 1; i < numWhite; ++i)
        g.fillRect (bounds.getX() + keyWidth * (float) i - 0.5f, bounds.getY(), 1.0f, bounds.getHeight());
    // Two black keys (as C# and D# between C, D and E)
    for (int i : { 1, 2 })
        g.fillRect (juce::Rectangle<float> (keyWidth * 0.55f, bounds.getHeight() * 0.58f)
                        .withCentre ({ bounds.getX() + keyWidth * (float) i, bounds.getY() + bounds.getHeight() * 0.29f }));
}


/** A trash can (lid with a handle and a body with stripes), in the current colour within the bounds. */
inline void drawTrashIcon (juce::Graphics& g, juce::Rectangle<float> bounds)
{
    const auto r = bounds.withSizeKeepingCentre (juce::jmin (bounds.getWidth(), bounds.getHeight() * 0.85f), bounds.getHeight());
    const float stroke = juce::jmax (1.0f, r.getHeight() * 0.1f);
    g.fillRect (juce::Rectangle<float> (r.getX(), r.getY() + r.getHeight() * 0.12f, r.getWidth(), stroke));         // Lid
    g.fillRect (juce::Rectangle<float> (r.getWidth() * 0.36f, stroke).withCentre ({ r.getCentreX(), r.getY() + stroke * 0.5f }));  // Handle
    const auto body = juce::Rectangle<float>::leftTopRightBottom (r.getX() + r.getWidth() * 0.12f, r.getY() + r.getHeight() * 0.3f,
                                                                  r.getRight() - r.getWidth() * 0.12f, r.getBottom());
    g.drawRoundedRectangle (body.reduced (stroke * 0.5f), stroke, stroke);
    for (float fx : { 0.38f, 0.62f })
        g.fillRect (juce::Rectangle<float> (stroke * 0.8f, body.getHeight() * 0.5f).withCentre ({ body.getX() + body.getWidth() * fx, body.getCentreY() }));
}

/** Two overlapping sheets (copy), in the current colour within the bounds. */
inline void drawCopyIcon (juce::Graphics& g, juce::Rectangle<float> bounds)
{
    const auto r = bounds.withSizeKeepingCentre (juce::jmin (bounds.getWidth(), bounds.getHeight()), bounds.getHeight());
    const float stroke = juce::jmax (1.0f, r.getHeight() * 0.1f);
    const float size = r.getHeight() * 0.72f, offset = r.getHeight() - size;
    // The sheet behind: only its edges that the front sheet doesn't cover
    const float x = r.getX() + stroke * 0.5f, y = r.getY() + stroke * 0.5f, s = size - stroke;
    juce::Path back;
    back.startNewSubPath (x + s, y + offset);
    back.lineTo (x + s, y);
    back.lineTo (x, y);
    back.lineTo (x, y + s);
    back.lineTo (x + offset, y + s);
    g.strokePath (back, juce::PathStrokeType (stroke));
    g.drawRoundedRectangle (juce::Rectangle<float> (r.getX() + offset, r.getY() + offset, size, size).reduced (stroke * 0.5f), stroke, stroke);
}

/** Two overlapping circles ("something like this": similar sounds), in the current colour within the bounds. */
inline void drawSimilarIcon (juce::Graphics& g, juce::Rectangle<float> bounds)
{
    juce::Path p;
    const float r = bounds.getHeight() * 0.42f;
    const auto c = bounds.getCentre();
    p.addEllipse (c.x - r * 1.45f, c.y - r, r * 2.0f, r * 2.0f);
    p.addEllipse (c.x - r * 0.55f, c.y - r, r * 2.0f, r * 2.0f);
    g.strokePath (p, juce::PathStrokeType (1.4f));
}


/** Small button that draws an icon (play, stop, remove) instead of text. */
class IconButton : public juce::Button
{
public:
    enum class Icon { play, stop, remove, previous, next, retry, speaker, speakerMuted, similar, piano, trash, knob };

    IconButton (const juce::String& name, Icon iconToUse) : juce::Button (name), icon (iconToUse)
    {
        setTooltip (name);
    }

    /** A background colour instead of the default one (e.g. the colour of a sound while it plays). */
    void setBackgroundColour (std::optional<juce::Colour> colour)
    {
        if (colour != backgroundOverride)
        {
            backgroundOverride = colour;
            repaint();
        }
    }

    /** The background of the button when its toggle state is on (default: the warning colour, e.g. mute). */
    void setToggleOnColour (juce::Colour colour) { toggleOnColour = colour; repaint(); }

    void paintButton (juce::Graphics& g, bool isMouseOver, bool isButtonDown) override
    {
        auto bounds = getLocalBounds().toFloat().reduced (0.5f);
        // Toggle buttons that are on (e.g. mute) are highlighted
        const auto background = backgroundOverride.value_or (getToggleState() ? toggleOnColour : SourceColours::control);
        g.setColour (isButtonDown ? SourceColours::accent : (isMouseOver ? background.brighter (0.15f) : background));
        g.fillRoundedRectangle (bounds, 4.0f);

        auto iconBounds = bounds.withSizeKeepingCentre (bounds.getHeight() * 0.45f, bounds.getHeight() * 0.45f);
        g.setColour (isEnabled() ? SourceColours::text : SourceColours::dimText.withAlpha (0.4f));
        juce::Path p;
        switch (icon)
        {
            case Icon::play:
                p.addTriangle (iconBounds.getTopLeft(), iconBounds.getBottomLeft(),
                               { iconBounds.getRight(), iconBounds.getCentreY() });
                g.fillPath (p);
                break;
            case Icon::stop:
                g.fillRect (iconBounds);
                break;
            case Icon::piano:
                drawPianoIcon (g, iconBounds.expanded (iconBounds.getWidth() * 0.25f, 0.0f));
                break;
            case Icon::knob:
            {
                // A knob: a circle with its pointer
                const auto k = iconBounds.expanded (iconBounds.getWidth() * 0.12f);
                g.drawEllipse (k.reduced (0.75f), 1.5f);
                const auto c = k.getCentre();
                const float angle = juce::MathConstants<float>::pi * 0.25f;
                const float r = k.getWidth() * 0.5f - 1.5f;
                g.drawLine (c.x, c.y, c.x + r * std::sin (angle), c.y - r * std::cos (angle), 1.5f);
                break;
            }
            case Icon::trash:
                drawTrashIcon (g, iconBounds.expanded (iconBounds.getWidth() * 0.1f));
                break;
            case Icon::remove:
                p.addLineSegment ({ iconBounds.getTopLeft(), iconBounds.getBottomRight() }, 1.5f);
                p.addLineSegment ({ iconBounds.getTopRight(), iconBounds.getBottomLeft() }, 1.5f);
                g.fillPath (p);
                break;
            case Icon::previous:
                p.addTriangle (iconBounds.getTopRight(), iconBounds.getBottomRight(),
                               { iconBounds.getX(), iconBounds.getCentreY() });
                g.fillPath (p);
                break;
            case Icon::next:
                p.addTriangle (iconBounds.getTopLeft(), iconBounds.getBottomLeft(),
                               { iconBounds.getRight(), iconBounds.getCentreY() });
                g.fillPath (p);
                break;
            case Icon::retry:
            {
                // Circular arrow: an open arc with an arrow head at its end
                const auto c = iconBounds.getCentre();
                const float r = iconBounds.getWidth() * 0.5f;
                const float start = 0.6f, end = juce::MathConstants<float>::twoPi - 0.2f;
                p.addCentredArc (c.x, c.y, r, r, 0.0f, start, end, true);
                g.strokePath (p, juce::PathStrokeType (1.6f));
                const auto tip = c.getPointOnCircumference (r, end);
                juce::Path head;
                const float s = r * 0.75f;
                head.addTriangle (tip.translated (-s * 0.6f, -s * 0.55f), tip.translated (s * 0.6f, -s * 0.2f), tip.translated (-s * 0.1f, s * 0.6f));
                g.fillPath (head);
                break;
            }
            case Icon::speaker:
            case Icon::speakerMuted:
            {
                // Speaker with sound waves, or with a cross if muted
                const auto b = iconBounds.expanded (iconBounds.getWidth() * 0.15f);
                const float w = b.getWidth(), h = b.getHeight();
                p.startNewSubPath (b.getX(), b.getY() + h * 0.35f);
                p.lineTo (b.getX() + w * 0.22f, b.getY() + h * 0.35f);
                p.lineTo (b.getX() + w * 0.48f, b.getY() + h * 0.1f);
                p.lineTo (b.getX() + w * 0.48f, b.getY() + h * 0.9f);
                p.lineTo (b.getX() + w * 0.22f, b.getY() + h * 0.65f);
                p.lineTo (b.getX(), b.getY() + h * 0.65f);
                p.closeSubPath();
                g.fillPath (p);
                juce::Path extra;
                if (icon == Icon::speakerMuted)
                {
                    extra.addLineSegment ({ b.getX() + w * 0.62f, b.getY() + h * 0.32f, b.getRight(), b.getY() + h * 0.68f }, 1.5f);
                    extra.addLineSegment ({ b.getX() + w * 0.62f, b.getY() + h * 0.68f, b.getRight(), b.getY() + h * 0.32f }, 1.5f);
                    g.fillPath (extra);
                }
                else
                {
                    const float cx = b.getX() + w * 0.45f, cy = b.getCentreY();
                    extra.addCentredArc (cx, cy, w * 0.3f, h * 0.3f, 0.0f, 0.6f, juce::MathConstants<float>::pi - 0.6f, true);
                    extra.addCentredArc (cx, cy, w * 0.52f, h * 0.48f, 0.0f, 0.6f, juce::MathConstants<float>::pi - 0.6f, true);
                    g.strokePath (extra, juce::PathStrokeType (1.4f));
                }
                break;
            }
            case Icon::similar:
                drawSimilarIcon (g, iconBounds);
                break;
        }
    }

    void setIcon (Icon newIcon)
    {
        if (newIcon != icon)
        {
            icon = newIcon;
            repaint();
        }
    }

private:
    std::optional<juce::Colour> backgroundOverride;
    juce::Colour toggleOnColour { SourceColours::warning.darker (0.2f) };
    Icon icon;
};


/** Sends action messages (the sampler's internal API, see defines_source.h) to the SourceSampler. */
struct SourceActionSender
{
    std::function<void (const juce::String&)> sendMessage;

    void send (const juce::String& actionName, const juce::StringArray& parameters = {}) const
    {
        if (sendMessage != nullptr)
            sendMessage (SourceHelpers::serializeAction (actionName, parameters));
    }

    /** Values are joined with ";" in action messages, so make sure user-entered text does not contain it. */
    static juce::String sanitize (const juce::String& text)
    {
        return text.replace (SERIALIZATION_SEPARATOR, ",");
    }
};


/** Tab button showing an icon instead of its text (the text is the tooltip). Toggles like the other tab buttons. */
class IconTabButton : public juce::TextButton
{
public:
    enum class Icon { general, search, fx, settings };  // fx is drawn as bold "FX" text

    IconTabButton (const juce::String& name, Icon iconToUse) : juce::TextButton (name), icon (iconToUse)
    {
        setTooltip (name);
    }

    void paintButton (juce::Graphics& g, bool isMouseOver, bool isButtonDown) override
    {
        getLookAndFeel().drawButtonBackground (g, *this, findColour (getToggleState() ? buttonOnColourId : buttonColourId), isMouseOver, isButtonDown);
        const auto area = getLocalBounds().toFloat().withSizeKeepingCentre (18.0f, 18.0f);
        const auto colour = getToggleState() ? SourceColours::text : SourceColours::text.withAlpha (0.75f);
        g.setColour (colour);
        const juce::PathStrokeType stroke (1.7f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
        juce::Path p;
        switch (icon)
        {
            case Icon::general:
            {
                // Three sliders (a mixer)
                for (int i = 0; i < 3; ++i)
                {
                    const float x = area.getX() + 3.0f + (float) i * 6.0f;
                    p.startNewSubPath (x, area.getY() + 1.0f);
                    p.lineTo (x, area.getBottom() - 1.0f);
                }
                g.strokePath (p, stroke);
                const float knobs[3] = { 0.65f, 0.3f, 0.55f };
                for (int i = 0; i < 3; ++i)
                    g.fillRoundedRectangle (juce::Rectangle<float> (5.5f, 3.5f).withCentre ({ area.getX() + 3.0f + (float) i * 6.0f, area.getY() + area.getHeight() * knobs[i] }), 1.0f);
                return;
            }
            case Icon::search:
            {
                // Magnifying glass
                const auto lens = juce::Rectangle<float> (area.getX() + 1.0f, area.getY() + 1.0f, 11.0f, 11.0f);
                p.addEllipse (lens);
                p.startNewSubPath (lens.getRight() - 1.5f, lens.getBottom() - 1.5f);
                p.lineTo (area.getRight() - 1.0f, area.getBottom() - 1.0f);
                g.strokePath (p, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                return;
            }
            case Icon::fx:
            {
                // "FX" in bold
                g.setFont (juce::Font (juce::FontOptions (17.0f, juce::Font::bold)));
                g.drawText ("FX", getLocalBounds(), juce::Justification::centred, false);
                return;
            }
            case Icon::settings:
            {
                // A gear
                const auto centre = area.getCentre();
                const int teeth = 8;
                for (int i = 0; i < teeth * 2; ++i)
                {
                    const float angle = juce::MathConstants<float>::twoPi * (float) i / (float) (teeth * 2);
                    const float r = (i % 2 == 0) ? 8.5f : 6.3f;
                    const auto point = centre.getPointOnCircumference (r, angle);
                    const auto point2 = centre.getPointOnCircumference (r, angle + juce::MathConstants<float>::twoPi / (float) (teeth * 2) * 0.6f);
                    if (i == 0)
                        p.startNewSubPath (point);
                    else
                        p.lineTo (point);
                    p.lineTo (point2);
                }
                p.closeSubPath();
                p.addEllipse (juce::Rectangle<float> (5.0f, 5.0f).withCentre (centre));
                p.setUsingNonZeroWinding (false);
                g.fillPath (p);
                return;
            }
        }
    }

private:
    Icon icon;
};


/** Text button with an icon before its text (e.g. a piano for the note layout). */
class IconTextButton : public juce::TextButton
{
public:
    IconTextButton (const juce::String& text, std::function<void (juce::Graphics&, juce::Rectangle<float>)> iconDrawer)
        : juce::TextButton (text), drawIcon (std::move (iconDrawer)) {}

    void paintButton (juce::Graphics& g, bool isMouseOver, bool isButtonDown) override
    {
        getLookAndFeel().drawButtonBackground (g, *this, findColour (getToggleState() ? buttonOnColourId : buttonColourId), isMouseOver, isButtonDown);
        const auto font = getLookAndFeel().getTextButtonFont (*this, getHeight());
        const float textWidth = juce::GlyphArrangement::getStringWidth (font, getButtonText());
        const float iconWidth = (float) getHeight() * 0.62f, gap = 6.0f;
        const float x = ((float) getWidth() - iconWidth - gap - textWidth) * 0.5f;
        g.setColour (findColour (juce::TextButton::textColourOffId).withMultipliedAlpha (isEnabled() ? 1.0f : 0.5f));
        drawIcon (g, juce::Rectangle<float> (juce::jmax (4.0f, x), (float) getHeight() * 0.3f, iconWidth, (float) getHeight() * 0.4f));
        g.setFont (font);
        g.drawText (getButtonText(), juce::Rectangle<float> (juce::jmax (4.0f, x) + iconWidth + gap, 0.0f, textWidth + 2.0f, (float) getHeight()),
                    juce::Justification::centredLeft, false);
    }

private:
    std::function<void (juce::Graphics&, juce::Rectangle<float>)> drawIcon;
};

