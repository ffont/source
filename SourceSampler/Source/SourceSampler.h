/*
  ==============================================================================

    SourceSampler.h
    Created: 13 Jan 2023 1:41:00pm
    Author:  Frederic Font Corbera

  ==============================================================================
*/

#pragma once

#include <JuceHeader.h>
#include "FreesoundAuth.h"
#include <array>
#include <map>
#include "helpers_source.h"
#include "FreesoundAPI.h"
#include "FreesoundSearch.h"
#include "ServerInterface.h"
#include "SourceSamplerSynthesiser.h"
#include "SourceSamplerSound.h"


//==============================================================================
/**
*/
class SourceSampler: public juce::ActionBroadcaster,
                     public juce::ActionListener,
                     public juce::Timer,
                     protected juce::ValueTree::Listener
{
public:
    //==============================================================================
    /** @param baseDataLocation  folder where the "SourceSampler" data folder (sounds, presets, settings) is created.
                                  If not specified, the user's documents folder is used (or the platform-specific
                                  location for ELK/iOS builds). */
    explicit SourceSampler (juce::File baseDataLocation = {});
    ~SourceSampler() override;
    
    /** The whole sampler state. Only modify it (and only listen to it) from the message thread. */
    juce::ValueTree state;
    void bindState();
    GlobalContextStruct getGlobalContext();
    
    void createDirectories(const juce::String& appDirectoryName, juce::File baseLocation);
    
    //==============================================================================
    void prepareToPlay (double sampleRate, int samplesPerBlock);
    void releaseResources();
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&);
    double getSampleRate();
    int getBlockSize();
    int getTotalNumOutputChannels();
    void setTotalNumOutputChannels(int numChannels);

    //==============================================================================
    juce::String getPresetFilenameByIndex(int index);
    juce::String getPresetNameByIndex(int index);
    // Preset names by file (hosts ask for them often: getProgramName), read again when the file changes
    struct CachedPresetName { juce::Time modified; juce::int64 size = -1; juce::String name; };
    std::map<juce::String, CachedPresetName> presetNameCache;
    juce::CriticalSection presetNameCacheLock;
    void renamePreset(int index, const juce::String& newName);
    juce::CachedValue<int> currentPresetIndex;
    int latestLoadedPreset = 0; // Only used in ELK builds to re-load the last preset that was loaded (in previous runs included)

    void loadPresetFromStateInformation (juce::ValueTree state);
    void saveCurrentPresetToFile(const juce::String& presetName, int index);
    bool loadPresetFromFile (const juce::String& fileName);
    void loadPresetFromIndex(int index);
    
    void saveGlobalPersistentStateToFile();
    void loadGlobalPersistentStateFromFile();
    
    juce::ValueTree collectVolatileStateInformation ();
    juce::String collectVolatileStateInformationAsString ();
    
    //==============================================================================
    void actionListenerCallback (const juce::String &message) override;
    
    //==============================================================================
    juce::File sourceDataLocation;
    juce::File soundsDownloadLocation;
    juce::File presetFilesLocation;
    juce::File tmpFilesLocation;
    
    juce::File getPresetFilePath(const juce::String& presetFilename);
    juce::String getPresetFilenameFromNameAndIndex(const juce::String& presetName, int index);
    juce::File getGlobalSettingsFilePathFromName();
    
    //==============================================================================
    void setGlobalMidiInChannel(int channel);
    void setMidiThru(bool doMidiTrhu);
    void setMpeSettings(bool enabled, int perNotePitchBendRange);
    
    //==============================================================================
    void updateReverbParameters();
    
    //==============================================================================
    class QueryMakerThread : public juce::Thread
    {
    public:
        QueryMakerThread(SourceSampler& s) : juce::Thread ("QueryMakerThread"), sampler (s){}
        
        void setQueryParameters(const juce::String& _addReplaceOrReplaceSound, const juce::String& _query, int _numSounds, float _minSoundLength, float _maxSoundLength){
            addReplaceOrReplaceSound = _addReplaceOrReplaceSound;
            query = _query;
            numSounds = _numSounds;
            minSoundLength = _minSoundLength;
            maxSoundLength = _maxSoundLength;
        }
        
        void run() override
        {
            sampler.makeQueryAndLoadSounds(addReplaceOrReplaceSound, query, numSounds, minSoundLength, maxSoundLength);
        }
        SourceSampler& sampler;
        juce::String addReplaceOrReplaceSound;
        juce::String query;
        int numSounds;
        float minSoundLength;
        float maxSoundLength;
    };
    QueryMakerThread queryMakerThread;
    //==============================================================================
    void makeQueryAndLoadSounds(const juce::String& addReplaceOrReplaceSound, const juce::String& query, int numSounds, float minSoundLength, float maxSoundLength);  // Runs in QueryMakerThread
    juce::String queryExtraFilter;  // Extra Freesound filter for the next query (e.g. acoustic properties), set before starting the QueryMakerThread
    void loadQueryResults(const juce::String& addReplaceOrReplaceSound, int numSounds, int numResults, juce::Array<FSSound> soundsFound);  // Runs in the message thread
    void removeSound(const juce::String& soundUUID);
    void removeSamplerSound(const juce::String& soundUUID, const juce::String& samplerSoundUUID);
    void removeAllSounds();
    void addOrReplaceSoundFromBasicSoundProperties(const juce::String& soundUUID,
                                                   int soundID,
                                                   const juce::String& soundName,
                                                   const juce::String& soundUser,
                                                   const juce::String& soundLicense,
                                                   const juce::String& oggDownloadURL,
                                                   const juce::String& localFilePath,
                                                   const juce::String& format,
                                                   int sizeBytes,
                                                   juce::StringArray slices,
                                                   juce::BigInteger midiNotes,
                                                   int midiRootNote,
                                                   int midiVelocityLayer,
                                                   int midiChannel,
                                                   bool addToExistingSourceSampleSounds);
    void addOrReplaceSoundFromBasicSoundProperties(const juce::String& soundUUID,
                                                   FSSound sound,  // Uses FSSound object from Freesound API
                                                   juce::BigInteger midiNotes,
                                                   int midiRootNote,
                                                   int midiVelocityLayer,
                                                   int midiChannel,
                                                   bool addToExistingSourceSampleSounds);
    void reapplyNoteLayout(int newNoteLayoutType);
    SourceSound* getSoundWithUUID(const juce::String& soundUUID) { return sounds != nullptr ? sounds->getSoundWithUUID(soundUUID) : nullptr; }
    void addToMidiBuffer(const juce::String& soundUUID, bool doNoteOff);
    double getStartTime();
    
    void timerCallback() override;
    int getServerInterfaceHttpPort();
    int getServerInterfaceWSPort();
    
    /** Replaces the audio of a sound keeping all its settings (parameters, notes, root note, MIDI channel, modulators and
        MIDI CC mappings). Message thread. Returns false if the sound doesn't exist. */
    bool replaceSoundAudio(const juce::String& soundUUID, int soundID, const juce::String& soundName, const juce::String& soundUser,
                           const juce::String& soundLicense, const juce::String& previewURL, const juce::String& localFilePath,
                           const juce::String& format, int sizeBytes, juce::StringArray slices);
    /** Replaces the audio of a Freesound sound with one of 10 similar sounds chosen randomly (asynchronous). */
    void replaceSoundWithSimilar(const juce::String& soundUUID);
    
    void previewFile(const juce::String& path);
    /** Plays a preview (local file or URL) without stopping the other previews (up to 10 at the same time, the oldest
        is stopped when more are needed). URLs are downloaded first, and only played if the download is quick. */
    void playHoverPreview(const juce::String& path);
    static constexpr double maxHoverPreviewDelayMs = 3000.0;
    void stopPreviewingFile();
    juce::String currentlyLoadedPreviewFilePath = "";
    juce::String lastRequestedPreviewPath;  // Only the last requested preview is played (downloads can finish in any order)
    bool isPreviewPlaying() const { return transportSource.isPlaying(); }
    int getNumHoverPreviewsPlaying() const
    {
        int n = 0;
        for (const auto& preview : hoverPreviews)
            n += preview.transport.isPlaying() ? 1 : 0;
        return n;
    }
    /** The last samples (mono) played by a preview player, written by the audio thread (for the UI: the circles of
        the search map show the level and the waveform of the sounds being previewed). Read them from the message
        thread: positions in [count - size / 2, count) are safe to read. */
    struct PreviewScope
    {
        static constexpr int size = 1024;
        std::array<std::atomic<float>, size> samples {};
        std::atomic<uint32_t> count { 0 };
        float getSample (uint32_t position) const noexcept { return samples[position % size].load (std::memory_order_relaxed); }
        void write (const juce::AudioBuffer<float>& buffer, int numSamples) noexcept  // Audio thread
        {
            uint32_t position = count.load (std::memory_order_relaxed);
            const int numChannels = juce::jmax (1, juce::jmin (2, buffer.getNumChannels()));
            for (int i = 0; i < numSamples; ++i)
            {
                float sum = 0.0f;
                for (int ch = 0; ch < numChannels; ++ch)
                    sum += buffer.getSample (ch, i);
                samples[(position++) % size].store (sum / (float) numChannels, std::memory_order_relaxed);
            }
            count.store (position, std::memory_order_release);
        }
    };
    /** A preview being played: the name of its file (the downloaded previews are named "preview-<name in the URL>")
        and its scope. Message thread. */
    struct PlayingPreview
    {
        juce::String fileName;
        const PreviewScope* scope = nullptr;
    };
    std::vector<PlayingPreview> getPlayingPreviews() const;

    enum class PreviewState { idle, loading, playing, failed };
    /** Mutes the output (and previews). Can be called from any thread. */
    void setOutputMuted (bool muted) { outputMuted = muted; }
    bool isOutputMuted() const { return outputMuted.load(); }
    /** Native UI preferences (saved in the global settings, message thread): show the macros strip and the keyboard. */
    bool getShowMacros() const { return showMacros; }
    bool getShowKeyboard() const { return showKeyboard; }
    void setShowMacros (bool show) { showMacros = show; saveGlobalPersistentStateToFile(); }
    void setShowKeyboard (bool show) { showKeyboard = show; saveGlobalPersistentStateToFile(); }
    /** State of the last requested preview (message thread). */
    PreviewState getPreviewState() const;
    
    juce::SharedResourcePointer<DownloadPool> previewDownloadPool;
    DownloadPool::CancelFlag previewDownloadCancelFlag = DownloadPool::makeCancelFlag();
    bool previewFailed = false, previewLoading = false;
    
    /** Freesound searches of the "Search" tab (owned here so the results are kept when the editor is closed). */
    FreesoundSearch freesoundSearch;
    
    //==============================================================================
    // Information for UIs which is not part of the state ("volatile" state). Call from the message thread.
    struct VoiceInfo
    {
        bool active = false;
        juce::String soundUUID;  // UUID of the SourceSound being played
        juce::String firstSampleUUID;  // UUID of the first SOUND_SAMPLE of that sound (used by the web/Python UIs)
        float playPosition = -1.0f;  // Relative position (0-1) in the sound being played
    };
    std::vector<VoiceInfo> getVoicesInfo();
    /** MIDI from the UIs (message thread): the next audio block plays it. */
    void addMidiFromEditor (const juce::MidiMessage& message);
    
    //==============================================================================
    // Tempo: synced LFOs use the Ableton Link tempo (iPad, when Link is on), the host's tempo (plugins, when the host
    // provides it) or the global tempo setting. The audio processor sets the current tempo at each block.
    enum class TempoSource { internal = 0, host, link };
    void setBpm(double newBpm);  // Global tempo setting (message thread)
    double getGlobalBpm() const noexcept { return globalBpm.load(std::memory_order_relaxed); }
    void setCurrentTempo(double newBpm, TempoSource source) noexcept;
    void setCurrentBeatPosition(double beat) noexcept { sampler.setBeatPosition(beat); }  // Audio thread: host/Link beat at the start of the next block  // Audio thread (or message thread when audio is not running)
    double getCurrentBpm() const noexcept { return currentBpm.load(std::memory_order_relaxed); }
    /** Gain reduction of the compressor effect in the last block (dB, <= 0), for the UI's meter. */
    float getCompressorGainReductionDb() const noexcept { return sampler.getCompressorGainReductionDb(); }
    /** Levels (dBFS) at the input of the effects and of the compressor, for the FX visualizations. */
    float getFxInputLevelDb() const noexcept { return sampler.getFxInputLevelDb(); }
    float getCompressorInputLevelDb() const noexcept { return sampler.getCompressorInputLevelDb(); }
    /** Whether the current preset was modified since it was loaded or saved (message thread). Changes of runtime-only
        properties (downloads, loading) don't count. */
    bool isPresetModified() const noexcept { return presetModified; }
    TempoSource getTempoSource() const noexcept { return (TempoSource)tempoSource.load(std::memory_order_relaxed); }
    /** Calls callback (voiceIndex, voice) for each voice currently playing the sound with the given UUID (e.g. to
        read the history of its modulators). */
    void forEachVoicePlayingSound(const juce::String& soundUUID, const std::function<void(int, const SourceSamplerVoice&)>& callback);
    std::vector<float> getOutputLevels();
    /** Proportion (0..1, can exceed 1 when overloaded) of the time available for each audio block that the sampler
        takes to process it (smoothed). Any thread. */
    double getCpuLoad() const { return processLoad.getLoadAsProportion(); }

    /** Freesound login (see FreesoundAuth.h). */
    static bool isFreesoundLoginConfigured();
    static juce::String getFreesoundAuthorizeURL();
    bool isLoggedInToFreesound() const { return freesoundOauthAccessToken.get().isNotEmpty(); }
    /** The state to save in sessions and plugin states: without the Freesound account (it is in the global settings file). */
    juce::ValueTree getStateToSave() const;
    static const juce::Array<juce::Identifier>& getFreesoundAccountProperties();
    /** Sets the tokens and the username as a successful login does (message thread; also used by the tests). */
    void setFreesoundLogin (const FreesoundAuth::Tokens& tokens, const juce::String& username);
    // Macros (message thread unless noted): NUM_MACROS (16) values from 0 to 1 that set the sound parameters they are mapped to
    // (MIDI CC mappings with "CC numbers" from MACRO_CC_NUMBER_OFFSET), saved in the preset with their names
    float getMacroValue (int macroIndex) const;
    juce::String getMacroName (int macroIndex) const;  // Empty: automatic name (from the mappings, see the UI)
    /** Sets a macro's value and applies it to its mappings; notifyHost: also update the plugin parameter. */
    void setMacroValue (int macroIndex, float value, bool notifyHost = true);
    void applyFxMacroMappings (int macroIndex, float value);  // Message thread: sets the effects parameters the macro is mapped to
    void setMacroName (int macroIndex, const juce::String& name);
    /** From the plugin parameters (any thread): applied on the message thread (if the value changed). */
    void setMacroValueFromHost (int macroIndex, float value);
    /** Called when a macro's value changes from the sampler (UI, actions, preset loads), to update the plugin parameter. */
    std::function<void (int macroIndex, float value)> onMacroValueChanged;

    bool isQueryingSounds() const noexcept { return isQuerying.load(); }
    int getLastReceivedMidiNote() const noexcept { return lastReceivedMIDINoteNumber.load(); }
    int getLastReceivedMidiCC() const noexcept { return lastReceivedMIDIControllerNumber.load(); }
    
    /** Session autosave (used by the iOS standalone app, where the OS can kill the app at any time without giving
        it a chance to save). When enabled, the last saved session is restored (asynchronously) and the state is
        saved to the given file a couple of seconds after it changes. */
    void enableSessionAutosave (const juce::File& file);
    juce::File getSessionAutosaveFile() const { return sessionAutosaveFile; }
    void saveSessionNow();
    
    /** Preset import folder (used by the iOS standalone app, where the presets folder is in the app group container
        shared with the AUv3, which is not visible in the Files app). Preset files ("<index>.xml") copied to the import
        folder (which is visible in the Files app) are moved to the presets folder, replacing presets with the same
        index. The folder is checked now and then periodically. Does nothing if the folder is the presets folder. */
    void enablePresetImportFolder (const juce::File& folder);
    /** Rewrites old Freesound preview URLs in the preset files (done when the sampler is created). Returns the
        number of files changed. */
    int fixFreesoundPreviewURLsInPresetFiles();
    juce::File getPresetImportFolder() const { return presetImportFolder; }
    /** Moves valid preset files from the import folder to the presets folder. Returns the number of imported presets. */
    int importPresetsFromImportFolder();
    
    /** Runs the function in the message thread: synchronously if already in the message thread, asynchronously otherwise. */
    void runOnMessageThread (std::function<void(SourceSampler&)> fn);
    
protected:
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override;
    void valueTreeChildAdded (juce::ValueTree& parentTree, juce::ValueTree&) override;
    void valueTreeChildRemoved (juce::ValueTree& parentTree, juce::ValueTree&, int) override;
    /** Marks the preset as modified if the tree is (in) the preset and the property is not a runtime-only one. */
    void notePresetChange (const juce::ValueTree& tree, const juce::Identifier& property = {});
    bool presetModified = false;
    int presetLoadingDepth = 0;  // Changes while a preset loads don't count
    void valueTreeChildOrderChanged (juce::ValueTree& parentTree, int, int) override;
    void valueTreeParentChanged (juce::ValueTree&) override;

    
private:
    juce::AudioFormatManager audioFormatManager;
    SourceSamplerSynthesiser sampler;
    ServerInterface serverInterface;
    // Output levels: RMS per channel averaged over ~200ms, computed in the audio thread and read by UIs (lock free)
    std::atomic<bool> outputMuted { false };
    juce::SmoothedValue<float> outputGain { 1.0f };  // Audio thread (fades when muting/unmuting)
    static constexpr int maxMeteredChannels = 8;
    std::array<std::atomic<float>, maxMeteredChannels> outputRmsLevels {};
    std::array<float, maxMeteredChannels> outputMeanSquares {};  // Audio thread only
    float levelSmoothingCoefficient = 0.0f;  // Per-block smoothing factor (set in prepareToPlay)
    
    // Properties binded to state
    juce::CachedValue<int> globalMidiInChannel;
    juce::CachedValue<int> midiOutForwardsMidiIn;
    juce::CachedValue<juce::String> useOriginalFilesPreference;
    // Freesound login (see FreesoundAuth.h). The access token is in the state (freesoundOauthAccessToken, used for
    // downloads); the refresh token only in the global settings file. The UI shows the username and the status.
    juce::CachedValue<juce::String> freesoundUsername, freesoundLoginStatus;
    juce::String freesoundRefreshToken;
    juce::int64 freesoundTokenExpiresAt = 0;
    bool freesoundRequestInProgress = false;
    double lastFreesoundTokenCheckTime = 0.0;
    void loginToFreesound (const juce::String& pastedCode);
    void refreshFreesoundTokens();
    void logoutFromFreesound();
    juce::CachedValue<juce::String> freesoundOauthAccessToken;
    juce::CachedValue<bool> mpeEnabled;
    juce::CachedValue<int> mpePitchBendRange;
    juce::CachedValue<double> bpm;  // Global tempo setting (used when there is no external tempo)
    bool showMacros = true, showKeyboard = true;  // Native UI (see setShowMacros)
    std::atomic<double> globalBpm { SourceDefaults::bpm };  // Copy of bpm for the audio thread
    std::atomic<double> currentBpm { SourceDefaults::bpm };
    std::atomic<int> tempoSource { 0 };
    
    std::unique_ptr<SourceSoundList> sounds;
    std::unique_ptr<SourceSoundList> soundsOld;  // Used when sounds is replaced to not immediately delete all objects inside and give time for save deletion
    juce::CachedValue<juce::String> presetName;
    juce::CachedValue<int> numVoices;
    juce::CachedValue<int> noteLayoutType;
    juce::CachedValue<float> reverbRoomSize;
    juce::CachedValue<float> reverbDamping;
    juce::CachedValue<float> reverbWetLevel;
    juce::CachedValue<float> reverbDryLevel;
    juce::CachedValue<float> reverbWidth;
    juce::CachedValue<float> reverbFreezeMode;
    
    // Other "volatile" properties
    std::atomic<bool> isQuerying { false };
    juce::MidiBuffer midiFromEditor;  // Notes triggered from UIs, protected by midiFromEditorLock
    juce::SpinLock midiFromEditorLock;
    std::atomic<int> lastReceivedMIDIControllerNumber { -1 };
    std::atomic<int> lastReceivedMIDINoteNumber { -1 };
    std::atomic<bool> midiMessagesPresentInLastStateReport { false };
    double startTime;
    double lastTimeIsAliveWasSent = 0;
    bool aconnectWasRun = false;
    
    // State sync stuff
    bool oscSenderIsConnected = false;
    int stateUpdateID = 0;
    juce::OSCSender oscSender;  // Used to send state updates to glue app
    void sendOSCMessage(const juce::OSCMessage& message);
    void sendWSMessage(const juce::OSCMessage& message);
    
    // The next two objects are to preview sounds independently of the sampler
    std::unique_ptr<juce::AudioFormatReaderSource> readerSource;
    
    // Polyphonic previews (to audition sounds quickly, e.g. hovering them in the map)
    struct HoverPreview
    {
        std::unique_ptr<juce::AudioFormatReaderSource> reader;  // Declared first: the transport (which uses it) is destroyed first
        juce::AudioTransportSource transport;
        double startTime = 0.0;
        juce::String fileName;  // Message thread
        std::unique_ptr<PreviewScope> scope = std::make_unique<PreviewScope>();  // On the heap: the sampler is kept small
    };
    std::unique_ptr<PreviewScope> mainPreviewScope = std::make_unique<PreviewScope>();
    juce::AudioProcessLoadMeasurer processLoad;
    std::array<HoverPreview, 10> hoverPreviews;
    juce::AudioBuffer<float> hoverPreviewBuffer;  // Audio thread
    DownloadPool::CancelFlag hoverPreviewDownloadsCancelFlag = DownloadPool::makeCancelFlag();
    /** Opens the file in a background thread (MP3 readers scan the whole file) and then plays it (message thread). */
    void startHoverPreview(const juce::File& file);
    void playHoverPreviewReader(std::unique_ptr<juce::AudioFormatReader> reader, const juce::String& fileName);  // Message thread
    juce::ThreadPool hoverPreviewReaders { juce::ThreadPoolOptions{}.withThreadName ("Hover previews").withNumberOfThreads (1) };
    int hoverPreviewGeneration = 0;  // Message thread: incremented when previews are stopped (pending ones don't start)
    juce::AudioTransportSource transportSource;
    
    // Session autosave
    juce::File sessionAutosaveFile;
    bool sessionNeedsSaving = false;
    juce::File presetImportFolder;
    double lastPresetImportCheckTime = 0.0;
    double lastStateChangeTime = 0.0;
    
    // MIDI CC mappings and program changes received in the audio thread are applied here (message thread)
    void processPendingControlEvents();
    juce::TimedCallback controlEventsTimer { [this] { processPendingControlEvents(); } };
    std::array<std::atomic<float>, NUM_MACROS> macroValuesFromHost;  // -1: nothing pending
    
    // Other
    juce::CriticalSection soundDeleteLock;
    bool loadedPresetAtElkStartup = false;
    double sampleRate = 44100.0;
    int blockSize = 512;
    int numberOfChannels = 2;

    //==============================================================================
    JUCE_DECLARE_WEAK_REFERENCEABLE (SourceSampler)
    juce::WeakReference<SourceSampler> weakThis;  // Created in the message thread so it can be safely copied from other threads
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SourceSampler)
};
