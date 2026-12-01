/*
  ==============================================================================

    MacrosStrip.cpp

  ==============================================================================
*/

#include "MacrosStrip.h"
#include "SourceSampler.h"
#include "SourceParameters.h"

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
        knob.onDragStart = [this] { if (owner.learnButton.getToggleState()) owner.setLearningMacro (index); };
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
            g.setColour (SourceColours::warning.withAlpha (0.18f));
            g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 4.0f);
            g.setColour (SourceColours::warning);
            g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 4.0f, 1.5f);
        }
        // The number of the macro, small at the top left
        g.setColour (SourceColours::dimText);
        g.setFont (juce::Font (juce::FontOptions (9.5f)));
        g.drawText (juce::String (index + 1), getLocalBounds().reduced (4, 2).removeFromTop (11), juce::Justification::topLeft);

        // The sounds it controls, at the top right: the number of the sound in its colour, or a dot per sound
        auto top = getLocalBounds().reduced (4, 3).removeFromTop (12).toFloat();
        if (soundIndexes.size() == 1)
        {
            const auto text = juce::String (soundIndexes.front() + 1);
            const juce::Font font (juce::FontOptions (9.5f, juce::Font::bold));
            const float width = juce::GlyphArrangement::getStringWidth (font, text) + 7.0f;
            const auto badge = top.removeFromRight (juce::jmax (12.0f, width));
            g.setColour (SourceColours::voiceColour (soundIndexes.front()));
            g.fillRoundedRectangle (badge, 3.0f);
            g.setColour (juce::Colours::black);
            g.setFont (font);
            g.drawText (text, badge, juce::Justification::centred, false);
        }
        else if (! soundIndexes.empty())
        {
            // As many dots as fit to the right of the macro's number, then "+N" for the other sounds
            const float dot = 5.0f, dotStep = dot + 1.5f;
            top.removeFromLeft (16.0f);  // The number
            const int numSounds = (int) soundIndexes.size();
            int maxDots = juce::jmin (6, (int) ((top.getWidth() + 1.5f) / dotStep));
            const juce::Font font (juce::FontOptions (9.0f));
            if (numSounds > maxDots)
            {
                const auto text = "+" + juce::String (numSounds - maxDots + 1);
                const float textWidth = juce::GlyphArrangement::getStringWidth (font, text) + 2.0f;
                maxDots = juce::jmax (0, juce::jmin (maxDots - 1, (int) ((top.getWidth() - textWidth + 1.5f) / dotStep)));
                g.setColour (SourceColours::dimText);
                g.setFont (font);
                g.drawText ("+" + juce::String (numSounds - maxDots), top.removeFromRight (textWidth), juce::Justification::centredRight, false);
            }
            for (int i = juce::jmin (maxDots, numSounds) - 1; i >= 0; --i)
            {
                g.setColour (SourceColours::voiceColour (soundIndexes[(size_t) i]));
                g.fillEllipse (juce::Rectangle<float> (dot, dot).withCentre ({ top.getRight() - dot * 0.5f, top.getCentreY() }));
                top.removeFromRight (dot + 1.5f);
            }
        }
    }

    void resized() override
    {
        auto b = getLocalBounds().reduced (2, 2);
        nameLabel.setBounds (b.removeFromBottom (15));
        knob.setBounds (b.withSizeKeepingCentre (juce::jmin (b.getWidth(), b.getHeight() + 6), b.getHeight()));
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (owner.learnButton.getToggleState())
            owner.setLearningMacro (index);
    }

private:
    MacrosStrip& owner;
    int index;
    TouchSafeSlider knob;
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
    learnButton.setTooltip ("Map parameters to a macro: choose a macro, then move parameters of the sound (or of all the sounds)");
    learnButton.setColour (juce::TextButton::buttonOnColourId, SourceColours::warning.darker (0.2f));
    learnButton.onClick = [this]
    {
        learntMappings.clear();
        update();
    };
    addAndMakeVisible (learnButton);
    hintLabel.setFont (juce::Font (juce::FontOptions (10.0f)));
    hintLabel.setColour (juce::Label::textColourId, SourceColours::warning);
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
        numMappedParameters += (int) soundParameters.size();
        if (! soundParameters.empty())
            info.soundIndexes.push_back (soundIndex);
        soundIndex += 1;
    }
    info.mapped = ! parameters.empty();
    const int numSounds = (int) info.soundIndexes.size();
    if (parameters.empty())
        info.automaticName = "Macro " + juce::String (macroIndex + 1);
    else if (parameters.size() > 1)
        info.automaticName = juce::String (numMappedParameters) + " parameters";
    else
    {
        const auto name = getParameterDisplayName != nullptr ? getParameterDisplayName (*parameters.begin()) : *parameters.begin();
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
    hintLabel.setColour (juce::Label::textColourId, showMessage ? juce::Colour (0xffe07a7a) : SourceColours::warning);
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
    // Only parameters that can be mapped (like MIDI CCs)
    bool mappable = false;
    for (const auto& info : getSoundParametersInfo())
        if (juce::String (info.name) == parameterName && info.midiCCEnabled && ! info.isInt)
            mappable = true;
    if (! mappable)
    {
        // Shown in the hint while learning
        const auto name = getParameterDisplayName != nullptr ? getParameterDisplayName (parameterName) : parameterName;
        learnMessage = "\"" + name + "\" can't be assigned to a macro";
        learnMessageTime = juce::Time::getMillisecondCounterHiRes() * 0.001;
        update();
        return;
    }
    learnMessage.clear();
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
