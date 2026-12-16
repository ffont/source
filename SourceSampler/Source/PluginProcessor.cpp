/*
  ==============================================================================

    This file was auto-generated!

    It contains the basic framework code for a JUCE plugin processor.

  ==============================================================================
*/

#include "PluginProcessor.h"
#include "PushUI/SourcePushPage.h"
#if SOURCE_WEB_UI
#include "PluginEditor.h"
#else
#include "UI/NativeEditor.h"
#endif

#if INCLUDE_SEQUENCER
#include "defines_shepherd.h"
#endif


//==============================================================================
SourceSamplerAudioProcessor::SourceSamplerAudioProcessor()
#ifndef JucePlugin_PreferredChannelConfigurations
     : AudioProcessor (BusesProperties()
                     #if ! JucePlugin_IsMidiEffect
                      #if ! JucePlugin_IsSynth
                       .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                      #endif
                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                     #endif
                       )
#endif
{
    source.setTotalNumOutputChannels(getTotalNumOutputChannels());
    pushUI = std::make_unique<shepherd::pushui::PushUIExtension> ([this] { return std::make_unique<SourcePushPage> (source); }, this);
    
    #if JUCE_IOS
    // iOS can kill the standalone app at any time without letting it save its state, so keep the session autosaved
    // (plugin instances like the AUv3 have their state saved by the host)
    if (wrapperType == wrapperType_Standalone)
    {
        source.enableSessionAutosave(source.sourceDataLocation.getChildFile("last_session.xml"));
        // The presets folder is in the app group container (shared with the AUv3), which is not visible in the Files
        // app, so presets copied to the app's Documents folder (visible in the Files app) are imported from there
        source.enablePresetImportFolder(juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
                                            .getChildFile(SOURCE_APP_DIRECTORY_NAME).getChildFile("presets"));
        #if SOURCE_LINK
        link = std::make_unique<SourceLink>(source.sourceDataLocation.getChildFile("link_settings.xml"), source.getGlobalBpm());
        #endif
    }
    #endif
    #if INCLUDE_SEQUENCER
    sequencerCombinedBuffer.ensureSize(512 * 10);
    #endif

    // Macros as plugin parameters (always the same 16, whatever the sounds: they are mapped to sound parameters in
    // the preset). AU sorts by version hint, then hashed ID. Keep the IDs stable and expose numeric order.
    for (int i = 0; i < NUM_MACROS; ++i)
    {
        auto parameter = std::make_unique<juce::AudioParameterFloat> (juce::ParameterID ("macro" + juce::String (i + 1), i + 1),
                                                                      "Macro " + juce::String (i + 1), 0.0f, 1.0f, source.getMacroValue (i));
        macroParameters[(size_t) i] = parameter.get();
        parameter->addListener (this);
        addParameter (parameter.release());
    }
    source.onMacroValueChanged = [this] (int macroIndex, float value)
    {
        auto* parameter = macroParameters[(size_t) macroIndex];
        if (parameter != nullptr && std::abs (parameter->get() - value) > 1.0e-4f)
            parameter->setValueNotifyingHost (value);
    };
}

void SourceSamplerAudioProcessor::parameterValueChanged (int parameterIndex, float newValue)
{
    // Any thread (often the audio thread): the sampler applies it on the message thread
    for (int i = 0; i < NUM_MACROS; ++i)
        if (macroParameters[(size_t) i] != nullptr && macroParameters[(size_t) i]->getParameterIndex() == parameterIndex)
            source.setMacroValueFromHost (i, newValue);
}

SourceSamplerAudioProcessor::~SourceSamplerAudioProcessor()
{
    source.onMacroValueChanged = nullptr;
    for (auto* parameter : macroParameters)
        if (parameter != nullptr)
            parameter->removeListener (this);
}


//==============================================================================
const juce::String SourceSamplerAudioProcessor::getName() const
{
    return JucePlugin_Name;
}

bool SourceSamplerAudioProcessor::acceptsMidi() const
{
   #if JucePlugin_WantsMidiInput
    return true;
   #else
    return false;
   #endif
}

bool SourceSamplerAudioProcessor::producesMidi() const
{
   #if JucePlugin_ProducesMidiOutput
    return true;
   #else
    return false;
   #endif
}

bool SourceSamplerAudioProcessor::isMidiEffect() const
{
   #if JucePlugin_IsMidiEffect
    return true;
   #else
    return false;
   #endif
}

double SourceSamplerAudioProcessor::getTailLengthSeconds() const
{
    return 0.0;
}

int SourceSamplerAudioProcessor::getNumPrograms()
{
   return 128;
}

int SourceSamplerAudioProcessor::getCurrentProgram()
{
    // Always a valid index: the AUv3 wrapper uses it to index its factory presets, and -1 (no preset loaded from a slot)
    // made the extension crash when a host asked for the current preset
    return juce::jlimit(0, getNumPrograms() - 1, (int) source.currentPresetIndex);
}

void SourceSamplerAudioProcessor::setCurrentProgram (int index)
{
    // Hosts may call this from any thread, but loading presets modifies the state (message thread only)
    source.runOnMessageThread([index](SourceSampler& s){ s.loadPresetFromIndex(index); });
}

const juce::String SourceSamplerAudioProcessor::getProgramName (int index)
{
    const auto name = source.getPresetNameByIndex(index);
    if (name.trim().isNotEmpty())
        return name;
    if (source.getPresetFilePath(source.getPresetFilenameByIndex(index)).existsAsFile())
        return "Preset " + juce::String(index).paddedLeft('0', 3);
    return SourcePushPage::unusedProgramName;
}

void SourceSamplerAudioProcessor::changeProgramName (int index, const juce::String& newName)
{
    source.renamePreset(index, newName);
}


//==============================================================================
void SourceSamplerAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    source.prepareToPlay(sampleRate, samplesPerBlock);
    #if INCLUDE_SEQUENCER
    sequencer.prepareSequencer(samplesPerBlock, sampleRate);
    #endif
}

void SourceSamplerAudioProcessor::releaseResources()
{
    source.releaseResources();
}

#ifndef JucePlugin_PreferredChannelConfigurations
bool SourceSamplerAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
  #if JucePlugin_IsMidiEffect
    ignoreUnused (layouts);
    return true;
  #else
    // This is the place where you check if the layout is supported.
    // In this template code we only support mono or stereo.
    if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::mono()
     && layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
        return false;

    // This checks if the input layout matches the output layout
   #if ! JucePlugin_IsSynth
    if (layouts.getMainOutputChannelSet() != layouts.getMainInputChannelSet())
        return false;
   #endif

    return true;
  #endif
}
#endif

void SourceSamplerAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    #if INCLUDE_SEQUENCER
    int sliceNumSamples = buffer.getNumSamples();
    sequencer.getNextMIDISlice(sliceNumSamples);
    sequencerCombinedBuffer.clear();
    for (auto deviceData: *sequencer.getMidiOutDevices()){
        if (deviceData != nullptr && deviceData->name == INTERNAL_OUTPUT_MIDI_DEVICE_NAME){
            sequencerCombinedBuffer.addEvents(deviceData->buffer, 0, sliceNumSamples, 0);
        }
    }
    midiMessages.addEvents(sequencerCombinedBuffer, 0, sliceNumSamples, 0);  // Combine sequencer MIDI messages with plugin's input message stream
    #endif
    keyboardState.processNextMidiBuffer(midiMessages, 0, buffer.getNumSamples(), true);
    
    // Tempo for synced LFOs: Ableton Link (when on), the host's tempo (plugins) or the global tempo setting
    double bpm = source.getGlobalBpm();
    auto tempoSource = SourceSampler::TempoSource::internal;
    #if SOURCE_LINK
    if (link != nullptr && link->isEnabled()){
        bpm = link->getTempoAudioThread();
        tempoSource = SourceSampler::TempoSource::link;
        source.setCurrentBeatPosition(link->getBeatAudioThread());
    }
    #endif
    if (tempoSource == SourceSampler::TempoSource::internal && wrapperType != wrapperType_Standalone){
        if (auto* playHead = getPlayHead()){
            if (auto position = playHead->getPosition()){
                if (auto hostBpm = position->getBpm(); hostBpm.hasValue() && *hostBpm > 0.0){
                    bpm = *hostBpm;
                    tempoSource = SourceSampler::TempoSource::host;
                    // Free-running synced LFOs follow the song position while the host plays
                    if (auto ppq = position->getPpqPosition(); ppq.hasValue() && position->getIsPlaying())
                        source.setCurrentBeatPosition(*ppq);
                }
            }
        }
    }
    source.setCurrentTempo(juce::jlimit(SourceHelpers::minBpm, SourceHelpers::maxBpm, bpm), tempoSource);
    
    source.processBlock(buffer, midiMessages);
    #if SOURCE_LINK
    if (link != nullptr)
        link->process(buffer, buffer.getNumSamples(), getSampleRate());  // Link Audio: SOURCE's output to the Link session
    #endif
}

//==============================================================================
bool SourceSamplerAudioProcessor::hasEditor() const
{
    return true; // (change this to false if you choose to not supply an editor)
}

juce::AudioProcessorEditor* SourceSamplerAudioProcessor::createEditor()
{
    #if SOURCE_WEB_UI
    return new SourceSamplerAudioProcessorEditor (*this);
    #else
    return new SourceNativeEditor (*this);
    #endif
}

void SourceSamplerAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    // Save current state information to memory block
    std::unique_ptr<juce::XmlElement> xml ( source.getStateToSave().createXml());
    if (xml != nullptr)
        copyXmlToBinary (*xml, destData);
}

void SourceSamplerAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    // Called by the plugin host to load state stored in host into plugin
    DBG("> Running setStateInformation");
    std::unique_ptr<juce::XmlElement> xmlState (getXmlFromBinary (data, sizeInBytes));
    if (xmlState.get() != nullptr){
        // Hosts may call this from any thread, but the state can only be modified in the message thread
        juce::ValueTree newState = juce::ValueTree::fromXml(*xmlState.get());
        source.runOnMessageThread([newState](SourceSampler& s){ s.loadPresetFromStateInformation(newState); });
    }
}

//==============================================================================
// This creates new instances of the plugin..
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SourceSamplerAudioProcessor();
}

void SourceSamplerAudioProcessor::updateTrackProperties (const TrackProperties& properties)
{
    if (pushUI != nullptr)
        pushUI->trackPropertiesChanged (properties);
}
