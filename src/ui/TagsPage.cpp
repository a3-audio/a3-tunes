// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "TagsPage.h"

#include "Palette.h"

#include <algorithm>
#include <utility>

namespace
{
// Shares of the window's line (the mockup's 26 unit line: chips 60, gaps 10).
constexpr float chipLines = 2.0f;       // a chip's height
constexpr float gapLines = 0.38f;       // between chips, tiles and columns
constexpr float padLines = 0.7f;        // inside a tile
constexpr float headLines = 1.2f;       // a tile's head
constexpr float headTextLines = 0.62f;
constexpr float dotLines = 0.3f;
constexpr float sideShare = 0.21f;      // THIS TRACK's share of the width
constexpr float bigCountLines = 1.45f;  // "7 tags"
constexpr float noteLines = 0.6f;       // the small lines under captions
constexpr float sideChipLines = 1.6f;   // THIS TRACK's chips
constexpr float fieldLines = 2.1f;      // MY TAGS' field
constexpr float keyLines = 2.3f;        // EDIT TAGS..., CLEAR ALL TAGS
constexpr float cornerLines = 0.25f;
constexpr float minTileLines = 6.0f;    // the + GROUP tile's least height
constexpr float nameFieldLines = 9.0f;  // the name field over "+ tag" / "+ GROUP"
constexpr float freeTextLines = 0.75f;  // MY TAGS' text
constexpr float sideReserveLines = 5.0f; // what THIS TRACK's chips leave for MY TAGS
} // namespace

// The group tiles' own component, in the page's scroller (review M5): it paints the tiles' frames and heads.
class TagsPage::Tiles : public juce::Component
{
public:
    explicit Tiles(TagsPage& owner) : page(owner) {}
    void paint(juce::Graphics& g) override { page.paintTiles(g); }

private:
    TagsPage& page;
};

TagsPage::TagsPage() : tilesContent(std::make_unique<Tiles>(*this))
{
    tileScroller.setScrollBarsShown(true, false);
    tileScroller.setViewedComponent(tilesContent.get(), false);
    addAndMakeVisible(tileScroller);
    addGroup = makeChip("+ GROUP", TagChip::Kind::add, [this] { startAddingGroup(); }, tilesContent.get());
    addGroup->setTooltip("A new group of tags (e.g. Energy, Language, Venue)");

    freeField.setColour(juce::TextEditor::backgroundColourId, palette::background);
    freeField.setColour(juce::TextEditor::textColourId, palette::text);
    freeField.setColour(juce::TextEditor::outlineColourId, palette::outline);
    freeField.setTextToShowWhenEmpty("comma separated", palette::textDim);
    freeField.onReturnKey = [this] { typeFreeText(freeField.getText()); };
    freeField.onFocusLost = [this] {
        if (freeField.getText() != tags::freeTags(mine, words).joinIntoString(", "))
            typeFreeText(freeField.getText());
    };
    addAndMakeVisible(freeField);

    nameEditor.setColour(juce::TextEditor::backgroundColourId, palette::background);
    nameEditor.setColour(juce::TextEditor::textColourId, palette::text);
    nameEditor.setColour(juce::TextEditor::outlineColourId, palette::selected);
    nameEditor.onReturnKey = [this] { typeName(nameEditor.getText()); };
    nameEditor.onEscapeKey = [this] {
        addingGroup = -2;
        nameEditor.setVisible(false);
    };
    nameEditor.onFocusLost = nameEditor.onEscapeKey;
    tilesContent->addChildComponent(nameEditor); // over a chip in the tiles: it scrolls with them

    editTags.setTooltip("Rename, merge, move and delete tags and groups, for the whole library");
    editTags.onClick = [this] {
        juce::Component::SafePointer<TagsPage> self(this);
        juce::MessageManager::callAsync([self] {
            if (self != nullptr && self->onEditTags)
                self->onEditTags();
        });
    };
    clearAllButton.setColour(juce::TextButton::textColourOffId, palette::deleteInk);
    clearAllButton.setTooltip("Clear every tag of this track (the free text stays)");
    clearAllButton.onClick = [this] {
        juce::Component::SafePointer<TagsPage> self(this);
        juce::MessageManager::callAsync([self] {
            if (self != nullptr)
                self->clearAll();
        });
    };
    for (auto* key : {&editTags, &clearAllButton})
    {
        key->setWantsKeyboardFocus(false);
        key->setColour(juce::TextButton::buttonColourId, palette::key);
        addAndMakeVisible(*key);
    }
    rebuild();
}

TagsPage::~TagsPage() = default;

juce::Component& TagsPage::tileContent()
{
    return *tilesContent;
}

std::unique_ptr<TagChip> TagsPage::makeChip(const juce::String& name, TagChip::Kind kind, std::function<void()> action,
                                            juce::Component* parent)
{
    auto chip = std::make_unique<TagChip>(name, kind);
    // Posted: what a tap causes may rebuild the chips, this one too.
    chip->onClick = [this, action = std::move(action)] {
        juce::Component::SafePointer<TagsPage> self(this);
        juce::MessageManager::callAsync([self, action] {
            if (self != nullptr)
                action();
        });
    };
    (parent != nullptr ? *parent : static_cast<juce::Component&>(*this)).addAndMakeVisible(*chip);
    return chip;
}

void TagsPage::setLineHeight(int newLine)
{
    if (newLine == line || newLine <= 0)
        return;
    line = newLine;
    resized();
}

void TagsPage::setVocabulary(const tags::Vocabulary& vocabulary)
{
    words = vocabulary;
    rebuild();
}

void TagsPage::setTrack(std::shared_ptr<const LoadedTrack> newTrack, bool canWrite)
{
    track = std::move(newTrack);
    writable = canWrite;
    mine = track != nullptr ? track->open.data.track.myTags : juce::StringArray();
    rebuild();
}

void TagsPage::setMyTags(const juce::StringArray& myTags)
{
    mine = myTags;
    rebuild();
}

void TagsPage::say(const juce::String& text) const
{
    if (onStatus)
        onStatus(text);
}

void TagsPage::ask(juce::StringArray myTags)
{
    if (!editable())
        return say(track == nullptr ? "No track on this deck" : "This file's tags cannot be written (read-only)");
    if (myTags != mine && onTagsChanged)
        onTagsChanged(std::move(myTags));
}

void TagsPage::changeVocabulary(const tags::Vocabulary& vocabulary)
{
    words = vocabulary;
    if (onVocabularyChanged)
        onVocabularyChanged(words);
    rebuild();
}

void TagsPage::tap(const juce::String& tag)
{
    ask(tags::toggled(mine, words, tag));
}

void TagsPage::typeFreeText(const juce::String& text)
{
    ask(tags::withFreeText(mine, words, text));
}

void TagsPage::clearAll()
{
    ask(tags::freeTags(mine, words));
}

void TagsPage::takeSuggestion(const juce::String& tag)
{
    if (!editable())
        return ask(mine);
    for (const auto& suggestion : suggestions)
        if (suggestion.tag.equalsIgnoreCase(tag))
        {
            auto vocabulary = words;
            auto myTags = mine;
            if (const auto why = tags::take(suggestion, vocabulary, myTags); why.isNotEmpty())
                return say("Not added: " + why);
            if (words.groupOf(tag) < 0) // a new tag
                changeVocabulary(vocabulary);
            return ask(myTags);
        }
}

void TagsPage::startAdding(int group)
{
    if (group < 0 || group >= (int)tiles.size() || !editable())
        return;
    addingGroup = group;
    nameEditor.setTextToShowWhenEmpty("new tag in " + words.groups()[(size_t)group].name, palette::textDim);
    nameEditor.setText({}, false);
    nameEditor.setBounds(tiles[(size_t)group].add->getBounds().withWidth(juce::roundToInt((float)line * nameFieldLines)));
    nameEditor.setVisible(true);
    nameEditor.toFront(false);
    if (isShowing())
        nameEditor.grabKeyboardFocus();
}

void TagsPage::startAddingGroup()
{
    addingGroup = -1;
    nameEditor.setTextToShowWhenEmpty("new group", palette::textDim);
    nameEditor.setText({}, false);
    nameEditor.setBounds(addGroup->getBounds().withWidth(juce::roundToInt((float)line * nameFieldLines)));
    nameEditor.setVisible(true);
    nameEditor.toFront(false);
    if (isShowing())
        nameEditor.grabKeyboardFocus();
}

void TagsPage::typeName(const juce::String& name)
{
    const auto group = std::exchange(addingGroup, -2);
    nameEditor.setVisible(false);
    if (group < -1)
        return;
    auto vocabulary = words;
    const auto why = group == -1 ? vocabulary.addGroup(name) : vocabulary.addTag(group, name);
    if (why.isNotEmpty())
        return say("Not added: " + why);
    changeVocabulary(vocabulary);
    if (group >= 0)
        tap(name.trim());
}

TagChip* TagsPage::chip(const juce::String& tag)
{
    for (auto& tile : tiles)
        for (auto& c : tile.chips)
            if (c->getButtonText().equalsIgnoreCase(tag))
                return c.get();
    return nullptr;
}

TagChip* TagsPage::suggestionChip(const juce::String& tag)
{
    for (auto& tile : tiles)
        for (auto& c : tile.suggested)
            if (c->getButtonText().equalsIgnoreCase(tag))
                return c.get();
    return nullptr;
}

TagChip& TagsPage::addTagChip(int group)
{
    return *tiles[(size_t)juce::jlimit(0, (int)tiles.size() - 1, group)].add;
}

// The chips again for the vocabulary, the track's tags and its suggestions.
void TagsPage::rebuild()
{
    tiles.clear();
    trackChips.clear();
    a3t::TrackInfo info;
    if (track != nullptr)
        info = track->open.data.track;
    info.myTags = mine;
    suggestions = track != nullptr ? tags::suggestionsFor(info, words, {tags::genreStyles}) : std::vector<tags::Suggestion>{};

    for (size_t g = 0; g < words.groups().size(); ++g)
    {
        Tile tile;
        tile.group = (int)g;
        for (const auto& tag : words.groups()[g].tags)
        {
            auto c = makeChip(tag, TagChip::Kind::tag, [this, tag] { tap(tag); }, tilesContent.get());
            c->setTooltip("Tap to set or clear " + tag);
            tile.chips.push_back(std::move(c));
        }
        for (const auto& suggestion : suggestions)
            if (suggestion.group == (int)g)
            {
                auto c = makeChip(suggestion.tag, TagChip::Kind::suggestion,
                                  [this, tag = suggestion.tag] { takeSuggestion(tag); }, tilesContent.get());
                c->setTooltip("Found in the library (" + suggestion.source + "), not yet a tag: tap to add it");
                tile.suggested.push_back(std::move(c));
            }
        tile.add = makeChip("+ tag", TagChip::Kind::add, [this, g] { startAdding((int)g); }, tilesContent.get());
        tile.add->setTooltip("A new tag in " + words.groups()[g].name + ", set on this track");
        tiles.push_back(std::move(tile));
    }
    for (const auto& tag : tags::setTags(mine, words))
    {
        auto c = makeChip(tag, TagChip::Kind::tag, [this, tag] { tap(tag); });
        c->setTooltip("Tap to clear " + tag);
        trackChips.push_back(std::move(c));
    }
    freeField.setText(tags::freeTags(mine, words).joinIntoString(", "), false);
    showState();
    resized();
    repaint();
}

void TagsPage::showState()
{
    const auto can = editable();
    for (auto& tile : tiles)
    {
        for (auto& c : tile.chips)
        {
            c->setOn(tags::hasTag(mine, c->getButtonText()));
            c->setEnabled(can);
        }
        for (auto& c : tile.suggested)
            c->setEnabled(can);
        tile.add->setEnabled(can);
    }
    for (auto& c : trackChips)
    {
        c->setOn(true);
        c->setEnabled(can);
    }
    addGroup->setEnabled(true); // the vocabulary is the app's, not the file's
    freeField.setReadOnly(!can);
    clearAllButton.setEnabled(can && !thisTrackTags().isEmpty());
}

void TagsPage::resized()
{
    const auto gap = juce::roundToInt((float)line * gapLines);
    auto area = getLocalBounds().reduced(gap);
    side = area.removeFromRight(juce::roundToInt((float)area.getWidth() * sideShare));
    area.removeFromRight(gap);
    tileScroller.setBounds(area);
    tileScroller.setScrollBarThickness(std::max(1, juce::roundToInt((float)line * gapLines)));
    fitTiles();
    layoutSide(side);
}

// The tiles at the scroller's width (less its bar when they need more than its height), as tall as they need.
void TagsPage::fitTiles()
{
    const auto view = tileScroller.getHeight();
    auto width = tileScroller.getWidth();
    auto needed = layoutTiles({0, 0, width, 1 << 20});
    if (needed > view)
    {
        width = std::max(0, width - tileScroller.getScrollBarThickness());
        needed = layoutTiles({0, 0, width, 1 << 20});
    }
    tilesContent->setSize(width, std::max(view, needed));
}

// Group 0 across the width (the mockup's GENRE), the others two a row, then the + GROUP tile; the lowest bottom.
int TagsPage::layoutTiles(juce::Rectangle<int> area)
{
    const auto gap = juce::roundToInt((float)line * gapLines);
    const auto pad = juce::roundToInt((float)line * padLines);
    const auto chipHeight = juce::roundToInt((float)line * chipLines);
    const auto head = juce::roundToInt((float)line * headLines);
    const auto half = (area.getWidth() - gap) / 2;

    const auto chipsOf = [](Tile& tile) {
        std::vector<TagChip*> out;
        for (auto& c : tile.chips)
            out.push_back(c.get());
        for (auto& c : tile.suggested)
            out.push_back(c.get());
        out.push_back(tile.add.get());
        return out;
    };
    const auto widthsOf = [chipHeight](const std::vector<TagChip*>& chips) {
        std::vector<int> widths;
        for (auto* c : chips)
            widths.push_back(c->idealWidth(chipHeight));
        return widths;
    };
    const auto heightFor = [&](Tile& tile, int width) {
        return 2 * pad + head + tagchips::flowHeight(widthsOf(chipsOf(tile)), width - 2 * pad, chipHeight, gap);
    };
    const auto place = [&](Tile& tile, juce::Rectangle<int> bounds) {
        tile.bounds = bounds;
        const auto chips = chipsOf(tile);
        const auto spots = tagchips::flow(widthsOf(chips), bounds.reduced(pad).withTrimmedTop(head), chipHeight, gap);
        for (size_t i = 0; i < chips.size(); ++i)
        {
            chips[i]->setBounds(spots[i]);
            chips[i]->setVisible(!spots[i].isEmpty());
        }
    };

    auto rest = area;
    size_t next = 0;
    if (!tiles.empty())
    {
        const auto height = std::min(rest.getHeight(), heightFor(tiles[0], rest.getWidth()));
        place(tiles[0], rest.removeFromTop(height));
        rest.removeFromTop(gap);
        next = 1;
    }
    // Pairs, then + GROUP beside the last one or in a row of its own.
    while (next < tiles.size())
    {
        const auto hasPair = next + 1 < tiles.size();
        auto height = heightFor(tiles[next], half);
        if (hasPair)
            height = std::max(height, heightFor(tiles[next + 1], half));
        height = std::min(height, std::max(0, rest.getHeight()));
        auto row = rest.removeFromTop(height);
        rest.removeFromTop(gap);
        place(tiles[next], row.removeFromLeft(half));
        row.removeFromLeft(gap);
        if (hasPair)
            place(tiles[next + 1], row);
        else
            addGroupTile = row;
        next += hasPair ? 2 : 1;
        if (!hasPair)
        {
            addGroup->setBounds(addGroupTile.reduced(pad).withTrimmedTop(head).withHeight(chipHeight)
                                    .withWidth(addGroup->idealWidth(chipHeight)));
            return addGroupTile.getBottom();
        }
    }
    addGroupTile = rest.withHeight(std::max(std::min(rest.getHeight(), juce::roundToInt((float)line * minTileLines)), 0))
                       .withWidth(half);
    addGroup->setBounds(addGroupTile.reduced(pad).withTrimmedTop(head).withHeight(chipHeight)
                            .withWidth(addGroup->idealWidth(chipHeight)));
    return addGroupTile.getBottom();
}

void TagsPage::layoutSide(juce::Rectangle<int> area)
{
    const auto gap = juce::roundToInt((float)line * gapLines);
    const auto pad = juce::roundToInt((float)line * padLines);
    auto inner = area.reduced(pad);
    const auto keyHeight = juce::roundToInt((float)line * keyLines);
    clearAllButton.setBounds(inner.removeFromBottom(keyHeight));
    inner.removeFromBottom(gap);
    editTags.setBounds(inner.removeFromBottom(keyHeight));
    inner.removeFromBottom(gap);

    inner.removeFromTop(juce::roundToInt((float)line * headLines)); // THIS TRACK
    countRow = inner.removeFromTop(juce::roundToInt((float)line * (bigCountLines + noteLines + gapLines)));
    const auto chipHeight = juce::roundToInt((float)line * sideChipLines);
    std::vector<int> widths;
    for (auto& c : trackChips)
        widths.push_back(c->idealWidth(chipHeight));
    const auto chipsHeight = std::min(tagchips::flowHeight(widths, inner.getWidth(), chipHeight, gap),
                                      std::max(0, inner.getHeight() - juce::roundToInt((float)line * sideReserveLines)));
    sideChips = inner.removeFromTop(chipsHeight);
    const auto spots = tagchips::flow(widths, sideChips, chipHeight, gap);
    for (size_t i = 0; i < trackChips.size(); ++i)
    {
        trackChips[i]->setBounds(spots[i]);
        trackChips[i]->setVisible(!spots[i].isEmpty());
    }
    inner.removeFromTop(gap * 2);
    freeCaption = inner.removeFromTop(juce::roundToInt((float)line * headLines));
    freeField.setBounds(inner.removeFromTop(juce::roundToInt((float)line * fieldLines)));
    freeField.setFont(juce::FontOptions((float)line * freeTextLines));
    freeNote = inner.removeFromTop(juce::roundToInt((float)line * (noteLines + gapLines * 2)));
}

void TagsPage::paint(juce::Graphics& g)
{
    g.fillAll(palette::background);
    const auto corner = (float)line * cornerLines;
    const auto pad = juce::roundToInt((float)line * padLines);
    const auto head = juce::roundToInt((float)line * headLines);
    const auto dot = (float)line * dotLines;
    const auto tileBox = [&](juce::Rectangle<int> box) {
        g.setColour(palette::panel);
        g.fillRoundedRectangle(box.toFloat(), corner);
        g.setColour(palette::outline);
        g.drawRoundedRectangle(box.toFloat().reduced(0.5f), corner, 1.0f);
    };
    const juce::Font caption(juce::FontOptions((float)line * headTextLines, juce::Font::bold));
    const juce::Font note(juce::FontOptions((float)line * noteLines));

    tileBox(side);
    auto top = side.reduced(pad).withHeight(head);
    g.setFont(caption);
    g.setColour(palette::textDim);
    g.drawText("THIS TRACK", top, juce::Justification::centredLeft, true);
    auto count = countRow;
    const auto set = thisTrackTags().size();
    g.setFont(juce::FontOptions((float)line * bigCountLines, juce::Font::bold));
    g.setColour(palette::selected);
    g.drawText(track == nullptr ? juce::String("no track") : juce::String(set) + (set == 1 ? " tag" : " tags"),
               count.removeFromTop(juce::roundToInt((float)line * bigCountLines)), juce::Justification::centredLeft, true);
    g.setFont(note);
    g.setColour(palette::textDim);
    g.drawText(track == nullptr ? juce::String("load a track into this deck")
               : editable()     ? juce::String("tap a tag on the left to set or clear it")
                                : juce::String("read-only: this file's tags cannot be written"),
               count, juce::Justification::centredLeft, true);
    g.setFont(caption);
    g.drawText(juce::String(juce::CharPointer_UTF8("MY TAGS \xc2\xb7 FREE TEXT")), freeCaption,
               juce::Justification::bottomLeft, true);
    g.setFont(note);
    g.drawText(juce::String(juce::CharPointer_UTF8("comma separated, searchable \xc2\xb7 stays as it is")), freeNote,
               juce::Justification::centredLeft, true);
}

void TagsPage::paintTiles(juce::Graphics& g)
{
    const auto corner = (float)line * cornerLines;
    const auto pad = juce::roundToInt((float)line * padLines);
    const auto head = juce::roundToInt((float)line * headLines);
    const auto dot = (float)line * dotLines;
    const auto tileBox = [&](juce::Rectangle<int> box) {
        g.setColour(palette::panel);
        g.fillRoundedRectangle(box.toFloat(), corner);
        g.setColour(palette::outline);
        g.drawRoundedRectangle(box.toFloat().reduced(0.5f), corner, 1.0f);
    };
    const juce::Font caption(juce::FontOptions((float)line * headTextLines, juce::Font::bold));
    const juce::Font note(juce::FontOptions((float)line * noteLines));

    for (const auto& tile : tiles)
    {
        if (tile.bounds.isEmpty())
            continue;
        tileBox(tile.bounds);
        auto row = tile.bounds.reduced(pad, 0).withTrimmedTop(pad).withHeight(head);
        tagchips::paintGroupDot(g, row.removeFromLeft(juce::roundToInt(dot * 2.2f)).toFloat().withSizeKeepingCentre(dot, dot),
                                words.colourOf(tile.group));
        const auto& group = words.groups()[(size_t)tile.group];
        int count = 0;
        for (const auto& tag : group.tags)
            count += tags::hasTag(mine, tag) ? 1 : 0;
        g.setFont(note);
        g.setColour(palette::textDim);
        g.drawText(juce::String(count) + " set", row, juce::Justification::centredRight, false);
        g.setFont(caption);
        g.drawText(group.name.toUpperCase(), row, juce::Justification::centredLeft, true);
    }
    if (!addGroupTile.isEmpty())
    {
        tileBox(addGroupTile);
        g.setFont(note);
        g.setColour(palette::textDim);
        g.drawText("e.g. Energy, Language, Venue", addGroup->getBounds().translated(0, addGroup->getHeight()).withWidth(addGroupTile.getWidth() - 2 * pad),
                   juce::Justification::centredLeft, true);
    }

}
