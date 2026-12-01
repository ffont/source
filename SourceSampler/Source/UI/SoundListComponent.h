/*
  ==============================================================================

    SoundListComponent.h

    List of the sounds loaded in the sampler. The first row ("All sounds") is
    used to edit the parameters of all sounds at once.

  ==============================================================================
*/

#pragma once

#include <JuceHeader.h>
#include "SoundDetails.h"
#include "CCLicenseIcons.h"
#include "SourceLookAndFeel.h"


/** A snapshot of the information about a sound that the list needs (taken from the state). */
struct SoundListItem
{
    juce::String uuid;
    juce::String name;
    juce::String username;
    juce::String license;
    int soundId = -1;
    float downloadProgress = 0.0f;  // 0-100 (failed downloads count as finished)
    int numFailedDownloads = 0;
    int numMissingLocalFiles = 0;     // Samples using local files which are not in this device
    bool downloaded = false;          // All files are available (downloaded or local)
    juce::int64 downloadSizeBytes = -1;  // Size of the downloaded files (-1 if unknown)
    bool loaded = false;
    bool willBeDeleted = false;
    bool fromFreesound = false;       // (first sample) can be replaced by similar sounds
    bool findingSimilar = false;
    bool muted = false;
    int numSamples = 0;
    int rootNote = -1;
    int numMappedNotes = 0;
    juce::String notesDescription;
    SoundDetails details;  // As in the sound panel (without "preview quality")

    static SoundListItem fromState (const juce::ValueTree& soundState);
};


class SoundListComponent : public juce::Component,
                           private juce::ListBoxModel
{
public:
    explicit SoundListComponent (SourceActionSender actionSender);
    ~SoundListComponent() override;

    /** Refreshes the list from the PRESET ValueTree. */
    void updateFromState (const juce::ValueTree& presetState);

    /** Number of active voices for each sound UUID (to highlight sounds being played). */
    void setActiveVoices (const std::map<juce::String, int>& activeVoicesPerSound);

    /** UUID of the selected sound, or empty if "All sounds" is selected. */
    juce::String getSelectedSoundUUID() const;
    void selectSound (const juce::String& uuid);
    int getNumSounds() const { return (int) items.size(); }
    const std::vector<SoundListItem>& getItems() const { return items; }

    std::function<void (const juce::String& selectedUUID)> onSelectionChanged;
    /** The sound whose notes are being edited on the keyboard (empty if none): the piano button of its row. */
    void setEditingMapping (const juce::String& soundUUID);
    const juce::String& getEditingMapping() const { return editingMappingUUID; }
    std::function<void (const juce::String& soundUUID)> onEditingMappingChanged;


    void resized() override;
    void paint (juce::Graphics& g) override;

private:
    class RowComponent;

    int getNumRows() override { return (int) items.size() + 1; }
    void paintListBoxItem (int, juce::Graphics&, int, int, bool) override {}
    juce::Component* refreshComponentForRow (int rowNumber, bool isRowSelected, juce::Component* existingComponentToUpdate) override;
    void selectedRowsChanged (int lastRowSelected) override;

    SourceActionSender actions;
    std::vector<SoundListItem> items;
    std::map<juce::String, int> activeVoices;
    juce::ListBox listBox { "Sounds", this };
    // Short texts with icons (so that they fit next to each other)
    IconTextButton clearAllButton { "Clear", [] (juce::Graphics& g, juce::Rectangle<float> r) { drawTrashIcon (g, r.expanded (0.0f, 2.0f)); } };
    IconTextButton recomputeLayoutButton { "Layout", [] (juce::Graphics& g, juce::Rectangle<float> r) { drawPianoIcon (g, r); } };
    IconTextButton replaceAllSimilarButton { "Replace", [] (juce::Graphics& g, juce::Rectangle<float> r) { drawSimilarIcon (g, r.expanded (0.0f, 2.0f)); } };
    IconTextButton copyAttributionButton { "Attribution", [] (juce::Graphics& g, juce::Rectangle<float> r) { drawCopyIcon (g, r.expanded (0.0f, 2.0f)); } };
    void replaceAllBySimilarity();
    juce::String editingMappingUUID;
    juce::ValueTree lastPresetState;  // For the attribution
    /** Warning symbol shown next to "Recompute layout" when some sounds are not assigned to any note: its message is
        the tooltip (hover) and is also shown in a bubble when it is clicked/tapped (touch screens have no tooltips). */
    class WarningIcon : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        WarningIcon() { setMouseCursor (juce::MouseCursor::PointingHandCursor); }

        void setMessage (const juce::String& newMessage)
        {
            message = newMessage;
            setTooltip (message);
        }

        void mouseUp (const juce::MouseEvent& e) override
        {
            auto* top = getTopLevelComponent();
            if (top == nullptr || ! getLocalBounds().contains (e.getPosition()))
                return;
            bubble = std::make_unique<juce::BubbleMessageComponent> (300);
            bubble->setColour (juce::BubbleComponent::backgroundColourId, SourceColours::card.brighter (0.1f));
            bubble->setColour (juce::BubbleComponent::outlineColourId, SourceColours::warning);
            top->addChildComponent (*bubble);
            juce::AttributedString text;
            text.append (message, juce::Font (juce::FontOptions (14.0f)), SourceColours::text);
            bubble->showAt (top->getLocalArea (this, getLocalBounds()), text, 4000, true, false);
        }

        void paint (juce::Graphics& g) override
        {
            auto b = getLocalBounds().toFloat().withSizeKeepingCentre (18.0f, 16.0f);
            juce::Path triangle;
            triangle.addTriangle (b.getCentreX(), b.getY(), b.getRight(), b.getBottom(), b.getX(), b.getBottom());
            g.setColour (SourceColours::warning);
            g.fillPath (triangle);
            g.setColour (SourceColours::background);
            g.setFont (juce::Font (juce::FontOptions (12.0f, juce::Font::bold)));
            g.drawText ("!", b.withTrimmedTop (4.0f), juce::Justification::centred);
        }

    private:
        juce::String message;
        std::unique_ptr<juce::BubbleMessageComponent> bubble;
    };
    WarningIcon layoutWarningIcon;
    void showRecomputeLayoutMenu();
    juce::Label emptyLabel;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SoundListComponent)
};
