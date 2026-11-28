/*
  ==============================================================================

    FreesoundLogo.h

    Small Freesound logo shown in the cards that search Freesound. It draws
    Resources/freesound_logo.png when the build includes it (CMake adds it to
    the binary data if the file exists, see SOURCE_HAS_FREESOUND_LOGO), and the
    word "freesound" otherwise. Clicking it opens freesound.org.

  ==============================================================================
*/

#pragma once

#include <JuceHeader.h>
#include "SourceLookAndFeel.h"
#if SOURCE_HAS_FREESOUND_LOGO
 #include "SourceUIBinaryData.h"
#endif


class FreesoundLogo : public juce::Component,
                      public juce::SettableTooltipClient
{
public:
    FreesoundLogo()
    {
       #if SOURCE_HAS_FREESOUND_LOGO
        logo = juce::ImageCache::getFromMemory (SourceUIBinaryData::freesound_logo_png, SourceUIBinaryData::freesound_logo_pngSize);
       #endif
        setTooltip ("Sounds from Freesound (freesound.org)");
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    /** Width for a given height (keeps the aspect ratio of the logo). */
    int getWidthForHeight (int height) const
    {
        if (logo.isValid())
            return juce::roundToInt ((float) height * (float) logo.getWidth() / (float) logo.getHeight());
        return height * 4;
    }

    void paint (juce::Graphics& g) override
    {
        if (logo.isValid())
        {
            g.drawImage (logo, getLocalBounds().toFloat(), juce::RectanglePlacement::centred | juce::RectanglePlacement::onlyReduceInSize);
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
    juce::Image logo;
};
