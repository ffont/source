/*
  ==============================================================================

    SourceFxChain.h

    Effects applied to the output of the sampler, in this order:
    drive -> chorus -> EQ (4-band parametric) -> delay -> reverb -> compressor.

    The parameters of all effects but reverb are described in a table (see
    getFxParameterInfos), which is used to store them in the preset state, to
    handle the /set_fx_parameter action and to build the UI. Parameters can be
    set from any thread: they are stored in atomics and applied to the
    processors in the audio thread.

  ==============================================================================
*/

#pragma once

#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <complex>


namespace SourceFx
{
    enum class Param
    {
        driveEnabled, driveAmount, driveOutput, driveMix,
        chorusEnabled, chorusRate, chorusDepth, chorusCentreDelay, chorusFeedback, chorusMix,
        eqEnabled, eqLowFreq, eqLowGain, eqLowQ, eqMid1Freq, eqMid1Gain, eqMid1Q, eqMid2Freq, eqMid2Gain, eqMid2Q,
        eqHighFreq, eqHighGain, eqHighQ,
        delayEnabled, delayTime, delayFeedback, delayDamping, delayMix, delayPingPong,
        reverbEnabled,
        compressorEnabled, compressorThreshold, compressorRatio, compressorAttack, compressorRelease, compressorMakeup,
        // Tempo sync of the rate/time parameters: "<param>Sync" (on/off) and "<param>Division" (index in
        // SourceHelpers::getSyncDivisions: one cycle per division for rates, the delay time for the delay)
        chorusRateSync, chorusRateDivision, delayTimeSync, delayTimeDivision,
        numParams
    };
    constexpr int numParams = (int) Param::numParams;

    struct ParamInfo
    {
        const char* id;          // Property name in the preset state (and in the /set_fx_parameter action)
        const char* effect;      // Effect the parameter belongs to
        const char* label;
        float minValue, maxValue, defaultValue, interval;
        const char* unit;
        bool isToggle;           // On/off parameters (0 or 1)
        float skewMidPoint;      // Value at the middle of the slider (0 means linear)

        juce::Identifier getIdentifier() const { return juce::Identifier (id); }
    };

    inline const std::array<ParamInfo, numParams>& getParamInfos()
    {
        static const std::array<ParamInfo, numParams> infos {{
            { "fxDriveEnabled",           "Drive",      "On",            0.0f,    1.0f,    0.0f,   1.0f,   "",   true,  0.0f },
            { "fxDriveAmount",            "Drive",      "Drive",         0.0f,   40.0f,   12.0f,   0.1f,   "dB", false, 0.0f },
            { "fxDriveOutput",            "Drive",      "Output",      -30.0f,    6.0f,   -6.0f,   0.1f,   "dB", false, 0.0f },
            { "fxDriveMix",               "Drive",      "Mix",           0.0f,    1.0f,    1.0f,   0.01f,  "",   false, 0.0f },

            { "fxChorusEnabled",          "Chorus",     "On",            0.0f,    1.0f,    0.0f,   1.0f,   "",   true,  0.0f },
            { "fxChorusRate",             "Chorus",     "Rate",          0.05f,  10.0f,    0.8f,   0.01f,  "Hz", false, 1.0f },
            { "fxChorusDepth",            "Chorus",     "Depth",         0.0f,    1.0f,    0.3f,   0.01f,  "",   false, 0.0f },
            { "fxChorusCentreDelay",      "Chorus",     "Delay",         1.0f,   30.0f,    7.0f,   0.1f,   "ms", false, 0.0f },
            { "fxChorusFeedback",         "Chorus",     "Feedback",     -0.95f,   0.95f,   0.0f,   0.01f,  "",   false, 0.0f },
            { "fxChorusMix",              "Chorus",     "Mix",           0.0f,    1.0f,    0.5f,   0.01f,  "",   false, 0.0f },

            // 4-band parametric EQ: low shelf, two peaks and high shelf (frequency, gain and Q of each band)
            { "fxEQEnabled",              "EQ",         "On",            0.0f,    1.0f,    0.0f,   1.0f,   "",   true,  0.0f },
            { "fxEQLowFreq",              "EQ",         "Freq",         20.0f, 20000.0f, 100.0f,   1.0f,   "Hz", false, 1000.0f },
            { "fxEQLowGain",              "EQ",         "Gain",        -18.0f,   18.0f,    0.0f,   0.1f,   "dB", false, 0.0f },
            { "fxEQLowQ",                 "EQ",         "Q",             0.1f,   10.0f,    0.71f,  0.01f,  "",   false, 1.0f },
            { "fxEQMid1Freq",             "EQ",         "Freq",         20.0f, 20000.0f, 500.0f,   1.0f,   "Hz", false, 1000.0f },
            { "fxEQMid1Gain",             "EQ",         "Gain",        -18.0f,   18.0f,    0.0f,   0.1f,   "dB", false, 0.0f },
            { "fxEQMid1Q",                "EQ",         "Q",             0.1f,   10.0f,    1.0f,   0.01f,  "",   false, 1.0f },
            { "fxEQMid2Freq",             "EQ",         "Freq",         20.0f, 20000.0f, 2500.0f,  1.0f,   "Hz", false, 1000.0f },
            { "fxEQMid2Gain",             "EQ",         "Gain",        -18.0f,   18.0f,    0.0f,   0.1f,   "dB", false, 0.0f },
            { "fxEQMid2Q",                "EQ",         "Q",             0.1f,   10.0f,    1.0f,   0.01f,  "",   false, 1.0f },
            { "fxEQHighFreq",             "EQ",         "Freq",         20.0f, 20000.0f, 8000.0f,  1.0f,   "Hz", false, 1000.0f },
            { "fxEQHighGain",             "EQ",         "Gain",        -18.0f,   18.0f,    0.0f,   0.1f,   "dB", false, 0.0f },
            { "fxEQHighQ",                "EQ",         "Q",             0.1f,   10.0f,    0.71f,  0.01f,  "",   false, 1.0f },

            { "fxDelayEnabled",           "Delay",      "On",            0.0f,    1.0f,    0.0f,   1.0f,   "",   true,  0.0f },
            { "fxDelayTime",              "Delay",      "Time",          1.0f, 2000.0f,  350.0f,   1.0f,   "ms", false, 300.0f },
            { "fxDelayFeedback",          "Delay",      "Feedback",      0.0f,    0.95f,   0.4f,   0.01f,  "",   false, 0.0f },
            { "fxDelayDamping",           "Delay",      "Damping",     500.0f, 20000.0f, 6000.0f, 1.0f,   "Hz", false, 4000.0f },
            { "fxDelayMix",               "Delay",      "Mix",           0.0f,    1.0f,    0.35f,  0.01f,  "",   false, 0.0f },
            { "fxDelayPingPong",          "Delay",      "Ping-pong",     0.0f,    1.0f,    0.0f,   1.0f,   "",   true,  0.0f },

            // The other reverb parameters are set with /set_reverb_parameters. Off by default (presets from before this
            // switch existed get it on if they used the reverb, see SourceSampler::loadPresetFromStateInformation).
            { "fxReverbEnabled",          "Reverb",     "On",            0.0f,    1.0f,    0.0f,   1.0f,   "",   true,  0.0f },

            { "fxCompressorEnabled",      "Compressor", "On",            0.0f,    1.0f,    0.0f,   1.0f,   "",   true,  0.0f },
            { "fxCompressorThreshold",    "Compressor", "Threshold",   -60.0f,    0.0f,  -18.0f,   0.1f,   "dB", false, 0.0f },
            { "fxCompressorRatio",        "Compressor", "Ratio",         1.0f,   20.0f,    4.0f,   0.1f,   ":1", false, 4.0f },
            { "fxCompressorAttack",       "Compressor", "Attack",        0.1f,  200.0f,   10.0f,   0.1f,   "ms", false, 20.0f },
            { "fxCompressorRelease",      "Compressor", "Release",       5.0f, 2000.0f,  150.0f,   1.0f,   "ms", false, 200.0f },
            { "fxCompressorMakeup",       "Compressor", "Makeup",        0.0f,   24.0f,    0.0f,   0.1f,   "dB", false, 0.0f },
            { "fxChorusRateSync",         "Chorus",     "Sync",          0.0f,    1.0f,    0.0f,   1.0f,   "",   true,  0.0f },
            { "fxChorusRateDivision",     "Chorus",     "Rate",          0.0f,   17.0f,    3.0f,   1.0f,   "",   false, 0.0f },  // "1 bar"
            { "fxDelayTimeSync",          "Delay",      "Sync",          0.0f,    1.0f,    0.0f,   1.0f,   "",   true,  0.0f },
            { "fxDelayTimeDivision",      "Delay",      "Time",          0.0f,   17.0f,   10.0f,   1.0f,   "",   false, 0.0f },  // "1/8 D"
        }};
        return infos;
    }

    inline const ParamInfo& getParamInfo (Param p) { return getParamInfos()[(size_t) p]; }

    /** Index of the parameter with the given id, or -1. */
    inline int findParam (const juce::String& id)
    {
        const auto& infos = getParamInfos();
        for (size_t i = 0; i < infos.size(); ++i)
            if (id == infos[i].id)
                return (int) i;
        return -1;
    }

    /** Effects with a card built from the table, in processing order (reverb, processed between delay and compressor,
        only has its on/off switch in the table: its other parameters are set with /set_reverb_parameters). */
    inline juce::StringArray getEffectNames() { return { "Drive", "Chorus", "EQ", "Delay", "Compressor" }; }

    //==============================================================================
    // EQ bands (also used by the UI to draw the response)
    enum class EqBandType { lowShelf, peak, highShelf };
    struct EqBand
    {
        const char* name;
        EqBandType type;
        Param frequency, gain, q;
    };
    constexpr int numEqBands = 4;
    inline const std::array<EqBand, numEqBands>& getEqBands()
    {
        static const std::array<EqBand, numEqBands> bands {{
            { "Low",  EqBandType::lowShelf,  Param::eqLowFreq,  Param::eqLowGain,  Param::eqLowQ },
            { "Mid 1", EqBandType::peak,     Param::eqMid1Freq, Param::eqMid1Gain, Param::eqMid1Q },
            { "Mid 2", EqBandType::peak,     Param::eqMid2Freq, Param::eqMid2Gain, Param::eqMid2Q },
            { "High", EqBandType::highShelf, Param::eqHighFreq, Param::eqHighGain, Param::eqHighQ },
        }};
        return bands;
    }

    /** Biquad coefficients of a band ({ b0, b1, b2, a0, a1, a2 }, no allocation). The frequency is limited below
        Nyquist. */
    inline std::array<float, 6> getEqBandCoefficients (EqBandType type, double sampleRate, float frequency, float q, float gainDb)
    {
        using Coefficients = juce::dsp::IIR::ArrayCoefficients<float>;
        const float f = juce::jlimit (10.0f, (float) sampleRate * 0.49f, frequency);
        const float gain = juce::Decibels::decibelsToGain (gainDb);
        switch (type)
        {
            case EqBandType::lowShelf:  return Coefficients::makeLowShelf (sampleRate, f, q, gain);
            case EqBandType::highShelf: return Coefficients::makeHighShelf (sampleRate, f, q, gain);
            case EqBandType::peak:      break;
        }
        return Coefficients::makePeakFilter (sampleRate, f, q, gain);
    }

    /** Magnitude response (linear) of biquad coefficients ({ b0, b1, b2, a0, a1, a2 }) at a frequency. */
    inline double getBiquadMagnitude (const std::array<float, 6>& c, double frequency, double sampleRate)
    {
        const std::complex<double> z = std::polar (1.0, -juce::MathConstants<double>::twoPi * frequency / sampleRate);
        const auto numerator = (double) c[0] + (double) c[1] * z + (double) c[2] * z * z;
        const auto denominator = (double) c[3] + (double) c[4] * z + (double) c[5] * z * z;
        return std::abs (numerator / denominator);
    }
}


class SourceFxChain
{
public:
    SourceFxChain();

    void prepare (const juce::dsp::ProcessSpec& spec);
    void reset();
    void process (const juce::dsp::ProcessContextReplacing<float>& context);  // Audio thread

    /** Can be called from any thread. Values are clamped to the parameter range. */
    void setParameter (SourceFx::Param param, float value) noexcept;
    float getParameter (SourceFx::Param param) const noexcept { return parameters[(size_t) param].load(); }

    /** Tempo used by the synced rates/times (any thread). */
    void setTempo (double bpm) noexcept { tempo.store (bpm, std::memory_order_relaxed); }
    /** Can be called from any thread (applied in the audio thread). dryLevel = 1 is unity gain. */
    void setReverbParameters (const juce::Reverb::Parameters& params);

    static constexpr float maxDelayTimeMs = 2000.0f;

    /** Gain reduction applied by the compressor in the last block (dB, <= 0; 0 when it is off), measured as the level
        after the compressor (before the makeup gain) relative to the level before it. Any thread. */
    float getCompressorGainReductionDb() const noexcept { return compressorGainReductionDb.load (std::memory_order_relaxed); }
    /** Levels (dBFS, RMS of the last block, -100 for silence) at the input of the chain and at the input of the
        compressor, for the UI's visualizations. Any thread. */
    float getInputLevelDb() const noexcept { return inputLevelDb.load (std::memory_order_relaxed); }
    float getCompressorInputLevelDb() const noexcept { return compressorInputLevelDb.load (std::memory_order_relaxed); }

private:
    bool isOn (SourceFx::Param p) const noexcept { return currentValues[(size_t) p] >= 0.5f; }
    float value (SourceFx::Param p) const noexcept { return currentValues[(size_t) p]; }
    void updateProcessors();  // Audio thread: applies changed parameters
    void processDrive (juce::dsp::AudioBlock<float>& block);
    void processDelay (juce::dsp::AudioBlock<float>& block);

    std::array<std::atomic<float>, SourceFx::numParams> parameters;
    std::array<float, SourceFx::numParams> currentValues {};
    bool firstUpdate = true;
    std::atomic<double> tempo { 120.0 };
    std::atomic<float> compressorGainReductionDb { 0.0f };
    std::atomic<float> inputLevelDb { -100.0f }, compressorInputLevelDb { -100.0f };
    double currentTempo = 0.0;
    float getChorusRate() const noexcept;
    float getDelayTimeMs() const noexcept;

    // Reverb parameters are set as a whole from other threads
    juce::SpinLock reverbParametersLock;
    juce::Reverb::Parameters pendingReverbParameters;
    std::atomic<bool> reverbParametersChanged { false };

    double sampleRate = 44100.0;
    int numChannels = 2;

    juce::dsp::Chorus<float> chorus;
    using EqFilter = juce::dsp::ProcessorDuplicator<juce::dsp::IIR::Filter<float>, juce::dsp::IIR::Coefficients<float>>;
    std::array<EqFilter, SourceFx::numEqBands> eqFilters;
    juce::dsp::Reverb reverb;
    juce::dsp::Compressor<float> compressor;
    juce::dsp::Gain<float> compressorMakeup;

    juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::Linear> delayLine { 2 };
    juce::SmoothedValue<float> delayTimeSamples;
    std::array<float, 2> delayDampingState {};
    float delayDampingCoefficient = 0.0f;
    juce::SmoothedValue<float> driveGain, driveOutputGain, driveMix;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SourceFxChain)
};
