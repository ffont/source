/*
  ==============================================================================

    SourceSamplerSound.cpp
    Created: 23 Mar 2022 1:38:02pm
    Author:  Frederic Font Corbera

  ==============================================================================
*/

#include "SourceSamplerSound.h"
#include "SourceSamplerVoice.h"
#include "SourceSamplerSynthesiser.h"
#include "SourceParameters.h"
#include "ModulationTargets.h"


SourceSamplerSound::SourceSamplerSound (const juce::ValueTree& _state,
                                        SourceSound* _sourceSoundPointer,
                                        std::unique_ptr<juce::AudioBuffer<float>> audioData,
                                        double _soundSampleRate,
                                        double _pluginSampleRate,
                                        int _pluginBlockSize)
    : stretchProcessorThread (*this),
      state(_state),
      soundSampleRate (_soundSampleRate),
      pluginSampleRate (_pluginSampleRate),
      pluginBlockSize (_pluginBlockSize)
{
    jassert (juce::MessageManager::getInstanceWithoutCreating() == nullptr || juce::MessageManager::getInstance()->isThisTheMessageThread());
    
    sourceSoundPointer = _sourceSoundPointer;
    bindState();
    
    if (audioData == nullptr){
        audioData = std::make_unique<juce::AudioBuffer<float>>(1, 1);
        audioData->clear();
    }
    
    // Playback data is initially the original data (no stretching)
    data = std::shared_ptr<const juce::AudioBuffer<float>> (std::move (audioData));
    playbackData = data;
    lengthInSamples = data->getNumSamples();
    
    // Add duration to state
    state.setProperty(SourceIDs::duration, getLengthInSeconds(), nullptr);
    
    // Manual slices of the sound
    setSliceTimes(sourceSoundPointer->getManualSlices());
    
    // Schedule pre-processing of audio data with stretch (so time stretching/pitch shifting is not computed in real time)
    // This does nothing if no stretching is needed
    setStretchParameters(getParameterFloat(SourceIDs::pitchShift), getParameterFloat(SourceIDs::timeStretch));
}

SourceSamplerSound::~SourceSamplerSound()
{
    stopTimer();
    stretchProcessorThread.stopThread(2000);
}

void SourceSamplerSound::bindState ()
{
    SourceHelpers::addPropertyWithDefaultValueIfNotExisting(state, SourceIDs::name, SourceDefaults::name);
    name.referTo(state, SourceIDs::name, nullptr);
    SourceHelpers::addPropertyWithDefaultValueIfNotExisting(state, SourceIDs::soundId, SourceDefaults::soundId);
    soundId.referTo(state, SourceIDs::soundId, nullptr);
    SourceHelpers::addPropertyWithDefaultValueIfNotExisting(state, SourceIDs::midiRootNote, SourceDefaults::midiRootNote);
    midiRootNote.referTo(state, SourceIDs::midiRootNote, nullptr);
    SourceHelpers::addPropertyWithDefaultValueIfNotExisting(state, SourceIDs::midiVelocityLayer, SourceDefaults::midiVelocityLayer);
    midiVelocityLayer.referTo(state, SourceIDs::midiVelocityLayer, nullptr);
    SourceHelpers::addPropertyWithDefaultValueIfNotExisting(state, SourceIDs::sampleStartPosition, SourceDefaults::sampleStartPosition);
    sampleStartPosition.referTo(state, SourceIDs::sampleStartPosition, nullptr);
    SourceHelpers::addPropertyWithDefaultValueIfNotExisting(state, SourceIDs::sampleEndPosition, SourceDefaults::sampleEndPosition);
    sampleEndPosition.referTo(state, SourceIDs::sampleEndPosition, nullptr);
    SourceHelpers::addPropertyWithDefaultValueIfNotExisting(state, SourceIDs::sampleLoopStartPosition, SourceDefaults::sampleLoopStartPosition);
    sampleLoopStartPosition.referTo(state, SourceIDs::sampleLoopStartPosition, nullptr);
    SourceHelpers::addPropertyWithDefaultValueIfNotExisting(state, SourceIDs::sampleLoopEndPosition, SourceDefaults::sampleLoopEndPosition);
    sampleLoopEndPosition.referTo(state, SourceIDs::sampleLoopEndPosition, nullptr);
    checkSampleSampleStartEndAndLoopPositions();
}

void SourceSamplerSound::timerCallback()
{
    // This timer only runs while there is a pending stretch processing job
    if (shouldProcessWithStretchAtTime < 0){
        stopTimer();
        return;
    }
    if ((juce::Time::getMillisecondCounterHiRes() > shouldProcessWithStretchAtTime) && !stretchProcessorThread.isThreadRunning()){
        shouldProcessWithStretchAtTime = -1.0;
        stopTimer();
        DBG("Pre-processing with stretch...");
        stretchProcessorThread.startThread(); // Runs preProcessAudioWithStretch() in thread
    }
}

void SourceSamplerSound::writeWaveformFileToDisk (const juce::AudioBuffer<float>& buffer, double sampleRate, const juce::File& outputLocation)
{
    if (buffer.getNumSamples() == 0 || sampleRate <= 0)
        return;
    
    // Write files with lower resolution as it will be enough for waveform visualization: mono, 8 bits, 16kHz
    const double outputSampleRate = 16000.0;
    const double ratio = sampleRate / outputSampleRate;
    const int numOutputSamples = juce::jmax (1, (int) (buffer.getNumSamples() / ratio));
    juce::AudioBuffer<float> downsampled (1, numOutputSamples);
    const float* in = buffer.getReadPointer (0);
    float* out = downsampled.getWritePointer (0);
    for (int i = 0; i < numOutputSamples; ++i)
        out[i] = in[juce::jmin (buffer.getNumSamples() - 1, (int) (i * ratio))];
    
    outputLocation.deleteFile();
    juce::WavAudioFormat format;
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (outputLocation);
    auto options = juce::AudioFormatWriterOptions{}.withSampleRate (outputSampleRate)
                                                   .withNumChannels (1)
                                                   .withBitsPerSample (8);
    if (auto writer = format.createWriterFor (stream, options))
        writer->writeFromAudioSampleBuffer (downsampled, 0, downsampled.getNumSamples());
}

void SourceSamplerSound::preProcessAudioWithStretch()
{
    // Runs in the stretch processor thread. Computes the new buffer without touching the one being used for playback,
    // and then swaps buffers under the playback lock (which voices hold while rendering).
    computingTimeStretch = true;
    const float timeStretchRatio = nextTimeStretchRatio.load();
    const float pitchShiftSemitones = nextPitchShiftSemitones.load();
    
    std::shared_ptr<const juce::AudioBuffer<float>> newPlaybackData;
    if ((timeStretchRatio != 1.0f) || (pitchShiftSemitones != 0.0f)){
        // Compute stretched version of audio into a new buffer
        const int newStretchedBufferNumSamples = juce::jmax (1, int(timeStretchRatio * data->getNumSamples()));
        auto stretched = std::make_shared<juce::AudioBuffer<float>>(data->getNumChannels(), newStretchedBufferNumSamples);
        stretch.configure(data->getNumChannels(), (int)(soundSampleRate * 0.1), (int)(soundSampleRate * 0.04));
        stretch.reset();
        stretch.setTransposeSemitones(pitchShiftSemitones);
        stretch.process(data->getArrayOfReadPointers(), data->getNumSamples(), stretched->getArrayOfWritePointers(), stretched->getNumSamples());
        newPlaybackData = stretched;
    } else {
        // If the stretching parameters are to leave the sound as it is, then we just use the original audio data
        newPlaybackData = data;
    }
    
    {
        const juce::SpinLock::ScopedLockType sl (playbackDataLock);
        std::swap (playbackData, newPlaybackData);
        lengthInSamples = playbackData->getNumSamples();
    }
    // The old buffer (now in newPlaybackData) gets released here, outside the lock and outside the audio thread
    newPlaybackData.reset();
    computingTimeStretch = false;
}

void SourceSamplerSound::setStretchParameters(float newPitchShiftSemitones, float newTimeStretchRatio) {
    newTimeStretchRatio = juce::jlimit (0.1f, maxTimeStretchRatio, newTimeStretchRatio);
    if (newTimeStretchRatio == appliedTimeStretchRatio && newPitchShiftSemitones == appliedPitchShiftSemitones)
        return;  // Nothing to do
    appliedTimeStretchRatio = newTimeStretchRatio;
    appliedPitchShiftSemitones = newPitchShiftSemitones;
    nextTimeStretchRatio = newTimeStretchRatio;
    nextPitchShiftSemitones = newPitchShiftSemitones;
    // Debounce processing so we don't re-compute stretch on every slider movement
    shouldProcessWithStretchAtTime = juce::Time::getMillisecondCounterHiRes() + STRETCH_PROCESSING_TIME_DEBOUNCE_MS;
    if (!isTimerRunning())
        startTimer(SAMPLER_SOUND_TIMER_MS);
}

bool SourceSamplerSound::appliesToNote (int midiNoteNumber)
{
    // If sound is disabled, return false so new notes are not triggered
    return !sourceSoundPointer->isScheduledForDeletion() && getMappedMidiNotes()[midiNoteNumber];
}

bool SourceSamplerSound::appliesToVelocity (int midiVelocity)
{
    return midiVelocities[getCorrectedVelocity(midiVelocity)];
}

int SourceSamplerSound::getCorrectedVelocity(int midiVelocity)
{
    // Modified velocity value according to velSensitivity parameter (midiVelocity 0-127)
    return (int)std::round(127.0 * juce::jlimit(0.0, 1.0, std::pow((double)midiVelocity/127.0, getParameterFloat(SourceIDs::velSensitivity))));
}

float SourceSamplerSound::getCorrectedVelocity(float midiVelocity)
{
    // Modified velocity value according to velSensitivity parameter (midiVelocity 0.0-1.0)
    return (float)juce::jlimit(0.0, 1.0, std::pow((double)midiVelocity, getParameterFloat(SourceIDs::velSensitivity)));
}

bool SourceSamplerSound::appliesToChannel (int midiChannel)
{
    auto* mpeSynth = static_cast<SourceSamplerSynthesiser*>(sourceSoundPointer->getSampler());
    if (mpeSynth != nullptr && mpeSynth->isMpeEnabled()){
        // In MPE mode channels identify notes (not sounds), so all sounds respond to all channels
        juce::ignoreUnused(midiChannel);
        return true;
    }
    int soundMidiChannel = getParameterInt(SourceIDs::midiChannel);
    if (soundMidiChannel == 0){
        // use global channel (read from an atomic in the sampler: this is called from the audio thread)
        auto* synth = static_cast<SourceSamplerSynthesiser*>(sourceSoundPointer->getSampler());
        int globalMidiChannel = synth != nullptr ? synth->getGlobalMidiInChannel() : 0;
        return globalMidiChannel == 0 || globalMidiChannel == midiChannel;
    } else {
        // use the sound channel
        return soundMidiChannel == midiChannel;
    }
}

float SourceSamplerSound::getParameterFloat(juce::Identifier identifier){
    // Return parameters from the corresponding SourceSound object
    // For some parameters, first check if the SourceSamplerSound object has a special "override"
    if ((identifier == SourceIDs::startPosition) && (sampleStartPosition >= 0.0)){
        return sampleStartPosition;
    } else if ((identifier == SourceIDs::endPosition) && (sampleEndPosition >= 0.0)){
        return sampleEndPosition;
    } else if ((identifier == SourceIDs::loopStartPosition) && (sampleLoopStartPosition >= 0.0)){
        return sampleLoopStartPosition;
    } else if ((identifier == SourceIDs::loopEndPosition) && (sampleLoopEndPosition >= 0.0)){
        return sampleLoopEndPosition;
    }
    return sourceSoundPointer->getParameterFloat(identifier, false);
}

int SourceSamplerSound::getParameterInt(juce::Identifier identifier){
    return sourceSoundPointer->getParameterInt(identifier);
}

void SourceSamplerSound::setSampleStartEndAndLoopPositions(float start, float end, float loopStart, float loopEnd){
    sampleStartPosition = start;
    sampleEndPosition = end;
    sampleLoopStartPosition = loopStart;
    sampleLoopEndPosition = loopEnd;
    checkSampleSampleStartEndAndLoopPositions();
}

void SourceSamplerSound::checkSampleSampleStartEndAndLoopPositions(){
    // Check that start/end/loop times are "in order". Because these parameters are optional and can be set to -1.0 if the global
    // SourceSound value should be taken instead of the "local" sample value, we can not ensure 100% that parameters will always be
    // "in order" as we should compare also with SourceSound's values. Doing that would complicate the logic too much so we decided
    // not to do it. In worst case scenario, badly configured sample start/end/loop times will result in sound not being audible (which
    // also kind of makes sense)
    if ((sampleEndPosition >= 0.0) && (sampleStartPosition >= 0.0) && (sampleEndPosition < sampleStartPosition)) {
        sampleEndPosition = sampleStartPosition.get();
    }
    if ((sampleLoopStartPosition >= 0.0) && (sampleStartPosition >= 0.0) && (sampleLoopStartPosition < sampleStartPosition)){
        sampleLoopStartPosition = sampleStartPosition.get();
    }
    if ((sampleLoopEndPosition >= 0.0) && (sampleEndPosition >= 0.0) && (sampleLoopEndPosition > sampleEndPosition)){
        sampleLoopEndPosition = sampleEndPosition.get();
    }
    if ((sampleLoopStartPosition >= 0.0) && (sampleLoopEndPosition >= 0.0) && (sampleLoopStartPosition > sampleLoopEndPosition)){
        sampleLoopStartPosition = sampleLoopEndPosition.get();
    }
}

int SourceSamplerSound::getLengthInSamples(){
    return lengthInSamples;
}

float SourceSamplerSound::getLengthInSeconds(){
    return (float)getLengthInSamples()/soundSampleRate;
}

int SourceSamplerSound::getNumberOfMappedMidiNotes()
{
    return getMappedMidiNotes().countNumberOfSetBits();
}

juce::BigInteger SourceSamplerSound::getMappedMidiNotes()
{
    return midiNotes;
}

void SourceSamplerSound::setMappedMidiNotes(juce::BigInteger newMappedMidiNotes)
{
    midiNotes = newMappedMidiNotes;
}

int SourceSamplerSound::getMidiRootNote()
{
    return midiRootNote.get();
}

void SourceSamplerSound::setMidiRootNote(int newRootNote)
{
    midiRootNote = newRootNote;
}

int SourceSamplerSound::getMidiVelocityLayer()
{
    return midiVelocityLayer.get();
}

void SourceSamplerSound::setMappedVelocities(juce::BigInteger newMappedVelocities)
{
    midiVelocities = newMappedVelocities;
}

void SourceSamplerSound::setSliceTimes(const std::vector<float>& times){
    // Times are relative to the original audio: store them as positions (0..1), which also work with the stretched
    // playback data (whose length can be different)
    const double duration = soundSampleRate > 0.0 && data != nullptr ? (double)data->getNumSamples() / soundSampleRate : 0.0;
    std::vector<float> positions;
    if (duration > 0.0){
        for (auto t: times){
            const float position = (float)((double)t / duration);
            if (position > 0.0f && position < 1.0f)
                positions.push_back(position);
        }
        std::sort(positions.begin(), positions.end());
    }
    const juce::SpinLock::ScopedLockType lock (playbackDataLock);
    slicePositions.swap(positions);  // The old vector is freed outside the lock (when positions goes out of scope)
}

// --------------------------------------------------------------------------------------------

bool SourceSamplerSound::isScheduledForDeletion() {
    return willBeDeleted;
}

void SourceSamplerSound::scheduleSampleSoundDeletion(){
    // Note that the deletion mechanism here is a bit simpler compared to that of SourceSound. This is because the stopping of
    // all the voices currently playing shat SourceSamplerSound will be done in the SourceSound method that is used to shcedule the
    // deletion of a SourceSampleSound (and that will in its turn call this method)
    willBeDeleted = true;
    scheduledForDeletionTime = juce::Time::getMillisecondCounterHiRes();
}

bool SourceSamplerSound::shouldBeDeleted(){
    return isScheduledForDeletion() && ((juce::Time::getMillisecondCounterHiRes() - scheduledForDeletionTime) > SAFE_SOUND_DELETION_TIME_MS);
}


//==============================================================================


SourceSound::SourceSound (const juce::ValueTree& _state,
             std::function<GlobalContextStruct()> globalContextGetter): state(_state), soundLoaderThread (*this)
{
    weakThis = this;
    getGlobalContext = globalContextGetter;
    sampler = getGlobalContext().sampler;
    bindState();
    
    // Trigger the loading of sounds (downloads + decoding happen asynchronously)
    startLoading();
}

SourceSound::~SourceSound ()
{
    downloadPool->cancel(downloadsCancelFlag);  // Cancels pending downloads (without waiting for them)
    soundLoaderThread.stopThread(20000);
}

void SourceSound::bindState ()
{
    convertLegacyModulationParameters(state);  // Presets made with older versions
    mutedFlag.store((bool)state.getProperty(SourceIDs::muted, false));
    SourceHelpers::addPropertyWithDefaultValueIfNotExisting(state, SourceIDs::willBeDeleted, SourceDefaults::willBeDeleted);
    willBeDeleted.referTo(state, SourceIDs::willBeDeleted, nullptr);
    SourceHelpers::addPropertyWithDefaultValueIfNotExisting(state, SourceIDs::allSoundsLoaded, SourceDefaults::allSoundsLoaded);
    allSoundsLoaded.referTo(state, SourceIDs::allSoundsLoaded, nullptr);
    SourceHelpers::addPropertyWithDefaultValueIfNotExisting(state, SourceIDs::midiNotes, SourceDefaults::midiNotes);
    midiNotesAsString.referTo(state, SourceIDs::midiNotes, nullptr);
    
    // --> Start auto-generated code C
    SourceHelpers::addPropertyWithDefaultValueIfNotExisting(state, SourceIDs::launchMode, SourceDefaults::launchMode);
    launchMode.referTo(state, SourceIDs::launchMode, nullptr, SourceDefaults::launchMode);
    SourceHelpers::addPropertyWithDefaultValueIfNotExisting(state, SourceIDs::startPosition, SourceDefaults::startPosition);
    startPosition.referTo(state, SourceIDs::startPosition, nullptr, SourceDefaults::startPosition);
    SourceHelpers::addPropertyWithDefaultValueIfNotExisting(state, SourceIDs::endPosition, SourceDefaults::endPosition);
    endPosition.referTo(state, SourceIDs::endPosition, nullptr, SourceDefaults::endPosition);
    SourceHelpers::addPropertyWithDefaultValueIfNotExisting(state, SourceIDs::loopStartPosition, SourceDefaults::loopStartPosition);
    loopStartPosition.referTo(state, SourceIDs::loopStartPosition, nullptr, SourceDefaults::loopStartPosition);
    SourceHelpers::addPropertyWithDefaultValueIfNotExisting(state, SourceIDs::loopEndPosition, SourceDefaults::loopEndPosition);
    loopEndPosition.referTo(state, SourceIDs::loopEndPosition, nullptr, SourceDefaults::loopEndPosition);
    SourceHelpers::addPropertyWithDefaultValueIfNotExisting(state, SourceIDs::loopXFadeNSamples, SourceDefaults::loopXFadeNSamples);
    loopXFadeNSamples.referTo(state, SourceIDs::loopXFadeNSamples, nullptr, SourceDefaults::loopXFadeNSamples);
    SourceHelpers::addPropertyWithDefaultValueIfNotExisting(state, SourceIDs::reverse, SourceDefaults::reverse);
    reverse.referTo(state, SourceIDs::reverse, nullptr, SourceDefaults::reverse);
    SourceHelpers::addPropertyWithDefaultValueIfNotExisting(state, SourceIDs::noteMappingMode, SourceDefaults::noteMappingMode);
    noteMappingMode.referTo(state, SourceIDs::noteMappingMode, nullptr, SourceDefaults::noteMappingMode);
    SourceHelpers::addPropertyWithDefaultValueIfNotExisting(state, SourceIDs::numSlices, SourceDefaults::numSlices);
    numSlices.referTo(state, SourceIDs::numSlices, nullptr, SourceDefaults::numSlices);
    SourceHelpers::addPropertyWithDefaultValueIfNotExisting(state, SourceIDs::playheadPosition, SourceDefaults::playheadPosition);
    playheadPosition.referTo(state, SourceIDs::playheadPosition, nullptr, SourceDefaults::playheadPosition);
    SourceHelpers::addPropertyWithDefaultValueIfNotExisting(state, SourceIDs::freezePlayheadSpeed, SourceDefaults::freezePlayheadSpeed);
    freezePlayheadSpeed.referTo(state, SourceIDs::freezePlayheadSpeed, nullptr, SourceDefaults::freezePlayheadSpeed);
    SourceHelpers::addPropertyWithDefaultValueIfNotExisting(state, SourceIDs::filterCutoff, SourceDefaults::filterCutoff);
    filterCutoff.referTo(state, SourceIDs::filterCutoff, nullptr, SourceDefaults::filterCutoff);
    SourceHelpers::addPropertyWithDefaultValueIfNotExisting(state, SourceIDs::filterRessonance, SourceDefaults::filterRessonance);
    filterRessonance.referTo(state, SourceIDs::filterRessonance, nullptr, SourceDefaults::filterRessonance);
    SourceHelpers::addPropertyWithDefaultValueIfNotExisting(state, SourceIDs::filterType, SourceDefaults::filterType);
    filterType.referTo(state, SourceIDs::filterType, nullptr, SourceDefaults::filterType);
    SourceHelpers::addPropertyWithDefaultValueIfNotExisting(state, SourceIDs::filterKeyboardTracking, SourceDefaults::filterKeyboardTracking);
    filterKeyboardTracking.referTo(state, SourceIDs::filterKeyboardTracking, nullptr, SourceDefaults::filterKeyboardTracking);
    SourceHelpers::addPropertyWithDefaultValueIfNotExisting(state, SourceIDs::filterAttack, SourceDefaults::filterAttack);
    filterAttack.referTo(state, SourceIDs::filterAttack, nullptr, SourceDefaults::filterAttack);
    SourceHelpers::addPropertyWithDefaultValueIfNotExisting(state, SourceIDs::filterDecay, SourceDefaults::filterDecay);
    filterDecay.referTo(state, SourceIDs::filterDecay, nullptr, SourceDefaults::filterDecay);
    SourceHelpers::addPropertyWithDefaultValueIfNotExisting(state, SourceIDs::filterSustain, SourceDefaults::filterSustain);
    filterSustain.referTo(state, SourceIDs::filterSustain, nullptr, SourceDefaults::filterSustain);
    SourceHelpers::addPropertyWithDefaultValueIfNotExisting(state, SourceIDs::filterRelease, SourceDefaults::filterRelease);
    filterRelease.referTo(state, SourceIDs::filterRelease, nullptr, SourceDefaults::filterRelease);
    SourceHelpers::addPropertyWithDefaultValueIfNotExisting(state, SourceIDs::filterADSR2CutoffAmt, SourceDefaults::filterADSR2CutoffAmt);
    filterADSR2CutoffAmt.referTo(state, SourceIDs::filterADSR2CutoffAmt, nullptr, SourceDefaults::filterADSR2CutoffAmt);
    SourceHelpers::addPropertyWithDefaultValueIfNotExisting(state, SourceIDs::gain, SourceDefaults::gain);
    gain.referTo(state, SourceIDs::gain, nullptr, SourceDefaults::gain);
    SourceHelpers::addPropertyWithDefaultValueIfNotExisting(state, SourceIDs::attack, SourceDefaults::attack);
    attack.referTo(state, SourceIDs::attack, nullptr, SourceDefaults::attack);
    SourceHelpers::addPropertyWithDefaultValueIfNotExisting(state, SourceIDs::decay, SourceDefaults::decay);
    decay.referTo(state, SourceIDs::decay, nullptr, SourceDefaults::decay);
    SourceHelpers::addPropertyWithDefaultValueIfNotExisting(state, SourceIDs::sustain, SourceDefaults::sustain);
    sustain.referTo(state, SourceIDs::sustain, nullptr, SourceDefaults::sustain);
    SourceHelpers::addPropertyWithDefaultValueIfNotExisting(state, SourceIDs::release, SourceDefaults::release);
    release.referTo(state, SourceIDs::release, nullptr, SourceDefaults::release);
    SourceHelpers::addPropertyWithDefaultValueIfNotExisting(state, SourceIDs::pan, SourceDefaults::pan);
    pan.referTo(state, SourceIDs::pan, nullptr, SourceDefaults::pan);
    SourceHelpers::addPropertyWithDefaultValueIfNotExisting(state, SourceIDs::pitch, SourceDefaults::pitch);
    pitch.referTo(state, SourceIDs::pitch, nullptr, SourceDefaults::pitch);
    SourceHelpers::addPropertyWithDefaultValueIfNotExisting(state, SourceIDs::pitchBendRangeUp, SourceDefaults::pitchBendRangeUp);
    pitchBendRangeUp.referTo(state, SourceIDs::pitchBendRangeUp, nullptr, SourceDefaults::pitchBendRangeUp);
    SourceHelpers::addPropertyWithDefaultValueIfNotExisting(state, SourceIDs::pitchBendRangeDown, SourceDefaults::pitchBendRangeDown);
    pitchBendRangeDown.referTo(state, SourceIDs::pitchBendRangeDown, nullptr, SourceDefaults::pitchBendRangeDown);
    SourceHelpers::addPropertyWithDefaultValueIfNotExisting(state, SourceIDs::velSensitivity, SourceDefaults::velSensitivity);
    velSensitivity.referTo(state, SourceIDs::velSensitivity, nullptr, SourceDefaults::velSensitivity);
    SourceHelpers::addPropertyWithDefaultValueIfNotExisting(state, SourceIDs::midiChannel, SourceDefaults::midiChannel);
    midiChannel.referTo(state, SourceIDs::midiChannel, nullptr, SourceDefaults::midiChannel);
    SourceHelpers::addPropertyWithDefaultValueIfNotExisting(state, SourceIDs::pitchShift, SourceDefaults::pitchShift);
    pitchShift.referTo(state, SourceIDs::pitchShift, nullptr, SourceDefaults::pitchShift);
    SourceHelpers::addPropertyWithDefaultValueIfNotExisting(state, SourceIDs::timeStretch, SourceDefaults::timeStretch);
    timeStretch.referTo(state, SourceIDs::timeStretch, nullptr, SourceDefaults::timeStretch);
    // --> End auto-generated code C
    
    midiCCmappings = std::make_unique<MidiCCMappingList>(state);
    
    updateModulatorsSnapshot();
    
    // Slices of presets from versions before 1.1: numSlices 0 meant "slices from the onsets" (now the onsets become
    // the manual slices) and 1 "one slice per mapped note" (now that number of equal slices)
    if (!state.hasProperty(SourceIDs::slices)){
        std::vector<float> initialSlices;
        if (numSlices.get() == SLICE_MODE_MANUAL)
            initialSlices = SourceHelpers::cleanSliceTimes(getOnsetTimes());
        state.setProperty(SourceIDs::slices, SourceHelpers::formatSliceTimes(initialSlices), nullptr);
    }
    if (numSlices.get() == SLICE_MODE_AUTO_NNOTES)
        numSlices = juce::jlimit(2, 100, getNumberOfMappedMidiNotes());
}

std::vector<SourceSamplerSound*> SourceSound::getLinkedSourceSamplerSounds() {
    std::vector<SourceSamplerSound*> objects;
    for (int i=0; i<sampler->getNumSounds(); i++){
        auto* sourceSamplerSound = static_cast<SourceSamplerSound*>(sampler->getSound(i).get());
        if (sourceSamplerSound->getSourceSound() == this){
            objects.push_back(sourceSamplerSound);
        }
    }
    return objects;
}

SourceSamplerSound* SourceSound::getFirstLinkedSourceSamplerSound() {
    std::vector<SourceSamplerSound*> objects;
    for (int i=0; i<sampler->getNumSounds(); i++){
        auto* sourceSamplerSound = static_cast<SourceSamplerSound*>(sampler->getSound(i).get());
        if (sourceSamplerSound->getSourceSound() == this){
            return sourceSamplerSound;
        }
    }
    return nullptr;
}

SourceSamplerSound* SourceSound::getLinkedSourceSamplerSoundWithUUID(const juce::String& sourceSamplerSoundUUID) {
    for (int i=0; i<sampler->getNumSounds(); i++){
        auto* sourceSamplerSound = static_cast<SourceSamplerSound*>(sampler->getSound(i).get());
        if (sourceSamplerSound->getUUID() == sourceSamplerSoundUUID){
            return sourceSamplerSound;
        }
    }
    return nullptr;
}

// --------------------------------------------------------------------------------------------

juce::String SourceSound::getUUID() {
    return state.getProperty(SourceIDs::uuid).toString();
}

bool SourceSound::isScheduledForDeletion() {
    return willBeDeleted.get();
}

void SourceSound::scheduleSoundDeletion(){
    // Trigger stop all currently active notes for that sound and set timestamp so sound gets deleted async
    // Take the sampler lock so the audio thread is not rendering these voices while we stop them
    const juce::ScopedLock sl (static_cast<SourceSamplerSynthesiser*>(sampler)->getVoicesLock());
    for (int i=0; i<sampler->getNumVoices(); i++){
        auto* voice = sampler->getVoice(i);
        if (voice != nullptr){
            if (voice->isVoiceActive()){
                auto* currentlyPlayingSound = static_cast<SourceSamplerVoice*>(voice)->getCurrentlyPlayingSourceSamplerSound();
                if (currentlyPlayingSound != nullptr && currentlyPlayingSound->getSourceSound() == this){
                    voice->stopNote(0.0f, false);
                }
            }
        }
    }
    willBeDeleted = true;
    scheduledForDeletionTime = juce::Time::getMillisecondCounterHiRes();
}

bool SourceSound::shouldBeDeleted(){
    return isScheduledForDeletion() && ((juce::Time::getMillisecondCounterHiRes() - scheduledForDeletionTime) > SAFE_SOUND_DELETION_TIME_MS);
}

// --------------------------------------------------------------------------------------------

int SourceSound::getParameterInt(juce::Identifier identifier){
    // --> Start auto-generated code E
        if (identifier == SourceIDs::launchMode) { return launchMode.get(); }
        else if (identifier == SourceIDs::loopXFadeNSamples) { return loopXFadeNSamples.get(); }
        else if (identifier == SourceIDs::reverse) { return reverse.get(); }
        else if (identifier == SourceIDs::noteMappingMode) { return noteMappingMode.get(); }
        else if (identifier == SourceIDs::numSlices) { return numSlices.get(); }
        else if (identifier == SourceIDs::filterType) { return filterType.get(); }
        else if (identifier == SourceIDs::midiChannel) { return midiChannel.get(); }
        // --> End auto-generated code E
    jassertfalse; // No int parameter with this name
    return 0;
}

float SourceSound::getParameterFloat(juce::Identifier identifier, bool normed){
    // --> Start auto-generated code F
        if (identifier == SourceIDs::startPosition) { return !normed ? startPosition.get() : juce::jmap(startPosition.get(), 0.0f, 1.0f, 0.0f, 1.0f); }
        else if (identifier == SourceIDs::endPosition) { return !normed ? endPosition.get() : juce::jmap(endPosition.get(), 0.0f, 1.0f, 0.0f, 1.0f); }
        else if (identifier == SourceIDs::loopStartPosition) { return !normed ? loopStartPosition.get() : juce::jmap(loopStartPosition.get(), 0.0f, 1.0f, 0.0f, 1.0f); }
        else if (identifier == SourceIDs::loopEndPosition) { return !normed ? loopEndPosition.get() : juce::jmap(loopEndPosition.get(), 0.0f, 1.0f, 0.0f, 1.0f); }
        else if (identifier == SourceIDs::playheadPosition) { return !normed ? playheadPosition.get() : juce::jmap(playheadPosition.get(), 0.0f, 1.0f, 0.0f, 1.0f); }
        else if (identifier == SourceIDs::freezePlayheadSpeed) { return !normed ? freezePlayheadSpeed.get() : juce::jmap(freezePlayheadSpeed.get(), 1.0f, 5000.0f, 0.0f, 1.0f); }
        else if (identifier == SourceIDs::filterCutoff) { return !normed ? filterCutoff.get() : juce::jmap(filterCutoff.get(), 10.0f, 20000.0f, 0.0f, 1.0f); }
        else if (identifier == SourceIDs::filterRessonance) { return !normed ? filterRessonance.get() : juce::jmap(filterRessonance.get(), 0.0f, 1.0f, 0.0f, 1.0f); }
        else if (identifier == SourceIDs::filterKeyboardTracking) { return !normed ? filterKeyboardTracking.get() : juce::jmap(filterKeyboardTracking.get(), 0.0f, 1.0f, 0.0f, 1.0f); }
        else if (identifier == SourceIDs::filterAttack) { return !normed ? filterAttack.get() : juce::jmap(filterAttack.get(), 0.0f, 20.0f, 0.0f, 1.0f); }
        else if (identifier == SourceIDs::filterDecay) { return !normed ? filterDecay.get() : juce::jmap(filterDecay.get(), 0.0f, 20.0f, 0.0f, 1.0f); }
        else if (identifier == SourceIDs::filterSustain) { return !normed ? filterSustain.get() : juce::jmap(filterSustain.get(), 0.0f, 1.0f, 0.0f, 1.0f); }
        else if (identifier == SourceIDs::filterRelease) { return !normed ? filterRelease.get() : juce::jmap(filterRelease.get(), 0.0f, 20.0f, 0.0f, 1.0f); }
        else if (identifier == SourceIDs::filterADSR2CutoffAmt) { return !normed ? filterADSR2CutoffAmt.get() : juce::jmap(filterADSR2CutoffAmt.get(), 0.0f, 100.0f, 0.0f, 1.0f); }
        else if (identifier == SourceIDs::gain) { return !normed ? gain.get() : juce::jmap(gain.get(), -80.0f, 12.0f, 0.0f, 1.0f); }
        else if (identifier == SourceIDs::attack) { return !normed ? attack.get() : juce::jmap(attack.get(), 0.0f, 20.0f, 0.0f, 1.0f); }
        else if (identifier == SourceIDs::decay) { return !normed ? decay.get() : juce::jmap(decay.get(), 0.0f, 20.0f, 0.0f, 1.0f); }
        else if (identifier == SourceIDs::sustain) { return !normed ? sustain.get() : juce::jmap(sustain.get(), 0.0f, 1.0f, 0.0f, 1.0f); }
        else if (identifier == SourceIDs::release) { return !normed ? release.get() : juce::jmap(release.get(), 0.0f, 20.0f, 0.0f, 1.0f); }
        else if (identifier == SourceIDs::pan) { return !normed ? pan.get() : juce::jmap(pan.get(), -1.0f, 1.0f, 0.0f, 1.0f); }
        else if (identifier == SourceIDs::pitch) { return !normed ? pitch.get() : juce::jmap(pitch.get(), -36.0f, 36.0f, 0.0f, 1.0f); }
        else if (identifier == SourceIDs::pitchBendRangeUp) { return !normed ? pitchBendRangeUp.get() : juce::jmap(pitchBendRangeUp.get(), 0.0f, 36.0f, 0.0f, 1.0f); }
        else if (identifier == SourceIDs::pitchBendRangeDown) { return !normed ? pitchBendRangeDown.get() : juce::jmap(pitchBendRangeDown.get(), 0.0f, 36.0f, 0.0f, 1.0f); }
        else if (identifier == SourceIDs::velSensitivity) { return !normed ? velSensitivity.get() : juce::jmap(velSensitivity.get(), 0.0f, 6.0f, 0.0f, 1.0f); }
        else if (identifier == SourceIDs::pitchShift) { return !normed ? pitchShift.get() : juce::jmap(pitchShift.get(), -36.0f, 36.0f, 0.0f, 1.0f); }
        else if (identifier == SourceIDs::timeStretch) { return !normed ? timeStretch.get() : juce::jmap(timeStretch.get(), 0.1f, 4.0f, 0.0f, 1.0f); }
        // --> End auto-generated code F
    jassertfalse; // No float parameter with this name
    return 0.0f;
}

void SourceSound::setParameterByNameFloat(juce::Identifier identifier, float value, bool normed){
    // --> Start auto-generated code B
        if (identifier == SourceIDs::startPosition) { startPosition = !normed ? juce::jlimit(0.0f, 1.0f, value) : juce::jmap(value, 0.0f, 1.0f); }
        else if (identifier == SourceIDs::endPosition) { endPosition = !normed ? juce::jlimit(0.0f, 1.0f, value) : juce::jmap(value, 0.0f, 1.0f); }
        else if (identifier == SourceIDs::loopStartPosition) { loopStartPosition = !normed ? juce::jlimit(0.0f, 1.0f, value) : juce::jmap(value, 0.0f, 1.0f); }
        else if (identifier == SourceIDs::loopEndPosition) { loopEndPosition = !normed ? juce::jlimit(0.0f, 1.0f, value) : juce::jmap(value, 0.0f, 1.0f); }
        else if (identifier == SourceIDs::playheadPosition) { playheadPosition = !normed ? juce::jlimit(0.0f, 1.0f, value) : juce::jmap(value, 0.0f, 1.0f); }
        else if (identifier == SourceIDs::freezePlayheadSpeed) { freezePlayheadSpeed = !normed ? juce::jlimit(1.0f, 5000.0f, value) : juce::jmap(value, 1.0f, 5000.0f); }
        else if (identifier == SourceIDs::filterCutoff) { filterCutoff = !normed ? juce::jlimit(10.0f, 20000.0f, value) : juce::jmap(value, 10.0f, 20000.0f); }
        else if (identifier == SourceIDs::filterRessonance) { filterRessonance = !normed ? juce::jlimit(0.0f, 1.0f, value) : juce::jmap(value, 0.0f, 1.0f); }
        else if (identifier == SourceIDs::filterKeyboardTracking) { filterKeyboardTracking = !normed ? juce::jlimit(0.0f, 1.0f, value) : juce::jmap(value, 0.0f, 1.0f); }
        else if (identifier == SourceIDs::filterAttack) { filterAttack = !normed ? juce::jlimit(0.0f, 20.0f, value) : juce::jmap(value, 0.0f, 20.0f); }
        else if (identifier == SourceIDs::filterDecay) { filterDecay = !normed ? juce::jlimit(0.0f, 20.0f, value) : juce::jmap(value, 0.0f, 20.0f); }
        else if (identifier == SourceIDs::filterSustain) { filterSustain = !normed ? juce::jlimit(0.0f, 1.0f, value) : juce::jmap(value, 0.0f, 1.0f); }
        else if (identifier == SourceIDs::filterRelease) { filterRelease = !normed ? juce::jlimit(0.0f, 20.0f, value) : juce::jmap(value, 0.0f, 20.0f); }
        else if (identifier == SourceIDs::filterADSR2CutoffAmt) { filterADSR2CutoffAmt = !normed ? juce::jlimit(0.0f, 100.0f, value) : juce::jmap(value, 0.0f, 100.0f); }
        else if (identifier == SourceIDs::gain) { gain = !normed ? juce::jlimit(-80.0f, 12.0f, value) : juce::jmap(value, -80.0f, 12.0f); }
        else if (identifier == SourceIDs::attack) { attack = !normed ? juce::jlimit(0.0f, 20.0f, value) : juce::jmap(value, 0.0f, 20.0f); }
        else if (identifier == SourceIDs::decay) { decay = !normed ? juce::jlimit(0.0f, 20.0f, value) : juce::jmap(value, 0.0f, 20.0f); }
        else if (identifier == SourceIDs::sustain) { sustain = !normed ? juce::jlimit(0.0f, 1.0f, value) : juce::jmap(value, 0.0f, 1.0f); }
        else if (identifier == SourceIDs::release) { release = !normed ? juce::jlimit(0.0f, 20.0f, value) : juce::jmap(value, 0.0f, 20.0f); }
        else if (identifier == SourceIDs::pan) { pan = !normed ? juce::jlimit(-1.0f, 1.0f, value) : juce::jmap(value, -1.0f, 1.0f); }
        else if (identifier == SourceIDs::pitch) { pitch = !normed ? juce::jlimit(-36.0f, 36.0f, value) : juce::jmap(value, -36.0f, 36.0f); }
        else if (identifier == SourceIDs::pitchBendRangeUp) { pitchBendRangeUp = !normed ? juce::jlimit(0.0f, 36.0f, value) : juce::jmap(value, 0.0f, 36.0f); }
        else if (identifier == SourceIDs::pitchBendRangeDown) { pitchBendRangeDown = !normed ? juce::jlimit(0.0f, 36.0f, value) : juce::jmap(value, 0.0f, 36.0f); }
        else if (identifier == SourceIDs::velSensitivity) { velSensitivity = !normed ? juce::jlimit(0.0f, 6.0f, value) : juce::jmap(value, 0.0f, 6.0f); }
        else if (identifier == SourceIDs::pitchShift) { pitchShift = !normed ? juce::jlimit(-36.0f, 36.0f, value) : juce::jmap(value, -36.0f, 36.0f); }
        else if (identifier == SourceIDs::timeStretch) { timeStretch = !normed ? juce::jlimit(0.1f, 4.0f, value) : juce::jmap(value, 0.1f, 4.0f); }
        // --> End auto-generated code B
    else { DBG("No float parameter with name " << identifier.toString()); return; }
    
    // Do some checking of start/end loop start/end positions to make sure we don't do anything wrong
    if (endPosition < startPosition) {
        endPosition = startPosition.get();
    }
    if (loopStartPosition < startPosition){
        loopStartPosition = startPosition.get();
    }
    if (loopEndPosition > endPosition){
        loopEndPosition = endPosition.get();
    }
    if (loopStartPosition > loopEndPosition){
        loopStartPosition = loopEndPosition.get();
    }
    
    // If setting pitch shift/time stretch properties, also trigger re pre-processing of audio data
    if ((identifier == SourceIDs::pitchShift) || (identifier == SourceIDs::timeStretch)) {
        for (auto sourceSamplerSound: getLinkedSourceSamplerSounds()){
            sourceSamplerSound->setStretchParameters(pitchShift, timeStretch);
        }
    }
}

void SourceSound::setParameterByNameInt(juce::Identifier identifier, int value){
    // --> Start auto-generated code D
        if (identifier == SourceIDs::launchMode) { launchMode = juce::jlimit(0, 4, value); }
        else if (identifier == SourceIDs::loopXFadeNSamples) { loopXFadeNSamples = juce::jlimit(10, 100000, value); }
        else if (identifier == SourceIDs::reverse) { reverse = juce::jlimit(0, 1, value); }
        else if (identifier == SourceIDs::noteMappingMode) { noteMappingMode = juce::jlimit(0, 3, value); }
        else if (identifier == SourceIDs::numSlices) { numSlices = juce::jlimit(0, 100, value); }
        else if (identifier == SourceIDs::filterType) { filterType = juce::jlimit(0, 2, value); }
        else if (identifier == SourceIDs::midiChannel) { midiChannel = juce::jlimit(0, 16, value); }
        // --> End auto-generated code D
    else { DBG("No int parameter with name " << identifier.toString()); return; }
}

juce::BigInteger SourceSound::getMappedMidiNotes(){
    // Returns the MIDI notes of the Sound (note that individual SourceSamplerSound(s) might have different assingments depending on root note)
    juce::BigInteger midiNotes;
    midiNotes.parseString(midiNotesAsString.get(), 16);
    return midiNotes;
}

int SourceSound::getNumberOfMappedMidiNotes(){
    // Get the mapped midi notes of the first sound
    return getMappedMidiNotes().countNumberOfSetBits();
}

void SourceSound::setMappedMidiNotes(juce::BigInteger newMappedMidiNotes){
    // Save the new midi notes in the Sound state
    midiNotesAsString = newMappedMidiNotes.toString(16);
    
    // Recalculate all assigned midi notes for the different SourceSamplerSound based on their root note
    assignMidiNotesAndVelocityToSourceSamplerSounds();
}

int closest(std::vector<int> const& vec, int value) {
    int minDistancePosition = 0;
    int minDistance = 9999;
    for (int i=0; i<vec.size(); i++){
        int distance = std::abs(vec[i] - value);
        if (distance < minDistance){
            minDistancePosition = i;
            minDistance = distance;
        }
    }
    return vec[minDistancePosition];
}

void SourceSound::assignMidiNotesAndVelocityToSourceSamplerSounds(){
    // 1) Assign each of the midi notes of the SourceSound to the closest root note from linked SourceSamplerSound(s)
    
    // Collect all available root notes
    std::vector<int> sourceSamplerSoundRootNotes = {};
    for (auto sourceSamplerSound: getLinkedSourceSamplerSounds()){
        sourceSamplerSoundRootNotes.push_back(sourceSamplerSound->getMidiRootNote());
    }
    
    // Iterate SourceSamplerSound(s) and assign midiNotes closer to their root note (only from those notes already assigned to SourceSound)
    juce::BigInteger sourceSoundMidiNotes = getMappedMidiNotes();
    for (auto sourceSamplerSound: getLinkedSourceSamplerSounds()){
        juce::BigInteger midiNotesForSourceSamplerSound = 0;
        for (int i=0; i<128; i++){
            if (sourceSoundMidiNotes[i] == true){
                if (closest(sourceSamplerSoundRootNotes, i) == sourceSamplerSound->getMidiRootNote()){
                    midiNotesForSourceSamplerSound.setBit(i);
                }
            }
        }
        sourceSamplerSound->setMappedMidiNotes(midiNotesForSourceSamplerSound);
    }
    
    // 2) Assign midi velocities
    
    // For each different root note, see how many velocity layers there are
    for (auto rootNote: sourceSamplerSoundRootNotes){
        std::vector<int> rootNoteVelocityLayers = {};  // Will store all distinct velocity layers for every root note
        for (auto sourceSamplerSound: getLinkedSourceSamplerSounds()){
            if (sourceSamplerSound->getMidiRootNote() == rootNote){
                int sourceSamplerSoundVelocityLayer = sourceSamplerSound->getMidiVelocityLayer();
                if (std::find(rootNoteVelocityLayers.begin(), rootNoteVelocityLayers.end(), sourceSamplerSoundVelocityLayer) == rootNoteVelocityLayers.end()) {
                    // If SourceSamplerSound's velocity layer not yet added to velocityLayers, add it now
                    rootNoteVelocityLayers.push_back(sourceSamplerSoundVelocityLayer);
                }
            }
        }
        if (rootNoteVelocityLayers.size() == 1){
            // If there's only one velocity layer, then the SourceSamplerSound(s) for that root note respond to all velocities (there should be only one)
            juce::BigInteger midiVelocities = 0;
            midiVelocities.setRange(0, 128, true);
            for (auto sourceSamplerSound: getLinkedSourceSamplerSounds()){
                if (sourceSamplerSound->getMidiRootNote() == rootNote){
                    sourceSamplerSound->setMappedVelocities(midiVelocities);
                }
            }
        } else {
            // If there are different velocity layers, then compute different midiVelocities for every SourceSamplerSound/rootNote and assign
            // velocity layers should be integer numbers starting from 0 and up to the number of available layers
            std::sort(rootNoteVelocityLayers.begin(), rootNoteVelocityLayers.end());
            int numLayers = (int)rootNoteVelocityLayers.size();
            int numVelocitiesPerLayer = 128 / numLayers;
            for (int i=0; i<numLayers; i++){
                juce::BigInteger midiVelocities = 0;
                int bitRangeStart = i * numVelocitiesPerLayer ;
                int numBitsToSet = numVelocitiesPerLayer;
                if (i == numLayers - 1){
                    // If this is the last layer, make sure numBitsToSet is calculated so that we use the full velocity scale (up to 127)
                    numBitsToSet = 128 - bitRangeStart;
                }
                midiVelocities.setRange(bitRangeStart, numBitsToSet, true);
                int n= 0;
                for (auto sourceSamplerSound: getLinkedSourceSamplerSounds()){
                    if ((sourceSamplerSound->getMidiRootNote() == rootNote) && (sourceSamplerSound->getMidiVelocityLayer() == rootNoteVelocityLayers[i])){
                        // Assign the computed midi velocities to SourceSamplerSound(s) with that root note and velocity layer (there should be only one)
                        sourceSamplerSound->setMappedVelocities(midiVelocities);
                        n+=1;
                    }
                }
            }
        }
    }
}

void SourceSound::setMidiRootNote(int newMidiRootNote){
    if (getLinkedSourceSamplerSounds().size() == 0){
        // If sound has not yer any liked SourceSamplerSound objects, set midi property to thge first SOUND_SAMPLE in the sound's state
        auto firstSourceSamplerSoundState = state.getChild(0);
        if (firstSourceSamplerSoundState.isValid()){
            firstSourceSamplerSoundState.setProperty(SourceIDs::midiRootNote, newMidiRootNote, nullptr);
        }
    } else if (getLinkedSourceSamplerSounds().size() == 1) {
        // If sound already has a SourceSamplerSound object created, set the midi root note (to the first only)
        getFirstLinkedSourceSamplerSound()->setMidiRootNote(newMidiRootNote);
    } else {
        // If the sound has more than one SourceSamplerSound, no root note is updated as we don't know which sound should be updated
    }
}

int SourceSound::getMidiNoteFromFirstSourceSamplerSound(){
    // Get the midi root note of the first SourceSamplerSound form the linked object if already exists, or from the state (useful if SourceSamplerSound objects have not yet been created)
    if (getLinkedSourceSamplerSounds().size() == 0){
        auto firstSourceSamplerSoundState = state.getChild(0);
        if (firstSourceSamplerSoundState.isValid()){
            return firstSourceSamplerSoundState.getProperty(SourceIDs::midiRootNote, SourceDefaults::midiRootNote);
        }
    } else {
        return getFirstLinkedSourceSamplerSound()->getMidiRootNote();
    }
    return SourceDefaults::midiRootNote;
}

// ------------------------------------------------------------------------------------------------

std::vector<float> SourceSound::getManualSlices() const{
    return SourceHelpers::parseSliceTimes(state.getProperty(SourceIDs::slices).toString());
}

void SourceSound::setManualSlices(std::vector<float> times){
    times = SourceHelpers::cleanSliceTimes(times, 0.0005f);
    state.setProperty(SourceIDs::slices, SourceHelpers::formatSliceTimes(times), nullptr);
    for (auto* samplerSound: getLinkedSourceSamplerSounds())
        samplerSound->setSliceTimes(times);
}

std::vector<float> SourceSound::getOnsetTimes() const{
    std::vector<float> onsets;
    const auto onsetsState = state.getChildWithName(SourceIDs::SOUND_SAMPLE).getChildWithName(SourceIDs::ANALYSIS).getChildWithName(SourceIDs::onsets);
    for (const auto& onset: onsetsState)
        onsets.push_back((float)onset.getProperty(SourceIDs::onsetTime, 0.0f));
    return onsets;
}

void SourceSound::setSlicesFromOnsets(){
    // Onsets at the very start of the sound would make empty slices
    setManualSlices(SourceHelpers::cleanSliceTimes(getOnsetTimes()));
}

// ------------------------------------------------------------------------------------------------

void SourceSound::setMuted(bool shouldBeMuted){
    state.setProperty(SourceIDs::muted, shouldBeMuted, nullptr);
    mutedFlag.store(shouldBeMuted);
}

int SourceSound::getNumModulators() const{
    int count = 0;
    for (const auto& child: state)
        count += child.hasType(SourceIDs::MODULATOR) ? 1 : 0;
    return count;
}

int SourceSound::getNumMidiCCMappings() const{
    int count = 0;
    for (const auto& child: state)
        count += child.hasType(SourceIDs::MIDI_CC_MAPPING) ? 1 : 0;
    return count;
}

void SourceSound::addOrEditMidiMapping(juce::String uuid, int ccNumber, juce::String parameterName, float minRange, float maxRange){
    const juce::ScopedLock sl (midiMappingCreateDeleteLock);
    
    juce::ValueTree existingMapping = state.getChildWithProperty(SourceIDs::uuid, uuid);
    if (existingMapping.isValid()) {
        // Modify existing mapping
        existingMapping.setProperty (SourceIDs::ccNumber, ccNumber, nullptr);
        existingMapping.setProperty (SourceIDs::parameterName, parameterName, nullptr);
        existingMapping.setProperty (SourceIDs::minRange, juce::jlimit(0.0f, 1.0f, minRange), nullptr);
        existingMapping.setProperty (SourceIDs::maxRange, juce::jlimit(0.0f, 1.0f, maxRange), nullptr);
    } else {
        // No mapping with uuid found, create a new one
        if (getNumMidiCCMappings() >= maxMidiCCMappings){
            DBG("Maximum number of MIDI CC mappings reached");
            return;
        }
        // TODO: move this to the MidiCCMappingList class?
        juce::ValueTree newMapping = SourceHelpers::createMidiMappingState(ccNumber, parameterName, juce::jlimit(0.0f, 1.0f, minRange), juce::jlimit(0.0f, 1.0f, maxRange));
        state.addChild(newMapping, -1, nullptr);
    }
}

juce::StringArray SourceSound::getModulatableParameterNames(){
    juce::StringArray names;
    for (const auto& info: getSoundParametersInfo())
        if (!info.isInt && info.midiCCEnabled)
            names.add(info.name);
    return names;
}

void SourceSound::convertLegacyModulationParameters(juce::ValueTree& soundState){
    static const juce::Identifier mod2CutoffAmt ("mod2CutoffAmt"), mod2GainAmt ("mod2GainAmt"), mod2PitchAmt ("mod2PitchAmt"),
                                  mod2PlayheadPos ("mod2PlayheadPos"), vel2CutoffAmt ("vel2CutoffAmt"), vel2GainAmt ("vel2GainAmt");
    const std::array<juce::Identifier, 6> legacy { mod2CutoffAmt, mod2GainAmt, mod2PitchAmt, mod2PlayheadPos, vel2CutoffAmt, vel2GainAmt };
    // "aftertouch" modulators are now "pressure" modulators, and the old MPE mappings are removed (per-note slide and
    // glide are now modulators, strike is velocity)
    for (int i = soundState.getNumChildren() - 1; i >= 0; --i){
        auto child = soundState.getChild(i);
        if (child.hasType(SourceIDs::MPE_MAPPING))
            soundState.removeChild(i, nullptr);
        else if (child.hasType(SourceIDs::MODULATOR) && child.getProperty(SourceIDs::modulatorType).toString() == MODULATOR_TYPE_AFTERTOUCH_LEGACY)
            child.setProperty(SourceIDs::modulatorType, MODULATOR_TYPE_PRESSURE, nullptr);
    }
    bool hasLegacy = false;
    for (const auto& id: legacy)
        hasLegacy = hasLegacy || soundState.hasProperty(id);
    if (!hasLegacy)
        return;

    auto addModulator = [&soundState](const juce::String& type, const juce::String& parameterName, float minRange, float maxRange){
        int numModulators = 0;
        for (const auto& child: soundState)
            numModulators += child.hasType(SourceIDs::MODULATOR) ? 1 : 0;
        if (numModulators >= maxModulators)
            return;
        soundState.addChild(SourceHelpers::createModulatorState(type, parameterName, juce::jlimit(-1.0f, 1.0f, minRange), juce::jlimit(-1.0f, 1.0f, maxRange),
                                                                SourceDefaults::lfoWaveform, SourceDefaults::lfoRate, SourceDefaults::modAttack,
                                                                SourceDefaults::modDecay, SourceDefaults::modSustain, SourceDefaults::modRelease), -1, nullptr);
    };
    auto normalisedRange = [](const char* parameterName){
        const auto* info = findSoundParameterInfo(parameterName);
        return info != nullptr ? info->maxValue - info->minValue : 1.0f;
    };
    // The old cutoff modulations multiplied the cutoff (cutoff * (1 + amount * signal)): use the offset (in octaves, see
    // SourceHelpers::isOctaveScaleParameter) that gives the same cutoff with the full signal, for the sound's current cutoff
    const auto* cutoffInfo = findSoundParameterInfo("filterCutoff");
    const float cutoff = soundState.getProperty(SourceIDs::filterCutoff, cutoffInfo != nullptr ? cutoffInfo->defaultValue : 20000.0f);
    auto cutoffOffset = [cutoff, cutoffInfo](float amount){
        const float maxCutoff = cutoffInfo != nullptr ? cutoffInfo->maxValue : 20000.0f;
        const float minCutoff = cutoffInfo != nullptr ? cutoffInfo->minValue : 10.0f;
        const float newCutoff = juce::jlimit(minCutoff, maxCutoff, cutoff * (1.0f + amount));
        if (cutoff <= 0.0f || newCutoff == cutoff)
            return 0.0f;
        return (float)SourceHelpers::parameterUnitsToNormalisedOffset(std::log2(newCutoff / cutoff), minCutoff, maxCutoff, true);
    };
    auto get = [&soundState](const juce::Identifier& id){ return (float)soundState.getProperty(id, 0.0f); };

    // "Mod >" parameters responded to aftertouch and the mod wheel: a pressure and a mod wheel modulator for each
    for (const auto* type: { MODULATOR_TYPE_PRESSURE, MODULATOR_TYPE_MOD_WHEEL }){
        if (get(mod2GainAmt) != 0.0f)
            addModulator(type, "gain", 0.0f, get(mod2GainAmt) / normalisedRange("gain"));
        if (get(mod2PitchAmt) != 0.0f)
            addModulator(type, "pitch", 0.0f, get(mod2PitchAmt) / normalisedRange("pitch"));
        if (get(mod2CutoffAmt) != 0.0f && cutoffOffset(get(mod2CutoffAmt)) != 0.0f)
            addModulator(type, "filterCutoff", 0.0f, cutoffOffset(get(mod2CutoffAmt)));
    }
    if ((int)soundState.getProperty(SourceIDs::launchMode, 0) == LAUNCH_MODE_FREEZE)
        addModulator(MODULATOR_TYPE_PRESSURE, "playheadPosition", 0.0f, 1.0f);  // Aftertouch always moved the playhead in freeze mode
    // Velocity: the gain was multiplied by (amount * velocity + 1 - amount), from (1 - amount) to 1 (approximated in dB)
    if (get(vel2GainAmt) != 0.0f){
        const float minDb = juce::jmax(-80.0f, juce::Decibels::gainToDecibels(juce::jmax(0.0001f, 1.0f - get(vel2GainAmt))));
        addModulator(MODULATOR_TYPE_VELOCITY, "gain", minDb / normalisedRange("gain"), 0.0f);
    }
    if (get(vel2CutoffAmt) != 0.0f && cutoffOffset(get(vel2CutoffAmt)) != 0.0f)
        addModulator(MODULATOR_TYPE_VELOCITY, "filterCutoff", 0.0f, cutoffOffset(get(vel2CutoffAmt)));

    for (const auto& id: legacy)
        soundState.removeProperty(id, nullptr);
}

void SourceSound::addOrEditModulator(const juce::String& uuid, const juce::String& type, const juce::String& parameterName, float minRange, float maxRange,
                                     int lfoWaveform, float lfoRate, float attack, float decay, float sustain, float release,
                                     float lfoAttack, bool lfoSync, int lfoSyncDivision, int lfoAttackDivision,
                                     int numSteps, float stepsRate, int stepsSyncLength, const juce::String& stepValues,
                                     bool lfoFreeRunning){
    if (SourceHelpers::modulatorTypeFromName(type) == SourceHelpers::ModulatorType::numTypes){
        DBG("Invalid modulator type " << type);
        return;
    }
    // A sound parameter or another modulator's setting (see ModulationTargets.h), not one of its own
    // (empty: no target, e.g. after its target modulator was removed)
    const auto target = ModulationTargets::parse(parameterName);
    if (parameterName.isNotEmpty() && (!target.valid || (target.isModulatorSetting() && target.modulatorUUID == uuid))){
        DBG("Invalid target for modulator " << parameterName);
        return;
    }
    minRange = juce::jlimit(-1.0f, 1.0f, minRange);
    maxRange = juce::jlimit(-1.0f, 1.0f, maxRange);
    lfoWaveform = juce::jlimit(0, SourceHelpers::numLfoWaveforms - 1, lfoWaveform);
    lfoRate = juce::jlimit(SourceHelpers::minLfoRate, SourceHelpers::maxLfoRate, lfoRate);
    attack = juce::jlimit(0.0f, SourceHelpers::maxModulatorEnvelopeTime, attack);
    decay = juce::jlimit(0.0f, SourceHelpers::maxModulatorEnvelopeTime, decay);
    sustain = juce::jlimit(0.0f, 1.0f, sustain);
    release = juce::jlimit(0.0f, SourceHelpers::maxModulatorEnvelopeTime, release);
    lfoAttack = juce::jlimit(0.0f, SourceHelpers::maxModulatorEnvelopeTime, lfoAttack);
    lfoSyncDivision = juce::jlimit(0, (int)SourceHelpers::getSyncDivisions().size() - 1, lfoSyncDivision);
    lfoAttackDivision = juce::jlimit(0, SourceHelpers::getSyncAttackNames().size() - 1, lfoAttackDivision);
    numSteps = juce::jlimit(1, SourceHelpers::maxSteps, numSteps);
    stepsRate = juce::jlimit(SourceHelpers::minStepsRate, SourceHelpers::maxStepsRate, stepsRate);
    stepsSyncLength = juce::jlimit(0, (int)SourceHelpers::getStepsCycleLengths().size() - 1, stepsSyncLength);
    const juce::String normalisedStepValues = SourceHelpers::formatStepValues(SourceHelpers::parseStepValues(stepValues));
    auto setStepsProperties = [&](juce::ValueTree& m){
        m.setProperty(SourceIDs::numSteps, numSteps, nullptr);
        m.setProperty(SourceIDs::stepsRate, stepsRate, nullptr);
        m.setProperty(SourceIDs::stepsSyncLength, stepsSyncLength, nullptr);
        m.setProperty(SourceIDs::stepValues, normalisedStepValues, nullptr);
    };
    juce::ValueTree modulator = state.getChildWithProperty(SourceIDs::uuid, uuid);
    if (!(modulator.isValid() && modulator.hasType(SourceIDs::MODULATOR))){
        int numExisting = 0;
        for (const auto& child: state)
            if (child.hasType(SourceIDs::MODULATOR)) numExisting += 1;
        if (numExisting >= maxModulators){
            DBG("Maximum number of modulators reached");
            return;
        }
        modulator = SourceHelpers::createModulatorState(type, parameterName, minRange, maxRange, lfoWaveform, lfoRate, attack, decay, sustain, release);
        if (uuid.isNotEmpty())
            modulator.setProperty(SourceIDs::uuid, uuid, nullptr);
        modulator.setProperty(SourceIDs::lfoAttack, lfoAttack, nullptr);
        modulator.setProperty(SourceIDs::lfoSync, lfoSync, nullptr);
        modulator.setProperty(SourceIDs::lfoSyncDivision, lfoSyncDivision, nullptr);
        modulator.setProperty(SourceIDs::lfoAttackDivision, lfoAttackDivision, nullptr);
        modulator.setProperty(SourceIDs::lfoFreeRunning, lfoFreeRunning, nullptr);
        setStepsProperties(modulator);
        state.addChild(modulator, -1, nullptr);
    } else {
        modulator.setProperty(SourceIDs::lfoAttack, lfoAttack, nullptr);
        modulator.setProperty(SourceIDs::lfoSync, lfoSync, nullptr);
        modulator.setProperty(SourceIDs::lfoSyncDivision, lfoSyncDivision, nullptr);
        modulator.setProperty(SourceIDs::lfoAttackDivision, lfoAttackDivision, nullptr);
        modulator.setProperty(SourceIDs::lfoFreeRunning, lfoFreeRunning, nullptr);
        setStepsProperties(modulator);
        modulator.setProperty(SourceIDs::modulatorType, type, nullptr);
        modulator.setProperty(SourceIDs::parameterName, parameterName, nullptr);
        modulator.setProperty(SourceIDs::minRange, minRange, nullptr);
        modulator.setProperty(SourceIDs::maxRange, maxRange, nullptr);
        modulator.setProperty(SourceIDs::lfoWaveform, lfoWaveform, nullptr);
        modulator.setProperty(SourceIDs::lfoRate, lfoRate, nullptr);
        modulator.setProperty(SourceIDs::modAttack, attack, nullptr);
        modulator.setProperty(SourceIDs::modDecay, decay, nullptr);
        modulator.setProperty(SourceIDs::modSustain, sustain, nullptr);
        modulator.setProperty(SourceIDs::modRelease, release, nullptr);
    }
    updateModulatorsSnapshot();
}

void SourceSound::removeModulator(const juce::String& uuid){
    auto modulator = state.getChildWithProperty(SourceIDs::uuid, uuid);
    if (modulator.isValid() && modulator.hasType(SourceIDs::MODULATOR)){
        state.removeChild(modulator, nullptr);
        // What targeted its settings: the MIDI CC mappings are removed, the modulators are left without a target
        const auto prefix = ModulationTargets::getModulatorPrefix() + uuid + ":";
        for (int i = state.getNumChildren() - 1; i >= 0; --i){
            auto child = state.getChild(i);
            if (!child.getProperty(SourceIDs::parameterName).toString().startsWith(prefix))
                continue;
            if (child.hasType(SourceIDs::MIDI_CC_MAPPING)){
                const juce::ScopedLock sl (midiMappingCreateDeleteLock);
                state.removeChild(i, nullptr);
            } else if (child.hasType(SourceIDs::MODULATOR)){
                child.setProperty(SourceIDs::parameterName, "", nullptr);
            }
        }
    }
    updateModulatorsSnapshot();
}

void SourceSound::updateModulatorsSnapshot(){
    // Build the new list outside the lock, then copy it while holding the lock (the audio thread only try-locks).
    // Invalid modulators are skipped, but the indices of the valid ones must match the order of the MODULATOR
    // children (the UI shows the values of each modulator by index), so invalid ones are kept with a zero range.
    Modulators newModulators;
    int numNew = 0;
    // Modulators that target a setting of another modulator refer to it by its UUID (and need its type)
    juce::StringArray uuids;
    std::vector<SourceHelpers::ModulatorType> types;
    for (const auto& child: state){
        if (child.hasType(SourceIDs::MODULATOR)){
            uuids.add(child.getProperty(SourceIDs::uuid).toString());
            types.push_back(SourceHelpers::modulatorTypeFromName(child.getProperty(SourceIDs::modulatorType).toString()));
        }
    }
    for (const auto& child: state){
        if (!child.hasType(SourceIDs::MODULATOR) || numNew >= maxModulators)
            continue;
        const int index = numNew;
        auto& modulator = newModulators[(size_t)numNew++];
        const auto type = SourceHelpers::modulatorTypeFromName(child.getProperty(SourceIDs::modulatorType).toString());
        const auto target = ModulationTargets::parse(child.getProperty(SourceIDs::parameterName).toString());
        int targetModulator = -1;
        if (target.isModulatorSetting()){
            targetModulator = uuids.indexOf(target.modulatorUUID);
            // Not itself, and only settings the target has
            if (targetModulator == index || targetModulator < 0 || targetModulator >= maxModulators
                || !ModulationTargets::hasSetting(types[(size_t)targetModulator], target.setting))
                targetModulator = -1;
        }
        if (type == SourceHelpers::ModulatorType::numTypes || !target.valid || (target.isModulatorSetting() && targetModulator < 0)){
            modulator = Modulator();  // No target, no effect
            continue;
        }
        modulator.type = type;
        modulator.parameter = target.parameter != nullptr ? target.parameter->getIdentifier() : juce::Identifier();
        modulator.targetModulator = targetModulator;
        modulator.targetSetting = (int)target.setting;
        modulator.minRange = child.getProperty(SourceIDs::minRange, SourceDefaults::modulatorMinRange);
        modulator.maxRange = child.getProperty(SourceIDs::maxRange, SourceDefaults::modulatorMaxRange);
        modulator.lfoWaveform = child.getProperty(SourceIDs::lfoWaveform, SourceDefaults::lfoWaveform);
        modulator.lfoRate = child.getProperty(SourceIDs::lfoRate, SourceDefaults::lfoRate);
        modulator.attack = child.getProperty(SourceIDs::modAttack, SourceDefaults::modAttack);
        modulator.decay = child.getProperty(SourceIDs::modDecay, SourceDefaults::modDecay);
        modulator.sustain = child.getProperty(SourceIDs::modSustain, SourceDefaults::modSustain);
        modulator.release = child.getProperty(SourceIDs::modRelease, SourceDefaults::modRelease);
        modulator.lfoAttack = child.getProperty(SourceIDs::lfoAttack, SourceDefaults::lfoAttack);
        modulator.lfoSync = child.getProperty(SourceIDs::lfoSync, SourceDefaults::lfoSync);
        modulator.lfoSyncDivision = child.getProperty(SourceIDs::lfoSyncDivision, SourceDefaults::lfoSyncDivision);
        modulator.lfoAttackDivision = child.getProperty(SourceIDs::lfoAttackDivision, SourceDefaults::lfoAttackDivision);
        modulator.lfoFreeRunning = child.getProperty(SourceIDs::lfoFreeRunning, SourceDefaults::lfoFreeRunning);
        modulator.numSteps = child.getProperty(SourceIDs::numSteps, SourceDefaults::numSteps);
        modulator.stepsRate = child.getProperty(SourceIDs::stepsRate, SourceDefaults::stepsRate);
        modulator.stepsSyncLength = child.getProperty(SourceIDs::stepsSyncLength, SourceDefaults::stepsSyncLength);
        modulator.stepValues = SourceHelpers::parseStepValues(child.getProperty(SourceIDs::stepValues).toString());
        modulator.parameterMin = target.minValue;
        modulator.parameterMax = target.maxValue;
        modulator.octaves = target.octaves;
    }
    const juce::SpinLock::ScopedLockType sl (modulatorsLock);
    modulators = newModulators;
    numModulators = numNew;
    numModulatorsAtomic.store(numNew, std::memory_order_relaxed);
}

float SourceSound::getFreeRunningLfoSignal(int modulatorIndex, const Modulator& modulator, juce::int64 sampleTime, double sampleRate,
                                           double beat, float rateOffset) noexcept{
    auto& lfo = freeRunningLfos[(size_t)juce::jlimit(0, maxModulators - 1, modulatorIndex)];
    if (lfo.time < 0){
        lfo.time = sampleTime;
        lfo.phase = 0.0;
        lfo.randomValue = lfo.previousRandomValue = freeRunningLfoRandom.nextFloat();
    }
    if (modulator.lfoSync){
        // Locked to the beat clock: one cycle per division
        const double cycles = beat / juce::jmax(1.0e-6, SourceHelpers::getSyncDivisionBeats(modulator.lfoSyncDivision));
        const double cycle = std::floor(cycles);
        float randomValue = lfo.randomValue;
        if (!lfo.hasCycle || cycle > lfo.cycle || cycle < lfo.cycle - 1.0){
            // A new cycle (or a jump of the song position): a new random value
            lfo.previousRandomValue = lfo.hasCycle && cycle == lfo.cycle + 1.0 ? lfo.randomValue : freeRunningLfoRandom.nextFloat();
            lfo.randomValue = randomValue = freeRunningLfoRandom.nextFloat();
            lfo.cycle = cycle;
            lfo.hasCycle = true;
        } else if (cycle < lfo.cycle){
            randomValue = lfo.previousRandomValue;  // Another voice rendering the end of the previous cycle
        }
        // Keep the free phase in step, so that turning sync off continues from here
        lfo.phase = cycles - cycle;
        lfo.time = juce::jmax(lfo.time, sampleTime);
        return SourceHelpers::lfoSignal(modulator.lfoWaveform, cycles - cycle, randomValue);
    }
    const double rate = SourceHelpers::applyModulationOffset(modulator.lfoRate, rateOffset, SourceHelpers::minLfoRate, SourceHelpers::maxLfoRate, true);
    double phase = lfo.phase + rate * (double)(sampleTime - lfo.time) / juce::jmax(1.0, sampleRate);
    float randomValue = lfo.randomValue;
    if (sampleTime >= lfo.time){
        // Forwards: advance the shared phase (a new random value for each new cycle)
        if (phase >= 1.0){
            phase -= std::floor(phase);
            lfo.previousRandomValue = lfo.randomValue;
            lfo.randomValue = randomValue = freeRunningLfoRandom.nextFloat();
        }
        lfo.phase = phase;
        lfo.time = sampleTime;
    } else if (phase < 0.0){
        // Backwards, in the previous cycle
        phase -= std::floor(phase);
        randomValue = lfo.previousRandomValue;
    }
    return SourceHelpers::lfoSignal(modulator.lfoWaveform, phase, randomValue);
}

int SourceSound::copyModulators(Modulators& dest) noexcept{
    const juce::SpinLock::ScopedTryLockType tl (modulatorsLock);
    if (!tl.isLocked())
        return -1;
    for (int i = 0; i < numModulators; ++i)
        dest[(size_t)i] = modulators[(size_t)i];
    return numModulators;
}

std::vector<MidiCCMapping*> SourceSound::getMidiMappingsForCcNumber(int ccNumber){
    std::vector<MidiCCMapping*> toReturn = {};
    for (auto* midiCCmapping: midiCCmappings->objects){
        if (midiCCmapping->ccNumber == ccNumber){
            toReturn.push_back(midiCCmapping);
        }
    }
    return toReturn;
}

void SourceSound::removeMidiMapping(juce::String uuid){
    const juce::ScopedLock sl (midiMappingCreateDeleteLock);
    midiCCmappings->removeMidiCCMappingWithUUID(uuid);
}

void SourceSound::applyMidiCCModulations(int channel, int number, int value) {
    // NOTE: this modifies the state so it must be called from the message thread
    const juce::ScopedLock sl (midiMappingCreateDeleteLock);
    
    int globalMidiChannel = getGlobalContext().midiInChannel;
    int soundMidiChannel = midiChannel.get();
    bool appliesToChannel = false;
    if (soundMidiChannel == 0){
        // Check with global
        appliesToChannel = (globalMidiChannel == 0) || (globalMidiChannel == channel);
    } else {
        // Check with sound channel
        appliesToChannel = soundMidiChannel == channel;
    }
    if (appliesToChannel && number >= 0 && number < 128)
        applyMappingsValue(number, (float)value / 127.0f);
};

void SourceSound::applyMacroValue(int macroIndex, float value) {
    // NOTE: this modifies the state so it must be called from the message thread
    if (macroIndex < 0 || macroIndex >= NUM_MACROS)
        return;
    const juce::ScopedLock sl (midiMappingCreateDeleteLock);
    applyMappingsValue(MACRO_CC_NUMBER_OFFSET + macroIndex, juce::jlimit(0.0f, 1.0f, value));
}

void SourceSound::applyMappingsValue(int number, float normInputValue) {
    // The mappings of a CC (or macro) number, with its value from 0 to 1 (the lock is held by the caller)
    {
        lastCcValues[(size_t)number] = normInputValue;
        std::vector<MidiCCMapping*> mappings = getMidiMappingsForCcNumber(number);
        bool modulatorsChanged = false;
        for (int i=0; i<mappings.size(); i++){
            float value = juce::jmap(normInputValue, mappings[i]->minRange.get(), mappings[i]->maxRange.get());
            // Normalised value of the target (on a logarithmic scale for octave scale targets, like the cutoff)
            const juce::String parameterName = mappings[i]->parameterName.get();
            const auto target = ModulationTargets::parse(parameterName);
            if (target.isModulatorSetting()){
                // A setting of one of the sound's modulators
                auto modulator = ModulationTargets::findModulator(state, target.modulatorUUID);
                if (modulator.isValid()){
                    modulator.setProperty(ModulationTargets::getSettingInfo(target.setting).id,
                                          (float)SourceHelpers::normalisedToParameterValue(value, target.minValue, target.maxValue, target.octaves), nullptr);
                    modulatorsChanged = true;
                }
            }
            else if (const auto* info = findSoundParameterInfo(parameterName))
                setParameterByNameFloat(parameterName, (float)SourceHelpers::normalisedToParameterValue(value, info->minValue, info->maxValue,
                                                                                                        SourceHelpers::isOctaveScaleParameter(parameterName)), false);
            else
                setParameterByNameFloat(parameterName, value, true);
        }
        if (modulatorsChanged)
            updateModulatorsSnapshot();
    }
};

// ------------------------------------------------------------------------------------------------

bool SourceSound::sourceSamplerSoundWithUUIDAlreadyCreated(const juce::String& sourceSamplerSoundUUID)
{
    for (auto sourceSamplerSound: getLinkedSourceSamplerSounds()){
        if (sourceSamplerSound->getUUID() == sourceSamplerSoundUUID){
            return true;
        }
    }
    return false;
}

void SourceSound::removeSourceSampleSoundsFromSampler()
{
    const juce::ScopedLock sl (samplerSoundCreateDeleteLock);
    std::vector<int> soundIndexesToDelete;
    for (int i=0; i<sampler->getNumSounds(); i++){
        auto* sourceSamplerSound = static_cast<SourceSamplerSound*>(sampler->getSound(i).get());
        if (sourceSamplerSound->getSourceSound() == this){
            // If the pointer to sourceSound of the sourceSamplerSound is the current sourceSound, then the sound should be deleted
            soundIndexesToDelete.push_back(i);
        }
    }
    
    int numDeleted = 0;
    for (auto idx: soundIndexesToDelete)
    {
        sampler->removeSound(idx - numDeleted);  // Compensate index updates as sounds get removed
        numDeleted += 1;
    }
    DBG("Removed " << numDeleted << " SourceSamplerSound(s) from sampler... ");
}

void SourceSound::removeSourceSamplerSound(const juce::String& samplerSoundUUID, int indexInSampler)
{
    const juce::ScopedLock sl (samplerSoundCreateDeleteLock);
    sampler->removeSound(indexInSampler); // Remove source sampler sound from the sampler
    state.removeChild(state.getChildWithProperty(SourceIDs::uuid, samplerSoundUUID), nullptr);  // Also remove the bit of state corresponding to the sampler sound
    DBG("Removed 1 SourceSamplerSound(s) from sampler... ");
}

void SourceSound::addNewSourceSamplerSoundFromValueTree(juce::ValueTree newSourceSamplerSound)
{
    // Add the new sample sound data to the state and then re-start the loading process that will load the new sound
    // and later create SourceSamplerSound for it (already loaded samples are skipped)
    state.addChild(newSourceSamplerSound, -1, nullptr);
    startLoading();
}

void SourceSound::scheduleDeletionOfSourceSamplerSound(const juce::String& sourceSamplerSoundUUID)
{
    // Stop all notes currently being played from that sound
    auto* sourceSamplerSound = getLinkedSourceSamplerSoundWithUUID(sourceSamplerSoundUUID);
    if (sourceSamplerSound != nullptr){
        const juce::ScopedLock sl (static_cast<SourceSamplerSynthesiser*>(sampler)->getVoicesLock());
        for (int i=0; i<sampler->getNumVoices(); i++){
            auto* voice = sampler->getVoice(i);
            if (voice != nullptr){
                if (voice->isVoiceActive()){
                    auto* currentlyPlayingSound = static_cast<SourceSamplerVoice*>(voice)->getCurrentlyPlayingSourceSamplerSound();
                    if (currentlyPlayingSound == sourceSamplerSound){
                        voice->stopNote(0.0f, false);
                    }
                }
            }
        }
        sourceSamplerSound->scheduleSampleSoundDeletion();
    }
}


// ------------------------------------------------------------------------------------------------

void SourceSound::postToMessageThread(std::function<void(SourceSound&)> callback)
{
    // Can be called from any thread. The callback is only run if the SourceSound object still exists.
    juce::WeakReference<SourceSound> weak = weakThis;
    juce::MessageManager::callAsync([weak, callback = std::move(callback)]{
        if (auto* sound = weak.get())
            callback(*sound);
    });
}

void SourceSound::retryFailedDownloads()
{
    failedDownloads.clear();
    for (int i=0; i<state.getNumChildren(); i++){
        auto child = state.getChild(i);
        if (child.hasType(SourceIDs::SOUND_SAMPLE))
            child.setProperty(SourceIDs::downloadFailed, false, nullptr);
    }
    startLoading();
}

int SourceSound::downloadOriginalQualityFiles()
{
    const auto context = getGlobalContext();
    if (context.freesoundOauthAccessToken.isEmpty())
        return 0;
    int numSamples = 0;
    for (int i=0; i<state.getNumChildren(); i++){
        auto child = state.getChild(i);
        if (child.hasType(SourceIDs::SOUND_SAMPLE) && (bool)child.getProperty(SourceIDs::soundFromFreesound, false)
            && (bool)child.getProperty(SourceIDs::usesPreview, false) && isSupportedAudioFileFormat(child.getProperty(SourceIDs::format, ""))){
            child.setProperty(SourceIDs::forceOriginalQuality, true, nullptr);
            numSamples += 1;
        }
    }
    if (numSamples > 0)
        startLoading();
    return numSamples;
}

void SourceSound::startLoading()
{
    // Loading happens in a background thread which works on a copy of the state (ValueTree objects are not thread safe).
    // All modifications to the actual state are posted back to the message thread.
    if (soundLoaderThread.isThreadRunning()){
        // If the loader thread is running, stop it first (give it some time so it can finish what it was doing)
        soundLoaderThread.stopThread(10000);
    }
    allSoundsLoaded = false;
    loaderStateSnapshot = state.createCopy();
    loaderContext = getGlobalContext();
    loaderFailedDownloads = failedDownloads;
    soundLoaderThread.startThread();
}

void SourceSound::loadSounds(std::function<bool()> shouldStopLoading)
{
    // Runs in the loader thread. Load all the SourceSamplerSound(s) of SourceSound, triggering downloading if needed. This will normally be one
    // single sound except for the case of multi-sample sounds in which there might be different sounds per pitch and velocity layers.
    // IMPORTANT: this method must not read or write the live state (only loaderStateSnapshot/loaderContext)
    
    const GlobalContextStruct& context = loaderContext;
    std::vector<PendingDownload> pendingDownloads;
    
    // Helper to set a property both in the snapshot (so later steps see it) and in the real state (on the message thread)
    auto setSampleProperty = [this](juce::ValueTree& child, const juce::Identifier& property, const juce::var& value){
        child.setProperty(property, value, nullptr);
        juce::String sampleUUID = child.getProperty(SourceIDs::uuid).toString();
        postToMessageThread([sampleUUID, property, value](SourceSound& sound){
            auto liveChild = sound.state.getChildWithProperty(SourceIDs::uuid, sampleUUID);
            if (liveChild.isValid())
                liveChild.setProperty(property, value, nullptr);
        });
    };
    
    // Iterate thorugh all sampler sounds and trigger downloads if necessary
    bool allAlreadyDownloaded = true;
    for (int i=0; i<loaderStateSnapshot.getNumChildren(); i++){
        
        if (shouldStopLoading()){
            DBG("Cancelled loading sounds process");
            // At every iteration, check if the loading process should be stopped (e.g. because the thread was stopped), and do early return if so
            return;
        }
        
        auto child = loaderStateSnapshot.getChild(i);
        if (child.hasType(SourceIDs::SOUND_SAMPLE)){
            bool isFromFreesound = child.getProperty(SourceIDs::soundFromFreesound, false);
            juce::String filePath = child.getProperty(SourceIDs::filePath, ""); // Relative file path
            juce::File locationInDisk; // The location in disk where sound should be downloaded/placed
            
            if (isFromFreesound){
                // Check if sound already exists in disk, otherwise trigger download
                // If sound is from Freesound, compute the expected file location and update the state with that location (it will most likely be the same)
                // This can be useful if sharing presets that had downloaded original quality files with plugin instances that don't have the ability to
                // download original quality files (e.g. have no access token set)
                locationInDisk = getFreesoundFileLocation(child, context);
                juce::String relativePath = locationInDisk.getRelativePathFrom(context.sourceDataLocation);
                if (relativePath != filePath)
                    setSampleProperty(child, SourceIDs::filePath, relativePath);
                if (fileAlreadyInDisk(locationInDisk)){
                    // If file already exists at the expected location, mark it as downloaded and don't trigger downloading
                    setSampleProperty(child, SourceIDs::usesPreview, !locationInDisk.getFullPathName().contains("-original"));
                    setSampleProperty(child, SourceIDs::downloadProgress, 100.0);
                    setSampleProperty(child, SourceIDs::downloadCompleted, true);
                    setSampleProperty(child, SourceIDs::downloadFailed, false);
                } else if (loaderFailedDownloads.contains(locationInDisk.getFullPathName())){
                    // The download already failed: load the sound without this sample (it is retried when the sound is loaded again)
                    setSampleProperty(child, SourceIDs::downloadFailed, true);
                } else {
                    // If the sound does not exist, then trigger the download
                    allAlreadyDownloaded = false;
                    setSampleProperty(child, SourceIDs::downloadProgress, 0.0);
                    setSampleProperty(child, SourceIDs::downloadCompleted, false);
                    setSampleProperty(child, SourceIDs::downloadFailed, false);
                    juce::String downloadURL;
                    juce::String downloadHeaders;
                    if (shouldUseOriginalQualityFile(child, context)){
                        // Download original quality file
                        downloadURL = juce::String("https://freesound.org/apiv2/sounds/<sound_id>/download/").replace("<sound_id>", child.getProperty(SourceIDs::soundId).toString(), false);
                        downloadHeaders = "Authorization: Bearer " + context.freesoundOauthAccessToken;
                        setSampleProperty(child, SourceIDs::usesPreview, false);
                    } else {
                        // Download preview quality file
                        downloadURL = SourceHelpers::fixFreesoundPreviewURL(child.getProperty(SourceIDs::previewURL, "").toString());
                        if (downloadURL != child.getProperty(SourceIDs::previewURL, "").toString())
                            setSampleProperty(child, SourceIDs::previewURL, downloadURL);  // So it is saved with the new URL
                        setSampleProperty(child, SourceIDs::usesPreview, true);
                    }
                    # if !USE_EXTERNAL_HTTP_SERVER_FOR_DOWNLOADS
                    pendingDownloads.push_back({downloadURL, locationInDisk, downloadHeaders});
                    # else
                    // In ELK builds, downloads are done by an external HTTP server which notifies the plugin when finished
                    juce::URL downloadServerUrlEndpoint = juce::URL("http://localhost:" + juce::String(HTTP_DOWNLOAD_SERVER_PORT) + "/download_sound").withParameter("soundUUID", child.getProperty(SourceIDs::uuid).toString()).withParameter("urlToDownloadFrom", downloadURL).withParameter("pathToSaveDownloadedFile", locationInDisk.getFullPathName()).withParameter("downloadHeaders", downloadHeaders);
                    int statusCode = -1;
                    juce::StringPairArray responseHeaders;
                    auto options = juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress).withConnectionTimeoutMs (MAX_DOWNLOAD_WAITING_TIME_MS).withResponseHeaders (&responseHeaders).withStatusCode (&statusCode);
                    if (auto stream = downloadServerUrlEndpoint.createInputStream(options)){
                        juce::String resp = stream->readEntireStreamAsString();
                        DBG("Downloading sound to " << locationInDisk.getFullPathName() << " with external server: " + (juce::String)statusCode + ": " + resp);
                    } else {
                        DBG("Download server ERROR downloading sound to " << locationInDisk.getFullPathName());
                    }
                    # endif
                }
            } else {
                // If sound not from Freesound
                // Check if the file exists in disk. Otherwise there's nothing we can do (it can't be downloaded), so mark
                // it as missing (e.g. presets made in another device which used local files)
                const bool fileFound = filePath != "" && fileAlreadyInDisk(context.sourceDataLocation.getChildFile(filePath));
                if (fileFound){
                    setSampleProperty(child, SourceIDs::downloadProgress, 100.0);
                    setSampleProperty(child, SourceIDs::downloadCompleted, true);
                } else {
                    DBG("Local file not found: " << filePath);
                    setSampleProperty(child, SourceIDs::downloadCompleted, false);
                }
                setSampleProperty(child, SourceIDs::localFileMissing, !fileFound);
            }
        }
    }
    
    if (!pendingDownloads.empty()){
        // Downloads are started (and owned) from the message thread
        postToMessageThread([pendingDownloads](SourceSound& sound){ sound.startDownloads(pendingDownloads); });
    }
    
    if (!allAlreadyDownloaded){
        // Wait until downloads finish, downloadFinished will re-start the loading process
        return;
    }
    
    // All files are available: decode them (here in the loader thread) and pass the decoded audio to the message thread
    // where SourceSamplerSound objects will be created and added to the sampler
    juce::AudioFormatManager audioFormatManager;
    audioFormatManager.registerBasicFormats();
    auto loadedSamples = std::make_shared<std::vector<LoadedSample>>();
    for (int i=0; i<loaderStateSnapshot.getNumChildren(); i++){
        if (shouldStopLoading()){
            DBG("Cancelled loading sounds process at sound " << i);
            return;
        }
        auto child = loaderStateSnapshot.getChild(i);
        if (!child.hasType(SourceIDs::SOUND_SAMPLE))
            continue;
        juce::File locationInDisk = context.sourceDataLocation.getChildFile(child.getProperty(SourceIDs::filePath, "").toString());
        if (!(fileAlreadyInDisk(locationInDisk) && fileLocationIsSupportedAudioFileFormat(locationInDisk)))
            continue;
        std::unique_ptr<juce::AudioFormatReader> reader (audioFormatManager.createReaderFor(locationInDisk));
        if (reader == nullptr || reader->sampleRate <= 0 || reader->lengthInSamples <= 0){
            // If for some reason the reader is NULL (corrupted file for example), don't proceed creating the SourceSamplerSound
            // If the file was downloaded from Freesound, delete it so it can be re-downloaded (never delete user's own files)
            DBG("Skipping loading of possibly corrupted file: " << locationInDisk.getFullPathName());
            if ((bool) child.getProperty(SourceIDs::soundFromFreesound, false))
                locationInDisk.deleteFile();
            continue;
        }
        const int numSamples = (int) juce::jmin (reader->lengthInSamples, (juce::int64) (MAX_SAMPLE_LENGTH * reader->sampleRate));
        auto buffer = std::make_unique<juce::AudioBuffer<float>> ((int) juce::jmin (2u, reader->numChannels), numSamples);
        reader->read (buffer.get(), 0, numSamples, 0, true, true);
        
        juce::String sampleUUID = child.getProperty(SourceIDs::uuid).toString();
        
        // Write low resolution version of the audio to disk so it can be used in the web UI for displaying waveforms
        SourceSamplerSound::writeWaveformFileToDisk (*buffer, reader->sampleRate, context.tmpFilesLocation.getChildFile(sampleUUID).withFileExtension("wav"));
        
        loadedSamples->push_back({sampleUUID, std::move(buffer), reader->sampleRate});
    }
    
    postToMessageThread([loadedSamples](SourceSound& sound){ sound.onSamplesLoaded(*loadedSamples); });
}

void SourceSound::startDownloads(const std::vector<PendingDownload>& downloads)
{
    // Message thread. Downloads run in the shared download pool (this never blocks), progress and results are posted
    // back to the message thread
    juce::WeakReference<SourceSound> weak = weakThis;
    for (const auto& download: downloads){
        DownloadPool::Request request { juce::URL(download.url), download.extraHeaders, download.location };
        downloadPool->download(request, downloadsCancelFlag,
            [weak](const juce::File& target, juce::int64 downloaded, juce::int64 total){
                if (total <= 0)
                    return;
                const float percentageCompleted = 100.0f * (float) downloaded / (float) total;
                juce::MessageManager::callAsync([weak, target, percentageCompleted]{
                    if (auto* sound = weak.get())
                        sound->downloadProgressUpdate(target, percentageCompleted);
                });
            },
            [weak](const juce::File& target, bool succeeded){
                juce::MessageManager::callAsync([weak, target, succeeded]{
                    if (auto* sound = weak.get())
                        sound->downloadFinished(target, succeeded);
                });
            });
        DBG("Queued download of " << download.location.getFullPathName());
    }
}

void SourceSound::onSamplesLoaded(std::vector<LoadedSample>& loadedSamples)
{
    // Runs in the message thread: create SourceSamplerSound objects from decoded audio and add them to the sampler
    if (isScheduledForDeletion())
        return;
    
    const juce::ScopedLock sl (samplerSoundCreateDeleteLock);
    const GlobalContextStruct context = getGlobalContext();
    int numAdded = 0;
    for (auto& loadedSample: loadedSamples){
        auto child = state.getChildWithProperty(SourceIDs::uuid, loadedSample.uuid);
        if (!child.isValid() || sourceSamplerSoundWithUUIDAlreadyCreated(loadedSample.uuid))
            continue;  // Sample was removed in the meantime or already loaded
        auto* sourceSamplerSound = new SourceSamplerSound(child, this, std::move(loadedSample.buffer), loadedSample.sampleRate, context.sampleRate, context.samplesPerBlock);
        sampler->addSound(sourceSamplerSound);
        numAdded += 1;
    }
    assignMidiNotesAndVelocityToSourceSamplerSounds();
    DBG("Added " << numAdded << " SourceSamplerSound(s) to sampler... ");
    allSoundsLoaded = true;
}

bool SourceSound::isSupportedAudioFileFormat(const juce::String& extension)
{
    return juce::StringArray({"ogg", "wav", "aiff", "aif", "mp3", "flac"}).contains(extension.toLowerCase().replace(".", ""));
}


bool SourceSound::fileLocationIsSupportedAudioFileFormat(juce::File location)
{
    return isSupportedAudioFileFormat(location.getFileExtension());
}

juce::File SourceSound::getFreesoundFileLocation(juce::ValueTree sourceSamplerSoundState, const GlobalContextStruct& context)
{
    juce::File locationInDisk;
    juce::String soundId = sourceSamplerSoundState.getProperty(SourceIDs::soundId);
    if (shouldUseOriginalQualityFile(sourceSamplerSoundState, context)){
        locationInDisk = context.soundsDownloadLocation.getChildFile(soundId + "-original").withFileExtension(sourceSamplerSoundState.getProperty(SourceIDs::format).toString());
    } else {
        locationInDisk = context.soundsDownloadLocation.getChildFile((juce::String)soundId).withFileExtension("ogg");
    }
    return locationInDisk;
}

bool SourceSound::shouldUseOriginalQualityFile(juce::ValueTree sourceSamplerSoundState, const GlobalContextStruct& context)
{
    // In order for a sound to be downloaded in original quality we need:
    // - an access token present
    // - the preference which indiates that original files are wanted (and the file smaller than the max size for original files)
    // - the sound sample to have the "format" metadata, othewise we don't know the file format and can't download (this can be checked with isSupportedAudioFileFormat)
    if (context.freesoundOauthAccessToken != ""){
        if ((bool)sourceSamplerSoundState.getProperty(SourceIDs::forceOriginalQuality, false)){
            // Asked for this sound (/download_original_quality), whatever the preference
            return isSupportedAudioFileFormat(sourceSamplerSoundState.getProperty(SourceIDs::format, ""));
        }
        if (context.useOriginalFilesPreference == USE_ORIGINAL_FILES_ALWAYS){
            return isSupportedAudioFileFormat(sourceSamplerSoundState.getProperty(SourceIDs::format, ""));
        } else if (context.useOriginalFilesPreference == USE_ORIGINAL_FILES_ONLY_SHORT){
            // Only return true if sound has a filesize below the threshold
            if ((int)sourceSamplerSoundState.getProperty(SourceIDs::filesize, MAX_SIZE_FOR_ORIGINAL_FILE_DOWNLOAD + 1) <= MAX_SIZE_FOR_ORIGINAL_FILE_DOWNLOAD){
                return isSupportedAudioFileFormat(sourceSamplerSoundState.getProperty(SourceIDs::format, ""));
            }
        }
    }
    return false;
}

bool SourceSound::fileAlreadyInDisk(juce::File locationInDisk)
{
    // Check that file exists in disk and that it has at least half of the expected full size
    int fileMinSize = 100; // Something smaller than 100 bytes will be considered corrupt file
    return locationInDisk.existsAsFile() && locationInDisk.getSize() > fileMinSize;
}

void SourceSound::downloadProgressUpdate(juce::File targetFileLocation, float percentageCompleted)
{
    // Message thread
    for (int i=0; i<state.getNumChildren(); i++){
        auto child = state.getChild(i);
        if (child.hasType(SourceIDs::SOUND_SAMPLE)){
            juce::File locationInDisk = getGlobalContext().sourceDataLocation.getChildFile(child.getProperty(SourceIDs::filePath, "").toString());
            if (targetFileLocation == locationInDisk){
                // Find the sample that corresponds to this download task and update state
                child.setProperty(SourceIDs::downloadProgress, percentageCompleted, nullptr);
            }
        }
    }
}

void SourceSound::downloadFinished(juce::File targetFileLocation, bool taskSucceeded)
{
    // Message thread
    if (!taskSucceeded){
        DBG("Download failed for " << targetFileLocation.getFullPathName());
        failedDownloads.addIfNotAlreadyThere(targetFileLocation.getFullPathName());
    }
    bool allDownloadsFinished = true;
    for (int i=0; i<state.getNumChildren(); i++){
        auto child = state.getChild(i);
        if (!child.hasType(SourceIDs::SOUND_SAMPLE))
            continue;
        juce::File locationInDisk = getGlobalContext().sourceDataLocation.getChildFile(child.getProperty(SourceIDs::filePath, "").toString());
        if (targetFileLocation == locationInDisk){
            if (taskSucceeded && fileAlreadyInDisk(locationInDisk)){
                child.setProperty(SourceIDs::downloadCompleted, true, nullptr);
                child.setProperty(SourceIDs::downloadProgress, 100.0, nullptr);
            } else {
                child.setProperty(SourceIDs::downloadFailed, true, nullptr);
            }
        }
        // Samples not from Freesound which are not in disk can't be downloaded, so don't wait for them
        const bool canBeDownloaded = child.getProperty(SourceIDs::soundFromFreesound, false);
        if (canBeDownloaded && !child.getProperty(SourceIDs::downloadCompleted, false) && !child.getProperty(SourceIDs::downloadFailed, false))
            allDownloadsFinished = false;
    }
    if (allDownloadsFinished){
        // Re-start the loading process, which will now decode the downloaded files (skipping the failed ones)
        startLoading();
    }
}

