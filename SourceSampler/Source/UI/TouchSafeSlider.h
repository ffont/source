/*
  ==============================================================================

    TouchSafeSlider.h

    Sliders and knobs that work well with touch screens (iPad), where panels
    are scrolled by dragging them:

    - Direction lock: a finger that lands on a slider or knob doesn't change it
      until it has moved a few pixels. Then a mostly vertical movement scrolls
      the panel (the control is left alone) and a mostly horizontal one changes
      the value (and the panel doesn't scroll). Knobs are therefore turned by
      dragging sideways on touch screens; only the horizontal movement counts.
    - No jumping: the value moves relative to where the finger started (it
      doesn't jump to the touched position), so a tap changes nothing.
    - Multi-finger touches are ignored: a finger that lands while another one is
      down changes nothing, and when another finger touches the screen during a
      drag the value goes back to what it was before it (and the rest of the
      gesture only scrolls the panel).

    Mouse input is not affected.

  ==============================================================================
*/

#pragma once

#include <JuceHeader.h>


namespace TouchGestures
{
    /** Number of touches (fingers) on the screen apart from the given source. */
    inline int numOtherTouchesDown (const juce::MouseInputSource& source)
    {
        int count = 0;
        for (const auto& other : juce::Desktop::getInstance().getMouseSources())
            if (other.isTouch() && other.isDragging() && other.getIndex() != source.getIndex())
                ++count;
        return count;
    }

    /** Distance (pixels) a finger has to move before the direction of a gesture is decided. Smaller than the distance
        at which juce::Viewport starts scrolling (8), so that controls can stop the scroll in time. */
    constexpr float directionLockDistance = 6.0f;
}


class TouchSafeSlider : public juce::Slider
{
public:
    using juce::Slider::Slider;

    /** JUCE creates the value box with the look and feel the slider has at that time, and doesn't create it again when
        the slider is added to a component with another one (sliders created after the editor, e.g. modulator rows and
        popups, would keep the default font): recreate it when the look and feel changes this way. */
    void parentHierarchyChanged() override
    {
        juce::Slider::parentHierarchyChanged();
        if (const void* current = &getLookAndFeel(); current != lastLookAndFeel)
        {
            lastLookAndFeel = current;
            lookAndFeelChanged();
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! e.source.isTouch())
            return juce::Slider::mouseDown (e);
        if (gestureSource >= 0)
        {
            // A second finger on this slider
            if (e.source.getIndex() != gestureSource)
                cancelGesture();
            return;
        }
        if (TouchGestures::numOtherTouchesDown (e.source) > 0)
            return;  // A finger added to a gesture (e.g. scrolling with two fingers)
        gestureSource = e.source.getIndex();
        state = State::undecided;
        valueBeforeGesture = getValue();
        ignoreDragFlagBeforeGesture = getViewportIgnoreDragFlag();
        setViewportIgnoreDragFlag (false);  // The panel may scroll until the direction is decided
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! e.source.isTouch())
            return juce::Slider::mouseDrag (e);
        if (e.source.getIndex() != gestureSource)
            return;
        if (state != State::ignored && TouchGestures::numOtherTouchesDown (e.source) > 0)
            cancelGesture();
        if (state == State::undecided)
        {
            const auto offset = e.position - e.mouseDownPosition;
            if (offset.getDistanceFromOrigin() < TouchGestures::directionLockDistance)
                return;
            if (std::abs (offset.x) <= std::abs (offset.y))
            {
                state = State::ignored;  // Vertical: a scroll
                return;
            }
            startAdjusting (e);
        }
        if (state == State::adjusting)
            juce::Slider::mouseDrag (horizontalOnly (e));
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (! e.source.isTouch())
            return juce::Slider::mouseUp (e);
        if (e.source.getIndex() != gestureSource)
            return;
        if (state == State::adjusting && TouchGestures::numOtherTouchesDown (e.source) > 0)
            cancelGesture();
        if (sliderDragStarted)
        {
            // Ends the slider's drag (also after a cancelled one)
            juce::Slider::mouseUp (horizontalOnly (e));
            finishAdjusting();
        }
        setViewportIgnoreDragFlag (ignoreDragFlagBeforeGesture);
        gestureSource = -1;
        state = State::undecided;
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (e.source.isTouch() && (state == State::ignored || TouchGestures::numOtherTouchesDown (e.source) > 0))
            return;
        juce::Slider::mouseDoubleClick (e);
    }

    /** Values that modulators give the parameter (one per voice playing the sound), drawn by the look and feel as dots
        on the knob's arc or the slider's track. The value (and its text) stays the parameter's own value. */
    struct ModulationDot
    {
        double value = 0.0;
        juce::Colour colour;
        bool operator== (const ModulationDot& other) const { return value == other.value && colour == other.colour; }
    };
    void setModulationDots (std::vector<ModulationDot> newDots)
    {
        if (newDots == modulationDots)
            return;
        modulationDots = std::move (newDots);
        repaint();
    }
    const std::vector<ModulationDot>& getModulationDots() const { return modulationDots; }

private:
    const void* lastLookAndFeel = nullptr;  // Only compared (see parentHierarchyChanged)
    std::vector<ModulationDot> modulationDots;
    enum class State { undecided, adjusting, ignored };

    /** The event with the vertical position of the touch-down (only horizontal movement changes the value). */
    static juce::MouseEvent horizontalOnly (const juce::MouseEvent& e)
    {
        return e.withNewPosition (juce::Point<float> (e.position.x, e.mouseDownPosition.y));
    }

    void startAdjusting (const juce::MouseEvent& e)
    {
        state = State::adjusting;
        setViewportIgnoreDragFlag (true);  // Horizontal: the value changes and the panel doesn't scroll
        // Relative drag from the touch-down position, following the finger along the slider's length
        snapsBeforeGesture = getSliderSnapsToMousePosition();
        sensitivityBeforeGesture = getMouseDragSensitivity();
        setSliderSnapsToMousePosition (false);
        if (isHorizontal())
            setMouseDragSensitivity (juce::jmax (40, getLookAndFeel().getSliderLayout (*this).sliderBounds.getWidth()));
        sliderDragStarted = true;
        juce::Slider::mouseDown (e.withNewPosition (e.mouseDownPosition));
    }

    void finishAdjusting()
    {
        setSliderSnapsToMousePosition (snapsBeforeGesture);
        setMouseDragSensitivity (sensitivityBeforeGesture);
        sliderDragStarted = false;
    }

    void cancelGesture()
    {
        // Back to the value before the gesture (the slider's drag ends when the finger is lifted)
        if (state == State::adjusting && getValue() != valueBeforeGesture)
            setValue (valueBeforeGesture, juce::sendNotificationSync);
        state = State::ignored;
        setViewportIgnoreDragFlag (false);  // The rest of the gesture scrolls the panel
    }

    int gestureSource = -1;
    State state = State::undecided;
    bool ignoreDragFlagBeforeGesture = false, snapsBeforeGesture = true, sliderDragStarted = false;
    int sensitivityBeforeGesture = 250;
    double valueBeforeGesture = 0.0;
};
