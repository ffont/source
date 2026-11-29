/*
  ==============================================================================

    KeyboardLayoutRow.h

    A row shown above the on-screen keyboard with the colour of the sound
    mapped to each key (SourceColours::voiceColour of its index), aligned with
    the keys. Keys mapped to several sounds are divided in equal bands (stacked
    vertically) with the colours of all of them; keys with no sound are left
    empty.

  ==============================================================================
*/

#pragma once

#include <JuceHeader.h>
#include "SourceLookAndFeel.h"


class KeyboardLayoutRow : public juce::Component,
                          private juce::Timer
{
public:
    explicit KeyboardLayoutRow (juce::MidiKeyboardComponent& keyboardToFollow) : keyboard (keyboardToFollow)
    {
        setInterceptsMouseClicks (false, false);
        startTimerHz (10);  // Follows the keyboard when it scrolls
    }

    /** Notes mapped to each sound (in the order of the sounds). */
    void setNotesOfSounds (std::vector<juce::BigInteger> newNotes)
    {
        if (newNotes == notesOfSounds)
            return;
        notesOfSounds = std::move (newNotes);
        repaint();
    }

    void visibilityChanged() override
    {
        // Follow the keyboard when it scrolls
        if (isVisible())
            startTimerHz (10);
        else
            stopTimer();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (SourceColours::background);
        const auto keyboardOffset = (float) (keyboard.getX() - getX());
        for (int note = keyboard.getRangeStart(); note <= keyboard.getRangeEnd(); ++note)
        {
            // Black keys: the upper half of the row, white keys: the lower half (so neighbours don't overlap)
            const auto keyArea = keyboard.getRectangleForKey (note);
            if (keyArea.isEmpty() || keyArea.getRight() + keyboardOffset < 0.0f || keyArea.getX() + keyboardOffset > (float) getWidth())
                continue;
            const bool black = juce::MidiMessage::isMidiNoteBlack (note);
            auto cell = juce::Rectangle<float> (keyArea.getX() + keyboardOffset, black ? 0.0f : (float) getHeight() * 0.5f,
                                                keyArea.getWidth(), (float) getHeight() * 0.5f).reduced (0.5f, 0.5f);
            std::vector<int> sounds;
            for (size_t i = 0; i < notesOfSounds.size(); ++i)
                if (notesOfSounds[i][note])
                    sounds.push_back ((int) i);
            if (sounds.empty())
                continue;
            // The colour of the sound, or equal bands (stacked vertically) with the colours of all the sounds mapped to the key
            const float bandHeight = cell.getHeight() / (float) sounds.size();
            for (size_t k = 0; k < sounds.size(); ++k)
            {
                g.setColour (SourceColours::voiceColour (sounds[k]));
                g.fillRect (cell.withHeight (bandHeight).withY (cell.getY() + bandHeight * (float) k));
            }
        }
    }

private:
    void timerCallback() override
    {
        const int lowest = keyboard.getLowestVisibleKey();
        if (lowest != lastLowestKey)
        {
            lastLowestKey = lowest;
            repaint();
        }
    }

    juce::MidiKeyboardComponent& keyboard;
    std::vector<juce::BigInteger> notesOfSounds;
    int lastLowestKey = -1;
};
