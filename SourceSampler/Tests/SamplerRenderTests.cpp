/*
  ==============================================================================

    SamplerRenderTests.cpp - loads real (generated) audio files into the
    synthesiser through SourceSound and checks the rendered audio.

  ==============================================================================
*/

#include <JuceHeader.h>
#include "TestUtils.h"
#include "SourceSamplerSynthesiser.h"
#include "SourceSamplerSound.h"
#include "SourceSamplerVoice.h"
#include "ModulationTargets.h"


class SamplerRenderTests : public juce::UnitTest
{
public:
    SamplerRenderTests() : juce::UnitTest ("Sampler rendering", "Source") {}

    static constexpr double sampleRate = 44100.0;
    static constexpr int blockSize = 512;

    struct Fixture
    {
        Fixture()
        {
            synth.prepare ({ sampleRate, (juce::uint32) blockSize, 2 });
            synth.setSamplerVoices (8);
            sineFile = TestUtils::writeSineWav (tmp.folder.getChildFile ("sine.wav"), 441.0, 2.0, sampleRate);
            preset = SourceHelpers::createEmptyPresetState();
            sounds = std::make_unique<SourceSoundList> (preset, [this] { return getContext(); });
        }

        GlobalContextStruct getContext()
        {
            GlobalContextStruct context;
            context.sampleRate = sampleRate;
            context.samplesPerBlock = blockSize;
            context.sampler = &synth;
            context.sourceDataLocation = tmp.folder;
            context.soundsDownloadLocation = tmp.folder;
            context.presetFilesLocation = tmp.folder;
            context.tmpFilesLocation = tmp.folder;
            return context;
        }

        /** Adds a non-Freesound sound from a local file mapped to all notes with the given root note. */
        SourceSound* addSound (const juce::File& file, int rootNote)
        {
            juce::BigInteger allNotes;
            allNotes.setRange (0, 128, true);
            auto soundState = SourceHelpers::createSourceSoundAndSourceSamplerSoundFromProperties (
                -1, file.getFileNameWithoutExtension(), "", "", "", file.getFullPathName(), "wav", (int) file.getSize(), {}, allNotes, rootNote, 0, 0);
            preset.addChild (soundState, -1, nullptr);
            return sounds->getSoundWithUUID (soundState.getProperty (SourceIDs::uuid).toString());
        }

        juce::AudioBuffer<float> render (juce::MidiBuffer midi, int numBlocks = 1)
        {
            juce::AudioBuffer<float> output (2, blockSize * numBlocks);
            output.clear();
            for (int b = 0; b < numBlocks; ++b)
            {
                juce::AudioBuffer<float> block (output.getArrayOfWritePointers(), 2, b * blockSize, blockSize);
                juce::MidiBuffer blockMidi;
                if (b == 0)
                    blockMidi = midi;
                synth.renderNextBlock (block, blockMidi, 0, blockSize);
            }
            return output;
        }

        TestUtils::TemporaryFolder tmp;
        SourceSamplerSynthesiser synth;
        juce::File sineFile;
        juce::ValueTree preset;
        std::unique_ptr<SourceSoundList> sounds;
    };

    static juce::MidiBuffer noteOn (int note, int channel = 1)
    {
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (channel, note, (juce::uint8) 127), 0);
        return midi;
    }

    static juce::MidiBuffer noteOff (int note, int channel = 1)
    {
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOff (channel, note), 0);
        return midi;
    }

    void runTest() override
    {
        beginTest ("Sounds are loaded asynchronously and added to the synth");
        {
            Fixture f;
            auto* sound = f.addSound (f.sineFile, 60);
            expect (sound != nullptr);
            expect (TestUtils::runMessageLoopUntil ([&] { return f.synth.getNumSounds() == 1; }), "Sound was not loaded");
            expect ((bool) sound->state.getProperty (SourceIDs::allSoundsLoaded));
            auto sample = sound->state.getChildWithName (SourceIDs::SOUND_SAMPLE);
            expectWithinAbsoluteError ((float) sample.getProperty (SourceIDs::duration), 2.0f, 0.01f);
            expect ((bool) sample.getProperty (SourceIDs::downloadCompleted));
            expect (f.tmp.folder.getChildFile (sample.getProperty (SourceIDs::uuid).toString() + ".wav").existsAsFile(), "Waveform file not written");
        }

        beginTest ("Note on produces audio, root note plays at original pitch and an octave up doubles the frequency");
        {
            Fixture f;
            auto* sound = f.addSound (f.sineFile, 60);
            expect (TestUtils::runMessageLoopUntil ([&] { return f.synth.getNumSounds() == 1; }));
            sound->setParameterByNameFloat (SourceIDs::gain, 0.0f, false);
            // Measure frequency in the steady-state part (skip the first blocks with the attack/filter transients)
            auto steadyState = [] (juce::AudioBuffer<float>& b) { return juce::AudioBuffer<float> (b.getArrayOfWritePointers(), 1, 4 * blockSize, b.getNumSamples() - 4 * blockSize); };
            auto atRoot = f.render (noteOn (60), 24);
            expectGreaterThan (TestUtils::rms (atRoot), 0.1f);
            auto atRootSteady = steadyState (atRoot);
            const int crossingsAtRoot = TestUtils::countPositiveZeroCrossings (atRootSteady);
            expectWithinAbsoluteError (crossingsAtRoot, (int) (441.0 * atRootSteady.getNumSamples() / sampleRate), 2);

            f.synth.allNotesOff (0, false);
            auto octaveUp = f.render (noteOn (72), 24);
            auto octaveUpSteady = steadyState (octaveUp);
            expectWithinAbsoluteError (TestUtils::countPositiveZeroCrossings (octaveUpSteady), crossingsAtRoot * 2, 4);
        }

        beginTest ("Gate mode stops the sound after note off and release");
        {
            Fixture f;
            auto* sound = f.addSound (f.sineFile, 60);
            expect (TestUtils::runMessageLoopUntil ([&] { return f.synth.getNumSounds() == 1; }));
            sound->setParameterByNameInt (SourceIDs::launchMode, LAUNCH_MODE_GATE);
            sound->setParameterByNameFloat (SourceIDs::release, 0.01f, false);
            f.render (noteOn (60), 4);
            f.render (noteOff (60), 4);  // 0.01s release is ~1 block
            auto afterRelease = f.render ({}, 2);
            expectEquals (TestUtils::rms (afterRelease), 0.0f);
        }

        beginTest ("Voices publish their envelopes and the signal before the filter (for the UI)");
        {
            Fixture f;
            auto* sound = f.addSound (f.sineFile, 60);
            expect (TestUtils::runMessageLoopUntil ([&] { return f.synth.getNumSounds() == 1; }));
            sound->setParameterByNameInt (SourceIDs::launchMode, LAUNCH_MODE_GATE);
            sound->setParameterByNameFloat (SourceIDs::attack, 0.0f, false);
            sound->setParameterByNameFloat (SourceIDs::release, 0.5f, false);
            f.render (noteOn (60), 8);
            SourceSamplerVoice* voice = nullptr;
            for (int i = 0; i < f.synth.getNumVoices(); ++i)
                if (f.synth.getVoice (i)->isVoiceActive())
                    voice = static_cast<SourceSamplerVoice*> (f.synth.getVoice (i));
            expect (voice != nullptr);
            if (voice != nullptr)
            {
                auto envelopes = voice->getPublishedEnvelopes();
                expectWithinAbsoluteError (envelopes.noteSeconds, (float) (8 * blockSize / sampleRate), 1.0e-4f);
                expectEquals (envelopes.envelopeReleaseSeconds, -1.0f);
                expectWithinAbsoluteError (envelopes.amplitude, 1.0f, 1.0e-3f);
                expect ((int) voice->getAnalysisWriteCount() >= 8 * blockSize);
                // The analysis buffer has the (sine) signal before the filter
                float peak = 0.0f;
                const auto count = voice->getAnalysisWriteCount();
                for (uint32_t k = 1; k <= 256; ++k)
                    peak = juce::jmax (peak, std::abs (voice->getAnalysisSample (count - k)));
                expectGreaterThan (peak, 0.1f);

                f.render (noteOff (60), 4);
                envelopes = voice->getPublishedEnvelopes();
                expectWithinAbsoluteError (envelopes.envelopeReleaseSeconds, (float) (8 * blockSize / sampleRate), 1.0e-4f);
                expectWithinAbsoluteError (envelopes.modulatorReleaseSeconds, envelopes.envelopeReleaseSeconds, 1.0e-6f);
                expectLessThan (envelopes.amplitude, 1.0f);
                expectGreaterThan (envelopes.amplitude, 0.0f);
            }
        }

        beginTest ("Release fades out from the current level also with sustain 0");
        {
            Fixture f;
            auto* sound = f.addSound (f.sineFile, 60);
            expect (TestUtils::runMessageLoopUntil ([&] { return f.synth.getNumSounds() == 1; }));
            sound->setParameterByNameInt (SourceIDs::launchMode, LAUNCH_MODE_GATE);
            sound->setParameterByNameFloat (SourceIDs::attack, 0.0f, false);
            sound->setParameterByNameFloat (SourceIDs::decay, 2.0f, false);
            sound->setParameterByNameFloat (SourceIDs::sustain, 0.0f, false);
            sound->setParameterByNameFloat (SourceIDs::release, 0.5f, false);
            const float held = TestUtils::rms (f.render (noteOn (60), 8));
            // 4 blocks (46 ms) into a 0.5 s release the level must still be high (it used to stop at once with sustain 0)
            const float released = TestUtils::rms (f.render (noteOff (60), 4));
            expectGreaterThan (released, held * 0.7f);
            expectGreaterThan (TestUtils::rms (f.render ({}, 4)), 0.0f);
        }

        beginTest ("The filter envelope keeps its timing when the sound is rendered in chunks (modulators)");
        {
            for (bool withModulator : { false, true })
            {
                Fixture f;
                auto* sound = f.addSound (f.sineFile, 60);
                expect (TestUtils::runMessageLoopUntil ([&] { return f.synth.getNumSounds() == 1; }));
                sound->setParameterByNameInt (SourceIDs::launchMode, LAUNCH_MODE_GATE);
                sound->setParameterByNameFloat (SourceIDs::filterAttack, 1.0f, false);
                if (withModulator)
                    sound->addOrEditModulator (juce::Uuid().toString(), MODULATOR_TYPE_LFO, "gain", 0.0f, 0.0f, SourceHelpers::lfoTriangle, 1.0f, 0.1f, 0.2f, 0.3f, 0.4f);
                f.render (noteOn (60), 43);  // ~0.5 s
                SourceSamplerVoice* voice = nullptr;
                for (int i = 0; i < f.synth.getNumVoices(); ++i)
                    if (f.synth.getVoice (i)->isVoiceActive())
                        voice = static_cast<SourceSamplerVoice*> (f.synth.getVoice (i));
                expect (voice != nullptr);
                if (voice != nullptr)
                    expectWithinAbsoluteError (voice->getPublishedEnvelopes().filter, (float) (43 * blockSize / sampleRate), 0.02f,
                                               withModulator ? "With a modulator" : "Without modulators");
            }
        }

        beginTest ("The filter type changes the filter of the voices (high-pass removes a low sine)");
        {
            float levels[3] = {};
            for (int type = 0; type < 3; ++type)
            {
                Fixture f;
                auto* sound = f.addSound (f.sineFile, 60);
                expect (TestUtils::runMessageLoopUntil ([&] { return f.synth.getNumSounds() == 1; }));
                sound->setParameterByNameInt (SourceIDs::filterType, type);
                sound->setParameterByNameFloat (SourceIDs::filterCutoff, 8000.0f, false);
                f.render (noteOn (60), 4);
                levels[type] = TestUtils::rms (f.render ({}, 8));
            }
            expectGreaterThan (levels[0], 0.05f, "Low-pass at 8 kHz keeps a 441 Hz sine");
            expectLessThan (levels[2], levels[0] * 0.1f, "High-pass at 8 kHz removes it");
            expectLessThan (levels[1], levels[0] * 0.5f, "Band-pass at 8 kHz reduces it");
        }

        beginTest ("Trigger mode keeps playing after note off");
        {
            Fixture f;
            auto* sound = f.addSound (f.sineFile, 60);
            expect (TestUtils::runMessageLoopUntil ([&] { return f.synth.getNumSounds() == 1; }));
            sound->setParameterByNameInt (SourceIDs::launchMode, LAUNCH_MODE_TRIGGER);
            f.render (noteOn (60), 2);
            f.render (noteOff (60), 2);
            expectGreaterThan (TestUtils::rms (f.render ({}, 2)), 0.01f);
        }

        beginTest ("Loop mode keeps playing past the end of the sound");
        {
            Fixture f;
            auto shortFile = TestUtils::writeSineWav (f.tmp.folder.getChildFile ("short.wav"), 441.0, 0.1, sampleRate);
            auto* sound = f.addSound (shortFile, 60);
            expect (TestUtils::runMessageLoopUntil ([&] { return f.synth.getNumSounds() == 1; }));
            sound->setParameterByNameInt (SourceIDs::launchMode, LAUNCH_MODE_LOOP);
            f.render (noteOn (60), 40);  // ~0.46s, much longer than the sound
            expectGreaterThan (TestUtils::rms (f.render ({}, 4)), 0.05f);
            f.synth.allNotesOff (0, false);
            sound->setParameterByNameInt (SourceIDs::launchMode, LAUNCH_MODE_GATE);
            f.render (noteOn (60), 40);
            expectEquals (TestUtils::rms (f.render ({}, 4)), 0.0f, "Without looping the sound should have ended");
        }

        beginTest ("Reverb with dry level 1 and no wet signal leaves the level unchanged");
        {
            Fixture f;
            auto* sound = f.addSound (f.sineFile, 60);
            expect (TestUtils::runMessageLoopUntil ([&] { return f.synth.getNumSounds() == 1; }));
            sound->setParameterByNameFloat (SourceIDs::gain, 0.0f, false);
            // (Velocity no longer changes the gain unless the sound has a velocity modulator)
            juce::Reverb::Parameters params;
            params.wetLevel = 0.0f;
            params.dryLevel = 1.0f;
            f.synth.setReverbParameters (params);
            auto output = f.render (noteOn (60), 24);
            juce::AudioBuffer<float> steady (output.getArrayOfWritePointers(), 2, 8 * blockSize, output.getNumSamples() - 8 * blockSize);
            // Mono sine of amplitude 0.5 (RMS 0.354) played centered (pan gain 1 on each channel). The voice's ladder
            // filter saturates slightly (~1 dB), but the output must not be boosted (it was +6 dB before compensating
            // for juce::Reverb's internal dry scale factor)
            const float expectedRms = 0.5f / std::sqrt (2.0f);
            const float levelDb = juce::Decibels::gainToDecibels (TestUtils::rms (steady) / expectedRms);
            expect (levelDb > -2.0f && levelDb < 0.5f, "Unexpected level: " + juce::String (levelDb) + " dB");
        }

        beginTest ("Gain parameter changes the output level");
        {
            Fixture f;
            auto* sound = f.addSound (f.sineFile, 60);
            expect (TestUtils::runMessageLoopUntil ([&] { return f.synth.getNumSounds() == 1; }));
            sound->setParameterByNameFloat (SourceIDs::gain, 0.0f, false);
            const float loud = TestUtils::rms (f.render (noteOn (60), 10));
            f.synth.allNotesOff (0, false);
            sound->setParameterByNameFloat (SourceIDs::gain, -40.0f, false);
            const float quiet = TestUtils::rms (f.render (noteOn (60), 10));
            expectGreaterThan (loud, quiet * 20.0f);
        }

        beginTest ("Sounds only respond to their MIDI channel");
        {
            Fixture f;
            auto* sound = f.addSound (f.sineFile, 60);
            expect (TestUtils::runMessageLoopUntil ([&] { return f.synth.getNumSounds() == 1; }));
            sound->setParameterByNameInt (SourceIDs::midiChannel, 2);
            expectEquals (TestUtils::rms (f.render (noteOn (60, 1), 2)), 0.0f);
            expectGreaterThan (TestUtils::rms (f.render (noteOn (60, 2), 2)), 0.01f);
        }

        beginTest ("Time stretch is computed in the background and changes the playback length");
        {
            Fixture f;
            auto* sound = f.addSound (f.sineFile, 60);
            expect (TestUtils::runMessageLoopUntil ([&] { return f.synth.getNumSounds() == 1; }));
            auto* samplerSound = sound->getFirstLinkedSourceSamplerSound();
            const int originalLength = samplerSound->getLengthInSamples();
            // Start a note so the swap happens while a voice is playing
            f.render (noteOn (60), 1);
            sound->setParameterByNameFloat (SourceIDs::timeStretch, 2.0f, false);
            expect (TestUtils::runMessageLoopUntil ([&] {
                f.render ({}, 1);  // Keep rendering while the stretch thread runs
                return samplerSound->getLengthInSamples() != originalLength && ! samplerSound->isComputingStretch(); }, 10000));
            expectWithinAbsoluteError (samplerSound->getLengthInSamples(), originalLength * 2, 4);
            expectEquals (samplerSound->getAudioData()->getNumSamples(), originalLength, "Original data should not change");
        }

        beginTest ("Scheduled sound deletion stops voices and the sound can then be removed");
        {
            Fixture f;
            auto* sound = f.addSound (f.sineFile, 60);
            expect (TestUtils::runMessageLoopUntil ([&] { return f.synth.getNumSounds() == 1; }));
            f.render (noteOn (60), 1);
            sound->scheduleSoundDeletion();
            expect (sound->isScheduledForDeletion());
            expectEquals (TestUtils::rms (f.render (noteOn (60), 1)), 0.0f, "Scheduled sounds should not play");
            expect (TestUtils::runMessageLoopUntil ([&] { return sound->shouldBeDeleted(); }, 2000));
            f.sounds->removeSoundWithUUID (sound->getUUID());
            expectEquals (f.synth.getNumSounds(), 0);
            expectEquals (f.sounds->objects.size(), 0);
        }

        beginTest ("MPE: notes on any channel play regardless of the global/sound MIDI channel");
        {
            Fixture f;
            auto* sound = f.addSound (f.sineFile, 60);
            expect (TestUtils::runMessageLoopUntil ([&] { return f.synth.getNumSounds() == 1; }));
            f.synth.setGlobalMidiInChannel (3);
            expectEquals (TestUtils::rms (f.render (noteOn (60, 5), 2)), 0.0f, "Without MPE the global channel filters notes");
            f.synth.allNotesOff (0, false);
            f.synth.setMpeSettings (true, 48);
            expectGreaterThan (TestUtils::rms (f.render (noteOn (60, 5), 2)), 0.01f);
            f.synth.allNotesOff (0, false);
            sound->setParameterByNameInt (SourceIDs::midiChannel, 2);
            expectGreaterThan (TestUtils::rms (f.render (noteOn (60, 7), 2)), 0.01f);
        }

        // Steady-state frequency measurement (number of positive zero crossings in the part after the note onset)
        auto steadyCrossings = [] (juce::AudioBuffer<float>& b)
        {
            juce::AudioBuffer<float> steady (b.getArrayOfWritePointers(), 1, 4 * blockSize, b.getNumSamples() - 4 * blockSize);
            return TestUtils::countPositiveZeroCrossings (steady);
        };
        auto pitchBend = [] (int channel, int value)
        {
            juce::MidiBuffer midi;
            midi.addEvent (juce::MidiMessage::pitchWheel (channel, value), 0);
            return midi;
        };

        beginTest ("MPE: per-note pitch bend (glide) uses the MPE bend range, also when sent before the note-on");
        {
            Fixture f;
            auto* sound = f.addSound (f.sineFile, 60);
            expect (TestUtils::runMessageLoopUntil ([&] { return f.synth.getNumSounds() == 1; }));
            sound->setParameterByNameFloat (SourceIDs::gain, 0.0f, false);
            f.synth.setMpeSettings (true, 48);
            auto reference = f.render (noteOn (60, 2), 24);
            const int referenceCrossings = steadyCrossings (reference);
            f.synth.allNotesOff (0, false);

            // +12 semitones with a 48 semitone range, sent before the note-on (as MPE controllers do)
            f.render (pitchBend (3, 8192 + 2048), 1);
            auto bent = f.render (noteOn (60, 3), 24);
            expectWithinAbsoluteError (steadyCrossings (bent), referenceCrossings * 2, 4);
            f.synth.allNotesOff (0, false);

            // A bend on another member channel does not affect this note
            f.render (pitchBend (4, 8192), 1);
            f.render (noteOn (60, 4), 1);
            f.render (pitchBend (5, 8192 + 2048), 1);
            auto unaffected = f.render ({}, 24);
            expectWithinAbsoluteError (steadyCrossings (unaffected), referenceCrossings, 3);
        }

        beginTest ("MPE: master channel pitch bend affects all notes with the sound's bend range");
        {
            Fixture f;
            auto* sound = f.addSound (f.sineFile, 60);
            expect (TestUtils::runMessageLoopUntil ([&] { return f.synth.getNumSounds() == 1; }));
            sound->setParameterByNameFloat (SourceIDs::pitchBendRangeUp, 12.0f, false);
            f.synth.setMpeSettings (true, 48);
            auto reference = f.render (noteOn (60, 2), 24);
            const int referenceCrossings = steadyCrossings (reference);
            f.synth.allNotesOff (0, false);
            f.render (noteOn (60, 6), 1);
            f.render (pitchBend (MPE_MASTER_CHANNEL, 16383), 1);  // Full bend up = +12 semitones
            auto bent = f.render ({}, 24);
            expectWithinAbsoluteError (steadyCrossings (bent), referenceCrossings * 2, 4);
        }

        beginTest ("MPE: slide and glide modulators modulate parameters per note, only when MPE is enabled");
        {
            Fixture f;
            auto* sound = f.addSound (f.sineFile, 60);
            expect (TestUtils::runMessageLoopUntil ([&] { return f.synth.getNumSounds() == 1; }));
            // Slide 0 -> gain -1 (silent), slide 1 -> no offset
            const auto slideUuid = juce::Uuid().toString();
            sound->addOrEditModulator (slideUuid, MODULATOR_TYPE_SLIDE, "gain", -1.0f, 0.0f, 0, 1.0f, 0.1f, 0.1f, 1.0f, 0.1f);
            auto slide = [] (int channel, int value)
            {
                juce::MidiBuffer midi;
                midi.addEvent (juce::MidiMessage::controllerEvent (channel, MPE_SLIDE_CC, value), 0);
                return midi;
            };

            f.synth.setMpeSettings (false, 48);
            f.render (slide (2, 0), 1);
            const float withoutMpe = TestUtils::rms (f.render (noteOn (60, 2), 8));
            expectGreaterThan (withoutMpe, 0.01f, "Slide modulators do nothing when MPE is disabled");
            f.synth.allNotesOff (0, false);

            f.synth.setMpeSettings (true, 48);
            f.render (slide (2, 0), 1);
            const float silent = TestUtils::rms (f.render (noteOn (60, 2), 8));
            f.synth.allNotesOff (0, false);
            f.render (slide (3, 127), 1);
            const float loud = TestUtils::rms (f.render (noteOn (60, 3), 8));
            expectLessThan (silent, 0.001f);
            expectWithinAbsoluteError (loud, withoutMpe, withoutMpe * 0.05f);
            expectEquals ((float) sound->state.getProperty (SourceIDs::gain), SourceDefaults::gain, "The sound parameter itself must not change");

            // Changing the slide while the note plays changes its level
            f.render (slide (3, 0), 2);
            expectLessThan (TestUtils::rms (f.render ({}, 4)), 0.001f);
            f.synth.allNotesOff (0, false);
            sound->removeModulator (slideUuid);

            // Glide: no offset at the centre, min when bent down (silent), max when bent up
            sound->addOrEditModulator (juce::Uuid().toString(), MODULATOR_TYPE_GLIDE, "gain", -1.0f, 0.0f, 0, 1.0f, 0.1f, 0.1f, 1.0f, 0.1f);
            auto bend = [] (int channel, int value)
            {
                juce::MidiBuffer midi;
                midi.addEvent (juce::MidiMessage::pitchWheel (channel, value), 0);
                return midi;
            };
            f.render (bend (4, 8192), 1);
            expectWithinAbsoluteError (TestUtils::rms (f.render (noteOn (60, 4), 8)), withoutMpe, withoutMpe * 0.05f, "Centre: no offset");
            f.render (bend (4, 0), 2);
            expectLessThan (TestUtils::rms (f.render ({}, 4)), 0.001f, "Bent down: min offset");
        }

        beginTest ("Free-running LFOs are shared by the voices of the sound and don't restart with the notes");
        {
            // Square LFO at 1 Hz on the gain: full level during the first half of each cycle, silent during the second
            auto levelOfNewNote = [&] (bool freeRunning)
            {
                Fixture f;
                auto* sound = f.addSound (f.sineFile, 60);
                expect (TestUtils::runMessageLoopUntil ([&] { return f.synth.getNumSounds() == 1; }));
                const auto uuid = juce::Uuid().toString();
                sound->addOrEditModulator (uuid, MODULATOR_TYPE_LFO, "gain", -1.0f, 0.0f, SourceHelpers::lfoSquare, 1.0f, 0.1f, 0.1f, 1.0f, 0.1f,
                                           0.0f, false, SourceDefaults::lfoSyncDivision, SourceDefaults::lfoAttackDivision,
                                           SourceDefaults::numSteps, SourceDefaults::stepsRate, SourceDefaults::stepsSyncLength, {}, freeRunning);
                expect ((bool) sound->state.getChildWithProperty (SourceIDs::uuid, uuid).getProperty (SourceIDs::lfoFreeRunning) == freeRunning);
                // A first note starts the LFO, then 0.6 s later (second half of the cycle) a new note starts
                f.render (noteOn (60), 4);
                f.synth.allNotesOff (0, false);
                f.render ({}, (int) (0.6 * sampleRate / blockSize) - 4);
                f.render (noteOn (64), 1);
                return TestUtils::rms (f.render ({}, 4));
            };
            const float restarted = levelOfNewNote (false);
            const float freeRunning = levelOfNewNote (true);
            expectGreaterThan (restarted, 0.05f, "A normal LFO restarts with the note (first half of the cycle)");
            expectLessThan (freeRunning, restarted * 0.01f, "A free-running LFO continues its cycle (second half)");

            // Two voices of the sound started at different times have the same LFO value
            Fixture f;
            auto* sound = f.addSound (f.sineFile, 60);
            expect (TestUtils::runMessageLoopUntil ([&] { return f.synth.getNumSounds() == 1; }));
            SourceSound::Modulator lfo;
            lfo.lfoWaveform = SourceHelpers::lfoSawUp;
            lfo.lfoRate = 2.0f;
            lfo.lfoFreeRunning = true;
            const float atStart = sound->getFreeRunningLfoSignal (0, lfo, 1000, sampleRate, 0.5);
            const float later = sound->getFreeRunningLfoSignal (0, lfo, 1000 + (juce::int64) (0.1 * sampleRate), sampleRate, 0.5);
            expectWithinAbsoluteError (later - atStart, 0.2f, 0.001f, "The phase advances with the clock");
            expectWithinAbsoluteError (sound->getFreeRunningLfoSignal (0, lfo, 1000, sampleRate, 0.5), atStart, 0.001f,
                                       "Earlier times (another voice rendering the same block) give the same values");
            expectWithinAbsoluteError (sound->getFreeRunningLfoSignal (0, lfo, 1000 + (juce::int64) (0.1 * sampleRate), sampleRate, 0.5), later, 0.001f);

            // Rate modulation (from other free-running LFOs): +1 octave doubles the speed
            const float oneOctave = (float) (1.0 / SourceHelpers::getOctaveRange (SourceHelpers::minLfoRate, SourceHelpers::maxLfoRate));
            const auto t0 = 1000 + (juce::int64) (0.1 * sampleRate);
            const float fast = sound->getFreeRunningLfoSignal (0, lfo, t0 + (juce::int64) (0.1 * sampleRate), sampleRate, 0.0, oneOctave);
            expectWithinAbsoluteError (fast - later, 0.4f, 0.001f, "2 Hz + 1 octave = 4 Hz: 0.4 cycles in 0.1 s");

            // Synced: locked to the beat clock, one cycle per division ("1/4": a beat), whatever the time
            SourceSound::Modulator synced = lfo;
            synced.lfoSync = true;
            synced.lfoSyncDivision = 8;  // 1/4
            expectWithinAbsoluteError (sound->getFreeRunningLfoSignal (1, synced, 5000, sampleRate, 2.25), 0.25f, 0.001f);
            expectWithinAbsoluteError (sound->getFreeRunningLfoSignal (1, synced, 9000, sampleRate, 7.75), 0.75f, 0.001f);
            synced.lfoSyncDivision = 3;  // 1 bar
            expectWithinAbsoluteError (sound->getFreeRunningLfoSignal (1, synced, 9000, sampleRate, 6.0), 0.5f, 0.001f);

            // The synth's beat clock: counts beats at the tempo and is aligned by the host/Link
            f.synth.setCurrentBpm (120.0);
            f.synth.setBeatPosition (10.0);
            f.render ({}, 1);
            const auto now = f.synth.getSampleTime();
            expectWithinAbsoluteError (f.synth.getBeatAtTime (now), 10.0 + (double) blockSize / sampleRate * 2.0, 1.0e-6);
            f.synth.setCurrentBpm (60.0);
            f.render ({}, 1);
            expectWithinAbsoluteError (f.synth.getBeatAtTime (f.synth.getSampleTime()), 10.0 + (double) blockSize / sampleRate * 3.0, 1.0e-6,
                                       "Tempo changes continue from the current beat");
        }

        beginTest ("Modulators: state, validation and removal");
        {
            Fixture f;
            auto* sound = f.addSound (f.sineFile, 60);
            const auto uuid = juce::Uuid().toString();
            sound->addOrEditModulator (uuid, MODULATOR_TYPE_LFO, "gain", 0.0f, 0.5f, SourceHelpers::lfoTriangle, 3.0f, 0.1f, 0.2f, 0.3f, 0.4f);
            auto modulator = sound->state.getChildWithProperty (SourceIDs::uuid, uuid);
            expect (modulator.hasType (SourceIDs::MODULATOR));
            expectEquals (modulator.getProperty (SourceIDs::parameterName).toString(), juce::String ("gain"));
            expectEquals ((float) modulator.getProperty (SourceIDs::lfoRate), 3.0f);
            sound->addOrEditModulator (uuid, MODULATOR_TYPE_ADSR, "pitch", -2.0f, 1.0f, 0, 1.0f, 0.1f, 0.2f, 0.3f, 0.4f);
            expectEquals (modulator.getProperty (SourceIDs::modulatorType).toString(), juce::String (MODULATOR_TYPE_ADSR));
            expectEquals ((float) modulator.getProperty (SourceIDs::minRange), -1.0f, "Ranges are clamped to -1..1");
            sound->addOrEditModulator (juce::Uuid().toString(), MODULATOR_TYPE_LFO, "launchMode", 0.0f, 1.0f, 0, 1.0f, 0.1f, 0.2f, 0.3f, 0.4f);
            sound->addOrEditModulator (juce::Uuid().toString(), "wobble", "gain", 0.0f, 1.0f, 0, 1.0f, 0.1f, 0.2f, 0.3f, 0.4f);
            int numModulators = 0;
            for (const auto& child : sound->state)
                numModulators += child.hasType (SourceIDs::MODULATOR) ? 1 : 0;
            expectEquals (numModulators, 1, "Integer parameters and unknown types are rejected");
            expect (sound->hasModulators());
            sound->removeModulator (uuid);
            expect (! sound->hasModulators());
            expect (! sound->state.getChildWithProperty (SourceIDs::uuid, uuid).isValid());
        }

        beginTest ("Sounds remember the last value of each CC received on their channel (for the UI)");
        {
            Fixture f;
            auto* sound = f.addSound (f.sineFile, 60);
            expectEquals (sound->getLastCcValue (74), -1.0f, "Nothing received yet");
            sound->applyMidiCCModulations (1, 74, 127);
            expectEquals (sound->getLastCcValue (74), 1.0f);
            expectEquals (sound->getLastCcValue (1), -1.0f);
            expectEquals (sound->getLastCcValue (200), -1.0f);
        }

        beginTest ("Old Mod/Vel parameters are converted to pressure and velocity modulators");
        {
            auto soundState = SourceHelpers::createEmptySourceSoundState();
            soundState.setProperty (SourceIDs::filterCutoff, 1000.0f, nullptr);
            soundState.setProperty ("mod2GainAmt", 6.0f, nullptr);
            soundState.setProperty ("mod2CutoffAmt", 10.0f, nullptr);
            soundState.setProperty ("mod2PitchAmt", 0.0f, nullptr);
            soundState.setProperty ("mod2PlayheadPos", 0.0f, nullptr);
            soundState.setProperty ("vel2GainAmt", 0.5f, nullptr);
            soundState.setProperty ("vel2CutoffAmt", 0.0f, nullptr);
            SourceSound::convertLegacyModulationParameters (soundState);
            std::vector<juce::ValueTree> modulators;
            for (const auto& child : soundState)
                if (child.hasType (SourceIDs::MODULATOR))
                    modulators.push_back (child);
            expectEquals ((int) modulators.size(), 5, "Only parameters that were not 0 (Mod: pressure and mod wheel)");
            auto find = [&modulators] (const juce::String& type, const juce::String& parameter)
            {
                for (const auto& m : modulators)
                    if (m.getProperty (SourceIDs::modulatorType).toString() == type && m.getProperty (SourceIDs::parameterName).toString() == parameter)
                        return m;
                return juce::ValueTree();
            };
            auto gain = find (MODULATOR_TYPE_PRESSURE, "gain");
            expect (gain.isValid());
            expect (find (MODULATOR_TYPE_MOD_WHEEL, "gain").isValid(), "The old Mod parameters also responded to the mod wheel");
            expect (find (MODULATOR_TYPE_MOD_WHEEL, "filterCutoff").isValid());
            expectWithinAbsoluteError ((float) gain.getProperty (SourceIDs::maxRange), 6.0f / 92.0f, 1.0e-4f);
            auto cutoff = find (MODULATOR_TYPE_PRESSURE, "filterCutoff");
            expect (cutoff.isValid());
            expectWithinAbsoluteError ((float) cutoff.getProperty (SourceIDs::maxRange), (float) (std::log2 (11.0) / std::log2 (2000.0)), 1.0e-4f,
                                       "Cutoff x11 at full aftertouch (log2 (11) octaves of the 11 octaves of the range)");
            expectWithinAbsoluteError (SourceHelpers::applyModulationOffset (1000.0f, (float) cutoff.getProperty (SourceIDs::maxRange), 10.0f, 20000.0f, true),
                                       11000.0f, 1.0f);
            auto velocity = find (MODULATOR_TYPE_VELOCITY, "gain");
            expect (velocity.isValid());
            expectWithinAbsoluteError ((float) velocity.getProperty (SourceIDs::minRange), juce::Decibels::gainToDecibels (0.5f) / 92.0f, 1.0e-3f);
            expectEquals ((float) velocity.getProperty (SourceIDs::maxRange), 0.0f);
            expect (! soundState.hasProperty ("mod2GainAmt") && ! soundState.hasProperty ("vel2GainAmt"), "Old properties removed");
            SourceSound::convertLegacyModulationParameters (soundState);
            int numAfter = 0;
            for (const auto& child : soundState)
                numAfter += child.hasType (SourceIDs::MODULATOR) ? 1 : 0;
            expectEquals (numAfter, 5, "Converting again does nothing");
        }

        beginTest ("Velocity, pressure and mod wheel modulators, and muted sounds");
        {
            Fixture f;
            auto* sound = f.addSound (f.sineFile, 60);
            expect (TestUtils::runMessageLoopUntil ([&] { return f.synth.getNumSounds() == 1; }));
            auto noteWithVelocity = [] (juce::uint8 velocity)
            {
                juce::MidiBuffer midi;
                midi.addEvent (juce::MidiMessage::noteOn (1, 60, velocity), 0);
                return midi;
            };
            // No velocity modulator: velocity doesn't change the level
            const float loudNoMod = TestUtils::rms (f.render (noteWithVelocity (127), 4));
            f.synth.allNotesOff (0, false);
            const float softNoMod = TestUtils::rms (f.render (noteWithVelocity (20), 4));
            f.synth.allNotesOff (0, false);
            expectWithinAbsoluteError (softNoMod, loudNoMod, loudNoMod * 0.02f);

            const auto velocityUuid = juce::Uuid().toString();
            sound->addOrEditModulator (velocityUuid, MODULATOR_TYPE_VELOCITY, "gain", -0.5f, 0.0f, 0, 1.0f, 0.1f, 0.1f, 1.0f, 0.1f);
            const float loud = TestUtils::rms (f.render (noteWithVelocity (127), 4));
            f.synth.allNotesOff (0, false);
            const float soft = TestUtils::rms (f.render (noteWithVelocity (20), 4));
            f.synth.allNotesOff (0, false);
            expectWithinAbsoluteError (loud, loudNoMod, loudNoMod * 0.02f, "Full velocity: max (0) offset");
            expectLessThan (soft, loud * 0.1f, "Low velocity: towards the min offset");
            sound->removeModulator (velocityUuid);

            // Pressure (channel pressure) moves the gain from min (silent) to max (normal)
            sound->addOrEditModulator (juce::Uuid().toString(), MODULATOR_TYPE_PRESSURE, "gain", -1.0f, 0.0f, 0, 1.0f, 0.1f, 0.1f, 1.0f, 0.1f);
            expectLessThan (TestUtils::rms (f.render (noteOn (60), 4)), 0.001f, "No pressure");
            juce::MidiBuffer pressure;
            pressure.addEvent (juce::MidiMessage::channelPressureChange (1, 127), 0);
            f.render (pressure, 2);
            expectGreaterThan (TestUtils::rms (f.render ({}, 4)), loudNoMod * 0.8f, "Full pressure");
            f.synth.allNotesOff (0, false);
            juce::MidiBuffer noPressure;
            noPressure.addEvent (juce::MidiMessage::channelPressureChange (1, 0), 0);
            f.render (noPressure, 1);

            // Polyphonic aftertouch (as the on-screen keyboard sends it when a key is slid up) is the note's pressure
            expectLessThan (TestUtils::rms (f.render (noteOn (60), 4)), 0.001f, "No aftertouch");
            juce::MidiBuffer polyPressure;
            polyPressure.addEvent (juce::MidiMessage::aftertouchChange (1, 60, 127), 0);
            f.render (polyPressure, 2);
            expectGreaterThan (TestUtils::rms (f.render ({}, 4)), loudNoMod * 0.8f, "Full aftertouch of the note");
            f.synth.allNotesOff (0, false);
            juce::MidiBuffer noPolyPressure;
            noPolyPressure.addEvent (juce::MidiMessage::aftertouchChange (1, 60, 0), 0);
            f.render (noPolyPressure, 1);

            // The mod wheel is its own modulator: it doesn't move pressure modulators
            juce::MidiBuffer wheelUp;
            wheelUp.addEvent (juce::MidiMessage::controllerEvent (1, 1, 127), 0);
            f.render (wheelUp, 1);
            expectLessThan (TestUtils::rms (f.render (noteOn (60), 4)), 0.001f, "The mod wheel doesn't move pressure modulators");
            f.synth.allNotesOff (0, false);
            const auto pressureUuid = sound->state.getChildWithProperty (SourceIDs::modulatorType, MODULATOR_TYPE_PRESSURE).getProperty (SourceIDs::uuid).toString();
            sound->removeModulator (pressureUuid);
            sound->addOrEditModulator (juce::Uuid().toString(), MODULATOR_TYPE_MOD_WHEEL, "gain", -1.0f, 0.0f, 0, 1.0f, 0.1f, 0.1f, 1.0f, 0.1f);
            expectGreaterThan (TestUtils::rms (f.render (noteOn (60), 4)), loudNoMod * 0.8f, "Mod wheel up: max offset");
            juce::MidiBuffer wheelDown;
            wheelDown.addEvent (juce::MidiMessage::controllerEvent (1, 1, 0), 0);
            f.render (wheelDown, 2);
            expectLessThan (TestUtils::rms (f.render ({}, 4)), 0.001f, "Mod wheel down: min offset");
            f.synth.allNotesOff (0, false);
            for (auto child = sound->state.getChildWithName (SourceIDs::MODULATOR); child.isValid(); child = sound->state.getChildWithName (SourceIDs::MODULATOR))
                sound->removeModulator (child.getProperty (SourceIDs::uuid).toString());

            // Muted sounds are silent (and unmuted again)
            sound->setMuted (true);
            expect ((bool) sound->state.getProperty (SourceIDs::muted));
            juce::MidiBuffer full;
            full.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 127), 0);
            full.addEvent (juce::MidiMessage::channelPressureChange (1, 127), 1);
            expectLessThan (TestUtils::rms (f.render (full, 4)), 1.0e-6f);
            sound->setMuted (false);
            expectGreaterThan (TestUtils::rms (f.render ({}, 4)), loudNoMod * 0.8f, "The voice kept playing while muted");
        }

        beginTest ("Manual slices: n markers make n + 1 slices, each note plays its slice");
        {
            Fixture f;
            auto* sound = f.addSound (f.sineFile, 60);  // 2 s, all notes mapped
            expect (TestUtils::runMessageLoopUntil ([&] { return f.synth.getNumSounds() == 1; }));
            expect (sound->getManualSlices().empty(), "New sounds have no manual slices");
            sound->setParameterByNameInt (SourceIDs::noteMappingMode, NOTE_MAPPING_MODE_SLICE);
            sound->setParameterByNameInt (SourceIDs::numSlices, SLICE_MODE_MANUAL);
            sound->setManualSlices ({ 1.0f, 0.5f });  // Unsorted on purpose
            expectEquals (sound->state.getProperty (SourceIDs::slices).toString(), juce::String ("0.5000,1.0000"));
            auto playPositionOf = [&f] (int note)
            {
                f.synth.allNotesOff (0, false);
                f.render (noteOn (note), 1);
                for (int i = 0; i < f.synth.getNumVoices(); ++i)
                    if (auto* voice = static_cast<SourceSamplerVoice*> (f.synth.getVoice (i)); voice->isVoiceActive())
                        return voice->getPublishedState().playPosition;
                return -1.0f;
            };
            // Note indices: all 128 notes are mapped, so note n has index n (3 slices: n % 3)
            expectWithinAbsoluteError (playPositionOf (60), 0.0f, 0.02f);
            expectWithinAbsoluteError (playPositionOf (61), 0.25f, 0.02f);
            expectWithinAbsoluteError (playPositionOf (62), 0.5f, 0.02f);
            expectWithinAbsoluteError (playPositionOf (63), 0.0f, 0.02f);

            // Equal slices ignore the markers
            sound->setParameterByNameInt (SourceIDs::numSlices, 4);
            expectWithinAbsoluteError (playPositionOf (61), 0.25f, 0.02f);
            expectWithinAbsoluteError (playPositionOf (63), 0.75f, 0.02f);
            expectEquals (sound->getManualSlices().size(), (size_t) 2, "Manual slices are kept");

            // Slices from the Freesound onsets (none for this local sound)
            expect (sound->getOnsetTimes().empty());
            sound->setManualSlices ({});
            expect (sound->getManualSlices().empty());
        }

        beginTest ("Slices of presets from older versions are converted; slices from onsets");
        {
            Fixture f;
            juce::BigInteger allNotes;
            allNotes.setRange (0, 8, true);
            // numSlices 0 meant "slices from the onsets": the onsets become the manual slices
            auto onsetsSound = SourceHelpers::createSourceSoundAndSourceSamplerSoundFromProperties (
                -1, "a", "", "", "", f.sineFile.getFullPathName(), "wav", 1, { "0.001", "0.5", "1.0" }, allNotes, 60, 0, 0);
            onsetsSound.removeProperty (SourceIDs::slices, nullptr);
            onsetsSound.setProperty (SourceIDs::numSlices, 0, nullptr);
            // numSlices 1 meant "one slice per mapped note": now that number of equal slices
            auto notesSound = SourceHelpers::createSourceSoundAndSourceSamplerSoundFromProperties (
                -1, "b", "", "", "", f.sineFile.getFullPathName(), "wav", 1, {}, allNotes, 60, 0, 0);
            notesSound.removeProperty (SourceIDs::slices, nullptr);
            notesSound.setProperty (SourceIDs::numSlices, 1, nullptr);
            f.preset.addChild (onsetsSound, -1, nullptr);
            f.preset.addChild (notesSound, -1, nullptr);
            auto* converted = f.sounds->getSoundWithUUID (onsetsSound.getProperty (SourceIDs::uuid).toString());
            expect (converted != nullptr);
            if (converted != nullptr)
            {
                expectEquals (onsetsSound.getProperty (SourceIDs::slices).toString(), juce::String ("0.5000,1.0000"), "Onset at the start dropped");
                expectEquals ((int) converted->getOnsetTimes().size(), 3);
                converted->setManualSlices ({});
                converted->setSlicesFromOnsets();
                expectEquals ((int) converted->getManualSlices().size(), 2);
            }
            expectEquals ((int) notesSound.getProperty (SourceIDs::numSlices), 8);
            // Sounds that already have the property are not converted again
            auto newSound = SourceHelpers::createSourceSoundAndSourceSamplerSoundFromProperties (
                -1, "c", "", "", "", f.sineFile.getFullPathName(), "wav", 1, { "0.5" }, allNotes, 60, 0, 0);
            f.preset.addChild (newSound, -1, nullptr);
            expectEquals (newSound.getProperty (SourceIDs::slices).toString(), juce::String(), "New sounds start without manual slices");
            expectEquals (SourceHelpers::cleanSliceTimes ({ 0.3f, -1.0f, 0.001f, 0.3f, 0.2f }).size(), (size_t) 2);
        }

        beginTest ("Modulators and MIDI CC mappings have a limit of 16 each per sound");
        {
            Fixture f;
            auto* sound = f.addSound (f.sineFile, 60);
            for (int i = 0; i < 17; ++i)
                sound->addOrEditModulator (juce::Uuid().toString(), MODULATOR_TYPE_LFO, "gain", 0.0f, 0.0f, 0, 1.0f, 0.1f, 0.1f, 1.0f, 0.1f);
            for (int i = 0; i < 17; ++i)
                sound->addOrEditMidiMapping (juce::Uuid().toString(), 10 + i, "gain", 0.0f, 1.0f);
            expectEquals (sound->getNumModulators(), 16);
            expectEquals (sound->getNumMidiCCMappings(), 16);
        }

        beginTest ("Modulators: a square LFO on gain modulates the level of each note, the default range does nothing");
        {
            Fixture f;
            auto* sound = f.addSound (f.sineFile, 60);
            expect (TestUtils::runMessageLoopUntil ([&] { return f.synth.getNumSounds() == 1; }));
            const float reference = TestUtils::rms (f.render (noteOn (60), 8));
            f.synth.allNotesOff (0, false);

            const auto uuid = juce::Uuid().toString();
            sound->addOrEditModulator (uuid, MODULATOR_TYPE_LFO, "gain", 0.0f, 0.0f, SourceHelpers::lfoSquare, 2.0f, 0.1f, 0.1f, 1.0f, 0.1f);
            const float withZeroRange = TestUtils::rms (f.render (noteOn (60), 8));
            expectWithinAbsoluteError (withZeroRange, reference, reference * 0.02f, "min = max = 0 means no modulation");
            f.synth.allNotesOff (0, false);

            // Square at 2 Hz: the first 0.25 s the signal is 1 (gain -1 normalised -> -80 dB), the next 0.25 s it is 0
            sound->addOrEditModulator (uuid, MODULATOR_TYPE_LFO, "gain", 0.0f, -1.0f, SourceHelpers::lfoSquare, 2.0f, 0.1f, 0.1f, 1.0f, 0.1f);
            auto output = f.render (noteOn (60), 43);  // ~0.5 s
            auto segment = [&output] (double start, double end)
            {
                const int first = (int) (start * sampleRate), num = (int) ((end - start) * sampleRate);
                juce::AudioBuffer<float> part (2, num);
                for (int c = 0; c < 2; ++c)
                    part.copyFrom (c, 0, output, c, first, num);
                return TestUtils::rms (part);
            };
            expectLessThan (segment (0.02, 0.23), 0.001f, "Silent while the LFO is high");
            expectGreaterThan (segment (0.27, 0.48), reference * 0.8f, "Normal level while the LFO is low");
            expectEquals ((float) sound->state.getProperty (SourceIDs::gain), SourceDefaults::gain, "The sound parameter itself must not change");

            // The voice publishes the modulator output for the UI
            SourceSamplerVoice* voice = nullptr;
            for (int i = 0; i < f.synth.getNumVoices(); ++i)
                if (f.synth.getVoice (i)->isVoiceActive())
                    voice = static_cast<SourceSamplerVoice*> (f.synth.getVoice (i));
            expect (voice != nullptr);
            if (voice == nullptr)
                return;
            const auto count = voice->getModulatorHistoryCount();
            expectGreaterThan ((int) count, 90, "About 200 points per second");
            float minSeen = 1.0f, maxSeen = -1.0f;
            for (uint32_t i = count - 90; i < count; ++i)
            {
                minSeen = juce::jmin (minSeen, voice->getModulatorHistoryValue (0, i));
                maxSeen = juce::jmax (maxSeen, voice->getModulatorHistoryValue (0, i));
            }
            expectEquals (minSeen, -1.0f);
            expectEquals (maxSeen, 0.0f);
        }

        beginTest ("Modulators can modulate settings of other modulators (not their own), and MIDI CCs can set them");
        {
            Fixture f;
            auto* sound = f.addSound (f.sineFile, 60);
            expect (TestUtils::runMessageLoopUntil ([&] { return f.synth.getNumSounds() == 1; }));
            const float reference = TestUtils::rms (f.render (noteOn (60), 8));
            f.synth.allNotesOff (0, false);

            // LFO A: a 2 Hz square on the gain with max = 0 (no effect by itself). Velocity modulator B moves A's max
            // to -1, so A silences the first quarter of each cycle (as in the test above)
            const auto lfo = juce::Uuid().toString(), velocity = juce::Uuid().toString();
            sound->addOrEditModulator (lfo, MODULATOR_TYPE_LFO, "gain", 0.0f, 0.0f, SourceHelpers::lfoSquare, 2.0f, 0.1f, 0.1f, 1.0f, 0.1f);
            sound->addOrEditModulator (velocity, MODULATOR_TYPE_VELOCITY, ModulationTargets::makeModulatorTarget (lfo, ModulationTargets::Setting::maxRange),
                                       -1.0f, -1.0f, 0, 1.0f, 0.1f, 0.1f, 1.0f, 0.1f);
            SourceSound::Modulators copied;
            expectEquals (sound->copyModulators (copied), 2);
            expectEquals (copied[1].targetModulator, 0);
            expectEquals (copied[1].targetSetting, (int) ModulationTargets::Setting::maxRange);
            expect (copied[1].parameter.isNull(), "No sound parameter");

            auto output = f.render (noteOn (60), 43);  // ~0.5 s
            auto segment = [&output] (double start, double end)
            {
                const int first = (int) (start * sampleRate), num = (int) ((end - start) * sampleRate);
                juce::AudioBuffer<float> part (2, num);
                for (int c = 0; c < 2; ++c)
                    part.copyFrom (c, 0, output, c, first, num);
                return TestUtils::rms (part);
            };
            expectLessThan (segment (0.02, 0.23), 0.001f, "The velocity modulator moved the LFO's max");
            expectGreaterThan (segment (0.27, 0.48), reference * 0.8f);
            expectEquals ((float) sound->state.getProperty (SourceIDs::gain), SourceDefaults::gain);
            expectEquals ((float) ModulationTargets::findModulator (sound->state, lfo).getProperty (SourceIDs::maxRange), 0.0f,
                          "The LFO's setting itself must not change");
            f.synth.allNotesOff (0, false);

            // A modulator can't target its own settings, nor settings its target doesn't have
            sound->addOrEditModulator (lfo, MODULATOR_TYPE_LFO, ModulationTargets::makeModulatorTarget (lfo, ModulationTargets::Setting::lfoRate),
                                       0.0f, 0.5f, SourceHelpers::lfoSquare, 2.0f, 0.1f, 0.1f, 1.0f, 0.1f);
            expectEquals (ModulationTargets::findModulator (sound->state, lfo).getProperty (SourceIDs::parameterName).toString(), juce::String ("gain"));
            sound->addOrEditModulator (velocity, MODULATOR_TYPE_VELOCITY, ModulationTargets::makeModulatorTarget (lfo, ModulationTargets::Setting::attack),
                                       -1.0f, -1.0f, 0, 1.0f, 0.1f, 0.1f, 1.0f, 0.1f);
            expectEquals (sound->copyModulators (copied), 2);
            expectEquals (copied[1].targetModulator, -1, "LFOs have no ADSR attack");
            expectEquals (copied[1].maxRange, 0.0f);

            // MIDI CC mappings set modulator settings (rates on a logarithmic scale)
            sound->addOrEditMidiMapping (juce::Uuid().toString(), 20, ModulationTargets::makeModulatorTarget (lfo, ModulationTargets::Setting::lfoRate), 0.0f, 1.0f);
            sound->applyMidiCCModulations (1, 20, 127);
            expectWithinAbsoluteError ((float) ModulationTargets::findModulator (sound->state, lfo).getProperty (SourceIDs::lfoRate), SourceHelpers::maxLfoRate, 0.001f);
            sound->applyMidiCCModulations (1, 20, 0);
            expectWithinAbsoluteError ((float) ModulationTargets::findModulator (sound->state, lfo).getProperty (SourceIDs::lfoRate), SourceHelpers::minLfoRate, 0.0001f);
            expectEquals (sound->copyModulators (copied), 2);
            expectWithinAbsoluteError (copied[0].lfoRate, SourceHelpers::minLfoRate, 0.0001f, "The voices get the new setting");

            // Removing a modulator removes the MIDI CC mappings of its settings and leaves its modulators without target
            sound->addOrEditModulator (velocity, MODULATOR_TYPE_VELOCITY, ModulationTargets::makeModulatorTarget (lfo, ModulationTargets::Setting::maxRange),
                                       -1.0f, -1.0f, 0, 1.0f, 0.1f, 0.1f, 1.0f, 0.1f);
            sound->removeModulator (lfo);
            expectEquals (sound->getNumMidiCCMappings(), 0);
            expectEquals (ModulationTargets::findModulator (sound->state, velocity).getProperty (SourceIDs::parameterName).toString(), juce::String());
            expectEquals (sound->copyModulators (copied), 1);
            expectEquals (copied[0].targetModulator, -1);
            expect (copied[0].parameter.isNull());
        }

        beginTest ("Modulators: synced LFOs follow the tempo, and the LFO attack delays the modulation");
        {
            Fixture f;
            auto* sound = f.addSound (f.sineFile, 60);
            expect (TestUtils::runMessageLoopUntil ([&] { return f.synth.getNumSounds() == 1; }));
            const float reference = TestUtils::rms (f.render (noteOn (60), 8));
            f.synth.allNotesOff (0, false);
            auto segment = [] (const juce::AudioBuffer<float>& output, double start, double end)
            {
                const int first = (int) (start * sampleRate), num = (int) ((end - start) * sampleRate);
                juce::AudioBuffer<float> part (2, num);
                for (int c = 0; c < 2; ++c)
                    part.copyFrom (c, 0, output, c, first, num);
                return TestUtils::rms (part);
            };
            const int quarterDivision = SourceDefaults::lfoSyncDivision;  // "1/4"
            const auto uuid = juce::Uuid().toString();

            // Synced square, one cycle per beat: at 120 BPM the first 0.25 s are silent (signal 1 -> gain -1), then 0.25 s loud
            sound->addOrEditModulator (uuid, MODULATOR_TYPE_LFO, "gain", 0.0f, -1.0f, SourceHelpers::lfoSquare, 10.0f, 0.1f, 0.1f, 1.0f, 0.1f,
                                       0.0f, true, quarterDivision, 0);
            f.synth.setCurrentBpm (120.0);
            auto fast = f.render (noteOn (60), 43);
            f.synth.allNotesOff (0, false);
            expectLessThan (segment (fast, 0.02, 0.23), 0.001f);
            expectGreaterThan (segment (fast, 0.27, 0.48), reference * 0.8f);

            // At 60 BPM the first half cycle lasts 0.5 s
            f.synth.setCurrentBpm (60.0);
            auto slow = f.render (noteOn (60), 43);
            f.synth.allNotesOff (0, false);
            expectLessThan (segment (slow, 0.02, 0.48), 0.001f);

            // Free LFO at 2 Hz with a 1 s attack: the first half cycle takes much longer than 0.25 s
            sound->addOrEditModulator (uuid, MODULATOR_TYPE_LFO, "gain", 0.0f, -1.0f, SourceHelpers::lfoSquare, 2.0f, 0.1f, 0.1f, 1.0f, 0.1f,
                                       1.0f, false, quarterDivision, 0);
            auto withAttack = f.render (noteOn (60), 43);
            f.synth.allNotesOff (0, false);
            expectLessThan (segment (withAttack, 0.27, 0.48), 0.001f, "Still in the first half cycle");

            // Synced attack ("1/4" = index 9 in the attack choices) at 120 BPM: 0.5 s
            sound->addOrEditModulator (uuid, MODULATOR_TYPE_LFO, "gain", 0.0f, -1.0f, SourceHelpers::lfoSquare, 2.0f, 0.1f, 0.1f, 1.0f, 0.1f,
                                       0.0f, true, quarterDivision, quarterDivision + 1);
            f.synth.setCurrentBpm (120.0);
            auto syncedAttack = f.render (noteOn (60), 43);
            expectLessThan (segment (syncedAttack, 0.27, 0.48), 0.001f, "The synced attack also delays the LFO");
        }

        beginTest ("Modulators: steps are cycled at their rate or, synced, over the cycle length");
        {
            Fixture f;
            auto* sound = f.addSound (f.sineFile, 60);
            expect (TestUtils::runMessageLoopUntil ([&] { return f.synth.getNumSounds() == 1; }));
            const float reference = TestUtils::rms (f.render (noteOn (60), 8));
            f.synth.allNotesOff (0, false);
            auto segment = [] (const juce::AudioBuffer<float>& output, double start, double end)
            {
                const int first = (int) (start * sampleRate), num = (int) ((end - start) * sampleRate);
                juce::AudioBuffer<float> part (2, num);
                for (int c = 0; c < 2; ++c)
                    part.copyFrom (c, 0, output, c, first, num);
                return TestUtils::rms (part);
            };
            // Two steps (silent, normal) on gain: signal 1 -> -1 (silent), signal 0 -> no change
            const auto uuid = juce::Uuid().toString();
            sound->addOrEditModulator (uuid, MODULATOR_TYPE_STEPS, "gain", 0.0f, -1.0f, 0, 1.0f, 0.1f, 0.1f, 1.0f, 0.1f,
                                       0.0f, false, 0, 0, 2, 2.0f, 0, "1,0");
            auto free = f.render (noteOn (60), 43);  // 2 cycles per second: 0.25 s per step
            f.synth.allNotesOff (0, false);
            expectLessThan (segment (free, 0.02, 0.23), 0.001f);
            expectGreaterThan (segment (free, 0.27, 0.48), reference * 0.8f);
            expectEquals (sound->state.getChildWithProperty (SourceIDs::uuid, uuid).getProperty (SourceIDs::numSteps).toString(), juce::String ("2"));

            // Synced, cycle of "1 beat" at 60 BPM: 0.5 s per step
            sound->addOrEditModulator (uuid, MODULATOR_TYPE_STEPS, "gain", 0.0f, -1.0f, 0, 1.0f, 0.1f, 0.1f, 1.0f, 0.1f,
                                       0.0f, true, 0, 0, 2, 2.0f, 1, "1,0");
            f.synth.setCurrentBpm (60.0);
            auto synced = f.render (noteOn (60), 43);
            expectEquals ((int) sound->state.getChildWithProperty (SourceIDs::uuid, uuid).getProperty (SourceIDs::stepsSyncLength), 1, "Editing updates the steps settings");
            expectLessThan (segment (synced, 0.02, 0.48), 0.001f);
        }

        beginTest ("Modulators: an ADSR fades each note in and is released on note off");
        {
            Fixture f;
            auto* sound = f.addSound (f.sineFile, 60);
            expect (TestUtils::runMessageLoopUntil ([&] { return f.synth.getNumSounds() == 1; }));
            sound->setParameterByNameFloat (SourceIDs::release, 1.0f, false);  // Long amp release, so the note keeps sounding
            // Envelope 0 -> gain -1 (silent), envelope 1 -> no change
            sound->addOrEditModulator (juce::Uuid().toString(), MODULATOR_TYPE_ADSR, "gain", -1.0f, 0.0f, 0, 1.0f, 0.3f, 0.0f, 1.0f, 0.05f);
            const float start = TestUtils::rms (f.render (noteOn (60), 2));
            f.render ({}, 30);
            const float sustained = TestUtils::rms (f.render ({}, 4));
            expectLessThan (start, sustained * 0.3f);
            f.render (noteOff (60), 1);
            f.render ({}, 8);
            expectLessThan (TestUtils::rms (f.render ({}, 4)), sustained * 0.05f, "The modulator envelope was released");
        }

        beginTest ("Corrupted files are not loaded");
        {
            Fixture f;
            auto badFile = f.tmp.folder.getChildFile ("bad.wav");
            badFile.replaceWithText (juce::String::repeatedString ("not audio ", 100));
            auto* sound = f.addSound (badFile, 60);
            expect (sound != nullptr);
            TestUtils::runMessageLoopFor (500);
            expectEquals (f.synth.getNumSounds(), 0);
            expect (badFile.existsAsFile(), "User files must never be deleted");
        }
    }
};

static SamplerRenderTests samplerRenderTests;
