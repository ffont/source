/*
  ==============================================================================

    FreesoundLogo.h

    Small Freesound logo (Resources/freesound_logo.svg, in white) shown in the
    cards that search Freesound. Clicking it opens freesound.org.

  ==============================================================================
*/

#pragma once

#include <JuceHeader.h>
#include "SourceLookAndFeel.h"
#if __has_include("SourceUIBinaryData.h")  // Not in the tests, which don't include the UI images
 #include "SourceUIBinaryData.h"
 #define SOURCE_HAS_FREESOUND_LOGO 1
#endif


class FreesoundLogo : public juce::Component,
                      public juce::SettableTooltipClient
{
public:
    FreesoundLogo()
    {
       #if SOURCE_HAS_FREESOUND_LOGO
        logo = juce::Drawable::createFromImageData (SourceUIBinaryData::freesound_logo_svg, SourceUIBinaryData::freesound_logo_svgSize);
       #endif
        setTooltip ("Sounds from Freesound (freesound.org)");
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    /** Width for a given height (keeps the aspect ratio of the logo). */
    int getWidthForHeight (int height) const
    {
        if (logo != nullptr && logo->getDrawableBounds().getHeight() > 0.0f)
            return juce::roundToInt ((float) height * logo->getDrawableBounds().getWidth() / logo->getDrawableBounds().getHeight());
        return height * 4;
    }

    void paint (juce::Graphics& g) override
    {
        if (logo != nullptr)
        {
            logo->drawWithin (g, getLocalBounds().toFloat(), juce::RectanglePlacement::centred, 0.9f);
            return;
        }
        g.setColour (SourceColours::dimText);
        g.setFont (juce::Font (juce::FontOptions ((float) getHeight() * 0.8f, juce::Font::bold)));
        g.drawText ("freesound", getLocalBounds(), juce::Justification::centredRight);
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (getLocalBounds().contains (e.getPosition()))
            juce::URL ("https://freesound.org").launchInDefaultBrowser();
    }

private:
    std::unique_ptr<juce::Drawable> logo;
};
