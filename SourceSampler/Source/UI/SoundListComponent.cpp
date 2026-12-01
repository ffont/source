/*
  ==============================================================================

    SoundListComponent.cpp

  ==============================================================================
*/

#include "SoundListComponent.h"


static juce::String describeMappedNotes (const juce::BigInteger& notes, int& numMappedNotes)
{
    numMappedNotes = notes.countNumberOfSetBits();
    if (numMappedNotes == 0)
        return "no notes";
    auto noteName = [] (int n) { return juce::MidiMessage::getMidiNoteName (n, true, true, 3); };
    const int lowest = notes.findNextSetBit (0);
    const int highest = notes.getHighestBit();
    if (numMappedNotes == 1)
        return noteName (lowest);
    if (highest - lowest + 1 == numMappedNotes)
        return noteName (lowest) + " to " + noteName (highest);
    return juce::String (numMappedNotes) + " notes (" + noteName (lowest) + " to " + noteName (highest) + ")";
}


SoundListItem SoundListItem::fromState (const juce::ValueTree& soundState)
{
    SoundListItem item;
    item.uuid = soundState.getProperty (SourceIDs::uuid).toString();
    item.loaded = soundState.getProperty (SourceIDs::allSoundsLoaded, false);
    item.willBeDeleted = soundState.getProperty (SourceIDs::willBeDeleted, false);
    item.findingSimilar = soundState.getProperty (SourceIDs::findingSimilar, false);
    item.muted = soundState.getProperty (SourceIDs::muted, false);

    // Files are relative to the data location (stored in the root of the state)
    const juce::File dataLocation (soundState.getRoot().getProperty (SourceIDs::sourceDataLocation).toString());
    bool sizeKnown = true;
    juce::int64 sizeSum = 0;
    float progressSum = 0.0f;
    for (const auto& child : soundState)
    {
        if (! child.hasType (SourceIDs::SOUND_SAMPLE))
            continue;
        if (item.numSamples == 0)
        {
            item.name = child.getProperty (SourceIDs::name).toString();
            item.username = child.getProperty (SourceIDs::username).toString();
            item.license = child.getProperty (SourceIDs::license).toString();
            item.soundId = child.getProperty (SourceIDs::soundId, -1);
            item.rootNote = child.getProperty (SourceIDs::midiRootNote, -1);
            item.fromFreesound = (bool) child.getProperty (SourceIDs::soundFromFreesound, false) && item.soundId > 0;
        }
        // Size of what is downloaded: the file in disk if available, otherwise the original file size when the
        // original file will be downloaded (the size of previews is not known until they are downloaded)
        const auto filePath = child.getProperty (SourceIDs::filePath).toString();
        const auto file = (filePath.isNotEmpty() && dataLocation != juce::File()) ? dataLocation.getChildFile (filePath) : juce::File();
        if ((bool) child.getProperty (SourceIDs::downloadCompleted, false) && file.existsAsFile())
            sizeSum += file.getSize();
        else if (! (bool) child.getProperty (SourceIDs::usesPreview, true) && (int) child.getProperty (SourceIDs::filesize, -1) > 0)
            sizeSum += (int) child.getProperty (SourceIDs::filesize);
        else
            sizeKnown = false;

        if ((bool) child.getProperty (SourceIDs::localFileMissing, false))
        {
            item.numMissingLocalFiles += 1;
            progressSum += 100.0f;
        }
        else if ((bool) child.getProperty (SourceIDs::downloadFailed, false))
        {
            item.numFailedDownloads += 1;
            progressSum += 100.0f;
        }
        else
        {
            progressSum += (float) child.getProperty (SourceIDs::downloadProgress, 0.0f);
        }
        item.numSamples += 1;
    }
    item.downloadProgress = item.numSamples > 0 ? progressSum / (float) item.numSamples : 0.0f;
    item.downloaded = item.numSamples > 0 && item.downloadProgress >= 100.0f;
    item.downloadSizeBytes = (sizeKnown && item.numSamples > 0) ? sizeSum : -1;
    if (item.numSamples > 1)
        item.name << " (+" << (item.numSamples - 1) << " samples)";

    juce::BigInteger notes;
    notes.parseString (soundState.getProperty (SourceIDs::midiNotes, SourceDefaults::midiNotes).toString(), 16);
    item.notesDescription = describeMappedNotes (notes, item.numMappedNotes);
    return item;
}


//==============================================================================
class SoundListComponent::RowComponent : public juce::Component
{
public:
    explicit RowComponent (SoundListComponent& o) : owner (o)
    {
        for (auto* b : { &playStopButton, &mappingButton, &muteButton, &removeButton })
            addAndMakeVisible (b);
        mappingButton.setTooltip ("Edit the notes of this sound: click or tap keys of the keyboard to add or remove them (click again to finish)");
        mappingButton.onClick = [this] { owner.setEditingMapping (owner.editingMappingUUID == item.uuid ? juce::String() : item.uuid); };
        muteButton.onClick = [this] { owner.actions.send (ACTION_SET_SOUND_MUTED, { item.uuid, item.muted ? "0" : "1" }); };
        addChildComponent (retryButton);
        retryButton.setTooltip ("Retry downloading");
        retryButton.onClick = [this] { owner.actions.send (ACTION_RETRY_SOUND_DOWNLOADS, { item.uuid }); };
        // Play, or stop while the sound plays
        playStopButton.onClick = [this] { owner.actions.send (numActiveVoices > 0 ? ACTION_STOP_SOUND : ACTION_PLAY_SOUND, { item.uuid }); };
        removeButton.onClick = [this] { owner.actions.send (ACTION_REMOVE_SOUND, { item.uuid }); };
        setInterceptsMouseClicks (true, true);
    }

    void update (int newRow, bool selected)
    {
        row = newRow;
        isSelected = selected;
        isAllSoundsRow = (row == 0);
        if (! isAllSoundsRow && row - 1 < (int) owner.items.size())
            item = owner.items[(size_t) (row - 1)];
        else
            item = {};
        for (auto* b : { &playStopButton, &mappingButton, &muteButton, &removeButton })
            b->setVisible (! isAllSoundsRow);
        mappingButton.setToggleState (! isAllSoundsRow && owner.editingMappingUUID == item.uuid, juce::dontSendNotification);
        muteButton.setIcon (item.muted ? IconButton::Icon::speakerMuted : IconButton::Icon::speaker);
        muteButton.setTooltip (item.muted ? "Unmute this sound" : "Mute this sound");
        // Sounds can't be played until they are downloaded and loaded (or if some file could not be downloaded)
        const bool canPlay = item.loaded && item.numFailedDownloads == 0 && item.numMissingLocalFiles == 0;
        playStopButton.setEnabled (canPlay);
        const bool showRetry = ! isAllSoundsRow && item.numFailedDownloads > 0;
        if (retryButton.isVisible() != showRetry)
        {
            retryButton.setVisible (showRetry);
            resized();
        }
        auto it = owner.activeVoices.find (item.uuid);
        numActiveVoices = it != owner.activeVoices.end() ? it->second : 0;
        playStopButton.setIcon (numActiveVoices > 0 ? IconButton::Icon::stop : IconButton::Icon::play);
        playStopButton.setTooltip (numActiveVoices > 0 ? "Stop" : "Play");
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        auto bounds = getLocalBounds().reduced (0, 1).toFloat();
        g.setColour (isSelected ? SourceColours::control.brighter (0.15f) : SourceColours::card);
        g.fillRoundedRectangle (bounds, 4.0f);

        // Download/loading progress, drawn as the background of the row: the filled part grows while the sound's files
        // are downloaded, then the whole row stays dimly filled while the audio is being decoded and loaded
        if (! isAllSoundsRow && ! item.loaded && ! item.willBeDeleted)
        {
            const float progress = juce::jlimit (0.0f, 1.0f, item.downloadProgress / 100.0f);
            const bool downloading = progress < 1.0f;
            juce::Graphics::ScopedSaveState saveState (g);
            juce::Path clip;
            clip.addRoundedRectangle (bounds, 4.0f);
            g.reduceClipRegion (clip);
            g.setColour (SourceColours::accent.withAlpha (downloading ? 0.28f : 0.16f));
            g.fillRect (bounds.withWidth (bounds.getWidth() * (downloading ? progress : 1.0f)));
        }
        if (isSelected)
        {
            g.setColour (SourceColours::accent);
            g.drawRoundedRectangle (bounds.reduced (0.5f), 4.0f, 1.0f);
        }

        auto content = getLocalBounds().reduced (8, 4);
        content.removeFromRight ((retryButton.isVisible() ? 5 : 4) * 26 + 4);

        if (isAllSoundsRow)
        {
            g.setColour (SourceColours::text);
            g.setFont (juce::Font (juce::FontOptions (14.0f, juce::Font::bold)));
            g.drawText ("All sounds (" + juce::String ((int) owner.items.size()) + ")", content, juce::Justification::centredLeft);
            return;
        }

        // The colour of the sound (the same as in the keyboard layout row), as a bar on the left that lights up
        // (wider and brighter) while the sound plays
        const auto soundColour = SourceColours::voiceColour (row - 1);
        const bool playing = numActiveVoices > 0;
        g.setColour (playing ? soundColour.brighter (0.3f) : soundColour.withAlpha (0.8f));
        g.fillRoundedRectangle (bounds.withWidth (playing ? 6.0f : 4.0f).withTrimmedTop (3.0f).withTrimmedBottom (3.0f), 2.0f);
        content.removeFromLeft (6);

        auto topLine = content.removeFromTop (content.getHeight() / 2);
        // Title in orange while the sound has not been downloaded
        g.setColour (item.willBeDeleted ? SourceColours::dimText : (item.downloaded ? SourceColours::text : juce::Colour (0xfff0a040)));
        g.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
        g.drawText (juce::String (row) + ". " + (item.name.isNotEmpty() ? item.name : "(no name)"), topLine, juce::Justification::centredLeft, true);

        g.setFont (juce::Font (juce::FontOptions (11.0f)));
        g.setColour (SourceColours::dimText);
        // Details: "by <user> - <notes> - <size>", followed by the download/loading status in parentheses
        juce::StringArray detailParts;
        if (item.username.isNotEmpty())
            detailParts.add ("by " + item.username);
        detailParts.add (item.notesDescription);
        if (item.downloadSizeBytes >= 0)
            detailParts.add (juce::String ((double) item.downloadSizeBytes / (1024.0 * 1024.0), 2) + " MB");
        juce::String status;
        auto statusColour = SourceColours::dimText;
        if (item.findingSimilar)
        {
            status = "(finding a similar sound...)";
            statusColour = SourceColours::accent;
        }
        else if (item.numMissingLocalFiles > 0)
        {
            // Local files can't be downloaded, so there is no retry button
            status = item.numSamples > 1 && item.numMissingLocalFiles < item.numSamples
                         ? "(" + juce::String (item.numMissingLocalFiles) + " of " + juce::String (item.numSamples) + " local files missing)"
                         : juce::String ("(no local file)");
            statusColour = juce::Colour (0xffe07a7a);
        }
        else if (item.numFailedDownloads > 0)
        {
            status = item.numSamples > 1 ? "(" + juce::String (item.numFailedDownloads) + " of " + juce::String (item.numSamples) + " samples failed downloading)"
                                         : juce::String ("(failed downloading)");
            statusColour = juce::Colour (0xffe07a7a);
        }
        else if (! item.loaded)
        {
            status = item.downloadProgress >= 100.0f ? juce::String ("(loading...)")
                                                     : "(downloading " + juce::String (juce::roundToInt (item.downloadProgress)) + "%)";
        }
        const juce::Font detailsFont (juce::FontOptions (11.0f));
        juce::AttributedString details;
        details.setWordWrap (juce::AttributedString::none);
        details.setJustification (juce::Justification::centredLeft);
        details.append (detailParts.joinIntoString (" - "), detailsFont, SourceColours::dimText);
        if (status.isNotEmpty())
            details.append ("  " + status, detailsFont, statusColour);
        juce::Graphics::ScopedSaveState clip (g);
        g.reduceClipRegion (content);
        details.draw (g, content.toFloat());
    }

    void resized() override
    {
        auto b = getLocalBounds().reduced (6, 0);
        auto buttons = b.removeFromRight (5 * 26).withSizeKeepingCentre (5 * 26, 22);
        if (retryButton.isVisible())
            retryButton.setBounds (buttons.removeFromLeft (24));
        buttons.removeFromLeft (2);
        buttons = buttons.removeFromRight (4 * 26 - 2);
        playStopButton.setBounds (buttons.removeFromLeft (24));
        buttons.removeFromLeft (2);
        mappingButton.setBounds (buttons.removeFromLeft (24));
        buttons.removeFromLeft (2);
        muteButton.setBounds (buttons.removeFromLeft (24));
        buttons.removeFromLeft (2);
        removeButton.setBounds (buttons.removeFromLeft (24));
    }

    void mouseDown (const juce::MouseEvent&) override
    {
        owner.listBox.selectRow (row);
    }

private:
    SoundListComponent& owner;
    int row = -1;
    bool isSelected = false;
    bool isAllSoundsRow = false;
    int numActiveVoices = 0;
    SoundListItem item;
    IconButton retryButton { "Retry", IconButton::Icon::retry };
    IconButton muteButton { "Mute", IconButton::Icon::speaker };
    IconButton playStopButton { "Play", IconButton::Icon::play };
    IconButton mappingButton { "Edit notes", IconButton::Icon::piano };
    IconButton removeButton { "Remove", IconButton::Icon::trash };
};


//==============================================================================
SoundListComponent::SoundListComponent (SourceActionSender actionSender) : actions (std::move (actionSender))
{
    listBox.setRowHeight (40);
    listBox.setColour (juce::ListBox::outlineColourId, juce::Colours::transparentBlack);
    listBox.selectRow (0);
    addAndMakeVisible (listBox);

    clearAllButton.setTooltip ("Remove all the sounds of the preset");
    clearAllButton.onClick = [this] { actions.send (ACTION_CLEAR_ALL_SOUNDS); };
    addAndMakeVisible (clearAllButton);
    replaceAllSimilarButton.setTooltip ("Replace every sound from Freesound with a similar one (keeping its settings)");
    replaceAllSimilarButton.onClick = [this] { replaceAllBySimilarity(); };
    addAndMakeVisible (replaceAllSimilarButton);
    recomputeLayoutButton.setTooltip ("Map the notes to the sounds again (contiguous ranges, interleaved, or all sounds to all notes)");
    recomputeLayoutButton.onClick = [this] { showRecomputeLayoutMenu(); };
    addAndMakeVisible (recomputeLayoutButton);
    copyAttributionButton.setTooltip ("Copy the attribution of the sounds of the preset (name, author, link and license) to the clipboard");
    copyAttributionButton.onClick = [this]
    {
        const auto text = SourceHelpers::getAttributionText (lastPresetState);
        juce::SystemClipboard::copyTextToClipboard (text);
        copyAttributionButton.setButtonText (text.isEmpty() ? "None" : "Copied!");  // "None": no sounds from Freesound
        juce::Timer::callAfterDelay (1500, [safe = juce::Component::SafePointer<SoundListComponent> (this)]
        {
            if (safe != nullptr)
                safe->copyAttributionButton.setButtonText ("Attribution");
        });
    };
    addAndMakeVisible (copyAttributionButton);
    addChildComponent (layoutWarningIcon);

   #if JUCE_IOS
    emptyLabel.setText ("No sounds loaded. Search for sounds on Freesound above.", juce::dontSendNotification);
   #else
    emptyLabel.setText ("No sounds loaded. Search for sounds on Freesound above, or drop audio files here.", juce::dontSendNotification);
   #endif
    emptyLabel.setJustificationType (juce::Justification::centred);
    emptyLabel.setColour (juce::Label::textColourId, SourceColours::dimText);
    emptyLabel.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (emptyLabel);
}

SoundListComponent::~SoundListComponent()
{
    listBox.setModel (nullptr);
}

void SoundListComponent::updateFromState (const juce::ValueTree& presetState)
{
    lastPresetState = presetState;
    // Stop editing the notes of a sound that was removed
    if (editingMappingUUID.isNotEmpty() && ! presetState.getChildWithProperty (SourceIDs::uuid, editingMappingUUID).isValid())
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<SoundListComponent> (this)] { if (safe != nullptr) safe->setEditingMapping ({}); });
    const juce::String previouslySelected = getSelectedSoundUUID();
    int previouslySelectedIndex = -1;
    for (size_t i = 0; i < items.size(); ++i)
        if (items[i].uuid == previouslySelected)
            previouslySelectedIndex = (int) i;
    const size_t previousNumItems = items.size();
    std::vector<SoundListItem> newItems;
    for (const auto& child : presetState)
        if (child.hasType (SourceIDs::SOUND))
            newItems.push_back (SoundListItem::fromState (child));

    const bool structureChanged = newItems.size() != items.size()
        || ! std::equal (newItems.begin(), newItems.end(), items.begin(),
                         [] (const SoundListItem& a, const SoundListItem& b) { return a.uuid == b.uuid; });
    items = std::move (newItems);
    emptyLabel.setVisible (items.empty());
    replaceAllSimilarButton.setEnabled (std::any_of (items.begin(), items.end(), [] (const SoundListItem& item)
                                                     { return item.fromFreesound && ! item.findingSimilar && ! item.willBeDeleted; }));

    // Sounds not assigned to any note (e.g. after editing the notes): a warning next to "Recompute layout" (notes with
    // no sound are fine, e.g. gaps between the sounds)
    juce::StringArray soundsWithoutNotes;
    for (size_t i = 0; i < items.size(); ++i)
        if (! items[i].willBeDeleted && items[i].numMappedNotes == 0)
            soundsWithoutNotes.add (juce::String ((int) i + 1));
    const bool showWarning = ! soundsWithoutNotes.isEmpty();
    layoutWarningIcon.setMessage (soundsWithoutNotes.size() == 1
                                      ? "Sound " + soundsWithoutNotes[0] + " is not assigned to any note"
                                      : "Sounds " + soundsWithoutNotes.joinIntoString (", ") + " are not assigned to any note");
    if (showWarning != layoutWarningIcon.isVisible())
        layoutWarningIcon.setVisible (showWarning);
    listBox.updateContent();

    if (structureChanged)
    {
        // Keep the selection. A sound replaced by another one in its place (e.g. by a similar sound, which gets a new
        // UUID) stays selected; otherwise, if the sound is gone, "All sounds" is selected.
        auto toSelect = previouslySelected;
        const bool gone = std::none_of (items.begin(), items.end(), [&] (const SoundListItem& item) { return item.uuid == previouslySelected; });
        if (gone && previouslySelectedIndex >= 0 && items.size() == previousNumItems)
            toSelect = items[(size_t) previouslySelectedIndex].uuid;
        selectSound (toSelect);
    }
    listBox.repaint();
}

void SoundListComponent::setEditingMapping (const juce::String& soundUUID)
{
    if (soundUUID == editingMappingUUID)
        return;
    editingMappingUUID = soundUUID;
    listBox.updateContent();
    listBox.repaint();
    if (onEditingMappingChanged)
        onEditingMappingChanged (editingMappingUUID);
}

void SoundListComponent::setActiveVoices (const std::map<juce::String, int>& activeVoicesPerSound)
{
    if (activeVoicesPerSound == activeVoices)
        return;
    activeVoices = activeVoicesPerSound;
    listBox.updateContent();
    listBox.repaint();
}

juce::String SoundListComponent::getSelectedSoundUUID() const
{
    const int row = listBox.getSelectedRow();
    if (row >= 1 && row - 1 < (int) items.size())
        return items[(size_t) (row - 1)].uuid;
    return {};
}

void SoundListComponent::selectSound (const juce::String& uuid)
{
    int row = 0;
    for (size_t i = 0; i < items.size(); ++i)
        if (items[i].uuid == uuid && uuid.isNotEmpty())
            row = (int) i + 1;
    if (listBox.getSelectedRow() != row)
        listBox.selectRow (row);
}

juce::Component* SoundListComponent::refreshComponentForRow (int rowNumber, bool isRowSelected, juce::Component* existing)
{
    if (rowNumber >= getNumRows())
    {
        delete existing;
        return nullptr;
    }
    auto* row = dynamic_cast<RowComponent*> (existing);
    if (row == nullptr)
    {
        delete existing;
        row = new RowComponent (*this);
    }
    row->update (rowNumber, isRowSelected);
    return row;
}

void SoundListComponent::selectedRowsChanged (int)
{
    if (onSelectionChanged != nullptr)
        onSelectionChanged (getSelectedSoundUUID());
}

void SoundListComponent::paint (juce::Graphics&) {}

void SoundListComponent::showRecomputeLayoutMenu()
{
    juce::PopupMenu menu;
    menu.setLookAndFeel (&getLookAndFeel());  // The same style as the other menus (the default look and feel otherwise)
    menu.addItem (NOTE_MAPPING_TYPE_CONTIGUOUS + 1, "Contiguous (a range of notes per sound)");
    menu.addItem (NOTE_MAPPING_TYPE_INTERLEAVED + 1, "Interleaved (consecutive notes, different sounds)");
    menu.addItem (NOTE_MAPPING_TYPE_ALL_LAYERED + 1, "All sounds to all notes (every note plays all the sounds)");
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&recomputeLayoutButton),
                        [safe = juce::Component::SafePointer<SoundListComponent> (this)] (int result)
                        {
                            if (safe != nullptr && result > 0)
                                safe->actions.send (ACTION_REAPPLY_LAYOUT, { juce::String (result - 1) });
                        });
}

void SoundListComponent::replaceAllBySimilarity()
{
    // Each sound from Freesound (not being replaced already) is replaced by a similar one, keeping its settings
    for (const auto& item : items)
        if (item.fromFreesound && ! item.findingSimilar && ! item.willBeDeleted)
            actions.send (ACTION_REPLACE_SOUND_WITH_SIMILAR, { item.uuid });
}

void SoundListComponent::resized()
{
    // Buttons at the bottom (and the note mapping warning above them)
    auto b = getLocalBounds();
    auto buttons = b.removeFromBottom (24);
    // Clear, Replace (all by similarity), Layout (and its warning), Attribution: equal widths in the space available
    const int gap = 4, warningWidth = 22;
    const int width = juce::jmin (120, (buttons.getWidth() - 3 * gap - warningWidth - gap) / 4);
    clearAllButton.setBounds (buttons.removeFromLeft (width));
    buttons.removeFromLeft (gap);
    replaceAllSimilarButton.setBounds (buttons.removeFromLeft (width));
    buttons.removeFromLeft (gap);
    recomputeLayoutButton.setBounds (buttons.removeFromLeft (width));
    layoutWarningIcon.setBounds (buttons.removeFromLeft (warningWidth));
    buttons.removeFromLeft (gap);
    copyAttributionButton.setBounds (buttons.removeFromLeft (width));
    b.removeFromBottom (6);
    listBox.setBounds (b);
    emptyLabel.setBounds (b.withTrimmedTop (listBox.getRowHeight()).reduced (10));
}
