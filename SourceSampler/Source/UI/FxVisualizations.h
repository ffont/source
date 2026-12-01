/*
  ==============================================================================

    FxVisualizations.h

    The visualizations of the effects in the FX tab (one per effect card):

    - Drive: transfer curve (input -> output, with the mix and output level)
      and a dot at the current input level.
    - Chorus: the delay time modulated by the LFO (centre delay +- depth) over
      a few seconds, with a dot that moves at the LFO rate.
    - EQ: the frequency response of the 4 bands, with a handle per band: drag
      it to set the band's frequency and gain, use the mouse wheel (or pinch)
      to set its Q, double-click to reset its gain.
    - Delay: the echoes (bars at multiples of the delay time, decaying with the
      feedback and darker with the damping; with ping-pong, left echoes go up
      and right echoes down).
    - Reverb: the decay of the reverb (its length estimated from the room size)
      with the dry level at the start; damping darkens the tail, freeze makes
      it endless.
    - Compressor: transfer curve (input level -> output level, with the
      threshold, ratio and makeup gain) and a dot at the current input level.

    They only draw: the FX panel sets their values from the preset state and
    the levels published by the effects chain.

  ==============================================================================
*/

#pragma once

#include <JuceHeader.h>
#include "SourceLookAndFeel.h"
#include "SourceFxChain.h"


/** Base of the visualizations: background, grid and the "effect on" look. */
class FxVisualization : public juce::Component,
                        public juce::SettableTooltipClient
{
public:
    void setEffectOn (bool on) { if (on != effectOn) { effectOn = on; repaint(); } }

protected:
    juce::Colour curveColour() const { return effectOn ? SourceColours::accent : SourceColours::dimText; }
    juce::Rectangle<float> plotArea() const { return getLocalBounds().toFloat().reduced (6.0f, 6.0f); }

    void drawBackground (juce::Graphics& g) const
    {
        g.setColour (SourceColours::background);
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 4.0f);
    }

    void drawLabel (juce::Graphics& g, const juce::String& text, juce::Rectangle<float> area, juce::Justification justification) const
    {
        g.setColour (SourceColours::dimText.withAlpha (0.8f));
        g.setFont (juce::Font (juce::FontOptions (10.0f)));
        g.drawText (text, area, justification, false);
    }

    bool effectOn = false;
};


//==============================================================================
class DriveVisualization : public FxVisualization
{
public:
    void setValues (float driveDb, float outputDb, float mix)
    {
        if (driveDb != drive || outputDb != output || mix != mixAmount)
        {
            drive = driveDb; output = outputDb; mixAmount = mix;
            repaint();
        }
    }
    /** RMS level (dBFS) at the input of the effects. */
    void setInputLevel (float db)
    {
        const float newLevel = db < -60.0f ? 0.0f : juce::Decibels::decibelsToGain (db) * juce::MathConstants<float>::sqrt2;  // ~peak of a sine
        if (std::abs (newLevel - inputLevel) > 0.002f)
        {
            inputLevel = newLevel;
            repaint();
        }
    }

    static float transfer (float x, float driveDb, float outputDb, float mix)
    {
        const float wet = std::tanh (x * juce::Decibels::decibelsToGain (driveDb)) * juce::Decibels::decibelsToGain (outputDb);
        return x + mix * (wet - x);
    }

    void paint (juce::Graphics& g) override
    {
        drawBackground (g);
        const auto plot = plotArea();
        auto toPoint = [plot] (float x, float y)
        {
            return juce::Point<float> (juce::jmap (x, -1.0f, 1.0f, plot.getX(), plot.getRight()),
                                       juce::jmap (juce::jlimit (-1.1f, 1.1f, y), -1.0f, 1.0f, plot.getBottom(), plot.getY()));
        };
        g.setColour (SourceColours::control.withAlpha (0.6f));
        g.drawLine ({ toPoint (-1.0f, 0.0f), toPoint (1.0f, 0.0f) });
        g.drawLine ({ toPoint (0.0f, -1.0f), toPoint (0.0f, 1.0f) });
        const float dashes[] = { 3.0f, 3.0f };
        g.drawDashedLine ({ toPoint (-1.0f, -1.0f), toPoint (1.0f, 1.0f) }, dashes, 2);  // Unchanged signal

        juce::Path curve;
        for (int i = 0; i <= 100; ++i)
        {
            const float x = -1.0f + 2.0f * (float) i / 100.0f;
            const auto p = toPoint (x, transfer (x, drive, output, mixAmount));
            i == 0 ? curve.startNewSubPath (p) : curve.lineTo (p);
        }
        g.setColour (curveColour());
        g.strokePath (curve, juce::PathStrokeType (2.0f));
        if (effectOn && inputLevel > 0.0f)
        {
            const float x = juce::jmin (1.0f, inputLevel);
            g.setColour (SourceColours::text);
            g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre (toPoint (x, transfer (x, drive, output, mixAmount))));
        }
        drawLabel (g, "in", plot, juce::Justification::bottomRight);
        drawLabel (g, "out", plot, juce::Justification::topLeft);
    }

private:
    float drive = 12.0f, output = -6.0f, mixAmount = 1.0f, inputLevel = 0.0f;
};


//==============================================================================
class ChorusVisualization : public FxVisualization
{
public:
    void setValues (float rateHz, float depth, float centreDelayMs, float feedback, float mix)
    {
        rate = rateHz; depthAmount = depth; centreDelay = centreDelayMs; feedbackAmount = feedback; mixAmount = mix;
        repaint();
    }
    /** Moves the dot (call it periodically while the chorus is on). */
    void advance (double seconds)
    {
        phase = std::fmod (phase + seconds * (double) rate, 1.0);
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        drawBackground (g);
        const auto plot = plotArea();
        // From 0 to the longest delay (centre delay + the modulation, up to 10 ms), with some margin
        const float maxDelayMs = juce::jmax (4.0f, (centreDelay + 10.0f * depthAmount) * 1.25f);
        const float windowSeconds = 2.0f;
        auto delayAt = [this] (double cyclePosition)
        {
            // juce::dsp::Chorus: centre delay + 20 ms * (depth / 2) * LFO (at least 1 ms)
            return juce::jmax (1.0f, centreDelay + 10.0f * depthAmount * (float) std::sin (juce::MathConstants<double>::twoPi * cyclePosition));
        };
        auto yFor = [plot, maxDelayMs] (float ms) { return juce::jmap (ms, 0.0f, maxDelayMs, plot.getBottom(), plot.getY()); };

        g.setColour (SourceColours::control.withAlpha (0.6f));
        g.drawHorizontalLine ((int) yFor (centreDelay), plot.getX(), plot.getRight());
        // The delay over the last seconds (the right end is now)
        juce::Path curve;
        for (int i = 0; i <= 200; ++i)
        {
            const float t = (float) i / 200.0f;
            const double position = phase - (double) ((1.0f - t) * windowSeconds * rate);
            const juce::Point<float> p (plot.getX() + t * plot.getWidth(), yFor (delayAt (position)));
            i == 0 ? curve.startNewSubPath (p) : curve.lineTo (p);
        }
        g.setColour (curveColour().withAlpha (0.35f + 0.65f * mixAmount));
        g.strokePath (curve, juce::PathStrokeType (1.0f + 2.0f * std::abs (feedbackAmount)));
        if (effectOn)
        {
            g.setColour (SourceColours::text);
            g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre ({ plot.getRight(), yFor (delayAt (phase)) }));
        }
        drawLabel (g, juce::String (centreDelay, 1) + " ms", plot, juce::Justification::topLeft);
        drawLabel (g, juce::String (rate, 2) + " Hz", plot, juce::Justification::bottomLeft);
    }

private:
    float rate = 0.8f, depthAmount = 0.3f, centreDelay = 7.0f, feedbackAmount = 0.0f, mixAmount = 0.5f;
    double phase = 0.0;
};


//==============================================================================
class EqVisualization : public FxVisualization
{
public:
    struct Band { float frequency = 1000.0f, gain = 0.0f, q = 1.0f; };

    EqVisualization() { setRepaintsOnMouseActivity (false); }

    /** Called when the user drags a handle (or changes its Q): band index, frequency, gain and Q. */
    std::function<void (int, Band)> onBandChanged;
    /** Called when a band's handle is clicked. */
    std::function<void (int)> onBandSelected;

    void setBands (const std::array<Band, SourceFx::numEqBands>& newBands)
    {
        if (draggedBand >= 0)
            return;  // While dragging the local values are newer
        bands = newBands;
        repaint();
    }
    void setSelectedBand (int band) { if (band != selectedBand) { selectedBand = band; repaint(); } }

    static constexpr float minFrequency = 20.0f, maxFrequency = 20000.0f, maxGainDb = 18.0f;

    /** Response (dB) of all the bands at a frequency (the same filters as the effect). */
    static float responseDb (const std::array<Band, SourceFx::numEqBands>& bandValues, float frequency)
    {
        constexpr double sampleRate = 48000.0;
        double magnitude = 1.0;
        for (size_t b = 0; b < bandValues.size(); ++b)
        {
            const auto& band = bandValues[b];
            magnitude *= SourceFx::getBiquadMagnitude (SourceFx::getEqBandCoefficients (SourceFx::getEqBands()[b].type, sampleRate,
                                                                                        band.frequency, band.q, band.gain),
                                                       frequency, sampleRate);
        }
        return (float) juce::Decibels::gainToDecibels (magnitude, -100.0);
    }

    void paint (juce::Graphics& g) override
    {
        drawBackground (g);
        const auto plot = plotArea();
        // Grid: decades and 0 dB
        g.setFont (juce::Font (juce::FontOptions (10.0f)));
        for (float f : { 100.0f, 1000.0f, 10000.0f })
        {
            g.setColour (SourceColours::control.withAlpha (0.6f));
            g.drawVerticalLine ((int) xFor (f), plot.getY(), plot.getBottom());
            drawLabel (g, f >= 1000.0f ? juce::String ((int) (f / 1000.0f)) + "k" : juce::String ((int) f),
                       { xFor (f) + 2.0f, plot.getBottom() - 12.0f, 30.0f, 12.0f }, juce::Justification::centredLeft);
        }
        g.setColour (SourceColours::control.withAlpha (0.6f));
        g.drawHorizontalLine ((int) yFor (0.0f), plot.getX(), plot.getRight());

        // Response
        juce::Path curve, fill;
        const int numPoints = juce::jmax (2, (int) plot.getWidth());
        for (int i = 0; i < numPoints; ++i)
        {
            const float x = plot.getX() + plot.getWidth() * (float) i / (float) (numPoints - 1);
            const juce::Point<float> p (x, yFor (responseDb (bands, frequencyFor (x))));
            i == 0 ? curve.startNewSubPath (p) : curve.lineTo (p);
        }
        fill = curve;
        fill.lineTo (plot.getRight(), yFor (0.0f));
        fill.lineTo (plot.getX(), yFor (0.0f));
        fill.closeSubPath();
        g.setColour (curveColour().withAlpha (0.15f));
        g.fillPath (fill);
        g.setColour (curveColour());
        g.strokePath (curve, juce::PathStrokeType (2.0f));

        // Handles (numbered)
        for (int b = 0; b < (int) bands.size(); ++b)
        {
            const auto centre = handlePosition (b);
            const bool selected = b == selectedBand;
            g.setColour (selected ? SourceColours::text : curveColour());
            g.fillEllipse (juce::Rectangle<float> (handleSize, handleSize).withCentre (centre));
            g.setColour (SourceColours::background);
            g.setFont (juce::Font (juce::FontOptions (10.0f, juce::Font::bold)));
            g.drawText (juce::String (b + 1), juce::Rectangle<float> (handleSize, handleSize).withCentre (centre), juce::Justification::centred);
        }
        drawLabel (g, "+" + juce::String ((int) maxGainDb) + " dB", plot, juce::Justification::topLeft);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        draggedBand = bandAt (e.position);
        if (draggedBand >= 0 && onBandSelected)
            onBandSelected (draggedBand);
        dragOffset = draggedBand >= 0 ? handlePosition (draggedBand) - e.position : juce::Point<float>();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (draggedBand < 0)
            return;
        const auto p = e.position + dragOffset;
        auto& band = bands[(size_t) draggedBand];
        band.frequency = juce::jlimit (minFrequency, maxFrequency, frequencyFor (p.x));
        band.frequency = (float) juce::roundToInt (band.frequency);
        band.gain = juce::jlimit (-maxGainDb, maxGainDb, std::round (gainFor (p.y) * 10.0f) / 10.0f);
        repaint();
        if (onBandChanged)
            onBandChanged (draggedBand, band);
    }

    void mouseUp (const juce::MouseEvent&) override { draggedBand = -1; }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        const int b = bandAt (e.position);
        if (b < 0)
            return;
        bands[(size_t) b].gain = 0.0f;
        repaint();
        if (onBandChanged)
            onBandChanged (b, bands[(size_t) b]);
    }

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        // The wheel over a handle (or anywhere, for the selected band) changes the Q
        const int b = bandAt (e.position) >= 0 ? bandAt (e.position) : selectedBand;
        if (b < 0)
            return;
        changeQ (b, std::exp ((wheel.deltaY != 0.0f ? wheel.deltaY : wheel.deltaX) * (wheel.isReversed ? -1.0f : 1.0f) * 1.5f));
    }

    void mouseMagnify (const juce::MouseEvent& e, float scaleFactor) override
    {
        const int b = bandAt (e.position) >= 0 ? bandAt (e.position) : selectedBand;
        if (b >= 0)
            changeQ (b, scaleFactor);
    }

private:
    void changeQ (int b, float factor)
    {
        auto& band = bands[(size_t) b];
        band.q = juce::jlimit (0.1f, 10.0f, std::round (band.q * factor * 100.0f) / 100.0f);
        repaint();
        if (onBandChanged)
            onBandChanged (b, band);
    }

    float xFor (float frequency) const
    {
        const auto plot = plotArea();
        return plot.getX() + plot.getWidth() * std::log (frequency / minFrequency) / std::log (maxFrequency / minFrequency);
    }
    float frequencyFor (float x) const
    {
        const auto plot = plotArea();
        return minFrequency * std::pow (maxFrequency / minFrequency, juce::jlimit (0.0f, 1.0f, (x - plot.getX()) / juce::jmax (1.0f, plot.getWidth())));
    }
    float yFor (float db) const
    {
        const auto plot = plotArea();
        return juce::jmap (juce::jlimit (-maxGainDb - 2.0f, maxGainDb + 2.0f, db), -maxGainDb, maxGainDb, plot.getBottom() - 6.0f, plot.getY() + 6.0f);
    }
    float gainFor (float y) const
    {
        const auto plot = plotArea();
        return juce::jmap (y, plot.getBottom() - 6.0f, plot.getY() + 6.0f, -maxGainDb, maxGainDb);
    }
    juce::Point<float> handlePosition (int b) const
    {
        const auto& band = bands[(size_t) b];
        return { xFor (band.frequency), yFor (band.gain) };
    }
    int bandAt (juce::Point<float> position) const
    {
        int best = -1;
        float bestDistance = handleSize;
        for (int b = 0; b < (int) bands.size(); ++b)
        {
            const float distance = handlePosition (b).getDistanceFrom (position);
            if (distance < bestDistance)
            {
                best = b;
                bestDistance = distance;
            }
        }
        return best;
    }

    static constexpr float handleSize = 15.0f;
    std::array<Band, SourceFx::numEqBands> bands {};
    int selectedBand = 0, draggedBand = -1;
    juce::Point<float> dragOffset;
};


//==============================================================================
class DelayVisualization : public FxVisualization
{
public:
    void setValues (float timeMs, float feedback, float dampingHz, float mix, bool pingPong)
    {
        delayTime = timeMs; feedbackAmount = feedback; damping = dampingHz; mixAmount = mix; pingPongOn = pingPong;
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        drawBackground (g);
        const auto plot = plotArea();
        // Echoes until they are 60 dB down (at most 16), on a time axis that fits them
        int numEchoes = 1;
        while (numEchoes < 16 && std::pow (feedbackAmount, (float) numEchoes) > 0.001f)
            ++numEchoes;
        const float totalMs = delayTime * (float) (numEchoes + 1);
        const float axisY = pingPongOn ? plot.getCentreY() : plot.getBottom();
        const float maxHeight = pingPongOn ? plot.getHeight() * 0.5f : plot.getHeight();
        auto heightFor = [maxHeight] (float gain) { return maxHeight * juce::jlimit (0.0f, 1.0f, 1.0f + juce::Decibels::gainToDecibels (gain, -60.0f) / 60.0f); };
        auto xFor = [plot, totalMs] (float ms) { return plot.getX() + plot.getWidth() * ms / totalMs; };
        const float barWidth = juce::jlimit (2.0f, 8.0f, plot.getWidth() / (float) (numEchoes + 2) * 0.4f);

        g.setColour (SourceColours::control.withAlpha (0.6f));
        g.drawHorizontalLine ((int) axisY, plot.getX(), plot.getRight());
        // The dry signal
        g.setColour (SourceColours::dimText.withAlpha (0.7f));
        g.fillRect (juce::Rectangle<float> (xFor (0.0f), axisY - heightFor (1.0f), barWidth, heightFor (1.0f)));
        // The echoes (each one through the damping filter once more: darker)
        const float brightnessLoss = juce::jlimit (0.0f, 0.15f, 0.15f * (1.0f - damping / 20000.0f));
        for (int k = 1; k <= numEchoes; ++k)
        {
            const float gain = mixAmount * std::pow (feedbackAmount, (float) (k - 1));
            const float h = heightFor (gain);
            const bool right = pingPongOn && k % 2 == 0;
            const float x = xFor (delayTime * (float) k);
            g.setColour (curveColour().withMultipliedBrightness (juce::jmax (0.3f, 1.0f - brightnessLoss * (float) (k - 1))));
            g.fillRect (right ? juce::Rectangle<float> (x, axisY, barWidth, h) : juce::Rectangle<float> (x, axisY - h, barWidth, h));
        }
        drawLabel (g, juce::String (juce::roundToInt (delayTime)) + " ms", plot, juce::Justification::topRight);
        if (pingPongOn)
        {
            drawLabel (g, "L", plot, juce::Justification::topLeft);
            drawLabel (g, "R", plot, juce::Justification::bottomLeft);
        }
    }

private:
    float delayTime = 350.0f, feedbackAmount = 0.4f, damping = 6000.0f, mixAmount = 0.35f;
    bool pingPongOn = false;
};


//==============================================================================
class ReverbVisualization : public FxVisualization
{
public:
    ReverbVisualization()
    {
        juce::Random random (1234);
        for (auto& v : noise)
            v = 0.55f + 0.45f * random.nextFloat();
    }

    void setValues (float roomSize, float damping, float width, bool freeze, float wet, float dry)
    {
        room = roomSize; dampingAmount = damping; widthAmount = width; freezeOn = freeze; wetLevel = wet; dryLevel = dry;
        repaint();
    }

    /** Estimated decay time (seconds to fall 60 dB) of juce::Reverb for a room size: its comb filters (about 31 ms long)
        feed back 0.7 + 0.28 * room size of their output. */
    static float decaySeconds (float roomSize)
    {
        const float feedback = 0.7f + 0.28f * juce::jlimit (0.0f, 1.0f, roomSize);
        return 0.031f * 60.0f / (-20.0f * std::log10 (feedback));
    }

    void paint (juce::Graphics& g) override
    {
        drawBackground (g);
        const auto plot = plotArea();
        const float decay = decaySeconds (room);
        const float axisSeconds = freezeOn ? 4.0f : juce::jlimit (0.5f, 12.0f, decay * 1.2f);
        const float axisY = plot.getCentreY();
        const float maxHeight = plot.getHeight() * 0.5f;
        auto envelopeAt = [&] (float seconds, float decayTime)
        {
            const float db = freezeOn ? 0.0f : -60.0f * seconds / decayTime;
            return juce::jlimit (0.0f, 1.0f, 1.0f + db / 60.0f);
        };
        // The tail: the full band, and the high frequencies (which decay faster with damping) brighter on top
        const int numBars = (int) noise.size();
        const float barWidth = plot.getWidth() / (float) numBars;
        for (int i = 0; i < numBars; ++i)
        {
            const float t = axisSeconds * ((float) i + 0.5f) / (float) numBars;
            const float x = plot.getX() + barWidth * (float) i;
            const float level = wetLevel * envelopeAt (t, decay) * noise[(size_t) i];
            const float bright = wetLevel * envelopeAt (t, decay * (1.0f - 0.8f * dampingAmount)) * noise[(size_t) i];
            // Width: the two channels differ more (drawn up and down from the axis)
            const float up = level * maxHeight, down = level * maxHeight * (1.0f - 0.5f * widthAmount * (noise[(size_t) (numBars - 1 - i)] - 0.55f) / 0.45f);
            g.setColour (curveColour().withAlpha (0.45f));
            g.fillRect (juce::Rectangle<float> (x, axisY - up, juce::jmax (1.0f, barWidth - 1.0f), up + down));
            g.setColour (curveColour());
            g.fillRect (juce::Rectangle<float> (x, axisY - bright * maxHeight, juce::jmax (1.0f, barWidth - 1.0f), bright * maxHeight * 2.0f));
        }
        // The dry signal at the start
        g.setColour (SourceColours::dimText.withAlpha (0.7f));
        g.fillRect (juce::Rectangle<float> (plot.getX(), axisY - dryLevel * maxHeight, 3.0f, dryLevel * maxHeight * 2.0f));
        drawLabel (g, freezeOn ? juce::String ("Freeze") : juce::String (decay, 1) + " s", plot, juce::Justification::topRight);
    }

private:
    std::array<float, 64> noise {};
    float room = 0.5f, dampingAmount = 0.5f, widthAmount = 1.0f, wetLevel = 0.0f, dryLevel = 1.0f;
    bool freezeOn = false;
};


//==============================================================================
class CompressorVisualization : public FxVisualization
{
public:
    void setValues (float thresholdDb, float ratioValue, float makeupDb)
    {
        threshold = thresholdDb; ratio = ratioValue; makeup = makeupDb;
        repaint();
    }
    /** RMS level (dBFS) at the input of the compressor (below -60: none). */
    void setInputLevel (float db)
    {
        if (std::abs (db - inputLevel) > 0.2f)
        {
            inputLevel = db;
            repaint();
        }
    }

    static float outputDb (float inputDb, float thresholdDb, float ratioValue, float makeupDb)
    {
        const float compressed = inputDb > thresholdDb ? thresholdDb + (inputDb - thresholdDb) / ratioValue : inputDb;
        return compressed + makeupDb;
    }

    void paint (juce::Graphics& g) override
    {
        drawBackground (g);
        const auto plot = plotArea();
        constexpr float minDb = -60.0f;
        auto toPoint = [plot] (float in, float out)
        {
            return juce::Point<float> (juce::jmap (in, minDb, 0.0f, plot.getX(), plot.getRight()),
                                       juce::jmap (juce::jlimit (minDb, 6.0f, out), minDb, 0.0f, plot.getBottom(), plot.getY()));
        };
        g.setColour (SourceColours::control.withAlpha (0.6f));
        const float dashes[] = { 3.0f, 3.0f };
        g.drawDashedLine ({ toPoint (minDb, minDb), toPoint (0.0f, 0.0f) }, dashes, 2);  // Unchanged level
        g.drawVerticalLine ((int) toPoint (threshold, 0.0f).x, plot.getY(), plot.getBottom());
        juce::Path curve;
        for (int i = 0; i <= 60; ++i)
        {
            const float in = minDb + (float) i;
            const auto p = toPoint (in, outputDb (in, threshold, ratio, makeup));
            i == 0 ? curve.startNewSubPath (p) : curve.lineTo (p);
        }
        g.setColour (curveColour());
        g.strokePath (curve, juce::PathStrokeType (2.0f));
        if (effectOn && inputLevel > minDb)
        {
            g.setColour (SourceColours::text);
            g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre (toPoint (juce::jmin (0.0f, inputLevel),
                                                                                     outputDb (juce::jmin (0.0f, inputLevel), threshold, ratio, makeup))));
        }
        drawLabel (g, juce::String (threshold, 1) + " dB, " + juce::String (ratio, 1) + ":1", plot, juce::Justification::topLeft);
        drawLabel (g, "in", plot, juce::Justification::bottomRight);
    }

private:
    float threshold = -18.0f, ratio = 4.0f, makeup = 0.0f, inputLevel = -100.0f;
};
