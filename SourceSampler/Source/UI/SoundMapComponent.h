/*
  ==============================================================================

    SoundMapComponent.h

    Map of Freesound search results: each sound is a circle placed with its
    t-SNE position (similar sounds are close) and coloured with its
    tristimulus. The map can be moved, zoomed and rotated:
      - mouse: drag to move, wheel to zoom, right-drag to rotate, Alt+drag to select the sounds in a rectangle
      - trackpad: two-finger scroll to move, pinch to zoom
      - touch: one finger listens (long press, then drag: selection rectangle), two fingers move, zoom and rotate
    Tapping/clicking a sound selects it (and plays it, see onSoundClicked).

  ==============================================================================
*/

#pragma once

#include <JuceHeader.h>
#include "FreesoundSearch.h"


class SoundMapComponent : public juce::Component,
                          private juce::Timer
{
public:
    SoundMapComponent();

    void setResults (std::shared_ptr<const std::vector<FreesoundSearchResult>> newResults);
    /** Animates the sounds through the given positions (e.g. the t-SNE optimisation) until their final positions. */
    void setAnimation (std::shared_ptr<const MapAnimationFrames> frames);
    bool isAnimating() const { return animation != nullptr; }
    static constexpr double animationDurationMs = 2500.0;
    void setSelectedIndex (int index);
    /** Sounds selected to be added to the preset together (drawn with an accent ring). */
    void setMultiSelection (std::set<int> indices);
    void setHighlightedIds (std::set<int> ids);  // e.g. sounds already in the preset
    /** Sounds being played (previews): their circle's opacity follows the level, and their waveform is drawn as a
        circular oscilloscope around the circle. */
    struct PlayingSound
    {
        int index = -1;
        float level = 0.0f;          // RMS of the last samples
        std::vector<float> samples;  // Last samples (oldest first)
    };
    void setPlayingSounds (std::vector<PlayingSound> sounds);
    /** Repaints the map for its subtle animations (call it periodically while the map is visible). */
    void advanceAnimations();
    void resetView();

    std::function<void (int index)> onSoundClicked;
    /** Shift+click or long press on a sound: add it to (or remove it from) the multiple selection. */
    std::function<void (int index)> onSoundToggled;
    /** Alt+drag (touch: long press, then drag): the sounds in the rectangle, to add to the multiple selection. */
    std::function<void (const std::set<int>& indices)> onSoundsSelectedInRectangle;
    /** Called when a sound should be auditioned: hovering it with Cmd pressed (desktop) or dragging a finger over it
        (touch screens, where the map is moved with two fingers). */
    std::function<void (int index)> onSoundAuditioned;
    std::function<void()> onStopAllSounds;  // "Stop all sounds" button

    void paint (juce::Graphics& g) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;
    void mouseDoubleClick (const juce::MouseEvent& e) override;
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    void mouseMagnify (const juce::MouseEvent& e, float scaleFactor) override;
    void mouseMove (const juce::MouseEvent& e) override;
    void mouseExit (const juce::MouseEvent& e) override;

    /** Index of the sound closest to a point (in component coordinates) within the given radius, or -1. */
    int getSoundAt (juce::Point<float> position, float radius = 14.0f) const;
    juce::Point<float> getScreenPosition (int index) const;
    const juce::AffineTransform& getViewTransform() const { return viewTransform; }

private:
    juce::AffineTransform getFitTransform() const;
    float getZoom() const;       // Relative to the initial view
    float getDotRadius() const;  // Radius of the circles on screen, depends on the zoom
    void applyGesture (juce::Point<float> fromCentre, juce::Point<float> toCentre, float scale, float rotation);
    juce::Point<float> getWorldPosition (int index) const;  // Map position (animated)
    juce::Point<float> getDrawnPosition (int index) const;  // Screen position with the slow drift of the circles
    void timerCallback() override;

    std::shared_ptr<const std::vector<FreesoundSearchResult>> results;
    int selectedIndex = -1, hoverIndex = -1;
    std::set<int> multiSelection;
    std::vector<PlayingSound> playingSounds;
    static constexpr int longPressMs = 500;
    std::set<int> highlightedIds;
    juce::TextButton stopAllButton { "Stop all sounds" };
    std::shared_ptr<const MapAnimationFrames> animation;
    double animationStartTime = 0.0, animationPosition = 1.0;  // Position in [0, 1]
    juce::AffineTransform viewTransform;  // World ([-1, 1] map coordinates) to component coordinates
    bool userMovedView = false;

    // Active pointers (mouse or fingers) and their last positions
    std::map<int, juce::Point<float>> pointers;
    float totalMovement = 0.0f;
    bool gestureHadMultiplePointers = false;
    int lastAuditionedIndex = -1;
    std::optional<juce::Rectangle<float>> selectionRectangle;
    juce::Point<float> selectionStart;
    void audition (juce::Point<float> position, bool isTouch);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SoundMapComponent)
};
