/*
  ==============================================================================

    KeyboardMappingEditor.h

    Shown over the on-screen keyboard while the notes of a sound are edited
    (the piano button of the sound in the sound list): the keys mapped to the
    sound are drawn with its colour and clicking/tapping a key adds it to or
    removes it from the sound; dragging toggles every key it passes over, so
    notes can be switched on and off quickly in one gesture. Each change is sent with ACTION_SET_SOUND_ASSIGNED_NOTES.
    The scroll buttons and the mouse wheel still scroll the keyboard.

  ==============================================================================
*/

#pragma once

#include <JuceHeader.h>
#include "SourceLookAndFeel.h"


class KeyboardMappingEditor : public juce::Component,
                              private juce::Timer
{
public:
    explicit KeyboardMappingEditor (juce::MidiKeyboardComponent& keyboardToEdit) : keyboard (keyboardToEdit)
    {
        setRepaintsOnMouseActivity (false);
    }

    /** Called with the new notes of the sound when the user toggles keys. */
    std::function<void (const juce::String& uuid, const juce::BigInteger& notes)> onNotesChanged;

    /** The sound being edited (its index gives its colour). An empty uuid hides the editor. */
    void setSound (const juce::String& uuid, int index, const juce::BigInteger& notes)
    {
        const bool changed = uuid != soundUUID || index != soundIndex || (notes != soundNotes && ! dragging);
        soundUUID = uuid;
        soundIndex = index;
        if (! dragging)  // While dragging the local notes are newer than the state
            soundNotes = notes;
        setVisible (uuid.isNotEmpty());
        if (changed)
            repaint();
    }

    const juce::String& getSoundUUID() const { return soundUUID; }
    const juce::BigInteger& getNotes() const { return soundNotes; }

    void visibilityChanged() override
    {
        if (isVisible())
            startTimerHz (20);  // Follows the keyboard when it scrolls
        else
            stopTimer();
    }

    bool hitTest (int x, int y) override
    {
        // The scroll buttons of the keyboard stay usable
        return keyAt ({ (float) x, (float) y }) >= 0 && ! isOverScrollButton (x);
    }

    void paint (juce::Graphics& g) override
    {
        const auto colour = SourceColours::voiceColour (juce::jmax (0, soundIndex));
        const auto offset = keyboard.getPosition() - getPosition();
        for (int note = keyboard.getRangeStart(); note <= keyboard.getRangeEnd(); ++note)
        {
            if (! soundNotes[note])
                continue;
            auto key = keyboard.getRectangleForKey (note).translated ((float) offset.x, (float) offset.y);
            if (key.isEmpty() || key.getRight() < 0.0f || key.getX() > (float) getWidth())
                continue;
            const bool black = juce::MidiMessage::isMidiNoteBlack (note);
            g.setColour (colour.withAlpha (black ? 0.95f : 0.8f));
            g.fillRect (key.reduced (1.0f, 0.0f).withTrimmedBottom (1.0f));
        }
        // What to do, at the bottom left of the keyboard (on the white keys, clicks go through it)
        const auto text = "Sound " + juce::String (soundIndex + 1) + ": tap keys to add or remove notes";
        const auto font = juce::Font (juce::FontOptions (12.0f, juce::Font::bold));
        auto banner = juce::Rectangle<float> (0.0f, 0.0f, juce::GlyphArrangement::getStringWidth (font, text) + 16.0f, 18.0f)
                          .translated (20.0f, (float) getHeight() - 22.0f);
        g.setColour (juce::Colours::black.withAlpha (0.75f));
        g.fillRoundedRectangle (banner, 4.0f);
        g.setColour (colour);
        g.setFont (font);
        g.drawText (text, banner, juce::Justification::centred);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const int note = keyAt (e.position);
        if (note < 0)
            return;
        dragging = true;
        lastNote = -1;
        lastDragPosition = e.position;
        toggleIfNewKey (note);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! dragging)
            return;
        // Every key between the last position and this one (fast swipes give sparse positions)
        const auto from = lastDragPosition;
        const auto to = e.position;
        const int steps = juce::jmax (1, juce::roundToInt (from.getDistanceFrom (to) / 2.0f));
        for (int i = 1; i <= steps; ++i)
            toggleIfNewKey (keyAt (from + (to - from) * ((float) i / (float) steps)));
        lastDragPosition = to;
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        dragging = false;
    }

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        keyboard.mouseWheelMove (e.getEventRelativeTo (&keyboard), wheel);
    }

private:
    int keyAt (juce::Point<float> position) const
    {
        const auto inKeyboard = position + (getPosition() - keyboard.getPosition()).toFloat();
        if (! keyboard.getLocalBounds().toFloat().contains (inKeyboard))
            return -1;
        // From the key rectangles (black keys first, they are on top): getNoteAndVelocityAtPosition would hit-test
        // this component again (it is over the keyboard) and recurse
        for (const bool black : { true, false })
            for (int note = keyboard.getRangeStart(); note <= keyboard.getRangeEnd(); ++note)
                if (juce::MidiMessage::isMidiNoteBlack (note) == black && keyboard.getRectangleForKey (note).contains (inKeyboard))
                    return note;
        return -1;
    }

    bool isOverScrollButton (int x) const
    {
        // The keyboard's scroll buttons are at its ends while it can scroll
        constexpr int buttonWidth = 14;
        const int xInKeyboard = x + getX() - keyboard.getX();
        const bool canScrollDown = keyboard.getLowestVisibleKey() > keyboard.getRangeStart();
        const bool canScrollUp = keyboard.getRectangleForKey (keyboard.getRangeEnd()).getRight() > (float) keyboard.getWidth();
        return (canScrollDown && xInKeyboard < buttonWidth) || (canScrollUp && xInKeyboard > keyboard.getWidth() - buttonWidth);
    }

    /** Toggles the key when the gesture enters it (staying on a key, or between keys, doesn't toggle it again). */
    void toggleIfNewKey (int note)
    {
        if (note == lastNote)
            return;
        lastNote = note;
        if (note < 0 || note > 127)
            return;
        soundNotes.setBit (note, ! soundNotes[note]);
        repaint();
        if (onNotesChanged)
            onNotesChanged (soundUUID, soundNotes);
    }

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
    juce::String soundUUID;
    int soundIndex = -1;
    juce::BigInteger soundNotes;
    bool dragging = false;
    juce::Point<float> lastDragPosition;
    int lastNote = -1, lastLowestKey = -1;
};
