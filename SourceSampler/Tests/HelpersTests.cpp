/*
  ==============================================================================

    HelpersTests.cpp - tests for pure helper functions (no audio, no threads)

  ==============================================================================
*/

#include <JuceHeader.h>
#include "helpers_source.h"
#include "SourceParameters.h"
#include "ModulationTargets.h"


class NoteLayoutTests : public juce::UnitTest
{
public:
    NoteLayoutTests() : juce::UnitTest ("Note layouts", "Source") {}

    void runTest() override
    {
        beginTest ("Note mapping problems");
        {
            using namespace SourceHelpers;
            std::vector<juce::BigInteger> notes;
            for (int i = 0; i < 3; ++i)
                notes.push_back (computeNoteLayout (NOTE_MAPPING_TYPE_INTERLEAVED, i, 3).midiNotes);
            expect (! checkNoteMapping (notes).hasProblems());
            notes.erase (notes.begin() + 1);  // A removed sound leaves every third note without a sound
            expectGreaterThan (checkNoteMapping (notes).numNotesWithoutSound, 30);
            notes.push_back ({});
            expectEquals (checkNoteMapping (notes).numSoundsWithoutNotes, 1);
            expect (checkNoteMapping (notes).getDescription().contains ("1 sound has no notes"));
            expect (! checkNoteMapping ({}).hasProblems());
        }

        beginTest ("All sounds to all notes: every sound on every note, on the global channel");
        {
            for (int i = 0; i < 5; ++i)
            {
                const auto layout = SourceHelpers::computeNoteLayout (NOTE_MAPPING_TYPE_ALL_LAYERED, i, 5);
                expectEquals (layout.midiNotes.countNumberOfSetBits(), 128);
                expectEquals (layout.midiChannel, 0);
            }
        }

        beginTest ("Contiguous layout splits the keyboard in equal ranges");
        {
            const int numSounds = 4;
            juce::BigInteger allNotes;
            for (int i = 0; i < numSounds; ++i)
            {
                auto layout = SourceHelpers::computeNoteLayout (NOTE_MAPPING_TYPE_CONTIGUOUS, i, numSounds);
                expectEquals (layout.midiNotes.countNumberOfSetBits(), 32);
                expectEquals (layout.midiNotes.findNextSetBit (0), i * 32);
                expectEquals (layout.midiRootNote, i * 32 + 16);
                expectEquals (layout.midiChannel, SourceDefaults::midiChannel);
                expect ((allNotes & layout.midiNotes).isZero(), "Ranges should not overlap");
                allNotes |= layout.midiNotes;
            }
            expectEquals (allNotes.countNumberOfSetBits(), 128);
        }

        beginTest ("Contiguous layout with more sounds than notes does not produce empty or invalid mappings");
        {
            auto layout = SourceHelpers::computeNoteLayout (NOTE_MAPPING_TYPE_CONTIGUOUS, 200, 300);
            expect (layout.midiNotes.countNumberOfSetBits() >= 1);
            expect (layout.midiNotes.getHighestBit() <= 127);
            expect (layout.midiRootNote <= 127);
        }

        beginTest ("Interleaved layout assigns consecutive notes to consecutive sounds");
        {
            const int numSounds = 3;
            for (int i = 0; i < numSounds; ++i)
            {
                auto layout = SourceHelpers::computeNoteLayout (NOTE_MAPPING_TYPE_INTERLEAVED, i, numSounds);
                expectEquals (layout.midiRootNote, NOTE_MAPPING_INTERLEAVED_ROOT_NOTE + i);
                expect (layout.midiNotes[NOTE_MAPPING_INTERLEAVED_ROOT_NOTE + i]);
                expect (layout.midiNotes[NOTE_MAPPING_INTERLEAVED_ROOT_NOTE + i + numSounds]);
                expect (layout.midiNotes[NOTE_MAPPING_INTERLEAVED_ROOT_NOTE + i - numSounds]);
                expect (! layout.midiNotes[NOTE_MAPPING_INTERLEAVED_ROOT_NOTE + i + 1]);
            }
        }

        beginTest ("'All' layout maps the whole keyboard and uses one MIDI channel per sound");
        {
            for (int i = 0; i < 20; ++i)
            {
                auto layout = SourceHelpers::computeNoteLayout (NOTE_MAPPING_TYPE_ALL, i, 20);
                expectEquals (layout.midiNotes.countNumberOfSetBits(), 128);
                expectEquals (layout.midiChannel, (i % 16) + 1);
            }
        }

        beginTest ("Invalid arguments return an empty mapping");
        {
            expect (SourceHelpers::computeNoteLayout (NOTE_MAPPING_TYPE_CONTIGUOUS, 0, 0).midiNotes.isZero());
            expect (SourceHelpers::computeNoteLayout (NOTE_MAPPING_TYPE_CONTIGUOUS, 5, 2).midiNotes.isZero());
        }
    }
};


class NoteIndexTests : public juce::UnitTest
{
public:
    NoteIndexTests() : juce::UnitTest ("Note index in mapping", "Source") {}

    void runTest() override
    {
        juce::BigInteger notes;
        notes.setBit (48);  // C3
        notes.setBit (49);  // C#3
        notes.setBit (52);  // E3

        beginTest ("Mapped notes return their index ignoring gaps");
        expectEquals (SourceHelpers::noteIndexInMapping (notes, 48), 0);
        expectEquals (SourceHelpers::noteIndexInMapping (notes, 49), 1);
        expectEquals (SourceHelpers::noteIndexInMapping (notes, 52), 2);

        beginTest ("Unmapped notes return the index of the closest mapped note");
        expectEquals (SourceHelpers::noteIndexInMapping (notes, 30), 0);
        expectEquals (SourceHelpers::noteIndexInMapping (notes, 51), 2);
        expectEquals (SourceHelpers::noteIndexInMapping (notes, 100), 2);

        beginTest ("Empty mapping returns 0");
        expectEquals (SourceHelpers::noteIndexInMapping ({}, 60), 0);
    }
};


class StateHelpersTests : public juce::UnitTest
{
public:
    StateHelpersTests() : juce::UnitTest ("State helpers", "Source") {}

    void runTest() override
    {
        beginTest ("Attribution text of the sounds of a preset");
        {
            juce::ValueTree preset (SourceIDs::PRESET);
            auto addSound = [&preset] (int id, const juce::String& name, const juce::String& user, const juce::String& license)
            {
                juce::ValueTree sound (SourceIDs::SOUND), sample (SourceIDs::SOUND_SAMPLE);
                sample.setProperty (SourceIDs::soundId, id, nullptr);
                sample.setProperty (SourceIDs::name, name, nullptr);
                sample.setProperty (SourceIDs::username, user, nullptr);
                sample.setProperty (SourceIDs::license, license, nullptr);
                sound.appendChild (sample, nullptr);
                preset.appendChild (sound, nullptr);
            };
            expect (SourceHelpers::getAttributionText (preset).isEmpty());
            addSound (123, "kick.wav", "alice", "https://creativecommons.org/licenses/by/4.0/");
            addSound (-1, "local.wav", "", "");                          // Not from Freesound: skipped
            addSound (456, "snare.wav", "bob", "http://creativecommons.org/publicdomain/zero/1.0/");
            addSound (123, "kick.wav", "alice", "https://creativecommons.org/licenses/by/4.0/");  // Repeated: once
            const auto lines = juce::StringArray::fromLines (SourceHelpers::getAttributionText (preset));
            expectEquals (lines.size(), 3);
            expectEquals (lines[1], juce::String ("\"kick.wav\" by alice (https://freesound.org/s/123/), license: CC BY 4.0 (https://creativecommons.org/licenses/by/4.0/)"));
            expect (lines[2].startsWith ("\"snare.wav\" by bob (https://freesound.org/s/456/), license: CC0"));
        }

        beginTest ("Default empty state has a preset with default values");
        {
            auto state = SourceHelpers::createDefaultEmptyState();
            expect (state.hasType (SourceIDs::SOURCE_STATE));
            expect (state.hasProperty (SourceIDs::uuid));
            auto preset = state.getChildWithName (SourceIDs::PRESET);
            expect (preset.isValid());
            expectEquals ((int) preset.getProperty (SourceIDs::numVoices), SourceDefaults::numVoices);
            expectEquals (preset.getNumChildren(), 0);
        }

        beginTest ("Sounds are created with all parameters and one sample");
        {
            juce::BigInteger notes;
            notes.setRange (10, 5, true);
            auto sound = SourceHelpers::createSourceSoundAndSourceSamplerSoundFromProperties (
                1234, "name", "user", "license", "https://example.org/1234.ogg", "", "wav", 1000, { "0.1", "0.5" }, notes, 12, 0, 3);
            expect (sound.hasType (SourceIDs::SOUND));
            expectEquals ((int) sound.getProperty (SourceIDs::midiChannel), 3);
            for (const auto& info : getSoundParametersInfo())
                expect (sound.hasProperty (info.getIdentifier()), juce::String ("Missing parameter ") + info.name);

            juce::BigInteger parsedNotes;
            parsedNotes.parseString (sound.getProperty (SourceIDs::midiNotes).toString(), 16);
            expect (parsedNotes == notes);

            auto sample = sound.getChildWithName (SourceIDs::SOUND_SAMPLE);
            expect (sample.isValid());
            expectEquals ((int) sample.getProperty (SourceIDs::soundId), 1234);
            expectEquals ((int) sample.getProperty (SourceIDs::midiRootNote), 12);
            expect ((bool) sample.getProperty (SourceIDs::soundFromFreesound));
            expectEquals (sample.getChildWithName (SourceIDs::ANALYSIS).getChildWithName (SourceIDs::onsets).getNumChildren(), 2);
        }

        beginTest ("Action messages are serialized with the expected separators");
        expectEquals (SourceHelpers::serializeAction (ACTION_SET_POLYPHONY, { "4" }), juce::String ("/set_polyphony:4"));
        expectEquals (SourceHelpers::serializeAction (ACTION_NOTE_ON, { "60", "127", "1" }), juce::String ("/note_on:60;127;1"));

        beginTest ("Preset names are read from preset files (current and old format)");
        {
            auto folder = juce::File::createTempFile ("presetNames");
            folder.createDirectory();
            auto current = folder.getChildFile ("1.xml");
            auto preset = SourceHelpers::createEmptyPresetState();
            preset.setProperty (SourceIDs::name, "My \"preset\" & co", nullptr);
            juce::ValueTree sound ("SOUND");
            sound.setProperty ("name", "not this one", nullptr);
            preset.appendChild (sound, nullptr);
            preset.createXml()->writeTo (current);
            expectEquals (SourceHelpers::readPresetNameFromFile (current), juce::String ("My \"preset\" & co"));

            auto old = folder.getChildFile ("2.xml");
            old.replaceWithText ("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n\n<SourcePresetState presetName=\"percussion\" presetNumber=\"1\">\n  <Sampler NumVoices=\"16\"/>\n</SourcePresetState>\n");
            expectEquals (SourceHelpers::readPresetNameFromFile (old), juce::String ("percussion"));

            auto other = folder.getChildFile ("3.xml");
            other.replaceWithText ("<SomethingElse name=\"x\"/>");
            expect (SourceHelpers::readPresetNameFromFile (other).isEmpty());
            other.replaceWithText ("not xml at all");
            expect (SourceHelpers::readPresetNameFromFile (other).isEmpty());
            expect (SourceHelpers::readPresetNameFromFile (folder.getChildFile ("missing.xml")).isEmpty());
            folder.deleteRecursively();
        }

        beginTest ("Old Freesound preview URLs are rewritten to the CDN");
        {
            const juce::String cdn ("https://cdn.freesound.org/previews/372/372688_2475994-hq.ogg");
            expectEquals (SourceHelpers::fixFreesoundPreviewURL ("https://freesound.org/data/previews/372/372688_2475994-hq.ogg"), cdn);
            expectEquals (SourceHelpers::fixFreesoundPreviewURL ("http://www.freesound.org/data/previews/372/372688_2475994-hq.ogg"), cdn);
            expectEquals (SourceHelpers::fixFreesoundPreviewURL (cdn), cdn);
            expectEquals (SourceHelpers::fixFreesoundPreviewURL ("https://example.org/data/previews/1.ogg"), juce::String ("https://example.org/data/previews/1.ogg"));
            expectEquals (SourceHelpers::fixFreesoundPreviewURL (""), juce::String());

            auto file = juce::File::createTempFile ("xml");
            file.replaceWithText ("<PRESET name=\"p\"><SOUND><SOUND_SAMPLE previewURL=\"https://freesound.org/data/previews/1/1_2-hq.ogg\"/></SOUND>"
                                  "<soundInfo soundOGGURL=\"https://freesound.org/data/previews/3/3_4-hq.ogg\"/></PRESET>");
            expect (SourceHelpers::fixFreesoundPreviewURLsInFile (file));
            const auto fixed = file.loadFileAsString();
            expect (fixed.contains ("previewURL=\"https://cdn.freesound.org/previews/1/1_2-hq.ogg\""));
            expect (fixed.contains ("soundOGGURL=\"https://cdn.freesound.org/previews/3/3_4-hq.ogg\""));
            expect (! fixed.contains ("/data/previews/"));
            const auto modificationTime = file.getLastModificationTime();
            expect (! SourceHelpers::fixFreesoundPreviewURLsInFile (file), "Files without old URLs are not rewritten");
            expect (file.getLastModificationTime() == modificationTime);
            file.deleteFile();
        }

        beginTest ("Parameter metadata is consistent");
        for (const auto& info : getSoundParametersInfo())
        {
            expect (info.minValue < info.maxValue, info.name);
            expect (info.defaultValue >= info.minValue && info.defaultValue <= info.maxValue, info.name);
            expect (findSoundParameterInfo (info.name) == &info);
        }
        expect (findSoundParameterInfo ("doesNotExist") == nullptr);
    }
};


class ModulatorTypeTests : public juce::UnitTest
{
public:
    ModulatorTypeTests() : juce::UnitTest ("Modulator types", "Source") {}

    void runTest() override
    {
        using namespace SourceHelpers;
        beginTest ("Type names round-trip, aftertouch is the old name of pressure");
        for (const auto& name : getModulatorTypeNames())
            expectEquals (getModulatorTypeNames()[(int) modulatorTypeFromName (name)], name);
        expect (modulatorTypeFromName ("aftertouch") == ModulatorType::pressure);
        expect (modulatorTypeFromName ("strike") == ModulatorType::numTypes, "Strike is velocity");
        expect (isMpeOnlyModulatorType (ModulatorType::slide) && isMpeOnlyModulatorType (ModulatorType::glide));
        expect (! isMpeOnlyModulatorType (ModulatorType::pressure) && ! isMpeOnlyModulatorType (ModulatorType::velocity));
        expect (isNoteSignalModulatorType (ModulatorType::glide) && ! isNoteSignalModulatorType (ModulatorType::lfo));

        beginTest ("Outputs: min..max, and bipolar signals (glide) with 0 at the centre");
        expectWithinAbsoluteError (modulatorOutput (0.25f, -0.2f, 0.6f, false), 0.0f, 1.0e-6f);
        expectEquals (modulatorOutput (0.0f, -0.3f, 0.5f, true), 0.0f);
        expectEquals (modulatorOutput (1.0f, -0.3f, 0.5f, true), 0.5f);
        expectEquals (modulatorOutput (-1.0f, -0.3f, 0.5f, true), -0.3f);
        expectWithinAbsoluteError (modulatorOutput (-0.5f, -0.3f, 0.5f, true), -0.15f, 1.0e-6f);
    }
};



class GraphHelpersTests : public juce::UnitTest
{
public:
    GraphHelpersTests() : juce::UnitTest ("Graph helpers", "Source") {}

    // Gain of juce::dsp::LadderFilter (as configured in the voices) for a quiet sine, measured after it settles
    static double measureLadderGain (double frequency, float cutoff, float resonance, double sampleRate, int filterType = 0)
    {
        juce::dsp::LadderFilter<float> filter;
        filter.setMode (SourceHelpers::ladderFilterModeForType (filterType));
        filter.prepare ({ sampleRate, 512, 1 });
        filter.setCutoffFrequencyHz (cutoff);
        filter.setResonance (resonance);
        filter.reset();
        const int numSamples = (int) sampleRate;  // 1 s
        juce::AudioBuffer<float> buffer (1, numSamples);
        for (int i = 0; i < numSamples; ++i)
            buffer.setSample (0, i, 0.001f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * frequency * i / sampleRate));
        juce::dsp::AudioBlock<float> block (buffer);
        filter.process (juce::dsp::ProcessContextReplacing<float> (block));
        const int start = numSamples / 2;
        return buffer.getRMSLevel (0, start, numSamples - start) / (0.001 / std::sqrt (2.0));
    }

    void runTest() override
    {
        using namespace SourceHelpers;
        beginTest ("The filter response matches the ladder filter used by the voices");
        const double sampleRate = 48000.0;
        for (int type : { (int) filterTypeLowPass, (int) filterTypeBandPass, (int) filterTypeHighPass })
            for (float resonance : { 0.0f, 0.5f, 0.9f })
                for (double frequency : { 100.0, 800.0, 1000.0, 2500.0, 8000.0 })
                {
                    const double expected = juce::Decibels::gainToDecibels (measureLadderGain (frequency, 1000.0f, resonance, sampleRate, type), -100.0);
                    const double computed = juce::Decibels::gainToDecibels (ladderFilterMagnitude (frequency, 1000.0, resonance, sampleRate, type), -100.0);
                    expectWithinAbsoluteError (computed, expected, 0.5, "type=" + juce::String (type) + " f=" + juce::String (frequency) + " res=" + juce::String (resonance));
                }

        beginTest ("ADSR levels");
        expectWithinAbsoluteError (adsrLevelAt (0.05f, 0.1f, 0.2f, 0.5f, 0.3f, 1.0f), 0.5f, 1.0e-5f);   // Half of the attack
        expectWithinAbsoluteError (adsrLevelAt (0.2f, 0.1f, 0.2f, 0.5f, 0.3f, 1.0f), 0.75f, 1.0e-5f);   // Half of the decay
        expectWithinAbsoluteError (adsrLevelAt (0.8f, 0.1f, 0.2f, 0.5f, 0.3f, 1.0f), 0.5f, 1.0e-5f);    // Sustain
        expectWithinAbsoluteError (adsrLevelAt (1.15f, 0.1f, 0.2f, 0.5f, 0.3f, 1.0f), 0.25f, 1.0e-5f);  // Half of the release
        expectWithinAbsoluteError (adsrLevelAt (2.0f, 0.1f, 0.2f, 0.5f, 0.3f, 1.0f), 0.0f, 1.0e-5f);
        expectWithinAbsoluteError (adsrLevelAt (0.0f, 0.0f, 0.0f, 0.7f, 0.0f, 1.0f), 0.7f, 1.0e-5f);    // No attack or decay

        beginTest ("Envelope time controls are exponential");
        expectWithinAbsoluteError (envelopeTimeFromProportion (0.0, 20.0), 0.0, 1.0e-9);
        expectWithinAbsoluteError (envelopeTimeFromProportion (1.0, 20.0), 20.0, 1.0e-9);
        expectLessThan (envelopeTimeFromProportion (0.5, 20.0), 1.0);
        for (double seconds : { 0.0, 0.01, 0.5, 3.0, 20.0 })
            expectWithinAbsoluteError (envelopeTimeFromProportion (envelopeTimeToProportion (seconds, 20.0), 20.0), seconds, 1.0e-9);

        beginTest ("Position of playing notes in the envelope graphs");
        // Attack 0.1, decay 0.2, release 0.3, sustain drawn for 0.2
        expectWithinAbsoluteError (envelopeGraphTime (0.05f, -1.0f, 0.1f, 0.2f, 0.3f, 0.2f), 0.05f, 1.0e-6f);  // Attack
        expectWithinAbsoluteError (envelopeGraphTime (0.4f, -1.0f, 0.1f, 0.2f, 0.3f, 0.2f), 0.4f, 1.0e-6f);    // Sustain
        expectWithinAbsoluteError (envelopeGraphTime (5.0f, -1.0f, 0.1f, 0.2f, 0.3f, 0.2f), 0.5f, 1.0e-6f);    // Long sustain: end of it
        expectWithinAbsoluteError (envelopeGraphTime (5.1f, 5.0f, 0.1f, 0.2f, 0.3f, 0.2f), 0.6f, 1.0e-6f);     // Release
        expectWithinAbsoluteError (envelopeGraphTime (9.0f, 5.0f, 0.1f, 0.2f, 0.3f, 0.2f), 0.8f, 1.0e-6f);     // End of release
    }
};

class ModulatorHelpersTests : public juce::UnitTest
{
public:
    ModulatorHelpersTests() : juce::UnitTest ("Modulator helpers", "Source") {}

    void runTest() override
    {
        using namespace SourceHelpers;

        beginTest ("Modulator type names round trip, invalid names are rejected");
        expect (modulatorTypeFromName (MODULATOR_TYPE_LFO) == ModulatorType::lfo);
        expect (modulatorTypeFromName (MODULATOR_TYPE_ADSR) == ModulatorType::adsr);
        expect (modulatorTypeFromName ("nope") == ModulatorType::numTypes);
        expectEquals (getLfoWaveformNames().size(), (int) numLfoWaveforms);

        beginTest ("LFO waveforms stay in 0..1 and start at their minimum (except square and saw down)");
        for (int waveform = 0; waveform < numLfoWaveforms; ++waveform)
            for (double phase = 0.0; phase < 2.0; phase += 0.01)
            {
                const float v = lfoSignal (waveform, phase, 0.3f);
                expect (v >= 0.0f && v <= 1.0f);
            }
        expectWithinAbsoluteError (lfoSignal (lfoSine, 0.0, 0.0f), 0.0f, 1.0e-6f);
        expectWithinAbsoluteError (lfoSignal (lfoSine, 0.5, 0.0f), 1.0f, 1.0e-6f);
        expectWithinAbsoluteError (lfoSignal (lfoTriangle, 0.25, 0.0f), 0.5f, 1.0e-6f);
        expectWithinAbsoluteError (lfoSignal (lfoSawUp, 0.75, 0.0f), 0.75f, 1.0e-6f);
        expectWithinAbsoluteError (lfoSignal (lfoSawDown, 0.75, 0.0f), 0.25f, 1.0e-6f);
        expectEquals (lfoSignal (lfoSquare, 0.25, 0.0f), 1.0f);
        expectEquals (lfoSignal (lfoSquare, 0.75, 0.0f), 0.0f);
        expectEquals (lfoSignal (lfoRandom, 0.6, 0.3f), 0.3f);

        beginTest ("Envelope: attack, decay, sustain and release");
        {
            ModulatorEnvelope env;
            expectEquals (env.advance (0.1f, 0.2f, 0.2f, 0.5f, 0.4f), 0.0f, "Idle envelopes output 0");
            env.noteOn();
            expectWithinAbsoluteError (env.advance (0.1f, 0.2f, 0.2f, 0.5f, 0.4f), 0.5f, 1.0e-4f);   // Half attack
            expectWithinAbsoluteError (env.advance (0.2f, 0.2f, 0.2f, 0.5f, 0.4f), 0.75f, 1.0e-4f);  // 0.1 s attack + 0.1 s decay
            expectWithinAbsoluteError (env.advance (1.0f, 0.2f, 0.2f, 0.5f, 0.4f), 0.5f, 1.0e-4f);   // Sustain
            env.noteOff();
            expectWithinAbsoluteError (env.advance (0.2f, 0.2f, 0.2f, 0.5f, 0.4f), 0.25f, 1.0e-4f);  // Half release
            expectEquals (env.advance (1.0f, 0.2f, 0.2f, 0.5f, 0.4f), 0.0f);
            expect (env.stage == ModulatorEnvelope::Stage::idle);
        }

        beginTest ("Envelope: note off during the attack releases from the current level; zero times are instantaneous");
        {
            ModulatorEnvelope env;
            env.noteOn();
            env.advance (0.05f, 0.1f, 0.1f, 1.0f, 0.1f);
            env.noteOff();
            expectWithinAbsoluteError (env.advance (0.05f, 0.1f, 0.1f, 1.0f, 0.1f), 0.25f, 1.0e-4f);
            env.noteOn();
            expectWithinAbsoluteError (env.advance (0.001f, 0.0f, 0.0f, 0.3f, 0.0f), 0.3f, 1.0e-4f);
        }

        beginTest ("Sync divisions: longest first, binary, dotted and triplet relations, attack starts with Off");
        {
            const auto& divisions = getSyncDivisions();
            // Grouped by note value (dotted, straight, triplet), straight values from longest to shortest
            double previous = 1000.0;
            for (const auto& d : divisions)
            {
                const juce::String name (d.name);
                if (name.endsWith (" D") || name.endsWith (" T"))
                    continue;
                expectLessThan (d.beats, previous);
                previous = d.beats;
            }
            expectEquals (juce::String (divisions[(size_t) SourceDefaults::lfoSyncDivision].name), juce::String ("1/4"));
            expectEquals (getSyncDivisionBeats (SourceDefaults::lfoSyncDivision), 1.0);
            auto beatsOf = [&divisions] (const juce::String& name)
            {
                for (const auto& d : divisions)
                    if (name == d.name)
                        return d.beats;
                return -1.0;
            };
            expectWithinAbsoluteError (beatsOf ("1/8 T") * 3.0, beatsOf ("1/4"), 1.0e-9, "Three 1/8 triplets in a beat");
            expectWithinAbsoluteError (beatsOf ("1/4 D"), beatsOf ("1/4") * 1.5, 1.0e-9);
            expectEquals (beatsOf ("1 bar"), 4.0);
            expectEquals (getSyncAttackNames()[0], juce::String ("Off"));
            expectEquals (getSyncAttackNames().size(), (int) divisions.size() + 1);
            expectEquals (getSyncAttackBeats (0), 0.0);
            expectEquals (getSyncAttackBeats (1), 32.0);
        }

        beginTest ("Steps: parsing, defaults and the step at each phase");
        {
            expect (modulatorTypeFromName (MODULATOR_TYPE_STEPS) == ModulatorType::steps);
            auto values = parseStepValues ("0.1, 0.9,,2,-1");
            expectWithinAbsoluteError (values[0], 0.1f, 1.0e-6f);
            expectWithinAbsoluteError (values[1], 0.9f, 1.0e-6f);
            expectEquals (values[2], getDefaultStepValues()[2], "Empty values take the default");
            expectEquals (values[3], 1.0f, "Values are clamped");
            expectEquals (values[4], 0.0f);
            expectEquals (values[31], getDefaultStepValues()[31]);
            const auto roundTrip = parseStepValues (formatStepValues (values));
            for (int i = 0; i < maxSteps; ++i)
                expectWithinAbsoluteError (roundTrip[(size_t) i], values[(size_t) i], 1.0e-3f);
            expectEquals (stepsSignal (values, 4, 0.0), values[0]);
            expectEquals (stepsSignal (values, 4, 0.30), values[1]);
            expectEquals (stepsSignal (values, 4, 0.99), values[3]);
            expectEquals (stepsSignal (values, 4, 1.10), values[0], "Cycles repeat");
            expectEquals (stepsSignal (values, 0, 0.7), values[0], "At least one step");
            const auto& lengths = getStepsCycleLengths();
            expectEquals (juce::String (lengths[(size_t) SourceDefaults::stepsSyncLength].name), juce::String ("1 bar"));
            for (size_t i = 1; i < lengths.size(); ++i)
                expectGreaterThan (lengths[i].beats, lengths[i - 1].beats);
        }

        beginTest ("LFO attack: the rate grows exponentially from 0 to 1 during the attack");
        expectEquals (lfoAttackRateFactor (0.3, 0.0), 1.0, "No attack");
        expectEquals (lfoAttackRateFactor (0.0, 1.0), 0.0);
        expectEquals (lfoAttackRateFactor (1.0, 1.0), 1.0);
        expectEquals (lfoAttackRateFactor (5.0, 1.0), 1.0);
        expectLessThan (lfoAttackRateFactor (0.5, 1.0), 0.15, "Slow start (exponential)");
        for (double t = 0.05; t < 1.0; t += 0.05)
            expectGreaterThan (lfoAttackRateFactor (t, 1.0), lfoAttackRateFactor (t - 0.05, 1.0));

        beginTest ("Modulation offsets are added in the normalised range and clamped");
        expectWithinAbsoluteError (applyModulationOffset (-10.0f, 0.5f, -80.0f, 12.0f), 12.0f, 1.0e-4f);
        expectWithinAbsoluteError (applyModulationOffset (0.0f, -0.25f, -36.0f, 36.0f), -18.0f, 1.0e-4f);
        expectWithinAbsoluteError (applyModulationOffset (5.0f, 0.0f, 0.0f, 10.0f), 5.0f, 1.0e-6f);
    }
};

class LicenseHelpersTests : public juce::UnitTest
{
public:
    LicenseHelpersTests() : juce::UnitTest ("License icons and names", "Source") {}

    void runTest() override
    {
        using namespace SourceHelpers;
        beginTest ("Creative Commons icons of Freesound licenses");
        expect (getLicenseIconCodes ("http://creativecommons.org/publicdomain/zero/1.0/") == juce::StringArray ({ "cc", "zero" }));
        expect (getLicenseIconCodes ("https://creativecommons.org/licenses/by/4.0/") == juce::StringArray ({ "cc", "by" }));
        expect (getLicenseIconCodes ("http://creativecommons.org/licenses/by-nc/3.0/") == juce::StringArray ({ "cc", "by", "nc" }));
        expect (getLicenseIconCodes ("http://creativecommons.org/licenses/by-nc-sa/4.0/") == juce::StringArray ({ "cc", "by", "nc", "sa" }));
        expect (getLicenseIconCodes ("http://creativecommons.org/licenses/sampling+/1.0/") == juce::StringArray ({ "cc", "sampling" }));
        expect (getLicenseIconCodes ("Some other license").isEmpty());
        expect (getLicenseIconCodes ("").isEmpty());
        expectEquals (getShortLicenseName ("http://creativecommons.org/licenses/by-nc/3.0/"), juce::String ("CC BY-NC 3.0"));
        expectEquals (getShortLicenseName ("http://creativecommons.org/publicdomain/zero/1.0/"), juce::String ("CC0"));
    }
};

class ParameterUnitsTests : public juce::UnitTest
{
public:
    ParameterUnitsTests() : juce::UnitTest ("Modulation ranges in parameter units", "Source") {}

    void runTest() override
    {
        using namespace SourceHelpers;
        beginTest ("Normalised offsets and values to the units of the parameter and back");
        // Gain: -80..12 dB (range 92)
        expectWithinAbsoluteError (normalisedOffsetToParameterUnits (-0.13, -80.0f, 12.0f), -11.96, 1e-9);
        expectWithinAbsoluteError (parameterUnitsToNormalisedOffset (-11.96, -80.0f, 12.0f), -0.13, 1e-9);
        expectWithinAbsoluteError (normalisedToParameterValue (0.5, 10.0f, 20000.0f), 10005.0, 1e-9);
        expectWithinAbsoluteError (parameterValueToNormalised (10005.0, 10.0f, 20000.0f), 0.5, 1e-9);
        expectEquals (parameterUnitsToNormalisedOffset (1.0, 1.0f, 1.0f), 0.0);  // Empty range

        // The offset in parameter units is what the engine adds
        const float offset = (float) parameterUnitsToNormalisedOffset (-12.0, -80.0f, 12.0f);
        expectWithinAbsoluteError (applyModulationOffset (0.0f, offset, -80.0f, 12.0f), -12.0f, 1e-4f);

        beginTest ("Formatting and parsing");
        expectEquals (formatParameterAmount (-11.96, -80.0f, 12.0f, true), juce::String ("-12.0"));
        expectEquals (formatParameterAmount (6.0, -80.0f, 12.0f, true), juce::String ("+6.0"));
        expectEquals (formatParameterAmount (6.0, -80.0f, 12.0f, false), juce::String ("6.0"));
        expectEquals (formatParameterAmount (-0.001, -80.0f, 12.0f, true), juce::String ("0.0"));  // Not "-0.0"
        expectEquals (formatParameterAmount (0.25, 0.0f, 1.0f, true), juce::String ("+0.25"));
        expectEquals (formatParameterAmount (5000.0, 10.0f, 20000.0f, true), juce::String ("+5.00k"));
        expectEquals (formatParameterAmount (-19990.0, 10.0f, 20000.0f, true), juce::String ("-19.99k"));
        expectEquals (formatParameterAmount (440.0, 10.0f, 20000.0f, false), juce::String ("440.0"));
        expectEquals (parseParameterAmount ("+6"), 6.0);
        expectEquals (parseParameterAmount (" -12.5 "), -12.5);
        expectEquals (parseParameterAmount ("5k"), 5000.0);
        expectEquals (parseParameterAmount ("2.5 kHz"), 2500.0);

        beginTest ("Cutoff modulation in octaves");
        expect (isOctaveScaleParameter ("filterCutoff"));
        expect (! isOctaveScaleParameter ("gain"));
        const double octaves = getOctaveRange (10.0f, 20000.0f);
        expectWithinAbsoluteError (octaves, std::log2 (2000.0), 1e-9);
        expectEquals (getOctaveRange (0.0f, 1.0f), 0.0);
        // +1 octave doubles the cutoff at any value, -1 octave halves it
        const float oneOctave = (float) parameterUnitsToNormalisedOffset (1.0, 10.0f, 20000.0f, true);
        expectWithinAbsoluteError ((double) oneOctave, 1.0 / octaves, 1e-6);
        expectWithinAbsoluteError (applyModulationOffset (200.0f, oneOctave, 10.0f, 20000.0f, true), 400.0f, 0.01f);
        expectWithinAbsoluteError (applyModulationOffset (5000.0f, oneOctave, 10.0f, 20000.0f, true), 10000.0f, 0.1f);
        expectWithinAbsoluteError (applyModulationOffset (5000.0f, -oneOctave, 10.0f, 20000.0f, true), 2500.0f, 0.1f);
        expectEquals (applyModulationOffset (15000.0f, oneOctave, 10.0f, 20000.0f, true), 20000.0f, "Clamped");
        expectEquals (applyModulationOffset (5000.0f, 0.0f, 10.0f, 20000.0f, true), 5000.0f);
        expectWithinAbsoluteError (normalisedOffsetToParameterUnits (oneOctave * 2.0, 10.0f, 20000.0f, true), 2.0, 1e-6);
        // Normalised values on a logarithmic scale: the middle is the geometric mean
        expectWithinAbsoluteError (normalisedToParameterValue (0.0, 10.0f, 20000.0f, true), 10.0, 1e-6);
        expectWithinAbsoluteError (normalisedToParameterValue (1.0, 10.0f, 20000.0f, true), 20000.0, 1e-3);
        expectWithinAbsoluteError (normalisedToParameterValue (0.5, 10.0f, 20000.0f, true), std::sqrt (200000.0), 1e-3);
        expectWithinAbsoluteError (parameterValueToNormalised (std::sqrt (200000.0), 10.0f, 20000.0f, true), 0.5, 1e-9);
        expectEquals (formatOctaves (2.04), juce::String ("+2.0 oct"));
        expectEquals (formatOctaves (-1.25), juce::String ("-1.3 oct"));
        expectEquals (formatOctaves (-0.01), juce::String ("0.0 oct"));
        expectEquals (formatFrequency (0.354), juce::String ("0.35 Hz"));
        expectEquals (formatFrequency (12.46), juce::String ("12.5 Hz"));
        expectEquals (formatFrequency (440.2), juce::String ("440 Hz"));
        expectEquals (formatFrequency (2500.0), juce::String ("2.50 kHz"));
        {
            // LFO rate (0.01..30 Hz): +-1 octave from 1 Hz, as values or (unknown value, e.g. synced) as factors
            const float oneOctave = (float) (1.0 / getOctaveRange (minLfoRate, maxLfoRate));
            const auto arrow = juce::String (juce::CharPointer_UTF8 (" \xe2\x86\x92 "));
            const auto times = juce::String (juce::CharPointer_UTF8 ("\xc3\x97"));
            expectEquals (formatOctaveModulationRange (1.0, -oneOctave, oneOctave, minLfoRate, maxLfoRate), "0.50 Hz" + arrow + "2.00 Hz");
            expectEquals (formatOctaveModulationRange (0.0, -oneOctave, oneOctave, minLfoRate, maxLfoRate), times + "0.50" + arrow + times + "2.00");
            expectEquals (formatOctaveModulationRange (20.0, 0.0f, 1.0f, minLfoRate, maxLfoRate), "20.0 Hz" + arrow + "30.0 Hz", "Within the range");
        }
        expectEquals (parseParameterAmount ("+2 oct"), 2.0);

        beginTest ("Modulation targets: float sound parameters (not pitch shift and time stretch) and modulator settings");
        {
            using namespace ModulationTargets;
            expect (parse ("filterCutoff").valid);
            expect (parse ("filterCutoff").octaves);
            expect (parse ("attack").valid, "Envelope times can be mapped");
            expect (parse ("velSensitivity").valid);
            expect (! parse ("timeStretch").valid, "Re-renders the sample");
            expect (! parse ("pitchShift").valid);
            expect (! parse ("launchMode").valid, "Integer parameters can't");
            expect (! parse ("nonsense").valid);
            const auto name = makeModulatorTarget ("abc-123", Setting::lfoRate);
            expectEquals (name, juce::String ("modulator:abc-123:lfoRate"));
            const auto target = parse (name);
            expect (target.isModulatorSetting());
            expectEquals (target.modulatorUUID, juce::String ("abc-123"));
            expect (target.setting == Setting::lfoRate);
            expect (target.octaves, "Rates on a logarithmic scale");
            expectEquals (target.maxValue, SourceHelpers::maxLfoRate);
            expect (parse (makeModulatorTarget ("x", Setting::maxRange)).minValue == -1.0f);
            expect (! parse ("modulator:abc:nonsense").valid);
            expect (! parse ("modulator::lfoRate").valid);
            expect (hasSetting (ModulatorType::lfo, Setting::lfoRate));
            expect (! hasSetting (ModulatorType::lfo, Setting::attack));
            expect (hasSetting (ModulatorType::adsr, Setting::sustain));
            expect (hasSetting (ModulatorType::velocity, Setting::maxRange));
            expect (! hasSetting (ModulatorType::velocity, Setting::stepsRate));
        }
    }
};

class BeatLinesTests : public juce::UnitTest
{
public:
    BeatLinesTests() : juce::UnitTest ("Beat lines of the waveform", "Source") {}

    void runTest() override
    {
        using namespace SourceHelpers;
        beginTest ("Beats at the tempo from the anchor, in both directions");
        // 4 s at 120 BPM: a beat every 0.5 s = 0.125 of the sound, anchored at 0.25
        auto beats = getBeatPositions (4.0, 120.0, 0.25, 0.0, 1.0);
        expectEquals ((int) beats.size(), 9);  // 0, 0.125, ..., 1
        expectWithinAbsoluteError (beats.front(), 0.0, 1e-9);
        expectWithinAbsoluteError (beats[2], 0.25, 1e-9);
        expectWithinAbsoluteError (beats.back(), 1.0, 1e-9);

        beginTest ("Only the visible range, and none when there would be too many");
        beats = getBeatPositions (4.0, 120.0, 0.0, 0.3, 0.6);
        expectEquals ((int) beats.size(), 2);  // 0.375, 0.5
        expect (getBeatPositions (60.0, 120.0, 0.0, 0.0, 1.0).empty(), "A minute at 120 BPM: 121 beats, too many");
        expectEquals ((int) getBeatPositions (60.0, 120.0, 0.0, 0.0, 0.25).size(), 31, "Zoomed in: few enough");
        expectEquals ((int) getBeatPositions (19.5, 120.0, 0.0, 0.0, 1.0).size(), 40, "40 beats are drawn");
        expect (getBeatPositions (20.0, 120.0, 0.0, 0.0, 1.0).empty(), "41 are not");
        expect (getBeatPositions (0.0, 120.0, 0.0, 0.0, 1.0).empty());
        expect (getBeatPositions (4.0, 0.0, 0.0, 0.0, 1.0).empty());
    }
};

static ModulatorHelpersTests modulatorHelpersTests;
static BeatLinesTests beatLinesTests;
static ParameterUnitsTests parameterUnitsTests;
static LicenseHelpersTests licenseHelpersTests;
static NoteLayoutTests noteLayoutTests;
static ModulatorTypeTests modulatorTypeTests;
static NoteIndexTests noteIndexTests;
static StateHelpersTests stateHelpersTests;
static GraphHelpersTests graphHelpersTests;
