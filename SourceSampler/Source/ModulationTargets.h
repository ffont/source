/*
  ==============================================================================

    ModulationTargets.h

    What modulators, MIDI CC mappings and macros can set (their "parameterName"):

    - A float parameter of the sound (SoundParameterInfo::midiCCEnabled: all the
      float ones except pitch shift and time stretch, which re-render the
      sample), by name: "filterCutoff".
    - A setting of one of the sound's modulators: "modulator:<uuid>:<setting>",
      e.g. "modulator:3f2a...:lfoRate". The settings are the LFO rate and attack,
      the steps rate, the ADSR modulator times and sustain, and the min and max
      (depth) of any modulator. A modulator can't target itself; modulators that
      target other modulators use their outputs of the previous chunk (see
      SourceSamplerVoice::updateModulators), so chains and loops are stable.

    Values are normalised over the target's range (on a logarithmic scale for
    "octaves" targets: the cutoff and the rates).

  ==============================================================================
*/

#pragma once

#include <JuceHeader.h>
#include "defines_source.h"
#include "helpers_source.h"
#include "SourceParameters.h"


namespace ModulationTargets
{
    enum class Setting { lfoRate = 0, lfoAttack, stepsRate, attack, decay, sustain, release, minRange, maxRange, numSettings };
    constexpr int numSettings = (int) Setting::numSettings;

    struct SettingInfo
    {
        Setting setting;
        juce::Identifier id;       // Property of the MODULATOR state
        const char* displayName;
        float minValue, maxValue;
        bool octaves;              // Modulated on a logarithmic scale
    };

    inline const std::array<SettingInfo, numSettings>& getSettings()
    {
        static const std::array<SettingInfo, numSettings> settings {{
            { Setting::lfoRate,   SourceIDs::lfoRate,    "Rate",   SourceHelpers::minLfoRate, SourceHelpers::maxLfoRate, true },
            { Setting::lfoAttack, SourceIDs::lfoAttack,  "Attack", 0.0f, SourceHelpers::maxModulatorEnvelopeTime, false },
            { Setting::stepsRate, SourceIDs::stepsRate,  "Rate",   SourceHelpers::minStepsRate, SourceHelpers::maxStepsRate, true },
            { Setting::attack,    SourceIDs::modAttack,  "Attack", 0.0f, SourceHelpers::maxModulatorEnvelopeTime, false },
            { Setting::decay,     SourceIDs::modDecay,   "Decay",  0.0f, SourceHelpers::maxModulatorEnvelopeTime, false },
            { Setting::sustain,   SourceIDs::modSustain, "Sustain", 0.0f, 1.0f, false },
            { Setting::release,   SourceIDs::modRelease, "Release", 0.0f, SourceHelpers::maxModulatorEnvelopeTime, false },
            { Setting::minRange,  SourceIDs::minRange,   "Min",    -1.0f, 1.0f, false },
            { Setting::maxRange,  SourceIDs::maxRange,   "Max",    -1.0f, 1.0f, false },
        }};
        return settings;
    }

    inline const SettingInfo& getSettingInfo (Setting setting) { return getSettings()[(size_t) juce::jlimit (0, numSettings - 1, (int) setting)]; }

    /** Whether a modulator of the given type has that setting. */
    inline bool hasSetting (SourceHelpers::ModulatorType type, Setting setting)
    {
        using T = SourceHelpers::ModulatorType;
        switch (setting)
        {
            case Setting::lfoRate:
            case Setting::lfoAttack: return type == T::lfo;
            case Setting::stepsRate: return type == T::steps;
            case Setting::attack:
            case Setting::decay:
            case Setting::sustain:
            case Setting::release:   return type == T::adsr;
            case Setting::minRange:
            case Setting::maxRange:  return type != T::numTypes;
            case Setting::numSettings: break;
        }
        return false;
    }

    inline const juce::String& getModulatorPrefix() { static const juce::String prefix ("modulator:"); return prefix; }

    inline juce::String makeModulatorTarget (const juce::String& modulatorUUID, Setting setting)
    {
        return getModulatorPrefix() + modulatorUUID + ":" + getSettingInfo (setting).id.toString();
    }

    inline bool isMappableSoundParameter (const SoundParameterInfo& info) { return info.midiCCEnabled && ! info.isInt; }

    /** A target, from its name (see above). */
    struct Target
    {
        bool valid = false;
        const SoundParameterInfo* parameter = nullptr;  // A sound parameter
        juce::String modulatorUUID;                     // Or a modulator's setting
        Setting setting = Setting::minRange;
        float minValue = 0.0f, maxValue = 1.0f;
        bool octaves = false;
        bool isModulatorSetting() const { return valid && parameter == nullptr; }
    };

    inline Target parse (const juce::String& name)
    {
        Target target;
        if (name.startsWith (getModulatorPrefix()))
        {
            const auto rest = name.substring (getModulatorPrefix().length());
            const auto uuid = rest.upToLastOccurrenceOf (":", false, false);
            const auto id = rest.fromLastOccurrenceOf (":", false, false);
            for (const auto& info : getSettings())
            {
                if (uuid.isNotEmpty() && info.id.toString() == id)
                {
                    target.valid = true;
                    target.modulatorUUID = uuid;
                    target.setting = info.setting;
                    target.minValue = info.minValue;
                    target.maxValue = info.maxValue;
                    target.octaves = info.octaves;
                }
            }
            return target;
        }
        if (const auto* info = findSoundParameterInfo (name); info != nullptr && isMappableSoundParameter (*info))
        {
            target.valid = true;
            target.parameter = info;
            target.minValue = info->minValue;
            target.maxValue = info->maxValue;
            target.octaves = SourceHelpers::isOctaveScaleParameter (info->name);
        }
        return target;
    }

    /** The MODULATOR child of a sound's state with the given UUID (invalid if none), and its index among the
        sound's modulators (-1 if none). */
    inline juce::ValueTree findModulator (const juce::ValueTree& soundState, const juce::String& uuid, int* index = nullptr)
    {
        int i = 0;
        for (const auto& child : soundState)
        {
            if (! child.hasType (SourceIDs::MODULATOR))
                continue;
            if (child.getProperty (SourceIDs::uuid).toString() == uuid)
            {
                if (index != nullptr)
                    *index = i;
                return child;
            }
            ++i;
        }
        if (index != nullptr)
            *index = -1;
        return {};
    }
}
