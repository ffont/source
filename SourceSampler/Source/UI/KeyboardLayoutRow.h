/*
  ==============================================================================

    KeyboardLayoutRow.h

    A row shown above the on-screen keyboard with the
    number of the sound mapped to each key, aligned with the keys. Each sound
    has a colour (SourceColours::voiceColour of its index); keys mapped to
    several sounds show the colours of all of them and how many there are, and
    keys with no sound are left empty.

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
        g.setFont (juce::Font (juce::FontOptions (juce::jmin (12.0f, (float) getHeight() * 0.7f))));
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
            // One stripe per sound (at most 4), then the number of the sound (or how many sounds)
            const int numStripes = juce::jmin (4, (int) sounds.size());
            for (int s = 0; s < numStripes; ++s)
            {
                g.setColour (SourceColours::voiceColour (sounds[(size_t) s]).withAlpha (0.85f));
                g.fillRect (cell.withWidth (cell.getWidth() / (float) numStripes).withX (cell.getX() + cell.getWidth() * (float) s / (float) numStripes));
            }
            g.setColour (SourceColours::background);
            // Smaller (horizontally squeezed) text if the number doesn't fit the key
            g.drawFittedText (sounds.size() == 1 ? juce::String (sounds[0] + 1) : juce::String ((int) sounds.size()) + "x",
                              cell.toNearestInt(), juce::Justification::centred, 1, 0.6f);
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
