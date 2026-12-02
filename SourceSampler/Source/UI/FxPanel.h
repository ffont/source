/*
  ==============================================================================

    FxPanel.h

    "FX" tab of the native UI: one card per effect (built from the effects
    parameters table, see SourceFxChain.h) plus the reverb card. Each card has
    a visualization of the effect (FxVisualizations.h) above its controls; the
    cards fill the height of the panel. The EQ card shows the controls of the
    selected band (band buttons, or a click on a handle of its graph).

  ==============================================================================
*/

#pragma once

#include <JuceHeader.h>
#include "SourceLookAndFeel.h"
#include "SourceFxChain.h"
#include "FxVisualizations.h"


class FxPanel : public juce::Component
{
public:
    explicit FxPanel (SourceActionSender actionSender);

    /** Updates the controls from the preset state (message thread). */
    void updateFromState (const juce::ValueTree& presetState);
    /** Live values for the meters and visualizations (call it periodically): levels (dBFS) at the input of the
        effects and of the compressor, the compressor's gain reduction (dB, <= 0), the tempo and the time since the
        last call. */
    void updateLive (float inputLevelDb, float compressorInputLevelDb, float gainReductionDb, double bpm, double elapsedSeconds);
    void resized() override;
    /** Called with the name of a parameter edited by the user (its preset property, e.g. to map it to a macro). */
    std::function<void (const juce::String&)> onParameterEdited;

private:
    struct Control
    {
        int paramIndex = -1;
        juce::Label label;
        TouchSafeSlider slider;
        juce::ToggleButton toggle;
        // Rates/times that can be synced to the tempo: the slider is replaced by a divisions combo when synced
        int syncParamIndex = -1, divisionParamIndex = -1;
        juce::TextButton syncButton { "Sync" };
        juce::ComboBox divisionCombo;
        void updateSyncVisibility();
    };
    struct EffectCard
    {
        juce::String name;
        std::unique_ptr<CardComponent> card;
        juce::ToggleButton enabledToggle;
        int enabledParamIndex = -1;
        juce::OwnedArray<Control> controls;
        std::unique_ptr<FxVisualization> visualization;
    };
    struct ReverbControl
    {
        juce::Identifier id;
        juce::Label label;
        TouchSafeSlider slider;
    };

    /** Gain reduction of the compressor: a bar growing from the right (0 dB) to the left (-maxDb), dropping instantly and
        recovering smoothly, and the value. */
    struct GainReductionMeter : public juce::Component, public juce::SettableTooltipClient
    {
        GainReductionMeter() { setTooltip ("Gain reduction applied by the compressor"); }
        void setValue (float db)
        {
            const float target = juce::jlimit (-maxDb, 0.0f, db);
            const float newValue = target < shown ? target : shown + (target - shown) * 0.2f;  // Fast attack, smooth release
            if (std::abs (newValue - shown) > 0.01f || (newValue == 0.0f) != (shown == 0.0f))
            {
                shown = std::abs (newValue) < 0.05f ? 0.0f : newValue;
                repaint();
            }
        }
        void paint (juce::Graphics& g) override
        {
            auto b = getLocalBounds().toFloat();
            auto text = b.removeFromRight (64.0f);
            auto bar = b.withSizeKeepingCentre (b.getWidth(), 8.0f);
            g.setColour (SourceColours::control);
            g.fillRoundedRectangle (bar, 3.0f);
            g.setColour (SourceColours::warning);
            // From the right (0 dB) to the left, as gain reduction meters usually do
            const float width = bar.getWidth() * (-shown / maxDb);
            g.fillRoundedRectangle (bar.withTrimmedLeft (bar.getWidth() - width), 3.0f);
            g.setColour (SourceColours::dimText);
            g.setFont (juce::Font (juce::FontOptions (12.0f)));
            g.drawText (shown == 0.0f ? juce::String ("0.0 dB") : juce::String (shown, 1) + " dB", text, juce::Justification::centredRight);
        }
        static constexpr float maxDb = 24.0f;
        float shown = 0.0f;
    };

    void sendParameter (int paramIndex, float value);
    void sendReverbParameters();
    void layoutCard (EffectCard& effect);
    EffectCard* findEffect (const juce::String& name) const;
    /** Values of the effects (from the last preset state) for the visualizations. */
    float valueOf (SourceFx::Param p) const { return currentValues[(size_t) p]; }
    float getChorusRateHz() const;
    float getDelayTimeMs() const;
    void updateVisualizations();
    void selectEqBand (int band);
    bool isEqBandControl (const Control& control, int band) const;

    SourceActionSender actions;
    juce::OwnedArray<EffectCard> effects;
    CardComponent reverbCard { "Reverb" };
    juce::ToggleButton reverbEnabledToggle { "On" };
    std::array<ReverbControl, 6> reverbControls;
    juce::Label gainReductionLabel { {}, "Reduction" };
    GainReductionMeter gainReductionMeter;
    ReverbVisualization reverbVisualization;
    std::array<juce::TextButton, SourceFx::numEqBands> eqBandButtons;
    int selectedEqBand = 1;
    std::array<float, SourceFx::numParams> currentValues {};
    std::array<float, 6> reverbValues { 0.5f, 0.5f, 1.0f, 0.0f, 0.0f, 1.0f };  // Room size, damping, width, freeze, wet, dry
    double currentBpm = 120.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FxPanel)
};
