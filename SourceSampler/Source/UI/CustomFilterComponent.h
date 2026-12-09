/*
  ==============================================================================

    CustomFilterComponent.h

    A filter on any Freesound field in the Search tab (see FreesoundFilters.h,
    generated from Resources/freesound_filters.csv): the field, "Range" or
    "Value" for numeric fields, and min/max or a value (a list for the fields
    with a few values: yes/no for booleans, the Broad Sound Taxonomy for the
    categories, the file types, keys and notes). "?" shows the description of
    the field. Names are shown capitalised with spaces ("Ac loudness"); typing
    in an open list jumps to an item (TypeAheadComboBox).

  ==============================================================================
*/

#pragma once

#include <JuceHeader.h>
#include "SourceLookAndFeel.h"
#include "FreesoundSearch.h"
#include "FreesoundFilters.h"
#include "TypeAheadComboBox.h"


class CustomFilterComponent : public juce::Component
{
public:
    explicit CustomFilterComponent (const FreesoundCustomFilter& initial = {})
    {
        // Fields, grouped (item id = index in the definitions + 1)
        fieldCombo.setTextWhenNothingSelected ("Choose a filter...");
        juce::String lastGroup;
        const auto& definitions = getFreesoundFilterDefinitions();
        for (size_t i = 0; i < definitions.size(); ++i)
        {
            if (lastGroup != definitions[i].group)
            {
                lastGroup = definitions[i].group;
                fieldCombo.addSectionHeading (lastGroup);
            }
            fieldCombo.addItem (displayName (definitions[i].name), (int) i + 1);
        }
        // The description of each field next to its name in the list (drawn like a menu shortcut, dimmed and on the right)
        if (auto* menu = fieldCombo.getRootMenu())
            for (juce::PopupMenu::MenuItemIterator it (*menu); it.next();)
            {
                auto& item = it.getItem();
                if (item.itemID > 0 && item.itemID <= (int) definitions.size())
                {
                    const juce::String description (definitions[(size_t) item.itemID - 1].description);
                    item.shortcutKeyDescription = description.length() > 64 ? description.substring (0, 62).trimEnd() + "..." : description;
                }
            }
        fieldCombo.onChange = [this] { fieldChanged(); };
        addAndMakeVisible (fieldCombo);

        modeCombo.addItem ("Range", 1);
        modeCombo.addItem ("Value", 2);
        modeCombo.setSelectedId (initial.isRange ? 1 : 2, juce::dontSendNotification);
        modeCombo.onChange = [this] { updateVisibility(); };
        addChildComponent (modeCombo);

        for (auto* editor : { &valueEditor, &minEditor, &maxEditor })
        {
            editor->onReturnKey = [this] { if (onReturnKey) onReturnKey(); };
            addChildComponent (*editor);
        }
        minEditor.setTextToShowWhenEmpty ("min", SourceColours::dimText);
        maxEditor.setTextToShowWhenEmpty ("max", SourceColours::dimText);
        toLabel.setText ("to", juce::dontSendNotification);
        toLabel.setJustificationType (juce::Justification::centred);
        toLabel.setColour (juce::Label::textColourId, SourceColours::dimText);
        addChildComponent (toLabel);
        addChildComponent (choiceCombo);

        helpButton.setTooltip ("Description of this filter");
        helpButton.onClick = [this] { showHelp(); };
        addChildComponent (helpButton);
        removeButton.onClick = [this] { if (onRemove) onRemove(); };
        addAndMakeVisible (removeButton);

        // Initial filter
        for (size_t i = 0; i < definitions.size(); ++i)
            if (initial.name == definitions[i].name)
                fieldCombo.setSelectedId ((int) i + 1, juce::dontSendNotification);
        fieldChanged();
        valueEditor.setText (initial.value, false);
        minEditor.setText (initial.min, false);
        maxEditor.setText (initial.max, false);
        if (initial.value.isNotEmpty())
            for (int i = 0; i < choiceCombo.getNumItems(); ++i)
                if (choiceCombo.getItemText (i) == initial.value)
                    choiceCombo.setSelectedItemIndex (i, juce::dontSendNotification);
    }

    std::function<void()> onRemove, onReturnKey;

    /** A field's name as shown: "ac_loudness" is "Ac loudness". */
    static juce::String displayName (const juce::String& name)
    {
        const auto words = name.replaceCharacter ('_', ' ');
        return words.substring (0, 1).toUpperCase() + words.substring (1);
    }

    /** The values of the text fields that take one of a few (in sections; Freesound writes keys and notes with
        sharps), or nothing for the others. */
    static std::vector<std::pair<juce::String, juce::StringArray>> fixedValues (const juce::String& name)
    {
        static const juce::StringArray notes { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        if (name == "type")
            return { { {}, { "wav", "aif", "aiff", "flac", "ogg", "mp3", "m4a" } } };
        if (name == "tonality")
        {
            std::vector<std::pair<juce::String, juce::StringArray>> keys { { "Major", {} }, { "Minor", {} } };
            for (const auto& note : notes)
            {
                keys[0].second.add (note + " major");
                keys[1].second.add (note + " minor");
            }
            return keys;
        }
        if (name == "note_name")
        {
            std::vector<std::pair<juce::String, juce::StringArray>> octaves;
            for (int octave = 0; octave <= 8; ++octave)
            {
                octaves.push_back ({ "Octave " + juce::String (octave), {} });
                for (const auto& note : notes)
                    octaves.back().second.add (note + juce::String (octave));
            }
            return octaves;
        }
        return {};
    }

    FreesoundCustomFilter getFilter() const
    {
        FreesoundCustomFilter filter;
        const auto* definition = getDefinition();
        if (definition == nullptr)
            return filter;
        filter.name = definition->name;
        filter.isRange = definition->allowsRange() && modeCombo.getSelectedId() == 1;
        filter.value = usesChoices (*definition) ? choiceCombo.getText() : valueEditor.getText().trim();
        filter.min = minEditor.getText().trim();
        filter.max = maxEditor.getText().trim();
        return filter;
    }

    void resized() override
    {
        auto b = getLocalBounds();
        removeButton.setBounds (b.removeFromRight (24).withSizeKeepingCentre (22, 22));
        b.removeFromRight (2);
        helpButton.setBounds (b.removeFromRight (24).withSizeKeepingCentre (22, 22));
        b.removeFromRight (6);
        fieldCombo.setBounds (b.removeFromLeft (juce::jmin (180, b.getWidth() * 2 / 5)));
        b.removeFromLeft (4);
        if (modeCombo.isVisible())
        {
            modeCombo.setBounds (b.removeFromLeft (78));
            b.removeFromLeft (4);
        }
        choiceCombo.setBounds (b);
        valueEditor.setBounds (b);
        const int half = (b.getWidth() - 20) / 2;
        minEditor.setBounds (b.removeFromLeft (half));
        toLabel.setBounds (b.removeFromLeft (20));
        maxEditor.setBounds (b);
    }

private:
    const FreesoundFilterDefinition* getDefinition() const
    {
        const int index = fieldCombo.getSelectedId() - 1;
        const auto& definitions = getFreesoundFilterDefinitions();
        return index >= 0 && index < (int) definitions.size() ? &definitions[(size_t) index] : nullptr;
    }

    static bool usesChoices (const FreesoundFilterDefinition& definition)
    {
        using Type = FreesoundFilterDefinition::Type;
        return definition.type == Type::boolean || definition.type == Type::category || definition.type == Type::subcategory
            || ! fixedValues (definition.name).empty();
    }

    void fieldChanged()
    {
        choiceCombo.clear (juce::dontSendNotification);
        if (const auto* definition = getDefinition())
        {
            using Type = FreesoundFilterDefinition::Type;
            if (definition->type == Type::boolean)
            {
                choiceCombo.addItem ("yes", 1);
                choiceCombo.addItem ("no", 2);
                choiceCombo.setSelectedId (1, juce::dontSendNotification);
            }
            else if (definition->type == Type::category)
            {
                juce::StringArray categories;
                for (const auto& entry : getFreesoundTaxonomy())
                    categories.addIfNotAlreadyThere (entry.category);
                choiceCombo.addItemList (categories, 1);
                choiceCombo.setSelectedId (1, juce::dontSendNotification);
            }
            else if (definition->type == Type::subcategory)
            {
                // Subcategories under their category ("Other" exists in all categories: combine it with a category filter)
                juce::String lastCategory;
                int id = 1;
                for (const auto& entry : getFreesoundTaxonomy())
                {
                    if (lastCategory != entry.category)
                    {
                        lastCategory = entry.category;
                        choiceCombo.addSectionHeading (lastCategory);
                    }
                    choiceCombo.addItem (entry.subcategory, id++);
                }
                choiceCombo.setSelectedId (1, juce::dontSendNotification);
            }
            else if (const auto sections = fixedValues (definition->name); ! sections.empty())
            {
                int id = 1;
                for (const auto& [heading, values] : sections)
                {
                    if (heading.isNotEmpty())
                        choiceCombo.addSectionHeading (heading);
                    for (const auto& value : values)
                        choiceCombo.addItem (value, id++);
                }
                choiceCombo.setSelectedId (definition->name == "note_name" ? 4 * 12 + 10 : 1, juce::dontSendNotification);  // A4
            }
            const bool hasRange = ! std::isnan (definition->min) && ! std::isnan (definition->max);
            minEditor.setTextToShowWhenEmpty (hasRange ? juce::String (definition->min) : juce::String ("min"), SourceColours::dimText);
            maxEditor.setTextToShowWhenEmpty (hasRange ? juce::String (definition->max) : juce::String ("max"), SourceColours::dimText);
            valueEditor.setTextToShowWhenEmpty (definition->type == Type::string ? "text" : "value", SourceColours::dimText);
        }
        updateVisibility();
    }

    void updateVisibility()
    {
        const auto* definition = getDefinition();
        const bool choices = definition != nullptr && usesChoices (*definition);
        const bool rangeAllowed = definition != nullptr && definition->allowsRange();
        const bool range = rangeAllowed && modeCombo.getSelectedId() == 1;
        modeCombo.setVisible (rangeAllowed);
        choiceCombo.setVisible (choices);
        valueEditor.setVisible (definition != nullptr && ! choices && ! range);
        for (juce::Component* c : { (juce::Component*) &minEditor, (juce::Component*) &maxEditor, (juce::Component*) &toLabel })
            c->setVisible (range);
        helpButton.setVisible (definition != nullptr);
        resized();
    }

    void showHelp()
    {
        const auto* definition = getDefinition();
        if (definition == nullptr)
            return;
        auto text = std::make_unique<juce::Label>();
        juce::String help = displayName (definition->name) + " (" + definition->name + ")\n" + definition->description;
        if (! std::isnan (definition->min) && ! std::isnan (definition->max))
            help << "\nRange: " << juce::String (definition->min) << " to " << juce::String (definition->max);
        text->setText (help, juce::dontSendNotification);
        text->setColour (juce::Label::textColourId, SourceColours::text);
        text->setFont (juce::Font (juce::FontOptions (13.0f)));
        text->setJustificationType (juce::Justification::topLeft);
        text->setSize (300, 74);
        // Shown inside the editor's window (screen coordinates don't work for this on iOS)
        if (auto* top = getTopLevelComponent())
            juce::CallOutBox::launchAsynchronously (std::move (text), top->getLocalArea (&helpButton, helpButton.getLocalBounds()), top);
    }

    TypeAheadComboBox fieldCombo, choiceCombo;
    juce::ComboBox modeCombo;
    juce::TextEditor valueEditor, minEditor, maxEditor;
    juce::Label toLabel;
    juce::TextButton helpButton { "?" };
    IconButton removeButton { "Remove filter", IconButton::Icon::remove };
};
