/*
  ==============================================================================

    NativeEditor.h

    Native JUCE editor for SOURCE. It reads the sampler state (ValueTree)
    directly and controls the sampler through the same action messages used by
    the other UIs (see defines_source.h).

  ==============================================================================
*/

#pragma once

#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "SourceLookAndFeel.h"
#include "FreesoundLogo.h"
#include "PressureKeyboard.h"
#include "KeyboardLayoutRow.h"
#include "KeyboardMappingEditor.h"
#include "SoundListComponent.h"
#include "SoundEditorComponent.h"
#include "MacrosStrip.h"
#include "FxPanel.h"
#include "SearchPanel.h"
#include "AcousticFilterComponent.h"
#include "SettingsPanel.h"


/** Shows the RMS level of each output channel. */
class LevelMetersComponent : public juce::Component,
                             public juce::SettableTooltipClient
{
public:
    void setLevels (const std::vector<float>& newLevels);
    void paint (juce::Graphics& g) override;

private:
    std::vector<float> levels;
};


/** Very small CPU and memory meter: the audio processing load (a bar) and the memory used by the app. */
class SystemMeterComponent : public juce::Component,
                             public juce::SettableTooltipClient
{
public:
    /** cpuLoad: proportion of the audio block time used (0..1, more when overloaded); memoryBytes: -1 if unknown. */
    void setValues (double newCpuLoad, juce::int64 newMemoryBytes);
    void paint (juce::Graphics& g) override;

private:
    double cpuLoad = 0.0;
    juce::int64 memoryBytes = -1;
};


/** Shows which voices are active. */
class VoicesComponent : public juce::Component,
                        public juce::SettableTooltipClient
{
public:
    void setVoices (const std::vector<SourceSampler::VoiceInfo>& voices);
    void paint (juce::Graphics& g) override;

private:
    std::vector<bool> activeVoices;
};


/** Combo box that asks for its items to be refreshed right before showing its popup. */
class PresetSlotsComboBox : public juce::ComboBox
{
public:
    std::function<void()> onPopupOpening;
    void showPopup() override
    {
        if (onPopupOpening != nullptr)
            onPopupOpening();
        juce::ComboBox::showPopup();
    }
};


class SourceNativeEditor : public juce::AudioProcessorEditor,
                           public juce::FileDragAndDropTarget,
                           private juce::ValueTree::Listener,
                           private juce::Timer
{
public:
    explicit SourceNativeEditor (SourceSamplerAudioProcessor&);
    ~SourceNativeEditor() override;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { isDraggingFiles = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { isDraggingFiles = false; repaint(); }
    void filesDropped (const juce::StringArray& files, int x, int y) override;

private:
    void sendAction (const juce::String& actionName, const juce::StringArray& parameters = {});
    void updateFromState();
    void timerCallback() override;
    enum class Tab { general, search, fx, settings };
    void showTab (Tab tab);
    void runQuery (const juce::String& queryActionName);
    juce::ValueTree getPresetState() const { return sourceSampler.state.getChildWithName (SourceIDs::PRESET); }
    void layoutContent (juce::Rectangle<int> bounds, bool portrait);

    // Preset slots (0-127, the file of slot N is "N.xml" in the presets folder)
    void refreshPresetSlots();
    juce::String getPresetSlotText (int index) const;
    void showSaveToMenu();
    void savePresetTo (int index);
    std::array<juce::String, NUM_PRESET_SLOTS> presetSlotNames;
    std::array<juce::Time, NUM_PRESET_SLOTS> presetSlotModificationTimes;
    std::array<bool, NUM_PRESET_SLOTS> presetSlotUsed {};
    int lastPresetIndexShown = -2;
    juce::String lastPresetNameShown;
    juce::String lastPresetUUIDShown;  // To know when a new preset was loaded

    // ValueTree::Listener: changes are coalesced and the UI is refreshed in the timer callback
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override { stateDirty = true; }
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override { stateDirty = true; }
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override { stateDirty = true; }
    void valueTreeChildOrderChanged (juce::ValueTree&, int, int) override { stateDirty = true; }
    void valueTreeRedirected (juce::ValueTree&) override { stateDirty = true; }

    SourceSamplerAudioProcessor& audioProcessor;
    SourceSampler& sourceSampler;
    SourceLookAndFeel lookAndFeel;
    juce::TooltipWindow tooltipWindow { this, 600 };
    SourceActionSender actions;
    bool stateDirty = true;
    
    // All the UI lives in this component, which is laid out at a minimum logical size and scaled down to fit
    // small screens (iPad, AUv3 hosts with small windows)
    juce::Component content;
    bool isDraggingFiles = false;

    // Header
    juce::ImageComponent titleImage, logoImage;
    LoadingIndicator queryLoadingIndicator;  // Shown while a quick search query runs
    IconTabButton generalTabButton { "General", IconTabButton::Icon::general }, searchTabButton { "Search", IconTabButton::Icon::search },
                  fxTabButton { "FX", IconTabButton::Icon::fx }, settingsTabButton { "Settings", IconTabButton::Icon::settings };
    std::vector<juce::TextButton*> getTabButtons();
    Tab currentTab = Tab::general;

    // Preset controls (in the header)
    PresetSlotsComboBox presetSlotsCombo;
    juce::TextEditor presetNameEditor;
    juce::Label presetModifiedLabel { {}, "*" };  // Shown when the preset has unsaved changes
    double lastFxUpdateTime = 0.0;  // For the animations of the FX visualizations
    juce::TextButton savePresetButton { "Save" }, saveToPresetButton { "Save to..." };
    IconButton previousPresetButton { "Previous preset", IconButton::Icon::previous };
    IconButton nextPresetButton { "Next preset", IconButton::Icon::next };
    VoicesComponent voicesComponent;
    juce::TextButton fewerVoicesButton { "-" }, moreVoicesButton { "+" };
    void changeNumVoices (int delta);
    TouchSafeSlider bpmSlider;  // Tempo (global setting, or the Ableton Link session tempo when Link is on)
    juce::Label bpmLabel, bpmSourceLabel;  // "BPM" and the tempo source below it (Link or host)
    void bpmChanged();

    // Quick search ("get new sounds" for the whole preset)
    CardComponent querySoundsCard { "Quick search" };
    FreesoundLogo queryFreesoundLogo;
    juce::Label queryLabel, numSoundsLabel, lengthLabel, lengthToLabel, layoutLabel, queryLicenseLabel;
    juce::ComboBox queryLicenseCombo;
    juce::OwnedArray<AcousticFilterComponent> queryAcousticFilters;
    juce::String getQueryExtraFilter() const;  // License and acoustic properties
    int getQueryCardHeight (int cardWidth);
    static constexpr int queryAcousticFiltersPerRow = 7;  // All in one row (names above the squares)
    juce::TextEditor queryEditor;
    TouchSafeSlider numSoundsSlider, minLengthSlider, maxLengthSlider;
    juce::ComboBox noteLayoutCombo;
    juce::TextButton replaceAllButton { "Replace all with query" };
    juce::TextButton replaceRandomlyButton { "Replace all randomly" };

    // Output meters (in the header)
    LevelMetersComponent levelMeters;
    SystemMeterComponent systemMeter;
    double lastMemoryCheckTime = 0.0;
    juce::int64 memoryBytes = -1;
    IconButton muteButton { "Mute output", IconButton::Icon::speaker };
    // Show/hide the macros strip and the keyboard (in the header, saved in the global settings)
    IconButton showMacrosButton { "Hide macros", IconButton::Icon::knob };
    IconButton showKeyboardButton { "Hide keyboard", IconButton::Icon::piano };
    void updateSectionVisibility();
    bool isKeyboardShown() const;  // Shown, or the notes of a sound are being edited (on the keyboard)

    // Sounds
    SoundListComponent soundList;
    SoundEditorComponent soundEditor;
    MacrosStrip macrosStrip;  // At the top of the General tab

    // Other tabs
    SearchPanel searchPanel;
    FxPanel fxPanel;
    std::unique_ptr<SettingsPanel> settingsPanel;  // MIDI settings, device settings (standalone app) and Link (iPad)

    // Keyboard
    PressureKeyboard keyboard;  // Sliding a key up gives pressure (polyphonic aftertouch)
    KeyboardLayoutRow keyboardLayoutRow { keyboard };  // Sounds mapped to each key (with "Show layout")
    KeyboardMappingEditor mappingEditor { keyboard };  // Over the keyboard while the notes of a sound are edited
    std::vector<juce::BigInteger> lastNotesOfSounds;
    void scrollKeyboardToMappedNotes();
    void updateMappingEditor();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SourceNativeEditor)
};
