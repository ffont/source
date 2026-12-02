/*
  ==============================================================================

    SoundEditorComponent.h

    Editor for the selected sound (or for all sounds): waveform with start/end/
    loop markers and playheads, all sound parameters, root note and MIDI CC
    mappings.

  ==============================================================================
*/

#pragma once

#include "ModulationTargets.h"

#include <JuceHeader.h>
#include "SourceLookAndFeel.h"
#include "CCLicenseIcons.h"
#include "SoundDetails.h"
#include "SoundGraphs.h"
#include "SourceParameters.h"
#include <deque>
#include <map>


class SourceSampler;


/** Waveform of a sound with start/end/loop markers, slice markers and playhead positions. It can be zoomed (mouse
    wheel or trackpad scroll and pinch, two-finger pinch on touch screens; double-click resets the zoom) and moved when
    zoomed (dragging, horizontal scroll). Editable slice markers can be dragged by their handle (and removed with a
    double-click on the handle). */
class WaveformComponent : public juce::Component,
                          public juce::SettableTooltipClient
{
public:
    /** Computes the min/max peaks of the given audio (call from the message thread). */
    void setAudio (const juce::AudioBuffer<float>* audio, double sampleRate);
    bool hasAudio() const { return ! peaks.empty(); }
    double getDuration() const { return duration; }

    void setMarkers (float start, float end, float loopStart, float loopEnd, bool showLoop);
    void setPlayheads (std::vector<float> positions);
    /** Colour of the waveform (the colour of the sound). */
    void setWaveformColour (juce::Colour colour) { if (colour != waveformColour) { waveformColour = colour; repaint(); } }
    void setMessage (const juce::String& message) { messageText = message; repaint(); }
    /** Tempo of the beat lines drawn behind the waveform (anchored at the start marker; 0 hides them). */
    void setBpm (double newBpm) { if (newBpm != bpm) { bpm = newBpm; repaint(); } }
    /** Slice markers (positions 0..1). Editable ones can be dragged; inactive ones are drawn faded. */
    void setSlices (std::vector<float> positions, bool editable, bool active);
    /** Called when the user moves or removes editable slice markers (positions 0..1, sorted). */
    std::function<void (const std::vector<float>&)> onSlicesChanged;
    /** Called when the user drags the start/end or loop start/end markers (the name of the parameter and its new value, 0..1). */
    std::function<void (const juce::String& parameterName, float value)> onMarkerChanged;
    /** Part of the sound (0..1) shown. */
    juce::Range<float> getVisibleRange() const { return { viewStart, viewEnd }; }
    void resetZoom();

    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;
    void mouseDoubleClick (const juce::MouseEvent& e) override;
    void mouseMove (const juce::MouseEvent& e) override;
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    void mouseMagnify (const juce::MouseEvent& e, float scaleFactor) override;

private:
    float xForPosition (float position) const;
    float positionForX (float x) const;
    void setView (float start, float end);
    void zoomAround (float factor, float anchorX);  // factor > 1 zooms in
    int findSliceAt (juce::Point<float> point) const;  // Index of the editable slice marker at the point, or -1
    enum class Marker { none, start, end, loopStart, loopEnd };
    Marker findMarkerAt (juce::Point<float> point) const;  // Start/end (top handles) or loop (bottom handles) marker at the point
    float getMarkerPosition (Marker marker) const;
    void setMarkerPosition (Marker marker, float position);  // Keeps start < end and loop start < loop end, notifies onMarkerChanged
    static constexpr float handleSize = 16.0f;

    static constexpr int numPeakBins = 65536;
    std::vector<std::pair<float, float>> peaks;  // Computed once (the audio is not referenced afterwards)
    double duration = 0.0;
    double bpm = 0.0;
    float startPos = 0.0f, endPos = 1.0f, loopStartPos = 0.0f, loopEndPos = 1.0f;
    bool loopVisible = false;
    juce::Colour waveformColour = SourceColours::accent;
    std::vector<float> playheads;
    juce::String messageText;
    std::vector<float> slices;
    bool slicesEditable = false, slicesActive = false;
    float viewStart = 0.0f, viewEnd = 1.0f;

    // Gestures
    std::map<int, juce::Point<float>> touches;  // Position of each finger/mouse (by input source index)
    int draggedSlice = -1;
    Marker draggedMarker = Marker::none;
    bool pinching = false;
    float pinchStartDistance = 1.0f, pinchAnchorPosition = 0.0f;
    juce::Range<float> gestureStartView;
    float panStartX = 0.0f;
};


/** One parameter control: label + slider (or combo box for enumerations, or toggle for booleans). */
class ParameterControl : public juce::Component
{
public:
    ParameterControl (const SoundParameterInfo& info, std::function<void (const SoundParameterInfo&, float)> onChange);

    void setValue (float value);  // Does not trigger onChange
    const SoundParameterInfo& getInfo() const { return info; }
    bool isBeingEdited() const;
    /** Knobs are laid out in rows (consecutive knobs of a group share a row). */
    bool isKnob() const { return knob; }
    /** The label only takes the width of its text (for controls outside the parameter columns). */
    void setCompactLabel (bool shouldBeCompact) { compactLabel = shouldBeCompact; resized(); }
    static bool isKnobParameter (const juce::String& name);
    void setAccentColour (juce::Colour colour);
    /** Values that modulators give the parameter (one per voice), shown as dots on the knob or slider (if any). */
    void setModulationDots (std::vector<TouchSafeSlider::ModulationDot> dots);
    static bool isEnvelopeTimeParameter (const juce::String& name);
    static bool isPositionParameter (const juce::String& name);  // Start, end, loop start and loop end

    void resized() override;

private:
    const SoundParameterInfo& info;
    std::function<void (const SoundParameterInfo&, float)> onChange;
    juce::Label label;
    std::unique_ptr<TouchSafeSlider> slider;
    std::unique_ptr<juce::ComboBox> comboBox;
    std::unique_ptr<juce::ToggleButton> toggle;
    bool knob = false, compactLabel = false;
};


/** Small oscilloscope that shows the output of a modulator over the last seconds, one trace per voice. */
class ModulatorScope : public juce::Component,
                       public juce::SettableTooltipClient
{
public:
    void setRange (float newMinRange, float newMaxRange);
    /** Vertical scale (default -1..1, the offsets of modulators; mappings use 0..1, normalised parameter values). */
    void setVerticalRange (float bottom, float top) { verticalBottom = bottom; verticalTop = top; repaint(); }
    /** Text of the labels of the top and bottom of the vertical range (e.g. in the units of the target parameter). */
    std::function<juce::String (float)> labelFormatter;
    /** Text drawn in the scope (e.g. what the row does, or a warning). */
    void setMessage (const juce::String& text, bool isWarning);
    /** Text drawn in the top right corner (e.g. the values the min and max give, for octave scale targets). */
    void setCornerText (const juce::String& text) { if (text != cornerText) { cornerText = text; repaint(); } }
    /** Adds the newest values of a voice (spaced 1 / rate seconds, the last one at time now). A change of noteCounter
        starts a new segment of the voice's trace. */
    void addValues (int voiceIndex, uint32_t noteCounter, const std::vector<float>& values, double rate, double now);
    /** Drops the points that are out of the window and repaints. */
    void advanceTime (double now);
    void paint (juce::Graphics& g) override;

    static juce::Colour getVoiceColour (int voiceIndex);
    static constexpr double windowSeconds = 2.0;

private:
    struct Trace
    {
        uint32_t noteCounter = 0;
        std::deque<std::pair<double, float>> points;  // (time, value), NaN values break the line
    };
    std::map<int, Trace> traces;
    float minRange = 0.0f, maxRange = 0.0f;
    float verticalBottom = -1.0f, verticalTop = 1.0f;
    juce::String message, cornerText;
    bool messageIsWarning = false;
    double currentTime = 0.0;
};


/** Bar plot of the values of a steps modulator: drag on it to draw the values. */
class StepsEditor : public juce::Component,
                    public juce::SettableTooltipClient
{
public:
    /** Sets the values and number of steps shown (not while the user is dragging). */
    void setValues (const SourceHelpers::StepValues& newValues, int newNumSteps);
    const SourceHelpers::StepValues& getValues() const { return values; }
    bool isDragging() const { return dragging; }
    /** Called while dragging, when the values change. */
    std::function<void()> onChange;

    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;

private:
    juce::Rectangle<float> getPlotArea() const { return getLocalBounds().toFloat().reduced (2.0f, 3.0f); }
    void setValueAt (juce::Point<float> position);
    /** Back to the values before the drag (another finger touched the screen). */
    void cancelDrag();
    SourceHelpers::StepValues values = SourceHelpers::getDefaultStepValues(), valuesBeforeDrag;
    bool dragCancelled = false;
    int dragSource = -1;
    int numSteps = SourceDefaults::numSteps;
    bool dragging = false;
    int lastIndex = -1;
    float lastValue = 0.0f;
};


/** Editor of the modulators of a sound (internal LFO/ADSR signals that modulate a parameter, per voice), each with an
    oscilloscope showing its output for the voices playing the sound. */
class ModulatorsComponent : public juce::Component
{
public:
    explicit ModulatorsComponent (SourceActionSender actionSender);

    /** Shows the modulators of the sound and, in their own section below, its MIDI CC mappings (in the order they
        were added). */
    void updateFromState (const juce::String& soundUUID, const juce::ValueTree& soundState, bool mpeEnabled);
    /** Reads the new modulator values of the voices playing the sound (call it periodically). */
    void updateScopes (SourceSampler& sampler);
    /** Height needed at the given width (narrow rows show their oscilloscope below the controls). */
    int getIdealHeight (int width);
    /** A modulator setting was edited by the user (its target name, see ModulationTargets.h), e.g. for macro learn. */
    std::function<void (const juce::String& targetName)> onTargetEdited;
    /** Calls the function with the slider of each setting of the modulators that can be a target. */
    void forEachSettingSlider (const std::function<void (const juce::String& modulatorUUID, ModulationTargets::Setting, TouchSafeSlider&)>& function);
    /** The display name of a target (sound parameter, or "2 · LFO rate" for a setting of a modulator of the sound). */
    static juce::String getTargetDisplayName (const juce::String& targetName, const juce::ValueTree& soundState);
    /** "2 · LFO": the number of a modulator in the sound (1-based) and its type. */
    static juce::String getModulatorName (int index, SourceHelpers::ModulatorType type);
    void resized() override;
    void paint (juce::Graphics& g) override;

private:
    struct LabelledSlider : public juce::Component
    {
        explicit LabelledSlider (const juce::String& name);
        /** Shows the slider as a knob (name above, value below). */
        void setKnob();
        void resized() override;
        juce::Label label;
        TouchSafeSlider slider;
        bool knob = false;
    };

    struct LabelledCombo : public juce::Component
    {
        explicit LabelledCombo (const juce::String& name);
        void resized() override;
        juce::Label label;
        juce::ComboBox combo;
    };

    /** A row of the list: a modulator, an MPE mapping or a MIDI CC mapping. */
    struct Row : public juce::Component
    {
        juce::Identifier kind;  // SourceIDs::MODULATOR or MIDI_CC_MAPPING
        juce::String uuid;
        juce::Label typeLabel;
        juce::ComboBox target;
        juce::StringArray parameterNames;  // Target choices (the combo shows their display names)
        juce::StringArray targetDisplayNames;
        LabelledSlider minRange { "Min" }, maxRange { "Max" };
        IconButton removeButton { "Remove", IconButton::Icon::remove };
        /** The target choices: the sound's parameters, then settings of modulators (if any). Keeps the selection. */
        void setTargets (const juce::StringArray& names, const juce::StringArray& displayNames, int numSoundParameters);
        /** The selected target (empty if none) and selecting one by name (none if it isn't a choice). */
        juce::String getTargetName() const;
        void setTargetName (const juce::String& name);
        ModulationTargets::Target getTarget() const { return ModulationTargets::parse (getTargetName()); }
        /** Min and max are stored normalised (offsets of -1..1 of the target's range for modulators, 0..1 values for
            mappings) and shown and typed in the units of the target parameter. */
        void setUpRangeText (bool offsets);
        /** Updates the text of min and max (after the target changes). */
        void updateRangeText();
        /** Height of the controls part (the oscilloscope/graph is on the right, or below it in narrow rows). */
        virtual int getControlsHeight() const = 0;
        /** Extra height of the controls in narrow rows (where some controls go to an extra line). */
        virtual int getExtraStackedControlsHeight() const { return 0; }
        int getPreferredHeight (int width) const
        {
            return getControlsHeight() + (isStackedAt (width) ? getExtraStackedControlsHeight() + stackedScopeHeight + 6 : 0);
        }
        static bool isStackedAt (int width) { return width < stackBelowWidth; }
        /** The area of the oscilloscope/graph, removed from the bounds of the controls. */
        juce::Rectangle<int> removeScopeArea (juce::Rectangle<int>& bounds) const
        {
            if (isStackedAt (getWidth()))
            {
                auto area = bounds.removeFromBottom (stackedScopeHeight);
                bounds.removeFromBottom (6);
                return area;
            }
            auto area = bounds.removeFromRight (juce::jlimit (140, 260, bounds.getWidth() / 3));
            bounds.removeFromRight (8);
            return area;
        }
        static constexpr int stackBelowWidth = 560, stackedScopeHeight = 72;
        virtual bool isBeingEdited() const = 0;
        void paint (juce::Graphics& g) override;
        static constexpr int typeLabelWidth = 72;
        virtual int getTypeLabelWidth() const { return typeLabelWidth; }
    };

    struct ModulatorRow : public Row
    {
        ModulatorRow (ModulatorsComponent& owner, SourceHelpers::ModulatorType type);
        void updateSyncVisibility();
        /** Pressure, velocity, slide and glide: their signal comes from the notes (only target, min and max). */
        bool isSourceType() const { return SourceHelpers::isNoteSignalModulatorType (type); }
        int getTypeLabelWidth() const override { return SourceHelpers::isMpeOnlyModulatorType (type) ? 136 : 92; }  // "2 · LFO"
        int getControlsHeight() const override
        {
            if (type == SourceHelpers::ModulatorType::steps) return 150;
            if (type == SourceHelpers::ModulatorType::adsr)  return 136;  // Two lines and a row of knobs
            return isSourceType() ? 62 : 92;
        }
        void resized() override;
        bool isBeingEdited() const override;
        /** The slider of a setting (nullptr if the modulator doesn't have it). */
        TouchSafeSlider* getSettingSlider (ModulationTargets::Setting setting);
        SourceHelpers::ModulatorType type;
        juce::ComboBox waveform;
        LabelledSlider rate { "Rate" }, lfoAttack { "Attack" };
        LabelledCombo rateDivision { "Rate" }, attackDivision { "Attack" };
        juce::TextButton syncButton { "Sync" };
        juce::ToggleButton freeRunningButton { "Free" };  // LFOs: one LFO for all the voices of the sound
        LabelledSlider numSteps { "Steps" }, stepsRate { "Rate" };
        LabelledCombo stepsLength { "Cycle" };
        StepsEditor stepsEditor;
        LabelledSlider attack { "A" }, decay { "D" }, sustain { "S" }, release { "R" };
        ModulatorScope scope;
        EnvelopeGraphComponent envelopeGraph;  // ADSR modulators show their envelope instead of the oscilloscope
    };

    /** MIDI CC mapping (CC -> the sound's parameter value, for all notes, saved in the preset). Min and max are
        normalised parameter values (shown in the parameter's units). */
    struct MappingRow : public Row
    {
        explicit MappingRow (ModulatorsComponent& owner);
        int getControlsHeight() const override { return 62; }
        bool isBeingEdited() const override;
        void resized() override;
        LabelledSlider ccNumber { "CC" };  // The CC number (0-127) or the macro number (1-12)
        juce::ComboBox source;               // MIDI CC or macro
        ModulatorScope scope;
        bool isMacro() const { return source.getSelectedId() == 2; }
        /** The "CC number" of the mapping (macros: from MACRO_CC_NUMBER_OFFSET). */
        int getMappingNumber() const { return isMacro() ? MACRO_CC_NUMBER_OFFSET + (int) ccNumber.slider.getValue() - 1 : (int) ccNumber.slider.getValue(); }
        void setSource (bool macro);
    };

    void addModulator (SourceHelpers::ModulatorType type);
    void addMapping (bool macro = false);
    void sendModulator (ModulatorRow& row);
    void sendMapping (MappingRow& row);
    void updateModulatorRow (ModulatorRow& row, const juce::ValueTree& state, const juce::ValueTree& soundState, bool mpeEnabled);
    void updateMappingRow (MappingRow& row, const juce::ValueTree& state);
    /** Updates the target choices of the rows (the settings of the other modulators) and the modulators' numbers. */
    void updateTargets();
    /** The buttons that add modulators (the MIDI CC section has its own). */
    std::vector<juce::TextButton*> getAddButtons()
    {
        return { &addLfoButton, &addAdsrButton, &addStepsButton, &addPressureButton, &addVelocityButton, &addModWheelButton,
                 &addSlideButton, &addGlideButton };
    }
    /** Height of the modulators section (header, rows and add buttons) at the given width. */
    int getModulatorsSectionHeight (int width);
    SourceActionSender actions;
    juce::String currentSoundUUID;
    juce::OwnedArray<Row> rows;
    std::vector<ModulatorRow*> modulatorRows;  // In the order of the modulators (the index used by the voices' history)
    std::vector<MappingRow*> ccRows;  // In the order of the MIDI CC mappings (shown in their own section, below)
    juce::TextButton addLfoButton { "Add LFO" }, addAdsrButton { "Add ADSR" }, addStepsButton { "Add steps" };
    juce::TextButton addPressureButton { "Add pressure" }, addVelocityButton { "Add velocity" }, addModWheelButton { "Add mod wheel" };
    juce::TextButton addSlideButton { "Add slide (MPE only)" }, addGlideButton { "Add glide (MPE only)" };
    juce::TextButton addCcButton { "Add MIDI CC" }, addMacroButton { "Add macro" };
    int ccSectionY = 0;  // Top of the MIDI CC section (its header)
    std::map<int, uint32_t> lastReadCounts;  // Per voice
};


class SoundEditorComponent : public juce::Component
{
public:
    SoundEditorComponent (SourceSampler& sampler, SourceActionSender actionSender);

    /** Shows the sound with the given UUID, or "All sounds" if the UUID is empty. */
    void setSound (const juce::String& soundUUID);
    const juce::String& getSoundUUID() const { return soundUUID; }

    /** Refreshes all values from the state. */
    void updateFromState();
    /** A parameter changed by the user (sound UUID, empty for all sounds, and parameter name), e.g. to map it to a
        macro in learn mode. */
    std::function<void (const juce::String& soundUUID, const juce::String& parameterName)> onParameterEdited;
    /** The name shown for a sound parameter ("Cutoff" for filterCutoff). */
    /** The name of a target outside the editor's groups ("Filter attack"; "2 · LFO rate" for a setting of a modulator of
        the given sound, see ModulatorsComponent::getTargetDisplayName). */
    static juce::String getParameterDisplayName (const juce::String& parameterName, const juce::ValueTree& soundState = {});
    void setPlayheads (std::vector<float> positions) { waveform.setPlayheads (std::move (positions)); }
    /** Updates the views of the voices playing the sound: the modulators' oscilloscopes and envelopes, the notes in the
        envelope graphs and the spectra in the filter graph (call it periodically). */
    void updateModulatorScopes();

    void paint (juce::Graphics& g) override;
    void resized() override;

    /** Renders the whole parameters panel (including the parts hidden by scrolling). Used for debugging. */
    juce::Image createParametersSnapshot() { return parametersContent.createComponentSnapshot (parametersContent.getLocalBounds()); }

private:
    juce::ValueTree getSoundState() const;
    void parameterChanged (const SoundParameterInfo& info, float value);
    void layoutParameters();
    static constexpr int minColumnWidth = 330;  // Below twice this width, the modulators go below the parameters

    SourceSampler& sampler;
    SourceActionSender actions;
    juce::String soundUUID;
    juce::String loadedWaveformForSampleUUID;

    juce::Label titleLabel;
    DetailsLabel detailsLabel;
    WaveformComponent waveform;
    TouchSafeSlider rootNoteSlider;
    IconButton similarButton { "Replace with a similar sound", IconButton::Icon::similar };
    IconButton originalQualityButton { "Download the sound again in original quality", IconButton::Icon::retry };
    juce::TextButton addSliceButton { "Add slice" }, slicesFromOnsetsButton { "Get slices from waveform" };
    std::vector<float> manualSliceTimes;  // Current manual slices (seconds)
    void sendManualSlices (const std::vector<float>& times);
    juce::Label rootNoteLabel;

    struct Group
    {
        juce::String name;
        std::vector<ParameterControl*> controls;
        std::unique_ptr<juce::Label> header;
        std::map<juce::String, std::pair<juce::Component*, int>> graphsBefore;  // Graph (and its height) shown above a control
    };
    FilterGraphComponent filterGraph;
    EnvelopeGraphComponent amplitudeEnvelopeGraph, filterEnvelopeGraph;
    void updateGraphs (const juce::ValueTree& soundState);
    void setAccentColour (juce::Colour colour);
    juce::Colour accentColour = SourceColours::accent;
    juce::Colour soundColour = SourceColours::accent;  // Colour of the sound shown (its position in the preset)
    void updateLiveGraphs();
    /** Dots on the knobs and sliders of the modulated parameters at the values the modulators give them in each voice. */
    void updateModulationDots();
    /** Zero padding of the spectra in the filter graph (a power of two; 1 = none): the window of
        SpectrumAnalyser::windowSize samples is padded to that many times its size before the FFT, so the curve has
        more points (smoother at low frequencies). */
    static constexpr int spectrumZeroPaddingFactor = 4;
    SpectrumAnalyser spectrumAnalyser { spectrumZeroPaddingFactor };
    std::map<int, std::vector<float>> smoothedSpectra;  // Per voice index (levels fall slowly)
    juce::Component parametersContent;
    juce::Viewport parametersViewport;
    juce::OwnedArray<ParameterControl> parameterControls;
    std::vector<Group> groups;
    ParameterControl* midiChannelControl = nullptr;  // Next to the title
    ParameterControl* xFadeControl = nullptr;        // Below the waveform (in the Playback group for all sounds)
    ModulatorsComponent modulators;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SoundEditorComponent)
};
