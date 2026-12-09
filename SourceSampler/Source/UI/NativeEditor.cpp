/*
  ==============================================================================

    NativeEditor.cpp

  ==============================================================================
*/

#include "NativeEditor.h"
#include "ModulationTargets.h"
#include "SourceSystemStats.h"
#include "SourceUIBinaryData.h"
#if JucePlugin_Build_Standalone
 #include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#endif


//==============================================================================
void LevelMetersComponent::setLevels (const std::vector<float>& newLevels)
{
    if (newLevels == levels)
        return;
    levels = newLevels;
    repaint();
}

void LevelMetersComponent::paint (juce::Graphics& g)
{
    // Vertical bars, or horizontal bars (one per row) if the component is wider than tall
    const int numChannels = juce::jmax (1, (int) levels.size());
    const bool horizontal = getWidth() > getHeight();
    const int gap = (horizontal || getWidth() < 30) ? 2 : 6;
    const int along = horizontal ? getHeight() : getWidth();
    const int meterSize = juce::jmax (1, juce::jmin (30, (along - (numChannels - 1) * gap) / numChannels));
    auto b = getLocalBounds();
    for (int ch = 0; ch < numChannels; ++ch)
    {
        auto meter = (horizontal ? b.removeFromTop (meterSize) : b.removeFromLeft (meterSize)).toFloat();
        horizontal ? b.removeFromTop (gap) : b.removeFromLeft (gap);
        g.setColour (SourceColours::control);
        g.drawRect (meter, 1.0f);
        const float level = ch < (int) levels.size() ? levels[(size_t) ch] : 0.0f;
        // Map -60..0 dB to 0..1
        const float db = juce::Decibels::gainToDecibels (level, -60.0f);
        const float proportion = juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f);
        g.setColour (db > -1.0f ? SourceColours::warning : SourceColours::accent);
        auto inner = meter.reduced (1.0f);
        g.fillRect (horizontal ? inner.removeFromLeft (inner.getWidth() * proportion) : inner.removeFromBottom (inner.getHeight() * proportion));
    }
}

void SystemMeterComponent::setValues (double newCpuLoad, juce::int64 newMemoryBytes)
{
    newCpuLoad = std::round (newCpuLoad * 100.0) / 100.0;  // Repaint only for visible changes
    if (newCpuLoad == cpuLoad && newMemoryBytes == memoryBytes)
        return;
    cpuLoad = newCpuLoad;
    memoryBytes = newMemoryBytes;
    const juce::String memory = memoryBytes >= 0 ? juce::String (juce::roundToInt ((double) memoryBytes / (1024.0 * 1024.0))) + " MB" : juce::String ("unknown");
    setTooltip ("Audio CPU: " + juce::String (juce::roundToInt (cpuLoad * 100.0)) + "% of the time available for each audio block\nMemory: " + memory);
    repaint();
}

void SystemMeterComponent::paint (juce::Graphics& g)
{
    // Two lines: "CPU" and a bar, and the memory (MB)
    auto b = getLocalBounds().toFloat();
    auto top = b.removeFromTop (b.getHeight() / 2.0f);
    g.setFont (juce::Font (juce::FontOptions (9.0f)));
    g.setColour (SourceColours::dimText);
    g.drawText ("CPU", top.removeFromLeft (22.0f), juce::Justification::centredLeft, false);
    auto bar = top.withSizeKeepingCentre (top.getWidth(), 5.0f);
    g.setColour (SourceColours::control);
    g.fillRoundedRectangle (bar, 1.5f);
    const float proportion = (float) juce::jlimit (0.0, 1.0, cpuLoad);
    g.setColour (cpuLoad > 0.7 ? SourceColours::warning : SourceColours::accent);
    g.fillRoundedRectangle (bar.withWidth (juce::jmax (1.5f, bar.getWidth() * proportion)), 1.5f);
    g.setColour (SourceColours::dimText);
    g.drawText (memoryBytes >= 0 ? juce::String (juce::roundToInt ((double) memoryBytes / (1024.0 * 1024.0))) + " MB" : juce::String ("-"),
                b, juce::Justification::centredLeft, false);
}

//==============================================================================
void VoicesComponent::setVoices (const std::vector<SourceSampler::VoiceInfo>& voices)
{
    std::vector<bool> newActive;
    for (const auto& v : voices)
        newActive.push_back (v.active);
    if (newActive == activeVoices)
        return;
    activeVoices = newActive;
    repaint();
}

void VoicesComponent::paint (juce::Graphics& g)
{
    // Squares centred in the component: one row for up to 8 voices, otherwise two rows of (almost) the same length.
    // Squares are made smaller if they don't fit.
    const int numVoices = (int) activeVoices.size();
    if (numVoices == 0)
        return;
    const int numRows = numVoices > 8 ? 2 : 1;
    const int perRow = (numVoices + numRows - 1) / numRows;
    const int gap = 3;
    const int size = juce::jlimit (4, 14, juce::jmin ((getWidth() + gap) / perRow - gap, (getHeight() + gap) / numRows - gap));
    const int step = size + gap;
    const int x0 = (getWidth() - (perRow * step - 3)) / 2;
    const int y0 = (getHeight() - (numRows * step - 3)) / 2;
    for (size_t i = 0; i < activeVoices.size(); ++i)
    {
        const int x = x0 + (int) (i % (size_t) perRow) * step;
        const int y = y0 + (int) (i / (size_t) perRow) * step;
        auto r = juce::Rectangle<int> (x, y, size, size).toFloat();
        g.setColour (activeVoices[i] ? SourceColours::accent : SourceColours::background);
        g.fillRoundedRectangle (r, 2.0f);
        g.setColour (SourceColours::control);
        g.drawRoundedRectangle (r, 2.0f, 1.0f);
    }
}


//==============================================================================
static void setupLabel (juce::Label& label, const juce::String& text, juce::Component& parent)
{
    label.setText (text, juce::dontSendNotification);
    label.setFont (juce::Font (juce::FontOptions (12.0f)));
    label.setColour (juce::Label::textColourId, SourceColours::dimText);
    parent.addAndMakeVisible (label);
}

static void setupNumberSlider (juce::Slider& slider, double min, double max, double interval, double value, juce::Component& parent)
{
    slider.setSliderStyle (juce::Slider::IncDecButtons);
    slider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 44, 20);
    slider.setRange (min, max, interval);
    slider.setValue (value, juce::dontSendNotification);
    slider.setIncDecButtonsMode (juce::Slider::incDecButtonsDraggable_Vertical);
    parent.addAndMakeVisible (slider);
}


/** Returns the "SOURCE" lettering of the title image used by the web UI: the black badge is made transparent and the
    image is cropped to the first block of lettering (the "A Freesound Community Sampler" subtitle below is dropped). */
static juce::Image makeTitleImage()
{
    auto source = juce::ImageCache::getFromMemory (SourceUIBinaryData::source_title_png, SourceUIBinaryData::source_title_pngSize);
    if (! source.isValid())
        return {};

    juce::Image image = source.convertedToFormat (juce::Image::ARGB);
    image.duplicateIfShared();
    const auto isLettering = [] (juce::Colour c) { return c.getAlpha() > 128 && c.getBrightness() > 0.16f; };

    int minX = image.getWidth(), maxX = -1, firstRow = -1, lastRow = -1;
    {
        juce::Image::BitmapData pixels (image, juce::Image::BitmapData::readWrite);
        for (int y = 0; y < image.getHeight(); ++y)
        {
            bool rowHasLettering = false;
            for (int x = 0; x < image.getWidth(); ++x)
            {
                const auto c = pixels.getPixelColour (x, y);
                if (isLettering (c))
                {
                    rowHasLettering = true;
                    if (lastRow < 0 || lastRow == y - 1 || firstRow < 0)
                    {
                        minX = juce::jmin (minX, x);
                        maxX = juce::jmax (maxX, x);
                    }
                }
                else if (c.getBrightness() < 0.05f)
                {
                    pixels.setPixelColour (x, y, juce::Colours::transparentBlack);
                }
            }

            if (rowHasLettering && (firstRow < 0 || lastRow == y - 1))
            {
                if (firstRow < 0)
                    firstRow = y;
                lastRow = y;
            }
            else if (! rowHasLettering && firstRow >= 0)
            {
                break;  // End of the first block of lettering
            }
        }
    }
    if (firstRow < 0)
        return image;
    return image.getClippedImage (juce::Rectangle<int>::leftTopRightBottom (minX, firstRow, maxX + 1, lastRow + 1));
}

SourceNativeEditor::SourceNativeEditor (SourceSamplerAudioProcessor& p)
    : AudioProcessorEditor (&p),
      audioProcessor (p),
      sourceSampler (p.source),
      actions { [this] (const juce::String& message) { sourceSampler.actionListenerCallback (message); } },
      soundList (actions),
      soundEditor (p.source, actions),
      macrosStrip (p.source, actions),
      searchPanel (p.source.freesoundSearch, actions, [this] { return getPresetState(); }),
      fxPanel (actions),
      keyboard (p.keyboardState, juce::MidiKeyboardComponent::horizontalKeyboard)
{
    setLookAndFeel (&lookAndFeel);
    addAndMakeVisible (content);

    // Header
    titleImage.setImage (makeTitleImage());
    titleImage.setImagePlacement (juce::RectanglePlacement::xLeft | juce::RectanglePlacement::yMid | juce::RectanglePlacement::onlyReduceInSize);
    content.addAndMakeVisible (titleImage);
    content.addAndMakeVisible (voicesComponent);
    setupNumberSlider (bpmSlider, SourceHelpers::minBpm, SourceHelpers::maxBpm, 1, sourceSampler.getCurrentBpm(), content);
    bpmSlider.setTooltip ("Tempo of synced LFOs. With Ableton Link on, it is the tempo of the Link session (changing it changes "
                          "the session's tempo). In plugin hosts that provide a tempo, the host's tempo is used");
    bpmSlider.onValueChange = [this] { bpmChanged(); };
    bpmLabel.setFont (juce::Font (juce::FontOptions (11.0f)));
    bpmLabel.setColour (juce::Label::textColourId, SourceColours::dimText);
    bpmLabel.setJustificationType (juce::Justification::centredRight);
    bpmLabel.setText ("BPM", juce::dontSendNotification);
    content.addAndMakeVisible (bpmLabel);
    bpmSourceLabel.setFont (juce::Font (juce::FontOptions (10.0f)));
    bpmSourceLabel.setColour (juce::Label::textColourId, SourceColours::accent);
    bpmSourceLabel.setJustificationType (juce::Justification::centredRight);
    bpmSourceLabel.setTooltip ("Where the tempo comes from (Ableton Link session or the host)");
    content.addAndMakeVisible (bpmSourceLabel);
    levelMeters.setTooltip ("Output level");
    content.addAndMakeVisible (levelMeters);
    content.addAndMakeVisible (systemMeter);
    muteButton.setClickingTogglesState (true);
    muteButton.setToggleState (sourceSampler.isOutputMuted(), juce::dontSendNotification);
    muteButton.setIcon (sourceSampler.isOutputMuted() ? IconButton::Icon::speakerMuted : IconButton::Icon::speaker);
    muteButton.onClick = [this]
    {
        const bool muted = muteButton.getToggleState();
        sourceSampler.setOutputMuted (muted);
        muteButton.setIcon (muted ? IconButton::Icon::speakerMuted : IconButton::Icon::speaker);
        muteButton.setTooltip (muted ? "Unmute output" : "Mute output");
    };
    content.addAndMakeVisible (muteButton);
    for (auto* button : { &showMacrosButton, &showKeyboardButton })
    {
        button->setClickingTogglesState (true);
        button->setToggleOnColour (SourceColours::accent.darker (0.3f));  // Like the tabs: on when shown
        content.addAndMakeVisible (button);
    }
    showMacrosButton.setToggleState (sourceSampler.getShowMacros(), juce::dontSendNotification);
    showKeyboardButton.setToggleState (sourceSampler.getShowKeyboard(), juce::dontSendNotification);
    showMacrosButton.onClick = [this] { sourceSampler.setShowMacros (showMacrosButton.getToggleState()); updateSectionVisibility(); };
    showKeyboardButton.onClick = [this] { sourceSampler.setShowKeyboard (showKeyboardButton.getToggleState()); updateSectionVisibility(); };
    logoImage.setImage (juce::ImageCache::getFromMemory (SourceUIBinaryData::rita_aurora_hens_png, SourceUIBinaryData::rita_aurora_hens_pngSize));
    logoImage.setImagePlacement (juce::RectanglePlacement::xLeft | juce::RectanglePlacement::yMid | juce::RectanglePlacement::onlyReduceInSize);
    logoImage.setTooltip ("Rita & Aurora");
    content.addAndMakeVisible (logoImage);

    // Settings tab: MIDI settings, and the audio and MIDI device settings of the standalone app (on iPad there is no
    // title bar with the "Options" button to open them) and Ableton Link (iPad)
    {
        juce::AudioDeviceManager* deviceManager = nullptr;
        std::function<void()> saveDeviceSettings;
       #if JucePlugin_Build_Standalone
        if (auto* holder = juce::StandalonePluginHolder::getInstance(); holder != nullptr && audioProcessor.wrapperType == juce::AudioProcessor::wrapperType_Standalone)
        {
            deviceManager = &holder->deviceManager;
            saveDeviceSettings = [] { if (auto* h = juce::StandalonePluginHolder::getInstance()) h->saveAudioDeviceState(); };
        }
       #endif
        settingsPanel = std::make_unique<SettingsPanel> (actions, deviceManager, audioProcessor.getTotalNumOutputChannels(), saveDeviceSettings);
        content.addChildComponent (*settingsPanel);
       #if SOURCE_LINK
        settingsPanel->setLink (audioProcessor.link.get());
       #endif
    }

    // Tabs
    int tabIndex = 0;
    const auto tabButtons = getTabButtons();
    for (auto* button : tabButtons)
    {
        button->setRadioGroupId (1);
        button->setClickingTogglesState (true);
        button->setColour (juce::TextButton::buttonOnColourId, SourceColours::accent.darker (0.3f));
        button->setConnectedEdges ((tabIndex > 0 ? juce::Button::ConnectedOnLeft : 0) | (tabIndex < (int) tabButtons.size() - 1 ? juce::Button::ConnectedOnRight : 0));
        content.addAndMakeVisible (button);
        ++tabIndex;
    }
    generalTabButton.onClick = [this] { showTab (Tab::general); };
    searchTabButton.onClick = [this] { showTab (Tab::search); };
    fxTabButton.onClick = [this] { showTab (Tab::fx); };
    settingsTabButton.onClick = [this] { showTab (Tab::settings); };
    content.addChildComponent (searchPanel);
    content.addChildComponent (fxPanel);

    // Preset controls (header)
    // Preset slots: the dropdown lists all slots (selecting one loads it), the number of the current slot is shown
    // next to its (editable) name, "Save" saves to the current slot and "Save to..." to another one
    presetSlotsCombo.setTooltip ("Load a preset (empty slots load an empty preset)");
    presetSlotsCombo.onPopupOpening = [this] { refreshPresetSlots(); };
    presetSlotsCombo.onChange = [this]
    {
        const int index = presetSlotsCombo.getSelectedId() - 1;
        if (index >= 0 && index != (int) sourceSampler.state.getProperty (SourceIDs::currentPresetIndex, -1))
            sendAction (ACTION_LOAD_PRESET, { juce::String (index) });
    };
    content.addAndMakeVisible (presetSlotsCombo);
    presetNameEditor.setTextToShowWhenEmpty ("Preset name", SourceColours::dimText);
    presetNameEditor.setFont (juce::Font (juce::FontOptions (13.0f)));
    presetNameEditor.setIndents (4, 2);
    presetNameEditor.setTooltip ("Preset name (saved with \"Save\")");
    presetNameEditor.onReturnKey = [this] { savePresetButton.triggerClick(); };
    content.addAndMakeVisible (presetNameEditor);
    presetModifiedLabel.setFont (juce::Font (juce::FontOptions (18.0f, juce::Font::bold)));
    presetModifiedLabel.setColour (juce::Label::textColourId, SourceColours::warning);
    presetModifiedLabel.setJustificationType (juce::Justification::centred);
    presetModifiedLabel.setBorderSize ({});
    presetModifiedLabel.setTooltip ("The preset has changes that are not saved (Save to keep them)");
    content.addChildComponent (presetModifiedLabel);
    content.addAndMakeVisible (savePresetButton);
    content.addAndMakeVisible (saveToPresetButton);
    content.addAndMakeVisible (previousPresetButton);
    content.addAndMakeVisible (nextPresetButton);
    savePresetButton.setTooltip ("Save the preset (with this name) to its slot");
    savePresetButton.onClick = [this] { savePresetTo (juce::jmax (0, (int) sourceSampler.state.getProperty (SourceIDs::currentPresetIndex, 0))); };
    saveToPresetButton.setTooltip ("Save the preset to another slot");
    saveToPresetButton.onClick = [this] { showSaveToMenu(); };
    refreshPresetSlots();
    previousPresetButton.onClick = [this]
    {
        const int index = juce::jmax (0, (int) sourceSampler.state.getProperty (SourceIDs::currentPresetIndex, 0) - 1);
        sendAction (ACTION_LOAD_PRESET, { juce::String (index) });
    };
    nextPresetButton.onClick = [this]
    {
        const int index = juce::jmin (NUM_PRESET_SLOTS - 1, (int) sourceSampler.state.getProperty (SourceIDs::currentPresetIndex, -1) + 1);
        sendAction (ACTION_LOAD_PRESET, { juce::String (index) });
    };

    // Number of voices: "-" and "+" buttons next to the voices display
    for (auto* button : { &fewerVoicesButton, &moreVoicesButton })
    {
        button->setConnectedEdges (button == &fewerVoicesButton ? juce::Button::ConnectedOnRight : juce::Button::ConnectedOnLeft);
        content.addAndMakeVisible (button);
    }
    fewerVoicesButton.setTooltip ("Fewer voices");
    moreVoicesButton.setTooltip ("More voices");
    fewerVoicesButton.onClick = [this] { changeNumVoices (-1); };
    moreVoicesButton.onClick = [this] { changeNumVoices (1); };

    // Quick search card
    content.addAndMakeVisible (querySoundsCard);
    setupLabel (queryLabel, "Query", querySoundsCard);
    queryEditor.setTextToShowWhenEmpty ("percussion", SourceColours::dimText);
    queryEditor.onReturnKey = [this] { runQuery (ACTION_REPLACE_EXISTING_SOUNDS_FROM_QUERY); };
    querySoundsCard.addAndMakeVisible (queryEditor);
    setupLabel (numSoundsLabel, "Num sounds", querySoundsCard);
    setupNumberSlider (numSoundsSlider, 1, 128, 1, 16, querySoundsCard);
    setupLabel (lengthLabel, "Sound length", querySoundsCard);
    setupNumberSlider (minLengthSlider, 0.0, 300.0, 0.1, 0.0, querySoundsCard);
    setupLabel (lengthToLabel, "to", querySoundsCard);
    lengthToLabel.setJustificationType (juce::Justification::centred);
    setupNumberSlider (maxLengthSlider, 0.0, 300.0, 0.1, 0.5, querySoundsCard);
    setupLabel (layoutLabel, "Note layout", querySoundsCard);
    noteLayoutCombo.addItem ("Contiguous", NOTE_MAPPING_TYPE_CONTIGUOUS + 1);
    noteLayoutCombo.addItem ("Interleaved", NOTE_MAPPING_TYPE_INTERLEAVED + 1);
    noteLayoutCombo.addItem ("All", NOTE_MAPPING_TYPE_ALL + 1);
    // The layout used by the quick search and "Recompute layout" (the current mapping doesn't change)
    // A parameter of the quick search only (the layout of the sounds it adds, saved in the preset when applied)
    noteLayoutCombo.setSelectedId (SourceDefaults::noteLayoutType + 1, juce::dontSendNotification);
    noteLayoutCombo.setTooltip ("How the notes are mapped to the sounds that the quick search adds");
    querySoundsCard.addAndMakeVisible (noteLayoutCombo);
    replaceAllButton.onClick = [this] { runQuery (ACTION_REPLACE_EXISTING_SOUNDS_FROM_QUERY); };
    replaceAllButton.setTooltip ("Replace all sounds with sounds found with the query");
    replaceRandomlyButton.onClick = [this] { runQuery (ACTION_REPLACE_EXISTING_SOUNDS_RANDOMLY); };
    replaceRandomlyButton.setTooltip ("Replace all sounds with random Freesound sounds (the query is ignored)");
    querySoundsCard.addAndMakeVisible (replaceAllButton);
    querySoundsCard.addAndMakeVisible (replaceRandomlyButton);
    querySoundsCard.addChildComponent (queryLoadingIndicator);
    querySoundsCard.addAndMakeVisible (queryFreesoundLogo);
    setupLabel (queryLicenseLabel, "License", querySoundsCard);
    // Ids are FreesoundSearchOptions::License + 1 ("Allow commercial" is CC0 + CC BY)
    queryLicenseCombo.addItem ("Any license", 1);
    queryLicenseCombo.addItem ("CC0 only", 2);
    queryLicenseCombo.addItem ("Allow commercial", 3);
    queryLicenseCombo.setTooltip ("License of the sounds. Allow commercial: CC0 and Attribution (CC BY), which allow any use, including commercial (CC BY requires crediting the author)");
    queryLicenseCombo.setSelectedId (1, juce::dontSendNotification);
    querySoundsCard.addAndMakeVisible (queryLicenseCombo);
    for (const auto& name : FreesoundSearchOptions::getAcousticPropertyNames())
        querySoundsCard.addAndMakeVisible (queryAcousticFilters.add (new AcousticFilterComponent (name)));

    // Sounds
    soundList.onSelectionChanged = [this] (const juce::String& uuid) { soundEditor.setSound (uuid); };
    // Replacing sounds from the Search tab shows the replaced sound (or "All sounds") in the main tab
    searchPanel.onSoundsReplaced = [this] (const juce::String& uuid)
    {
        showTab (Tab::general);
        soundList.selectSound (uuid);
        soundEditor.setSound (soundList.getSelectedSoundUUID());
    };
    content.addAndMakeVisible (soundList);
    content.addAndMakeVisible (soundEditor);
    // Macros (learn mode: the parameters edited in the sound editor are mapped to the chosen macro)
    macrosStrip.getParameterDisplayName = [] (const juce::String& name, const juce::ValueTree& soundState) { return SoundEditorComponent::getParameterDisplayName (name, soundState); };
    fxPanel.onParameterEdited = [this] (const juce::String& name) { macrosStrip.parameterEdited ({}, name); };  // Learn
    soundEditor.onParameterEdited = [this] (const juce::String& uuid, const juce::String& name) { macrosStrip.parameterEdited (uuid, name); };
    content.addAndMakeVisible (macrosStrip);

    // Keyboard
    keyboard.setAvailableRange (0, 127);  // All MIDI notes (sounds can be mapped to any of them)
   #if JUCE_IOS
    keyboard.setBlackNoteLengthProportion (0.6f);  // More of the white keys below the black ones, for fingers
   #endif
    keyboard.setColour (juce::MidiKeyboardComponent::whiteNoteColourId, juce::Colour (0xffe8e8e8));
    keyboard.setColour (juce::MidiKeyboardComponent::blackNoteColourId, juce::Colour (0xff202020));
    keyboard.setColour (juce::MidiKeyboardComponent::keySeparatorLineColourId, juce::Colour (0xff606060));
    keyboard.onAftertouch = [this] (const juce::MidiMessage& message) { sourceSampler.addMidiFromEditor (message); };
    content.addAndMakeVisible (keyboard);
    content.addAndMakeVisible (keyboardLayoutRow);  // Sounds mapped to each key, always visible
    content.addChildComponent (mappingEditor);
    mappingEditor.onNotesChanged = [this] (const juce::String& uuid, const juce::BigInteger& notes)
    {
        actions.send (ACTION_SET_SOUND_ASSIGNED_NOTES, { uuid, notes.isZero() ? juce::String ("0") : notes.toString (16), "-1" });
    };
    soundList.onEditingMappingChanged = [this] (const juce::String&) { updateMappingEditor(); updateSectionVisibility(); };

    sourceSampler.state.addListener (this);
    updateFromState();
    showTab (Tab::general);
    updateSectionVisibility();

    setResizable (true, true);
   #if JUCE_IOS
    setResizeLimits (300, 300, 4000, 4000);  // The UI is scaled to fit whatever size the app/host gives us
   #else
    setResizeLimits (800, 560, 2400, 1600);
   #endif
    setSize (1180, 820);
    startTimerHz (30);

   #if JUCE_DEBUG
    // Development helpers (debug builds only):
    //  SOURCE_DEBUG_ADD_FILE=<audio file>  adds a local audio file as a sound when the editor opens
    //  SOURCE_DEBUG_SNAPSHOT=<png file>    renders the editor to a PNG file a few seconds after opening (no screen access needed)
    const auto debugFile = juce::SystemStats::getEnvironmentVariable ("SOURCE_DEBUG_ADD_FILE", {});
    if (debugFile.isNotEmpty())
        juce::Timer::callAfterDelay (500, [safe = juce::Component::SafePointer<SourceNativeEditor> (this), debugFile]
        {
            if (safe != nullptr)
                safe->filesDropped ({ debugFile }, 0, 0);
        });
    //  SOURCE_DEBUG_LOAD_PRESET=<index>    loads that preset when the editor opens
    const auto debugPreset = juce::SystemStats::getEnvironmentVariable ("SOURCE_DEBUG_LOAD_PRESET", {});
    if (debugPreset.isNotEmpty())
        juce::Timer::callAfterDelay (500, [safe = juce::Component::SafePointer<SourceNativeEditor> (this), debugPreset]
        {
            if (safe != nullptr)
                safe->sendAction (ACTION_LOAD_PRESET, { debugPreset });
        });
    //  SOURCE_DEBUG_MACROS=1               maps macros (1: cutoff of all sounds, delay time and reverb wet level, 2: pan and 3: pitch of the first sound),
    //                                      sets some values and turns learn mode on with macro 4
    //                                      (=2: and tries to map the time stretch, which can't be mapped)
    //                                      (=3: maps macro 5 to all the parameters that can be mapped, in all sounds,
    //                                      macro 6 to the cutoff of all sounds and macro 7 to the cutoff and pan of two)
    const auto debugMacros = juce::SystemStats::getEnvironmentVariable ("SOURCE_DEBUG_MACROS", {});
    if (debugMacros == "3")
        juce::Timer::callAfterDelay (2500, [safe = juce::Component::SafePointer<SourceNativeEditor> (this)]
        {
            if (safe == nullptr)
                return;
            int index = 0;
            for (const auto& sound : safe->getPresetState())
            {
                if (! sound.hasType (SourceIDs::SOUND))
                    continue;
                const auto uuid = sound.getProperty (SourceIDs::uuid).toString();
                auto map = [&] (int macroIndex, const juce::String& parameter)
                {
                    safe->sendAction (ACTION_ADD_OR_UPDATE_CC_MAPPING, { uuid, juce::Uuid().toString(), juce::String (MACRO_CC_NUMBER_OFFSET + macroIndex), parameter, "0", "1" });
                };
                for (const auto& info : getSoundParametersInfo())
                    if (info.midiCCEnabled && ! info.isInt)
                        map (4, info.name);
                map (5, "filterCutoff");
                if (index++ < 2)
                {
                    map (6, "filterCutoff");
                    map (6, "pan");
                }
            }
        });
    //  SOURCE_DEBUG_MACRO_MAPPINGS=<n>     renders the mappings of macro n (what a right-click on its knob shows) to
    //                                      <snapshot>-mappings.png (a call-out box closes when the app isn't in front)
    const int debugMacroMappings = juce::SystemStats::getEnvironmentVariable ("SOURCE_DEBUG_MACRO_MAPPINGS", "0").getIntValue();
    if (debugMacroMappings > 0)
        juce::Timer::callAfterDelay (3500, [safe = juce::Component::SafePointer<SourceNativeEditor> (this), debugMacroMappings]
        {
            const juce::File snapshot (juce::SystemStats::getEnvironmentVariable ("SOURCE_DEBUG_SNAPSHOT", {}));
            if (safe == nullptr || snapshot == juce::File())
                return;
            auto view = safe->macrosStrip.createMappingsView (debugMacroMappings - 1);
            view->setLookAndFeel (&safe->getLookAndFeel());
            juce::Image image (juce::Image::ARGB, view->getWidth() * 2, view->getHeight() * 2, true);
            {
                juce::Graphics g (image);
                g.addTransform (juce::AffineTransform::scale (2.0f));
                g.fillAll (SourceColours::card);
                view->paintEntireComponent (g, true);
            }
            auto file = snapshot.getSiblingFile (snapshot.getFileNameWithoutExtension() + "-mappings.png");
            file.deleteFile();
            juce::FileOutputStream stream (file);
            juce::PNGImageFormat().writeImageToStream (image, stream);
            view->setLookAndFeel (nullptr);
        });
    if (debugMacros == "1" || debugMacros == "2")
        juce::Timer::callAfterDelay (2500, [safe = juce::Component::SafePointer<SourceNativeEditor> (this), debugMacros]
        {
            if (safe == nullptr)
                return;
            int index = 0;
            for (const auto& sound : safe->getPresetState())
            {
                if (! sound.hasType (SourceIDs::SOUND))
                    continue;
                const auto uuid = sound.getProperty (SourceIDs::uuid).toString();
                safe->sendAction (ACTION_ADD_OR_UPDATE_CC_MAPPING, { uuid, juce::Uuid().toString(), juce::String (MACRO_CC_NUMBER_OFFSET), "filterCutoff", "0.2", "1" });
                if (index++ == 0)
                {
                    safe->sendAction (ACTION_ADD_OR_UPDATE_CC_MAPPING, { uuid, juce::Uuid().toString(), juce::String (MACRO_CC_NUMBER_OFFSET + 1), "pan", "0", "1" });
                    safe->sendAction (ACTION_ADD_OR_UPDATE_CC_MAPPING, { uuid, juce::Uuid().toString(), juce::String (MACRO_CC_NUMBER_OFFSET + 2), "pitch", "0.4", "0.6" });
                }
            }
            // Macro 1 also sets the delay time and the reverb's wet level (effects parameters)
            safe->sendAction (ACTION_ADD_OR_UPDATE_FX_MACRO_MAPPING, { juce::Uuid().toString(), "1", "fxDelayTime", "0.2", "0.6" });
            safe->sendAction (ACTION_ADD_OR_UPDATE_FX_MACRO_MAPPING, { juce::Uuid().toString(), "1", "reverbWetLevel", "0", "0.5" });
            safe->sendAction (ACTION_SET_MACRO_VALUE, { "1", "0.7" });
            safe->sendAction (ACTION_SET_MACRO_VALUE, { "2", "0.3" });
            safe->sendAction (ACTION_SET_MACRO_NAME, { "3", "Detune" });
            safe->macrosStrip.startLearning (3);
            if (debugMacros == "2")
                safe->macrosStrip.parameterEdited ({}, "timeStretch");
        });
    //  SOURCE_DEBUG_MODULATION=1           adds modulators to the first sound (LFOs on the cutoff and pan (free running), an envelope on
    //                                      the pitch, a slow LFO on the rate of the cutoff LFO, macro 1 on the pan LFO's
    //                                      max) and plays it (the knobs and sliders show the modulated values)
    if (juce::SystemStats::getEnvironmentVariable ("SOURCE_DEBUG_MODULATION", {}) == "1")
        juce::Timer::callAfterDelay (2000, [safe = juce::Component::SafePointer<SourceNativeEditor> (this)]
        {
            if (safe == nullptr)
                return;
            for (const auto& sound : safe->getPresetState())
            {
                if (! sound.hasType (SourceIDs::SOUND))
                    continue;
                const auto uuid = sound.getProperty (SourceIDs::uuid).toString();
                const auto cutoffLfo = juce::Uuid().toString(), panLfo = juce::Uuid().toString();
                safe->sendAction (ACTION_ADD_OR_UPDATE_MODULATOR, { uuid, cutoffLfo, MODULATOR_TYPE_LFO, "filterCutoff", "-0.5", "0.5" });
                safe->sendAction (ACTION_ADD_OR_UPDATE_MODULATOR, { uuid, panLfo, MODULATOR_TYPE_LFO, "pan", "-0.4", "0.4",  // Free running
                                                                    "", "", "", "", "", "", "", "", "", "", "", "", "", "", "1" });
                safe->sendAction (ACTION_ADD_OR_UPDATE_MODULATOR, { uuid, juce::Uuid().toString(), MODULATOR_TYPE_ADSR, "pitch", "0", "0.3" });
                safe->sendAction (ACTION_ADD_OR_UPDATE_MODULATOR, { uuid, juce::Uuid().toString(), MODULATOR_TYPE_LFO,
                                                                    ModulationTargets::makeModulatorTarget (cutoffLfo, ModulationTargets::Setting::lfoRate), "-0.3", "0.3", "0", "0.7" });
                safe->sendAction (ACTION_ADD_OR_UPDATE_CC_MAPPING, { uuid, juce::Uuid().toString(), juce::String (MACRO_CC_NUMBER_OFFSET),
                                                                     ModulationTargets::makeModulatorTarget (panLfo, ModulationTargets::Setting::maxRange), "0.5", "1" });
                juce::Timer::callAfterDelay (300, [safe, uuid]
                {
                    if (safe != nullptr)
                        safe->sendAction (ACTION_PLAY_SOUND, { uuid });
                });
                break;
            }
        });
    //  SOURCE_DEBUG_ACTIONS=<a>|<b>|...      runs these action messages (e.g. /set_fx_parameter:fxDelayEnabled;1)
    const auto debugActions = juce::StringArray::fromTokens (juce::SystemStats::getEnvironmentVariable ("SOURCE_DEBUG_ACTIONS", {}), "|", {});
    if (! debugActions.isEmpty())
        juce::Timer::callAfterDelay (1500, [safe = juce::Component::SafePointer<SourceNativeEditor> (this), debugActions]
        {
            if (safe != nullptr)
                for (const auto& action : debugActions)
                    safe->sourceSampler.actionListenerCallback (action);
        });
    //  SOURCE_DEBUG_TAB=general|search|fx   opens that tab
    //  SOURCE_DEBUG_SEARCH=<query>         runs a search in the Search tab (SOURCE_DEBUG_SEARCH_VIEW=list shows the list)
    const auto debugTab = juce::SystemStats::getEnvironmentVariable ("SOURCE_DEBUG_TAB", {});
    if (debugTab == "search") showTab (Tab::search);
    if (debugTab == "fx") showTab (Tab::fx);
    if (debugTab == "settings") showTab (Tab::settings);
    const auto debugSearch = juce::SystemStats::getEnvironmentVariable ("SOURCE_DEBUG_SEARCH", {});
    if (debugSearch.isNotEmpty())
    {
        showTab (Tab::search);
        FreesoundSearchOptions options;
        options.query = debugSearch;
        options.maxDuration = 10.0f;
        sourceSampler.freesoundSearch.search (options);
        if (juce::SystemStats::getEnvironmentVariable ("SOURCE_DEBUG_SEARCH_VIEW", {}) == "list")
            searchPanel.showMap (false);
    }
    const auto snapshotPath = juce::SystemStats::getEnvironmentVariable ("SOURCE_DEBUG_SNAPSHOT", {});
    if (snapshotPath.isNotEmpty())
        juce::Timer::callAfterDelay (juce::jmax (500, juce::SystemStats::getEnvironmentVariable ("SOURCE_DEBUG_SNAPSHOT_DELAY", "3500").getIntValue()), [safe = juce::Component::SafePointer<SourceNativeEditor> (this), snapshotPath]
        {
            if (safe == nullptr)
                return;
            if (safe->soundList.getNumSounds() > 0)
                safe->soundList.selectSound (safe->soundList.getItems().front().uuid);
            if (safe->currentTab == Tab::search)
            {
                safe->searchPanel.selectResult (0, false);
                //  SOURCE_DEBUG_SEARCH_SELECT=<n> selects the first n results (the buttons for several sounds)
                const int numSelected = juce::SystemStats::getEnvironmentVariable ("SOURCE_DEBUG_SEARCH_SELECT", "0").getIntValue();
                for (int i = 0; i < numSelected; ++i)
                    safe->searchPanel.toggleInSelection (i);
            }
            // SOURCE_DEBUG_SNAPSHOT_SIZE=<width>x<height> renders the editor at that size (e.g. to preview iPad layouts)
            const auto size = juce::StringArray::fromTokens (juce::SystemStats::getEnvironmentVariable ("SOURCE_DEBUG_SNAPSHOT_SIZE", {}), "x", {});
            if (size.size() == 2)
            {
                safe->setResizeLimits (100, 100, 5000, 5000);
                safe->setSize (size[0].getIntValue(), size[1].getIntValue());
            }
            //  SOURCE_DEBUG_EDIT_NOTES=<sound number> shows the editor of that sound's notes (over the keyboard)
            const int editNotes = juce::SystemStats::getEnvironmentVariable ("SOURCE_DEBUG_EDIT_NOTES", "0").getIntValue();
            if (editNotes > 0 && editNotes <= safe->soundList.getNumSounds())
                safe->soundList.setEditingMapping (safe->soundList.getItems()[(size_t) editNotes - 1].uuid);
            //  SOURCE_DEBUG_HIDE=macros,keyboard hides those sections (without saving it in the settings)
            const auto hide = juce::SystemStats::getEnvironmentVariable ("SOURCE_DEBUG_HIDE", {});
            if (hide.contains ("macros"))
                safe->showMacrosButton.setToggleState (false, juce::dontSendNotification);
            if (hide.contains ("keyboard"))
                safe->showKeyboardButton.setToggleState (false, juce::dontSendNotification);
            safe->updateSectionVisibility();
            safe->updateFromState();
            juce::Timer::callAfterDelay (500, [safe, snapshotPath]
            {
                if (safe == nullptr)
                    return;
                // SOURCE_DEBUG_SNAPSHOT_SCALE=2 renders at twice the resolution (e.g. for screenshots)
                const float scale = juce::jlimit (0.5f, 4.0f, juce::SystemStats::getEnvironmentVariable ("SOURCE_DEBUG_SNAPSHOT_SCALE", "1").getFloatValue());
                auto image = safe->createComponentSnapshot (safe->getLocalBounds(), true, scale);
                juce::File file (snapshotPath);
                file.deleteFile();
                juce::FileOutputStream stream (file);
                juce::PNGImageFormat().writeImageToStream (image, stream);
                // Also save the whole (scrollable) parameters panel of the sound editor
                juce::File paramsFile = file.getSiblingFile (file.getFileNameWithoutExtension() + "-params.png");
                paramsFile.deleteFile();
                juce::FileOutputStream paramsStream (paramsFile);
                juce::PNGImageFormat().writeImageToStream (safe->soundEditor.createParametersSnapshot(), paramsStream);
                DBG ("Saved editor snapshot to " << file.getFullPathName());
            });
        });
   #endif
}

SourceNativeEditor::~SourceNativeEditor()
{
    stopTimer();
    sourceSampler.state.removeListener (this);
    setLookAndFeel (nullptr);
}

void SourceNativeEditor::refreshPresetSlots()
{
    // Checks which slots have a preset file and reads the names of the files that changed since the last refresh
    bool changed = false;
    for (int i = 0; i < NUM_PRESET_SLOTS; ++i)
    {
        const auto file = sourceSampler.presetFilesLocation.getChildFile (juce::String (i) + ".xml");
        const bool used = file.existsAsFile();
        const auto modificationTime = used ? file.getLastModificationTime() : juce::Time();
        if (used == presetSlotUsed[(size_t) i] && modificationTime == presetSlotModificationTimes[(size_t) i])
            continue;
        presetSlotUsed[(size_t) i] = used;
        presetSlotModificationTimes[(size_t) i] = modificationTime;
        presetSlotNames[(size_t) i] = used ? SourceHelpers::readPresetNameFromFile (file) : juce::String();
        changed = true;
    }
    if (! changed && presetSlotsCombo.getNumItems() == NUM_PRESET_SLOTS)
        return;

    const int selectedId = presetSlotsCombo.getSelectedId();
    presetSlotsCombo.clear (juce::dontSendNotification);
    for (int i = 0; i < NUM_PRESET_SLOTS; ++i)
        presetSlotsCombo.addItem (getPresetSlotText (i), i + 1);
    presetSlotsCombo.setSelectedId (selectedId, juce::dontSendNotification);
}

juce::String SourceNativeEditor::getPresetSlotText (int index) const
{
    juce::String text = juce::String (index).paddedLeft ('0', 3) + "   ";
    if (! presetSlotUsed[(size_t) index])
        return text + "----";
    const auto& name = presetSlotNames[(size_t) index];
    return text + (name.isNotEmpty() ? name : juce::String ("(no name)"));
}

void SourceNativeEditor::savePresetTo (int index)
{
    sendAction (ACTION_SAVE_PRESET, { SourceActionSender::sanitize (presetNameEditor.getText().trim()), juce::String (index) });
    presetNameEditor.unfocusAllComponents();
    refreshPresetSlots();
}

void SourceNativeEditor::showSaveToMenu()
{
    refreshPresetSlots();
    const int currentIndex = sourceSampler.state.getProperty (SourceIDs::currentPresetIndex, -1);
    juce::PopupMenu menu;
    menu.addSectionHeader ("Save preset to slot");
    for (int i = 0; i < NUM_PRESET_SLOTS; ++i)
        menu.addItem (i + 1, getPresetSlotText (i), true, i == currentIndex);

    juce::Component::SafePointer<SourceNativeEditor> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&saveToPresetButton).withMaximumNumColumns (4),
                        [safe, currentIndex] (int result)
    {
        if (safe == nullptr || result <= 0)
            return;
        const int index = result - 1;
        if (index == currentIndex || ! safe->presetSlotUsed[(size_t) index])
        {
            safe->savePresetTo (index);
            return;
        }
        // Ask before replacing another preset
        const auto message = "Slot " + juce::String (index) + " has the preset \"" + safe->presetSlotNames[(size_t) index]
                             + "\". Do you want to replace it?";
        const auto options = juce::MessageBoxOptions::makeOptionsOkCancel (juce::MessageBoxIconType::WarningIcon, "Replace preset?",
                                                                       message, "Replace", "Cancel", safe.getComponent());
        auto onChoice = [safe, index] (int choice)
        {
            if (safe != nullptr && choice == 1)
                safe->savePresetTo (index);
        };
       #if JUCE_IOS
        // A native alert: JUCE's AlertWindow is a separate window, which plugins (AUv3 app extensions) can't open
        juce::NativeMessageBox::showForOptionsAsync (options, onChoice);
       #else
        juce::AlertWindow::showAsync (options, onChoice);
       #endif
    });
}

void SourceNativeEditor::sendAction (const juce::String& actionName, const juce::StringArray& parameters)
{
    actions.send (actionName, parameters);
}

std::vector<juce::TextButton*> SourceNativeEditor::getTabButtons()
{
    return { &generalTabButton, &searchTabButton, &fxTabButton, &settingsTabButton };
}

void SourceNativeEditor::showTab (Tab tab)
{
    currentTab = tab;
    const bool general = tab == Tab::general;
    for (auto* c : std::initializer_list<juce::Component*> { &querySoundsCard, &soundList, &soundEditor })
        c->setVisible (general);
    searchPanel.setVisible (tab == Tab::search);
    macrosStrip.setVisible (showMacrosButton.getToggleState());  // In all the tabs
    fxPanel.setVisible (tab == Tab::fx);
    generalTabButton.setToggleState (general, juce::dontSendNotification);
    searchTabButton.setToggleState (tab == Tab::search, juce::dontSendNotification);
    fxTabButton.setToggleState (tab == Tab::fx, juce::dontSendNotification);
    settingsTabButton.setToggleState (tab == Tab::settings, juce::dontSendNotification);
    settingsPanel->setVisible (tab == Tab::settings);
}

juce::String SourceNativeEditor::getQueryExtraFilter() const
{
    FreesoundSearchOptions options;
    options.license = (FreesoundSearchOptions::License) juce::jmax (0, queryLicenseCombo.getSelectedId() - 1);
    for (int i = 0; i < queryAcousticFilters.size(); ++i)
        options.acousticLevels[(size_t) i] = queryAcousticFilters[i]->getLevel();
    return juce::StringArray { options.getLicenseFilter(), options.getAcousticFilter() }.joinIntoString (" ").trim();
}

int SourceNativeEditor::getQueryCardHeight (int cardWidth)
{
    // Title, 3 rows of controls, the acoustic filters (4 per row) and 2 buttons
    const int filtersHeight = layoutAcousticFilterRows (queryAcousticFilters, { 0, 0, cardWidth - 20, 1000 }, queryAcousticFiltersPerRow, false);
    return 26 + 16 + 3 * (22 + 5) + 2 + filtersHeight + 7 + 22;
}

void SourceNativeEditor::runQuery (const juce::String& queryActionName)
{
    const juce::String query = SourceActionSender::sanitize (queryEditor.getText().trim());
    const juce::String minLength (minLengthSlider.getValue());
    const juce::String maxLength (maxLengthSlider.getValue());
    const juce::String layout (noteLayoutCombo.getSelectedId() > 0 ? noteLayoutCombo.getSelectedId() - 1 : SourceDefaults::noteLayoutType);
    const auto acousticFilter = getQueryExtraFilter();
    if (queryActionName == ACTION_REPLACE_EXISTING_SOUNDS_RANDOMLY)
        sendAction (queryActionName, { juce::String ((int) numSoundsSlider.getValue()), minLength, maxLength, layout, acousticFilter });
    else
        sendAction (queryActionName, { query, juce::String ((int) numSoundsSlider.getValue()), minLength, maxLength, layout, acousticFilter });
}

void SourceNativeEditor::updateFromState()
{
    stateDirty = false;
    const auto& state = sourceSampler.state;
    const auto preset = getPresetState();

    const int presetIndex = state.getProperty (SourceIDs::currentPresetIndex, -1);
    const auto presetName = preset.getProperty (SourceIDs::name).toString();
    if (presetIndex != lastPresetIndexShown || presetName != lastPresetNameShown)
    {
        // A preset was loaded or saved: refresh the slots (only the files that changed are read again)
        lastPresetIndexShown = presetIndex;
        lastPresetNameShown = presetName;
        refreshPresetSlots();
        if (! presetNameEditor.hasKeyboardFocus (true))
            presetNameEditor.setText (presetName, false);
    }
    if (! presetSlotsCombo.isPopupActive())
        presetSlotsCombo.setSelectedId (presetIndex >= 0 ? presetIndex + 1 : 0, juce::dontSendNotification);
    settingsPanel->updateFromState (state);
    {
        auto notesOfSounds = SourceHelpers::getMappedNotesOfSounds (preset);
        if (notesOfSounds != lastNotesOfSounds)
        {
            lastNotesOfSounds = notesOfSounds;
            keyboardLayoutRow.setNotesOfSounds (std::move (notesOfSounds));
            scrollKeyboardToMappedNotes();  // When the mapping changes, show where the sounds start
        }
    }
    {
        const int numVoices = preset.getProperty (SourceIDs::numVoices, SourceDefaults::numVoices);
        fewerVoicesButton.setEnabled (numVoices > 1);
        moreVoicesButton.setEnabled (numVoices < SourceSamplerSynthesiser::maxNumVoices);
        voicesComponent.setTooltip (juce::String (numVoices) + " voices");
    }
    fxPanel.updateFromState (preset);
    searchPanel.updateFromState (preset);

    soundList.updateFromState (preset);
    updateMappingEditor();
    {
        // A preset was loaded: show its first sound (instead of "All sounds")
        const auto presetUUID = preset.getProperty (SourceIDs::uuid).toString();
        if (presetUUID != lastPresetUUIDShown)
        {
            lastPresetUUIDShown = presetUUID;
            const auto firstSound = preset.getChildWithName (SourceIDs::SOUND);
            if (firstSound.isValid())
                soundList.selectSound (firstSound.getProperty (SourceIDs::uuid).toString());
        }
    }
    if (soundEditor.getSoundUUID() != soundList.getSelectedSoundUUID())
        soundEditor.setSound (soundList.getSelectedSoundUUID());
    else
        soundEditor.updateFromState();
}

void SourceNativeEditor::changeNumVoices (int delta)
{
    const int numVoices = sourceSampler.state.getChildWithName (SourceIDs::PRESET).getProperty (SourceIDs::numVoices, SourceDefaults::numVoices);
    sendAction (ACTION_SET_POLYPHONY, { juce::String (juce::jlimit (1, (int) SourceSamplerSynthesiser::maxNumVoices, numVoices + delta)) });
}

void SourceNativeEditor::bpmChanged()
{
    const double newBpm = bpmSlider.getValue();
    sendAction (ACTION_SET_BPM, { juce::String (newBpm) });
   #if SOURCE_LINK
    if (audioProcessor.link != nullptr && audioProcessor.link->isEnabled())
        audioProcessor.link->setTempo (newBpm);
   #endif
}

void SourceNativeEditor::timerCallback()
{
    if (stateDirty)
        updateFromState();

    // Volatile state
    if (sourceSampler.isPresetModified() != presetModifiedLabel.isVisible())
        presetModifiedLabel.setVisible (sourceSampler.isPresetModified());
    if (fxPanel.isVisible())
    {
        const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
        fxPanel.updateLive (sourceSampler.getFxInputLevelDb(), sourceSampler.getCompressorInputLevelDb(), sourceSampler.getCompressorGainReductionDb(),
                            sourceSampler.getCurrentBpm(), lastFxUpdateTime > 0.0 ? juce::jmin (0.2, now - lastFxUpdateTime) : 0.0);
        lastFxUpdateTime = now;
    }
    const auto voices = sourceSampler.getVoicesInfo();
    voicesComponent.setVoices (voices);
    {
        const auto tempoSource = sourceSampler.getTempoSource();
        if (! bpmSlider.isMouseButtonDown() && ! bpmSlider.hasKeyboardFocus (true))
            bpmSlider.setValue (sourceSampler.getCurrentBpm(), juce::dontSendNotification);
        bpmSlider.setEnabled (tempoSource != SourceSampler::TempoSource::host);
        const juce::String source = tempoSource == SourceSampler::TempoSource::link ? "Link"
                                    : tempoSource == SourceSampler::TempoSource::host ? "host" : "";
        if (source != bpmSourceLabel.getText())
        {
            bpmSourceLabel.setText (source, juce::dontSendNotification);
            resized();  // "BPM" moves up to make room for the source
        }
    }
    std::map<juce::String, int> activeVoicesPerSound;
    std::vector<float> playheads;
    for (const auto& voice : voices)
    {
        if (! voice.active)
            continue;
        activeVoicesPerSound[voice.soundUUID] += 1;
        if (voice.soundUUID == soundEditor.getSoundUUID())
            playheads.push_back (voice.playPosition);
    }
    soundList.setActiveVoices (activeVoicesPerSound);
    if (macrosStrip.isShowing())
        macrosStrip.update();  // Values can change from host automation
    soundEditor.setPlayheads (playheads);
    soundEditor.updateModulatorScopes();
    levelMeters.setLevels (sourceSampler.getOutputLevels());
    {
        // CPU load (every frame) and memory (once per second, it is a system call)
        const double now = juce::Time::getMillisecondCounterHiRes();
        if (now - lastMemoryCheckTime > 1000.0)
        {
            lastMemoryCheckTime = now;
            memoryBytes = SourceSystemStats::getProcessMemoryBytes();
        }
        systemMeter.setValues (sourceSampler.getCpuLoad(), memoryBytes);
    }
    searchPanel.setPreviewState ((int) sourceSampler.getPreviewState());
    if (searchPanel.isShowing())
        searchPanel.updatePlayingPreviews (sourceSampler.getPlayingPreviews());

    queryLoadingIndicator.setActive (sourceSampler.isQueryingSounds());
}

bool SourceNativeEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (const auto& file : files)
        if (SourceSound::fileLocationIsSupportedAudioFileFormat (juce::File (file)))
            return true;
    return false;
}

void SourceNativeEditor::filesDropped (const juce::StringArray& files, int, int)
{
    isDraggingFiles = false;
    repaint();
    int numAdded = 0;
    for (const auto& path : files)
    {
        juce::File file (path);
        if (! SourceSound::fileLocationIsSupportedAudioFileFormat (file))
            continue;
        // Parameters of ACTION_ADD_SOUND: soundID, name, user, license, previewURL, localFilePath, format, sizeBytes, slices, midiNotes, midiRootNote
        sendAction (ACTION_ADD_SOUND, { "-1", SourceActionSender::sanitize (file.getFileNameWithoutExtension()), "", "", "",
                                        file.getFullPathName(), file.getFileExtension().removeCharacters ("."),
                                        juce::String (file.getSize()), "", "", "-1" });
        numAdded += 1;
    }
    if (numAdded > 0)
    {
        // Lay out notes for all sounds (including the new ones)
        const int layout = getPresetState().getProperty (SourceIDs::noteLayoutType, SourceDefaults::noteLayoutType);
        sendAction (ACTION_REAPPLY_LAYOUT, { juce::String (layout) });
    }
}

void SourceNativeEditor::updateMappingEditor()
{
    // The notes of the sound being edited (and its index in the list, for its colour)
    const auto uuid = soundList.getEditingMapping();
    const auto& items = soundList.getItems();
    for (size_t i = 0; i < items.size(); ++i)
        if (uuid.isNotEmpty() && items[i].uuid == uuid)
        {
            const auto preset = sourceSampler.state.getChildWithName (SourceIDs::PRESET);
            const auto sound = preset.getChildWithProperty (SourceIDs::uuid, uuid);
            juce::BigInteger notes;
            notes.parseString (sound.getProperty (SourceIDs::midiNotes, SourceDefaults::midiNotes).toString(), 16);
            mappingEditor.setSound (uuid, (int) i, notes);
            return;
        }
    mappingEditor.setSound ({}, -1, {});
}

bool SourceNativeEditor::isKeyboardShown() const
{
    return showKeyboardButton.getToggleState() || soundList.getEditingMapping().isNotEmpty();
}

void SourceNativeEditor::updateSectionVisibility()
{
    showMacrosButton.setTooltip (showMacrosButton.getToggleState() ? "Hide macros" : "Show macros");
    showKeyboardButton.setTooltip (showKeyboardButton.getToggleState() ? "Hide keyboard" : "Show keyboard");
    macrosStrip.setVisible (showMacrosButton.getToggleState());
    const bool keyboardShown = isKeyboardShown();
    keyboard.setVisible (keyboardShown);
    keyboardLayoutRow.setVisible (keyboardShown);
    if (! getLocalBounds().isEmpty())
        resized();
}

void SourceNativeEditor::scrollKeyboardToMappedNotes()
{
    // Start at the C at or below the lowest mapped note
    juce::BigInteger all;
    for (const auto& notes : lastNotesOfSounds)
        all |= notes;
    const int lowest = all.findNextSetBit (0);
    const int firstKey = lowest >= 0 ? lowest - (lowest % 12) : 24;
    if (keyboard.getLowestVisibleKey() != firstKey)
        keyboard.setLowestVisibleKey (firstKey);
}

void SourceNativeEditor::paint (juce::Graphics& g)
{
    g.fillAll (SourceColours::background);
}

void SourceNativeEditor::paintOverChildren (juce::Graphics& g)
{
    if (isDraggingFiles)
    {
        g.setColour (SourceColours::accent.withAlpha (0.15f));
        g.fillRect (getLocalBounds());
        g.setColour (SourceColours::accent);
        g.drawRect (getLocalBounds(), 3);
        g.setFont (juce::Font (juce::FontOptions (20.0f, juce::Font::bold)));
        g.drawText ("Drop audio files to add them as sounds", getLocalBounds(), juce::Justification::centred);
    }
}

void SourceNativeEditor::resized()
{
    // Lay out the UI at (at least) a minimum logical size, and scale it down if the available area is smaller
    const auto area = getLocalBounds();
    const bool portrait = area.getHeight() > area.getWidth();
    const float minWidth = portrait ? 740.0f : 1160.0f;
    const float minHeight = portrait ? 980.0f : 740.0f;
    const float scale = juce::jmin (1.0f, (float) area.getWidth() / minWidth, (float) area.getHeight() / minHeight);
    content.setTransform (juce::AffineTransform::scale (scale));
    content.setBounds (0, 0, juce::roundToInt ((float) area.getWidth() / scale), juce::roundToInt ((float) area.getHeight() / scale));
    layoutContent (content.getLocalBounds(), portrait);
}

void SourceNativeEditor::layoutContent (juce::Rectangle<int> bounds, bool portrait)
{
    auto b = bounds.reduced (8);

    // Header: logo and title on the left, tabs on the right, voices and output meters in the centre
    auto header = b.removeFromTop (44);
    const auto& logo = logoImage.getImage();
    const float logoAspect = logo.isValid() ? (float) logo.getWidth() / (float) logo.getHeight() : 1.0f;
    logoImage.setBounds (header.removeFromLeft (juce::roundToInt ((float) header.getHeight() * logoAspect)));
    header.removeFromLeft (8);
    const auto& title = titleImage.getImage();
    const float titleAspect = title.isValid() ? (float) title.getWidth() / (float) title.getHeight() : 3.0f;
    titleImage.setBounds (header.removeFromLeft (juce::roundToInt ((float) (header.getHeight() - 10) * titleAspect)).reduced (0, 5));
    // Right side: tabs, mute button, output meters (vertical) and the CPU/memory meter
    systemMeter.setBounds (header.removeFromRight (46).withSizeKeepingCentre (46, 26));
    header.removeFromRight (8);
    levelMeters.setBounds (header.removeFromRight (16).withSizeKeepingCentre (16, 36));
    header.removeFromRight (8);
    muteButton.setBounds (header.removeFromRight (30).withSizeKeepingCentre (30, 30));
    header.removeFromRight (10);
    showKeyboardButton.setBounds (header.removeFromRight (30).withSizeKeepingCentre (30, 30));
    header.removeFromRight (4);
    showMacrosButton.setBounds (header.removeFromRight (30).withSizeKeepingCentre (30, 30));
    header.removeFromRight (10);
    const auto tabButtons = getTabButtons();
    const int tabWidth = 44;  // Icons
    auto tabs = header.removeFromRight ((int) tabButtons.size() * tabWidth).withSizeKeepingCentre ((int) tabButtons.size() * tabWidth, 28);
    for (auto* button : tabButtons)
        button->setBounds (tabs.removeFromLeft (tabWidth));
    // Tempo: centred between the voices and the tabs (laid out below, once the voices are placed)
    header.removeFromRight (10);
    const int bpmWidth = 116;
    auto bpmReserved = header.removeFromRight (bpmWidth);
    // Preset controls after the title, in two rows: slots (with previous/next) and name with the save buttons
    header.removeFromLeft (12);
    {
        // All the space not needed by the voices (see below), up to 320 px
        const int voicesGroupWidth = 8 * 17 + 6 + 2 * 20 + 20;
        auto presetArea = header.removeFromLeft (juce::jlimit (180, 400, header.getWidth() - voicesGroupWidth));
        auto row1 = presetArea.removeFromTop (20);
        auto row2 = presetArea.removeFromBottom (20);
        previousPresetButton.setBounds (row1.removeFromLeft (22));
        nextPresetButton.setBounds (row1.removeFromRight (22));
        row1.reduce (2, 0);
        presetSlotsCombo.setBounds (row1);
        saveToPresetButton.setBounds (row2.removeFromRight (66));
        row2.removeFromRight (2);
        savePresetButton.setBounds (row2.removeFromRight (44));
        presetModifiedLabel.setBounds (row2.removeFromRight (14));
        row2.removeFromRight (2);
        presetNameEditor.setBounds (row2);
    }
    // Voices (with the buttons to change their number) in the remaining space, centred in the window if possible
    header.removeFromRight (10);
    header.removeFromLeft (10);
    {
        const int buttonsWidth = 2 * 20;
        const int voicesWidth = juce::jmin (header.getWidth() - buttonsWidth - 6, 8 * 17);
        const int groupWidth = voicesWidth + 6 + buttonsWidth;
        auto group = juce::Rectangle<int> (groupWidth, header.getHeight()).withCentre (bounds.getCentre().withY (header.getCentreY()));
        if (! header.contains (group))
            group = group.withCentre (header.getCentre());
        voicesComponent.setBounds (group.removeFromLeft (voicesWidth));
        group.removeFromLeft (6);
        auto buttons = group.withSizeKeepingCentre (buttonsWidth, 20);
        fewerVoicesButton.setBounds (buttons.removeFromLeft (20));
        moreVoicesButton.setBounds (buttons);
        // Tempo centred in the space between the voice buttons and the tabs
        const int gapStart = moreVoicesButton.getRight();
        const int gapEnd = bpmReserved.getRight();
        auto bpmArea = juce::Rectangle<int> (bpmWidth, bpmReserved.getHeight())
                           .withCentre ({ (gapStart + gapEnd) / 2, bpmReserved.getCentreY() });
        bpmArea = bpmArea.withX (juce::jlimit (gapStart + 4, juce::jmax (gapStart + 4, gapEnd - bpmWidth), bpmArea.getX()));
        bpmSlider.setBounds (bpmArea.removeFromRight (84).withSizeKeepingCentre (84, 24));
        // "BPM" and below it the tempo source (Link or host), if any
        auto labels = bpmArea.withSizeKeepingCentre (bpmArea.getWidth(), 30);
        if (bpmSourceLabel.getText().isEmpty())
            bpmLabel.setBounds (labels);
        else
        {
            bpmLabel.setBounds (labels.removeFromTop (15));
            bpmSourceLabel.setBounds (labels);
        }
    }
    b.removeFromTop (8);

   #if JUCE_IOS
    const int keyboardHeight = 140;  // Bigger keys for touch
    const int keyboardLayoutRowHeight = 48;
   #else
    const int keyboardHeight = 64;
    const int keyboardLayoutRowHeight = keyboardHeight / 2;
   #endif
    if (isKeyboardShown())
    {
        keyboard.setBounds (b.removeFromBottom (keyboardHeight));
        mappingEditor.setBounds (keyboard.getBounds());
        keyboardLayoutRow.setBounds (b.removeFromBottom (keyboardLayoutRowHeight));  // Room for keys with several sounds (stacked bands)
        {
            // As many keys as fit with a comfortable key width (bigger on touch screens); the arrows scroll through all
            // the 128 notes, and the keyboard scrolls to the lowest mapped note when the mapping changes
           #if JUCE_IOS
            const float targetKeyWidth = 56.0f;  // Wide enough for fingers
           #else
            const float targetKeyWidth = 18.0f;
           #endif
            const int numWhiteKeys = juce::jlimit (15, 52, juce::roundToInt ((float) keyboard.getWidth() / targetKeyWidth));
            keyboard.setKeyWidth ((float) keyboard.getWidth() / (float) numWhiteKeys);
            scrollKeyboardToMappedNotes();
        }
        b.removeFromBottom (8);
    }

    // Macros at the top of all the tabs
    const int gap = 8;
    if (showMacrosButton.getToggleState())
    {
        macrosStrip.setBounds (b.removeFromTop (MacrosStrip::preferredHeight));
        b.removeFromTop (gap);
    }

    // The other tabs use all the space between the macros and the keyboard
    searchPanel.setBounds (b);
    fxPanel.setBounds (b);
    settingsPanel->setBounds (b);

    // General tab. Landscape: the quick search card and the list of sounds on the left, the sound editor (full height)
    // on the right. Portrait: the quick search card, then the list of sounds and the sound editor.
    juce::Rectangle<int> listArea, editorArea;
    if (portrait)
    {
        querySoundsCard.setBounds (b.removeFromTop (getQueryCardHeight (b.getWidth())));
        b.removeFromTop (gap);
        listArea = b.removeFromTop (juce::jmin (240, b.getHeight() / 3));
        b.removeFromTop (gap);
        editorArea = b;
    }
    else
    {
        auto left = b.removeFromLeft (juce::jlimit (410, 470, b.getWidth() / 3));
        b.removeFromLeft (gap);
        editorArea = b;
        querySoundsCard.setBounds (left.removeFromTop (getQueryCardHeight (left.getWidth())));
        left.removeFromTop (gap);
        listArea = left;
    }
    soundList.setBounds (listArea);
    soundEditor.setBounds (editorArea);

    const int rowHeight = 22;
    const int rowGap = 5;

    // Query card content
    {
        // Query (with the loading indicator) and number of sounds, length, license and note layout, acoustic filters, buttons
        const int labelWidth = 86;
        auto titleRow = querySoundsCard.getLocalBounds().reduced (10, 6).removeFromTop (20).withSizeKeepingCentre (querySoundsCard.getWidth() - 20, 16);
        queryFreesoundLogo.setBounds (titleRow.removeFromRight (queryFreesoundLogo.getWidthForHeight (16)));
        auto c = querySoundsCard.getContentBounds();
        auto row = c.removeFromTop (rowHeight);
        queryLabel.setBounds (row.removeFromLeft (46));
        numSoundsSlider.setBounds (row.removeFromRight (86));
        numSoundsLabel.setBounds (row.removeFromRight (74));
        row.removeFromRight (6);
        queryLoadingIndicator.setBounds (row.removeFromRight (rowHeight));
        row.removeFromRight (4);
        queryEditor.setBounds (row);
        c.removeFromTop (rowGap);
        row = c.removeFromTop (rowHeight);
        lengthLabel.setBounds (row.removeFromLeft (labelWidth));
        minLengthSlider.setBounds (row.removeFromLeft (96));
        lengthToLabel.setBounds (row.removeFromLeft (24));
        maxLengthSlider.setBounds (row.removeFromLeft (96));
        c.removeFromTop (rowGap);
        row = c.removeFromTop (rowHeight);
        queryLicenseLabel.setBounds (row.removeFromLeft (52));
        queryLicenseCombo.setBounds (row.removeFromLeft (juce::jmin (150, (row.getWidth() - 82) / 2)));
        row.removeFromLeft (8);
        layoutLabel.setBounds (row.removeFromLeft (74));
        noteLayoutCombo.setBounds (row.removeFromLeft (juce::jmin (150, row.getWidth())));
        c.removeFromTop (rowGap + 2);
        const int filtersHeight = layoutAcousticFilterRows (queryAcousticFilters, c, queryAcousticFiltersPerRow, false);
        layoutAcousticFilterRows (queryAcousticFilters, c.removeFromTop (filtersHeight), queryAcousticFiltersPerRow, true);
        c.removeFromTop (rowGap + 2);
        row = c.removeFromTop (rowHeight);
        const int buttonWidth = (row.getWidth() - 6) / 2;
        replaceAllButton.setBounds (row.removeFromLeft (buttonWidth));
        row.removeFromLeft (6);
        replaceRandomlyButton.setBounds (row);
    }

}
