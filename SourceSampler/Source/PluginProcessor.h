/*
  ==============================================================================

    This file was auto-generated!

    It contains the basic framework code for a JUCE plugin processor.

  ==============================================================================
*/

#pragma once

#include <JuceHeader.h>
#include "SourceSampler.h"
#include "PushUI/client/ShepherdPushUI.h"
#if SOURCE_LINK
#include "SourceLink.h"
#endif
#if INCLUDE_SEQUENCER
#include "Sequencer.h"
#endif


//==============================================================================
/**
*/
class SourceSamplerAudioProcessor  : public juce::AudioProcessor,
                                     private juce::AudioProcessorParameter::Listener
{
public:
    //==============================================================================
    SourceSamplerAudioProcessor();
    ~SourceSamplerAudioProcessor() override;
    
    //==============================================================================
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;

   #ifndef JucePlugin_PreferredChannelConfigurations
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
   #endif

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    //==============================================================================
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;

    //==============================================================================
    const juce::String getName() const override;
    bool acceptsMidi() const override;
    bool producesMidi() const override;
    bool isMidiEffect() const override;
    double getTailLengthSeconds() const override;

    //==============================================================================
    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int index, const juce::String& newName) override;
    
    //==============================================================================
    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;
    
    SourceSampler source;

    /** Shepherd (the Push 2/3 sequencer) gives the plugin's track name: SOURCE's page on the Push (PushUI/). */
    void updateTrackProperties (const TrackProperties& properties) override;
    
    /** On-screen keyboard state (notes played from the editor's keyboard are merged into the MIDI input). */
    juce::MidiKeyboardState keyboardState;
    
    #if SOURCE_LINK
    /** Ableton Link and Link Audio (only in the iPad standalone app, nullptr otherwise). */
    std::unique_ptr<SourceLink> link;
    #endif
    
    #if INCLUDE_SEQUENCER
    Sequencer sequencer;
    juce::MidiBuffer sequencerCombinedBuffer;
    #endif

private:
    std::unique_ptr<shepherd::pushui::PushUIExtension> pushUI;  // Made in the constructor (after source)
    // The macros as plugin parameters ("Macro 1" to "Macro 16", 0 to 1), for host automation. Changes from the host
    // are passed to the sampler (any thread), changes from the sampler update them (message thread).
    std::array<juce::AudioParameterFloat*, NUM_MACROS> macroParameters {};
    void parameterValueChanged (int parameterIndex, float newValue) override;
    void parameterGestureChanged (int, bool) override {}

    //==============================================================================
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SourceSamplerAudioProcessor)
};
