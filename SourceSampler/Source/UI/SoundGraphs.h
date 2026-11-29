/*
  ==============================================================================

    SoundGraphs.h

    Graphs of the sound editor: the filter's frequency response (with a point
    that sets the cutoff, horizontally, and the resonance, vertically) and the
    shape of the amplitude and filter ADSR envelopes. The parameter sliders are
    kept; these graphs show (and, for the filter, also set) the same values.

  ==============================================================================
*/

#pragma once

#include <JuceHeader.h>
#include "SourceLookAndFeel.h"
#include "helpers_source.h"


/** Spectrum (level in dBFS of each FFT bin) of a window of windowSize samples (Hann window, so that a full scale
    sine is 0 dBFS). The window is zero-padded to windowSize * zeroPaddingFactor samples before the FFT: this doesn't add
    frequency resolution, but gives more bins (closer together), so the spectrum is drawn with a smoother shape. */
class SpectrumAnalyser
{
public:
    static constexpr int windowSize = 2048;

    /** zeroPaddingFactor: a power of two (1 = no padding). */
    explicit SpectrumAnalyser (int zeroPaddingFactor)
        : fft (juce::roundToInt (std::log2 ((double) windowSize * juce::jmax (1, zeroPaddingFactor)))),
          window ((size_t) windowSize),
          data ((size_t) fft.getSize() * 2)
    {
        jassert (juce::isPowerOfTwo (zeroPaddingFactor));
        juce::dsp::WindowingFunction<float>::fillWindowingTables (window.data(), (size_t) windowSize, juce::dsp::WindowingFunction<float>::hann, false);
    }

    int getNumBins() const { return fft.getSize() / 2 + 1; }

    /** Computes the levels of the windowSize samples given by getSample (index 0 is the oldest). The result has
        getNumBins() values, from 0 Hz to half the sample rate. */
    template <typename GetSample>
    void compute (GetSample&& getSample, std::vector<float>& levels)
    {
        std::fill (data.begin(), data.end(), 0.0f);
        for (int i = 0; i < windowSize; ++i)
            data[(size_t) i] = getSample (i) * window[(size_t) i];
        fft.performFrequencyOnlyForwardTransform (data.data(), true);
        levels.resize ((size_t) getNumBins());
        // The Hann window halves the amplitude: a sine of amplitude A gives A * windowSize / 4 (padding doesn't change it)
        const float scale = 1.0f / ((float) windowSize * 0.25f);
        for (size_t b = 0; b < levels.size(); ++b)
            levels[b] = juce::Decibels::gainToDecibels (data[b] * scale, -120.0f);
    }

private:
    juce::dsp::FFT fft;
    std::vector<float> window, data;
};


/** Frequency response of the filter (log frequency axis, 20 Hz - 20 kHz). Drag the point to change the cutoff
    (horizontally) and the resonance (vertically, relative to where the drag starts; the point is drawn on the curve,
    whose peak grows with the resonance). Double-click to reset both. */
class FilterGraphComponent : public juce::Component,
                             public juce::SettableTooltipClient
{
public:
    void setAccentColour (juce::Colour colour) { accentColour = colour; repaint(); }
    FilterGraphComponent()
    {
        setViewportIgnoreDragFlag (true);  // Dragging the point must not scroll the parameters panel
        setTooltip ("Filter response. Drag the point to set the cutoff (left/right) and the resonance (up/down); double-click to reset");
    }

    /** Called while the point is dragged (cutoff in Hz, resonance 0..1). */
    std::function<void (float cutoff, float resonance)> onChange;

    /** Spectrum of the signal of a voice before the filter: level (dBFS) of each FFT bin, from 0 Hz to half the sample rate. */
    struct Spectrum
    {
        juce::Colour colour;
        std::vector<float> binLevels;
        double sampleRate = 44100.0;
    };
    /** Spectra drawn behind the filter's response (one per voice playing the sound). */
    void setSpectra (std::vector<Spectrum> newSpectra)
    {
        if (newSpectra.empty() && spectra.empty())
            return;
        spectra = std::move (newSpectra);
        repaint();
    }

    /** SourceHelpers::FilterType (low-pass, band-pass or high-pass). */
    void setFilterType (int newType)
    {
        if (newType != filterType)
        {
            filterType = newType;
            repaint();
        }
    }

    void setValues (float newCutoff, float newResonance)
    {
        if (dragging || (newCutoff == cutoff && newResonance == resonance))
            return;
        cutoff = newCutoff;
        resonance = newResonance;
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        auto bounds = getLocalBounds().toFloat();
        g.setColour (SourceColours::background);
        g.fillRoundedRectangle (bounds, 4.0f);
        auto plot = getPlotArea();

        // Grid: decades and 0 dB
        g.setFont (juce::Font (juce::FontOptions (10.0f)));
        for (float f : { 100.0f, 1000.0f, 10000.0f })
        {
            const float x = xForFrequency (f);
            g.setColour (SourceColours::control.withAlpha (0.6f));
            g.drawVerticalLine ((int) x, plot.getY(), plot.getBottom());
            g.setColour (SourceColours::dimText.withAlpha (0.7f));
            g.drawText (f >= 1000.0f ? juce::String ((int) (f / 1000.0f)) + "k" : juce::String ((int) f),
                        juce::Rectangle<float> (x + 2.0f, plot.getBottom() - 12.0f, 30.0f, 12.0f), juce::Justification::centredLeft);
        }
        g.setColour (SourceColours::control.withAlpha (0.6f));
        g.drawHorizontalLine ((int) yForDb (0.0f), plot.getX(), plot.getRight());

        // Spectra of the voices' signals before the filter (own scale: 0 dBFS at the top, spectrumFloorDb at the bottom),
        // translucent so that several of them can be seen
        for (const auto& spectrum : spectra)
        {
            const int numBins = (int) spectrum.binLevels.size();
            if (numBins < 2)
                continue;
            const double hzPerBin = spectrum.sampleRate * 0.5 / (double) (numBins - 1);
            juce::Path path;
            const int numColumns = juce::jmax (2, (int) plot.getWidth() / 2);
            for (int i = 0; i <= numColumns; ++i)
            {
                // Where several bins fall in a column (high frequencies): the highest level of those bins. Where a bin
                // is wider than a column (low frequencies, the axis is logarithmic): interpolated between the levels
                // of the two closest bins, so that the spectrum doesn't look like a staircase.
                const float x = plot.getX() + plot.getWidth() * (float) i / (float) numColumns;
                const double binFrom = frequencyForX (x - plot.getWidth() * 0.5f / (float) numColumns) / hzPerBin;
                const double binTo = frequencyForX (x + plot.getWidth() * 0.5f / (float) numColumns) / hzPerBin;
                float level = spectrumFloorDb;
                if (binTo - binFrom >= 1.0)
                {
                    const int first = juce::jlimit (0, numBins - 1, (int) std::ceil (binFrom));
                    const int last = juce::jlimit (first, numBins - 1, (int) std::floor (binTo));
                    for (int b = first; b <= last; ++b)
                        level = juce::jmax (level, spectrum.binLevels[(size_t) b]);
                }
                else
                {
                    const double bin = juce::jlimit (0.0, (double) (numBins - 1), frequencyForX (x) / hzPerBin);
                    const int below = juce::jmin ((int) bin, numBins - 2);
                    const float fraction = (float) (bin - below);
                    level = spectrum.binLevels[(size_t) below] * (1.0f - fraction) + spectrum.binLevels[(size_t) below + 1] * fraction;
                }
                const float y = juce::jmap (juce::jlimit (spectrumFloorDb, 0.0f, level), spectrumFloorDb, 0.0f, plot.getBottom(), plot.getY());
                if (i == 0)
                    path.startNewSubPath (x, y);
                else
                    path.lineTo (x, y);
            }
            juce::Path area (path);
            area.lineTo (plot.getRight(), plot.getBottom());
            area.lineTo (plot.getX(), plot.getBottom());
            area.closeSubPath();
            g.setColour (spectrum.colour.withAlpha (0.16f));
            g.fillPath (area);
            g.setColour (spectrum.colour.withAlpha (0.55f));
            g.strokePath (path, juce::PathStrokeType (1.0f));
        }

        // Response curve
        juce::Path curve;
        const int numPoints = juce::jmax (2, (int) plot.getWidth());
        for (int i = 0; i < numPoints; ++i)
        {
            const float x = plot.getX() + plot.getWidth() * (float) i / (float) (numPoints - 1);
            const double magnitude = SourceHelpers::ladderFilterMagnitude (frequencyForX (x), cutoff, resonance, displaySampleRate, filterType);
            const float y = yForDb ((float) juce::Decibels::gainToDecibels (magnitude, (double) minDb - 6.0));
            if (i == 0)
                curve.startNewSubPath (x, y);
            else
                curve.lineTo (x, y);
        }
        juce::Path fill (curve);
        fill.lineTo (plot.getRight(), plot.getBottom());
        fill.lineTo (plot.getX(), plot.getBottom());
        fill.closeSubPath();
        g.setColour (accentColour.withAlpha (0.18f));
        g.fillPath (fill);
        g.setColour (accentColour);
        g.strokePath (curve, juce::PathStrokeType (1.8f));

        // Handle: x = cutoff, y = resonance
        const auto handle = getHandlePosition();
        g.setColour (SourceColours::text.withAlpha (0.35f));
        g.drawVerticalLine ((int) handle.x, plot.getY(), plot.getBottom());
        g.setColour (dragging ? SourceColours::text : accentColour);
        g.fillEllipse (juce::Rectangle<float> (12.0f, 12.0f).withCentre (handle));
        g.setColour (SourceColours::background);
        g.drawEllipse (juce::Rectangle<float> (12.0f, 12.0f).withCentre (handle), 1.5f);

        // Values
        g.setColour (SourceColours::dimText);
        g.setFont (juce::Font (juce::FontOptions (11.0f)));
        const juce::String cutoffText = cutoff >= 1000.0f ? juce::String (cutoff / 1000.0f, 2) + " kHz" : juce::String (juce::roundToInt (cutoff)) + " Hz";
        g.drawText (cutoffText + "  res " + juce::String (resonance, 2), getLocalBounds().reduced (6, 3), juce::Justification::topRight);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        // Touches: a finger added to a gesture (e.g. scrolling with two fingers) doesn't change anything, and another
        // finger touching the screen during a drag cancels it (see TouchSafeSlider)
        if (e.source.isTouch() && (dragging || TouchGestures::numOtherTouchesDown (e.source) > 0))
        {
            if (dragging && e.source.getIndex() != dragSource)
                cancelDrag();
            return;
        }
        dragging = true;
        dragCancelled = false;
        dragSource = e.source.getIndex();
        cutoffBeforeDrag = cutoff;
        resonanceBeforeDrag = resonance;
        dragStartResonance = resonance;
        // Clicking away from the point moves the cutoff there; then dragging changes the cutoff (horizontally,
        // following the finger) and the resonance (vertically, relative: the whole height of the graph is 0..1)
        dragOffsetX = std::abs (e.position.x - getHandlePosition().x) > 10.0f ? 0.0f : getHandlePosition().x - e.position.x;
        if (dragOffsetX == 0.0f)
            setValuesFromDrag (e.position.x, 0.0f);
        repaint();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! dragging || e.source.getIndex() != dragSource)
            return;
        if (e.source.isTouch() && ! dragCancelled && TouchGestures::numOtherTouchesDown (e.source) > 0)
            cancelDrag();
        if (! dragCancelled)
            setValuesFromDrag (e.position.x + dragOffsetX, (float) -e.getDistanceFromDragStartY());
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (! dragging || e.source.getIndex() != dragSource)
            return;
        if (e.source.isTouch() && ! dragCancelled && TouchGestures::numOtherTouchesDown (e.source) > 0)
            cancelDrag();
        dragging = false;
        setViewportIgnoreDragFlag (true);
        repaint();
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (e.source.isTouch() && (dragCancelled || TouchGestures::numOtherTouchesDown (e.source) > 0))
            return;
        cutoff = defaultCutoff;
        resonance = 0.0f;
        repaint();
        if (onChange)
            onChange (cutoff, resonance);
    }

    static constexpr float minFrequency = 20.0f, maxFrequency = 20000.0f;
    static constexpr float defaultCutoff = 20000.0f;

private:
    juce::Rectangle<float> getPlotArea() const { return getLocalBounds().toFloat().reduced (8.0f, 8.0f); }

    /** Back to the values before the drag; the rest of the gesture scrolls the parameters panel. */
    void cancelDrag()
    {
        dragCancelled = true;
        setViewportIgnoreDragFlag (false);
        if (cutoff != cutoffBeforeDrag || resonance != resonanceBeforeDrag)
        {
            cutoff = cutoffBeforeDrag;
            resonance = resonanceBeforeDrag;
            repaint();
            if (onChange)
                onChange (cutoff, resonance);
        }
    }

    float xForFrequency (float f) const
    {
        auto plot = getPlotArea();
        const float norm = std::log (juce::jlimit (minFrequency, maxFrequency, f) / minFrequency) / std::log (maxFrequency / minFrequency);
        return plot.getX() + norm * plot.getWidth();
    }

    double frequencyForX (float x) const
    {
        auto plot = getPlotArea();
        const float norm = juce::jlimit (0.0f, 1.0f, (x - plot.getX()) / juce::jmax (1.0f, plot.getWidth()));
        return minFrequency * std::pow (maxFrequency / minFrequency, norm);
    }

    float yForDb (float db) const
    {
        auto plot = getPlotArea();
        return juce::jmap (juce::jlimit (minDb, maxDb, db), maxDb, minDb, plot.getY(), plot.getBottom());
    }

    /** Level of the response at the cutoff frequency (it grows with the resonance). */
    float peakDb (float cutoffHz, float res) const
    {
        return (float) juce::Decibels::gainToDecibels (SourceHelpers::ladderFilterMagnitude (cutoffHz, cutoffHz, res, displaySampleRate, filterType), -100.0);
    }

    /** The point is on the curve, at the cutoff frequency. */
    juce::Point<float> getHandlePosition() const
    {
        auto plot = getPlotArea();
        return { xForFrequency (cutoff), juce::jlimit (plot.getY(), plot.getBottom(), yForDb (peakDb (cutoff, resonance))) };
    }

    void setValuesFromDrag (float x, float upwardsDistance)
    {
        cutoff = (float) juce::jlimit (10.0, 20000.0, frequencyForX (x));
        cutoff = (float) (juce::roundToInt (cutoff * (cutoff < 1000.0f ? 1.0f : 0.1f)) / (cutoff < 1000.0f ? 1.0f : 0.1f));
        resonance = juce::jlimit (0.0f, 1.0f, dragStartResonance + upwardsDistance / juce::jmax (1.0f, getPlotArea().getHeight()));
        resonance = (float) juce::roundToInt (resonance * 100.0f) / 100.0f;
        repaint();
        if (onChange)
            onChange (cutoff, resonance);
    }

    static constexpr float minDb = -48.0f, maxDb = 24.0f;
    static constexpr float spectrumFloorDb = -90.0f;
    std::vector<Spectrum> spectra;
    juce::Colour accentColour = SourceColours::accent;
    int filterType = SourceHelpers::filterTypeLowPass;
    static constexpr double displaySampleRate = 48000.0;
    float cutoff = defaultCutoff, resonance = 0.0f;
    bool dragging = false, dragCancelled = false;
    int dragSource = -1;
    float dragOffsetX = 0.0f, dragStartResonance = 0.0f, cutoffBeforeDrag = 0.0f, resonanceBeforeDrag = 0.0f;
};


/** Shape of an ADSR envelope (attack, decay, sustain held for a while, release), with its times and a dot for each
    note being played (in the colour of its voice). */
class EnvelopeGraphComponent : public juce::Component
{
public:
    void setAccentColour (juce::Colour colour) { accentColour = colour; repaint(); }
    void setValues (float newAttack, float newDecay, float newSustain, float newRelease)
    {
        if (newAttack == attack && newDecay == decay && newSustain == sustain && newRelease == release)
            return;
        attack = newAttack; decay = newDecay; sustain = newSustain; release = newRelease;
        repaint();
    }

    /** A note being played: a dot drawn at its position in the envelope (see SourceHelpers::envelopeGraphTime) and
        at its actual level. */
    struct Dot
    {
        juce::Colour colour;
        float noteSeconds = 0.0f, releaseSeconds = -1.0f, level = 0.0f;
    };
    void setDots (std::vector<Dot> newDots)
    {
        if (newDots.empty() && dots.empty())
            return;
        dots = std::move (newDots);
        repaint();
    }
    /** Text drawn at the top left (e.g. what the envelope modulates). */
    void setLabel (const juce::String& text) { if (text != label) { label = text; repaint(); } }

    void paint (juce::Graphics& g) override
    {
        auto bounds = getLocalBounds().toFloat();
        g.setColour (SourceColours::background);
        g.fillRoundedRectangle (bounds, 4.0f);
        auto plot = bounds.reduced (6.0f, 6.0f).withTrimmedTop (12.0f);  // Room for the values at the top

        // The sustain part is drawn with a fixed length (a quarter of the graph) so short envelopes stay readable
        const float envelopeTime = juce::jmax (0.05f, attack + decay + release);
        const float holdTime = envelopeTime / 3.0f;
        const float totalTime = envelopeTime + holdTime;
        const float releaseTime = attack + decay + holdTime;
        auto xFor = [&] (float t) { return plot.getX() + plot.getWidth() * t / totalTime; };
        auto yFor = [&] (float level) { return juce::jmap (level, plot.getBottom(), plot.getY()); };

        juce::Path curve;
        const int numPoints = juce::jmax (2, (int) plot.getWidth());
        for (int i = 0; i < numPoints; ++i)
        {
            const float t = totalTime * (float) i / (float) (numPoints - 1);
            const float x = xFor (t), y = yFor (SourceHelpers::adsrLevelAt (t, attack, decay, sustain, release, releaseTime));
            if (i == 0)
                curve.startNewSubPath (x, y);
            else
                curve.lineTo (x, y);
        }
        juce::Path fill (curve);
        fill.lineTo (plot.getRight(), plot.getBottom());
        fill.lineTo (plot.getX(), plot.getBottom());
        fill.closeSubPath();
        g.setColour (accentColour.withAlpha (0.18f));
        g.fillPath (fill);

        // Segment boundaries (note on, end of attack and decay, note off)
        g.setColour (SourceColours::control.withAlpha (0.6f));
        for (float t : { attack, attack + decay, releaseTime })
            g.drawVerticalLine ((int) xFor (t), plot.getY(), plot.getBottom());

        g.setColour (accentColour);
        g.strokePath (curve, juce::PathStrokeType (1.8f));

        // Notes being played
        for (const auto& dot : dots)
        {
            const float t = SourceHelpers::envelopeGraphTime (dot.noteSeconds, dot.releaseSeconds, attack, decay, release, holdTime);
            const auto centre = juce::Point<float> (xFor (juce::jlimit (0.0f, totalTime, t)), yFor (juce::jlimit (0.0f, 1.0f, dot.level)));
            g.setColour (dot.colour.withAlpha (0.85f));
            g.fillEllipse (juce::Rectangle<float> (9.0f, 9.0f).withCentre (centre));
            g.setColour (SourceColours::background.withAlpha (0.7f));
            g.drawEllipse (juce::Rectangle<float> (9.0f, 9.0f).withCentre (centre), 1.0f);
        }

        g.setColour (SourceColours::dimText);
        g.setFont (juce::Font (juce::FontOptions (11.0f)));
        if (label.isNotEmpty())
            g.drawText (label, getLocalBounds().reduced (6, 3), juce::Justification::topLeft);
        auto formatTime = [] (float seconds) { return seconds < 1.0f ? juce::String (juce::roundToInt (seconds * 1000.0f)) + " ms" : juce::String (seconds, 2) + " s"; };
        g.drawText ("A " + formatTime (attack) + "  D " + formatTime (decay) + "  S " + juce::String (sustain, 2) + "  R " + formatTime (release),
                    getLocalBounds().reduced (6, 3), juce::Justification::topRight);
    }

private:
    float attack = 0.01f, decay = 0.0f, sustain = 1.0f, release = 0.01f;
    std::vector<Dot> dots;
    juce::String label;
    juce::Colour accentColour = SourceColours::accent;
};
