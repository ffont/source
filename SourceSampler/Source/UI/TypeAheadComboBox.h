/*
  ==============================================================================

    TypeAheadComboBox.h

    A combo box whose open list jumps to the first item that starts with what
    is typed (else contains it); a pause of a second starts again, "_" is a
    space. Needs a keyboard (on touch screens the list just scrolls).

  ==============================================================================
*/

#pragma once

#include <JuceHeader.h>


class TypeAheadComboBox : public juce::ComboBox,
                          private juce::KeyListener
{
public:
    ~TypeAheadComboBox() override
    {
        if (menuWindow != nullptr)
            menuWindow->removeKeyListener (this);
    }

    void showPopup() override
    {
        juce::ComboBox::showPopup();
        typed.clear();
        // The list's window (a pop-up menu shown now): on the desktop, or inside the editor (iOS, see
        // SourceLookAndFeel::getParentComponentForMenuOptions). It gets the keys while it is open.
        juce::Component* found = nullptr;
        std::function<void (juce::Component&)> search = [&] (juce::Component& c)
        {
            for (int i = c.getNumChildComponents(); --i >= 0 && found == nullptr;)
                if (auto* child = c.getChildComponent (i))
                {
                    if (isMenuWindow (*child))
                        found = child;
                    else
                        search (*child);
                }
        };
        auto& desktop = juce::Desktop::getInstance();
        for (int i = desktop.getNumComponents(); --i >= 0 && found == nullptr;)
            if (auto* window = desktop.getComponent (i))
            {
                if (isMenuWindow (*window))
                    found = window;
                else
                    search (*window);
            }
        if (found != nullptr && found != menuWindow.getComponent())
        {
            if (menuWindow != nullptr)
                menuWindow->removeKeyListener (this);
            menuWindow = found;
            found->addKeyListener (this);
        }
    }

private:
    static bool isMenuWindow (juce::Component& c)
    {
        auto* handler = c.getAccessibilityHandler();
        return handler != nullptr && c.isShowing() && handler->getRole() == juce::AccessibilityRole::popupMenu;
    }

    bool keyPressed (const juce::KeyPress& key, juce::Component* window) override
    {
        auto c = key.getTextCharacter();
        const auto modifiers = key.getModifiers();
        if (c < ' ' || modifiers.isCommandDown() || modifiers.isCtrlDown() || modifiers.isAltDown())
            return false;
        const double now = juce::Time::getMillisecondCounterHiRes();
        if (now - lastKeyTime > 1000.0)
            typed.clear();
        lastKeyTime = now;
        if (c == ' ' && typed.isEmpty())
            return false;  // Space picks the highlighted item
        typed << juce::String::charToString (c == '_' ? (juce::juce_wchar) ' ' : c);
        // The first item starting with it (else containing it)
        juce::Component* starts = nullptr;
        juce::Component* contains = nullptr;
        std::function<void (juce::Component&)> search = [&] (juce::Component& parent)
        {
            for (auto* child : parent.getChildren())
            {
                if (auto* handler = child->getAccessibilityHandler(); handler != nullptr
                    && handler->getRole() == juce::AccessibilityRole::menuItem)
                {
                    const auto title = handler->getTitle();
                    if (starts == nullptr && title.startsWithIgnoreCase (typed))
                        starts = child;
                    if (contains == nullptr && title.containsIgnoreCase (typed))
                        contains = child;
                }
                search (*child);
            }
        };
        search (*window);
        if (auto* item = starts != nullptr ? starts : contains)
        {
            if (auto* handler = item->getAccessibilityHandler())
                handler->getActions().invoke (juce::AccessibilityActionType::focus);  // Highlights it
            // Scrolls the list (as the mouse wheel does: JUCE's own scrolling to it is wrong once the list has scrolled)
            // to show it a third of the way down, if it is out of view
            const auto area = window->getLocalArea (item, item->getLocalBounds());
            const int margin = 32;
            if (area.getY() < margin || area.getBottom() > window->getHeight() - margin)
            {
                const int delta = area.getY() - window->getHeight() / 3;
                juce::MouseWheelDetails wheel { 0.0f, (float) -delta / 240.0f, false, false, false };  // A menu scrolls 240 px per unit
                const auto time = juce::Time::getCurrentTime();
                window->mouseWheelMove (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), {}, {}, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                                          window, window, time, {}, time, 0, false), wheel);
            }
        }
        return true;
    }

    juce::Component::SafePointer<juce::Component> menuWindow;
    juce::String typed;
    double lastKeyTime = 0.0;
};
