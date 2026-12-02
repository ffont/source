/*
  ==============================================================================

    SearchPanel.cpp

  ==============================================================================
*/

#include "SearchPanel.h"
#include <numeric>
#include "AcousticFilterComponent.h"
#include <climits>

namespace
{
    constexpr int rowHeight = 22;
    const juce::StringArray maxResultsOptions { "50", "100", "150", "300", "600" };

    void setupLabel (juce::Label& label, const juce::String& text, juce::Component& parent)
    {
        label.setText (text, juce::dontSendNotification);
        label.setColour (juce::Label::textColourId, SourceColours::dimText);
        label.setFont (juce::Font (juce::FontOptions (12.0f)));
        parent.addAndMakeVisible (label);
    }

    void setupNumberSlider (juce::Slider& slider, double min, double max, double interval, double value, juce::Component& parent)
    {
        slider.setSliderStyle (juce::Slider::IncDecButtons);
        slider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 44, 20);
        slider.setRange (min, max, interval);
        slider.setValue (value, juce::dontSendNotification);
        slider.setIncDecButtonsMode (juce::Slider::incDecButtonsDraggable_Vertical);
        parent.addAndMakeVisible (slider);
    }

    juce::String formatDuration (double seconds)
    {
        return juce::String (seconds, seconds < 10.0 ? 2 : 1) + " s";
    }

    juce::String formatSize (juce::int64 bytes)
    {
        return bytes >= 1024 * 1024 ? juce::String ((double) bytes / (1024.0 * 1024.0), 1) + " MB"
                                    : juce::String (juce::roundToInt ((double) bytes / 1024.0)) + " KB";
    }
}


//==============================================================================
/** "Add" button in the last column of the table. */
class SearchPanel::AddButtonCell : public juce::Component
{
public:
    explicit AddButtonCell (SearchPanel& o) : owner (o)
    {
        button.setTooltip ("Add to preset");
        button.onClick = [this] { owner.addResultToPreset (index); };
        addAndMakeVisible (button);
    }
    void update (int resultIndex, bool inPreset)
    {
        index = resultIndex;
        button.setButtonText (inPreset ? "Add again" : "Add");
    }
    void resized() override { button.setBounds (getLocalBounds().reduced (4, 3)); }

private:
    SearchPanel& owner;
    juce::TextButton button;
    int index = -1;
};


//==============================================================================
//==============================================================================
SearchPanel::SearchPanel (FreesoundSearch& s, SourceActionSender actionSender, std::function<juce::ValueTree()> presetGetter)
    : search (s), actions (std::move (actionSender)), getPreset (std::move (presetGetter)), searchCard ("Search Freesound"),
      selectedCard (juce::String())
{
    const auto& lastOptions = search.getLastOptions();

    addAndMakeVisible (searchCard);
    searchCard.addAndMakeVisible (freesoundLogo);
    queryEditor.setTextToShowWhenEmpty ("Search sounds (e.g. \"piano\", \"metal hit\", \"rain\")", SourceColours::dimText);
    queryEditor.setText (lastOptions.query, false);
    queryEditor.onReturnKey = [this] { runSearch(); };
    searchCard.addAndMakeVisible (queryEditor);
    searchButton.onClick = [this] { runSearch(); };
    searchCard.addAndMakeVisible (searchButton);

    setupLabel (licenseLabel, "License", searchCard);
    // Ids are FreesoundSearchOptions::License + 1 ("Allow commercial" is CC0 + CC BY)
    licenseCombo.addItem ("Any license", 1);
    licenseCombo.addItem ("CC0 only", 2);
    licenseCombo.addItem ("Allow commercial", 3);
    licenseCombo.setTooltip ("License of the sounds. Allow commercial: CC0 and Attribution (CC BY), which allow any use, including commercial (CC BY requires crediting the author)");
    licenseCombo.setSelectedId ((int) lastOptions.license + 1, juce::dontSendNotification);
    searchCard.addAndMakeVisible (licenseCombo);

    setupLabel (durationLabel, "Duration (s)", searchCard);
    setupNumberSlider (minDurationSlider, 0.0, 300.0, 0.1, lastOptions.minDuration, searchCard);
    setupLabel (durationToLabel, "to", searchCard);
    durationToLabel.setJustificationType (juce::Justification::centred);
    setupNumberSlider (maxDurationSlider, 0.0, 300.0, 0.1, lastOptions.maxDuration > 0.0f ? lastOptions.maxDuration : 0.5, searchCard);
    maxDurationSlider.setTooltip ("Maximum duration (0 for no maximum)");

    setupLabel (maxResultsLabel, "Results", searchCard);
    for (int i = 0; i < maxResultsOptions.size(); ++i)
        maxResultsCombo.addItem (maxResultsOptions[i], i + 1);
    maxResultsCombo.setSelectedId (juce::jmax (1, maxResultsOptions.indexOf (juce::String (lastOptions.maxResults)) + 1), juce::dontSendNotification);
    maxResultsCombo.setTooltip ("Maximum number of sounds to get (the map takes longer to compute with more sounds)");
    searchCard.addAndMakeVisible (maxResultsCombo);

    for (auto* b : { &listViewButton, &mapViewButton })
    {
        b->setColour (juce::TextButton::buttonOnColourId, SourceColours::accent.darker (0.3f));
        searchCard.addAndMakeVisible (b);
    }
    for (int i = 0; i < FreesoundSearchOptions::getAcousticPropertyNames().size(); ++i)
    {
        auto* filter = acousticFilters.add (new AcousticFilterComponent (FreesoundSearchOptions::getAcousticPropertyNames()[i]));
        filter->setLevel (lastOptions.acousticLevels[(size_t) i]);
        searchCard.addAndMakeVisible (filter);
    }
    addFilterButton.setTooltip ("Add a filter on any Freesound field (audio descriptors, category, BPM, loopable, ...)");
    addFilterButton.onClick = [this] { addCustomFilter ({}); };
    searchCard.addAndMakeVisible (addFilterButton);
    for (const auto& filter : lastOptions.customFilters)
        addCustomFilter (filter);
    listViewButton.onClick = [this] { showMap (false); };
    mapViewButton.onClick = [this] { showMap (true); };

    statusLabel.setColour (juce::Label::textColourId, SourceColours::dimText);
    statusLabel.setJustificationType (juce::Justification::centredRight);
    searchCard.addAndMakeVisible (statusLabel);

    // Results table
    auto& header = table.getHeader();
    const int sortable = juce::TableHeaderComponent::defaultFlags;
    header.addColumn ({}, colourColumn, 26, 26, 26, juce::TableHeaderComponent::notResizableOrSortable);
    header.addColumn ("Name", nameColumn, 330, 120, 1000, sortable);
    header.addColumn ("User", userColumn, 150, 60, 400, sortable);
    header.addColumn ("License", licenseColumn, 76, 50, 200, sortable);  // Icons only
    header.addColumn ("Format", formatColumn, 70, 50, 100, sortable);
    header.addColumn ("Duration", durationColumn, 80, 60, 120, sortable);
    header.addColumn ("Size", sizeColumn, 80, 50, 120, sortable);
    header.addColumn ({}, addColumn, 96, 96, 96, juce::TableHeaderComponent::notResizableOrSortable);
    header.setStretchToFitActive (true);
    header.setColour (juce::TableHeaderComponent::backgroundColourId, SourceColours::control);
    header.setColour (juce::TableHeaderComponent::textColourId, SourceColours::text);
    header.setColour (juce::TableHeaderComponent::outlineColourId, SourceColours::background);
    table.setModel (this);
    table.setRowHeight (30);
    table.setColour (juce::ListBox::backgroundColourId, SourceColours::card);
    table.setColour (juce::ListBox::outlineColourId, SourceColours::control);
    table.setOutlineThickness (1);
    addChildComponent (table);
    map.onSoundClicked = [this] (int index) { selectResult (index, true); };
    map.onStopAllSounds = [this] { actions.send (ACTION_PLAY_SOUND_FILE_FROM_PATH, { "" }); };
    map.onSoundAuditioned = [this] (int index)
    {
        if (const auto* result = getResult (index))
            if (result->previewURL.isNotEmpty())
                actions.send (ACTION_PLAY_HOVER_PREVIEW, { result->previewURL });
    };
    addAndMakeVisible (map);

    // Selected sound
    addAndMakeVisible (selectedCard);
    selectedNameLabel.setFont (juce::Font (juce::FontOptions (15.0f, juce::Font::bold)));
    selectedCard.addAndMakeVisible (selectedNameLabel);
    selectedDetailsLabel.setColour (juce::Label::textColourId, SourceColours::dimText);
    selectedCard.addAndMakeVisible (selectedDetailsLabel);
    previewStatusLabel.setJustificationType (juce::Justification::centredRight);
    previewStatusLabel.setFont (juce::Font (juce::FontOptions (12.0f)));
    selectedCard.addAndMakeVisible (previewStatusLabel);
    playButton.onClick = [this] { selectResult (selectedIndex, true); };
    stopButton.onClick = [this] { actions.send (ACTION_PLAY_SOUND_FILE_FROM_PATH, { "" }); };
    addButton.onClick = [this] { addResultToPreset (selectedIndex); };
    addSelectionButton.setTooltip ("Add the selected sounds to the preset");
    addSelectionButton.onClick = [this] { addSelectionToPreset (false); };
    replacePresetButton.setTooltip ("Remove all the sounds of the preset and add the selected sounds");
    replacePresetButton.onClick = [this] { addSelectionToPreset (true); };
    clearSelectionButton.onClick = [this] { setSelection ({}); };
    // Adding to the preset is the main action (green, like "Add to preset" of a sound), clearing the selection is pink
    addSelectionButton.setColour (juce::TextButton::buttonColourId, SourceColours::accent.darker (0.3f));
    replacePresetButton.setColour (juce::TextButton::buttonColourId, SourceColours::accent.darker (0.3f));
    clearSelectionButton.setColour (juce::TextButton::buttonColourId, SourceColours::logoPink.darker (0.3f));
    for (auto* b : { &addSelectionButton, &replacePresetButton, &clearSelectionButton })
        selectedCard.addChildComponent (b);
    randomSelectButton.setTooltip ("Select this number of random sounds from the results");
    randomSelectButton.onClick = [this] { selectRandomly ((int) randomCountSlider.getValue()); };
    addChildComponent (randomSelectButton);
    setupNumberSlider (randomCountSlider, 1, 128, 1, 16, *this);
    randomCountSlider.setTooltip ("Number of sounds to select randomly");
    randomCountSlider.setVisible (false);
    map.onSoundToggled = [this] (int index) { toggleInSelection (index); };
    map.onSoundsSelectedInRectangle = [this] (const std::set<int>& indices)
    {
        auto newSelection = selection;
        newSelection.insert (indices.begin(), indices.end());
        setSelection (newSelection);
    };
    addButton.setColour (juce::TextButton::buttonColourId, SourceColours::accent.darker (0.3f));
    replaceButton.setTooltip ("Replace the audio of a sound of the preset with this one (keeping its settings)");
    replaceButton.onClick = [this] { showReplaceMenu(); };
    for (auto* c : std::initializer_list<juce::Component*> { &playButton, &stopButton, &addButton, &replaceButton })
        selectedCard.addAndMakeVisible (c);

    search.addChangeListener (this);
    changeListenerCallback (nullptr);
    showMap (true);
}

SearchPanel::~SearchPanel()
{
    search.removeChangeListener (this);
}

void SearchPanel::runSearch()
{
    FreesoundSearchOptions options;
    options.query = queryEditor.getText().trim();
    options.license = (FreesoundSearchOptions::License) juce::jmax (0, licenseCombo.getSelectedId() - 1);
    options.minDuration = (float) minDurationSlider.getValue();
    options.maxDuration = (float) maxDurationSlider.getValue();
    options.maxResults = maxResultsOptions[juce::jmax (0, maxResultsCombo.getSelectedId() - 1)].getIntValue();
    for (int i = 0; i < acousticFilters.size(); ++i)
        options.acousticLevels[(size_t) i] = acousticFilters[i]->getLevel();
    for (auto* filter : customFilters)
        options.customFilters.push_back (filter->getFilter());
    search.search (options);
}

void SearchPanel::showMap (bool shouldShowMap)
{
    mapVisible = shouldShowMap;
    map.setVisible (mapVisible);
    table.setVisible (! mapVisible);
    for (auto* c : std::initializer_list<juce::Component*> { &randomSelectButton, &randomCountSlider })
        c->setVisible (mapVisible && results != nullptr && ! results->empty());
    mapViewButton.setToggleState (mapVisible, juce::dontSendNotification);
    listViewButton.setToggleState (! mapVisible, juce::dontSendNotification);
    if (! mapVisible && selectedIndex >= 0)
        table.scrollToEnsureRowIsOnscreen (indexToRow (selectedIndex));
}

void SearchPanel::changeListenerCallback (juce::ChangeBroadcaster*)
{
    statusLabel.setText (search.getStatusMessage(), juce::dontSendNotification);
    if (! queryEditor.hasKeyboardFocus (true) && queryEditor.getText().trim() != search.getLastOptions().query)
        queryEditor.setText (search.getLastOptions().query, false);
    const bool busy = search.getStatus() == FreesoundSearch::Status::searching || search.getStatus() == FreesoundSearch::Status::projecting;
    statusLabel.setColour (juce::Label::textColourId, search.getStatus() == FreesoundSearch::Status::error ? SourceColours::warning
                                                      : (busy ? SourceColours::accent : SourceColours::dimText));
    auto newResults = search.getResults();
    if (newResults != results)
    {
        results = newResults;
        selectedIndex = -1;
        // Previews are downloaded as "preview-<last part of the URL>" (see SourceSampler::previewFile)
        resultIndexByPreviewFile.clear();
        if (results != nullptr)
            for (int i = 0; i < (int) results->size(); ++i)
                resultIndexByPreviewFile["preview-" + (*results)[(size_t) i].previewURL.fromLastOccurrenceOf ("/", false, false)] = i;
        selection.clear();
        map.setMultiSelection ({});
        for (auto* c : std::initializer_list<juce::Component*> { &randomSelectButton, &randomCountSlider })
            c->setVisible (mapVisible && results != nullptr && ! results->empty());  // Over the map only
        map.setResults (results);
        map.setAnimation (search.getMapAnimation());
        updateRowOrder();
        table.updateContent();
        table.deselectAllRows();
        table.scrollToEnsureRowIsOnscreen (0);
        updateSelectedSoundInfo();
    }
}

const FreesoundSearchResult* SearchPanel::getResult (int index) const
{
    if (results == nullptr || index < 0 || index >= (int) results->size())
        return nullptr;
    return &(*results)[(size_t) index];
}

int SearchPanel::rowToIndex (int row) const
{
    return (row >= 0 && row < (int) rowOrder.size()) ? rowOrder[(size_t) row] : -1;
}

int SearchPanel::indexToRow (int index) const
{
    for (size_t row = 0; row < rowOrder.size(); ++row)
        if (rowOrder[row] == index)
            return (int) row;
    return -1;
}

void SearchPanel::updateRowOrder()
{
    rowOrder.clear();
    if (results == nullptr)
        return;
    for (int i = 0; i < (int) results->size(); ++i)
        rowOrder.push_back (i);
    if (sortColumn <= 0)
        return;
    const auto& r = *results;
    std::stable_sort (rowOrder.begin(), rowOrder.end(), [this, &r] (int a, int b)
    {
        const auto& x = r[(size_t) (sortForwards ? a : b)];
        const auto& y = r[(size_t) (sortForwards ? b : a)];
        switch (sortColumn)
        {
            case nameColumn:     return x.name.compareNatural (y.name) < 0;
            case userColumn:     return x.username.compareIgnoreCase (y.username) < 0;
            case durationColumn: return x.duration < y.duration;
            case licenseColumn:  return SourceHelpers::getShortLicenseName (x.license) < SourceHelpers::getShortLicenseName (y.license);
            case formatColumn:   return x.format < y.format;
            case sizeColumn:     return x.filesize < y.filesize;
            default:             return false;
        }
    });
}

void SearchPanel::selectResult (int index, bool play)
{
    const auto* result = getResult (index);
    if (result == nullptr)
        return;
    selectedIndex = index;
    map.setSelectedIndex (index);
    const int row = indexToRow (index);
    if (row >= 0 && table.getSelectedRow() != row)
        table.selectRow (row, true, true);
    updateSelectedSoundInfo();
    if (play && result->previewURL.isNotEmpty())
        actions.send (ACTION_PLAY_SOUND_FILE_FROM_PATH, { result->previewURL });
}

void SearchPanel::updatePlayingPreviews (const std::vector<SourceSampler::PlayingPreview>& previews)
{
    std::vector<SoundMapComponent::PlayingSound> playing;
    for (const auto& preview : previews)
    {
        auto it = resultIndexByPreviewFile.find (preview.fileName);
        if (it == resultIndexByPreviewFile.end() || preview.scope == nullptr)
            continue;
        // The last samples (only the half of the buffer that the audio thread isn't writing)
        constexpr int numSamples = SourceSampler::PreviewScope::size / 2;
        const auto count = preview.scope->count.load (std::memory_order_acquire);
        if (count < (uint32_t) numSamples)
            continue;
        SoundMapComponent::PlayingSound sound;
        sound.index = it->second;
        float sumOfSquares = 0.0f;
        for (int k = 0; k < numSamples; ++k)
        {
            const float sample = preview.scope->getSample (count - (uint32_t) numSamples + (uint32_t) k);
            sumOfSquares += sample * sample;
            if (k % 2 == 0)  // 256 points around the circle
                sound.samples.push_back (sample);
        }
        sound.level = std::sqrt (sumOfSquares / (float) numSamples);
        playing.push_back (std::move (sound));
    }
    map.setPlayingSounds (std::move (playing));
    map.advanceAnimations();
}

void SearchPanel::sendAddSound (const FreesoundSearchResult& result)
{
    // Parameters of ACTION_ADD_SOUND: soundID, name, user, license, previewURL, localFilePath, format, sizeBytes, slices, midiNotes, midiRootNote
    actions.send (ACTION_ADD_SOUND, { juce::String (result.id), SourceActionSender::sanitize (result.name), SourceActionSender::sanitize (result.username),
                                      result.license, result.previewURL, "", result.format, juce::String ((int) juce::jmin ((juce::int64) INT_MAX, result.filesize)),
                                      result.getOnsetTimesAsStrings().joinIntoString (","), "", "-1" });
}

void SearchPanel::toggleInSelection (int index)
{
    if (getResult (index) == nullptr)
        return;
    auto newSelection = selection;
    if (newSelection.count (index) > 0)
        newSelection.erase (index);
    else
        newSelection.insert (index);
    setSelection (newSelection);
}

void SearchPanel::setSelection (std::set<int> indices)
{
    selection = std::move (indices);
    map.setMultiSelection (selection);
    updateSelectedSoundInfo();
    resized();
}

void SearchPanel::selectRandomly (int numSounds)
{
    if (results == nullptr || results->empty())
        return;
    std::vector<int> indices ((size_t) results->size());
    std::iota (indices.begin(), indices.end(), 0);
    for (size_t i = indices.size() - 1; i > 0; --i)  // Shuffle
        std::swap (indices[i], indices[(size_t) random.nextInt ((int) i + 1)]);
    indices.resize ((size_t) juce::jmin (numSounds, (int) indices.size()));
    setSelection (std::set<int> (indices.begin(), indices.end()));
}

void SearchPanel::addSelectionToPreset (bool replace)
{
    if (selection.empty())
        return;
    if (replace)
        actions.send (ACTION_CLEAR_ALL_SOUNDS);
    int numAdded = 0;
    for (int index : selection)
        if (const auto* result = getResult (index))
        {
            sendAddSound (*result);
            numAdded += 1;
        }
    // Lay out notes for all sounds (including the new ones)
    actions.send (ACTION_REAPPLY_LAYOUT, { juce::String ((int) getPreset().getProperty (SourceIDs::noteLayoutType, SourceDefaults::noteLayoutType)) });
    statusLabel.setText ((replace ? "Replaced the preset sounds with " : "Added ") + juce::String (numAdded) + (numAdded == 1 ? " sound" : " sounds")
                         + (replace ? juce::String() : juce::String (" to the preset")), juce::dontSendNotification);
    statusLabel.setColour (juce::Label::textColourId, SourceColours::accent);
    setSelection ({});
    updateFromState (getPreset());
    if (replace && onSoundsReplaced != nullptr)
        onSoundsReplaced ({});
}

void SearchPanel::addResultToPreset (int index)
{
    const auto* result = getResult (index);
    if (result == nullptr)
        return;
    sendAddSound (*result);
    // Lay out notes for all sounds (including the new one)
    const auto preset = getPreset();
    actions.send (ACTION_REAPPLY_LAYOUT, { juce::String ((int) preset.getProperty (SourceIDs::noteLayoutType, SourceDefaults::noteLayoutType)) });
    statusLabel.setText ("Added \"" + result->name + "\" to the preset", juce::dontSendNotification);
    statusLabel.setColour (juce::Label::textColourId, SourceColours::accent);
    updateFromState (getPreset());
}

void SearchPanel::replaceSoundWithResult (const juce::String& soundUUID, int index)
{
    const auto* result = getResult (index);
    if (result == nullptr)
        return;
    // Parameters of ACTION_REPLACE_SOUND_AUDIO: sound UUID, sound ID, name, user, license, preview URL, local file path, format, size, slices
    actions.send (ACTION_REPLACE_SOUND_AUDIO, { soundUUID, juce::String (result->id), SourceActionSender::sanitize (result->name),
                                                SourceActionSender::sanitize (result->username), result->license, result->previewURL, "",
                                                result->format, juce::String ((int) juce::jmin ((juce::int64) INT_MAX, result->filesize)),
                                                result->getOnsetTimesAsStrings().joinIntoString (",") });
    statusLabel.setText ("Replaced a sound with \"" + result->name + "\"", juce::dontSendNotification);
    statusLabel.setColour (juce::Label::textColourId, SourceColours::accent);
    updateFromState (getPreset());
    if (onSoundsReplaced != nullptr)
        onSoundsReplaced (soundUUID);
}

void SearchPanel::showReplaceMenu()
{
    // Menu with the sounds of the preset
    const auto preset = getPreset();
    juce::PopupMenu menu;
    menu.addSectionHeader ("Replace the audio of (settings are kept)");
    juce::StringArray uuids;
    for (const auto& sound : preset)
    {
        if (! sound.hasType (SourceIDs::SOUND) || (bool) sound.getProperty (SourceIDs::willBeDeleted, false))
            continue;
        uuids.add (sound.getProperty (SourceIDs::uuid).toString());
        const auto name = sound.getChildWithName (SourceIDs::SOUND_SAMPLE).getProperty (SourceIDs::name).toString();
        menu.addItem (uuids.size(), juce::String (uuids.size()) + ". " + (name.isNotEmpty() ? name : juce::String ("(no name)")));
    }
    if (uuids.isEmpty())
        menu.addItem (-1, "There are no sounds in the preset", false);
    const int index = selectedIndex;
    juce::Component::SafePointer<SearchPanel> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&replaceButton).withMaximumNumColumns (3),
                        [safe, uuids, index] (int choice)
                        {
                            if (safe != nullptr && choice > 0 && choice <= uuids.size())
                                safe->replaceSoundWithResult (uuids[choice - 1], index);
                        });
}

void SearchPanel::updateFromState (const juce::ValueTree& presetState)
{
    std::set<int> ids;
    for (const auto& sound : presetState)
        if (sound.hasType (SourceIDs::SOUND))
            for (const auto& sample : sound)
                if (sample.hasType (SourceIDs::SOUND_SAMPLE) && (bool) sample.getProperty (SourceIDs::soundFromFreesound, false))
                    ids.insert ((int) sample.getProperty (SourceIDs::soundId, -1));
    if (ids == soundIdsInPreset)
        return;
    soundIdsInPreset = ids;
    map.setHighlightedIds (ids);
    table.updateContent();
    table.repaint();
    updateSelectedSoundInfo();
}

void SearchPanel::setPreviewState (int state)
{
    if (state == previewState)
        return;
    previewState = state;
    // Values of SourceSampler::PreviewState: idle, loading, playing, failed
    stopButton.setEnabled (state == 1 || state == 2);
    if (state == 1)
    {
        previewStatusLabel.setText ("Loading preview...", juce::dontSendNotification);
        previewStatusLabel.setColour (juce::Label::textColourId, SourceColours::accent);
    }
    else if (state == 3)
    {
        previewStatusLabel.setText ("The preview could not be downloaded", juce::dontSendNotification);
        previewStatusLabel.setColour (juce::Label::textColourId, SourceColours::warning);
    }
    else
    {
        previewStatusLabel.setText ({}, juce::dontSendNotification);
    }
}

void SearchPanel::updateSelectedSoundInfo()
{
    // Several sounds selected: what to do with them
    const bool multiple = ! selection.empty();
    for (auto* c : std::initializer_list<juce::Component*> { &addSelectionButton, &replacePresetButton, &clearSelectionButton })
        c->setVisible (multiple);
    if (multiple)
    {
        for (auto* c : std::initializer_list<juce::Component*> { &playButton, &stopButton, &addButton, &replaceButton, &previewStatusLabel })
            c->setVisible (false);
        selectedNameLabel.setText (juce::String ((int) selection.size()) + (selection.size() == 1 ? " sound selected" : " sounds selected"), juce::dontSendNotification);
        selectedDetailsLabel.setText ("Shift+click or long-press sounds in the map to add or remove them from the selection", juce::dontSendNotification);
        return;
    }
    previewStatusLabel.setVisible (true);
    const auto* result = getResult (selectedIndex);
    for (auto* c : std::initializer_list<juce::Component*> { &playButton, &stopButton, &addButton, &replaceButton })
        c->setVisible (result != nullptr);
    if (result == nullptr)
    {
        selectedNameLabel.setText ({}, juce::dontSendNotification);
        selectedDetailsLabel.setText (results != nullptr && ! results->empty() ? "Click a sound to listen to it" : "", juce::dontSendNotification);
        return;
    }
    selectedNameLabel.setText (result->name, juce::dontSendNotification);
    const bool inPreset = soundIdsInPreset.count (result->id) > 0;
    juce::StringArray details { "by " + result->username, formatDuration (result->duration), SourceHelpers::getShortLicenseName (result->license),
                                result->format, formatSize (result->filesize), "#" + juce::String (result->id) };
    selectedDetailsLabel.setDetails (details, " - ", 2, result->license, inPreset ? "  (in preset)" : juce::String());
    selectedDetailsLabel.setLink (details.size() - 1, juce::URL ("https://freesound.org/s/" + juce::String (result->id) + "/"));
    addButton.setButtonText (inPreset ? "Add again" : "Add to preset");
}

//==============================================================================
int SearchPanel::getNumRows()
{
    return (int) rowOrder.size();
}

void SearchPanel::paintRowBackground (juce::Graphics& g, int row, int width, int height, bool selected)
{
    if (selected)
        g.fillAll (SourceColours::control.brighter (0.15f));
    else if (row % 2 == 1)
        g.fillAll (SourceColours::card.brighter (0.04f));
    const auto* result = getResult (rowToIndex (row));
    if (result != nullptr && soundIdsInPreset.count (result->id) > 0)
    {
        g.setColour (SourceColours::accent);
        g.fillRect (0, 0, 3, height);  // Marks sounds already in the preset
    }
    juce::ignoreUnused (width);
}

void SearchPanel::paintCell (juce::Graphics& g, int row, int columnId, int width, int height, bool)
{
    const auto* result = getResult (rowToIndex (row));
    if (result == nullptr)
        return;
    auto bounds = juce::Rectangle<int> (width, height).reduced (6, 0);
    if (columnId == colourColumn)
    {
        g.setColour (result->getColour());
        g.fillEllipse (juce::Rectangle<int> (width, height).toFloat().withSizeKeepingCentre (11.0f, 11.0f));
        return;
    }
    if (columnId == licenseColumn)
    {
        // The Creative Commons icons and the short name
        CCLicenseIcons::drawLicense (g, result->license, bounds.toFloat().reduced (0.0f, (float) height * 0.2f),
                                     juce::Font (juce::FontOptions (12.0f)), SourceColours::dimText);
        return;
    }
    juce::String text;
    switch (columnId)
    {
        case nameColumn:     text = result->name; break;
        case userColumn:     text = result->username; break;
        case durationColumn: text = formatDuration (result->duration); break;
        case formatColumn:   text = result->format; break;
        case sizeColumn:     text = formatSize (result->filesize); break;
        default: break;
    }
    const bool isName = columnId == nameColumn;
    g.setColour (isName ? SourceColours::text : SourceColours::dimText);
    g.setFont (juce::Font (juce::FontOptions (isName ? 13.0f : 12.0f, isName ? juce::Font::bold : juce::Font::plain)));
    g.drawText (text, bounds, (columnId == durationColumn || columnId == sizeColumn) ? juce::Justification::centredRight
                                                                                     : juce::Justification::centredLeft, true);
}

juce::Component* SearchPanel::refreshComponentForCell (int row, int columnId, bool, juce::Component* existing)
{
    if (columnId != addColumn)
    {
        delete existing;
        return nullptr;
    }
    auto* cell = dynamic_cast<AddButtonCell*> (existing);
    if (cell == nullptr)
    {
        delete existing;
        cell = new AddButtonCell (*this);
    }
    const int index = rowToIndex (row);
    const auto* result = getResult (index);
    cell->update (index, result != nullptr && soundIdsInPreset.count (result->id) > 0);
    return cell;
}

void SearchPanel::cellClicked (int row, int, const juce::MouseEvent&)
{
    selectResult (rowToIndex (row), true);
}

void SearchPanel::sortOrderChanged (int columnId, bool forwards)
{
    sortColumn = columnId;
    sortForwards = forwards;
    updateRowOrder();
    table.updateContent();
    if (selectedIndex >= 0)
        table.selectRow (indexToRow (selectedIndex), true, true);
    table.repaint();
}

int SearchPanel::layoutAcousticFilters (juce::Rectangle<int> area, bool apply)
{
    // As many filters per row as fit
    const int gap = 18, height = AcousticFilterComponent::squareSize + 6;
    const int perRow = juce::jmax (1, (area.getWidth() + gap) / (AcousticFilterComponent::preferredWidth + gap));
    const int numRows = (acousticFilters.size() + perRow - 1) / perRow;
    if (apply)
        for (int i = 0; i < acousticFilters.size(); ++i)
            acousticFilters[i]->setBounds (area.getX() + (i % perRow) * (AcousticFilterComponent::preferredWidth + gap),
                                           area.getY() + (i / perRow) * (height + 4), AcousticFilterComponent::preferredWidth, height);
    return numRows * (height + 4) - 4;
}

void SearchPanel::addCustomFilter (const FreesoundCustomFilter& filter)
{
    auto* component = customFilters.add (new CustomFilterComponent (filter));
    component->onReturnKey = [this] { runSearch(); };
    component->onRemove = [this, component]
    {
        // Removed after the click is handled (the button belongs to the component)
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<SearchPanel> (this), component]
        {
            if (safe != nullptr)
            {
                safe->customFilters.removeObject (component);
                safe->resized();
            }
        });
    };
    searchCard.addAndMakeVisible (component);
    resized();
}

int SearchPanel::layoutCustomFilters (juce::Rectangle<int> area, bool apply)
{
    // Two filters per row if they fit, then the add button
    const int gap = 12, filterWidth = 440;
    const int perRow = area.getWidth() >= 2 * filterWidth + gap ? 2 : 1;
    const int width = perRow == 2 ? (area.getWidth() - gap) / 2 : juce::jmin (area.getWidth(), 640);
    const int numRows = (customFilters.size() + perRow - 1) / perRow;
    if (apply)
    {
        for (int i = 0; i < customFilters.size(); ++i)
            customFilters[i]->setBounds (area.getX() + (i % perRow) * (width + gap), area.getY() + (i / perRow) * (rowHeight + 4), width, rowHeight);
        addFilterButton.setBounds (area.getX(), area.getY() + numRows * (rowHeight + 4), 110, rowHeight);
    }
    return numRows * (rowHeight + 4) + rowHeight;
}

//==============================================================================
void SearchPanel::resized()
{
    auto b = getLocalBounds();
    const int gap = 8;

    // Search controls: query, license, duration, results and view buttons in one row, acoustic properties and custom
    // filters below
    const int acousticHeight = layoutAcousticFilters ({ 0, 0, b.getWidth() - 20, 1000 }, false);
    const int customFiltersHeight = layoutCustomFilters ({ 0, 0, b.getWidth() - 20, 1000 }, false);
    searchCard.setBounds (b.removeFromTop (8 + rowHeight + 6 + acousticHeight + 6 + customFiltersHeight + 8 + 26));
    {
        auto c = searchCard.getContentBounds();
        auto row = c.removeFromTop (rowHeight);
        mapViewButton.setBounds (row.removeFromRight (56));
        row.removeFromRight (2);
        listViewButton.setBounds (row.removeFromRight (56));
        row.removeFromRight (14);
        maxResultsCombo.setBounds (row.removeFromRight (70));
        maxResultsLabel.setBounds (row.removeFromRight (50));
        row.removeFromRight (10);
        maxDurationSlider.setBounds (row.removeFromRight (92));
        durationToLabel.setBounds (row.removeFromRight (22));
        minDurationSlider.setBounds (row.removeFromRight (92));
        durationLabel.setBounds (row.removeFromRight (72));
        row.removeFromRight (10);
        licenseCombo.setBounds (row.removeFromRight (150));
        licenseLabel.setBounds (row.removeFromRight (48));
        row.removeFromRight (10);
        searchButton.setBounds (row.removeFromRight (76));
        row.removeFromRight (6);
        queryEditor.setBounds (row);
        c.removeFromTop (6);
        layoutAcousticFilters (c.removeFromTop (acousticHeight), true);
        c.removeFromTop (6);
        layoutCustomFilters (c, true);
        // Freesound logo and status in the title row of the card
        auto titleRow = searchCard.getLocalBounds().reduced (10, 6).removeFromTop (20);
        freesoundLogo.setBounds (titleRow.removeFromRight (freesoundLogo.getWidthForHeight (16)).withSizeKeepingCentre (freesoundLogo.getWidthForHeight (16), 16));
        titleRow.removeFromRight (12);
        statusLabel.setBounds (titleRow.withTrimmedLeft (160));
    }
    b.removeFromTop (gap);

    // Selected sound (or sounds) at the bottom
    selectedCard.setBounds (b.removeFromBottom (58));
    {
        auto c = selectedCard.getLocalBounds().reduced (10, 8);
        if (! selection.empty())
        {
            replacePresetButton.setBounds (c.removeFromRight (170).withSizeKeepingCentre (170, 28));
            c.removeFromRight (6);
            addSelectionButton.setBounds (c.removeFromRight (120).withSizeKeepingCentre (120, 28));
            c.removeFromRight (6);
            clearSelectionButton.setBounds (c.removeFromRight (120).withSizeKeepingCentre (120, 28));
            c.removeFromRight (10);
        }
        replaceButton.setBounds (c.removeFromRight (124).withSizeKeepingCentre (124, 28));
        c.removeFromRight (6);
        addButton.setBounds (c.removeFromRight (120).withSizeKeepingCentre (120, 28));
        c.removeFromRight (8);
        stopButton.setBounds (c.removeFromRight (28).withSizeKeepingCentre (28, 28));
        c.removeFromRight (4);
        playButton.setBounds (c.removeFromRight (28).withSizeKeepingCentre (28, 28));
        c.removeFromRight (10);
        auto top = c.removeFromTop (c.getHeight() / 2);
        previewStatusLabel.setBounds (top.removeFromRight (200));
        selectedNameLabel.setBounds (top);
        selectedDetailsLabel.setBounds (c);
    }
    b.removeFromBottom (gap);

    table.setBounds (b);
    map.setBounds (b);
    // Random selection, over the top right corner of the results
    auto randomRow = b.reduced (8).removeFromTop (rowHeight);
    randomCountSlider.setBounds (randomRow.removeFromRight (92));
    randomRow.removeFromRight (4);
    randomSelectButton.setBounds (randomRow.removeFromRight (130));
    randomSelectButton.toFront (false);
    randomCountSlider.toFront (false);
}
