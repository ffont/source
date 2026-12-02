/*
  ==============================================================================

    FxMacroTargets.h

    Effects parameters that macros can set (with FX_MACRO_MAPPING children of
    the preset, see /add_or_update_fx_macro_mapping): the continuous parameters
    of the effects chain (SourceFx::getParamInfos, not the on/off switches,
    sync switches or note divisions) and the reverb's room size, damping,
    width, wet and dry levels. Their names are the properties of the preset
    that hold their values.

    Mapping ranges (min, max) are normalised values of the parameter, on the
    same scale as its slider in the FX tab (skewed for frequencies, times...).

  ==============================================================================
*/

#pragma once

#include <JuceHeader.h>
#include "defines_source.h"
#include "SourceFxChain.h"


namespace FxMacroTargets
{
    struct Target
    {
        juce::String name;         // Property of the preset (e.g. "fxDelayTime", "reverbRoomSize")
        juce::String displayName;  // E.g. "Delay time", "EQ mid 1 freq", "Reverb room size"
        float minValue = 0.0f, maxValue = 1.0f, interval = 0.01f;
        float skewMidPoint = 0.0f;  // Value at the middle of the range (0: linear)
        juce::String unit;
        bool isReverb = false;      // Set with the reverb parameters (SourceSampler::updateReverbParameters)

        juce::NormalisableRange<float> getRange() const
        {
            juce::NormalisableRange<float> range (minValue, maxValue);
            if (skewMidPoint > minValue && skewMidPoint < maxValue)
                range.setSkewForCentre (skewMidPoint);
            return range;
        }
        float toValue (float normalised) const { return getRange().convertFrom0to1 (juce::jlimit (0.0f, 1.0f, normalised)); }
        float toNormalised (float value) const { return getRange().convertTo0to1 (juce::jlimit (minValue, maxValue, value)); }

        /** A value as text in its units ("350 ms", "2.50 kHz", "0.40"). */
        juce::String formatValue (float value) const
        {
            if (unit == "Hz" && value >= 1000.0f)
                return juce::String (value / 1000.0f, 2) + " kHz";
            const int decimals = interval >= 1.0f ? 0 : (interval >= 0.1f ? 1 : 2);
            // (juce::String (value, 0) would show all the decimals)
            return (decimals == 0 ? juce::String (juce::roundToInt (value)) : juce::String (value, decimals)) + (unit.isEmpty() ? juce::String() : (unit == ":1" ? unit : " " + unit));
        }
    };

    inline const std::vector<Target>& getTargets()
    {
        static const std::vector<Target> targets = []
        {
            std::vector<Target> list;
            const auto& infos = SourceFx::getParamInfos();
            for (size_t i = 0; i < infos.size(); ++i)
            {
                const auto& info = infos[i];
                const juce::String id (info.id);
                if (info.isToggle || id.endsWith ("Division"))
                    continue;
                Target t;
                t.name = id;
                juce::String label (info.label);
                // EQ bands share their labels ("Freq"): add the band's name
                for (const auto& band : SourceFx::getEqBands())
                    if ((int) band.frequency == (int) i || (int) band.gain == (int) i || (int) band.q == (int) i)
                        label = juce::String (band.name) + " " + label;
                t.displayName = juce::String (info.effect) + " " + label.toLowerCase();
                t.minValue = info.minValue;
                t.maxValue = info.maxValue;
                t.interval = info.interval;
                t.skewMidPoint = info.skewMidPoint;
                t.unit = info.unit;
                list.push_back (t);
            }
            const std::array<std::pair<juce::Identifier, const char*>, 5> reverb {{
                { SourceIDs::reverbRoomSize, "Reverb room size" }, { SourceIDs::reverbDamping, "Reverb damping" },
                { SourceIDs::reverbWidth, "Reverb width" }, { SourceIDs::reverbWetLevel, "Reverb wet level" },
                { SourceIDs::reverbDryLevel, "Reverb dry level" } }};
            for (const auto& [id, displayName] : reverb)
            {
                Target t;
                t.name = id.toString();
                t.displayName = displayName;
                t.isReverb = true;
                list.push_back (t);
            }
            return list;
        }();
        return targets;
    }

    /** The target with the given name (nullptr if it isn't an effects parameter that macros can set). */
    inline const Target* find (const juce::String& name)
    {
        for (const auto& target : getTargets())
            if (target.name == name)
                return &target;
        return nullptr;
    }

    /** Maximum number of FX_MACRO_MAPPING children of a preset. */
    constexpr int maxMappings = 64;
}
