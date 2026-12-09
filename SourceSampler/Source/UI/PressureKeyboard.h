/*
  ==============================================================================

    PressureKeyboard.h

    The on-screen keyboard (a juce::MidiKeyboardComponent). Each touch (or the
    mouse) plays the key where it started, also when the finger moves (several
    keys at once with multitouch). Sliding the finger up from where it touched
    gives the note pressure, as polyphonic aftertouch (onAftertouch; half the
    keyboard's height up is full pressure): pressure modulators use it.

  ==============================================================================
*/

#pragma once

#include <JuceHeader.h>
#include <map>


class PressureKeyboard : public juce::MidiKeyboardComponent
{
public:
    PressureKeyboard (juce::MidiKeyboardState& stateToUse, Orientation orientation)
        : juce::MidiKeyboardComponent (stateToUse, orientation), keyboardState (stateToUse) {}

    ~PressureKeyboard() override { releaseTouches(); }

    /** Called with the polyphonic aftertouch of the notes being played (message thread). */
    std::function<void (const juce::MidiMessage&)> onAftertouch;

    void mouseDown (const juce::MouseEvent& e) override
    {
        const auto noteAndVelocity = getNoteAndVelocityAtPosition (e.position);
        if (noteAndVelocity.note < 0)
            return;
        touches[e.source.getIndex()] = { noteAndVelocity.note, e.position, 0 };
        keyboardState.noteOn (getMidiChannel(), noteAndVelocity.note, noteAndVelocity.velocity);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        const auto it = touches.find (e.source.getIndex());
        if (it == touches.end())
            return;
        auto& touch = it->second;
        const float up = touch.start.y - e.position.y;
        const int pressure = juce::jlimit (0, 127, juce::roundToInt (up / ((float) getHeight() * 0.5f) * 127.0f));
        if (pressure != touch.pressure)
        {
            touch.pressure = pressure;
            if (onAftertouch)
                onAftertouch (juce::MidiMessage::aftertouchChange (getMidiChannel(), touch.note, pressure));
        }
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        const auto it = touches.find (e.source.getIndex());
        if (it == touches.end())
            return;
        const int note = it->second.note;
        touches.erase (it);
        keyboardState.noteOff (getMidiChannel(), note, 0.0f);
    }

    /** Releases the keys being touched. */
    void releaseTouches()
    {
        for (const auto& touch : touches)
            keyboardState.noteOff (getMidiChannel(), touch.second.note, 0.0f);
        touches.clear();
    }

private:
    struct Touch { int note; juce::Point<float> start; int pressure; };
    juce::MidiKeyboardState& keyboardState;
    std::map<int, Touch> touches;  // Mouse source -> its key

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PressureKeyboard)
};
