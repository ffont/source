/*
  ==============================================================================

    MacrosStrip.h

    The 16 macros, at the top of all the tabs: a knob per macro with its
    name, in the colour of the sound it controls (with a dot of the colour of
    each sound it controls, piled down the knob's right side). Macros are values from 0 to 1, also exposed as plugin parameters for
    host automation ("Macro 1" to "Macro 16"), that set the sound parameters
    they are mapped to (in the sound editor's mappings, like MIDI CCs) and
    effects parameters (FX_MACRO_MAPPING children of the preset).

    - Turn a knob to change the macro (/set_macro_value).
    - The name is automatic (the parameter it controls and in how many sounds,
      or how many parameters it sets in all the sounds) unless one is given: double-click it to rename it (empty: automatic).
    - Learn: turn on "Learn", choose a macro, then move parameters of the
      sound editor (for the shown sound, or for all the sounds when "All
      sounds" is selected) or of the FX tab: each one is mapped to the macro.
      Only continuous parameters can be mapped: others show a message.
    - Right-click a knob (touch: long press) to see what the macro is mapped to
      (sound or effect, parameter and range of each mapping), change the min
      and max of each mapping, and clear mappings one by one or all of them.

  ==============================================================================
*/

#pragma once

#include <JuceHeader.h>
#include "SourceLookAndFeel.h"
#include "TouchSafeSlider.h"

class SourceSampler;


class MacrosStrip : public juce::Component
{
public:
    MacrosStrip (SourceSampler& samplerToUse, SourceActionSender actionSender);
    ~MacrosStrip() override;

    /** Reads the values, names and mappings of the macros (call it periodically: host automation changes them). */
    void update();

    /** Turns learn mode on with the given macro (debugging and tests). */
    void startLearning (int macroIndex) { learnButton.setToggleState (true, juce::dontSendNotification); setLearningMacro (macroIndex); }
    /** The macro being learnt (-1 if none). */
    int getLearningMacro() const { return learnButton.getToggleState() ? learningMacro : -1; }
    /** Learn mode: maps a parameter edited in the sound editor (sound UUID, empty for all sounds) to the macro. */
    void parameterEdited (const juce::String& soundUUID, const juce::String& parameterName);

    /** The name of a macro when it isn't renamed: the parameter it sets and in how many sounds ("Cutoff (3)"), or how
        many parameters it sets in all the sounds ("3 parameters"), or "Macro N" when it isn't mapped. */
    juce::String getAutomaticName (int macroIndex) const { return getMacroInfo (macroIndex).automaticName; }

    /** A mapping of a macro: a MIDI CC mapping with the macro's number in a sound of the preset, or an effects
        parameter (an FX_MACRO_MAPPING of the preset, see FxMacroTargets.h). */
    struct MacroMapping
    {
        int soundIndex = 0;  // In the preset (-1 for effects parameters)
        juce::String soundUUID, mappingUUID, parameterName;
        float minRange = 0.0f, maxRange = 1.0f;  // Normalised parameter values
        bool fx = false;
    };
    /** The mappings of a macro, by sound (in the order of the preset) and in the order of each sound's mappings. */
    std::vector<MacroMapping> getMacroMappings (int macroIndex) const;
    /** Removes mappings (/remove_cc_mapping, /remove_fx_macro_mapping). */
    void clearMapping (const MacroMapping& mapping);
    /** Changes the range of a mapping (normalised values of its parameter). */
    void setMappingRange (const MacroMapping& mapping, float minRange, float maxRange);
    void clearAllMappings (int macroIndex);
    /** Shows the mappings of a macro in a call-out box next to its knob (right-click or long press on the knob). */
    void showMappings (int macroIndex);
    /** The content of that call-out box (e.g. to render it for debugging). */
    std::unique_ptr<juce::Component> createMappingsView (int macroIndex);
    /** The display name of a mapping's parameter and its range ("Cutoff", "200 → 8.00k"). */
    juce::String getParameterName (const juce::String& parameterName, const juce::String& soundUUID = {}) const;
    static juce::String getRangeText (const MacroMapping& mapping);
    /** A normalised value of a mapping's parameter in its units ("200 Hz", "350 ms"). */
    static juce::String getValueText (const MacroMapping& mapping, float normalised);

    /** The text of the learn hint (or message), e.g. for tests. */
    juce::String getHintText() const { return hintLabel.getText(); }

    /** The display name of a sound parameter (as in the sound editor). */
    /** The display name of a target (sound parameter or modulator setting, see ModulationTargets.h) of a sound. */
    std::function<juce::String (const juce::String& name, const juce::ValueTree& soundState)> getParameterDisplayName;

    void paint (juce::Graphics& g) override;
    void resized() override;

    static constexpr int preferredHeight = 76;

private:
    class MacroCell;
    class MappingsPopup;
    /** What a macro is mapped to: its automatic name and the sounds (indexes in the preset). */
    struct MacroInfo
    {
        juce::String automaticName;
        std::vector<int> soundIndexes;
        bool mapped = false;
    };
    MacroInfo getMacroInfo (int macroIndex) const;
    void setLearningMacro (int macroIndex);

    SourceSampler& sampler;
    SourceActionSender actions;
    juce::OwnedArray<MacroCell> cells;
    juce::TextButton learnButton { "Learn" };
    juce::Label hintLabel;
    int learningMacro = 0;
    std::set<juce::String> learntMappings;  // "<sound uuid>/<parameter>" mapped in this learn session
    juce::String learnMessage;  // E.g. a parameter that can't be mapped
    double learnMessageTime = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MacrosStrip)
};
