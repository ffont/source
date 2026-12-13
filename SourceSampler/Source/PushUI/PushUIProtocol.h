/*
  ==============================================================================

    PushUIProtocol.h

    The messages between Shepherd and a plugin that has a page of its own for
    the Push (a device page). Shared by Shepherd and the plugins (MIT license,
    plain C++17, no JUCE): a plugin made with JUCE uses it through
    client/ShepherdPushUI.h.

    Shepherd sends a message and the plugin answers it, always (the answer
    can be empty): Shepherd drives everything, so the same messages work
    through any pipe (a socket, see trackNameMarker, or a function call in
    the same process).

    A message: "SPUI", the protocol version (u16), the message type (u16), the
    length of the rest (u32), then an object. An object: fields, each its id
    (u16), its type (u8) and its value; a list holds values; all little
    endian. Fields with unknown ids or types are skipped, so newer and older
    sides understand each other (the lower version of the two is used, see
    Open and Hello).

    The page: its declarations (Layout: knobs, buttons, what the page draws,
    options) and its drawing (a display list: commands that Shepherd plays on
    the display, see Command). See design/push-plugin-ui.md.

  ==============================================================================
*/

#pragma once

#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <variant>
#include <vector>


namespace shepherd::pushui
{

constexpr uint16_t protocolVersion = 1;
constexpr int displayWidth = 960, displayHeight = 160;


//==============================================================================
// Values and objects

struct Object;
struct Value;
using Bytes = std::vector<uint8_t>;
using List = std::vector<Value>;

enum class ValueType : uint8_t { integer = 1, number = 2, string = 3, bytes = 4, object = 5, list = 6 };

struct Value
{
    std::variant<int64_t, double, std::string, Bytes, std::shared_ptr<Object>, std::shared_ptr<List>> value;

    Value() : value (int64_t (0)) {}
    Value (int64_t v) : value (v) {}
    Value (int v) : value ((int64_t) v) {}
    Value (uint32_t v) : value ((int64_t) v) {}
    Value (bool v) : value ((int64_t) (v ? 1 : 0)) {}
    Value (double v) : value (v) {}
    Value (float v) : value ((double) v) {}
    Value (std::string v) : value (std::move (v)) {}
    Value (const char* v) : value (std::string (v)) {}
    Value (Bytes v) : value (std::move (v)) {}
    Value (Object v);
    Value (List v) : value (std::make_shared<List> (std::move (v))) {}

    ValueType getType() const { return (ValueType) (value.index() + 1); }
    int64_t getInt (int64_t fallback = 0) const
    {
        if (auto* i = std::get_if<int64_t> (&value)) return *i;
        if (auto* d = std::get_if<double> (&value)) return (int64_t) *d;
        return fallback;
    }
    double getNumber (double fallback = 0.0) const
    {
        if (auto* d = std::get_if<double> (&value)) return *d;
        if (auto* i = std::get_if<int64_t> (&value)) return (double) *i;
        return fallback;
    }
    const std::string& getString() const { static const std::string empty; auto* s = std::get_if<std::string> (&value); return s != nullptr ? *s : empty; }
    const Bytes& getBytes() const { static const Bytes empty; auto* b = std::get_if<Bytes> (&value); return b != nullptr ? *b : empty; }
    const Object& getObject() const;
    const List& getList() const { static const List empty; auto* l = std::get_if<std::shared_ptr<List>> (&value); return l != nullptr && *l != nullptr ? **l : empty; }
};

/** Fields by id (in the order they were set; setting one again replaces it). */
struct Object
{
    std::vector<std::pair<uint16_t, Value>> fields;

    Object& set (uint16_t id, Value value)
    {
        for (auto& field : fields)
            if (field.first == id)
            {
                field.second = std::move (value);
                return *this;
            }
        fields.emplace_back (id, std::move (value));
        return *this;
    }
    const Value* find (uint16_t id) const
    {
        for (const auto& field : fields)
            if (field.first == id)
                return &field.second;
        return nullptr;
    }
    bool has (uint16_t id) const { return find (id) != nullptr; }
    int64_t getInt (uint16_t id, int64_t fallback = 0) const { auto* v = find (id); return v != nullptr ? v->getInt (fallback) : fallback; }
    double getNumber (uint16_t id, double fallback = 0.0) const { auto* v = find (id); return v != nullptr ? v->getNumber (fallback) : fallback; }
    float getFloat (uint16_t id, float fallback = 0.0f) const { return (float) getNumber (id, fallback); }
    bool getBool (uint16_t id, bool fallback = false) const { return getInt (id, fallback ? 1 : 0) != 0; }
    std::string getString (uint16_t id) const { auto* v = find (id); return v != nullptr ? v->getString() : std::string(); }
    Bytes getBytes (uint16_t id) const { auto* v = find (id); return v != nullptr ? v->getBytes() : Bytes(); }
    Object getObject (uint16_t id) const;
    List getList (uint16_t id) const { auto* v = find (id); return v != nullptr ? v->getList() : List(); }
};

inline Value::Value (Object v) : value (std::make_shared<Object> (std::move (v))) {}
inline const Object& Value::getObject() const
{
    static const Object empty;
    auto* o = std::get_if<std::shared_ptr<Object>> (&value);
    return o != nullptr && *o != nullptr ? **o : empty;
}
inline Object Object::getObject (uint16_t id) const { auto* v = find (id); return v != nullptr ? v->getObject() : Object(); }


//==============================================================================
// Encoding

namespace detail
{
    inline void writeU8 (Bytes& out, uint8_t v) { out.push_back (v); }
    inline void writeU16 (Bytes& out, uint16_t v) { out.push_back ((uint8_t) v); out.push_back ((uint8_t) (v >> 8)); }
    inline void writeU32 (Bytes& out, uint32_t v) { for (int i = 0; i < 4; ++i) out.push_back ((uint8_t) (v >> (8 * i))); }
    inline void writeU64 (Bytes& out, uint64_t v) { for (int i = 0; i < 8; ++i) out.push_back ((uint8_t) (v >> (8 * i))); }
    inline void patchU32 (Bytes& out, size_t at, uint32_t v) { for (int i = 0; i < 4; ++i) out[at + (size_t) i] = (uint8_t) (v >> (8 * i)); }

    void writeObjectBody (Bytes& out, const Object& object);

    inline void writeValue (Bytes& out, const Value& value)
    {
        switch (value.getType())
        {
            case ValueType::integer: writeU64 (out, (uint64_t) value.getInt()); break;
            case ValueType::number:
            {
                const double d = value.getNumber();
                uint64_t bits;
                std::memcpy (&bits, &d, 8);
                writeU64 (out, bits);
                break;
            }
            case ValueType::string:
                writeU32 (out, (uint32_t) value.getString().size());
                out.insert (out.end(), value.getString().begin(), value.getString().end());
                break;
            case ValueType::bytes:
                writeU32 (out, (uint32_t) value.getBytes().size());
                out.insert (out.end(), value.getBytes().begin(), value.getBytes().end());
                break;
            case ValueType::object:
            {
                const size_t at = out.size();
                writeU32 (out, 0);
                writeObjectBody (out, value.getObject());
                patchU32 (out, at, (uint32_t) (out.size() - at - 4));
                break;
            }
            case ValueType::list:
            {
                const size_t at = out.size();
                writeU32 (out, 0);
                writeU32 (out, (uint32_t) value.getList().size());
                for (const auto& item : value.getList())
                {
                    writeU8 (out, (uint8_t) item.getType());
                    writeValue (out, item);
                }
                patchU32 (out, at, (uint32_t) (out.size() - at - 4));
                break;
            }
        }
    }

    inline void writeObjectBody (Bytes& out, const Object& object)
    {
        for (const auto& [id, value] : object.fields)
        {
            writeU16 (out, id);
            writeU8 (out, (uint8_t) value.getType());
            writeValue (out, value);
        }
    }

    struct Reader
    {
        const uint8_t* data;
        size_t size, position = 0;
        bool failed = false;

        bool canRead (size_t n) { if (position + n > size) failed = true; return ! failed; }
        uint8_t u8() { return canRead (1) ? data[position++] : 0; }
        uint16_t u16() { if (! canRead (2)) return 0; const uint16_t v = (uint16_t) (data[position] | (data[position + 1] << 8)); position += 2; return v; }
        uint32_t u32() { if (! canRead (4)) return 0; uint32_t v = 0; for (int i = 0; i < 4; ++i) v |= (uint32_t) data[position + (size_t) i] << (8 * i); position += 4; return v; }
        uint64_t u64() { if (! canRead (8)) return 0; uint64_t v = 0; for (int i = 0; i < 8; ++i) v |= (uint64_t) data[position + (size_t) i] << (8 * i); position += 8; return v; }

        /** A value of a type; false (and skipped, if it can be) for an unknown type. */
        bool readValue (uint8_t type, Value& value, int depth)
        {
            if (depth > 32) { failed = true; return false; }
            switch ((ValueType) type)
            {
                case ValueType::integer: value = Value ((int64_t) u64()); return ! failed;
                case ValueType::number: { const uint64_t bits = u64(); double d; std::memcpy (&d, &bits, 8); value = Value (d); return ! failed; }
                case ValueType::string:
                {
                    const uint32_t n = u32();
                    if (! canRead (n)) return false;
                    value = Value (std::string ((const char*) data + position, n));
                    position += n;
                    return true;
                }
                case ValueType::bytes:
                {
                    const uint32_t n = u32();
                    if (! canRead (n)) return false;
                    value = Value (Bytes (data + position, data + position + n));
                    position += n;
                    return true;
                }
                case ValueType::object:
                {
                    const uint32_t n = u32();
                    if (! canRead (n)) return false;
                    Reader inner { data + position, n };
                    Object object;
                    inner.readObjectBody (object, depth + 1);
                    position += n;
                    if (inner.failed) { failed = true; return false; }
                    value = Value (std::move (object));
                    return true;
                }
                case ValueType::list:
                {
                    const uint32_t n = u32();
                    if (! canRead (n)) return false;
                    Reader inner { data + position, n };
                    const uint32_t count = inner.u32();
                    List list;
                    for (uint32_t i = 0; i < count && ! inner.failed; ++i)
                    {
                        Value item;
                        if (inner.readValue (inner.u8(), item, depth + 1))
                            list.push_back (std::move (item));
                        else
                            break;  // (an unknown type in a list can't be skipped)
                    }
                    position += n;
                    value = Value (std::move (list));
                    return true;
                }
            }
            return false;
        }

        void readObjectBody (Object& object, int depth)
        {
            while (position < size && ! failed)
            {
                const uint16_t id = u16();
                const uint8_t type = u8();
                Value value;
                if (type < 1 || type > 6)
                {
                    // Unknown type: newer types will all start with a u32 length, so they can be skipped
                    const uint32_t n = u32();
                    if (! canRead (n)) return;
                    position += n;
                    continue;
                }
                if (readValue (type, value, depth))
                    object.fields.emplace_back (id, std::move (value));
            }
        }
    };
}


//==============================================================================
// Messages

enum class MessageType : uint16_t
{
    // Shepherd -> plugin
    probe = 1,          // Is there a page? (answer: Hello, or None)
    open = 2,           // The page is shown (Open); answer: Hello
    close = 3,          // The page is hidden (or closed)
    requestFrame = 4,   // A frame (field revision: the one Shepherd has); answer: Frame or Unchanged
    knob = 5,           // A knob without a parameter turned (index, increment, modifiers)
    knobTouch = 6,      // A knob touched (index, touched)
    button = 7,         // A button (row, index, pressed, modifiers)
    jog = 8,            // A Push 3's jog wheel turned (increment), if the page uses it
    pad = 9,            // A pad (column, row from the top, velocity, pressed), if the page uses the pads
    listEvent = 10,     // A list or tile grid of the page (id, index, pressed)
    result = 11,        // The result of a request (requestId, cancelled, index or text)

    // Plugin -> Shepherd (answers)
    none = 100,         // Nothing to say (or no page)
    hello = 101,        // Hello: the plugin's version of the protocol and its page's name (and, as the first message on a
                        // socket, fToken: which plugin it is, see trackNameMarker)
    frame = 102,        // A frame (Frame)
    unchanged = 103     // The frame didn't change since the revision Shepherd has
};

/** Field ids (one space for all objects). */
enum Field : uint16_t
{
    // Messages
    fVersion = 1, fName, fRevision, fIndex, fIncrement, fModifiers, fTouched, fRow, fPressed, fColumn, fVelocity,
    fRequestId, fCancelled, fText, fRequests, fWidth, fHeight, fStyle, fLayout, fCommands, fImages, fReleasedImages,
    fGlyphs, fListId, fHostName, fToken,

    // Layout
    fKnobs = 50, fUpperRow, fLowerRow, fRegions, fUsesLowerRow, fUsesPads, fUsesJog, fUsesPageButtons, fFrameRate, fPads,
    fLists, fUnusedProgramName,

    // Knobs and buttons
    fTitle = 80, fValueText, fValue, fParameter, fColour, fBipolar, fRound, fLabel, fHighlighted, fPulse, fParameterName, fModulation,

    // Display list commands
    fCommand = 100, fX, fY, fW, fH, fPath, fTransform, fColours, fPositions, fGlyphIds, fScaleX, fScaleY, fImage,
    fOpacity, fRadial, fThickness, fJustification, fBold, fSize, fVertical, fPeaks, fLitStart, fLitEnd, fDimColour,
    fLevel, fSelected, fChecked, fHeader, fId, fData, fX2, fY2, fBottomColour,

    // Lists and tile grids
    fItems = 150, fColumns, fEncoder, fRowHeight
};

/** Modifiers held with a knob or button. */
enum Modifier : uint32_t { modShift = 1, modSelect = 2, modDelete = 4 };

/** The rows of buttons (and the other buttons a page can use). */
enum Row : int { rowUpper = 0, rowLower = 1, rowPageLeft = 2, rowPageRight = 3, rowJogPress = 4 };

/** The regions of the display that the page draws itself (Layout::regions). */
enum Region : uint32_t { regionUpperLabels = 1, regionBody = 2, regionLowerLabels = 4 };

/** Colours can be given as a role of Shepherd's style (styleColour: 0x01000000 | role), otherwise they are ARGB. */
enum StyleRole : uint32_t { roleBackground = 1, roleText, roleDimText, roleAccent, roleTrack, roleControl, roleHighlight };
constexpr uint32_t styleRoleMarker = 0x01000000;  // (a colour with an alpha of 1/255 is not used as a colour)
constexpr uint32_t styleColour (StyleRole role) { return styleRoleMarker | (uint32_t) role; }
constexpr bool isStyleRole (uint32_t colour) { return (colour & 0xff000000) == styleRoleMarker; }

/** The display list's commands. Coordinates are the display's pixels, after the plugin's transforms (the recorder
    applies them). Colours are ARGB, or style roles. */
enum class Command : int
{
    // Graphics
    save = 1, restore, clipRect, clipPath, excludeClipRect,
    setColour, setGradient, setOpacity,
    fillRect, fillPath, drawLine, glyphRun, drawImage,
    beginLayer, endLayer,
    // Shepherd's widgets
    knob = 100, slider, upperLabel, lowerLabel, text, waveform, meter, listRow,
    list    // fId: a list or tile grid of the layout, drawn here by Shepherd
};

/** The style that Shepherd sends with Open: its colours (by StyleRole) and sizes. */
struct Style
{
    uint32_t colours[8] = {};
    float partWidth = 120.0f, upperRowHeight = 18.0f, lowerRowTop = 140.0f;

    Object toObject() const
    {
        List list;
        for (auto c : colours)
            list.emplace_back ((int64_t) c);
        return Object().set (fColours, list).set (fW, partWidth).set (fH, upperRowHeight).set (fY, lowerRowTop);
    }
    static Style fromObject (const Object& o)
    {
        Style style;
        const auto list = o.getList (fColours);
        for (size_t i = 0; i < 8 && i < list.size(); ++i)
            style.colours[i] = (uint32_t) list[i].getInt();
        style.partWidth = o.getFloat (fW, 120.0f);
        style.upperRowHeight = o.getFloat (fH, 18.0f);
        style.lowerRowTop = o.getFloat (fY, 140.0f);
        return style;
    }
};

inline List floatList (const std::vector<float>& values)
{
    List list;
    for (auto v : values)
        list.emplace_back ((double) v);
    return list;
}

inline std::vector<float> floatsOf (const List& list)
{
    std::vector<float> values;
    for (const auto& v : list)
        values.push_back ((float) v.getNumber());
    return values;
}

struct Knob
{
    std::string title, valueText;
    float value = -1.0f;       // 0..1, -1: no position
    int parameter = -1;        // >= 0: the plugin's parameter (Shepherd turns it, and it shows its name and value)
    std::string parameterName; // Its name (the helper sets it): Shepherd looks for it by name first, as the order of
                               // the parameters a host sees may not be the plugin's (Audio Units)
    uint32_t colour = 0;       // 0: the track's colour
    bool bipolar = false, round = true;
    std::vector<float> modulation;  // Values (0..1) that modulation gives it now (e.g. one per voice), shown as dots

    Object toObject() const
    {
        return Object().set (fTitle, title).set (fValueText, valueText).set (fValue, value).set (fParameter, parameter)
                       .set (fColour, colour).set (fBipolar, bipolar).set (fRound, round).set (fParameterName, parameterName).set (fModulation, floatList (modulation));
    }
    static Knob fromObject (const Object& o)
    {
        Knob k;
        k.title = o.getString (fTitle);
        k.valueText = o.getString (fValueText);
        k.value = o.getFloat (fValue, -1.0f);
        k.parameter = (int) o.getInt (fParameter, -1);
        k.colour = (uint32_t) o.getInt (fColour);
        k.bipolar = o.getBool (fBipolar);
        k.round = o.getBool (fRound, true);
        k.parameterName = o.getString (fParameterName);
        k.modulation = floatsOf (o.getList (fModulation));
        return k;
    }
};

struct Button
{
    std::string label;
    uint32_t colour = 0;       // The LED's colour and the label's (0: off, no label)
    bool highlighted = false, pulse = false;

    Object toObject() const { return Object().set (fLabel, label).set (fColour, colour).set (fHighlighted, highlighted).set (fPulse, pulse); }
    static Button fromObject (const Object& o)
    {
        return { o.getString (fLabel), (uint32_t) o.getInt (fColour), o.getBool (fHighlighted), o.getBool (fPulse) };
    }
};

/** A list or a tile grid that Shepherd scrolls (with an encoder or the jog wheel) and draws (where the display
    list has a Command::list with its id). The page gets listEvent when the selection changes (pressed false) and when
    the jog wheel is pressed on it (pressed true). */
struct ListItem
{
    std::string label;
    uint32_t colour = 0;       // Tiles: their colour (0: the track's)
    bool checked = false, header = false;
    int image = 0;             // Tiles: a picture (drawImage's id, of an image drawn before in the same frame)

    Object toObject() const { return Object().set (fLabel, label).set (fColour, colour).set (fChecked, checked).set (fHeader, header).set (fImage, image); }
    static ListItem fromObject (const Object& o)
    {
        return { o.getString (fLabel), (uint32_t) o.getInt (fColour), o.getBool (fChecked), o.getBool (fHeader), (int) o.getInt (fImage) };
    }
};

struct ListDeclaration
{
    int id = 0;
    float x = 0.0f, y = 0.0f, width = 0.0f, height = 0.0f;
    std::vector<ListItem> items;
    int columns = 0;           // 0: a list (rows); > 0: a tile grid with that many columns
    float rowHeight = 18.0f;   // Of a row, or of a tile
    int encoder = -1;          // 0..7: the encoder that scrolls it (not sent to the page), -1: the jog wheel
    int selected = 0;          // The page's selection: Shepherd uses it when it changes (and when the list is new)

    Object toObject() const
    {
        List list;
        for (const auto& item : items)
            list.emplace_back (item.toObject());
        return Object().set (fId, id).set (fX, x).set (fY, y).set (fW, width).set (fH, height).set (fItems, list)
                       .set (fColumns, columns).set (fRowHeight, rowHeight).set (fEncoder, encoder).set (fSelected, selected);
    }
    static ListDeclaration fromObject (const Object& o)
    {
        ListDeclaration d;
        d.id = (int) o.getInt (fId);
        d.x = o.getFloat (fX);
        d.y = o.getFloat (fY);
        d.width = o.getFloat (fW);
        d.height = o.getFloat (fH);
        for (const auto& item : o.getList (fItems))
            d.items.push_back (ListItem::fromObject (item.getObject()));
        d.columns = (int) o.getInt (fColumns);
        d.rowHeight = o.getFloat (fRowHeight, 18.0f);
        d.encoder = (int) o.getInt (fEncoder, -1);
        d.selected = (int) o.getInt (fSelected);
        return d;
    }
};

/** What the page's controls are, whoever draws the display. */
struct Layout
{
    Knob knobs[8];
    Button upperRow[7];        // Indices 1..6 are buttons 3..8. Index 0 is reserved for Presets.
    Button lowerRow[8];
    uint32_t regions = 0;      // Or of Region: what the display list draws instead of Shepherd
    bool usesLowerRow = true;  // False: the lower row selects tracks, the display shows their names
    bool usesPads = false, usesJog = false, usesPageButtons = false;
    std::string unusedProgramName;  // Host program name used for unused slots.
    int frameRate = 30;        // 1..30
    uint32_t pads[64] = {};    // If usesPads: their colours (rows from the top)
    std::vector<ListDeclaration> lists;

    Object toObject() const
    {
        List k, u, l, p;
        for (const auto& knob : knobs) k.emplace_back (knob.toObject());
        for (const auto& b : upperRow) u.emplace_back (b.toObject());
        for (const auto& b : lowerRow) l.emplace_back (b.toObject());
        Object o;
        o.set (fKnobs, k).set (fUpperRow, u).set (fLowerRow, l).set (fRegions, regions).set (fUsesLowerRow, usesLowerRow)
         .set (fUsesPads, usesPads).set (fUsesJog, usesJog).set (fUsesPageButtons, usesPageButtons).set (fFrameRate, frameRate);
        if (! unusedProgramName.empty())
            o.set (fUnusedProgramName, unusedProgramName);
        if (usesPads)
        {
            for (auto c : pads) p.emplace_back ((int64_t) c);
            o.set (fPads, p);
        }
        if (! lists.empty())
        {
            List declarations;
            for (const auto& d : lists)
                declarations.emplace_back (d.toObject());
            o.set (fLists, declarations);
        }
        return o;
    }
    static Layout fromObject (const Object& o)
    {
        Layout layout;
        const auto k = o.getList (fKnobs), u = o.getList (fUpperRow), l = o.getList (fLowerRow), p = o.getList (fPads);
        for (size_t i = 0; i < 8 && i < k.size(); ++i) layout.knobs[i] = Knob::fromObject (k[i].getObject());
        for (size_t i = 0; i < 7 && i < u.size(); ++i) layout.upperRow[i] = Button::fromObject (u[i].getObject());
        for (size_t i = 0; i < 8 && i < l.size(); ++i) layout.lowerRow[i] = Button::fromObject (l[i].getObject());
        for (size_t i = 0; i < 64 && i < p.size(); ++i) layout.pads[i] = (uint32_t) p[i].getInt();
        layout.regions = (uint32_t) o.getInt (fRegions);
        layout.usesLowerRow = o.getBool (fUsesLowerRow, true);
        layout.usesPads = o.getBool (fUsesPads);
        layout.unusedProgramName = o.getString (fUnusedProgramName);
        layout.usesJog = o.getBool (fUsesJog);
        layout.usesPageButtons = o.getBool (fUsesPageButtons);
        for (const auto& d : o.getList (fLists))
            layout.lists.push_back (ListDeclaration::fromObject (d.getObject()));
        layout.frameRate = (int) o.getInt (fFrameRate, 30);
        if (layout.frameRate < 1) layout.frameRate = 1;
        if (layout.frameRate > 30) layout.frameRate = 30;
        return layout;
    }
};

/** A message: its type and its object. */
struct Message
{
    MessageType type = MessageType::none;
    uint16_t version = protocolVersion;
    Object object;

    Bytes encode() const
    {
        Bytes out { 'S', 'P', 'U', 'I' };
        detail::writeU16 (out, version);
        detail::writeU16 (out, (uint16_t) type);
        detail::writeU32 (out, 0);
        detail::writeObjectBody (out, object);
        detail::patchU32 (out, 8, (uint32_t) (out.size() - 12));
        return out;
    }

    /** False if it isn't a message (wrong magic, cut short). */
    static bool decode (const uint8_t* data, size_t size, Message& message)
    {
        if (size < 12 || std::memcmp (data, "SPUI", 4) != 0)
            return false;
        detail::Reader header { data + 4, 8 };
        message.version = header.u16();
        message.type = (MessageType) header.u16();
        const uint32_t length = header.u32();
        if (12 + (size_t) length > size)
            return false;
        message.object = {};
        detail::Reader body { data + 12, length };
        body.readObjectBody (message.object, 0);
        return ! body.failed;
    }
    static bool decode (const Bytes& bytes, Message& message) { return decode (bytes.data(), bytes.size(), message); }
};

inline Message makeMessage (MessageType type, Object object = {}) { Message m; m.type = type; m.object = std::move (object); return m; }

//==============================================================================
// Requests (in answers: fRequests, a list of objects with fCommand set to one of these)

enum class Request : int
{
    menu = 1,       // fRequestId, fTitle, fLists: items (fLabel, fId, fChecked, fHeader, fLists: submenu) -> result: fIndex = item id
    textEntry,      // fRequestId, fTitle, fText (initial), fLists: suggestions (strings) -> result: fText
    confirm,        // fRequestId, fText, fLabel (the button) -> result: cancelled or not
    notify          // fText
};

//==============================================================================
// Finding Shepherd (any plugin format, in Shepherd's process or not): Shepherd sets the plugin's track name (JUCE:
// AudioProcessor::updateTrackProperties) to "<name> [shepherd-push-ui:<port>:<token>]" for a moment; the plugin
// connects to 127.0.0.1:<port> (a JUCE InterprocessConnection with socketMagic) and sends Hello with the token. Then
// Shepherd sends its messages and the plugin answers each one, on that connection. Shepherd sets the plain name again.

constexpr const char* trackNameMarker = "[shepherd-push-ui:";
constexpr uint32_t socketMagic = 0x53505549;  // "SPUI"

//==============================================================================
// The C entry point of plugins loaded in Shepherd's process (VST3, AUv2, LV2): Shepherd calls it with a message and
// the plugin calls reply once, before returning, with its answer.

extern "C"
{
    typedef void (*ShepherdPushUIReply) (void* replyContext, const uint8_t* answer, size_t answerSize);

    struct ShepherdPushUIEntry
    {
        uint32_t structVersion;   // 1
        void* context;
        void (*call) (void* context, const uint8_t* message, size_t messageSize, ShepherdPushUIReply reply, void* replyContext);
    };
}

} // namespace shepherd::pushui
