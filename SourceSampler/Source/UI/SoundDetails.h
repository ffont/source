/*
  ==============================================================================

    SoundDetails.h

    The details of a sound shown under its name, the same in the list of sounds
    and in the sound panel: "by <user> | #<Freesound ID> | <duration> |
    <downloaded size> | <license>" (and "preview quality" in the sound panel).
    The Freesound ID links to the sound's page.

  ==============================================================================
*/

#pragma once

#include <JuceHeader.h>
#include "defines_source.h"
#include "helpers_source.h"


struct SoundDetails
{
    juce::StringArray parts;
    int licenseIndex = -1;   // The part with the license (drawn as its icons)
    juce::String license;
    int linkIndex = -1;      // The part with the Freesound ID
    juce::URL link;
    bool usesPreview = false;      // Some sample uses a preview (not the original file)
    bool fromFreesound = false;

    static juce::String formatSize (juce::int64 bytes)
    {
        return bytes >= 1024 * 1024 ? juce::String ((double) bytes / (1024.0 * 1024.0), 1) + " MB"
                                    : juce::String (juce::jmax (1, juce::roundToInt ((double) bytes / 1024.0))) + " KB";
    }

    /** Size of what is downloaded: the files in disk if available, otherwise the original file size when the original
        file will be downloaded (the size of previews is not known until they are downloaded). -1 if unknown. */
    static juce::int64 getDownloadSizeBytes (const juce::ValueTree& soundState)
    {
        // Files are relative to the data location (stored in the root of the state)
        const juce::File dataLocation (soundState.getRoot().getProperty (SourceIDs::sourceDataLocation).toString());
        juce::int64 sum = 0;
        int numSamples = 0;
        for (const auto& child : soundState)
        {
            if (! child.hasType (SourceIDs::SOUND_SAMPLE))
                continue;
            numSamples += 1;
            const auto filePath = child.getProperty (SourceIDs::filePath).toString();
            const auto file = (filePath.isNotEmpty() && dataLocation != juce::File()) ? dataLocation.getChildFile (filePath) : juce::File();
            if ((bool) child.getProperty (SourceIDs::downloadCompleted, false) && file.existsAsFile())
                sum += file.getSize();
            else if (! (bool) child.getProperty (SourceIDs::usesPreview, true) && (int) child.getProperty (SourceIDs::filesize, -1) > 0)
                sum += (int) child.getProperty (SourceIDs::filesize);
            else
                return -1;
        }
        return numSamples > 0 ? sum : -1;
    }

    static SoundDetails fromState (const juce::ValueTree& soundState, bool includePreviewQuality)
    {
        SoundDetails details;
        const auto firstSample = soundState.getChildWithName (SourceIDs::SOUND_SAMPLE);
        for (const auto& child : soundState)
            if (child.hasType (SourceIDs::SOUND_SAMPLE) && (bool) child.getProperty (SourceIDs::usesPreview, false)
                && (bool) child.getProperty (SourceIDs::soundFromFreesound, false))
                details.usesPreview = true;
        const auto username = firstSample.getProperty (SourceIDs::username).toString();
        if (username.isNotEmpty())
            details.parts.add ("by " + username);
        const int soundId = firstSample.getProperty (SourceIDs::soundId, -1);
        details.fromFreesound = (bool) firstSample.getProperty (SourceIDs::soundFromFreesound, false) && soundId > 0;
        if (soundId > 0)
        {
            details.linkIndex = details.parts.size();
            details.link = juce::URL ("https://freesound.org/s/" + juce::String (soundId) + "/");
            details.parts.add ("#" + juce::String (soundId));
        }
        const float duration = firstSample.getProperty (SourceIDs::duration, -1.0f);
        if (duration > 0.0f)
            details.parts.add (juce::String (duration, 2) + "s");
        const auto size = getDownloadSizeBytes (soundState);
        if (size >= 0)
            details.parts.add (formatSize (size));
        details.license = firstSample.getProperty (SourceIDs::license).toString();
        if (details.license.isNotEmpty())
        {
            details.licenseIndex = details.parts.size();
            details.parts.add (SourceHelpers::getShortLicenseName (details.license));
        }
        if (includePreviewQuality && details.usesPreview)
            details.parts.add ("preview quality");
        return details;
    }
};
