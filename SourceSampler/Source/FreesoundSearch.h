/*
  ==============================================================================

    FreesoundSearch.h

    Freesound text searches for the "Search" tab of the native UI. Searches run
    in a background thread: results (up to a maximum number, fetched in pages
    of 150) include the sounds' tristimulus (used to colour them) and their
    LAION-CLAP embeddings, which are projected to 2D with t-SNE to place similar
    sounds close to each other in the sounds map.

  ==============================================================================
*/

#pragma once

#include <JuceHeader.h>
#include <array>
#include <memory>
#include <vector>


struct FreesoundSearchResult
{
    int id = -1;
    juce::String name, username, license, previewURL, format;
    double duration = 0.0;
    juce::int64 filesize = 0;
    std::array<float, 3> tristimulus { -1.0f, -1.0f, -1.0f };  // -1 if not available
    std::vector<float> embedding;                              // sim_laion_clap (empty if not available)
    std::vector<float> onsetTimes;                             // onset_times, in seconds (empty if not available)
    /** Onset times as strings (the "slices" argument of the add/replace sound actions, comma-separated). */
    juce::StringArray getOnsetTimesAsStrings() const
    {
        juce::StringArray strings;
        for (auto t : onsetTimes)
            strings.add (juce::String (t, 4));
        return strings;
    }
    float x = 0.0f, y = 0.0f;                                  // Position in the map, in [-1, 1]
    bool hasPosition = false;

    bool hasTristimulus() const { return tristimulus[0] >= 0.0f; }
    /** Colour from the tristimulus (scaled so its maximum component is 1), grey if not available. */
    juce::Colour getColour() const;
    /** Parses a result of the Freesound API (one element of "results"). */
    static FreesoundSearchResult fromJson (const juce::var& json);
};


/** Positions of the results in the map during the t-SNE optimisation (one vector of positions per frame, from the
    centre to the final positions), used to animate the map. */
using MapAnimationFrames = std::vector<std::vector<std::array<float, 2>>>;


/** A filter on any Freesound field (see FreesoundFilters.h): a value, or a range (min and/or max) for numeric fields.
    Boolean fields use "yes"/"no" as the value. Empty values (and ranges with neither min nor max) are ignored. */
struct FreesoundCustomFilter
{
    juce::String name;
    bool isRange = true;  // Only used by numeric fields (they start as ranges)
    juce::String value, min, max;

    /** The filter in the syntax of the Freesound API (e.g. pitch:[100 TO 200], loopable:true, category:"Music"). */
    juce::String toFilterString() const;
    bool operator== (const FreesoundCustomFilter& other) const
    {
        return name == other.name && isRange == other.isRange && value == other.value && min == other.min && max == other.max;
    }
};


struct FreesoundSearchOptions
{
    enum class License { any, cc0, cc0OrAttribution, noNonCommercial };  // cc0OrAttribution: "Allow commercial" in the UI (CC0 + CC BY); noNonCommercial is not offered in the UI any more

    juce::String query;
    License license = License::any;
    float minDuration = 0.0f;
    float maxDuration = 0.0f;   // 0 means no maximum
    int maxResults = 150;

    /** Audio Commons acoustic properties (values 0-100 in Freesound) that can be used as filters: each one can be
        restricted to low (0-33.3), mid (33.3-66.7) or high (66.7-100) values. */
    static const juce::StringArray& getAcousticPropertyNames()
    {
        static const juce::StringArray names { "brightness", "hardness", "depth", "roughness", "boominess", "sharpness", "warmth" };
        return names;
    }
    enum class Level { any = -1, low = 0, mid = 1, high = 2 };
    std::array<Level, 7> acousticLevels { Level::any, Level::any, Level::any, Level::any, Level::any, Level::any, Level::any };

    /** Filters on any field, added with "+" in the Search tab. */
    std::vector<FreesoundCustomFilter> customFilters;

    /** Filter for the license only (empty if any license is allowed). */
    juce::String getLicenseFilter() const;
    /** Filter for the acoustic properties only (empty if none is set). */
    juce::String getAcousticFilter() const;
    /** The "filter" parameter of the search request. */
    juce::String getFilter() const;
};


class FreesoundSearch : public juce::ChangeBroadcaster
{
public:
    enum class Status { idle, searching, projecting, done, error };

    static constexpr int pageSize = 150;
    static constexpr int maxResultsLimit = 600;
    static juce::String getFields() { return "id,name,username,license,duration,filesize,type,previews,tristimulus,sim_laion_clap,onset_times"; }

    explicit FreesoundSearch (juce::String apiKey);
    ~FreesoundSearch() override;

    /** Starts a search (message thread). A search in progress is abandoned (its results are ignored). Listeners are
        notified (in the message thread) when the status or the results change. */
    void search (const FreesoundSearchOptions& options);

    Status getStatus() const { return status; }
    juce::String getStatusMessage() const { return statusMessage; }
    int getTotalNumResults() const { return totalNumResults; }  // Number of sounds matching the query in Freesound
    const FreesoundSearchOptions& getLastOptions() const { return lastOptions; }
    std::shared_ptr<const std::vector<FreesoundSearchResult>> getResults() const { return results; }
    std::shared_ptr<const MapAnimationFrames> getMapAnimation() const { return mapAnimation; }
    /** Replaces the results (e.g. for tests). Listeners are notified. */
    void setResults (std::shared_ptr<const std::vector<FreesoundSearchResult>> newResults)
    {
        results = std::move (newResults);
        mapAnimation.reset();
        setStatus (Status::done, juce::String ((int) results->size()) + " sounds");
    }

    /** Gets sounds similar to a Freesound sound (in a background thread). The callback is called in the message thread
        (only if this object still exists), with an error message if the request failed. */
    using SimilarSoundsCallback = std::function<void (std::vector<FreesoundSearchResult> results, juce::String error)>;
    void findSimilarSounds (int soundId, int numSounds, SimilarSoundsCallback callback);

    /** Gets random Freesound sounds matching a filter (in a background thread): the number of matching sounds is
        found first, and then the sounds at random positions of the results are requested. The callback is called in
        the message thread with the sounds found, the number of sounds matching the filter and an error message (if
        the request failed). */
    using RandomSoundsCallback = std::function<void (std::vector<FreesoundSearchResult> results, int numMatching, juce::String error)>;
    void findRandomSounds (int numSounds, const juce::String& filter, RandomSoundsCallback callback);

    /** Adds 2D positions to the results using t-SNE on their embeddings (results without embedding are placed
        around the others). Can be called from any thread. */
    static void computeMapPositions (std::vector<FreesoundSearchResult>& results, const std::function<bool()>& shouldStop = nullptr,
                                     MapAnimationFrames* animation = nullptr);

private:
    void setStatus (Status newStatus, const juce::String& message);
    void cancelJobs();
    void searchFinished (int generation, std::shared_ptr<std::vector<FreesoundSearchResult>> newResults,
                         std::shared_ptr<MapAnimationFrames> animation, int total, const juce::String& error);

    juce::String apiKey;
    Status status = Status::idle;
    juce::String statusMessage;
    int totalNumResults = 0;
    FreesoundSearchOptions lastOptions;
    std::shared_ptr<const std::vector<FreesoundSearchResult>> results = std::make_shared<std::vector<FreesoundSearchResult>>();
    std::shared_ptr<const MapAnimationFrames> mapAnimation;
    std::shared_ptr<std::atomic<int>> currentGeneration = std::make_shared<std::atomic<int>> (0);
    juce::ThreadPool pool { juce::ThreadPoolOptions().withThreadName ("FreesoundSearch").withNumberOfThreads (2) };

    JUCE_DECLARE_WEAK_REFERENCEABLE (FreesoundSearch)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FreesoundSearch)
};
