/*
  ==============================================================================

    CCLicenseIcons.h

    Creative Commons icons (drawn with paths in one colour: CC, BY, NC, SA, ND,
    CC0 and Sampling+) shown before license names (the icons of each license
    come from SourceHelpers::getLicenseIconCodes), and DetailsLabel, a label
    for "a | b | license | c" lines that draws the icons of the license before
    its name.

  ==============================================================================
*/

#pragma once

#include <JuceHeader.h>
#include "helpers_source.h"


namespace CCLicenseIcons
{
    /** One icon (a circle with its symbol) in the square of the given size centred in the bounds. */
    inline void drawIcon (juce::Graphics& g, const juce::String& code, juce::Rectangle<float> bounds, juce::Colour colour)
    {
        const float d = juce::jmin (bounds.getWidth(), bounds.getHeight());
        const auto r = bounds.withSizeKeepingCentre (d, d);
        const auto c = r.getCentre();
        const float stroke = juce::jmax (1.0f, d * 0.09f);
        g.setColour (colour);
        g.drawEllipse (r.reduced (stroke * 0.5f), stroke);

        auto drawText = [&] (const juce::String& text, float heightProportion)
        {
            g.setFont (juce::Font (juce::FontOptions (d * heightProportion, juce::Font::bold)));
            g.drawText (text, r.translated (0.0f, -d * 0.02f), juce::Justification::centred, false);
        };

        if (code == "cc")
        {
            drawText ("cc", 0.62f);
        }
        else if (code == "by")
        {
            // A person: head and body
            g.fillEllipse (juce::Rectangle<float> (d * 0.2f, d * 0.2f).withCentre ({ c.x, c.y - d * 0.21f }));
            g.fillRoundedRectangle (juce::Rectangle<float> (d * 0.3f, d * 0.34f).withCentre ({ c.x, c.y + d * 0.11f }), d * 0.06f);
        }
        else if (code == "nc")
        {
            // A dollar sign crossed out
            drawText ("$", 0.6f);
            const auto offset = d * 0.32f;
            g.drawLine (c.x - offset, c.y - offset, c.x + offset, c.y + offset, stroke);
        }
        else if (code == "sa")
        {
            // A circular arrow
            juce::Path arc;
            const float radius = d * 0.22f;
            arc.addCentredArc (c.x, c.y, radius, radius, 0.0f, juce::MathConstants<float>::pi * 0.35f, juce::MathConstants<float>::twoPi * 0.95f, true);
            g.strokePath (arc, juce::PathStrokeType (stroke * 1.2f));
            const auto end = c.getPointOnCircumference (radius, juce::MathConstants<float>::pi * 0.35f);
            juce::Path head;
            head.addTriangle (end.x - d * 0.13f, end.y - d * 0.02f, end.x + d * 0.11f, end.y - d * 0.02f, end.x - d * 0.01f, end.y + d * 0.14f);
            g.fillPath (head);
        }
        else if (code == "nd")
        {
            // An equals sign
            for (const float dy : { -d * 0.09f, d * 0.09f })
                g.fillRect (juce::Rectangle<float> (d * 0.42f, d * 0.1f).withCentre ({ c.x, c.y + dy }));
        }
        else if (code == "zero")
        {
            // A zero with a slash
            const auto zero = juce::Rectangle<float> (d * 0.34f, d * 0.5f).withCentre (c);
            g.drawEllipse (zero, stroke * 1.1f);
            g.drawLine (zero.getRight() - d * 0.04f, zero.getY() + d * 0.08f, zero.getX() + d * 0.04f, zero.getBottom() - d * 0.08f, stroke);
        }
        else if (code == "sampling")
        {
            drawText ("S+", 0.46f);
        }
    }

    /** Width of the icons of a license drawn with the given size (0 if it has none). */
    inline float getIconsWidth (const juce::String& licenseURL, float size)
    {
        const int numIcons = SourceHelpers::getLicenseIconCodes (licenseURL).size();
        return numIcons > 0 ? (float) numIcons * size + (float) (numIcons - 1) * size * 0.15f : 0.0f;
    }

    /** Draws the icons of a license from the left of the area (vertically centred) and returns their width. */
    inline float drawIcons (juce::Graphics& g, const juce::String& licenseURL, juce::Rectangle<float> area, float size, juce::Colour colour)
    {
        float x = area.getX();
        for (const auto& code : SourceHelpers::getLicenseIconCodes (licenseURL))
        {
            drawIcon (g, code, { x, area.getCentreY() - size * 0.5f, size, size }, colour);
            x += size * 1.15f;
        }
        return getIconsWidth (licenseURL, size);
    }

    /** The icons of a license, left-aligned in the area (its short name, "CC BY 4.0", if it has no icons). */
    inline void drawLicense (juce::Graphics& g, const juce::String& licenseURL, juce::Rectangle<float> area, const juce::Font& font, juce::Colour colour)
    {
        const float size = juce::jmin (area.getHeight(), font.getHeight() * 1.05f);
        if (drawIcons (g, licenseURL, area, size, colour) > 0.0f)
            return;
        g.setColour (colour);
        g.setFont (font);
        g.drawText (SourceHelpers::getShortLicenseName (licenseURL), area, juce::Justification::centredLeft, true);
    }
}


/** A label for details like "by user | #1234 | 2.5s | 1.2 MB | CC BY 4.0 | preview quality": when one of the parts is a
    license (set with setDetails), the icons of the license are drawn instead of its name (the name is the tooltip).
    One part can be a link (setLink, e.g. the Freesound ID, which opens the sound's page), and a trailing text can have
    its own colour (e.g. a status). Clicks outside the link go to the parent component. */
class DetailsLabel : public juce::Label
{
public:
    /** The parts, joined with the separator; licenseIndex is the part that has the license's name (-1 for none). */
    void setDetails (const juce::StringArray& newParts, const juce::String& newSeparator, int newLicenseIndex, const juce::String& newLicenseURL,
                     const juce::String& suffix = {}, std::optional<juce::Colour> suffixColour = {})
    {
        if (newParts == parts && newSeparator == separator && newLicenseIndex == licenseIndex && newLicenseURL == licenseURL
            && suffix == trailingText && suffixColour == trailingColour && getText() == fullText)
            return;
        parts = newParts;
        separator = newSeparator;
        licenseIndex = newLicenseIndex;
        licenseURL = newLicenseURL;
        trailingText = suffix;
        trailingColour = suffixColour;
        fullText = parts.joinIntoString (separator) + suffix;
        setText (fullText, juce::dontSendNotification);  // Also for accessibility (and the text when setText is used later)
        setTooltip (juce::isPositiveAndBelow (licenseIndex, parts.size()) ? "License: " + parts[licenseIndex] : juce::String());
        repaint();
    }

    /** The part that is a link (-1 for none), opened in the browser when it is clicked. */
    void setLink (int partIndex, const juce::URL& url)
    {
        if (partIndex == linkIndex && url.toString (true) == linkURL.toString (true))
            return;
        linkIndex = partIndex;
        linkURL = url;
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        linkBounds = {};
        // Plain text when it was set with setText
        if (getText() != fullText)
        {
            juce::Label::paint (g);
            return;
        }
        const auto font = getFont();
        const auto colour = findColour (juce::Label::textColourId);
        const float iconSize = font.getHeight() * 1.05f;
        auto area = getLocalBounds().toFloat().withTrimmedLeft ((float) getBorderSize().getLeft());
        auto textWidth = [&font] (const juce::String& text) { return juce::GlyphArrangement::getStringWidth (font, text); };
        auto drawText = [&] (const juce::String& text, juce::Colour textColour) -> juce::Rectangle<float>
        {
            const float width = juce::jmin (textWidth (text), area.getWidth());
            const auto bounds = area.removeFromLeft (width);
            g.setColour (textColour);
            g.setFont (font);
            g.drawText (text, bounds, juce::Justification::centredLeft, true);
            return bounds;
        };
        for (int i = 0; i < parts.size() && area.getWidth() > 0.0f; ++i)
        {
            if (i > 0)
                drawText (separator, colour);
            const bool isLicense = i == licenseIndex && ! SourceHelpers::getLicenseIconCodes (licenseURL).isEmpty();
            if (isLicense)
            {
                // The icons instead of the license's name
                const float iconsWidth = CCLicenseIcons::getIconsWidth (licenseURL, iconSize);
                if (area.getWidth() <= iconsWidth)
                    return;
                CCLicenseIcons::drawIcons (g, licenseURL, area, iconSize, colour);
                area.removeFromLeft (iconsWidth);
            }
            else if (i == linkIndex)
            {
                const auto linkColour = colour.interpolatedWith (juce::Colour (0xff6ab0ff), 0.6f);
                const auto bounds = drawText (parts[i], linkColour);
                g.setColour (linkColour.withAlpha (0.6f));
                g.fillRect (bounds.getX(), bounds.getCentreY() + font.getHeight() * 0.5f, bounds.getWidth(), 1.0f);
                linkBounds = bounds;
            }
            else
            {
                drawText (parts[i], colour);
            }
        }
        if (trailingText.isNotEmpty() && area.getWidth() > 0.0f)
            drawText (trailingText, trailingColour.value_or (colour));
    }

    /** The width of what is drawn (with the license icons), e.g. to place something after it. */
    float getContentWidth() const
    {
        if (getText() != fullText)
            return juce::GlyphArrangement::getStringWidth (getFont(), getText()) + (float) getBorderSize().getLeft();
        const auto font = getFont();
        float width = (float) getBorderSize().getLeft();
        for (int i = 0; i < parts.size(); ++i)
        {
            if (i > 0)
                width += juce::GlyphArrangement::getStringWidth (font, separator);
            if (i == licenseIndex && ! SourceHelpers::getLicenseIconCodes (licenseURL).isEmpty())
                width += CCLicenseIcons::getIconsWidth (licenseURL, font.getHeight() * 1.05f);
            else
                width += juce::GlyphArrangement::getStringWidth (font, parts[i]);
        }
        return width + juce::GlyphArrangement::getStringWidth (font, trailingText);
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        setMouseCursor (isOnLink (e) ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! isOnLink (e))
            if (auto* parent = getParentComponent())
                parent->mouseDown (e.getEventRelativeTo (parent));
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (isOnLink (e) && e.mouseWasClicked())
            linkURL.launchInDefaultBrowser();
        else if (auto* parent = getParentComponent())
            parent->mouseUp (e.getEventRelativeTo (parent));
    }

private:
    bool isOnLink (const juce::MouseEvent& e) const { return linkIndex >= 0 && linkBounds.expanded (2.0f, 3.0f).contains (e.position); }

    juce::StringArray parts;
    juce::String separator, licenseURL, trailingText, fullText;
    std::optional<juce::Colour> trailingColour;
    int licenseIndex = -1, linkIndex = -1;
    juce::URL linkURL;
    juce::Rectangle<float> linkBounds;
};
