/*
  ==============================================================================

    TouchSafeSlider.h

    Sliders and knobs that ignore multi-finger touches, so that scrolling a
    panel with two fingers on a touch screen (iPad) doesn't change the
    parameters under the fingers: when another finger touches the screen
    during a gesture, the value goes back to what it was before the gesture
    and the rest of the gesture only scrolls the panel (also over knobs,
    which otherwise don't scroll it). A finger that lands while another one
    is down doesn't change anything either. Mouse input is not affected.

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
}


class TouchSafeSlider : public juce::Slider
{
public:
    using juce::Slider::Slider;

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
        cancelled = false;
        valueBeforeGesture = getValue();
        ignoreDragFlagBeforeGesture = getViewportIgnoreDragFlag();
        juce::Slider::mouseDown (e);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! e.source.isTouch())
            return juce::Slider::mouseDrag (e);
        if (e.source.getIndex() != gestureSource)
            return;
        if (! cancelled && TouchGestures::numOtherTouchesDown (e.source) > 0)
            cancelGesture();
        if (! cancelled)
            juce::Slider::mouseDrag (e);
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (! e.source.isTouch())
            return juce::Slider::mouseUp (e);
        if (e.source.getIndex() != gestureSource)
            return;
        if (! cancelled && TouchGestures::numOtherTouchesDown (e.source) > 0)
            cancelGesture();
        juce::Slider::mouseUp (e);
        setViewportIgnoreDragFlag (ignoreDragFlagBeforeGesture);
        gestureSource = -1;
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (e.source.isTouch() && (cancelled || TouchGestures::numOtherTouchesDown (e.source) > 0))
            return;
        juce::Slider::mouseDoubleClick (e);
    }

private:
    void cancelGesture()
    {
        cancelled = true;
        setValue (valueBeforeGesture, juce::sendNotificationSync);
        setViewportIgnoreDragFlag (false);  // The rest of the gesture scrolls the panel (also over knobs)
    }

    int gestureSource = -1;
    bool cancelled = false, ignoreDragFlagBeforeGesture = false;
    double valueBeforeGesture = 0.0;
};
