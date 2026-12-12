/*
  ==============================================================================

    SourcePushPage.h

    SOURCE's page on the Push when it plays in Shepherd (a device page, see
    client/ShepherdPushUI.h; the processor's PushUIExtension makes it when
    Shepherd opens the page).

    - The lower row: the sounds of the preset (in their colours); the jog
      wheel goes through them too (the lower row follows).
    - The upper row: the view. Presets: turn the jog wheel to browse and press to load. Wave: the waveform of the sound, with its
      start, end and loop markers (knobs 1-4) and its playheads; Playback,
      Pitch, Filter, Amplitude: the sound's parameters in that group, 8 at a
      time (Page left / right for more).
    - The knobs show where the sound's modulators have each parameter in
      each voice playing it (dots), as the sound editor does.

    Parameters are changed with the same actions as the editor (message
    thread).

  ==============================================================================
*/

#pragma once

#include "client/ShepherdPushUI.h"
#include "../SourceSampler.h"
#include "../SourceParameters.h"


class SourcePushPage : public shepherd::pushui::PushUIPage,
                       private juce::Timer,
                       private juce::ValueTree::Listener
{
public:
    explicit SourcePushPage (SourceSampler& samplerToUse) : sampler (samplerToUse) {}
    ~SourcePushPage() override { sampler.state.removeListener (this); }

    juce::String getName() override { return "SOURCE"; }

    void opened() override
    {
        sampler.state.addListener (this);
        startTimerHz (30);
       #if JUCE_DEBUG
        setUpDebugHooks();
       #endif
        if (view == presetView)
            refreshPresets();
    }

    void closed() override
    {
        stopTimer();
        sampler.state.removeListener (this);
    }

    void getLayout (shepherd::pushui::Layout& layout) override
    {
        namespace pu = shepherd::pushui;
        const auto sounds = getSounds();
        selectedSound = juce::jlimit (0, juce::jmax (0, (int) sounds.size() - 1), selectedSound);
        const auto sound = sounds.empty() ? juce::ValueTree() : sounds[(size_t) selectedSound];

        // Views on the upper row (buttons 2-7)
        for (int i = 0; i < numViews; ++i)
            layout.upperRow[i] = { viewNames[i], i == view ? 0xffffffffu : 0xff5a5a5au, i == view, false };
        // Sounds on the lower row (the bank of 8 with the selected one)
        const int first = (selectedSound / 8) * 8;
        for (int i = 0; i < 8; ++i)
        {
            const int index = first + i;
            if (index < (int) sounds.size())
                layout.lowerRow[i] = { soundName (sounds[(size_t) index]).substring (0, 14).toStdString(),
                                       soundColour (index).getARGB(), index == selectedSound, false };
        }
        layout.usesLowerRow = true;
        layout.usesJog = true;
        layout.usesPageButtons = true;
        layout.frameRate = 30;

        if (view == presetView)
        {
            layout.regions = pu::regionBody;
            return;
        }

        // The knobs: the parameters shown (drawn by Shepherd, or by the page in the wave view)
        const auto names = knobParameters();
        const auto modulated = modulatedValues (sound);
        for (int k = 0; k < 8 && k < names.size(); ++k)
        {
            const auto* info = findSoundParameterInfo (names[k]);
            if (info == nullptr || ! sound.isValid())
                continue;
            auto& knob = layout.knobs[k];
            const float value = sound.getProperty (info->getIdentifier(), info->defaultValue);
            knob.title = displayName (*info).toUpperCase().toStdString();
            knob.value = positionOf (*info, value);
            knob.valueText = valueText (*info, value).toStdString();
            knob.bipolar = info->minValue < 0.0f && info->maxValue > 0.0f;
            if (auto it = modulated.find (info->name); it != modulated.end())
                for (float v : it->second)
                    knob.modulation.push_back (positionOf (*info, v));
            knob.round = view != waveView;
            knob.colour = soundColour (selectedSound).getARGB();
        }
        layout.regions = view == waveView ? pu::regionBody : 0;
    }

    void paint (juce::Graphics& g, shepherd::pushui::PushCanvas& canvas) override
    {
        namespace pu = shepherd::pushui;
        if (view == presetView)
        {
            const int first = juce::jlimit (0, juce::jmax (0, presets.size() - 5), selectedPreset - 2);
            for (int i = first; i < juce::jmin (first + 5, presets.size()); ++i)
            {
                const auto& preset = presets.getReference (i);
                const auto area = juce::Rectangle<float> (8, 20.0f + 20.0f * (float) (i - first), 944, 20);
                if (i == selectedPreset)
                {
                    g.setColour (canvas.colourOf (pu::roleControl));
                    g.fillRect (area);
                }
                canvas.text (area.reduced (6, 0), juce::String (preset.slot).paddedLeft ('0', 3) + "   " + preset.name
                             + (preset.slot == sampler.currentPresetIndex.get() ? "   (current)" : ""),
                             15, pu::PushCanvas::role (i == selectedPreset ? pu::roleText : pu::roleDimText));
            }
            canvas.text ({ 8, 120, 944, 18 }, presets.isEmpty() ? "No saved presets" : "Turn jog wheel to browse, press to load",
                         13, pu::PushCanvas::role (pu::roleDimText));
            return;
        }
        const auto sounds = getSounds();
        if (sounds.empty())
        {
            canvas.text ({ 8.0f, 60.0f, 944.0f, 30.0f }, "No sounds: add sounds to the preset in SOURCE's editor", 16.0f, pu::PushCanvas::role (pu::roleDimText),
                         juce::Justification::centred);
            return;
        }
        const auto sound = sounds[(size_t) selectedSound];
        const auto colour = soundColour (selectedSound);
        if (view != waveView)
        {
            // Under the knobs: the sound and the page of its parameters
            const auto pages = numPages();
            canvas.text ({ 8.0f, 118.0f, 944.0f, 18.0f },
                         soundName (sound) + "  |  " + viewNames[view] + (pages > 1 ? "  (" + juce::String (page + 1) + " of " + juce::String (pages) + ")" : juce::String()),
                         13.0f, pu::PushCanvas::role (pu::roleDimText));
            return;
        }

        // The knobs as bars (room for the waveform)
        pu::Layout layout;
        getLayout (layout);
        for (int k = 0; k < 8; ++k)
        {
            canvas.knob (canvas.part (k, 20.0f, 84.0f), layout.knobs[k]);
        }

        // The waveform: lit between start and end, the loop shaded, the markers and the playheads
        const auto area = juce::Rectangle<float> (4.0f, 89.0f, 952.0f, 50.0f);
        const auto value = [&] (const char* name) { return (float) sound.getProperty (name, findSoundParameterInfo (name)->defaultValue); };
        const float start = value ("startPosition"), end = value ("endPosition"), loopStart = value ("loopStartPosition"), loopEnd = value ("loopEndPosition");
        const auto xOf = [&] (float position) { return area.getX() + area.getWidth() * juce::jlimit (0.0f, 1.0f, position); };
        g.setColour (canvas.colourOf (pu::roleControl).withAlpha (0.35f));
        g.fillRect (area);
        const int launchMode = (int) sound.getProperty ("launchMode", 0);
        const bool loops = launchMode == 1 || launchMode == 2;
        if (loops)
        {
            g.setColour (colour.withAlpha (0.18f));
            g.fillRect (juce::Rectangle<float>::leftTopRightBottom (xOf (loopStart), area.getY(), xOf (loopEnd), area.getBottom()));
        }
        const auto& soundPeaks = peaksOf (sound);
        if (soundPeaks.empty())
            canvas.text (area, (bool) sound.getProperty (SourceIDs::allSoundsLoaded, false) ? "No audio" : "Loading...", 13.0f,
                         pu::PushCanvas::role (pu::roleDimText), juce::Justification::centred);
        else
            canvas.waveform (area.reduced (0.0f, 2.0f), soundPeaks, colour, start, end, canvas.colourOf (pu::roleDimText).withAlpha (0.5f));
        const auto marker = [&] (float position, juce::Colour c, const juce::String& label, bool labelOnRight)
        {
            const float x = xOf (position);
            g.setColour (c);
            g.fillRect (x - 0.75f, area.getY(), 1.5f, area.getHeight());
            canvas.text (juce::Rectangle<float> (labelOnRight ? x + 3.0f : x - 33.0f, area.getY() + 1.0f, 30.0f, 11.0f), label, 9.0f,
                         pu::PushCanvas::role (pu::roleText), labelOnRight ? juce::Justification::topLeft : juce::Justification::topRight);
        };
        marker (start, juce::Colours::white, "S", true);
        marker (end, juce::Colours::white, "E", false);
        if (loops)
        {
            marker (loopStart, juce::Colour (0xfff2c14e), "LS", true);
            marker (loopEnd, juce::Colour (0xfff2c14e), "LE", false);
        }
        for (const auto& [voice, position] : playheads())
        {
            g.setColour (juce::Colours::white.withAlpha (0.8f));
            g.fillRect (xOf (position) - 0.5f, area.getY(), 1.0f, area.getHeight());
        }
    }

    void knobTurned (int knob, int increment, uint32_t modifiers) override
    {
        const auto sounds = getSounds();
        const auto names = knobParameters();
        if (sounds.empty() || ! juce::isPositiveAndBelow (knob, names.size()))
            return;
        const auto sound = sounds[(size_t) selectedSound];
        const auto* info = findSoundParameterInfo (names[knob]);
        if (info == nullptr)
            return;
        const bool fine = (modifiers & shepherd::pushui::modShift) != 0;
        const float value = sound.getProperty (info->getIdentifier(), info->defaultValue);
        const bool isPosition = juce::String (info->description) == "percentage position";
        if (info->isInt && info->maxValue - info->minValue <= 20.0f)
        {
            // A choice or a small number: a step every 3 ticks
            knobTicks[knob] += increment;
            if (std::abs (knobTicks[knob]) < 3)
                return;
            const int step = knobTicks[knob] > 0 ? 1 : -1;
            knobTicks[knob] = 0;
            setParameter (sound, *info, juce::jlimit (info->minValue, info->maxValue, (float) juce::roundToInt (value) + (float) step));
            return;
        }
        // Along the knob's range (positions on the waveform: finer)
        const float perTick = (isPosition ? 0.002f : 0.006f) * (fine ? 0.1f : 1.0f);
        const float position = juce::jlimit (0.0f, 1.0f, positionOf (*info, value) + (float) increment * perTick);
        float newValue = valueAt (*info, position);
        if (info->isInt)
            newValue = (float) juce::roundToInt (newValue);
        setParameter (sound, *info, newValue);
    }

    void buttonPressed (int row, int index, bool pressed, uint32_t) override
    {
        namespace pu = shepherd::pushui;
        if (! pressed)
            return;
        if (row == pu::rowUpper && index < numViews)
        {
            view = index;
            page = 0;
            if (view == presetView)
                refreshPresets();
        }
        else if (view == presetView && row == pu::rowJogPress && ! presets.isEmpty())
        {
            const int slot = presets.getReference (selectedPreset).slot;
            if (sampler.presetFilesLocation.getChildFile (juce::String (slot) + ".xml").existsAsFile())
            {
                sampler.actionListenerCallback (SourceHelpers::serializeAction (ACTION_LOAD_PRESET, { juce::String (slot) }));
                selectedSound = 0;
                view = waveView;
            }
            else
                refreshPresets();
        }
        else if (row == pu::rowLower)
        {
            const int sound = (selectedSound / 8) * 8 + index;
            if (sound < (int) getSounds().size())
                selectedSound = sound;
        }
        else if (row == pu::rowPageLeft || row == pu::rowPageRight)
        {
            const int direction = row == pu::rowPageRight ? 1 : -1;
            if (view == presetView)
                movePreset (5 * direction);
            else
                page = juce::jlimit (0, numPages() - 1, page + direction);
        }
        repaint();
    }

    void jogTurned (int increment) override
    {
        if (view == presetView)
        {
            movePreset (increment > 0 ? 1 : -1);
            repaint();
            return;
        }
        selectedSound = juce::jlimit (0, juce::jmax (0, (int) getSounds().size() - 1), selectedSound + (increment > 0 ? 1 : -1));
    }

private:
    enum { presetView, waveView, numViews = 6 };
    struct Preset { int slot; juce::String name; };
    juce::Array<Preset> presets;
    int selectedPreset = 0;

    void refreshPresets()
    {
        presets.clear();
        selectedPreset = 0;
        for (int slot = 0; slot < NUM_PRESET_SLOTS; ++slot)
        {
            const auto file = sampler.presetFilesLocation.getChildFile (juce::String (slot) + ".xml");
            if (! file.existsAsFile())
                continue;
            if (slot == sampler.currentPresetIndex.get())
                selectedPreset = presets.size();
            presets.add (Preset { slot, SourceHelpers::readPresetNameFromFile (file) });
        }
    }

    void movePreset (int delta)
    {
        selectedPreset = juce::jlimit (0, juce::jmax (0, presets.size() - 1), selectedPreset + delta);
    }

    static constexpr const char* viewNames[numViews] = { "Presets", "Wave", "Playback", "Pitch", "Filter", "Amplitude" };

    /** The parameters of each view (the wave view: the markers, then the playback settings next to them). */
    static const juce::StringArray& viewParameters (int v)
    {
        static const juce::StringArray views[numViews] = {
            {},
            { "startPosition", "endPosition", "loopStartPosition", "loopEndPosition", "launchMode", "reverse", "loopXFadeNSamples", "pitch" },
            { "launchMode", "reverse", "noteMappingMode", "numSlices", "playheadPosition", "freezePlayheadSpeed", "loopXFadeNSamples", "timeStretch" },
            { "pitch", "pitchShift", "timeStretch", "pitchBendRangeUp", "pitchBendRangeDown", "midiChannel" },
            { "filterType", "filterCutoff", "filterRessonance", "filterKeyboardTracking", "filterADSR2CutoffAmt",
              "filterAttack", "filterDecay", "filterSustain", "filterRelease" },
            { "gain", "pan", "velSensitivity", "attack", "decay", "sustain", "release" },
        };
        return views[juce::jlimit (0, numViews - 1, v)];
    }

    int numPages() const { return juce::jmax (1, (viewParameters (view).size() + 7) / 8); }

    juce::StringArray knobParameters() const
    {
        const auto& all = viewParameters (view);
        juce::StringArray shown;
        for (int i = page * 8; i < juce::jmin (all.size(), page * 8 + 8); ++i)
            shown.add (all[i]);
        return shown;
    }

    std::vector<juce::ValueTree> getSounds() const
    {
        std::vector<juce::ValueTree> sounds;
        for (const auto& child : sampler.state.getChildWithName (SourceIDs::PRESET))
            if (child.hasType (SourceIDs::SOUND))
                sounds.push_back (child);
        return sounds;
    }

    static juce::String soundName (const juce::ValueTree& sound)
    {
        for (const auto& child : sound)
            if (child.hasType (SourceIDs::SOUND_SAMPLE))
                return child.getProperty (SourceIDs::name).toString();
        return "Sound";
    }

    /** The colour of a sound (its position in the preset), as in SOURCE's editor. */
    static juce::Colour soundColour (int index)
    {
        const float hue = std::fmod (juce::Colour (0xff4eb8a4).getHue() + 0.618034f * (float) (juce::jmax (0, index) + 1), 1.0f);
        return juce::Colour::fromHSV (hue, 0.6f, 0.95f, 1.0f);
    }

    static juce::String displayName (const SoundParameterInfo& info)
    {
        static const std::map<juce::String, juce::String> names {
            { "startPosition", "Start" }, { "endPosition", "End" }, { "loopStartPosition", "Loop start" }, { "loopEndPosition", "Loop end" },
            { "loopXFadeNSamples", "Loop fade" }, { "launchMode", "Mode" }, { "noteMappingMode", "Mapping" }, { "numSlices", "Slices" },
            { "playheadPosition", "Playhead" }, { "freezePlayheadSpeed", "Freeze speed" }, { "filterCutoff", "Cutoff" },
            { "filterRessonance", "Resonance" }, { "filterType", "Filter" }, { "filterKeyboardTracking", "Key track" },
            { "filterAttack", "F. attack" }, { "filterDecay", "F. decay" }, { "filterSustain", "F. sustain" }, { "filterRelease", "F. release" },
            { "filterADSR2CutoffAmt", "Env amount" }, { "velSensitivity", "Velocity" }, { "pitchBendRangeUp", "Bend up" },
            { "pitchBendRangeDown", "Bend down" }, { "midiChannel", "Channel" }, { "pitchShift", "Shift" }, { "timeStretch", "Stretch" },
        };
        const auto it = names.find (info.name);
        return it != names.end() ? it->second : juce::String (info.name).substring (0, 1).toUpperCase() + juce::String (info.name).substring (1);
    }

    static bool octaves (const SoundParameterInfo& info) { return SourceHelpers::isOctaveScaleParameter (info.name); }

    /** A value's position on its knob (0..1; the cutoff: in octaves). */
    static float positionOf (const SoundParameterInfo& info, float value)
    {
        return juce::jlimit (0.0f, 1.0f, (float) SourceHelpers::parameterValueToNormalised (value, info.minValue, info.maxValue, octaves (info)));
    }

    static float valueAt (const SoundParameterInfo& info, float position)
    {
        return (float) SourceHelpers::normalisedToParameterValue (position, info.minValue, info.maxValue, octaves (info));
    }

    static juce::String valueText (const SoundParameterInfo& info, float value)
    {
        const juce::String description (info.description), name (info.name);
        if (info.isInt)
        {
            const int v = juce::roundToInt (value);
            if (name == "reverse")
                return v != 0 ? "On" : "Off";
            if (name == "numSlices")
                return v == 0 ? "Manual" : juce::String (v);
            if (name == "loopXFadeNSamples")
                return juce::String (v);
            // Choices: "a,b,c" or "a/b/c (...)"
            auto options = juce::StringArray::fromTokens (description.upToFirstOccurrenceOf (" (", false, false), description.contains (",") ? "," : "/", {});
            const int index = v - (int) info.minValue;
            if (options.size() > (int) (info.maxValue - info.minValue) && juce::isPositiveAndBelow (index, options.size()))
                return options[index].trim().substring (0, 1).toUpperCase() + options[index].trim().substring (1);
            return juce::String (v);
        }
        if (octaves (info))
            return SourceHelpers::formatFrequency (value);
        if (description == "percentage position" || description == "amount" || name == "filterRessonance" || name == "filterKeyboardTracking")
            return juce::String (value * 100.0f, 1) + "%";
        if (description == "seconds")
            return value < 1.0f ? juce::String (juce::roundToInt (value * 1000.0f)) + " ms" : juce::String (value, 2) + " s";
        if (description == "db")
            return juce::String (value, 1) + " dB";
        if (description.startsWith ("semitones"))
            return juce::String (value, 1) + " st";
        if (name == "pan")
            return std::abs (value) < 0.005f ? "C" : juce::String (juce::roundToInt (std::abs (value) * 100.0f)) + (value < 0.0f ? " L" : " R");
        if (name == "timeStretch")
            return juce::String (value, 2) + "x";
        return juce::String (value, 2);
    }

    void setParameter (const juce::ValueTree& sound, const SoundParameterInfo& info, float value)
    {
        const auto uuid = sound.getProperty (SourceIDs::uuid).toString();
        if (info.isInt)
            sampler.actionListenerCallback (SourceHelpers::serializeAction (ACTION_SET_SOUND_PARAMETER_INT, { uuid, info.name, juce::String (juce::roundToInt (value)) }));
        else
            sampler.actionListenerCallback (SourceHelpers::serializeAction (ACTION_SET_SOUND_PARAMETER_FLOAT, { uuid, info.name, juce::String (value) }));
    }

    /** Where the modulators have each parameter now, in each voice playing the sound. */
    std::map<juce::String, std::vector<float>> modulatedValues (const juce::ValueTree& sound)
    {
        std::map<juce::String, std::vector<float>> values;
        if (! sound.isValid())
            return values;
        std::vector<juce::String> targets;
        for (const auto& child : sound)
            if (child.hasType (SourceIDs::MODULATOR) && (int) targets.size() < SourceSound::maxModulators)
                targets.push_back (child.getProperty (SourceIDs::parameterName).toString());
        if (targets.empty())
            return values;
        sampler.forEachVoicePlayingSound (sound.getProperty (SourceIDs::uuid).toString(), [&] (int, const SourceSamplerVoice& voice)
        {
            const uint32_t count = voice.getModulatorHistoryCount();
            if (count == 0)
                return;
            std::map<juce::String, float> offsets;
            for (size_t m = 0; m < targets.size(); ++m)
                if (targets[m].isNotEmpty())
                    offsets[targets[m]] += voice.getModulatorHistoryValue ((int) m, count - 1);
            for (const auto& [name, offset] : offsets)
                if (const auto* info = findSoundParameterInfo (name); info != nullptr && ! info->isInt)
                    values[name].push_back (SourceHelpers::applyModulationOffset (sound.getProperty (info->getIdentifier(), info->defaultValue), offset,
                                                                                  info->minValue, info->maxValue, octaves (*info)));
        });
        return values;
    }

    std::vector<std::pair<int, float>> playheads()
    {
        std::vector<std::pair<int, float>> positions;
        const auto sounds = getSounds();
        if (sounds.empty())
            return positions;
        sampler.forEachVoicePlayingSound (sounds[(size_t) selectedSound].getProperty (SourceIDs::uuid).toString(), [&] (int voiceIndex, const SourceSamplerVoice& voice)
        {
            const auto state = voice.getPublishedState();
            if (state.playPosition >= 0.0f)
                positions.push_back ({ voiceIndex, state.playPosition });
        });
        return positions;
    }

    /** The peaks of the sound's (first) sample, 0..1 (made when the sample changes). */
    const std::vector<float>& peaksOf (const juce::ValueTree& sound)
    {
        juce::String sampleUuid;
        for (const auto& child : sound)
            if (child.hasType (SourceIDs::SOUND_SAMPLE))
            {
                sampleUuid = child.getProperty (SourceIDs::uuid).toString();
                break;
            }
        const bool loaded = sound.getProperty (SourceIDs::allSoundsLoaded, false);
        if (sampleUuid == peaksSample && (! peaks.empty() || ! loaded))
            return peaks;
        peaks.clear();
        peaksSample = sampleUuid;
        if (! loaded)
            return peaks;
        if (auto* sourceSound = sampler.getSoundWithUUID (sound.getProperty (SourceIDs::uuid).toString()))
            if (auto* samplerSound = sourceSound->getFirstLinkedSourceSamplerSound())
                if (const auto* audio = samplerSound->getAudioData(); audio != nullptr && audio->getNumSamples() > 0)
                {
                    const int columns = 476, length = audio->getNumSamples();
                    float maximum = 0.0f;
                    for (int c = 0; c < columns; ++c)
                    {
                        const int from = (int) ((juce::int64) length * c / columns), to = juce::jmax (from + 1, (int) ((juce::int64) length * (c + 1) / columns));
                        float peak = 0.0f;
                        for (int channel = 0; channel < audio->getNumChannels(); ++channel)
                            peak = juce::jmax (peak, audio->getMagnitude (channel, from, juce::jmin (to, length) - from));
                        peaks.push_back (peak);
                        maximum = juce::jmax (maximum, peak);
                    }
                    if (maximum > 0.0f)
                        for (auto& p : peaks)
                            p /= maximum;
                }
        return peaks;
    }

   #if JUCE_DEBUG
    /** Development helpers (debug builds; with Shepherd's SHEPHERD_DEBUG_PUSH_PAGE=deviceui and snapshots):
         SOURCE_DEBUG_PUSH_FILES=<audio file>|...  adds these files as sounds if the preset has none
         SOURCE_DEBUG_PUSH_VIEW=<0..5>             shows that view (Presets, Wave, Playback, Pitch, Filter, Amplitude)
         SOURCE_DEBUG_PUSH_PLAY=1                  loops the first sound (between 20% and 60%) with an LFO on its cutoff
                                                   and pan, and plays it (playheads and modulation on the page) */
    void setUpDebugHooks()
    {
        view = juce::jlimit (0, numViews - 1, juce::SystemStats::getEnvironmentVariable ("SOURCE_DEBUG_PUSH_VIEW", "1").getIntValue());
        const auto files = juce::StringArray::fromTokens (juce::SystemStats::getEnvironmentVariable ("SOURCE_DEBUG_PUSH_FILES", {}), "|", {});
        if (! files.isEmpty() && getSounds().empty())
            for (const auto& path : files)
            {
                const juce::File file (path);
                sampler.actionListenerCallback (SourceHelpers::serializeAction (ACTION_ADD_SOUND, { "-1", file.getFileNameWithoutExtension(), "", "", "",
                    file.getFullPathName(), file.getFileExtension().removeCharacters ("."), juce::String (file.getSize()), "", "", "-1" }));
            }
        if (juce::SystemStats::getEnvironmentVariable ("SOURCE_DEBUG_PUSH_PLAY", {}) == "1")
            juce::Timer::callAfterDelay (2500, [this, alive = std::weak_ptr<bool> (aliveFlag)]
            {
                if (alive.expired() || getSounds().empty())
                    return;
                const auto uuid = getSounds()[0].getProperty (SourceIDs::uuid).toString();
                const auto action = [this] (const juce::String& name, const juce::StringArray& parameters)
                {
                    sampler.actionListenerCallback (SourceHelpers::serializeAction (name, parameters));
                };
                action (ACTION_SET_SOUND_PARAMETER_INT, { uuid, "launchMode", "1" });
                action (ACTION_SET_SOUND_PARAMETER_FLOAT, { uuid, "loopStartPosition", "0.2" });
                action (ACTION_SET_SOUND_PARAMETER_FLOAT, { uuid, "loopEndPosition", "0.6" });
                action (ACTION_SET_SOUND_PARAMETER_FLOAT, { uuid, "filterCutoff", "2000" });
                action (ACTION_ADD_OR_UPDATE_MODULATOR, { uuid, juce::Uuid().toString(), MODULATOR_TYPE_LFO, "filterCutoff", "-0.5", "0.5" });
                action (ACTION_ADD_OR_UPDATE_MODULATOR, { uuid, juce::Uuid().toString(), MODULATOR_TYPE_LFO, "pan", "-0.4", "0.4" });
                juce::Timer::callAfterDelay (300, [alive, uuid, action]
                {
                    if (! alive.expired())
                        action (ACTION_PLAY_SOUND, { uuid });
                });
            });
    }
   #endif

    // Shepherd asks for frames at 30 Hz: a new one when the voices move (playheads, modulation) or the state changed
    void timerCallback() override
    {
        const auto sounds = getSounds();
        bool playing = false;
        if (! sounds.empty())
            sampler.forEachVoicePlayingSound (sounds[(size_t) juce::jlimit (0, (int) sounds.size() - 1, selectedSound)].getProperty (SourceIDs::uuid).toString(),
                                              [&] (int, const SourceSamplerVoice&) { playing = true; });
        if (playing || wasPlaying || stateChanged)
            repaint();
        wasPlaying = playing;
        stateChanged = false;
    }

    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override { stateChanged = true; }
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override { stateChanged = true; }
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override { stateChanged = true; }
    void valueTreeChildOrderChanged (juce::ValueTree&, int, int) override { stateChanged = true; }

    SourceSampler& sampler;
    int selectedSound = 0, view = waveView, page = 0;
    int knobTicks[8] = {};
    bool wasPlaying = false, stateChanged = false;
    juce::String peaksSample;
    std::vector<float> peaks;
    std::shared_ptr<bool> aliveFlag = std::make_shared<bool> (true);  // (for callbacks that may come after the page is gone)
};
