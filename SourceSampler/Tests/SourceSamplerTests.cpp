/*
  ==============================================================================

    SourceSamplerTests.cpp - integration tests of SourceSampler through its
    action-message API (the API used by all UIs). Uses a temporary data folder
    so the user's presets/settings are never touched. No network access needed.

  ==============================================================================
*/

#include <JuceHeader.h>
#include "TestUtils.h"
#include "SourceSampler.h"
#include "SourceSystemStats.h"
#include "UI/MacrosStrip.h"
#include "ModulationTargets.h"
#include "FxMacroTargets.h"
#include <thread>


class SourceSamplerTests : public juce::UnitTest
{
public:
    SourceSamplerTests() : juce::UnitTest ("SourceSampler", "Source") {}

    // NOTE: the fixtures of this test live on the stack (one per section, and MSVC may give each its own space), so
    // keep SourceSampler small: big buffers go on the heap (the Windows main thread has a 1 MB stack)

    static constexpr double sampleRate = 44100.0;
    static constexpr int blockSize = 512;

    struct Fixture
    {
        Fixture() : sampler (tmp.folder)
        {
            sampler.prepareToPlay (sampleRate, blockSize);
        }

        void send (const juce::String& action, const juce::StringArray& parameters = {})
        {
            sampler.actionListenerCallback (SourceHelpers::serializeAction (action, parameters));
        }

        juce::ValueTree preset() { return sampler.state.getChildWithName (SourceIDs::PRESET); }

        int numSounds()
        {
            int n = 0;
            for (const auto& child : preset())
                if (child.hasType (SourceIDs::SOUND)) ++n;
            return n;
        }

        juce::ValueTree addLocalSound (const juce::String& name, double frequency)
        {
            auto file = TestUtils::writeSineWav (tmp.folder.getChildFile (name + ".wav"), frequency, 0.5, sampleRate);
            const int before = numSounds();
            send (ACTION_ADD_SOUND, { "-1", name, "", "", "", file.getFullPathName(), "wav", juce::String (file.getSize()), "", "", "60" });
            auto sound = preset().getChild (before);
            TestUtils::runMessageLoopUntil ([sound] { return (bool) sound.getProperty (SourceIDs::allSoundsLoaded); });
            return sound;
        }

        juce::AudioBuffer<float> process (juce::MidiBuffer midi = {}, int numBlocks = 1)
        {
            juce::AudioBuffer<float> output (2, blockSize * numBlocks);
            output.clear();
            for (int b = 0; b < numBlocks; ++b)
            {
                juce::AudioBuffer<float> block (output.getArrayOfWritePointers(), 2, b * blockSize, blockSize);
                juce::MidiBuffer blockMidi;
                if (b == 0)
                    blockMidi = midi;
                sampler.processBlock (block, blockMidi);
            }
            return output;
        }

        TestUtils::TemporaryFolder tmp;  // Declared first so it outlives the sampler
        SourceSampler sampler;
    };

    void runTest() override
    {
        beginTest ("Data folders are created in the given base location");
        {
            Fixture f;
            expect (f.tmp.folder.getChildFile (SOURCE_APP_DIRECTORY_NAME).isDirectory());
            expect (f.sampler.presetFilesLocation.isAChildOf (f.tmp.folder));
            expect (f.preset().isValid());
        }

        beginTest ("Polyphony is applied and clamped");
        {
            Fixture f;
            f.send (ACTION_SET_POLYPHONY, { "4" });
            expectEquals ((int) f.sampler.getVoicesInfo().size(), 4);
            expectEquals ((int) f.preset().getProperty (SourceIDs::numVoices), 4);
            f.send (ACTION_SET_POLYPHONY, { "1000" });
            expectEquals ((int) f.sampler.getVoicesInfo().size(), (int) SourceSamplerSynthesiser::maxNumVoices);
            f.send (ACTION_SET_POLYPHONY, { "0" });
            expectEquals ((int) f.sampler.getVoicesInfo().size(), 1);
        }

        beginTest ("Local sounds can be added, played from the UI and removed");
        {
            Fixture f;
            auto sound = f.addLocalSound ("sine", 440.0);
            expect ((bool) sound.getProperty (SourceIDs::allSoundsLoaded), "Sound was not loaded");
            const auto uuid = sound.getProperty (SourceIDs::uuid).toString();

            f.send (ACTION_PLAY_SOUND, { uuid });
            expectGreaterThan (TestUtils::rms (f.process ({}, 4)), 0.01f);
            const auto levels = f.sampler.getOutputLevels();
            expectEquals ((int) levels.size(), 2);
            expectGreaterThan (levels[0], 0.01f, "Output level meter should measure the playing sound");
            auto voices = f.sampler.getVoicesInfo();
            expect (std::any_of (voices.begin(), voices.end(), [&] (const auto& v) { return v.active && v.soundUUID == uuid; }));

            f.send (ACTION_REMOVE_SOUND, { uuid });
            expect (TestUtils::runMessageLoopUntil ([&] { return f.numSounds() == 0; }, 2000), "Sound was not removed");
            expectEquals (TestUtils::rms (f.process ({}, 2)), 0.0f);
        }

        beginTest ("Freesound login: helpers");
        {
            expectEquals (FreesoundAuth::extractCode ("  abc123 \n"), juce::String ("abc123"));
            expectEquals (FreesoundAuth::extractCode ("https://freesound.org/home/app_permissions/permission_granted/?code=xyz789&state=1"), juce::String ("xyz789"));
            expect (FreesoundAuth::getAuthorizeURL ("myid").contains ("client_id=myid"));
            const auto tokens = FreesoundAuth::parseTokenResponse (juce::JSON::parse (R"({"access_token": "A", "refresh_token": "R", "expires_in": 86400})"), 1000);
            expect (tokens.isValid());
            expectEquals (tokens.expiresAtMs, (juce::int64) 1000 + 86400 * 1000);
            expect (! tokens.needsRefresh (1000), "A new token doesn't need refreshing");
            expect (tokens.needsRefresh (1000 + 86400 * 1000 - 30 * 60 * 1000), "Refreshed within the hour before it expires");
            expect (! FreesoundAuth::parseTokenResponse (juce::JSON::parse (R"({"error": "invalid_grant"})"), 0).isValid());
        }

        beginTest ("Freesound login: tokens are saved with the global settings, logout forgets them");
        {
            TestUtils::TemporaryFolder folder;
            {
                SourceSampler sampler (folder.folder);
                expect (! sampler.isLoggedInToFreesound());
                expect (sampler.state.getProperty (SourceIDs::freesoundUsername).toString().isEmpty());
                expect (sampler.state.getProperty (SourceIDs::freesoundLoginStatus).toString().isEmpty());
                sampler.setFreesoundLogin ({ "ACCESS", "REFRESH", juce::Time::currentTimeMillis() + 3600 * 1000 * 24 }, "alice");
                expect (sampler.isLoggedInToFreesound());
                expectEquals (sampler.state.getProperty (SourceIDs::freesoundUsername).toString(), juce::String ("alice"));
                expect (! sampler.state.hasProperty (SourceIDs::freesoundRefreshToken), "The refresh token is not in the state");
            }
            {
                SourceSampler sampler (folder.folder);  // A new session: the login is remembered
                expect (sampler.isLoggedInToFreesound());
                // Saved states don't have the account, and loading one (e.g. a session saved before) keeps the login
                const auto saved = sampler.getStateToSave();
                expect (! saved.hasProperty (SourceIDs::freesoundOauthAccessToken));
                auto oldState = saved.createCopy();
                oldState.setProperty (SourceIDs::freesoundOauthAccessToken, "OLD", nullptr);
                sampler.loadPresetFromStateInformation (oldState);
                expectEquals (sampler.state.getProperty (SourceIDs::freesoundOauthAccessToken).toString(), juce::String ("ACCESS"));
                expectEquals (sampler.state.getProperty (SourceIDs::freesoundUsername).toString(), juce::String ("alice"));
                sampler.actionListenerCallback (SourceHelpers::serializeAction (ACTION_FREESOUND_LOGOUT, {}));
                expect (! sampler.isLoggedInToFreesound());
                sampler.loadPresetFromStateInformation (oldState);  // A session saved while logged in doesn't log in again
                expect (! sampler.isLoggedInToFreesound());
            }
            {
                SourceSampler sampler (folder.folder);
                expect (! sampler.isLoggedInToFreesound(), "Logging out is remembered too");
                expect (sampler.state.getProperty (SourceIDs::freesoundUsername).toString().isEmpty());
            }
        }

        beginTest ("Freesound login without a client ID explains it");
        {
            if (! SourceSampler::isFreesoundLoginConfigured())
            {
                Fixture f;
                f.send (ACTION_FREESOUND_LOGIN, { "somecode" });
                expect (f.sampler.state.getProperty (SourceIDs::freesoundLoginStatus).toString().contains ("not available"));
            }
        }

        beginTest ("CPU load and memory are measured (for the meter in the header)");
        {
            Fixture f;
            f.addLocalSound ("a", 440.0);
            f.send (ACTION_PLAY_SOUND, { f.preset().getChild (0).getProperty (SourceIDs::uuid).toString() });
            f.process ({}, 50);
            expectGreaterThan (f.sampler.getCpuLoad(), 0.0);
            expectGreaterThan ((double) SourceSystemStats::getProcessMemoryBytes(), 1.0e6, "The process uses more than 1 MB");
        }

        beginTest ("Previews publish the samples they play (for the search map)");
        {
            Fixture f;
            const auto file = TestUtils::writeSineWav (f.tmp.folder.getChildFile ("preview-123_456-lq.wav"), 440.0, 1.0, sampleRate);
            expect (f.sampler.getPlayingPreviews().empty());
            f.sampler.playHoverPreview (file.getFullPathName());
            expect (TestUtils::runMessageLoopUntil ([&] { return f.sampler.getNumHoverPreviewsPlaying() == 1; }), "Opened in the background");
            f.process ({}, 8);
            const auto playing = f.sampler.getPlayingPreviews();
            expectEquals ((int) playing.size(), 1);
            if (! playing.empty())
            {
                expectEquals (playing[0].fileName, juce::String ("preview-123_456-lq.wav"));
                const auto count = playing[0].scope->count.load();
                expectGreaterThan ((int) count, 0);
                float peak = 0.0f;
                for (uint32_t k = 1; k <= 256; ++k)
                    peak = juce::jmax (peak, std::abs (playing[0].scope->getSample (count - k)));
                expectGreaterThan (peak, 0.1f);
            }
        }

        beginTest ("Note layouts are re-applied to all sounds");
        {
            Fixture f;
            f.addLocalSound ("a", 440.0);
            f.addLocalSound ("b", 660.0);
            f.send (ACTION_REAPPLY_LAYOUT, { juce::String (NOTE_MAPPING_TYPE_CONTIGUOUS) });
            for (int i = 0; i < 2; ++i)
            {
                juce::BigInteger notes;
                notes.parseString (f.preset().getChild (i).getProperty (SourceIDs::midiNotes).toString(), 16);
                expect (notes == SourceHelpers::computeNoteLayout (NOTE_MAPPING_TYPE_CONTIGUOUS, i, 2).midiNotes);
            }
            f.send (ACTION_REAPPLY_LAYOUT, { juce::String (NOTE_MAPPING_TYPE_ALL) });
            expectEquals ((int) f.preset().getChild (1).getProperty (SourceIDs::midiChannel), 2);
        }

        beginTest ("Setting the note layout type doesn't change the mapping; removing a sound leaves notes without sound");
        {
            Fixture f;
            f.addLocalSound ("a", 440.0);
            auto b = f.addLocalSound ("b", 660.0);
            f.send (ACTION_REAPPLY_LAYOUT, { juce::String (NOTE_MAPPING_TYPE_CONTIGUOUS) });
            const auto before = f.preset().getChild (0).getProperty (SourceIDs::midiNotes).toString();
            expect (! SourceHelpers::checkNoteMapping (SourceHelpers::getMappedNotesOfSounds (f.preset())).hasProblems());
            f.send (ACTION_SET_NOTE_LAYOUT_TYPE, { juce::String (NOTE_MAPPING_TYPE_INTERLEAVED) });
            expectEquals ((int) f.preset().getProperty (SourceIDs::noteLayoutType), NOTE_MAPPING_TYPE_INTERLEAVED);
            expectEquals (f.preset().getChild (0).getProperty (SourceIDs::midiNotes).toString(), before);

            f.send (ACTION_REMOVE_SOUND, { b.getProperty (SourceIDs::uuid).toString() });
            expect (TestUtils::runMessageLoopUntil ([&] { return f.numSounds() == 1; }, 2000));
            const auto check = SourceHelpers::checkNoteMapping (SourceHelpers::getMappedNotesOfSounds (f.preset()));
            expectEquals (check.numNotesWithoutSound, 0, "The remaining contiguous range has no gaps");
            f.send (ACTION_REAPPLY_LAYOUT, { juce::String (NOTE_MAPPING_TYPE_CONTIGUOUS) });
            juce::BigInteger notes;
            notes.parseString (f.preset().getChild (0).getProperty (SourceIDs::midiNotes).toString(), 16);
            expectEquals (notes.countNumberOfSetBits(), 128, "Recomputing gives the remaining sound all the notes");
        }

        beginTest ("Sound parameters can be set for one or all sounds, unknown parameters are ignored");
        {
            Fixture f;
            auto a = f.addLocalSound ("a", 440.0);
            auto b = f.addLocalSound ("b", 660.0);
            f.send (ACTION_SET_SOUND_PARAMETER_FLOAT, { a.getProperty (SourceIDs::uuid).toString(), "gain", "-3.5" });
            expectEquals ((float) a.getProperty (SourceIDs::gain), -3.5f);
            expectEquals ((float) b.getProperty (SourceIDs::gain), SourceDefaults::gain);
            f.send (ACTION_SET_SOUND_PARAMETER_FLOAT, { "", "pan", "0.25" });
            expectEquals ((float) a.getProperty (SourceIDs::pan), 0.25f);
            expectEquals ((float) b.getProperty (SourceIDs::pan), 0.25f);
            f.send (ACTION_SET_SOUND_PARAMETER_FLOAT, { "", "gain", "1000" });  // Out of range values are clamped
            expectEquals ((float) a.getProperty (SourceIDs::gain), 12.0f);
            f.send (ACTION_SET_SOUND_PARAMETER_INT, { "", "launchMode", "3" });
            expectEquals ((int) b.getProperty (SourceIDs::launchMode), 3);
           #if ! JUCE_DEBUG  // Unknown names hit a jassert in debug builds
            f.send (ACTION_SET_SOUND_PARAMETER_FLOAT, { "", "notAParameter", "1" });
           #endif
        }

        beginTest ("The preset is marked as modified when it changes, not by loading sounds; saving or loading clears it");
        {
            Fixture f;
            f.send (ACTION_LOAD_PRESET, { "9" });  // Empty
            expect (! f.sampler.isPresetModified(), "A loaded preset is not modified");
            auto sound = f.addLocalSound ("a", 440.0);
            expect (f.sampler.isPresetModified(), "Adding a sound modifies the preset");
            f.send (ACTION_SAVE_PRESET, { "Saved", "9" });
            expect (! f.sampler.isPresetModified(), "Saving clears it");

            f.send (ACTION_LOAD_PRESET, { "9" });
            sound = f.preset().getChild (0);
            expect (TestUtils::runMessageLoopUntil ([sound] { return (bool) sound.getProperty (SourceIDs::allSoundsLoaded); }));
            f.process ({}, 4);
            expect (! f.sampler.isPresetModified(), "Loading the preset and its sounds doesn't modify it");

            f.send (ACTION_SET_SOUND_PARAMETER_FLOAT, { sound.getProperty (SourceIDs::uuid).toString(), "gain", "-6" });
            expect (f.sampler.isPresetModified(), "Changing a parameter modifies it");
            f.send (ACTION_LOAD_PRESET, { "9" });
            expect (! f.sampler.isPresetModified(), "Loading clears it");
            f.send (ACTION_SET_FX_PARAMETER, { "fxDelayEnabled", "1" });
            expect (f.sampler.isPresetModified(), "Effects are part of the preset");
        }

        beginTest ("Presets can be saved and loaded");
        {
            Fixture f;
            f.addLocalSound ("a", 440.0);
            f.send (ACTION_SET_REVERB_PARAMETERS, { "0.9", "0.1", "0.3", "0.7", "0.2", "0.0" });
            f.send (ACTION_SAVE_PRESET, { "My preset", "3" });
            expect (f.sampler.presetFilesLocation.getChildFile ("3.xml").existsAsFile());
            expectEquals (f.sampler.getPresetNameByIndex (3), juce::String ("My preset"));

            f.send (ACTION_LOAD_PRESET, { "5" });  // Non-existing preset creates an empty one
            expect (TestUtils::runMessageLoopUntil ([&] { return f.numSounds() == 0; }, 2000));
            expectEquals ((int) f.sampler.state.getProperty (SourceIDs::currentPresetIndex), 5);

            f.send (ACTION_LOAD_PRESET, { "3" });
            expectEquals (f.numSounds(), 1);
            expectEquals (f.preset().getProperty (SourceIDs::name).toString(), juce::String ("My preset"));
            expectEquals ((float) f.preset().getProperty (SourceIDs::reverbRoomSize), 0.9f);
            auto sound = f.preset().getChild (0);
            expect (TestUtils::runMessageLoopUntil ([sound] { return (bool) sound.getProperty (SourceIDs::allSoundsLoaded); }), "Preset sound not loaded");
        }

        beginTest ("Global settings persist between instances");
        {
            TestUtils::TemporaryFolder tmp;
            {
                SourceSampler sampler (tmp.folder);
                sampler.actionListenerCallback (SourceHelpers::serializeAction (ACTION_SET_GLOBAL_MIDI_IN_CHANNEL, { "7" }));
            }
            SourceSampler sampler (tmp.folder);
            expectEquals ((int) sampler.state.getProperty (SourceIDs::globalMidiInChannel), 7);
        }

        beginTest ("Global MIDI channel filters notes");
        {
            Fixture f;
            f.addLocalSound ("a", 440.0);
            f.send (ACTION_SET_GLOBAL_MIDI_IN_CHANNEL, { "3" });
            juce::MidiBuffer wrongChannel;
            wrongChannel.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 127), 0);
            expectEquals (TestUtils::rms (f.process (wrongChannel, 2)), 0.0f);
            juce::MidiBuffer rightChannel;
            rightChannel.addEvent (juce::MidiMessage::noteOn (3, 60, (juce::uint8) 127), 0);
            expectGreaterThan (TestUtils::rms (f.process (rightChannel, 2)), 0.01f);
            expectEquals (f.sampler.getLastReceivedMidiNote(), 60);
        }

        beginTest ("MIDI CC mappings received in the audio thread are applied in the message thread");
        {
            Fixture f;
            auto sound = f.addLocalSound ("a", 440.0);
            const auto uuid = sound.getProperty (SourceIDs::uuid).toString();
            f.send (ACTION_ADD_OR_UPDATE_CC_MAPPING, { uuid, juce::Uuid().toString(), "20", "pan", "0.0", "1.0" });
            expect (sound.getChildWithName (SourceIDs::MIDI_CC_MAPPING).isValid());

            juce::MidiBuffer cc;
            cc.addEvent (juce::MidiMessage::controllerEvent (1, 20, 127), 0);
            f.process (cc);
            expectEquals ((float) sound.getProperty (SourceIDs::pan), SourceDefaults::pan, "Should not be applied in the audio thread");
            expect (TestUtils::runMessageLoopUntil ([&] { return (float) sound.getProperty (SourceIDs::pan) == 1.0f; }, 1000), "CC mapping not applied");
        }

        beginTest ("Macros set the parameters they are mapped to; host values are applied in the message thread");
        {
            Fixture f;
            auto sound = f.addLocalSound ("a", 440.0);
            const auto uuid = sound.getProperty (SourceIDs::uuid).toString();
            // Macro 3: "CC number" 128 + 2
            f.send (ACTION_ADD_OR_UPDATE_CC_MAPPING, { uuid, juce::Uuid().toString(), juce::String (MACRO_CC_NUMBER_OFFSET + 2), "pan", "0.0", "1.0" });
            f.send (ACTION_SET_MACRO_VALUE, { "3", "1.0" });
            expectEquals ((float) sound.getProperty (SourceIDs::pan), 1.0f, "Macro applied");
            expectEquals (f.sampler.getMacroValue (2), 1.0f);
            f.send (ACTION_SET_MACRO_VALUE, { "1", "0.0" });  // Another macro: no mapping
            expectEquals ((float) sound.getProperty (SourceIDs::pan), 1.0f);

            // The notification for the plugin parameter
            int notifiedIndex = -1;
            float notifiedValue = -1.0f;
            f.sampler.onMacroValueChanged = [&] (int index, float value) { notifiedIndex = index; notifiedValue = value; };
            f.send (ACTION_SET_MACRO_VALUE, { "3", "0.5" });
            expectEquals (notifiedIndex, 2);
            expectEquals (notifiedValue, 0.5f);

            // From the host (any thread): applied by the message thread, without notifying the host back
            notifiedIndex = -1;
            std::thread ([&] { f.sampler.setMacroValueFromHost (2, 0.0f); }).join();
            // (pan goes from -1 to 1: macro 0.5 is pan 0, macro 0 is pan -1)
            expectEquals ((float) sound.getProperty (SourceIDs::pan), 0.0f, "Not applied in the calling thread");
            expect (TestUtils::runMessageLoopUntil ([&] { return (float) sound.getProperty (SourceIDs::pan) == -1.0f; }, 1000), "Host value not applied");
            expectEquals (notifiedIndex, -1, "The host is not notified of its own changes");
            f.sampler.onMacroValueChanged = nullptr;

            // Names and values are saved in the preset
            f.send (ACTION_SET_MACRO_NAME, { "3", "Pan" });
            expectEquals (f.sampler.getMacroName (2), juce::String ("Pan"));
            f.send (ACTION_SAVE_PRESET, { "Macros", "44" });
            f.send (ACTION_LOAD_PRESET, { "45" });
            expectEquals (f.sampler.getMacroValue (2), 0.0f);
            expectEquals (f.sampler.getMacroName (2), juce::String(), "New preset: no names");
            f.send (ACTION_SET_MACRO_VALUE, { "3", "0.25" });
            f.send (ACTION_LOAD_PRESET, { "44" });
            expectEquals (f.sampler.getMacroName (2), juce::String ("Pan"));
            expectEquals (f.sampler.getMacroValue (2), 0.0f);
        }

        beginTest ("Macro learn mode maps the edited parameters, and says when one can't be mapped");
        {
            Fixture f;
            auto first = f.addLocalSound ("a", 440.0);
            auto second = f.addLocalSound ("b", 220.0);
            SourceActionSender sender;
            sender.sendMessage = [&f] (const juce::String& message) { f.sampler.actionListenerCallback (message); };
            MacrosStrip strip (f.sampler, sender);
            auto numMacroMappings = [] (const juce::ValueTree& sound, int macroIndex)
            {
                int n = 0;
                for (const auto& child : sound)
                    n += child.hasType (SourceIDs::MIDI_CC_MAPPING) && (int) child.getProperty (SourceIDs::ccNumber) == MACRO_CC_NUMBER_OFFSET + macroIndex ? 1 : 0;
                return n;
            };
            strip.parameterEdited (first.getProperty (SourceIDs::uuid).toString(), "filterCutoff");
            expectEquals (numMacroMappings (first, 1), 0, "Not learning");
            strip.startLearning (1);
            strip.parameterEdited (first.getProperty (SourceIDs::uuid).toString(), "filterCutoff");
            strip.parameterEdited (first.getProperty (SourceIDs::uuid).toString(), "filterCutoff");  // Dragging: once
            expectEquals (numMacroMappings (first, 1), 1);
            expectEquals (numMacroMappings (second, 1), 0, "Only the edited sound");
            expectEquals (strip.getAutomaticName (1), juce::String ("filterCutoff"));
            strip.parameterEdited ({}, "pan");  // All sounds
            expectEquals (numMacroMappings (first, 1), 2);
            expectEquals (numMacroMappings (second, 1), 1);
            expectEquals (strip.getAutomaticName (1), juce::String ("3 parameters"), "The parameters of each sound are counted");
            strip.startLearning (2);
            strip.parameterEdited ({}, "pan");
            expectEquals (strip.getAutomaticName (2), juce::String ("pan (2)"), "One parameter: its name and the number of sounds");
            expectEquals (strip.getAutomaticName (3), juce::String ("Macro 4"));
            {
                // The mappings of a macro (right-click on its knob), and clearing them
                auto mappings = strip.getMacroMappings (1);
                expectEquals ((int) mappings.size(), 3);
                expectEquals (mappings[0].soundIndex, 0);
                expectEquals (mappings[0].parameterName, juce::String ("filterCutoff"));
                expectEquals (mappings[2].soundIndex, 1);
                expectEquals (MacrosStrip::getRangeText (mappings[2]), juce::String ("-1.00") + juce::String (juce::CharPointer_UTF8 (" \xe2\x86\x92 ")) + "1.00");
                strip.clearMapping (mappings[0]);
                expectEquals ((int) strip.getMacroMappings (1).size(), 2);
                expectEquals (numMacroMappings (first, 1), 1, "Only that mapping is removed");
                expectEquals ((int) strip.getMacroMappings (2).size(), 2);
                strip.clearAllMappings (2);
                expectEquals ((int) strip.getMacroMappings (2).size(), 0);
                expectEquals ((int) strip.getMacroMappings (1).size(), 2, "Other macros keep their mappings");
            }
            strip.startLearning (1);
            strip.parameterEdited (first.getProperty (SourceIDs::uuid).toString(), "timeStretch");
            expectEquals (numMacroMappings (first, 1), 1, "Time stretch can't be mapped");
            expect (strip.getHintText().contains ("can't be assigned to a macro"), strip.getHintText());
            strip.parameterEdited (first.getProperty (SourceIDs::uuid).toString(), "attack");
            expectEquals (numMacroMappings (first, 1), 2, "Envelope times can be mapped");

            // Settings of modulators (edited in the modulator's row)
            const auto firstUUID = first.getProperty (SourceIDs::uuid).toString(), lfo = juce::Uuid().toString();
            f.send (ACTION_ADD_OR_UPDATE_MODULATOR, { firstUUID, lfo, MODULATOR_TYPE_LFO, "pan", "0", "0.5" });
            const auto rate = ModulationTargets::makeModulatorTarget (lfo, ModulationTargets::Setting::lfoRate);
            strip.parameterEdited (firstUUID, rate);
            expectEquals (numMacroMappings (first, 1), 3);
            bool found = false;
            for (const auto& mapping : strip.getMacroMappings (1))
                found = found || (mapping.parameterName == rate && mapping.soundIndex == 0);
            expect (found, "Mapped to the LFO's rate");
            f.send (ACTION_SET_MACRO_VALUE, { "2", "1.0" });
            expectWithinAbsoluteError ((float) ModulationTargets::findModulator (first, lfo).getProperty (SourceIDs::lfoRate), SourceHelpers::maxLfoRate, 0.001f,
                                       "The macro sets the LFO's rate");
        }

        beginTest ("Macros set effects parameters (learnt in the FX tab), with editable ranges");
        {
            Fixture f;
            auto preset = f.sampler.state.getChildWithName (SourceIDs::PRESET);
            SourceActionSender sender;
            sender.sendMessage = [&f] (const juce::String& message) { f.sampler.actionListenerCallback (message); };
            MacrosStrip strip (f.sampler, sender);
            strip.startLearning (0);
            strip.parameterEdited ({}, "fxDelayTime");
            strip.parameterEdited ({}, "fxDelayTime");  // Dragging: once
            strip.parameterEdited ({}, "reverbWetLevel");
            strip.parameterEdited ({}, "fxDelayEnabled");
            expect (strip.getHintText().contains ("can't be assigned to a macro"), "On/off switches can't be mapped");
            auto mappings = strip.getMacroMappings (0);
            expectEquals ((int) mappings.size(), 2);
            expect (mappings[0].fx && mappings[0].soundIndex == -1);
            expectEquals (strip.getAutomaticName (0), juce::String ("2 parameters"));
            expectEquals (strip.getParameterName ("fxEQMid1Freq"), juce::String ("EQ mid 1 freq"));

            // The macro sets them on the slider's scale (skewed for the delay time) and updates the reverb
            const auto* delayTime = FxMacroTargets::find ("fxDelayTime");
            f.send (ACTION_SET_MACRO_VALUE, { "1", "1.0" });
            expectWithinAbsoluteError ((float) preset.getProperty ("fxDelayTime"), delayTime->maxValue, 0.01f);
            expectWithinAbsoluteError ((float) preset.getProperty (SourceIDs::reverbWetLevel), 1.0f, 0.001f);
            f.send (ACTION_SET_MACRO_VALUE, { "1", "0.5" });
            expectWithinAbsoluteError ((float) preset.getProperty ("fxDelayTime"), delayTime->skewMidPoint, 0.5f, "Middle of the slider");
            expectEquals (delayTime->formatValue (350.0f), juce::String ("350 ms"));
            expectEquals (delayTime->formatValue (25.26f), juce::String ("25 ms"));
            expectEquals (FxMacroTargets::find ("fxEQLowFreq")->formatValue (2500.0f), juce::String ("2.50 kHz"));

            // Ranges (the popup's sliders): applied at the macro's current value
            strip.setMappingRange (mappings[1], 0.2f, 0.4f);
            expectWithinAbsoluteError ((float) preset.getProperty (SourceIDs::reverbWetLevel), 0.3f, 0.001f);
            expectWithinAbsoluteError (strip.getMacroMappings (0)[1].maxRange, 0.4f, 0.0001f);

            // Saved with the preset, and removed one by one or all at once
            f.send (ACTION_SAVE_PRESET, { "fx macros", "46" });
            f.send (ACTION_LOAD_PRESET, { "47" });
            expectEquals ((int) strip.getMacroMappings (0).size(), 0, "New preset: no mappings");
            f.send (ACTION_LOAD_PRESET, { "46" });
            expectEquals ((int) strip.getMacroMappings (0).size(), 2, "Loaded with the preset");
            strip.clearMapping (strip.getMacroMappings (0)[0]);
            expectEquals ((int) strip.getMacroMappings (0).size(), 1);
            strip.clearAllMappings (0);
            expectEquals ((int) strip.getMacroMappings (0).size(), 0);
            f.send (ACTION_ADD_OR_UPDATE_FX_MACRO_MAPPING, { juce::Uuid().toString(), "2", "fxDelayEnabled", "0", "1" });
            expectEquals ((int) strip.getMacroMappings (1).size(), 0, "Only the parameters of FxMacroTargets");
        }

        beginTest ("MPE settings are applied and persisted");
        {
            TestUtils::TemporaryFolder tmp;
            {
                SourceSampler sampler (tmp.folder);
                sampler.actionListenerCallback (SourceHelpers::serializeAction (ACTION_SET_MPE_SETTINGS, { "1", "24" }));
                expect ((bool) sampler.state.getProperty (SourceIDs::mpeEnabled));
                expectEquals ((int) sampler.state.getProperty (SourceIDs::mpePitchBendRange), 24);
            }
            SourceSampler sampler (tmp.folder);
            expect ((bool) sampler.state.getProperty (SourceIDs::mpeEnabled));
            expectEquals ((int) sampler.state.getProperty (SourceIDs::mpePitchBendRange), 24);
            sampler.actionListenerCallback (SourceHelpers::serializeAction (ACTION_SET_MPE_SETTINGS, { "0", "500" }));
            expect (! (bool) sampler.state.getProperty (SourceIDs::mpeEnabled));
            expectEquals ((int) sampler.state.getProperty (SourceIDs::mpePitchBendRange), 96, "Bend range is clamped");
        }

        beginTest ("Old presets: MPE mappings are removed and aftertouch modulators become pressure modulators");
        {
            auto soundState = SourceHelpers::createEmptySourceSoundState();
            juce::ValueTree oldMapping (SourceIDs::MPE_MAPPING);
            oldMapping.setProperty (SourceIDs::parameterName, "gain", nullptr);
            soundState.addChild (oldMapping, -1, nullptr);
            soundState.addChild (SourceHelpers::createModulatorState ("aftertouch", "gain", 0.0f, 0.5f, 0, 1.0f, 0.1f, 0.1f, 1.0f, 0.1f), -1, nullptr);
            soundState.addChild (SourceHelpers::createMidiMappingState (74, "gain", 0.0f, 1.0f), -1, nullptr);
            SourceSound::convertLegacyModulationParameters (soundState);
            expect (! soundState.getChildWithName (SourceIDs::MPE_MAPPING).isValid());
            expectEquals (soundState.getChildWithName (SourceIDs::MODULATOR).getProperty (SourceIDs::modulatorType).toString(), juce::String (MODULATOR_TYPE_PRESSURE));
            expect (soundState.getChildWithName (SourceIDs::MIDI_CC_MAPPING).isValid(), "MIDI CC mappings are kept");
        }

        beginTest ("In MPE mode, controllers on member channels don't trigger MIDI CC mappings");
        {
            Fixture f;
            auto sound = f.addLocalSound ("a", 440.0);
            const auto uuid = sound.getProperty (SourceIDs::uuid).toString();
            f.send (ACTION_ADD_OR_UPDATE_CC_MAPPING, { uuid, juce::Uuid().toString(), "74", "pan", "0.0", "1.0" });
            f.send (ACTION_SET_MPE_SETTINGS, { "1", "48" });
            juce::MidiBuffer memberCC;
            memberCC.addEvent (juce::MidiMessage::controllerEvent (2, 74, 127), 0);
            f.process (memberCC);
            TestUtils::runMessageLoopFor (100);
            expectEquals ((float) sound.getProperty (SourceIDs::pan), SourceDefaults::pan);
            juce::MidiBuffer masterCC;
            masterCC.addEvent (juce::MidiMessage::controllerEvent (MPE_MASTER_CHANNEL, 74, 127), 0);
            f.process (masterCC);
            expect (TestUtils::runMessageLoopUntil ([&] { return (float) sound.getProperty (SourceIDs::pan) == 1.0f; }, 1000), "Master channel CC should apply CC mappings");
        }

        beginTest ("Voice info: one playhead per note, safe to poll while audio renders in another thread");
        {
            Fixture f;
            auto sound = f.addLocalSound ("a", 440.0);
            const auto uuid = sound.getProperty (SourceIDs::uuid).toString();
            f.send (ACTION_REAPPLY_LAYOUT, { juce::String (NOTE_MAPPING_TYPE_CONTIGUOUS) });  // Single sound -> all notes mapped

            // Audio thread: renders continuously (like a real audio callback)
            std::atomic<bool> stopAudio { false };
            std::thread audioThread ([&]
            {
                juce::AudioBuffer<float> buffer (2, blockSize);
                while (! stopAudio.load())
                {
                    juce::MidiBuffer midi;
                    f.sampler.processBlock (buffer, midi);
                    std::this_thread::sleep_for (std::chrono::milliseconds (2));
                }
            });

            // Two notes of the same sound at different pitches -> two playheads moving at different speeds
            f.send (ACTION_NOTE_ON, { "64", "127", "1" });
            f.send (ACTION_NOTE_ON, { "76", "127", "1" });
            int maxSimultaneous = 0;
            bool sawDifferentPositions = false;
            const auto end = juce::Time::getMillisecondCounter() + 600;
            while (juce::Time::getMillisecondCounter() < end)
            {
                std::vector<float> positions;
                for (const auto& voice : f.sampler.getVoicesInfo())
                {
                    if (voice.active && voice.soundUUID == uuid)
                    {
                        expect (voice.playPosition >= 0.0f && voice.playPosition <= 1.0f);
                        expectEquals (voice.firstSampleUUID, sound.getChildWithName (SourceIDs::SOUND_SAMPLE).getProperty (SourceIDs::uuid).toString());
                        positions.push_back (voice.playPosition);
                    }
                }
                maxSimultaneous = juce::jmax (maxSimultaneous, (int) positions.size());
                if (positions.size() == 2 && std::abs (positions[0] - positions[1]) > 0.01f)
                    sawDifferentPositions = true;
                f.sampler.collectVolatileStateInformationAsString();  // Used by remote UIs, same data
                TestUtils::runMessageLoopFor (5);
            }

            // Remove the sound while voices may still be playing and keep polling (must not crash or report stale sounds)
            f.send (ACTION_REMOVE_SOUND, { uuid });
            const auto removeEnd = juce::Time::getMillisecondCounter() + 500;
            while (juce::Time::getMillisecondCounter() < removeEnd)
            {
                for (const auto& voice : f.sampler.getVoicesInfo())
                    expect (! voice.active || voice.soundUUID == uuid);
                TestUtils::runMessageLoopFor (5);
            }
            stopAudio = true;
            audioThread.join();

            expectEquals (maxSimultaneous, 2, "Expected two simultaneous playheads for two notes");
            expect (sawDifferentPositions, "Playheads of notes at different pitches should move at different speeds");
            expectEquals (f.numSounds(), 0);
            for (const auto& voice : f.sampler.getVoicesInfo())
                expect (! voice.active);
        }

        beginTest ("Session autosave (iOS standalone) saves after changes and restores on the next launch");
        {
            TestUtils::TemporaryFolder tmp;
            auto sessionFile = tmp.folder.getChildFile ("last_session.xml");
            auto wav = TestUtils::writeSineWav (tmp.folder.getChildFile ("s.wav"), 440.0, 0.3, sampleRate);
            {
                SourceSampler sampler (tmp.folder);
                sampler.enableSessionAutosave (sessionFile);
                TestUtils::runMessageLoopFor (50);
                expect (! sessionFile.existsAsFile(), "Nothing to save yet");
                sampler.actionListenerCallback (SourceHelpers::serializeAction (ACTION_ADD_SOUND, { "-1", "autosaved", "", "", "", wav.getFullPathName(), "wav", juce::String (wav.getSize()), "", "", "60" }));
                sampler.actionListenerCallback (SourceHelpers::serializeAction (ACTION_SET_SOUND_PARAMETER_FLOAT, { "", "gain", "-5" }));
                expect (TestUtils::runMessageLoopUntil ([&] { return sessionFile.existsAsFile(); }, 5000), "Session was not autosaved");
            }
            SourceSampler sampler (tmp.folder);
            sampler.enableSessionAutosave (sessionFile);
            auto preset = [&] { return sampler.state.getChildWithName (SourceIDs::PRESET); };
            expect (TestUtils::runMessageLoopUntil ([&] { return preset().getNumChildren() == 1; }, 2000), "Session was not restored");
            auto sound = preset().getChild (0);
            expectEquals (sound.getChildWithName (SourceIDs::SOUND_SAMPLE).getProperty (SourceIDs::name).toString(), juce::String ("autosaved"));
            expectEquals ((float) sound.getProperty (SourceIDs::gain), -5.0f);
            expect (TestUtils::runMessageLoopUntil ([sound] { return (bool) sound.getProperty (SourceIDs::allSoundsLoaded); }), "Restored sound not loaded");
        }

        beginTest ("Preset import folder (iOS standalone) moves valid preset files to the presets folder");
        {
            Fixture f;
            f.addLocalSound ("a", 440.0);
            f.send (ACTION_SAVE_PRESET, { "Imported preset", "7" });
            auto savedPreset = f.sampler.presetFilesLocation.getChildFile ("7.xml");
            expect (savedPreset.existsAsFile());

            TestUtils::TemporaryFolder importTmp;
            auto importFolder = importTmp.folder.getChildFile ("presets");
            importFolder.createDirectory();
            expect (savedPreset.moveFileTo (importFolder.getChildFile ("12.xml")));
            importFolder.getChildFile ("notAPreset.xml").replaceWithText ("<PRESET/>");
            importFolder.getChildFile ("13.xml").replaceWithText ("<SomethingElse/>");
            importFolder.getChildFile ("14.xml").replaceWithText ("not xml");

            f.sampler.enablePresetImportFolder (importFolder);
            expect (importFolder.getChildFile ("README.txt").existsAsFile());
            expect (f.sampler.presetFilesLocation.getChildFile ("12.xml").existsAsFile(), "Valid preset was not imported");
            expect (! importFolder.getChildFile ("12.xml").exists(), "Imported preset is moved, not copied");
            for (auto name : { "notAPreset.xml", "13.xml", "14.xml" })
            {
                expect (importFolder.getChildFile (name).existsAsFile(), juce::String ("Invalid file should stay: ") + name);
                expect (! f.sampler.presetFilesLocation.getChildFile (name).exists(), juce::String ("Invalid file imported: ") + name);
            }

            // Files added later are picked up by the timer
            expect (f.sampler.presetFilesLocation.getChildFile ("12.xml").copyFileTo (importFolder.getChildFile ("15.xml")));
            expect (TestUtils::runMessageLoopUntil ([&] { return f.sampler.presetFilesLocation.getChildFile ("15.xml").existsAsFile(); }, 5000),
                    "Preset added later was not imported");

            f.send (ACTION_LOAD_PRESET, { "12" });
            expectEquals (f.preset().getProperty (SourceIDs::name).toString(), juce::String ("Imported preset"));

            // The presets folder itself is never used as import folder
            f.sampler.enablePresetImportFolder (f.sampler.presetFilesLocation);
            expect (f.sampler.getPresetImportFolder() == importFolder);
        }

        beginTest ("Failed downloads don't block loading and never block the message thread");
        {
            Fixture f;
            // A Freesound sound whose preview can't be downloaded (nothing listens on that port)
            const auto start = juce::Time::getMillisecondCounterHiRes();
            f.send (ACTION_ADD_SOUND, { "123456", "unreachable", "user", "license", "http://127.0.0.1:9/unreachable.ogg", "", "ogg", "1000", "", "", "60" });
            expect (juce::Time::getMillisecondCounterHiRes() - start < 500.0, "Adding a sound must not wait for the download");
            auto sound = f.preset().getChild (0);
            expect (TestUtils::runMessageLoopUntil ([sound] { return (bool) sound.getProperty (SourceIDs::allSoundsLoaded); }, 20000),
                    "Sound never finished loading after a failed download");
            auto sample = sound.getChildWithName (SourceIDs::SOUND_SAMPLE);
            expect ((bool) sample.getProperty (SourceIDs::downloadFailed));
            expect (! (bool) sample.getProperty (SourceIDs::downloadCompleted));
            expect (! f.sampler.sourceDataLocation.getChildFile (sample.getProperty (SourceIDs::filePath).toString()).existsAsFile());

            // Retrying downloads the file again (and fails again here)
            f.send (ACTION_RETRY_SOUND_DOWNLOADS, { sound.getProperty (SourceIDs::uuid).toString() });
            expect (! (bool) sample.getProperty (SourceIDs::downloadFailed), "Retrying clears the failed state");
            expect (! (bool) sound.getProperty (SourceIDs::allSoundsLoaded), "Retrying loads the sound again");
            expect (TestUtils::runMessageLoopUntil ([sample] { return (bool) sample.getProperty (SourceIDs::downloadFailed); }, 20000),
                    "Retried download did not run");
            expect (TestUtils::runMessageLoopUntil ([sound] { return (bool) sound.getProperty (SourceIDs::allSoundsLoaded); }, 20000));
        }

        beginTest ("Missing local files are marked when loading a preset");
        {
            Fixture f;
            auto sound = f.addLocalSound ("local", 440.0);
            auto sample = sound.getChildWithName (SourceIDs::SOUND_SAMPLE);
            expect (! (bool) sample.getProperty (SourceIDs::localFileMissing, false));
            auto file = f.sampler.sourceDataLocation.getChildFile (sample.getProperty (SourceIDs::filePath).toString());
            expect (file.existsAsFile());
            f.send (ACTION_SAVE_PRESET, { "With local file", "9" });
            expect (file.deleteFile());

            f.send (ACTION_LOAD_PRESET, { "9" });
            auto loadedSound = f.preset().getChild (0);
            expect (TestUtils::runMessageLoopUntil ([loadedSound] { return (bool) loadedSound.getProperty (SourceIDs::allSoundsLoaded); }, 5000));
            auto loadedSample = loadedSound.getChildWithName (SourceIDs::SOUND_SAMPLE);
            expect ((bool) loadedSample.getProperty (SourceIDs::localFileMissing));
            expect (! (bool) loadedSample.getProperty (SourceIDs::downloadCompleted), "Saved as completed, but the file is missing");
            expect (! (bool) loadedSample.getProperty (SourceIDs::downloadFailed, false), "Local files are not downloads");
            expectEquals (f.sampler.getSoundWithUUID (loadedSound.getProperty (SourceIDs::uuid).toString())->getLinkedSourceSamplerSounds().size(), (size_t) 0);
        }

        beginTest ("Replacing the audio of a sound keeps its settings and mappings");
        {
            Fixture f;
            auto sound = f.addLocalSound ("original", 440.0);
            const auto uuid = sound.getProperty (SourceIDs::uuid).toString();
            f.send (ACTION_SET_SOUND_PARAMETER_FLOAT, { uuid, "gain", "-7" });
            f.send (ACTION_SET_SOUND_PARAMETER_FLOAT, { uuid, "pitch", "3" });
            f.send (ACTION_ADD_OR_UPDATE_CC_MAPPING, { uuid, juce::Uuid().toString(), "20", "pan", "0.0", "1.0" });
            const auto notes = sound.getProperty (SourceIDs::midiNotes).toString();
            const int rootNote = sound.getChildWithName (SourceIDs::SOUND_SAMPLE).getProperty (SourceIDs::midiRootNote);

            auto newFile = TestUtils::writeSineWav (f.tmp.folder.getChildFile ("replacement.wav"), 220.0, 0.5, sampleRate);
            f.send (ACTION_REPLACE_SOUND_AUDIO, { uuid, "-1", "replacement", "", "", "", newFile.getFullPathName(), "wav", juce::String (newFile.getSize()), "" });
            expectEquals (f.numSounds(), 1);
            auto replaced = f.preset().getChild (0);
            expect (replaced.getProperty (SourceIDs::uuid).toString() != uuid, "The replaced sound is a new sound");
            expectEquals (replaced.getChildWithName (SourceIDs::SOUND_SAMPLE).getProperty (SourceIDs::name).toString(), juce::String ("replacement"));
            expectEquals ((float) replaced.getProperty (SourceIDs::gain), -7.0f);
            expectEquals ((float) replaced.getProperty (SourceIDs::pitch), 3.0f);
            expectEquals (replaced.getProperty (SourceIDs::midiNotes).toString(), notes);
            expectEquals ((int) replaced.getChildWithName (SourceIDs::SOUND_SAMPLE).getProperty (SourceIDs::midiRootNote), rootNote);
            expect (replaced.getChildWithName (SourceIDs::MIDI_CC_MAPPING).isValid());
            expect (TestUtils::runMessageLoopUntil ([replaced] { return (bool) replaced.getProperty (SourceIDs::allSoundsLoaded); }));

            f.send (ACTION_REPLACE_SOUND_AUDIO, { "not-a-sound", "-1", "x", "", "", "", newFile.getFullPathName(), "wav", "1", "" });
            expectEquals (f.numSounds(), 1);
        }

        beginTest ("Muting silences the output (with a short fade)");
        {
            Fixture f;
            auto sound = f.addLocalSound ("loud", 440.0);
            f.send (ACTION_PLAY_SOUND, { sound.getProperty (SourceIDs::uuid).toString() });
            juce::AudioBuffer<float> buffer (2, blockSize);
            juce::MidiBuffer midi;
            f.sampler.processBlock (buffer, midi);
            f.sampler.processBlock (buffer, midi);
            expectGreaterThan (buffer.getMagnitude (0, blockSize), 0.01f);
            f.sampler.setOutputMuted (true);
            for (int i = 0; i < 10; ++i)
                f.sampler.processBlock (buffer, midi);
            expectEquals (buffer.getMagnitude (0, blockSize), 0.0f);
            f.sampler.setOutputMuted (false);
            for (int i = 0; i < 10; ++i)
                f.sampler.processBlock (buffer, midi);
            expectGreaterThan (buffer.getMagnitude (0, blockSize), 0.01f);
        }

        beginTest ("Hover previews play polyphonically (up to 10)");
        {
            Fixture f;
            juce::AudioBuffer<float> buffer (2, blockSize);
            juce::MidiBuffer midi;
            for (int i = 0; i < 12; ++i)
            {
                auto file = TestUtils::writeSineWav (f.tmp.folder.getChildFile ("hover" + juce::String (i) + ".wav"), 220.0 + 20.0 * i, 1.0, sampleRate);
                f.send (ACTION_PLAY_HOVER_PREVIEW, { file.getFullPathName() });
                // Opened in the background, then played; replacing a playing voice must not block (stop() waits for
                // the audio thread to see it stopped, which needs blocks to be processed)
                const auto start = juce::Time::getMillisecondCounterHiRes();
                expect (TestUtils::runMessageLoopUntil ([&] { return f.sampler.getNumHoverPreviewsPlaying() == juce::jmin (i + 1, 10)
                                                                    && [&] { for (const auto& p : f.sampler.getPlayingPreviews())
                                                                                 if (p.fileName == file.getFileName()) return true;
                                                                             return false; }(); }));
                expectLessThan (juce::Time::getMillisecondCounterHiRes() - start, 300.0, "Starting a preview (also replacing a playing one) doesn't block");
            }
            f.sampler.processBlock (buffer, midi);
            expectGreaterThan (buffer.getMagnitude (0, blockSize), 0.1f);
            const auto stopStart = juce::Time::getMillisecondCounterHiRes();
            f.send (ACTION_PLAY_SOUND_FILE_FROM_PATH, { "" });  // Stopping previews stops these too
            expectEquals (f.sampler.getNumHoverPreviewsPlaying(), 0);
            expectLessThan (juce::Time::getMillisecondCounterHiRes() - stopStart, 100.0, "Stopping doesn't wait for the audio thread");
        }

        beginTest ("Presets in the old format keep their Freesound onsets (as manual slices when numSlices was 0)");
        {
            Fixture f;
            const juce::String oldPreset = R"(<?xml version="1.0" encoding="UTF-8"?>
<SourcePresetState presetName="old" noteLayoutType="0">
  <soundsInfo>
    <soundInfo soundId="1" soundName="a" soundUser="u" soundLicense="" soundOGGURL="">
      <fsAnalysis><onsets><onset time="0.001"/><onset time="0.5"/><onset time="1.25"/></onsets></fsAnalysis>
      <SamplerSound midiNotes="ff" soundIdx="0">
        <SamplerSoundParameter parameter_type="int" parameter_name="numSlices" parameter_value="0"/>
      </SamplerSound>
    </soundInfo>
    <soundInfo soundId="2" soundName="b" soundUser="u" soundLicense="" soundOGGURL="">
      <fsAnalysis><onsets/></fsAnalysis>
      <SamplerSound midiNotes="ff" soundIdx="0"/>
    </soundInfo>
  </soundsInfo>
</SourcePresetState>)";
            expect (f.sampler.presetFilesLocation.getChildFile ("40.xml").replaceWithText (oldPreset));
            f.send (ACTION_LOAD_PRESET, { "40" });
            auto first = f.preset().getChild (0), second = f.preset().getChild (1);
            expect (first.hasType (SourceIDs::SOUND) && second.hasType (SourceIDs::SOUND));
            expectEquals (first.getChildWithName (SourceIDs::SOUND_SAMPLE).getChildWithName (SourceIDs::ANALYSIS)
                               .getChildWithName (SourceIDs::onsets).getNumChildren(), 3, "Onsets kept");
            expectEquals (first.getProperty (SourceIDs::slices).toString(), juce::String ("0.5000,1.2500"), "Manual slices from the onsets");
            expectEquals (second.getProperty (SourceIDs::slices).toString(), juce::String(), "No onsets, no slices");
        }

        beginTest ("Reverb is off in new presets; presets from before its switch keep it on if they used it");
        {
            Fixture f;
            const auto reverbEnabled = SourceFx::getParamInfo (SourceFx::Param::reverbEnabled).getIdentifier();
            f.send (ACTION_LOAD_PRESET, { "41" });  // Non-existing: a new preset
            expectEquals ((float) f.preset().getProperty (reverbEnabled), 0.0f, "New preset");
            for (const auto& [index, wet, expected] : { std::make_tuple (42, "0.3", 1.0f), std::make_tuple (43, "0.0", 0.0f) })
            {
                const juce::String preset = "<PRESET name=\"old\" reverbWetLevel=\"" + juce::String (wet) + "\"/>";
                expect (f.sampler.presetFilesLocation.getChildFile (juce::String (index) + ".xml").replaceWithText (preset));
                f.send (ACTION_LOAD_PRESET, { juce::String (index) });
                expectEquals ((float) f.preset().getProperty (reverbEnabled), expected, "Old preset with wet level " + juce::String (wet));
            }
        }

        beginTest ("Original quality can be asked for a sound whatever the preference (logged in, known format)");
        {
            juce::ValueTree sample (SourceIDs::SOUND_SAMPLE);
            sample.setProperty (SourceIDs::format, "wav", nullptr);
            GlobalContextStruct context;
            context.useOriginalFilesPreference = USE_ORIGINAL_FILES_NEVER;
            expect (! SourceSound::shouldUseOriginalQualityFile (sample, context), "Not logged in");
            context.freesoundOauthAccessToken = "token";
            expect (! SourceSound::shouldUseOriginalQualityFile (sample, context), "Preference: never");
            sample.setProperty (SourceIDs::forceOriginalQuality, true, nullptr);
            expect (SourceSound::shouldUseOriginalQualityFile (sample, context), "Asked for this sound");
            sample.setProperty (SourceIDs::format, "", nullptr);
            expect (! SourceSound::shouldUseOriginalQualityFile (sample, context), "Unknown format");
            context.freesoundOauthAccessToken = "";
            sample.setProperty (SourceIDs::format, "wav", nullptr);
            expect (! SourceSound::shouldUseOriginalQualityFile (sample, context), "Logged out");
        }

        beginTest ("Program changes load presets");
        {
            Fixture f;
            f.addLocalSound ("a", 440.0);
            f.send (ACTION_SAVE_PRESET, { "PC preset", "2" });
            f.send (ACTION_LOAD_PRESET, { "9" });
            juce::MidiBuffer pc;
            pc.addEvent (juce::MidiMessage::programChange (1, 2), 0);
            f.process (pc);
            expect (TestUtils::runMessageLoopUntil ([&] { return (int) f.sampler.state.getProperty (SourceIDs::currentPresetIndex) == 2; }, 1000));
            expectEquals (f.preset().getProperty (SourceIDs::name).toString(), juce::String ("PC preset"));
        }
    }
};

static SourceSamplerTests sourceSamplerTests;
