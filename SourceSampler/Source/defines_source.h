/*
  ==============================================================================

    defines.h
    Created: 2 Sep 2020 6:20:58pm
    Author:  Frederic Font Corbera

  ==============================================================================
*/

#pragma once

#ifndef INCLUDE_SEQUENCER
#define INCLUDE_SEQUENCER 0
#endif

#define USE_OSC_SERVER 0  // OSC can be used as well as an alternative to Websockets, keeping this here for legacy reasons but not really used
#define SYNC_STATE_WITH_OSC 0

#if ELK_BUILD
    #define USE_HTTP_SERVER 1 // Use the embedded http server to serve audio files because even though in python ui we direcly load them form disk, if loading the web ui we still want to be able to see waveforms
    #define USE_EXTERNAL_HTTP_SERVER_FOR_DOWNLOADS 1  // In ELK, downloads also happen through the external HTTP server
#else
    #define USE_HTTP_SERVER 1  // Use embedded http server to serve audio files to plugin UI
    #define USE_EXTERNAL_HTTP_SERVER_FOR_DOWNLOADS 0  // Don't use external HTTP server for downloads, download them from the plugin
#endif

#if SOURCE_DISABLE_HTTP_SERVER
#undef USE_HTTP_SERVER
#define USE_HTTP_SERVER 0
#endif

#ifndef USING_DIRECT_COMMUNICATION_METHOD
#define USING_DIRECT_COMMUNICATION_METHOD 0  // Direct communication method (without ws server) is implemented, but it does not seem to perform better than ws method. However, it removes the openSSL dependency which is great when compiling in iOS
#endif

#if !USING_DIRECT_COMMUNICATION_METHOD
#define USE_WS_SERVER 1  // If not using direct communication method, enable WebSockets server
#else
#define USE_WS_SERVER 0  // If using direct communicaiton method, don't enable WebSockets server
#endif


#ifndef SOURCE_WEB_UI
#define SOURCE_WEB_UI 0  // Set to 1 when building with the legacy browser-based editor (see CMake option SOURCE_WEB_UI)
#endif

// State changes are serialized and sent to "remote" UIs (the browser-based UI, or external UIs through websockets/OSC).
// When using the native JUCE editor with the direct communication method, nobody listens to these messages, so skip that work.
#ifndef SOURCE_SYNC_STATE_WITH_REMOTE_UI
#if USING_DIRECT_COMMUNICATION_METHOD && !SOURCE_WEB_UI
#define SOURCE_SYNC_STATE_WITH_REMOTE_UI 0
#else
#define SOURCE_SYNC_STATE_WITH_REMOTE_UI 1
#endif
#endif

#define USE_SSL_FOR_HTTP_AND_WS 0 // At some point it looked like SSL was necessary for http and ws servers to work on macOS, but not it looks like it also works without that. The downside of using ssl is that the bundled self-certificate needs to be accepted on a browser before the UI can be loaded

#ifndef LOADED_LATEST_LOADED_PRESET_AT_STARTUP
#define LOADED_LATEST_LOADED_PRESET_AT_STARTUP 0
#endif

#if ELK_BUILD
#undef LOADED_LATEST_LOADED_PRESET_AT_STARTUP
#define LOADED_LATEST_LOADED_PRESET_AT_STARTUP 1
#endif

#define USE_LAZY_UI 0

#define CONTROL_EVENTS_TIMER_HZ 100  // Rate at which MIDI CC mappings and program changes received in the audio thread are applied
#define SESSION_AUTOSAVE_DELAY_MS 2000.0
#define NUM_PRESET_SLOTS 128  // Presets are stored in slots 0-127 (the file of slot N is "N.xml"), also the range of MIDI program changes
#define PRESET_IMPORT_CHECK_INTERVAL_MS 2000.0  // Save the session this long after the last state change (iOS standalone only)
#define MAIN_TIMER_HZ 15  // Run main timer tasks at this rate (this includes removing sounds that need to be removed and possibly other tasks)
#define SAFE_SOUND_DELETION_TIME_MS 200
#define SAMPLER_SOUND_TIMER_MS 20
#define STRETCH_PROCESSING_TIME_DEBOUNCE_MS 200.0

#ifndef SOURCE_APP_DIRECTORY_NAME
#define SOURCE_APP_DIRECTORY_NAME "SourceSampler"  // Note this is ignored in ELK builds
#endif
#define ELK_SOURCE_DATA_BASE_LOCATION "/udata/source/"
#define ELK_SOURCE_SOUNDS_LOCATION "/udata/source/sounds/"
#define ELK_SOURCE_PRESETS_LOCATION "/udata/source/presets/"
#define ELK_SOURCE_TMP_LOCATION "/tmp/source/"
// On iOS the standalone app and the AUv3 share the data folder through an app group (set with the CMake option
// SOURCE_IOS_APP_GROUP). If the app group is not available (e.g. unsigned simulator builds) the app's Documents folder is used.
#if JUCE_IOS
#define USE_APP_GROUP_ID 1
#else
#define USE_APP_GROUP_ID 0
#endif
#ifndef APP_GROUP_ID
#define APP_GROUP_ID "group.ffont.source"
#endif

#define OSC_LISTEN_PORT 9001
#define OSC_TO_SEND_PORT 9002  // OSC port where the glue app is listening
#define HTTP_SERVER_PORT 8124
#define WEBSOCKETS_SERVER_PORT 8125
#define HTTP_DOWNLOAD_SERVER_PORT 8123

#define MAX_SAMPLE_LENGTH 300  // maximum sample length in seconds (longer files are truncated)

#define MAX_DOWNLOAD_WAITING_TIME_MS 20000
#define MAX_SIZE_FOR_ORIGINAL_FILE_DOWNLOAD 1024 * 1024 * 15  // 15 MB

#define ENABLE_DEBUG_BUFFER 0  // User as a debugging trick for outputting some audio to a file


// Global actions
#define ACTION_GET_STATE "/get_state"
#define ACTION_PLAY_SOUND_FILE_FROM_PATH "/play_sound_from_path"
#define ACTION_SET_USE_ORIGINAL_FILES_PREFERENCE "/set_use_original_files"
#define ACTION_SET_FREESOUND_OAUTH_TOKEN "/set_oauth_token"
#define ACTION_FREESOUND_LOGIN "/freesound_login"    // code: logs in to Freesound with an OAuth authorization code (or the URL that contains it)
#define ACTION_FREESOUND_LOGOUT "/freesound_logout"  // forgets the Freesound tokens
#define ACTION_SET_GLOBAL_MIDI_IN_CHANNEL "/set_midi_in_channel"
#define ACTION_NOTE_ON "/note_on"
#define ACTION_NOTE_OFF "/note_off"

// Preset actions
#define ACTION_LOAD_PRESET "/load_preset"
#define ACTION_SAVE_PRESET "/save_preset"
#define ACTION_SET_REVERB_PARAMETERS "/set_reverb_parameters"
#define ACTION_SET_FX_PARAMETER "/set_fx_parameter"  // Parameters: parameter id (e.g. fxDelayTime, see SourceFxChain.h), value
#define ACTION_SET_POLYPHONY "/set_polyphony"
#define ACTION_SET_SOUND_MUTED "/set_sound_muted"  // soundUUID;muted (0/1)
#define ACTION_SET_BPM "/set_bpm"  // bpm (Float): global tempo, used when there is no external tempo (Ableton Link or the plugin host)
#define ACTION_REAPPLY_LAYOUT "/reapply_layout"
#define ACTION_SET_NOTE_LAYOUT_TYPE "/set_note_layout_type"  // noteLayoutType: the layout used by "recompute layout" and new sounds (doesn't change the current mapping)
#define ACTION_CLEAR_ALL_SOUNDS "/clear_all_sounds"
#define ACTION_ADD_NEW_SOUNDS_FROM_QUERY "/add_sounds_from_query"
#define ACTION_REPLACE_EXISTING_SOUNDS_FROM_QUERY "/replace_sounds_from_query"
#define ACTION_REPLACE_SOUND_FROM_QUERY "/replace_sound_from_query"
#define ACTION_PLAY_HOVER_PREVIEW "/play_hover_preview"  // path or URL: plays a preview polyphonically (e.g. hovering sounds in the map)
#define ACTION_REPLACE_EXISTING_SOUNDS_RANDOMLY "/replace_sounds_random"  // numSounds;minLength;maxLength;noteLayoutType[;extraFilter]

// Sound actions
#define ACTION_ADD_SOUND "/add_sound"
#define ACTION_REPLACE_SOUND "/replace_sound"
#define ACTION_REPLACE_SOUND_AUDIO "/replace_sound_audio"  // Like ACTION_REPLACE_SOUND but keeps all the sound settings (only the audio changes)
#define ACTION_REPLACE_SOUND_WITH_SIMILAR "/replace_sound_with_similar"  // Replaces the audio with a random one of 10 similar Freesound sounds
#define ACTION_REMOVE_SOUND "/remove_sound"
#define ACTION_RETRY_SOUND_DOWNLOADS "/retry_sound_downloads"
#define ACTION_DOWNLOAD_ORIGINAL_QUALITY "/download_original_quality"
#define ACTION_SET_SOUND_PARAMETER_FLOAT "/set_sound_parameter"
#define ACTION_SET_SOUND_PARAMETER_INT "/set_sound_parameter_int"
#define ACTION_SET_SOUND_SLICES "/set_slices"  // soundUUID;slices (comma-separated times in seconds): the sound's manual slices
#define ACTION_SET_SOUND_SLICES_FROM_ONSETS "/set_slices_from_onsets"  // soundUUID: manual slices from the Freesound onsets of the sound
#define ACTION_SET_SOUND_ASSIGNED_NOTES "/set_assigned_notes"
#define ACTION_PLAY_SOUND "/play_sound"
#define ACTION_STOP_SOUND "/stop_sound"

// SamplerSound actions
#define ACTION_ADD_SAMPLER_SOUND "/add_sampler_sound"
#define ACTION_REMOVE_SAMPLER_SOUND "/remove_sampler_sound"
#define ACTION_SET_SAMPLER_SOUND_PARAMETERS "/set_sampler_sound_parameters"
#define ACTION_SET_SAMPLER_SOUND_MIDI_ROOT_NOTE "/set_sampler_sound_root_note"

// MIDI CC mapping actions
#define ACTION_ADD_OR_UPDATE_CC_MAPPING "/add_or_update_cc_mapping"
#define ACTION_REMOVE_CC_MAPPING "/remove_cc_mapping"
#define ACTION_SET_MACRO_VALUE "/set_macro_value"
#define ACTION_SET_MACRO_NAME "/set_macro_name"
#define ACTION_ADD_OR_UPDATE_FX_MACRO_MAPPING "/add_or_update_fx_macro_mapping"  // mappingUUID;macro (1-16);parameterName;minRange;maxRange
#define ACTION_REMOVE_FX_MACRO_MAPPING "/remove_fx_macro_mapping"  // mappingUUID

// Macros: 12 values (0..1, also host-automatable plugin parameters) mapped to sound parameters with the MIDI CC
// mappings, using "CC numbers" from 128 (macro 1) to 143 (macro 16)
#define NUM_MACROS 16
#define MACRO_CC_NUMBER_OFFSET 128

// MPE actions
#define ACTION_SET_MPE_SETTINGS "/set_mpe_settings"  // enabled (0/1);perNotePitchBendRange (semitones)

// Modulator actions (modulators are internal signals, LFO or ADSR, that modulate a sound parameter per voice)
#define ACTION_ADD_OR_UPDATE_MODULATOR "/add_or_update_modulator"  // soundUUID;modulatorUUID;type;parameterName;minRange;maxRange;lfoWaveform;lfoRate;attack;decay;sustain;release;lfoAttack;sync;lfoSyncDivision;lfoAttackDivision;numSteps;stepsRate;stepsSyncLength;stepValues (comma separated);lfoFreeRunning
#define ACTION_REMOVE_MODULATOR "/remove_modulator"  // soundUUID;modulatorUUID
#define MODULATOR_TYPE_LFO "lfo"
#define MODULATOR_TYPE_ADSR "adsr"
#define MODULATOR_TYPE_STEPS "steps"
#define MODULATOR_TYPE_PRESSURE "pressure"  // Signal: poly aftertouch, channel pressure or MPE pressure of the note (0..1)
#define MODULATOR_TYPE_VELOCITY "velocity"  // Signal: note velocity (after the sound's velocity sensitivity; MPE "strike")
#define MODULATOR_TYPE_SLIDE "slide"        // Signal (MPE only): per-note CC74 (0..1)
#define MODULATOR_TYPE_GLIDE "glide"        // Signal (MPE only): per-note pitch bend (-1..1: min when fully down, 0 at the centre, max when fully up)
#define MODULATOR_TYPE_MOD_WHEEL "modwheel" // Signal: the mod wheel (CC1, 0..1)
#define MODULATOR_TYPE_AFTERTOUCH_LEGACY "aftertouch"  // Old name of "pressure" (converted when presets load)

// External sound downloads actions
#define ACTION_DOWNLOADING_SOUND_PROGRESS "/downloading_sound_progress"
#define ACTION_FINISHED_DOWNLOADING_SOUND "/finished_downloading_sound"


// "Enumneration" parameters definitions

#define LAUNCH_MODE_GATE 0
#define LAUNCH_MODE_LOOP 1
#define LAUNCH_MODE_LOOP_FW_BW 2
#define LAUNCH_MODE_TRIGGER 3
#define LAUNCH_MODE_FREEZE 4

#define SLICE_MODE_MANUAL 0       // Slices defined by the sound's markers ("slices" property, in seconds)
#define SLICE_MODE_AUTO_NNOTES 1  // Legacy: one equal slice per mapped note (converted when sounds load)
#define MAX_MANUAL_SLICES 100

#define NOTE_MAPPING_MODE_PITCH 0
#define NOTE_MAPPING_MODE_SLICE 1
#define NOTE_MAPPING_MODE_BOTH 2
#define NOTE_MAPPING_MODE_REPEAT 3

#define NOTE_MAPPING_TYPE_CONTIGUOUS 0  // Don't confuse note mapping type with note mapping mode. I know, naming should improve...
#define NOTE_MAPPING_TYPE_INTERLEAVED 1
#define NOTE_MAPPING_INTERLEAVED_ROOT_NOTE 36 // C2 (the note from which sounds start being mapped (also in backwards direction)
#define NOTE_MAPPING_TYPE_ALL 2  // Map all notes to "all" sounds (each sound on its own MIDI channel, 1-16)
#define NOTE_MAPPING_TYPE_ALL_LAYERED 3  // Map all notes to all sounds, on the same channel (every note plays all the sounds)

#define USE_ORIGINAL_FILES_NEVER "never"
#define USE_ORIGINAL_FILES_ONLY_SHORT "onlyShort"
#define USE_ORIGINAL_FILES_ALWAYS "always"

#define SERIALIZATION_SEPARATOR ";"

// MPE (MIDI Polyphonic Expression). SOURCE implements the MPE lower zone: master channel 1, member channels 2-16
#define MPE_MASTER_CHANNEL 1
#define MPE_SLIDE_CC 74
// Per-note MPE expressions are modulator signals: pressure ("pressure" modulators, also aftertouch), slide and glide
// ("slide" and "glide" modulators), strike (the note-on velocity, "velocity" modulators)


namespace SourceDefaults
{
#if INCLUDE_SEQUENCER
inline int noteLayoutType = NOTE_MAPPING_TYPE_ALL;
#else
inline int noteLayoutType = NOTE_MAPPING_TYPE_INTERLEAVED;
#endif
inline int currentPresetIndex = -1;
inline int globalMidiInChannel = 0;
inline int numVoices = 8;
inline bool midiOutForwardsMidiIn = false;
inline juce::String useOriginalFilesPreference = USE_ORIGINAL_FILES_NEVER;
inline juce::String freesoundOauthAccessToken = "";
inline int midiVelocityLayer = 0;
inline int midiRootNote = 64;
inline bool willBeDeleted = false;
inline bool allSoundsLoaded = false;
inline juce::String midiNotes = "ffffffffffffffffffffffffffffffff";
inline int soundId = -1;
inline juce::String name = "no name";

// --> Start auto-generated code A
inline int launchMode = 0;
inline float startPosition = 0.0f;
inline float endPosition = 1.0f;
inline float loopStartPosition = 0.0f;
inline float loopEndPosition = 1.0f;
inline int loopXFadeNSamples = 500;
inline int reverse = 0;
inline int noteMappingMode = 0;
inline int numSlices = 0;
inline float playheadPosition = 0.0f;
inline float freezePlayheadSpeed = 100.0f;
inline float filterCutoff = 20000.0f;
inline float filterRessonance = 0.0f;
inline int filterType = 0;
inline float filterKeyboardTracking = 0.0f;
inline float filterAttack = 0.01f;
inline float filterDecay = 0.0f;
inline float filterSustain = 1.0f;
inline float filterRelease = 0.01f;
inline float filterADSR2CutoffAmt = 1.0f;
inline float gain = -10.0f;
inline float attack = 0.01f;
inline float decay = 0.0f;
inline float sustain = 1.0f;
inline float release = 0.01f;
inline float pan = 0.0f;
inline float pitch = 0.0f;
inline float pitchBendRangeUp = 12.0f;
inline float pitchBendRangeDown = 12.0f;
inline float velSensitivity = 1.0f;
inline int midiChannel = 0;
inline float pitchShift = 0.0f;
inline float timeStretch = 1.0f;
// --> End auto-generated code A

inline float sampleStartPosition = -1.0f;
inline float sampleEndPosition = -1.0f;
inline float sampleLoopStartPosition = -1.0f;
inline float sampleLoopEndPosition = -1.0f;

inline float reverbRoomSize = 0.5f;
inline float reverbDamping = 0.3f;
inline float reverbWetLevel = 0.0f;
inline float reverbDryLevel = 1.0f;
inline float reverbWidth = 0.5f;
inline float reverbFreezeMode = 0.0f;

inline juce::String parameterName = "no name";
inline int ccNumber = -1;
inline float minRange = 0.0;
inline float maxRange = 127.0;

inline bool mpeEnabled = false;
inline int mpePitchBendRange = 48;  // Semitones of per-note pitch bend (standard MPE default)

// Modulators (min/max are offsets in the target parameter's normalised range: 0/0 = no modulation)
inline juce::String modulatorParameterName = "pitch";
inline float modulatorMinRange = 0.0f;
inline float modulatorMaxRange = 0.0f;
inline int lfoWaveform = 0;  // Sine
inline float lfoRate = 1.0f;  // Hz
inline float modAttack = 0.5f;  // Seconds
inline float modDecay = 0.5f;  // Seconds
inline float modSustain = 0.5f;  // 0..1
inline float modRelease = 0.5f;  // Seconds
inline float lfoAttack = 0.0f;  // Seconds for the LFO rate to go from 0 Hz to its rate
inline bool lfoSync = false;  // Rate and attack as note divisions of the tempo
inline int lfoSyncDivision = 8;  // "1/4" (see SourceHelpers::getSyncDivisions)
inline int lfoAttackDivision = 0;  // Off (see SourceHelpers::getSyncAttackNames)
inline bool lfoFreeRunning = false;  // One LFO for all the voices of the sound (not restarted with each note)
inline int numSteps = 8;
inline float stepsRate = 0.25f;  // Cycles (whole sequence) per second
inline int stepsSyncLength = 4;  // "1 bar" (see SourceHelpers::getStepsCycleLengths)

inline double bpm = 120.0;
}


namespace SourceIDs
{
#define DECLARE_ID(name) const juce::Identifier name (#name);

DECLARE_ID (SOURCE_STATE)
DECLARE_ID (PRESET)
DECLARE_ID (SOUND)
DECLARE_ID (MIDI_CC_MAPPING)
DECLARE_ID (SOUND_SAMPLE)
DECLARE_ID (ANALYSIS)
DECLARE_ID (GLOBAL_SETTINGS)
DECLARE_ID (VOLATILE_STATE)

DECLARE_ID (filePath)
DECLARE_ID (downloadProgress)
DECLARE_ID (downloadCompleted)
DECLARE_ID (downloadFailed)
DECLARE_ID (localFileMissing)
DECLARE_ID (findingSimilar)
DECLARE_ID (logMessages)
DECLARE_ID (isQuerying)

DECLARE_ID (uuid)
DECLARE_ID (name)
DECLARE_ID (soundId)
DECLARE_ID (previewURL)
DECLARE_ID (soundFromFreesound)
DECLARE_ID (usesPreview)
DECLARE_ID (forceOriginalQuality)  // Sample: download the original file even if the preference is to use previews
DECLARE_ID (willBeDeleted)
DECLARE_ID (currentPresetIndex)
DECLARE_ID (latestLoadedPresetIndex)
DECLARE_ID (noteLayoutType)
DECLARE_ID (username)
DECLARE_ID (license)
DECLARE_ID (format)
DECLARE_ID (filesize)
DECLARE_ID (duration)
DECLARE_ID (onsets)
DECLARE_ID (onset)
DECLARE_ID (slices)
DECLARE_ID (onsetTime)
DECLARE_ID (midiRootNote)
DECLARE_ID (midiNotes)
DECLARE_ID (midiVelocityLayer)
DECLARE_ID (midiOutForwardsMidiIn)
DECLARE_ID (allSoundsLoaded)

DECLARE_ID (globalMidiInChannel)
DECLARE_ID (numVoices)
DECLARE_ID (useOriginalFilesPreference)
DECLARE_ID (freesoundOauthAccessToken)
DECLARE_ID (freesoundRefreshToken)
DECLARE_ID (freesoundTokenExpiresAt)
DECLARE_ID (freesoundUsername)
DECLARE_ID (freesoundLoginStatus)

DECLARE_ID (sourceDataLocation)
DECLARE_ID (soundsDownloadLocation)
DECLARE_ID (presetFilesLocation)
DECLARE_ID (tmpFilesLocation)
DECLARE_ID (pluginVersion)
DECLARE_ID (showMacros)  // Global settings: the native UI shows the macros strip
DECLARE_ID (showKeyboard)  // and the on-screen keyboard (with the keyboard layout row)

DECLARE_ID (reverbRoomSize)
DECLARE_ID (reverbDamping)
DECLARE_ID (reverbWetLevel)
DECLARE_ID (reverbDryLevel)
DECLARE_ID (reverbWidth)
DECLARE_ID (reverbFreezeMode)

DECLARE_ID (ccNumber)
DECLARE_ID (macroValues)  // Preset: the values of the macros (comma-separated)
DECLARE_ID (FX_MACRO_MAPPING)  // Preset: a macro mapped to an effects parameter (see FxMacroTargets.h)
DECLARE_ID (macro)  // Its macro (1-16)
DECLARE_ID (macroNames)   // Preset: the names given to the macros ("|"-separated, empty: automatic)
DECLARE_ID (parameterName)
DECLARE_ID (minRange)
DECLARE_ID (maxRange)

DECLARE_ID (numResultsLastQuery)

DECLARE_ID (MPE_MAPPING)  // Old MPE mappings (removed when presets load: slide and glide are now modulators)
DECLARE_ID (mpeEnabled)
DECLARE_ID (mpePitchBendRange)

DECLARE_ID (MODULATOR)
DECLARE_ID (modulatorType)
DECLARE_ID (lfoWaveform)
DECLARE_ID (lfoRate)
DECLARE_ID (modAttack)
DECLARE_ID (modDecay)
DECLARE_ID (modSustain)
DECLARE_ID (modRelease)
DECLARE_ID (lfoAttack)
DECLARE_ID (lfoSync)
DECLARE_ID (lfoSyncDivision)
DECLARE_ID (lfoAttackDivision)
DECLARE_ID (lfoFreeRunning)
DECLARE_ID (numSteps)
DECLARE_ID (muted)
DECLARE_ID (stepsRate)
DECLARE_ID (stepsSyncLength)
DECLARE_ID (stepValues)
DECLARE_ID (bpm)

// --> Start auto-generated code B
DECLARE_ID (launchMode)
DECLARE_ID (startPosition)
DECLARE_ID (endPosition)
DECLARE_ID (loopStartPosition)
DECLARE_ID (loopEndPosition)
DECLARE_ID (loopXFadeNSamples)
DECLARE_ID (reverse)
DECLARE_ID (noteMappingMode)
DECLARE_ID (numSlices)
DECLARE_ID (playheadPosition)
DECLARE_ID (freezePlayheadSpeed)
DECLARE_ID (filterCutoff)
DECLARE_ID (filterRessonance)
DECLARE_ID (filterType)
DECLARE_ID (filterKeyboardTracking)
DECLARE_ID (filterAttack)
DECLARE_ID (filterDecay)
DECLARE_ID (filterSustain)
DECLARE_ID (filterRelease)
DECLARE_ID (filterADSR2CutoffAmt)
DECLARE_ID (gain)
DECLARE_ID (attack)
DECLARE_ID (decay)
DECLARE_ID (sustain)
DECLARE_ID (release)
DECLARE_ID (pan)
DECLARE_ID (pitch)
DECLARE_ID (pitchBendRangeUp)
DECLARE_ID (pitchBendRangeDown)
DECLARE_ID (velSensitivity)
DECLARE_ID (midiChannel)
DECLARE_ID (pitchShift)
DECLARE_ID (timeStretch)
// --> End auto-generated code B

DECLARE_ID (sampleStartPosition)
DECLARE_ID (sampleEndPosition)
DECLARE_ID (sampleLoopStartPosition)
DECLARE_ID (sampleLoopEndPosition)

// Volatile state
DECLARE_ID (isQueryingAndDownloadingSounds)
DECLARE_ID (midiInLastStateReportBlock)
DECLARE_ID (lastMIDICCNumber)
DECLARE_ID (lastMIDINoteNumber)
DECLARE_ID (voiceActivations)
DECLARE_ID (voiceSoundIdxs)
DECLARE_ID (voiceSoundPlayPosition)
DECLARE_ID (audioLevels)

#undef DECLARE_ID
}
