/*
  ==============================================================================

    UITests.cpp - tests for the sounds map and the search panel (no network)

  ==============================================================================
*/

#include <JuceHeader.h>
#include "UI/SoundMapComponent.h"
#include "UI/SearchPanel.h"
#include "UI/SoundGraphs.h"
#include "UI/CCLicenseIcons.h"
#include "UI/SoundListComponent.h"
#include "UI/KeyboardLayoutRow.h"
#include "SourceSampler.h"
#include "TestUtils.h"


namespace
{
    juce::MouseEvent makeMouseEvent (juce::Component& component, juce::Point<float> position, juce::ModifierKeys mods = {})
    {
        const auto now = juce::Time::getCurrentTime();
        return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), position, mods,
                                 juce::MouseInputSource::defaultPressure, 0.0f, 0.0f, 0.0f, 0.0f,
                                 &component, &component, now, position, now, 1, false);
    }

    std::shared_ptr<std::vector<FreesoundSearchResult>> makeResults()
    {
        auto results = std::make_shared<std::vector<FreesoundSearchResult>>();
        const std::array<std::pair<float, float>, 3> positions {{ { -0.5f, 0.0f }, { 0.5f, 0.0f }, { 0.0f, 0.5f } }};
        for (int i = 0; i < 3; ++i)
        {
            FreesoundSearchResult r;
            r.id = 1000 + i;
            r.name = "Sound " + juce::String (i);
            r.username = "user";
            r.license = "http://creativecommons.org/publicdomain/zero/1.0/";
            r.format = "wav";
            r.duration = 1.5;
            r.filesize = 12345;
            r.previewURL = "http://127.0.0.1:9/" + juce::String (r.id) + ".ogg";  // Nothing listens there: downloads fail quickly
            r.x = positions[(size_t) i].first;
            r.y = positions[(size_t) i].second;
            r.hasPosition = true;
            r.tristimulus = { 0.1f, 0.2f, 0.7f };
            results->push_back (r);
        }
        return results;
    }
}


class SoundMapTests : public juce::UnitTest
{
public:
    SoundMapTests() : juce::UnitTest ("Sounds map", "Source") {}

    void runTest() override
    {
        SoundMapComponent map;
        map.setSize (400, 400);
        map.setResults (makeResults());
        int clicked = -1;
        map.onSoundClicked = [&clicked] (int index) { clicked = index; };

        beginTest ("Sounds are found at their screen positions");
        for (int i = 0; i < 3; ++i)
            expectEquals (map.getSoundAt (map.getScreenPosition (i)), i);
        expectEquals (map.getSoundAt ({ 5.0f, 5.0f }), -1);
        expectEquals (map.getScreenPosition (1).x - map.getScreenPosition (0).x, 400.0f * 0.36f, "Map fits the component");

        beginTest ("Clicking a sound selects it, dragging doesn't");
        {
            const auto p = map.getScreenPosition (2);
            map.mouseDown (makeMouseEvent (map, p));
            map.mouseUp (makeMouseEvent (map, p));
            expectEquals (clicked, 2);
            clicked = -1;
            map.mouseDown (makeMouseEvent (map, p));
            map.mouseDrag (makeMouseEvent (map, p + juce::Point<float> (30.0f, 0.0f)));
            map.mouseUp (makeMouseEvent (map, p + juce::Point<float> (30.0f, 0.0f)));
            expectEquals (clicked, -1);
            map.resetView();
        }

        beginTest ("Dragging moves the map");
        {
            const auto before = map.getScreenPosition (0);
            map.mouseDown (makeMouseEvent (map, { 100.0f, 100.0f }));
            map.mouseDrag (makeMouseEvent (map, { 150.0f, 120.0f }));
            map.mouseUp (makeMouseEvent (map, { 150.0f, 120.0f }));
            const auto after = map.getScreenPosition (0);
            expectWithinAbsoluteError (after.x - before.x, 50.0f, 0.01f);
            expectWithinAbsoluteError (after.y - before.y, 20.0f, 0.01f);
            map.resetView();
        }

        beginTest ("Zooming keeps the point under the pointer");
        {
            const auto pointer = map.getScreenPosition (1);
            const float distanceBefore = map.getScreenPosition (0).getDistanceFrom (pointer);
            juce::MouseWheelDetails wheel { 0.0f, 0.3f, false, false, false };
            map.mouseWheelMove (makeMouseEvent (map, pointer), wheel);
            expectWithinAbsoluteError (map.getScreenPosition (1).getDistanceFrom (pointer), 0.0f, 0.01f);
            // A wheel step of 0.3 zooms by exp (0.3 * 0.6) = 1.2 (slow enough to aim)
            expectWithinAbsoluteError (map.getScreenPosition (0).getDistanceFrom (pointer), distanceBefore * std::exp (0.18f), distanceBefore * 0.01f);
            map.mouseMagnify (makeMouseEvent (map, pointer), 0.5f);
            expectWithinAbsoluteError (map.getScreenPosition (1).getDistanceFrom (pointer), 0.0f, 0.01f);
            map.resetView();
        }

        beginTest ("Alt+drag selects the sounds in a rectangle");
        {
            std::set<int> selected;
            map.onSoundsSelectedInRectangle = [&selected] (const std::set<int>& indices) { selected = indices; };
            const auto alt = juce::ModifierKeys (juce::ModifierKeys::altModifier);
            const auto p1 = map.getScreenPosition (1);
            const auto viewBefore = map.getScreenPosition (0);
            map.mouseDown (makeMouseEvent (map, p1 - juce::Point<float> (10.0f, 10.0f), alt));
            map.mouseDrag (makeMouseEvent (map, p1 + juce::Point<float> (10.0f, 10.0f), alt));
            map.mouseUp (makeMouseEvent (map, p1 + juce::Point<float> (10.0f, 10.0f), alt));
            expect (selected == std::set<int> { 1 }, "Only the sound in the rectangle");
            expect (map.getScreenPosition (0) == viewBefore, "The map didn't move");
            map.onSoundsSelectedInRectangle = nullptr;
        }

        beginTest ("Right-drag rotates the map around its centre");
        {
            const auto centre = map.getLocalBounds().getCentre().toFloat();
            const float distance01 = map.getScreenPosition (0).getDistanceFrom (map.getScreenPosition (1));
            const auto alt = juce::ModifierKeys (juce::ModifierKeys::rightButtonModifier);
            map.mouseDown (makeMouseEvent (map, centre + juce::Point<float> (100.0f, 0.0f), alt));
            map.mouseDrag (makeMouseEvent (map, centre + juce::Point<float> (0.0f, 100.0f), alt));  // A quarter turn
            map.mouseUp (makeMouseEvent (map, centre + juce::Point<float> (0.0f, 100.0f), alt));
            expectWithinAbsoluteError (map.getScreenPosition (0).getDistanceFrom (map.getScreenPosition (1)), distance01, 0.01f, "Rotation keeps distances");
            const auto p1 = map.getScreenPosition (1) - centre;
            expectWithinAbsoluteError (p1.x, 0.0f, 0.01f, "Sound on the right moved below the centre");
            expectWithinAbsoluteError (p1.y, 400.0f * 0.36f * 0.5f, 0.01f);
            map.mouseDoubleClick (makeMouseEvent (map, { 5.0f, 5.0f }));
            expectWithinAbsoluteError (map.getScreenPosition (1).y - centre.y, 0.0f, 0.01f, "Double click resets the view");
        }
    }
};


class SearchPanelTests : public juce::UnitTest
{
public:
    SearchPanelTests() : juce::UnitTest ("Search panel", "Source") {}

    void runTest() override
    {
        TestUtils::TemporaryFolder tmp;
        SourceSampler sampler (tmp.folder);
        sampler.prepareToPlay (48000.0, 256);
        auto preset = [&sampler] { return sampler.state.getChildWithName (SourceIDs::PRESET); };
        SourceActionSender actions { [&sampler] (const juce::String& message) { sampler.actionListenerCallback (message); } };
        SearchPanel panel (sampler.freesoundSearch, actions, preset);
        panel.setSize (1000, 600);
        sampler.freesoundSearch.setResults (makeResults());
        TestUtils::runMessageLoopFor (50);  // Change messages are asynchronous

        beginTest ("Results can be selected and added to the preset");
        {
            panel.selectResult (1, false);
            expectEquals (panel.getSelectedIndex(), 1);
            panel.addResultToPreset (1);
            auto sound = preset().getChild (0);
            expect (sound.hasType (SourceIDs::SOUND));
            auto sample = sound.getChildWithName (SourceIDs::SOUND_SAMPLE);
            expectEquals ((int) sample.getProperty (SourceIDs::soundId), 1001);
            expectEquals (sample.getProperty (SourceIDs::name).toString(), juce::String ("Sound 1"));
            expectEquals (sample.getProperty (SourceIDs::previewURL).toString(), juce::String ("http://127.0.0.1:9/1001.ogg"));
            expect ((bool) sample.getProperty (SourceIDs::soundFromFreesound));
            expect (juce::BigInteger().toString (16) != sound.getProperty (SourceIDs::midiNotes).toString(), "Notes were assigned");
        }

        beginTest ("New results reset the selection");
        {
            sampler.freesoundSearch.setResults (makeResults());
            TestUtils::runMessageLoopFor (50);
            expectEquals (panel.getSelectedIndex(), -1);
        }
        // Let the (failing) download finish before the sampler is destroyed
        TestUtils::runMessageLoopUntil ([&] { return (bool) preset().getChild (0).getProperty (SourceIDs::allSoundsLoaded); }, 20000);
    }
};



/** Time taken by the spectra of the filter graph (FFT per voice and drawing), for several zero padding factors.
    Logs the times (run "SourceSamplerTests 'Spectrum performance'" on a Release build for meaningful numbers). */
class SpectrumPerformanceTests : public juce::UnitTest
{
public:
    SpectrumPerformanceTests() : juce::UnitTest ("Spectrum performance", "Source") {}

    void runTest() override
    {
        beginTest ("FFT and drawing of the spectra");
        juce::Random random (1);
        std::vector<float> signal ((size_t) SpectrumAnalyser::windowSize);
        for (auto& sample : signal)
            sample = random.nextFloat() * 2.0f - 1.0f;

        for (int factor : { 1, 2, 4, 8 })
        {
            SpectrumAnalyser analyser (factor);
            std::vector<float> levels;
            constexpr int numRuns = 200;
            const double start = juce::Time::getMillisecondCounterHiRes();
            for (int run = 0; run < numRuns; ++run)
                analyser.compute ([&] (int i) { return signal[(size_t) i]; }, levels);
            const double fftMs = (juce::Time::getMillisecondCounterHiRes() - start) / numRuns;
            expectEquals ((int) levels.size(), SpectrumAnalyser::windowSize * factor / 2 + 1);

            // Drawing the filter graph (at the size it has on the iPad, 2x scale) with 1 and 16 spectra
            for (int numSpectra : { 1, 16 })
            {
                FilterGraphComponent graph;
                graph.setSize (300, 96);
                std::vector<FilterGraphComponent::Spectrum> spectra;
                for (int v = 0; v < numSpectra; ++v)
                    spectra.push_back ({ SourceColours::voiceColour (v), levels, 48000.0 });
                graph.setSpectra (spectra);
                juce::Image image (juce::Image::ARGB, 600, 192, true);
                constexpr int numPaints = 50;
                const double paintStart = juce::Time::getMillisecondCounterHiRes();
                for (int run = 0; run < numPaints; ++run)
                {
                    juce::Graphics g (image);
                    g.addTransform (juce::AffineTransform::scale (2.0f));
                    graph.paintEntireComponent (g, false);
                }
                const double paintMs = (juce::Time::getMillisecondCounterHiRes() - paintStart) / numPaints;
                logMessage ("Zero padding x" + juce::String (factor) + ": FFT " + juce::String (fftMs, 3) + " ms per voice, drawing with "
                            + juce::String (numSpectra) + " spectra " + juce::String (paintMs, 3) + " ms");
            }
        }
    }
};

class EnvelopeTimeControlTests : public juce::UnitTest
{
public:
    EnvelopeTimeControlTests() : juce::UnitTest ("Envelope time controls", "Source") {}

    void runTest() override
    {
        beginTest ("Envelope time sliders parse and show ms and s");
        juce::Slider slider;
        SourceControls::setEnvelopeTimeRange (slider, 20.0);
        expectWithinAbsoluteError (slider.getValueFromText ("10 ms"), 0.01, 1.0e-9);
        expectWithinAbsoluteError (slider.getValueFromText ("2.5 s"), 2.5, 1.0e-9);
        slider.setValue (2.5);
        expectWithinAbsoluteError (slider.getValueFromText ("3"), 3.0, 1.0e-9, "Plain numbers are in the unit shown (s)");
        slider.setValue (0.01);
        expectWithinAbsoluteError (slider.getValueFromText ("30"), 0.03, 1.0e-9, "Plain numbers are in the unit shown (ms)");
        expectEquals (slider.getTextFromValue (slider.getValue()), juce::String ("10 ms"));
        slider.setValue (slider.getValueFromText ("10 ms"));
        expectWithinAbsoluteError (slider.getValue(), 0.01, 1.0e-9);
        expectWithinAbsoluteError (slider.proportionOfLengthToValue (0.5), SourceHelpers::envelopeTimeFromProportion (0.5, 20.0), 1.0e-9);
    }
};

class LicenseIconTests : public juce::UnitTest
{
public:
    LicenseIconTests() : juce::UnitTest ("Creative Commons icons", "Source") {}

    void runTest() override
    {
        beginTest ("Every icon draws its circle and a symbol inside it");
        const juce::StringArray codes { "cc", "by", "nc", "sa", "nd", "zero", "sampling" };
        const int size = 64;
        juce::Image all (juce::Image::ARGB, size * codes.size(), size, true);
        {
            juce::Graphics g (all);
            for (int i = 0; i < codes.size(); ++i)
                CCLicenseIcons::drawIcon (g, codes[i], juce::Rectangle<float> ((float) (i * size), 0.0f, (float) size, (float) size).reduced (4.0f), juce::Colours::white);
        }
        for (int i = 0; i < codes.size(); ++i)
        {
            // The centre of the icon (inside the circle) has some drawn pixels
            int drawn = 0;
            for (int y = size / 4; y < size * 3 / 4; ++y)
                for (int x = i * size + size / 4; x < i * size + size * 3 / 4; ++x)
                    drawn += all.getPixelAt (x, y).getAlpha() > 128 ? 1 : 0;
            expectGreaterThan (drawn, 20, codes[i]);
        }
        // SOURCE_TEST_ICONS_PNG=<file> saves the icons to look at them
        const auto path = juce::SystemStats::getEnvironmentVariable ("SOURCE_TEST_ICONS_PNG", {});
        if (path.isNotEmpty())
        {
            juce::File file (path);
            file.deleteFile();
            juce::FileOutputStream stream (file);
            juce::Image onDark (juce::Image::RGB, all.getWidth(), all.getHeight(), true);
            juce::Graphics g (onDark);
            g.fillAll (juce::Colour (0xff141414));
            g.drawImageAt (all, 0, 0);
            juce::PNGImageFormat().writeImageToStream (onDark, stream);
        }
    }
};

class SoundListTests : public juce::UnitTest
{
public:
    SoundListTests() : juce::UnitTest ("Sound list", "Source") {}

    void runTest() override
    {
        beginTest ("A sound replaced in its place (e.g. by a similar one) stays selected; a removed one selects All sounds");
        SoundListComponent list ({});
        juce::ValueTree preset (SourceIDs::PRESET);
        for (int i = 0; i < 3; ++i)
            preset.addChild (SourceHelpers::createEmptySourceSoundState(), -1, nullptr);
        list.updateFromState (preset);
        const auto second = preset.getChild (1).getProperty (SourceIDs::uuid).toString();
        list.selectSound (second);
        expectEquals (list.getSelectedSoundUUID(), second);

        auto replacement = SourceHelpers::createEmptySourceSoundState();
        preset.removeChild (1, nullptr);
        preset.addChild (replacement, 1, nullptr);
        list.updateFromState (preset);
        expectEquals (list.getSelectedSoundUUID(), replacement.getProperty (SourceIDs::uuid).toString());

        preset.removeChild (1, nullptr);
        list.updateFromState (preset);
        expectEquals (list.getSelectedSoundUUID(), juce::String(), "Removed: All sounds");
    }
};

static LicenseIconTests licenseIconTests;
static SoundListTests soundListTests;

class KeyboardLayoutRowTests : public juce::UnitTest
{
public:
    KeyboardLayoutRowTests() : juce::UnitTest ("Keyboard layout row", "Source") {}

    void runTest() override
    {
        beginTest ("Moving by white keys");
        expectEquals (KeyboardLayoutRow::moveByWhiteKeys (60, 1), 62);
        expectEquals (KeyboardLayoutRow::moveByWhiteKeys (60, -1), 59);
        expectEquals (KeyboardLayoutRow::moveByWhiteKeys (60, 7), 72);
        expectEquals (KeyboardLayoutRow::moveByWhiteKeys (60, -7), 48);
        expectEquals (KeyboardLayoutRow::moveByWhiteKeys (2, -10), 0, "Clamped");

        beginTest ("Dragging the row scrolls the keyboard");
        juce::MidiKeyboardState state;
        juce::MidiKeyboardComponent keyboard (state, juce::MidiKeyboardComponent::horizontalKeyboard);
        keyboard.setBounds (0, 20, 600, 80);
        keyboard.setKeyWidth (20.0f);
        keyboard.setLowestVisibleKey (48);
        KeyboardLayoutRow row (keyboard);
        row.setBounds (0, 0, 600, 20);
        const juce::Point<float> start (300.0f, 10.0f);
        auto drag = [&] (juce::Point<float> position)
        {
            const auto now = juce::Time::getCurrentTime();
            return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), position, {}, juce::MouseInputSource::defaultPressure,
                                     0.0f, 0.0f, 0.0f, 0.0f, &row, &row, now, start, now, 1, true);
        };
        row.mouseDown (makeMouseEvent (row, start));
        row.mouseDrag (drag ({ 240.0f, 10.0f }));  // 3 white keys to the left: the keyboard moves right
        expectEquals (keyboard.getLowestVisibleKey(), 53);
        row.mouseDrag (drag ({ 340.0f, 10.0f }));  // 2 white keys the other way from the start
        expectEquals (keyboard.getLowestVisibleKey(), 45);
    }
};

static KeyboardLayoutRowTests keyboardLayoutRowTests;
static SoundMapTests soundMapTests;
static SearchPanelTests searchPanelTests;
static SpectrumPerformanceTests spectrumPerformanceTests;
static EnvelopeTimeControlTests envelopeTimeControlTests;
