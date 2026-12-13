/*
  ==============================================================================

    ShepherdPushUI.h

    For plugins made with JUCE that want a page of their own on the Push when
    they are loaded in Shepherd (a device page). MIT license: copy it (with
    PushUIProtocol.h) into the plugin.

    The plugin makes a PushUIPage: what its knobs and buttons are (getLayout)
    and what the display shows (paint, with a juce::Graphics and Shepherd's
    widgets in a PushCanvas), and what to do with the knobs, buttons... Then
    it keeps a PushUIExtension, which answers Shepherd's messages
    (PushUIProtocol.h) with that page. How the messages arrive depends on the
    plugin format (see design/push-plugin-ui.md: getEntry, for plugins in
    Shepherd's process).

    The drawing is recorded (RecordingContext, a LowLevelGraphicsContext) as
    a display list that Shepherd plays: fills, paths, text (as glyph outlines,
    each sent once), images (as PNG, each sent once), clips, transparency
    layers. Image fills (tiled images) are drawn as their colour. Fonts with
    coloured glyphs (emoji) are drawn as outlines.

    Everything is called on the message thread.

  ==============================================================================
*/

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include <set>
#include "../PushUIProtocol.h"

JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE ("-Wswitch-enum")


namespace shepherd::pushui
{

//==============================================================================
/** Records the drawing of a juce::Graphics as display list commands (in the display's coordinates). */
class RecordingContext : public juce::LowLevelGraphicsContext
{
public:
    struct Output
    {
        List commands;
        List newGlyphs, newImages;     // Objects: fId, fPath / fData
        std::set<int> usedImages;
    };

    /** sentGlyphs and sentImages: what Shepherd has already (updated as new ones are sent). */
    RecordingContext (Output& outputToUse, std::map<std::string, int>& glyphIds, std::map<int64_t, int>& imageIds,
                      std::set<int>& sentGlyphs, std::set<int>& sentImages)
        : output (outputToUse), glyphIdsByKey (glyphIds), imageIdsByHash (imageIds), glyphsSent (sentGlyphs), imagesSent (sentImages)
    {
        stack.push_back ({});
        stack.back().clip = { 0.0f, 0.0f, (float) displayWidth, (float) displayHeight };
    }

    // Shepherd's widgets (PushCanvas) add their commands here, in the order of the drawing
    void addCommand (Object command) { output.commands.emplace_back (std::move (command)); }
    juce::AffineTransform getTransform() const { return stack.back().transform; }

    bool isVectorDevice() const override { return false; }
    void setOrigin (juce::Point<int> o) override { addTransform (juce::AffineTransform::translation ((float) o.x, (float) o.y)); }
    void addTransform (const juce::AffineTransform& t) override { stack.back().transform = t.followedBy (stack.back().transform); }
    float getPhysicalPixelScaleFactor() const override { return std::sqrt (std::abs (stack.back().transform.getDeterminant())); }

    bool clipToRectangle (const juce::Rectangle<int>& r) override
    {
        auto& s = stack.back();
        if (isAxisAligned (s.transform))
        {
            const auto area = r.toFloat().transformedBy (s.transform);
            s.clip = s.clip.getIntersection (area);
            addCommand (rectCommand (Command::clipRect, area));
        }
        else
        {
            juce::Path p;
            p.addRectangle (r);
            clipToPath (p, {});
        }
        return ! isClipEmpty();
    }
    bool clipToRectangleList (const juce::RectangleList<int>& list) override
    {
        if (list.getNumRectangles() == 1)
            return clipToRectangle (list.getRectangle (0));
        juce::Path p;
        for (const auto& r : list)
            p.addRectangle (r);
        clipToPath (p, {});
        return ! isClipEmpty();
    }
    void excludeClipRectangle (const juce::Rectangle<int>& r) override
    {
        const auto area = r.toFloat().transformedBy (stack.back().transform);
        addCommand (rectCommand (Command::excludeClipRect, area));
    }
    void clipToPath (const juce::Path& path, const juce::AffineTransform& t) override
    {
        auto& s = stack.back();
        auto p = path;
        p.applyTransform (t.followedBy (s.transform));
        s.clip = s.clip.getIntersection (p.getBounds());
        addCommand (Object().set (fCommand, (int) Command::clipPath).set (fPath, pathBytes (p)));
    }
    void clipToImageAlpha (const juce::Image& image, const juce::AffineTransform& t) override
    {
        // As the image's bounds (not its alpha)
        juce::Path p;
        p.addRectangle (image.getBounds().toFloat());
        clipToPath (p, t);
    }
    bool clipRegionIntersects (const juce::Rectangle<int>& r) override { return getClipBounds().intersects (r); }
    juce::Rectangle<int> getClipBounds() const override
    {
        const auto& s = stack.back();
        return s.clip.transformedBy (s.transform.inverted()).getSmallestIntegerContainer();
    }
    bool isClipEmpty() const override { return stack.back().clip.isEmpty(); }

    void saveState() override
    {
        stack.push_back (stack.back());
        addCommand (Object().set (fCommand, (int) Command::save));
    }
    void restoreState() override
    {
        if (stack.size() <= 1)
            return;
        stack.pop_back();
        addCommand (Object().set (fCommand, (int) Command::restore));
    }
    void beginTransparencyLayer (float opacity) override
    {
        saveState();
        addCommand (Object().set (fCommand, (int) Command::beginLayer).set (fOpacity, opacity));
    }
    void endTransparencyLayer() override
    {
        addCommand (Object().set (fCommand, (int) Command::endLayer));
        restoreState();
    }

    void setFill (const juce::FillType& fill) override { stack.back().fill = fill; }
    void setOpacity (float opacity) override { stack.back().fill.setOpacity (opacity); }  // (as JUCE's renderers: the fill's alpha)
    void setImageBlendMode (juce::BlendMode) override {}
    void setInterpolationQuality (juce::Graphics::ResamplingQuality) override {}

    void fillRect (const juce::Rectangle<int>& r, bool) override { fillRect (r.toFloat()); }
    void fillRect (const juce::Rectangle<float>& r) override
    {
        const auto& s = stack.back();
        if (! isAxisAligned (s.transform))
        {
            juce::Path p;
            p.addRectangle (r);
            fillPath (p, {});
            return;
        }
        emitFill();
        addCommand (rectCommand (Command::fillRect, r.transformedBy (s.transform)));
    }
    void fillRectList (const juce::RectangleList<float>& list) override
    {
        for (const auto& r : list)
            fillRect (r);
    }
    void fillPath (const juce::Path& path, const juce::AffineTransform& t) override
    {
        auto p = path;
        p.applyTransform (t.followedBy (stack.back().transform));
        emitFill();
        addCommand (Object().set (fCommand, (int) Command::fillPath).set (fPath, pathBytes (p)));
    }
    void drawImage (const juce::Image& image, const juce::AffineTransform& t) override
    {
        if (! image.isValid())
            return;
        const int id = idForImage (image);
        output.usedImages.insert (id);
        emitFill();  // (its opacity)
        addCommand (Object().set (fCommand, (int) Command::drawImage).set (fId, id).set (fTransform, transformList (t.followedBy (stack.back().transform))));
    }
    void drawLine (const juce::Line<float>& line) override
    {
        juce::Path p;
        p.addLineSegment (line, 1.0f);
        fillPath (p, {});
    }

    void setFont (const juce::Font& f) override { stack.back().font = f; }
    const juce::Font& getFont() override { return stack.back().font; }
    void drawGlyphs (juce::Span<const uint16_t> glyphs, juce::Span<const juce::Point<float>> positions, const juce::AffineTransform& t) override
    {
        const auto& font = stack.back().font;
        auto typeface = font.getTypefacePtr();
        if (typeface == nullptr || glyphs.empty())
            return;
        const auto typefaceKey = (typeface->getName() + "|" + typeface->getStyle()).toStdString();
        List ids, xy;
        for (size_t i = 0; i < glyphs.size() && i < positions.size(); ++i)
        {
            ids.emplace_back (idForGlyph (*typeface, typefaceKey, glyphs[i]));
            xy.emplace_back (positions[i].x);
            xy.emplace_back (positions[i].y);
        }
        const float height = font.getHeightInPoints();
        emitFill();
        addCommand (Object().set (fCommand, (int) Command::glyphRun).set (fGlyphIds, ids).set (fPositions, xy)
                            .set (fScaleX, height * font.getHorizontalScale()).set (fScaleY, height)
                            .set (fTransform, transformList (t.followedBy (stack.back().transform))));
    }

    std::unique_ptr<juce::ImageType> getPreferredImageTypeForTemporaryImages() const override { return std::make_unique<juce::SoftwareImageType>(); }
    uint64_t getFrameId() const override { return 0; }

    //==============================================================================
    static bool isAxisAligned (const juce::AffineTransform& t) { return t.mat01 == 0.0f && t.mat10 == 0.0f; }
    static List transformList (const juce::AffineTransform& t)
    {
        return { Value (t.mat00), Value (t.mat01), Value (t.mat02), Value (t.mat10), Value (t.mat11), Value (t.mat12) };
    }
    static Object rectCommand (Command command, juce::Rectangle<float> r)
    {
        return Object().set (fCommand, (int) command).set (fX, r.getX()).set (fY, r.getY()).set (fW, r.getWidth()).set (fH, r.getHeight());
    }
    static Bytes pathBytes (const juce::Path& p)
    {
        juce::MemoryOutputStream out;
        p.writePathToStream (out);
        return Bytes ((const uint8_t*) out.getData(), (const uint8_t*) out.getData() + out.getDataSize());
    }

private:
    struct State
    {
        juce::AffineTransform transform;
        juce::Rectangle<float> clip;  // The clip's bounds (display coordinates)
        juce::FillType fill { juce::Colours::black };
        juce::Font font { juce::FontOptions() };
    };

    void emitFill()
    {
        // The fill (and opacity) before each drawing command (Shepherd keeps it until the next one)
        const auto& s = stack.back();
        if (s.fill.isGradient())
        {
            const auto& gradient = *s.fill.gradient;
            const auto transform = s.fill.transform.followedBy (s.transform);
            const auto p1 = gradient.point1.transformedBy (transform), p2 = gradient.point2.transformedBy (transform);
            List colours;
            for (int i = 0; i < gradient.getNumColours(); ++i)
            {
                colours.emplace_back (gradient.getColourPosition (i));
                colours.emplace_back ((int64_t) gradient.getColour (i).getARGB());
            }
            addCommand (Object().set (fCommand, (int) Command::setGradient).set (fX, p1.x).set (fY, p1.y).set (fX2, p2.x).set (fY2, p2.y)
                                .set (fRadial, gradient.isRadial).set (fColours, colours).set (fOpacity, s.fill.getOpacity()));
        }
        else
        {
            // (image fills: their colour, which has their opacity)
            addCommand (Object().set (fCommand, (int) Command::setColour).set (fColour, (int64_t) s.fill.colour.getARGB()));
        }
    }

    int idForGlyph (juce::Typeface& typeface, const std::string& typefaceKey, uint16_t glyph)
    {
        const auto key = typefaceKey + "|" + std::to_string (glyph);
        auto it = glyphIdsByKey.find (key);
        if (it == glyphIdsByKey.end())
            it = glyphIdsByKey.emplace (key, (int) glyphIdsByKey.size() + 1).first;
        if (glyphsSent.insert (it->second).second)
        {
            juce::Path outline;
            typeface.getOutlineForGlyph (glyph, outline);  // At a size of 1
            output.newGlyphs.emplace_back (Object().set (fId, it->second).set (fPath, pathBytes (outline)));
        }
        return it->second;
    }

public:
    /** An image's id (sent to Shepherd if it doesn't have it), e.g. for the tiles of a tile grid. */
    int registerImage (const juce::Image& image)
    {
        const int id = idForImage (image);
        output.usedImages.insert (id);
        return id;
    }

private:
    int idForImage (const juce::Image& image)
    {
        // By its content (an FNV-1a hash of its pixels and size)
        const juce::Image::BitmapData data (image, juce::Image::BitmapData::readOnly);
        uint64_t hash = 14695981039346656037ull;
        auto mix = [&hash] (uint8_t byte) { hash = (hash ^ byte) * 1099511628211ull; };
        for (int b = 0; b < 4; ++b) { mix ((uint8_t) (image.getWidth() >> (8 * b))); mix ((uint8_t) (image.getHeight() >> (8 * b))); }
        for (int y = 0; y < data.height; ++y)
        {
            const auto* line = data.getLinePointer (y);
            for (int x = 0; x < data.width * data.pixelStride; ++x)
                mix (line[x]);
        }
        auto it = imageIdsByHash.find ((int64_t) hash);
        if (it == imageIdsByHash.end())
            it = imageIdsByHash.emplace ((int64_t) hash, (int) imageIdsByHash.size() + 1).first;
        if (imagesSent.insert (it->second).second)
        {
            juce::MemoryOutputStream png;
            juce::PNGImageFormat().writeImageToStream (image.convertedToFormat (juce::Image::ARGB), png);
            output.newImages.emplace_back (Object().set (fId, it->second)
                                                   .set (fData, Bytes ((const uint8_t*) png.getData(), (const uint8_t*) png.getData() + png.getDataSize())));
        }
        return it->second;
    }

    Output& output;
    std::map<std::string, int>& glyphIdsByKey;
    std::map<int64_t, int>& imageIdsByHash;
    std::set<int>& glyphsSent;
    std::set<int>& imagesSent;
    std::vector<State> stack;
};


//==============================================================================
/** The style Shepherd sent, and its widgets, for PushUIPage::paint. Widgets are drawn by Shepherd, in the order of
    the drawing (over what was drawn before, under what is drawn after). Areas are in the coordinates of the
    juce::Graphics (its transform applies to their position and size, not to their shape). */
class PushCanvas
{
public:
    PushCanvas (RecordingContext& contextToUse, const Style& styleToUse) : context (contextToUse), style (styleToUse) {}

    /** A colour of Shepherd's style (sent as the role: Shepherd draws it with its colour). */
    static juce::Colour role (StyleRole r) { return juce::Colour ((juce::uint32) styleColour (r)); }
    /** The colour a role has now (to draw with the juce::Graphics). */
    juce::Colour colourOf (StyleRole r) const { return juce::Colour ((juce::uint32) style.colours[juce::jlimit (0, 7, (int) r)]); }
    const Style& getStyle() const { return style; }

    /** The areas of the display: a part (0..7, 120 pixels wide, as the encoders), the upper row's labels, the body,
        the lower row's labels. */
    juce::Rectangle<float> part (int index, float top = 0.0f, float bottom = (float) displayHeight) const
    {
        return { style.partWidth * (float) index, top, style.partWidth, bottom - top };
    }
    juce::Rectangle<float> upperLabelArea (int index) const { return part (index, 0.0f, style.upperRowHeight); }
    juce::Rectangle<float> lowerLabelArea (int index) const { return part (index, style.lowerRowTop); }
    juce::Rectangle<float> bodyArea() const { return { 0.0f, style.upperRowHeight, (float) displayWidth, style.lowerRowTop - style.upperRowHeight }; }

    /** A knob as Shepherd draws them (title, round knob or bar, value), in an area as wide as a part from its top
        (other widths scale it). */
    void knob (juce::Rectangle<float> area, const Knob& k)
    {
        context.addCommand (with (area, Object().set (fCommand, (int) Command::knob)).set (fTitle, k.title).set (fValueText, k.valueText)
                                .set (fValue, k.value).set (fColour, k.colour).set (fBipolar, k.bipolar).set (fRound, k.round)
                                .set (fModulation, floatList (k.modulation)));
    }
    void slider (juce::Rectangle<float> area, float value, bool vertical, juce::Colour colour = role (roleTrack), bool bipolar = false,
                 const juce::String& label = {}, const juce::String& valueText = {}, const std::vector<float>& modulation = {})
    {
        context.addCommand (with (area, Object().set (fCommand, (int) Command::slider)).set (fValue, value).set (fVertical, vertical)
                                .set (fColour, (int64_t) colour.getARGB()).set (fBipolar, bipolar).set (fLabel, label.toStdString())
                                .set (fValueText, valueText.toStdString()).set (fModulation, floatList (modulation)));
    }
    void upperLabel (juce::Rectangle<float> area, const Button& b)
    {
        context.addCommand (with (area, Object().set (fCommand, (int) Command::upperLabel)).set (fLabel, b.label).set (fColour, b.colour).set (fHighlighted, b.highlighted));
    }
    void lowerLabel (juce::Rectangle<float> area, const Button& b)
    {
        context.addCommand (with (area, Object().set (fCommand, (int) Command::lowerLabel)).set (fLabel, b.label).set (fColour, b.colour).set (fHighlighted, b.highlighted));
    }
    /** Text in Shepherd's font. */
    void text (juce::Rectangle<float> area, const juce::String& t, float size, juce::Colour colour = role (roleText),
               juce::Justification justification = juce::Justification::centredLeft, bool bold = false)
    {
        context.addCommand (with (area, Object().set (fCommand, (int) Command::text)).set (fText, t.toStdString()).set (fSize, size)
                                .set (fColour, (int64_t) colour.getARGB()).set (fJustification, justification.getFlags()).set (fBold, bold));
    }
    /** A waveform: peaks 0..1, one per column, mirrored around the area's centre; the part outside litStart..litEnd
        (0..1) in dimColour. */
    void waveform (juce::Rectangle<float> area, const std::vector<float>& peaks, juce::Colour colour = role (roleTrack),
                   float litStart = 0.0f, float litEnd = 1.0f, juce::Colour dimColour = role (roleDimText))
    {
        List list;
        for (auto p : peaks)
            list.emplace_back (p);
        context.addCommand (with (area, Object().set (fCommand, (int) Command::waveform)).set (fPeaks, list).set (fColour, (int64_t) colour.getARGB())
                                .set (fLitStart, litStart).set (fLitEnd, litEnd).set (fDimColour, (int64_t) dimColour.getARGB()));
    }
    /** A level meter (0..1). */
    void meter (juce::Rectangle<float> area, float level, bool vertical = true)
    {
        context.addCommand (with (area, Object().set (fCommand, (int) Command::meter)).set (fLevel, level).set (fVertical, vertical));
    }
    /** The id of an image for the tiles of a tile grid (ListItem::image). */
    int imageId (const juce::Image& image) { return context.registerImage (image); }

    /** Where a list or tile grid of the layout (Layout::lists, by its id) is drawn, by Shepherd (scrolled to its
        selection). */
    void list (int id)
    {
        context.addCommand (Object().set (fCommand, (int) Command::list).set (fId, id));
    }

    /** A row of a list, as Shepherd's menus. */
    void listRow (juce::Rectangle<float> area, const juce::String& t, bool selected, bool checked = false, bool header = false)
    {
        context.addCommand (with (area, Object().set (fCommand, (int) Command::listRow)).set (fText, t.toStdString()).set (fSelected, selected)
                                .set (fChecked, checked).set (fHeader, header));
    }

private:
    Object with (juce::Rectangle<float> area, Object command) const
    {
        const auto r = area.transformedBy (context.getTransform());
        return command.set (fX, r.getX()).set (fY, r.getY()).set (fW, r.getWidth()).set (fH, r.getHeight());
    }

    RecordingContext& context;
    const Style& style;
};


//==============================================================================
/** A plugin's page on the Push. */
class PushUIPage
{
public:
    virtual ~PushUIPage() = default;

    /** The page's name (shown by Shepherd in its lists). */
    virtual juce::String getName() { return {}; }
    /** The knobs, buttons, the regions the page draws and its options. */
    virtual void getLayout (Layout& layout) = 0;
    /** Draws the display (960 x 160: the regions the page draws, and the body over the knobs Shepherd draws). The
        upper row's first two parts (Back and Presets) are drawn by Shepherd over it. */
    virtual void paint (juce::Graphics& /*g*/, PushCanvas& /*canvas*/) {}

    virtual void opened() {}
    virtual void closed() {}
    /** A knob without a parameter turned (with parameters, Shepherd changes the parameter). */
    virtual void knobTurned (int /*knob*/, int /*increment*/, uint32_t /*modifiers*/) {}
    virtual void knobTouched (int /*knob*/, bool /*touched*/) {}
    /** A button (row: Row; upper row indices 1..6 are buttons 3..8). */
    virtual void buttonPressed (int /*row*/, int /*index*/, bool /*pressed*/, uint32_t /*modifiers*/) {}
    virtual void jogTurned (int /*increment*/) {}
    virtual void padPressed (int /*column*/, int /*row*/, int /*velocity*/, bool /*pressed*/) {}
    virtual void listEvent (int /*listId*/, int /*index*/, bool /*pressed*/) {}
    /** The answer to a request (showMenu: index is the item's id; askText: text). */
    virtual void requestResult (int /*requestId*/, bool /*cancelled*/, int /*index*/, const juce::String& /*text*/) {}

    /** Asks Shepherd for a new frame (the layout and the drawing changed). Input messages do it already. */
    void repaint() { ++revision; }

    /** Requests to Shepherd (sent with the next answer): a menu, a text to type, a confirmation, a notification. */
    struct MenuItem
    {
        juce::String label;
        int id = 0;                    // > 0
        bool checked = false, header = false;
        std::vector<MenuItem> submenu;
    };
    void showMenu (int requestId, const juce::String& title, const std::vector<MenuItem>& items)
    {
        requests.emplace_back (Object().set (fCommand, (int) Request::menu).set (fRequestId, requestId).set (fTitle, title.toStdString()).set (fLists, menuList (items)));
    }
    void askText (int requestId, const juce::String& title, const juce::String& initialText, const juce::StringArray& suggestions = {})
    {
        List list;
        for (const auto& s : suggestions)
            list.emplace_back (s.toStdString());
        requests.emplace_back (Object().set (fCommand, (int) Request::textEntry).set (fRequestId, requestId).set (fTitle, title.toStdString())
                                       .set (fText, initialText.toStdString()).set (fLists, list));
    }
    void confirm (int requestId, const juce::String& message, const juce::String& buttonLabel)
    {
        requests.emplace_back (Object().set (fCommand, (int) Request::confirm).set (fRequestId, requestId).set (fText, message.toStdString()).set (fLabel, buttonLabel.toStdString()));
    }
    void notify (const juce::String& message)
    {
        requests.emplace_back (Object().set (fCommand, (int) Request::notify).set (fText, message.toStdString()));
    }

    /** Shepherd's style (colours and sizes), from when the page was opened. */
    const Style& getStyle() const { return style; }

private:
    friend class PushUIExtension;
    static List menuList (const std::vector<MenuItem>& items)
    {
        List list;
        for (const auto& item : items)
            list.emplace_back (Object().set (fLabel, item.label.toStdString()).set (fId, item.id).set (fChecked, item.checked)
                                       .set (fHeader, item.header).set (fLists, menuList (item.submenu)));
        return list;
    }

    uint32_t revision = 1;
    List requests;
    Style style;
};


//==============================================================================
/** Answers Shepherd's messages with a plugin's page. processor (optional): the page is drawn again when its
    parameters change (so pages that show their values don't need to call repaint for them). */
class PushUIExtension
{
public:
    using PageFactory = std::function<std::unique_ptr<PushUIPage>()>;

    explicit PushUIExtension (PageFactory factoryToUse, juce::AudioProcessor* processorToWatch = nullptr)
        : factory (std::move (factoryToUse)), processor (processorToWatch)
    {
        entry.structVersion = 1;
        entry.context = this;
        entry.call = [] (void* context, const uint8_t* message, size_t size, ShepherdPushUIReply reply, void* replyContext)
        {
            const auto answer = static_cast<PushUIExtension*> (context)->handle (message, size);
            reply (replyContext, answer.data(), answer.size());
        };
    }

    ~PushUIExtension() { *alive = false; }

    /** The plugin's track properties (from AudioProcessor::updateTrackProperties, on any thread): connects to Shepherd
        if they say where it is. */
    void trackPropertiesChanged (const juce::AudioProcessor::TrackProperties& properties)
    {
        const auto name = properties.name.value_or (juce::String());
        const int marker = name.indexOf (trackNameMarker);
        if (marker < 0)
            return;
        const auto where = name.substring (marker + (int) std::strlen (trackNameMarker)).upToFirstOccurrenceOf ("]", false, false);
        const int port = where.upToFirstOccurrenceOf (":", false, false).getIntValue();
        const auto token = where.fromFirstOccurrenceOf (":", false, false);
        if (port <= 0 || token.isEmpty())
            return;
        juce::MessageManager::callAsync ([this, stillAlive = alive, port, token]
        {
            if (*stillAlive)
                connectToShepherd (port, token);
        });
    }

    /** A track name without what Shepherd adds to it for a moment (to show it). */
    static juce::String withoutMarker (const juce::String& name)
    {
        const int marker = name.indexOf (trackNameMarker);
        return marker < 0 ? name : name.substring (0, marker).trimEnd();
    }

    /** Whether Shepherd is connected. */
    bool isConnected() const { return client != nullptr && client->isConnected(); }

    /** The C entry point, for plugins in Shepherd's process (see PushUIProtocol.h). */
    ShepherdPushUIEntry* getEntry() { return &entry; }

    /** A message from Shepherd, and its answer. */
    Bytes handle (const uint8_t* data, size_t size)
    {
        Message message;
        if (! Message::decode (data, size, message))
            return makeMessage (MessageType::none).encode();
        version = std::min (message.version, protocolVersion);
        const auto& o = message.object;
        switch (message.type)
        {
            case MessageType::probe:
                return hello();
            case MessageType::open:
                if (page == nullptr && factory != nullptr)
                    page = factory();
                if (page == nullptr)
                    return makeMessage (MessageType::none).encode();
                page->style = Style::fromObject (o.getObject (fStyle));
                glyphsSent.clear();
                imagesSent.clear();
                lastRevision = 0;
                page->opened();
                page->repaint();
                return hello();
            case MessageType::close:
                if (page != nullptr)
                    page->closed();
                return answer (MessageType::none);
            case MessageType::requestFrame:
                return frame ((uint32_t) o.getInt (fRevision));
            default:
                break;
        }
        if (page == nullptr)
            return makeMessage (MessageType::none).encode();
        switch (message.type)
        {
            case MessageType::knob: page->knobTurned ((int) o.getInt (fIndex), (int) o.getInt (fIncrement), (uint32_t) o.getInt (fModifiers)); break;
            case MessageType::knobTouch: page->knobTouched ((int) o.getInt (fIndex), o.getBool (fTouched)); break;
            case MessageType::button: page->buttonPressed ((int) o.getInt (fRow), (int) o.getInt (fIndex), o.getBool (fPressed), (uint32_t) o.getInt (fModifiers)); break;
            case MessageType::jog: page->jogTurned ((int) o.getInt (fIncrement)); break;
            case MessageType::pad: page->padPressed ((int) o.getInt (fColumn), (int) o.getInt (fRow), (int) o.getInt (fVelocity), o.getBool (fPressed)); break;
            case MessageType::listEvent: page->listEvent ((int) o.getInt (fListId), (int) o.getInt (fIndex), o.getBool (fPressed)); break;
            case MessageType::result:
                page->requestResult ((int) o.getInt (fRequestId), o.getBool (fCancelled), (int) o.getInt (fIndex), juce::String (o.getString (fText)));
                break;
            default:
                break;
        }
        page->repaint();
        return answer (MessageType::none);
    }

    PushUIPage* getPage() const { return page.get(); }

private:
    /** The connection with Shepherd: its messages are answered as they come (on the message thread). */
    class Client : public juce::InterprocessConnection
    {
    public:
        explicit Client (PushUIExtension& ownerToUse) : juce::InterprocessConnection (true, socketMagic), owner (ownerToUse) {}
        ~Client() override { disconnect(); }
        void connectionMade() override {}
        void connectionLost() override
        {
            juce::MessageManager::callAsync ([o = &owner, stillAlive = owner.alive] { if (*stillAlive) o->disconnected(); });
        }
        void messageReceived (const juce::MemoryBlock& data) override
        {
            const auto answer = owner.handle ((const uint8_t*) data.getData(), data.getSize());
            sendMessage (juce::MemoryBlock (answer.data(), answer.size()));
        }

    private:
        PushUIExtension& owner;
    };

    void connectToShepherd (int port, const juce::String& token)
    {
        if (factory == nullptr)
            return;
        client = std::make_unique<Client> (*this);
        if (! client->connectToSocket ("127.0.0.1", port, 1000))
        {
            client.reset();
            return;
        }
        const auto hello = makeMessage (MessageType::hello, Object().set (fVersion, (int) protocolVersion).set (fToken, token.toStdString())
                                                                    .set (fName, nameOfPage().toStdString())).encode();
        client->sendMessage (juce::MemoryBlock (hello.data(), hello.size()));
    }

    void disconnected()
    {
        if (page != nullptr)
            page->closed();
        page.reset();
        client.reset();
    }

    juce::String nameOfPage()
    {
        if (page != nullptr)
            return page->getName();
        auto probePage = factory != nullptr ? factory() : nullptr;
        return probePage != nullptr ? probePage->getName() : juce::String();
    }

    Bytes hello()
    {
        juce::String name;
        if (page != nullptr)
            name = page->getName();
        else if (auto probePage = factory != nullptr ? factory() : nullptr)
            name = probePage->getName();
        else
            return makeMessage (MessageType::none).encode();
        return makeMessage (MessageType::hello, Object().set (fVersion, (int) protocolVersion).set (fName, name.toStdString())).encode();
    }

    /** An answer, with the page's requests. */
    Bytes answer (MessageType type, Object object = {})
    {
        if (page != nullptr && ! page->requests.empty())
        {
            object.set (fRequests, page->requests);
            page->requests.clear();
        }
        return makeMessage (type, std::move (object)).encode();
    }

    Bytes frame (uint32_t revisionShepherdHas)
    {
        if (page == nullptr)
            return makeMessage (MessageType::none).encode();
        if (processor != nullptr)
        {
            // The parameters' values: a new frame when they change
            uint64_t hash = 14695981039346656037ull;
            for (auto* parameter : processor->getParameters())
            {
                const float value = parameter->getValue();
                uint32_t bits;
                std::memcpy (&bits, &value, 4);
                hash = (hash ^ bits) * 1099511628211ull;
            }
            if (hash != parametersHash)
            {
                parametersHash = hash;
                page->repaint();
            }
        }
        if (page->revision == revisionShepherdHas && page->revision == lastRevision)
            return answer (MessageType::unchanged);
        Layout layout;
        page->getLayout (layout);
        if (processor != nullptr)
            for (auto& knob : layout.knobs)
                if (juce::isPositiveAndBelow (knob.parameter, processor->getParameters().size()) && knob.parameterName.empty())
                    knob.parameterName = processor->getParameters()[knob.parameter]->getName (100).toStdString();
        RecordingContext::Output output;
        {
            RecordingContext context (output, glyphIds, imageIds, glyphsSent, imagesSent);
            juce::Graphics g (context);
            PushCanvas canvas (context, page->style);
            page->paint (g, canvas);
        }
        // Images not used any more: Shepherd can forget them
        List released;
        for (auto it = imagesSent.begin(); it != imagesSent.end();)
        {
            if (output.usedImages.count (*it) == 0)
            {
                released.emplace_back (*it);
                it = imagesSent.erase (it);
            }
            else
                ++it;
        }
        lastRevision = page->revision;
        return answer (MessageType::frame, Object().set (fRevision, (int64_t) page->revision).set (fLayout, layout.toObject())
                                                   .set (fCommands, output.commands).set (fGlyphs, output.newGlyphs)
                                                   .set (fImages, output.newImages).set (fReleasedImages, released));
    }

    PageFactory factory;
    juce::AudioProcessor* processor;
    std::unique_ptr<PushUIPage> page;
    ShepherdPushUIEntry entry {};
    uint16_t version = protocolVersion;
    uint32_t lastRevision = 0;
    uint64_t parametersHash = 0;
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);
    std::unique_ptr<Client> client;
    std::map<std::string, int> glyphIds;
    std::map<int64_t, int> imageIds;
    std::set<int> glyphsSent, imagesSent;
};

} // namespace shepherd::pushui

JUCE_END_IGNORE_WARNINGS_GCC_LIKE
