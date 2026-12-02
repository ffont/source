/*
  ==============================================================================

    SourceSamplerVoice.h
    Created: 3 Sep 2020 2:13:36pm
    Author:  Frederic Font Corbera

  ==============================================================================
*/

#pragma once

#include <JuceHeader.h>
#include "helpers_source.h"
#include "SourceSamplerVoice.h"
#include "SourceSamplerSound.h"
#include "SourceFxChain.h"
#include <array>



class SourceSamplerSynthesiser: public juce::Synthesiser
{
public:
    SourceSamplerSynthesiser();
    
    /** MIDI events received in the audio thread that need to be handled in the message thread because they
        modify the state (CC mappings, program changes). */
    struct ControlEvent
    {
        enum class Type { controller, programChange };
        Type type = Type::controller;
        int channel = 0;
        int number = 0;
        int value = 0;
    };
    
    /** Pops all pending control events and calls the given function for each of them. Call from the message thread. */
    template <typename Callback>
    void processPendingControlEvents (Callback&& callback)
    {
        const auto scope = controlEventsFifo.read (controlEventsFifo.getNumReady());
        scope.forEach ([&] (int index) { callback (controlEvents[(size_t) index]); });
    }
    
    /** The lock used by the synth while rendering/triggering voices. Hold it when modifying voices from another thread. */
    const juce::CriticalSection& getVoicesLock() const noexcept { return lock; }
    /** Returns a voice without taking the voices lock (which the audio thread holds while rendering), so the UI never
        waits for the audio thread. Only call from the message thread: voices are only added/removed there. */
    juce::SynthesiserVoice* getVoiceFromMessageThread (int index) const noexcept { return voices[index]; }
    
    void setGlobalMidiInChannel (int channel) noexcept { globalMidiInChannel = channel; }
    
    /** MPE (lower zone: master channel 1, member channels 2-16). When enabled, every sound responds to notes on any
        channel, and pitch bend, channel pressure and CC74 on member channels only affect the note on that channel. */
    void setMpeSettings (bool enabled, int perNotePitchBendRange) noexcept
    {
        mpePitchBendRange = juce::jlimit (1, 96, perNotePitchBendRange);
        mpeEnabled = enabled;
    }
    bool isMpeEnabled() const noexcept { return mpeEnabled.load(); }
    int getMpePitchBendRange() const noexcept { return mpePitchBendRange.load(); }
    int getGlobalMidiInChannel() const noexcept { return globalMidiInChannel.load(); }
    /** Current tempo (used by synced LFOs). */
    void setCurrentBpm (double newBpm) noexcept { currentBpm.store (newBpm, std::memory_order_relaxed); fxChain.setTempo (newBpm); }
    double getCurrentBpm() const noexcept { return currentBpm.load (std::memory_order_relaxed); }
    /** Audio thread: a clock of the samples rendered since the synth was created (free-running LFOs follow it). The
        time of the first sample of the sub-block being rendered (between MIDI events) is getSubBlockStartTime(), and
        that sample is getSubBlockStartSample() of the output buffer. Outside rendering (note-ons), getSampleTime() is
        the time of the next sample to render. */
    juce::int64 getSampleTime() const noexcept { return sampleTime; }
    juce::int64 getSubBlockStartTime() const noexcept { return subBlockStartTime; }
    int getSubBlockStartSample() const noexcept { return subBlockStartSample; }
    /** Audio thread: a beat clock that follows the tempo (free-running synced LFOs lock their phase to it). It counts
        beats at the current BPM, and setBeatPosition aligns it with the host's song position or the Link session
        (call it before rendering a block, with the beat at its first sample). */
    void setBeatPosition (double beat) noexcept { pendingBeat = beat; hasPendingBeat = true; }
    double getBeatAtTime (juce::int64 time) const noexcept
    {
        const double sampleRate = getSampleRate();
        return anchorBeat + (sampleRate > 0.0 ? (double) (time - anchorTime) / sampleRate * anchorBpm / 60.0 : 0.0);
    }
    
    static constexpr auto maxNumVoices = 16;
    void setSamplerVoices(int nVoices);
    void prepare (const juce::dsp::ProcessSpec& spec) noexcept;
    
    //==============================================================================
    void noteOff (const int midiChannel,
                  const int midiNoteNumber,
                  const float velocity,
                  const bool allowTailOff) override;
    void noteOn (const int midiChannel,
                 const int midiNoteNumber,
                 const float velocity) override;
    void handleMidiEvent (const juce::MidiMessage& m) override;
    
    //==============================================================================
    void setReverbParameters (juce::Reverb::Parameters params);
    /** Effects parameters (see SourceFxChain). Can be called from any thread. */
    void setFxParameter (SourceFx::Param param, float value) noexcept { fxChain.setParameter (param, value); }
    float getFxParameter (SourceFx::Param param) const noexcept { return fxChain.getParameter (param); }
    float getCompressorGainReductionDb() const noexcept { return fxChain.getCompressorGainReductionDb(); }
    float getFxInputLevelDb() const noexcept { return fxChain.getInputLevelDb(); }
    float getCompressorInputLevelDb() const noexcept { return fxChain.getCompressorInputLevelDb(); }
    
private:
    //==============================================================================
    void renderVoices (juce::AudioBuffer< float > &outputAudio, int startSample, int numSamples) override;
    void pushControlEvent (ControlEvent event) noexcept;  // Audio thread, lock free (events are dropped if FIFO is full)
    static constexpr int controlEventsFifoSize = 1024;
    juce::AbstractFifo controlEventsFifo { controlEventsFifoSize };
    std::array<ControlEvent, controlEventsFifoSize> controlEvents;
    std::atomic<int> globalMidiInChannel { 0 };
    std::atomic<double> currentBpm { SourceDefaults::bpm };
    juce::int64 sampleTime = 0, subBlockStartTime = 0;  // Audio thread
    int subBlockStartSample = 0;
    double anchorBeat = 0.0, anchorBpm = SourceDefaults::bpm, pendingBeat = 0.0;  // Beat clock (audio thread)
    juce::int64 anchorTime = 0;
    bool hasPendingBeat = false;
    std::atomic<bool> mpeEnabled { SourceDefaults::mpeEnabled };
    std::atomic<int> mpePitchBendRange { SourceDefaults::mpePitchBendRange };
    // Last per-channel MPE values (MPE controllers send these right before the note-on on the note's channel)
    std::array<int, 16> lastChannelPressure {};
    std::array<int, 16> lastSlide { 64, 64, 64, 64, 64, 64, 64, 64, 64, 64, 64, 64, 64, 64, 64, 64 };
    
    int lastModWheelValue = 0;
    int currentNumChannels = 0;
    int currentBlockSize = 0;
    SourceFxChain fxChain;
};
