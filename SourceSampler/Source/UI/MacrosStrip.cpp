/*
  ==============================================================================

    MacrosStrip.cpp

  ==============================================================================
*/

#include "MacrosStrip.h"
#include "SourceSampler.h"
#include "SourceParameters.h"
#include "ModulationTargets.h"
#include "FxMacroTargets.h"

//==============================================================================
/** The knob of a macro: right-click (touch: long press without moving) shows the macro's mappings. */
class MacroKnob : public TouchSafeSlider
{
public:
    std::function<void()> onShowMappings;
    /** Any press (also a tap that doesn't move it), e.g. to choose the macro to learn. */
    std::function<void()> onPress;

    void mouseDown (const juce::MouseEvent& e) override
    {
        popupShown = false;
        if (e.mods.isPopupMenu())
        {
            rightClick = true;
            if (onShowMappings != nullptr)
                onShowMappings();
            return;
        }
        rightClick = false;
        if (onPress != nullptr)
            onPress();
        if (e.source.isTouch())
            longPress.start (e.source.getIndex(), e.position);
        TouchSafeSlider::mouseDown (e);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (rightClick || popupShown)
            return;
        if (e.getDistanceFromDragStart() > (int) TouchGestures::directionLockDistance)
            longPress.cancel();
        TouchSafeSlider::mouseDrag (e);
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        longPress.cancel();
        if (rightClick)
        {
            rightClick = false;
            return;
        }
        TouchSafeSlider::mouseUp (e);  // Also after a long press: ends the (undecided) touch gesture
    }

private:
    struct LongPress : public juce::Timer
    {
        explicit LongPress (MacroKnob& k) : knob (k) {}
        void start (int source, juce::Point<float>) { sourceIndex = source; startTimer (500); }
        void cancel() { stopTimer(); }
        void timerCallback() override
        {
            stopTimer();
            if (! knob.isMouseButtonDown())
                return;
            knob.popupShown = true;
            if (knob.onShowMappings != nullptr)
                knob.onShowMappings();
        }
        MacroKnob& knob;
        int sourceIndex = -1;
    };
    LongPress longPress { *this };
    bool rightClick = false, popupShown = false;
};

//==============================================================================
/** The mappings of a macro (shown in a call-out box): a row per mapping with the sound's colour and number (or "FX"),
    the parameter, sliders for its min and max and a button to clear it, and "Clear all" at the bottom. Follows the
    state while open. */
class MacrosStrip::MappingsPopup : public juce::Component,
                                   private juce::Timer
{
public:
    MappingsPopup (MacrosStrip& ownerToUse, int macroIndexToUse) : owner (ownerToUse), macroIndex (macroIndexToUse)
    {
        title.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
        title.setColour (juce::Label::textColourId, SourceColours::text);
        addAndMakeVisible (title);
        emptyLabel.setText ("Not mapped. Use \"Learn\" (sound and FX parameters) or \"Add macro\" in the sound editor.", juce::dontSendNotification);
        emptyLabel.setFont (juce::Font (juce::FontOptions (12.0f)));
        emptyLabel.setColour (juce::Label::textColourId, SourceColours::dimText);
        addChildComponent (emptyLabel);
        viewport.setViewedComponent (&rowsContent, false);
        viewport.setScrollBarsShown (true, false);
        viewport.setScrollBarThickness (6);
        addAndMakeVisible (viewport);
        clearAllButton.onClick = [this] { owner.clearAllMappings (macroIndex); refresh(); };
        addAndMakeVisible (clearAllButton);
        refresh();
        startTimerHz (5);
    }

    void refresh()
    {
        const auto mappings = owner.getMacroMappings (macroIndex);
        juce::String signature;
        for (const auto& m : mappings)
            signature << m.mappingUUID << m.parameterName << ";";
        const auto name = owner.sampler.getMacroName (macroIndex);
        const auto titleText = "Macro " + juce::String (macroIndex + 1) + ": " + (name.isNotEmpty() ? name : owner.getAutomaticName (macroIndex));
        if (signature == lastSignature)
        {
            // Same mappings: only their ranges may have changed (not rebuilt, the sliders may be being dragged)
            title.setText (titleText, juce::dontSendNotification);
            for (size_t i = 0; i < mappings.size() && (int) i < rows.size(); ++i)
                rows[(int) i]->setRange (mappings[i]);
            return;
        }
        lastSignature = signature;
        title.setText (titleText, juce::dontSendNotification);
        rows.clear();
        for (const auto& mapping : mappings)
        {
            auto* row = rows.add (new Row (*this, mapping));
            rowsContent.addAndMakeVisible (row);
        }
        emptyLabel.setVisible (mappings.empty());
        clearAllButton.setEnabled (! mappings.empty());
        const int visibleRows = juce::jlimit (1, maxVisibleRows, (int) mappings.size());
        setSize (width, 8 + 22 + 4 + visibleRows * rowHeight + 8 + 24 + 8);
        resized();
    }

    void resized() override
    {
        auto b = getLocalBounds().reduced (8);
        title.setBounds (b.removeFromTop (22));
        b.removeFromTop (4);
        clearAllButton.setBounds (b.removeFromBottom (24).removeFromRight (90));
        b.removeFromBottom (8);
        viewport.setBounds (b);
        emptyLabel.setBounds (b);
        const bool scrolls = rows.size() > maxVisibleRows;
        rowsContent.setSize (b.getWidth() - (scrolls ? 8 : 0), rows.size() * rowHeight);
        for (int i = 0; i < rows.size(); ++i)
            rows[i]->setBounds (0, i * rowHeight, rowsContent.getWidth(), rowHeight);
    }

    static constexpr int width = 480, rowHeight = 30, maxVisibleRows = 10;

private:
    struct Row : public juce::Component
    {
        Row (MappingsPopup& popupToUse, MacroMapping m) : popup (popupToUse), mapping (std::move (m))
        {
            clearButton.onClick = [this]
            {
                popup.owner.clearMapping (mapping);
                // The refresh deletes this row: not from its own button's callback
                juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MappingsPopup> (&popup)]
                {
                    if (safe != nullptr)
                        safe->refresh();
                });
            };
            clearButton.setTooltip ("Remove this mapping");
            addAndMakeVisible (clearButton);
            // Min and max: the values of the parameter when the macro is at 0 and at 1 (in the parameter's units)
            for (auto* slider : { &minSlider, &maxSlider })
            {
                slider->setSliderStyle (juce::Slider::LinearBar);
                slider->setRange (0.0, 1.0, 0.001);
                slider->textFromValueFunction = [this] (double value) { return MacrosStrip::getValueText (mapping, (float) value); };
                slider->onValueChange = [this]
                {
                    mapping.minRange = (float) minSlider.getValue();
                    mapping.maxRange = (float) maxSlider.getValue();
                    popup.owner.setMappingRange (mapping, mapping.minRange, mapping.maxRange);
                };
                addAndMakeVisible (slider);
            }
            minSlider.setTooltip ("Value when the macro is at its minimum");
            maxSlider.setTooltip ("Value when the macro is at its maximum");
            minSlider.setDoubleClickReturnValue (true, 0.0);
            maxSlider.setDoubleClickReturnValue (true, 1.0);
            setRange (mapping);
            minSlider.updateText();
            maxSlider.updateText();
        }
        void setRange (const MacroMapping& m)
        {
            if (minSlider.isMouseButtonDown() || maxSlider.isMouseButtonDown())
                return;
            mapping.minRange = m.minRange;
            mapping.maxRange = m.maxRange;
            minSlider.setValue (m.minRange, juce::dontSendNotification);
            maxSlider.setValue (m.maxRange, juce::dontSendNotification);
        }
        void paint (juce::Graphics& g) override
        {
            auto b = getLocalBounds();
            // The sound: its number on its colour ("FX" for effects parameters)
            const juce::Font badgeFont (juce::FontOptions (10.0f, juce::Font::bold));
            const auto badge = b.removeFromLeft (24).toFloat().withSizeKeepingCentre (22.0f, 14.0f);
            g.setColour (mapping.fx ? SourceColours::accent : SourceColours::voiceColour (mapping.soundIndex));
            g.fillRoundedRectangle (badge, 3.0f);
            g.setColour (juce::Colours::black);
            g.setFont (badgeFont);
            g.drawText (mapping.fx ? juce::String ("FX") : juce::String (mapping.soundIndex + 1), badge, juce::Justification::centred, false);
            b.removeFromLeft (6);
            g.setColour (SourceColours::text);
            g.setFont (juce::Font (juce::FontOptions (12.5f)));
            g.drawFittedText (popup.owner.getParameterName (mapping.parameterName, mapping.soundUUID), b.removeFromLeft (nameWidth),
                              juce::Justification::centredLeft, 1, 0.8f);
            // Arrow between min and max
            g.setColour (SourceColours::dimText);
            g.drawText (juce::String (juce::CharPointer_UTF8 ("\xe2\x86\x92")),
                        juce::Rectangle<int> (minSlider.getRight(), 0, maxSlider.getX() - minSlider.getRight(), getHeight()), juce::Justification::centred);
        }
        void resized() override
        {
            auto b = getLocalBounds();
            clearButton.setBounds (b.removeFromRight (52).reduced (0, 4));
            b.removeFromRight (8);
            b.removeFromLeft (24 + 6 + nameWidth + 4);
            const int sliderWidth = (b.getWidth() - 16) / 2;
            minSlider.setBounds (b.removeFromLeft (sliderWidth).reduced (0, 4));
            maxSlider.setBounds (b.removeFromRight (sliderWidth).reduced (0, 4));
        }
        static constexpr int nameWidth = 140;
        MappingsPopup& popup;
        MacroMapping mapping;
        TouchSafeSlider minSlider, maxSlider;
        juce::TextButton clearButton { "Clear" };
    };

    void timerCallback() override { refresh(); }

    MacrosStrip& owner;
    int macroIndex;
    juce::Label title, emptyLabel;
    juce::Viewport viewport;
    juce::Component rowsContent;
    juce::OwnedArray<Row> rows;
    juce::TextButton clearAllButton { "Clear all" };
    juce::String lastSignature { "-" };
};

//==============================================================================
/** A macro: its knob, number and name. */
class MacrosStrip::MacroCell : public juce::Component
{
public:
    MacroCell (MacrosStrip& ownerToUse, int indexToUse) : owner (ownerToUse), index (indexToUse)
    {
        knob.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        knob.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        knob.setRange (0.0, 1.0, 0.001);
        knob.setDoubleClickReturnValue (true, 0.0);
        knob.setPopupDisplayEnabled (true, true, nullptr);
        knob.onValueChange = [this]
        {
            owner.actions.send (ACTION_SET_MACRO_VALUE, { juce::String (index + 1), juce::String (knob.getValue(), 4) });
        };
        knob.onPress = [this] { if (owner.learnButton.getToggleState()) owner.setLearningMacro (index); };
        knob.onShowMappings = [this] { owner.showMappings (index); };
        addAndMakeVisible (knob);

        nameLabel.setFont (juce::Font (juce::FontOptions (10.5f)));
        nameLabel.setJustificationType (juce::Justification::centred);
        nameLabel.setMinimumHorizontalScale (0.7f);
        nameLabel.setEditable (false, true, false);  // Double-click to rename
        nameLabel.setTooltip ("Double-click to rename (empty: automatic name)");
        nameLabel.onTextChange = [this]
        {
            auto name = nameLabel.getText().trim();
            if (name == owner.getAutomaticName (index))
                name = {};
            owner.actions.send (ACTION_SET_MACRO_NAME, { juce::String (index + 1), SourceActionSender::sanitize (name) });
        };
        addAndMakeVisible (nameLabel);
    }

    void update (float value, const juce::String& name, bool mapped, bool learning, const std::vector<int>& sounds)
    {
        // The colour of the sound it controls (several sounds: the accent colour, and a dot per sound)
        if (sounds != soundIndexes)
        {
            soundIndexes = sounds;
            knob.setColour (juce::Slider::rotarySliderFillColourId, sounds.size() == 1 ? SourceColours::voiceColour (sounds.front()) : SourceColours::accent);
            repaint();
        }
        if (! knob.isMouseButtonDown())
            knob.setValue (value, juce::dontSendNotification);
        if (! nameLabel.isBeingEdited() && nameLabel.getText() != name)
            nameLabel.setText (name, juce::dontSendNotification);
        nameLabel.setColour (juce::Label::textColourId, mapped ? SourceColours::text : SourceColours::dimText);
        knob.setAlpha (mapped ? 1.0f : 0.55f);
        if (learning != isLearning)
        {
            isLearning = learning;
            repaint();
        }
        knob.setTooltip ("Macro " + juce::String (index + 1) + (mapped ? ": " + name : juce::String (" (not mapped)")));
    }

    void paint (juce::Graphics& g) override
    {
        if (isLearning)
        {
            g.setColour (SourceColours::accent.withAlpha (0.18f));  // Green: not a sound's colour
            g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 4.0f);
            g.setColour (SourceColours::accent);
            g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 4.0f, 1.5f);
        }
        // The number of the macro, small at the top left
        g.setColour (SourceColours::dimText);
        g.setFont (juce::Font (juce::FontOptions (9.5f)));
        g.drawText (juce::String (index + 1), getLocalBounds().reduced (4, 2).removeFromTop (11), juce::Justification::topLeft);

        // The sounds it controls: a dot per sound (in its colour) at the top right
        auto top = getLocalBounds().reduced (4, 3).removeFromTop (12).toFloat();
        if (! soundIndexes.empty())
        {
            // A dot per sound, piled down the right side (as many as fit above the name), then "+N" for the others
            const float dot = 5.0f, dotStep = dot + 1.5f;
            const float x = top.getRight() - dot * 0.5f;
            const float firstY = top.getCentreY();
            const float bottom = (float) getHeight() - 19.0f;  // Above the name
            const int numSounds = (int) soundIndexes.size();
            int maxDots = (int) ((bottom - firstY + dot * 0.5f) / dotStep) + 1;
            if (numSounds > maxDots)
                maxDots = juce::jmax (0, maxDots - 2);  // Room for "+N"
            for (int i = 0; i < juce::jmin (maxDots, numSounds); ++i)
            {
                g.setColour (SourceColours::voiceColour (soundIndexes[(size_t) i]));
                g.fillEllipse (juce::Rectangle<float> (dot, dot).withCentre ({ x, firstY + dotStep * (float) i }));
            }
            if (numSounds > maxDots)
            {
                g.setColour (SourceColours::dimText);
                g.setFont (juce::Font (juce::FontOptions (9.0f)));
                const auto text = "+" + juce::String (numSounds - maxDots);
                const float textWidth = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), text) + 2.0f;
                g.drawText (text, juce::Rectangle<float> (top.getRight() - textWidth, firstY + dotStep * (float) maxDots - dot * 0.5f, textWidth, 11.0f),
                            juce::Justification::centredRight, false);
            }
        }
    }

    void resized() override
    {
        auto b = getLocalBounds().reduced (2, 2);
        nameLabel.setBounds (b.removeFromBottom (15));
        knob.setBounds (b.withSizeKeepingCentre (juce::jmin (b.getWidth(), b.getHeight() + 6), b.getHeight()));
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
            owner.showMappings (index);
        else if (owner.learnButton.getToggleState())
            owner.setLearningMacro (index);
    }

private:
    MacrosStrip& owner;
    int index;
    MacroKnob knob;
    juce::Label nameLabel;
    bool isLearning = false;
    std::vector<int> soundIndexes;
};

//==============================================================================

MacrosStrip::MacrosStrip (SourceSampler& samplerToUse, SourceActionSender actionSender)
    : sampler (samplerToUse), actions (std::move (actionSender))
{
    for (int i = 0; i < NUM_MACROS; ++i)
        addAndMakeVisible (cells.add (new MacroCell (*this, i)));
    learnButton.setClickingTogglesState (true);
    learnButton.setTooltip ("Map parameters to a macro: choose a macro, then move parameters of the sound (or of all the sounds) or of the effects");
    learnButton.setColour (juce::TextButton::buttonOnColourId, SourceColours::accent.darker (0.2f));
    learnButton.onClick = [this]
    {
        learntMappings.clear();
        update();
    };
    addAndMakeVisible (learnButton);
    hintLabel.setFont (juce::Font (juce::FontOptions (10.0f)));
    hintLabel.setColour (juce::Label::textColourId, SourceColours::accent);
    hintLabel.setJustificationType (juce::Justification::topLeft);
    hintLabel.setBorderSize ({});
    hintLabel.setMinimumHorizontalScale (0.85f);
    addAndMakeVisible (hintLabel);
    update();
}

MacrosStrip::~MacrosStrip() = default;

MacrosStrip::MacroInfo MacrosStrip::getMacroInfo (int macroIndex) const
{
    // The parameter it is mapped to and in how many sounds ("Cutoff (3)"), or the number of parameters it sets
    // (counting each sound's: cutoff in two sounds and the pan of one are "3 parameters")
    MacroInfo info;
    std::set<juce::String> parameters;
    juce::String firstSoundUUID;  // Of the first mapping (names of modulator settings depend on the sound)
    int numMappedParameters = 0;
    int soundIndex = 0;
    for (const auto& sound : sampler.state.getChildWithName (SourceIDs::PRESET))
    {
        if (! sound.hasType (SourceIDs::SOUND))
            continue;
        std::set<juce::String> soundParameters;
        for (const auto& mapping : sound)
            if (mapping.hasType (SourceIDs::MIDI_CC_MAPPING) && (int) mapping.getProperty (SourceIDs::ccNumber, -1) == MACRO_CC_NUMBER_OFFSET + macroIndex)
                soundParameters.insert (mapping.getProperty (SourceIDs::parameterName).toString());
        parameters.insert (soundParameters.begin(), soundParameters.end());
        if (firstSoundUUID.isEmpty() && ! soundParameters.empty())
            firstSoundUUID = sound.getProperty (SourceIDs::uuid).toString();
        numMappedParameters += (int) soundParameters.size();
        if (! soundParameters.empty())
            info.soundIndexes.push_back (soundIndex);
        soundIndex += 1;
    }
    // Effects parameters (FX_MACRO_MAPPING children of the preset)
    for (const auto& mapping : sampler.state.getChildWithName (SourceIDs::PRESET))
        if (mapping.hasType (SourceIDs::FX_MACRO_MAPPING) && (int) mapping.getProperty (SourceIDs::macro, 0) == macroIndex + 1)
        {
            parameters.insert (mapping.getProperty (SourceIDs::parameterName).toString());
            numMappedParameters += 1;
        }
    info.mapped = ! parameters.empty();
    const int numSounds = (int) info.soundIndexes.size();
    if (parameters.empty())
        info.automaticName = "Macro " + juce::String (macroIndex + 1);
    else if (parameters.size() > 1)
        info.automaticName = juce::String (numMappedParameters) + " parameters";
    else
    {
        const auto name = getParameterName (*parameters.begin(), firstSoundUUID);
        info.automaticName = numSounds > 1 ? name + " (" + juce::String (numSounds) + ")" : name;
    }
    return info;
}

void MacrosStrip::update()
{
    for (int i = 0; i < NUM_MACROS; ++i)
    {
        const auto info = getMacroInfo (i);
        const auto name = sampler.getMacroName (i);
        cells[i]->update (sampler.getMacroValue (i), name.isNotEmpty() ? name : info.automaticName, info.mapped, getLearningMacro() == i, info.soundIndexes);
    }
    // A message (e.g. a parameter that can't be mapped) is shown for a few seconds
    const bool showMessage = learnMessage.isNotEmpty() && juce::Time::getMillisecondCounterHiRes() * 0.001 - learnMessageTime < 4.0;
    hintLabel.setColour (juce::Label::textColourId, showMessage ? juce::Colour (0xffe07a7a) : SourceColours::accent);
    if (learnButton.getToggleState() && showMessage)
        hintLabel.setText (learnMessage, juce::dontSendNotification);
    else if (learnButton.getToggleState())
        hintLabel.setText (learntMappings.empty() ? "Move parameters to map them to macro " + juce::String (learningMacro + 1)
                                                  : "Mapped " + juce::String ((int) learntMappings.size()) + " to macro " + juce::String (learningMacro + 1),
                           juce::dontSendNotification);
    else
        hintLabel.setText ({}, juce::dontSendNotification);
}

void MacrosStrip::setLearningMacro (int macroIndex)
{
    if (macroIndex != learningMacro)
        learntMappings.clear();
    learningMacro = macroIndex;
    update();
}

void MacrosStrip::parameterEdited (const juce::String& soundUUID, const juce::String& parameterName)
{
    const int macroIndex = getLearningMacro();
    if (macroIndex < 0)
        return;
    // Only what can be mapped (sound parameters and modulator settings, see ModulationTargets.h)
    if (! ModulationTargets::parse (parameterName).valid && ! (soundUUID.isEmpty() && FxMacroTargets::find (parameterName) != nullptr))
    {
        // Shown in the hint while learning
        const auto name = getParameterName (parameterName, soundUUID);
        learnMessage = "\"" + name + "\" can't be assigned to a macro";
        learnMessageTime = juce::Time::getMillisecondCounterHiRes() * 0.001;
        update();
        return;
    }
    learnMessage.clear();
    if (soundUUID.isEmpty() && FxMacroTargets::find (parameterName) != nullptr)
    {
        // An effects parameter (FX tab): a mapping of the preset, if it doesn't have it yet
        const auto key = "fx/" + parameterName;
        bool exists = false;
        int numMappings = 0;
        for (const auto& mapping : sampler.state.getChildWithName (SourceIDs::PRESET))
        {
            if (! mapping.hasType (SourceIDs::FX_MACRO_MAPPING))
                continue;
            numMappings += 1;
            exists = exists || ((int) mapping.getProperty (SourceIDs::macro, 0) == macroIndex + 1
                                && mapping.getProperty (SourceIDs::parameterName).toString() == parameterName);
        }
        if (learntMappings.count (key) == 0 && ! exists && numMappings < FxMacroTargets::maxMappings)
            actions.send (ACTION_ADD_OR_UPDATE_FX_MACRO_MAPPING, { juce::Uuid().toString(), juce::String (macroIndex + 1), parameterName, "0", "1" });
        learntMappings.insert (key);
        update();
        return;
    }
    const int ccNumber = MACRO_CC_NUMBER_OFFSET + macroIndex;
    for (const auto& sound : sampler.state.getChildWithName (SourceIDs::PRESET))
    {
        if (! sound.hasType (SourceIDs::SOUND))
            continue;
        const auto uuid = sound.getProperty (SourceIDs::uuid).toString();
        if (soundUUID.isNotEmpty() && uuid != soundUUID)
            continue;
        const auto key = uuid + "/" + parameterName;
        if (learntMappings.count (key) > 0)
            continue;
        // Not if the sound already has this mapping (or no room for more)
        bool exists = false;
        int numMappings = 0;
        for (const auto& mapping : sound)
        {
            if (! mapping.hasType (SourceIDs::MIDI_CC_MAPPING))
                continue;
            numMappings += 1;
            exists = exists || ((int) mapping.getProperty (SourceIDs::ccNumber, -1) == ccNumber
                                && mapping.getProperty (SourceIDs::parameterName).toString() == parameterName);
        }
        learntMappings.insert (key);
        if (exists || numMappings >= SourceSound::maxMidiCCMappings)
            continue;
        actions.send (ACTION_ADD_OR_UPDATE_CC_MAPPING, { uuid, juce::Uuid().toString(), juce::String (ccNumber), parameterName, "0", "1" });
    }
    update();
}

void MacrosStrip::paint (juce::Graphics& g)
{
    g.setColour (SourceColours::card);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 5.0f);
    g.setColour (SourceColours::text);
    g.setFont (juce::Font (juce::FontOptions (14.0f, juce::Font::bold)));
    g.drawText ("Macros", getLocalBounds().reduced (10, 7).removeFromTop (18), juce::Justification::topLeft);
}

void MacrosStrip::resized()
{
    auto b = getLocalBounds().reduced (8, 4);
    // Title, "Learn" below it and the learn hint (two lines) below that
    auto left = b.removeFromLeft (96);
    left.removeFromTop (22);  // Title (painted)
    learnButton.setBounds (left.removeFromTop (20).withWidth (58));
    left.removeFromTop (3);
    hintLabel.setBounds (left.withTrimmedRight (2));
    b.removeFromLeft (4);
    const float cellWidth = (float) b.getWidth() / (float) NUM_MACROS;
    for (int i = 0; i < NUM_MACROS; ++i)
        cells[i]->setBounds (juce::Rectangle<float> ((float) b.getX() + cellWidth * (float) i, (float) b.getY(), cellWidth, (float) b.getHeight()).toNearestInt());
}

//==============================================================================
std::vector<MacrosStrip::MacroMapping> MacrosStrip::getMacroMappings (int macroIndex) const
{
    std::vector<MacroMapping> mappings;
    int soundIndex = 0;
    for (const auto& sound : sampler.state.getChildWithName (SourceIDs::PRESET))
    {
        if (! sound.hasType (SourceIDs::SOUND))
            continue;
        for (const auto& mapping : sound)
            if (mapping.hasType (SourceIDs::MIDI_CC_MAPPING) && (int) mapping.getProperty (SourceIDs::ccNumber, -1) == MACRO_CC_NUMBER_OFFSET + macroIndex)
                mappings.push_back ({ soundIndex, sound.getProperty (SourceIDs::uuid).toString(), mapping.getProperty (SourceIDs::uuid).toString(),
                                      mapping.getProperty (SourceIDs::parameterName).toString(),
                                      (float) mapping.getProperty (SourceIDs::minRange, 0.0f), (float) mapping.getProperty (SourceIDs::maxRange, 1.0f) });
        soundIndex += 1;
    }
    for (const auto& mapping : sampler.state.getChildWithName (SourceIDs::PRESET))
        if (mapping.hasType (SourceIDs::FX_MACRO_MAPPING) && (int) mapping.getProperty (SourceIDs::macro, 0) == macroIndex + 1)
        {
            MacroMapping m;
            m.soundIndex = -1;
            m.fx = true;
            m.mappingUUID = mapping.getProperty (SourceIDs::uuid).toString();
            m.parameterName = mapping.getProperty (SourceIDs::parameterName).toString();
            m.minRange = mapping.getProperty (SourceIDs::minRange, 0.0f);
            m.maxRange = mapping.getProperty (SourceIDs::maxRange, 1.0f);
            mappings.push_back (m);
        }
    return mappings;
}

void MacrosStrip::clearMapping (const MacroMapping& mapping)
{
    if (mapping.fx)
        actions.send (ACTION_REMOVE_FX_MACRO_MAPPING, { mapping.mappingUUID });
    else
        actions.send (ACTION_REMOVE_CC_MAPPING, { mapping.soundUUID, mapping.mappingUUID });
    update();
}

void MacrosStrip::clearAllMappings (int macroIndex)
{
    for (const auto& mapping : getMacroMappings (macroIndex))
        clearMapping (mapping);
}

void MacrosStrip::setMappingRange (const MacroMapping& mapping, float minRange, float maxRange)
{
    // The macro's mappings are found by their macro number (its "CC number" for sounds)
    int macroIndex = -1;
    for (int i = 0; i < NUM_MACROS && macroIndex < 0; ++i)
        for (const auto& m : getMacroMappings (i))
            if (m.mappingUUID == mapping.mappingUUID)
                macroIndex = i;
    if (macroIndex < 0)
        return;
    if (mapping.fx)
        actions.send (ACTION_ADD_OR_UPDATE_FX_MACRO_MAPPING, { mapping.mappingUUID, juce::String (macroIndex + 1), mapping.parameterName,
                                                                juce::String (minRange, 4), juce::String (maxRange, 4) });
    else
        actions.send (ACTION_ADD_OR_UPDATE_CC_MAPPING, { mapping.soundUUID, mapping.mappingUUID, juce::String (MACRO_CC_NUMBER_OFFSET + macroIndex),
                                                         mapping.parameterName, juce::String (minRange, 4), juce::String (maxRange, 4) });
    // The parameter follows the new range at the macro's current value
    actions.send (ACTION_SET_MACRO_VALUE, { juce::String (macroIndex + 1), juce::String (sampler.getMacroValue (macroIndex), 4) });
}

juce::String MacrosStrip::getParameterName (const juce::String& parameterName, const juce::String& soundUUID) const
{
    if (const auto* fx = FxMacroTargets::find (parameterName))
        return fx->displayName;
    if (const int fxParam = SourceFx::findParam (parameterName); fxParam >= 0)
    {
        const auto& info = SourceFx::getParamInfos()[(size_t) fxParam];
        return juce::String (info.effect) + " " + juce::String (info.label).toLowerCase();
    }
    if (getParameterDisplayName == nullptr)
        return parameterName;
    const auto soundState = soundUUID.isNotEmpty() ? sampler.state.getChildWithName (SourceIDs::PRESET).getChildWithProperty (SourceIDs::uuid, soundUUID)
                                                   : juce::ValueTree();
    return getParameterDisplayName (parameterName, soundState);
}

juce::String MacrosStrip::getValueText (const MacroMapping& mapping, float normalised)
{
    if (const auto* fx = FxMacroTargets::find (mapping.parameterName))
        return fx->formatValue (fx->toValue (normalised));
    const auto target = ModulationTargets::parse (mapping.parameterName);
    if (! target.valid)
        return juce::String (normalised, 2);
    const double value = SourceHelpers::normalisedToParameterValue (normalised, target.minValue, target.maxValue, target.octaves);
    return SourceHelpers::formatParameterAmount (value, target.minValue, target.maxValue, false);
}

juce::String MacrosStrip::getRangeText (const MacroMapping& mapping)
{
    const auto arrow = juce::String (juce::CharPointer_UTF8 (" \xe2\x86\x92 "));
    return getValueText (mapping, mapping.minRange) + arrow + getValueText (mapping, mapping.maxRange);
}

void MacrosStrip::showMappings (int macroIndex)
{
    if (! juce::isPositiveAndBelow (macroIndex, cells.size()))
        return;
    auto* cell = cells[macroIndex];
    // In the editor (so that it also works in plugin windows and on iOS), next to the knob
    juce::Component* parent = findParentComponentOfClass<juce::AudioProcessorEditor>();
    if (parent == nullptr)
        parent = getTopLevelComponent();
    const auto area = parent->getLocalArea (cell, cell->getLocalBounds());
    juce::CallOutBox::launchAsynchronously (createMappingsView (macroIndex), area, parent);
}

std::unique_ptr<juce::Component> MacrosStrip::createMappingsView (int macroIndex)
{
    return std::make_unique<MappingsPopup> (*this, macroIndex);
}
