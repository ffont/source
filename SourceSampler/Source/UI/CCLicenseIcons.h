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


/** A label for details like "by user | 2.5s | CC BY 4.0 | preview quality": when one of the parts is a license (set
    with setDetails), the icons of the license are drawn instead of its name (the name is the tooltip). */
class DetailsLabel : public juce::Label
{
public:
    /** The parts, joined with the separator; licenseIndex is the part that has the license's name (-1 for none). */
    void setDetails (const juce::StringArray& newParts, const juce::String& newSeparator, int newLicenseIndex, const juce::String& newLicenseURL,
                     const juce::String& suffix = {})
    {
        parts = newParts;
        separator = newSeparator;
        licenseIndex = newLicenseIndex;
        licenseURL = newLicenseURL;
        trailingText = suffix;
        fullText = parts.joinIntoString (separator) + suffix;
        setText (fullText, juce::dontSendNotification);  // Also for accessibility (and the text when setText is used later)
        setTooltip (juce::isPositiveAndBelow (licenseIndex, parts.size()) ? "License: " + parts[licenseIndex] : juce::String());
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        // Plain text when it was set with setText
        if (getText() != fullText || licenseIndex < 0 || licenseIndex >= parts.size() || SourceHelpers::getLicenseIconCodes (licenseURL).isEmpty())
        {
            juce::Label::paint (g);
            return;
        }
        const auto font = getFont();
        const auto colour = findColour (juce::Label::textColourId);
        const float iconSize = font.getHeight() * 1.05f;
        const float iconsWidth = CCLicenseIcons::getIconsWidth (licenseURL, iconSize);
        auto area = getLocalBounds().toFloat().withTrimmedLeft ((float) getBorderSize().getLeft());
        auto textWidth = [&font] (const juce::String& text) { return juce::GlyphArrangement::getStringWidth (font, text); };

        g.setFont (font);
        g.setColour (colour);
        const auto before = parts.joinIntoString (separator, 0, licenseIndex) + (licenseIndex > 0 ? separator : juce::String());
        const float beforeWidth = textWidth (before);
        g.drawText (before, area.removeFromLeft (juce::jmin (beforeWidth, area.getWidth())), juce::Justification::centredLeft, true);
        if (area.getWidth() <= iconsWidth)
            return;
        // The icons instead of the license's name, then the rest
        CCLicenseIcons::drawIcons (g, licenseURL, area, iconSize, colour);
        area.removeFromLeft (iconsWidth);
        g.setColour (colour);
        g.setFont (font);  // The icons change the font
        const auto rest = (licenseIndex + 1 < parts.size() ? separator + parts.joinIntoString (separator, licenseIndex + 1) : juce::String()) + trailingText;
        g.drawText (rest, area, juce::Justification::centredLeft, true);
    }

private:
    juce::StringArray parts;
    juce::String separator, licenseURL, trailingText, fullText;
    int licenseIndex = -1;
};
