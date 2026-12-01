/*
  ==============================================================================

    SoundMapComponent.cpp

  ==============================================================================
*/

#include "SoundMapComponent.h"
#include "SourceLookAndFeel.h"


SoundMapComponent::SoundMapComponent()
{
    setOpaque (false);
    stopAllButton.setTooltip ("Stop all the sounds playing");
    stopAllButton.onClick = [this] { if (onStopAllSounds != nullptr) onStopAllSounds(); };
    addChildComponent (stopAllButton);
}

void SoundMapComponent::setResults (std::shared_ptr<const std::vector<FreesoundSearchResult>> newResults)
{
    if (newResults == results)
        return;
    results = std::move (newResults);
    stopAllButton.setVisible (results != nullptr && ! results->empty());
    selectedIndex = hoverIndex = -1;
    animation.reset();
    stopTimer();
    resetView();
}

void SoundMapComponent::setAnimation (std::shared_ptr<const MapAnimationFrames> frames)
{
    if (frames == nullptr || frames->empty() || results == nullptr || frames->front().size() != results->size())
        return;
    animation = std::move (frames);
    animationStartTime = juce::Time::getMillisecondCounterHiRes();
    animationPosition = 0.0;
    startTimerHz (60);
    repaint();
}

void SoundMapComponent::timerCallback()
{
    animationPosition = juce::jlimit (0.0, 1.0, (juce::Time::getMillisecondCounterHiRes() - animationStartTime) / animationDurationMs);
    if (animationPosition >= 1.0)
    {
        animation.reset();
        stopTimer();
    }
    repaint();
}

juce::Point<float> SoundMapComponent::getWorldPosition (int index) const
{
    const auto& r = (*results)[(size_t) index];
    if (animation == nullptr)
        return { r.x, r.y };
    // Interpolate between the two frames around the current position of the animation
    const double framePosition = animationPosition * (double) (animation->size() - 1);
    const auto frame = (size_t) juce::jlimit (0, (int) animation->size() - 1, (int) std::floor (framePosition));
    const auto next = juce::jmin (frame + 1, animation->size() - 1);
    const float t = (float) (framePosition - (double) frame);
    const auto& a = (*animation)[frame][(size_t) index];
    const auto& b = (*animation)[next][(size_t) index];
    return { a[0] + t * (b[0] - a[0]), a[1] + t * (b[1] - a[1]) };
}

void SoundMapComponent::setSelectedIndex (int index)
{
    if (index == selectedIndex)
        return;
    selectedIndex = index;
    repaint();
}

void SoundMapComponent::setMultiSelection (std::set<int> indices)
{
    if (indices == multiSelection)
        return;
    multiSelection = std::move (indices);
    repaint();
}

void SoundMapComponent::setPlayingSounds (std::vector<PlayingSound> sounds)
{
    if (sounds.empty() && playingSounds.empty())
        return;
    playingSounds = std::move (sounds);
    repaint();
}

void SoundMapComponent::advanceAnimations()
{
    if (results != nullptr && ! results->empty() && isShowing())
        repaint();
}

void SoundMapComponent::setHighlightedIds (std::set<int> ids)
{
    if (ids == highlightedIds)
        return;
    highlightedIds = std::move (ids);
    repaint();
}

juce::AffineTransform SoundMapComponent::getFitTransform() const
{
    // The map (most points within radius 1, outliers up to ~1.35) fits in the component with some margin
    const float scale = 0.36f * (float) juce::jmax (1, juce::jmin (getWidth(), getHeight()));
    return juce::AffineTransform::scale (scale).translated ((float) getWidth() * 0.5f, (float) getHeight() * 0.5f);
}

void SoundMapComponent::resetView()
{
    viewTransform = getFitTransform();
    userMovedView = false;
    repaint();
}

void SoundMapComponent::resized()
{
    stopAllButton.setBounds (getLocalBounds().reduced (8).removeFromBottom (28).removeFromRight (130));
    if (! userMovedView)
        viewTransform = getFitTransform();
}

juce::Point<float> SoundMapComponent::getScreenPosition (int index) const
{
    if (results == nullptr || index < 0 || index >= (int) results->size())
        return {};
    return getWorldPosition (index).transformedBy (viewTransform);
}

juce::Point<float> SoundMapComponent::getDrawnPosition (int index) const
{
    // Each sound drifts slowly around its position (a small orbit of its own, relative to the size of the circles).
    // Only for drawing: clicks and selections use the exact positions (the drift is smaller than the click radius).
    const double time = juce::Time::getMillisecondCounterHiRes() / 1000.0;
    const float drift = getDotRadius() * 0.45f;
    return getScreenPosition (index) + juce::Point<float> ((float) std::sin (time * 0.43 + (double) index * 1.71) * drift,
                                                           (float) std::cos (time * 0.31 + (double) index * 2.39) * drift);
}

int SoundMapComponent::getSoundAt (juce::Point<float> position, float radius) const
{
    if (results == nullptr)
        return -1;
    int closest = -1;
    float closestDistance = radius;
    for (int i = 0; i < (int) results->size(); ++i)
    {
        if (! (*results)[(size_t) i].hasPosition)
            continue;
        const float distance = getScreenPosition (i).getDistanceFrom (position);
        if (distance <= closestDistance)
        {
            closestDistance = distance;
            closest = i;
        }
    }
    return closest;
}

void SoundMapComponent::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    g.setColour (juce::Colours::black);
    g.fillRoundedRectangle (bounds, 5.0f);
    if (results != nullptr && ! results->empty())
    {
        // A faint glow in the middle of the canvas
        juce::ColourGradient glow (SourceColours::accent.withAlpha (0.07f), bounds.getCentre(),
                                   juce::Colours::transparentBlack, bounds.getTopLeft(), true);
        g.setGradientFill (glow);
        g.fillRoundedRectangle (bounds, 5.0f);
    }
    g.setColour (SourceColours::control);
    g.drawRoundedRectangle (bounds.reduced (0.5f), 5.0f, 1.0f);

    if (results == nullptr || results->empty())
    {
        g.setColour (SourceColours::dimText);
        g.setFont (juce::Font (juce::FontOptions (14.0f)));
        g.drawText ("Search for sounds to see them in the map", getLocalBounds(), juce::Justification::centred);
        return;
    }

    {
        juce::Graphics::ScopedSaveState clip (g);
        juce::Path clipPath;
        clipPath.addRoundedRectangle (bounds, 5.0f);
        g.reduceClipRegion (clipPath);

        // Sounds. Circles grow when zooming in, but less than the distances between them (so very close sounds can
        // be separated by zooming, while still feeling that you get closer)
        // The circles "breathe" (their radius changes slowly by a few percent, each one with its own phase), have a
        // soft glow, and the ones being played follow their level
        const float radius = getDotRadius();
        const double time = juce::Time::getMillisecondCounterHiRes() / 1000.0;
        std::map<int, const PlayingSound*> playingByIndex;
        for (const auto& playing : playingSounds)
            playingByIndex[playing.index] = &playing;
        for (int i = 0; i < (int) results->size(); ++i)
        {
            const auto& r = (*results)[(size_t) i];
            if (! r.hasPosition)
                continue;
            const auto p = getDrawnPosition (i);
            if (! bounds.expanded (radius * 2.0f).contains (p))
                continue;
            const float breath = (float) std::sin (time * 0.9 + (double) i * 2.399);
            const float dotRadius = radius * (1.0f + 0.14f * breath);
            const auto playing = playingByIndex.find (i);
            const float alpha = playing != playingByIndex.end() ? 0.35f + 0.65f * juce::jlimit (0.0f, 1.0f, playing->second->level * 4.0f)
                                                               : 0.52f + 0.1f * breath;
            // A soft halo that breathes too (more than the circle, which gives some depth)
            const float haloRadius = dotRadius * (1.9f + 0.35f * (float) std::sin (time * 0.7 + (double) i * 1.3));
            juce::ColourGradient halo (r.getColour().withAlpha (0.28f), p, r.getColour().withAlpha (0.0f), p.translated (haloRadius, 0.0f), true);
            g.setGradientFill (halo);
            g.fillEllipse (juce::Rectangle<float> (haloRadius * 2.0f, haloRadius * 2.0f).withCentre (p));
            g.setColour (r.getColour().withAlpha (alpha));
            g.fillEllipse (p.x - dotRadius, p.y - dotRadius, dotRadius * 2.0f, dotRadius * 2.0f);
            if (highlightedIds.count (r.id) > 0)
            {
                // Sounds already in the preset
                g.setColour (SourceColours::background);
                g.fillEllipse (p.x - 2.0f, p.y - 2.0f, 4.0f, 4.0f);
            }
        }

        // Circular oscilloscopes around the sounds being played (between the circle and twice its radius)
        for (const auto& playing : playingSounds)
        {
            if (playing.index < 0 || playing.index >= (int) results->size() || playing.samples.size() < 8
                || ! (*results)[(size_t) playing.index].hasPosition)
                continue;
            const auto centre = getDrawnPosition (playing.index);
            const float middle = radius * 1.5f, amplitude = radius * 0.5f;
            // Normalised so that quiet sounds are visible too
            float peak = 0.05f;
            for (auto sample : playing.samples)
                peak = juce::jmax (peak, std::abs (sample));
            juce::Path ring;
            const int n = (int) playing.samples.size();
            for (int k = 0; k <= n; ++k)
            {
                const float angle = juce::MathConstants<float>::twoPi * (float) k / (float) n - juce::MathConstants<float>::halfPi;
                const float value = playing.samples[(size_t) (k % n)] / peak;
                const auto point = centre.getPointOnCircumference (middle + amplitude * juce::jlimit (-1.0f, 1.0f, value), angle);
                if (k == 0)
                    ring.startNewSubPath (point);
                else
                    ring.lineTo (point);
            }
            g.setColour ((*results)[(size_t) playing.index].getColour().brighter (0.6f).withAlpha (0.9f));
            g.strokePath (ring, juce::PathStrokeType (1.2f));
        }

        // Sounds of the multiple selection
        g.setColour (SourceColours::accent);
        for (int index : multiSelection)
        {
            if (index < 0 || index >= (int) results->size() || ! (*results)[(size_t) index].hasPosition)
                continue;
            const auto p = getDrawnPosition (index);
            const float ring = radius + 2.5f;
            g.drawEllipse (p.x - ring, p.y - ring, ring * 2.0f, ring * 2.0f, 2.5f);
        }

        // Hovered and selected sounds
        for (int index : { hoverIndex, selectedIndex })
        {
            if (index < 0 || index >= (int) results->size())
                continue;
            const auto p = getDrawnPosition (index);
            const bool isSelected = index == selectedIndex;
            const float ring = getDotRadius() + 4.0f;
            g.setColour (isSelected ? juce::Colours::white : juce::Colours::white.withAlpha (0.6f));
            g.drawEllipse (p.x - ring, p.y - ring, ring * 2.0f, ring * 2.0f, isSelected ? 2.0f : 1.0f);
        }
        if (hoverIndex >= 0 && hoverIndex < (int) results->size())
        {
            const auto p = getDrawnPosition (hoverIndex);
            const auto name = (*results)[(size_t) hoverIndex].name;
            const juce::Font font (juce::FontOptions (12.0f));
            const float width = juce::jmin (260.0f, juce::GlyphArrangement::getStringWidth (font, name) + 12.0f);
            auto label = juce::Rectangle<float> (p.x + 12.0f, p.y - 22.0f, width, 18.0f);
            if (label.getRight() > bounds.getRight() - 4.0f)
                label.setX (p.x - 12.0f - width);
            label.setY (juce::jlimit (bounds.getY() + 2.0f, bounds.getBottom() - 20.0f, label.getY()));
            g.setColour (SourceColours::background.withAlpha (0.85f));
            g.fillRoundedRectangle (label, 3.0f);
            g.setColour (SourceColours::text);
            g.setFont (font);
            g.drawText (name, label.reduced (6.0f, 0.0f), juce::Justification::centredLeft, true);
        }
    }

    // Selection rectangle
    if (selectionRectangle.has_value())
    {
        g.setColour (SourceColours::accent.withAlpha (0.12f));
        g.fillRect (*selectionRectangle);
        g.setColour (SourceColours::accent.withAlpha (0.8f));
        g.drawRect (*selectionRectangle, 1.0f);
    }

    // How to navigate
    g.setColour (SourceColours::dimText.withAlpha (0.7f));
    g.setFont (juce::Font (juce::FontOptions (11.0f)));
   #if JUCE_IOS || JUCE_ANDROID
    const juce::String hint = "Drag a finger to listen, long-press to select (then drag for a rectangle), two fingers to move, zoom and rotate, double tap to reset";
   #else
    const juce::String hint = "Drag to move, scroll or pinch to zoom, right-drag to rotate, Cmd+hover to listen, Shift+click or Alt+drag to select several, double-click to reset";
   #endif
    g.drawText (hint, getLocalBounds().reduced (8, 4).removeFromBottom (14), juce::Justification::bottomLeft);
}

float SoundMapComponent::getZoom() const
{
    const float fitScale = std::sqrt (std::abs (getFitTransform().getDeterminant()));
    return fitScale > 0.0f ? std::sqrt (std::abs (viewTransform.getDeterminant())) / fitScale : 1.0f;
}

float SoundMapComponent::getDotRadius() const
{
    // Grows with the square root of the zoom (distances grow linearly)
    return juce::jlimit (4.0f, 22.0f, 8.0f * std::pow (getZoom(), 0.4f));
}

void SoundMapComponent::applyGesture (juce::Point<float> fromCentre, juce::Point<float> toCentre, float scale, float rotation)
{
    // Limit the zoom (relative to the initial view)
    const float currentScale = std::sqrt (std::abs (viewTransform.getDeterminant()));
    const float fitScale = std::sqrt (std::abs (getFitTransform().getDeterminant()));
    if (fitScale > 0.0f)
        scale = juce::jlimit (0.3f * fitScale / currentScale, 60.0f * fitScale / currentScale, scale);
    viewTransform = viewTransform.followedBy (juce::AffineTransform::translation (-fromCentre)
                                                  .scaled (scale)
                                                  .rotated (rotation)
                                                  .translated (toCentre));
    userMovedView = true;
    repaint();
}

void SoundMapComponent::audition (juce::Point<float> position, bool isTouch)
{
    const int index = getSoundAt (position, getDotRadius() + (isTouch ? 10.0f : 3.0f));
    if (index != hoverIndex)
    {
        hoverIndex = index;
        repaint();
    }
    if (index >= 0 && index != lastAuditionedIndex && onSoundAuditioned != nullptr)
        onSoundAuditioned (index);
    lastAuditionedIndex = index;
}

void SoundMapComponent::mouseDown (const juce::MouseEvent& e)
{
    if (pointers.empty())
    {
        totalMovement = 0.0f;
        gestureHadMultiplePointers = false;
        selectionRectangle.reset();
        // Alt+drag selects the sounds in a rectangle (on touch screens: long press, then drag)
        selectionStart = e.position;
        if (e.mods.isAltDown() && ! e.source.isTouch())
            selectionRectangle = juce::Rectangle<float> (e.position, e.position);
    }
    else
    {
        selectionRectangle.reset();
        repaint();
    }
    pointers[e.source.getIndex()] = e.position;
    if (pointers.size() > 1)
        gestureHadMultiplePointers = true;
}

void SoundMapComponent::mouseDrag (const juce::MouseEvent& e)
{
    const int index = e.source.getIndex();
    auto it = pointers.find (index);
    if (it == pointers.end())
        return;
    const auto previous = it->second;
    const auto current = e.position;
    totalMovement += previous.getDistanceFrom (current);

    if (pointers.size() == 1 && e.source.isTouch() && ! selectionRectangle.has_value()
        && e.getLengthOfMousePress() >= longPressMs && totalMovement < 12.0f)
        selectionRectangle = juce::Rectangle<float> (selectionStart, selectionStart);  // Long press, then drag
    if (selectionRectangle.has_value() && pointers.size() == 1)
    {
        selectionRectangle = juce::Rectangle<float> (selectionStart, current);
        it->second = current;
        repaint();
        return;
    }

    if (pointers.size() >= 2)
    {
        // Two fingers: move, zoom and rotate at the same time (relative to the other finger)
        juce::Point<float> other;
        for (const auto& [otherIndex, position] : pointers)
            if (otherIndex != index)
            {
                other = position;
                break;
            }
        const auto previousVector = previous - other, currentVector = current - other;
        const float previousLength = previousVector.getDistanceFromOrigin();
        if (previousLength > 1.0f)
        {
            const float scale = currentVector.getDistanceFromOrigin() / previousLength;
            const float rotation = std::atan2 (currentVector.y, currentVector.x) - std::atan2 (previousVector.y, previousVector.x);
            applyGesture ((previous + other) * 0.5f, (current + other) * 0.5f, scale, rotation);
        }
    }
    else if (e.source.isTouch())
    {
        // One finger plays the sounds it goes over (the map is moved with two fingers)
        audition (current, true);
    }
    else if (e.mods.isPopupMenu())
    {
        // Rotate around the centre of the component
        const auto centre = getLocalBounds().getCentre().toFloat();
        const auto a = previous - centre, b = current - centre;
        if (a.getDistanceFromOrigin() > 4.0f && b.getDistanceFromOrigin() > 4.0f)
            applyGesture (centre, centre, 1.0f, std::atan2 (b.y, b.x) - std::atan2 (a.y, a.x));
    }
    else
    {
        applyGesture (previous, current, 1.0f, 0.0f);
    }
    it->second = current;
}

void SoundMapComponent::mouseUp (const juce::MouseEvent& e)
{
    pointers.erase (e.source.getIndex());
    lastAuditionedIndex = -1;
    if (selectionRectangle.has_value())
    {
        // The sounds in the rectangle are added to the selection
        const auto rectangle = *selectionRectangle;
        selectionRectangle.reset();
        repaint();
        if (results != nullptr && rectangle.getWidth() + rectangle.getHeight() > 4.0f && onSoundsSelectedInRectangle != nullptr)
        {
            std::set<int> indices;
            for (int i = 0; i < (int) results->size(); ++i)
                if ((*results)[(size_t) i].hasPosition && rectangle.contains (getScreenPosition (i)))
                    indices.insert (i);
            onSoundsSelectedInRectangle (indices);
        }
        return;
    }
    if (pointers.empty() && ! gestureHadMultiplePointers && totalMovement < 6.0f && ! e.mods.isPopupMenu())
    {
        const int index = getSoundAt (e.position, getDotRadius() + (e.source.isTouch() ? 12.0f : 5.0f));
        // Shift or a long press (Cmd is used to listen to sounds by hovering them)
        const bool toggle = e.mods.isShiftDown() || e.getLengthOfMousePress() >= longPressMs;
        if (index >= 0 && toggle && onSoundToggled != nullptr)
            onSoundToggled (index);
        else if (index >= 0 && onSoundClicked != nullptr)
            onSoundClicked (index);
    }
}

void SoundMapComponent::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (getSoundAt (e.position) < 0)
        resetView();
}

void SoundMapComponent::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    // Scrolling zooms around the pointer (with mouse wheels, Magic Mouse and trackpads; moving is done by dragging).
    // Smooth scrolling (Magic Mouse, trackpads) sends many small deltas, so it needs a bigger factor.
    const float delta = (std::abs (wheel.deltaY) >= std::abs (wheel.deltaX) ? wheel.deltaY : wheel.deltaX) * (wheel.isReversed ? -1.0f : 1.0f);
    applyGesture (e.position, e.position, std::exp (delta * (wheel.isSmooth ? 1.0f : 0.6f)), 0.0f);  // Slow enough to aim
}

void SoundMapComponent::mouseMagnify (const juce::MouseEvent& e, float scaleFactor)
{
    applyGesture (e.position, e.position, scaleFactor, 0.0f);
}

void SoundMapComponent::mouseMove (const juce::MouseEvent& e)
{
    if (e.mods.isCommandDown())
    {
        // Cmd + hover plays the sounds under the pointer
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        audition (e.position, false);
        return;
    }
    lastAuditionedIndex = -1;
    const int index = getSoundAt (e.position, getDotRadius() + 3.0f);
    if (index != hoverIndex)
    {
        hoverIndex = index;
        setMouseCursor (index >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void SoundMapComponent::mouseExit (const juce::MouseEvent&)
{
    if (hoverIndex >= 0)
    {
        hoverIndex = -1;
        repaint();
    }
}
