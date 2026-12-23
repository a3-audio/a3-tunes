// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "StemPage.h"

#include "LookupTake.h"

#include "ListRow.h"
#include "Palette.h"
#include "StripModel.h"

#include <algorithm>
#include <cmath>

using trackedit::Field;

namespace
{
// In the window's lines (the mockup's units at a 26 unit line).
constexpr float gapLines = 0.3f;          // between the columns and over the toolbar
constexpr float padLines = 0.4f;          // inside a column's box
constexpr float captionLines = 0.75f;     // a column's title
constexpr float stemRowLines = 5.45f;
constexpr float colourEdgeLines = 0.23f;  // the stem's colour along a row's left edge
constexpr float rowHeadLines = 0.95f;     // number, label and audio line over the waveform
constexpr float fieldLines = 1.3f, fieldGapLines = 0.3f, captionWidthLines = 3.85f, fieldColumnGapLines = 0.7f;
constexpr float groupHeadLines = 1.2f;
constexpr float tagRowLines = 1.3f, tagNameLines = 7.3f;
// Font heights, in lines.
constexpr float titleFontLines = 0.44f, fieldFontLines = 0.55f, stemFontLines = 0.62f, smallFontLines = 0.42f,
                tagFontLines = 0.5f;
// Shares: the stems' column and the track's of the width the gaps leave; the tags take the rest.
constexpr float stemColumnShare = 0.326f, trackColumnShare = 0.338f;
constexpr float peakHeightShare = 0.9f; // of half a waveform's height
constexpr float cornerLines = 0.2f;

const char* const noLabel = "no label";

// COLOUR's choices: the palette's colours with a name each.
struct ColourChoice
{
    const char* name;
    juce::Colour colour;
};

std::vector<ColourChoice> colourChoices()
{
    return {{"Amber", palette::stem(0)},     {"Teal", palette::stem(1)},   {"Rose", palette::stem(2)},
            {"Lavender", palette::stem(3)},  {"Orange", palette::selected}, {"Blue", palette::deckB},
            {"Green", palette::section},     {"Red", palette::rec}};
}

juce::FontOptions fontOf(int line, float lines, bool bold = false)
{
    return juce::FontOptions((float)line * lines, bold ? juce::Font::bold : juce::Font::plain);
}

int lines(int line, float count)
{
    return juce::roundToInt((float)line * count);
}

juce::String audioLine(const LoadedTrack& track)
{
    // The writer stores every stem as FLAC at the file's rate; the bit depth is not kept per stem.
    const auto rate = track.open.layout.sampleRate;
    return rate > 0 ? "FLAC " + juce::String((double)rate / 1000.0, 1) + " kHz" : juce::String("FLAC");
}
} // namespace

StemPage::StemPage()
    : hoveredStem(*this, [this](juce::Point<int> at) { return rowHolding(rows, at); },
                  [this](int stem) { repaint(rows[(size_t)stem]); })
{
    for (int stem = 0; stem < a3t::numStems; ++stem)
    {
        auto& label = labels[(size_t)stem];
        label.setEditable(false, true, false); // a double click, or RENAME
        label.setJustificationType(juce::Justification::centredLeft);
        label.setColour(juce::Label::textWhenEditingColourId, palette::text);
        label.setColour(juce::TextEditor::backgroundColourId, palette::background);
        label.setColour(juce::TextEditor::highlightColourId, palette::outline);
        label.onTextChange = [this, stem] { renameStem(stem, labels[(size_t)stem].getText()); };
        label.addMouseListener(this, false);
        addAndMakeVisible(label);
    }
    for (const auto& info : trackedit::fields())
    {
        Cell cell{info.field, {}, std::make_unique<juce::TextEditor>(info.name)};
        auto& editor = *cell.editor;
        editor.setColour(juce::TextEditor::backgroundColourId, palette::background);
        editor.setColour(juce::TextEditor::outlineColourId, palette::outline);
        editor.setColour(juce::TextEditor::focusedOutlineColourId, palette::selected);
        editor.setColour(juce::TextEditor::textColourId, palette::text);
        editor.setColour(juce::TextEditor::highlightColourId, palette::outline);
        editor.setSelectAllWhenFocused(true);
        editor.setJustification(juce::Justification::centredLeft);
        addAndMakeVisible(editor);
        cells.push_back(std::move(cell));
    }
    for (auto& cell : cells)
    {
        auto* c = &cell;
        c->editor->onReturnKey = [this, c] { commit(*c); };
        c->editor->onFocusLost = [this, c] { commit(*c); };
        c->editor->onEscapeKey = [this] { showValues(); };
    }
    tags.setModel(this);
    tags.setColour(juce::ListBox::backgroundColourId, palette::well);
    addAndMakeVisible(tags);

    toolbar.addSection("STEM");
    rename = &toolbar.addKey("RENAME", "The selected stem's label: type it in its row");
    colour = &toolbar.addKey("COLOUR", "The selected stem's colour");
    toolbar.addSection("TRACK");
    save = &toolbar.addKey("SAVE", "Writes the edits into the file (Ctrl+S); the audio is copied unchanged");
    revert = &toolbar.addKey("REVERT", "Back to the values the file holds");
    lookUp = &toolbar.addKey("LOOK UP", "Asks MusicBrainz and Discogs for genre, label, album and year; only empty fields are filled");
    toolbar.addSection("SET");
    newSet = &toolbar.addKey("NEW a3mkv", "A new set from four finished stem files (and the mix, if you have it)", 1.4f);
    newSet->onClick = [this] { newSetPanel.open(); };
    rename->onClick = [this] { startRename(); };
    colour->onClick = [this] { chooseColour(); };
    lookUp->onClick = [this] { startLookup(); };
    save->onClick = [this] {
        if (onSave)
            onSave();
    };
    revert->onClick = [this] {
        if (onRevert)
            onRevert();
    };
    addAndMakeVisible(toolbar);
    addChildComponent(newSetPanel);
    showValues();
}

StemPage::~StemPage()
{
    tags.setModel(nullptr);
}

void StemPage::setLineHeight(int lineHeight)
{
    if (lineHeight == line || lineHeight <= 0)
        return;
    line = lineHeight;
    tags.setRowHeight(lines(line, tagRowLines));
    newSetPanel.setLineHeight(line);
    resized();
}

void StemPage::setTrack(std::shared_ptr<const LoadedTrack> newTrack, TrackEdit* newEdit)
{
    track = std::move(newTrack);
    edit = newEdit;
    showValues();
    tags.updateContent();
    tags.setVisible(tagRows() > 0); // else the box says why it is empty
    repaint();
}

void StemPage::refresh()
{
    showValues();
}

void StemPage::showValues()
{
    for (auto& cell : cells)
    {
        cell.editor->setFont(fontOf(line, fieldFontLines));
        cell.editor->setText(edit != nullptr ? edit->text(cell.field) : juce::String(), juce::dontSendNotification);
        cell.editor->setReadOnly(!editable());
    }
    for (int stem = 0; stem < a3t::numStems; ++stem)
    {
        auto& label = labels[(size_t)stem];
        const auto text = edit != nullptr ? edit->stemLabel(stem) : juce::String();
        label.setText(text.isNotEmpty() ? text : juce::String(noLabel), juce::dontSendNotification);
        label.setFont(fontOf(line, stemFontLines, true));
        label.setEditable(false, editable(), false);
    }
    showLabelInks();
    showKeys();
    repaint();
}

void StemPage::showLabelInks()
{
    for (int stem = 0; stem < a3t::numStems; ++stem)
    {
        const auto named = edit != nullptr && edit->stemLabel(stem).isNotEmpty();
        labels[(size_t)stem].setColour(juce::Label::textColourId,
                                       named ? stemColour(stem) : listrow::faceOf(stem == selected).sideInk);
    }
}

void StemPage::showKeys()
{
    const auto has = track != nullptr && selected < track->stemCount();
    auto title = "Stem " + juce::String(selected + 1);
    if (edit != nullptr && edit->stemLabel(selected).isNotEmpty())
        title << "  " << juce::String::fromUTF8("\xc2\xb7") << "  " << edit->stemLabel(selected);
    toolbar.setTitle(track != nullptr ? title : juce::String());
    rename->setEnabled(editable() && has);
    colour->setEnabled(editable() && has);
    save->setEnabled(editable());
    lookUp->setEnabled(editable() && !lookingUp);
    revert->setEnabled(editable() && edit->dirty());
    TrackPageBar::setLit(*save, editable() && edit->dirty());
}

juce::Colour StemPage::stemColour(int stem) const
{
    if (edit != nullptr)
        if (const auto own = trackedit::colourOf(edit->stemColour(stem)))
            return juce::Colour(*own);
    return palette::stem(stem);
}

void StemPage::selectStem(int stem)
{
    if (stem < 0 || stem >= a3t::numStems || stem == selected)
        return;
    selected = stem;
    showLabelInks();
    showKeys();
    repaint();
}

void StemPage::startRename()
{
    if (!editable() || track == nullptr || selected >= track->stemCount())
        return;
    auto& label = labels[(size_t)selected];
    if (edit->stemLabel(selected).isEmpty())
        label.setText({}, juce::dontSendNotification);
    label.showEditor();
}

void StemPage::renameStem(int stem, const juce::String& text)
{
    if (!editable() || text == noLabel)
        return showValues();
    edit->setStemLabel(stem, text);
    showValues();
    if (onEdited)
        onEdited();
}

void StemPage::colourStem(int stem, const juce::String& hex)
{
    if (!editable())
        return;
    edit->setStemColour(stem, hex);
    showValues();
    if (onEdited)
        onEdited();
}

void StemPage::startLookup()
{
    if (!editable() || lookingUp)
        return;
    commitTyping();
    const auto identity = lookuptake::identityOf(*edit);
    if (identity.artist.empty() || identity.title.empty())
    {
        if (onStatus)
            onStatus("Type artist and title first");
        return;
    }
    if (!onLookup)
        return;
    lookingUp = true;
    showKeys();
    if (onStatus)
        onStatus("Looking up...");
    juce::Component::SafePointer<StemPage> self(this);
    onLookup(identity, [self](enrichment::LookupResult result) {
        if (self == nullptr)
            return;
        self->setLookupResult(result);
        if (!self->candidates.empty())
            self->showCandidateMenu();
    });
}

void StemPage::setLookupResult(const enrichment::LookupResult& result)
{
    lookingUp = false;
    candidates = result.candidates;
    showKeys();
    if (!onStatus)
        return;
    if (candidates.empty())
        onStatus(result.error.empty() ? juce::String("Nothing found") : juce::String(result.error));
    else
        onStatus(juce::String((int)candidates.size()) + " matches, pick one to fill the empty fields"
                 + (result.error.empty() ? juce::String() : juce::String(" (") + result.error + ")"));
}

void StemPage::showCandidateMenu()
{
    juce::PopupMenu menu;
    for (size_t i = 0; i < candidates.size(); ++i)
        menu.addItem((int)i + 1, lookuptake::labelOf(candidates[i]));
    juce::Component::SafePointer<StemPage> self(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(lookUp), [self](int chosen) {
        if (self != nullptr && chosen > 0)
            self->takeCandidate((size_t)chosen - 1);
    });
}

void StemPage::takeCandidate(size_t index)
{
    if (!editable() || index >= candidates.size())
        return;
    const auto& candidate = candidates[index];
    const auto taken = lookuptake::take(*edit, candidate.fields);
    showValues();
    if (!taken.fields.empty() && onEdited)
        onEdited();
    if (onStatus)
        onStatus(lookuptake::statusOf(taken, candidate.source));
}

void StemPage::chooseColour()
{
    if (!editable())
        return;
    juce::PopupMenu menu;
    const auto choices = colourChoices();
    for (size_t i = 0; i < choices.size(); ++i)
        menu.addColouredItem((int)i + 1, choices[i].name, choices[i].colour);
    menu.addSeparator();
    menu.addItem((int)choices.size() + 1, "Default (the stem's own)");
    const auto stem = selected;
    juce::Component::SafePointer<StemPage> self(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(colour), [self, stem, choices](int chosen) {
        if (self == nullptr || chosen <= 0)
            return;
        const auto index = (size_t)chosen - 1;
        self->colourStem(stem, index < choices.size() ? trackedit::hexOf(choices[index].colour.getARGB()) : juce::String());
    });
}

juce::TextEditor& StemPage::field(Field field)
{
    for (auto& cell : cells)
        if (cell.field == field)
            return *cell.editor;
    return *cells.front().editor;
}

void StemPage::typeInto(Field f, const juce::String& text)
{
    for (auto& cell : cells)
        if (cell.field == f)
        {
            cell.editor->setText(text, juce::dontSendNotification);
            commit(cell);
        }
}

void StemPage::commit(Cell& cell)
{
    if (!editable())
        return;
    const auto typed = cell.editor->getText();
    if (typed == edit->text(cell.field))
        return;
    const auto why = edit->setText(cell.field, typed);
    if (why.isNotEmpty() && onStatus)
        onStatus(juce::String(trackedit::info(cell.field).name) + " not taken: " + why);
    showValues();
    if (why.isEmpty() && onEdited)
        onEdited();
}

void StemPage::commitTyping()
{
    for (auto& cell : cells)
        commit(cell);
}

int StemPage::tagRows() const
{
    return track != nullptr ? (int)track->open.data.track.tags.size() : 0;
}

int StemPage::getNumRows()
{
    return tagRows();
}

void StemPage::paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selectedRow)
{
    if (track == nullptr || row < 0 || row >= tagRows())
        return;
    const auto& tag = track->open.data.track.tags[(size_t)row];
    const auto face = listrow::faceOf(selectedRow, hoveredTag.isOn(row), true, row % 2 == 1);
    g.fillAll(face.ground);
    auto area = juce::Rectangle<int>(0, 0, width, height).reduced(lines(line, padLines * 0.6f), 0);
    g.setFont(fontOf(line, tagFontLines));
    g.setColour(face.sideInk);
    g.drawText(tag.name, area.removeFromLeft(std::min(area.getWidth() / 2, lines(line, tagNameLines))),
               juce::Justification::centredLeft, true);
    area.removeFromLeft(lines(line, padLines));
    g.setColour(face.ink);
    g.drawText(tag.value.replaceCharacters("\r\n\t", "   "), area, juce::Justification::centredLeft, true);
}

juce::Rectangle<int> StemPage::stemRowArea(int stem) const
{
    return stem >= 0 && stem < a3t::numStems ? rows[(size_t)stem] : juce::Rectangle<int>();
}

juce::Label& StemPage::stemLabel(int stem)
{
    return labels[(size_t)std::clamp(stem, 0, a3t::numStems - 1)];
}

void StemPage::mouseDown(const juce::MouseEvent& e)
{
    const auto at = e.getEventRelativeTo(this).getPosition();
    for (int stem = 0; stem < a3t::numStems; ++stem)
        if (rows[(size_t)stem].contains(at))
            selectStem(stem);
}

void StemPage::resized()
{
    auto area = getLocalBounds();
    toolbar.setBounds(area.removeFromBottom(TrackPageBar::heightFor(line)));
    const auto gap = lines(line, gapLines);
    area.removeFromBottom(gap);
    const auto columns = area.getWidth() - 2 * gap;
    stemBox = area.removeFromLeft(juce::roundToInt((float)columns * stemColumnShare));
    area.removeFromLeft(gap);
    trackBox = area.removeFromLeft(juce::roundToInt((float)columns * trackColumnShare));
    area.removeFromLeft(gap);
    tagBox = area;
    layoutStems(stemBox);
    layoutFields(trackBox);
    tags.setBounds(tagBox.reduced(lines(line, padLines)).withTrimmedTop(lines(line, captionLines + padLines * 0.5f)));
    newSetPanel.setBounds(getLocalBounds());
}

void StemPage::layoutStems(juce::Rectangle<int> column)
{
    auto inside = column.reduced(lines(line, padLines)).withTrimmedTop(lines(line, captionLines + padLines * 0.5f));
    const auto height = std::max(0, std::min(lines(line, stemRowLines), inside.getHeight() / a3t::numStems));
    for (int stem = 0; stem < a3t::numStems; ++stem)
    {
        rows[(size_t)stem] = inside.removeFromTop(height);
        auto head = rows[(size_t)stem].withTrimmedLeft(lines(line, colourEdgeLines + padLines))
                        .removeFromTop(lines(line, rowHeadLines));
        head.removeFromLeft(lines(line, stemFontLines * 1.6f)); // the number
        labels[(size_t)stem].setBounds(head.removeFromLeft(head.getWidth() / 2));
    }
}

void StemPage::layoutFields(juce::Rectangle<int> column)
{
    auto inside = column.reduced(lines(line, padLines)).withTrimmedTop(lines(line, captionLines));
    const auto columnGap = lines(line, fieldColumnGapLines);
    const auto half = (inside.getWidth() - columnGap) / 2;
    // The rows: a wide field takes one, two narrow ones share one; a group's head takes its own.
    int rowsNeeded = 0, heads = 0;
    {
        int inRow = 0;
        auto group = trackedit::Group::main;
        for (const auto& info : trackedit::fields())
        {
            if (info.group != group)
            {
                group = info.group;
                ++heads;
                rowsNeeded += inRow > 0;
                inRow = 0;
            }
            if (info.wide)
            {
                rowsNeeded += 1 + (inRow > 0);
                inRow = 0;
            }
            else if (++inRow == 2)
            {
                ++rowsNeeded;
                inRow = 0;
            }
        }
        rowsNeeded += inRow > 0;
    }
    const auto rowGap = lines(line, fieldGapLines);
    const auto headHeight = lines(line, groupHeadLines);
    const auto room = inside.getHeight() - heads * headHeight - rowsNeeded * rowGap;
    const auto rowHeight = std::max(0, std::min(lines(line, fieldLines), room / std::max(1, rowsNeeded)));

    groupHeads.clear();
    auto group = trackedit::Group::main;
    int column2 = 0; // 0: the next narrow field starts a row
    juce::Rectangle<int> row;
    const auto place = [&](Cell& cell, juce::Rectangle<int> area) {
        cell.caption = area.removeFromLeft(std::min(area.getWidth() / 2, lines(line, captionWidthLines)));
        cell.editor->setBounds(area);
    };
    for (auto& cell : cells)
    {
        const auto& info = trackedit::info(cell.field);
        if (info.group != group)
        {
            group = info.group;
            column2 = 0;
            inside.removeFromTop(rowGap);
            groupHeads.push_back(inside.removeFromTop(headHeight));
        }
        if (info.wide || column2 == 0)
        {
            inside.removeFromTop(rowGap);
            row = inside.removeFromTop(rowHeight);
        }
        if (info.wide)
        {
            place(cell, row);
            column2 = 0;
            continue;
        }
        place(cell, column2 == 0 ? row.withWidth(half) : row.withTrimmedLeft(half + columnGap));
        column2 = 1 - column2;
    }
}

void StemPage::paintColumn(juce::Graphics& g, juce::Rectangle<int> box, const juce::String& title) const
{
    const auto corner = (float)line * cornerLines;
    g.setColour(palette::panel);
    g.fillRoundedRectangle(box.toFloat(), corner);
    g.setColour(palette::outline);
    g.drawRoundedRectangle(box.toFloat().reduced(0.5f), corner, 1.0f);
    g.setColour(palette::textDim);
    g.setFont(fontOf(line, titleFontLines, true));
    g.drawText(title, box.reduced(lines(line, padLines)).removeFromTop(lines(line, captionLines)),
               juce::Justification::centredLeft, true);
}

void StemPage::paintStemRow(juce::Graphics& g, int stem) const
{
    const auto area = rows[(size_t)stem];
    if (area.isEmpty())
        return;
    const auto colourOfStem = stemColour(stem);
    const auto has = track != nullptr && stem < track->stemCount();
    const auto face = listrow::faceOf(has && stem == selected, hoveredStem.isOn(stem), has);
    g.setColour(face.ground);
    g.fillRect(area);
    g.setColour(has ? colourOfStem : palette::outline);
    g.fillRect(area.withWidth(lines(line, colourEdgeLines)));

    auto inside = area.withTrimmedLeft(lines(line, colourEdgeLines + padLines)).withTrimmedRight(lines(line, padLines));
    auto head = inside.removeFromTop(lines(line, rowHeadLines));
    g.setFont(fontOf(line, stemFontLines, true));
    g.setColour(has ? colourOfStem : face.ink);
    g.drawText(juce::String(stem + 1), head.removeFromLeft(lines(line, stemFontLines * 1.6f)),
               juce::Justification::centredLeft, false);
    g.setFont(fontOf(line, smallFontLines));
    g.setColour(has ? face.sideInk : face.ink);
    g.drawText(has ? audioLine(*track) : juce::String("no stem"), head, juce::Justification::centredRight, true);

    const auto wave = inside.reduced(0, lines(line, padLines * 0.5f));
    if (!has)
        return;
    if (!track->waveform || track->waveform->tracks <= stem + 1 || track->waveform->columnsPerSecond <= 0)
    {
        g.drawText("no waveform", wave, juce::Justification::centred, false);
        return;
    }
    const auto& waveform = *track->waveform;
    const auto columns = (double)waveform.columns();
    const auto centre = (float)wave.getCentreY();
    const auto scale = (float)wave.getHeight() * 0.5f * peakHeightShare / 127.0f;
    g.setColour(colourOfStem);
    for (int x = 0; x < wave.getWidth(); ++x)
    {
        const auto first = (long long)std::floor(columns * x / wave.getWidth());
        const auto end = std::max(first + 1, (long long)std::floor(columns * (x + 1) / wave.getWidth()));
        const auto [low, high] = peakRange(waveform, stem + 1, first, end);
        g.fillRect(peakColumnRect((float)(wave.getX() + x), centre, scale, low, high));
    }
}

void StemPage::paint(juce::Graphics& g)
{
    paintColumn(g, stemBox, "STEMS OF THIS FILE");
    paintColumn(g, trackBox, editable() ? juce::String("TRACK") : juce::String("TRACK (read-only)"));
    paintColumn(g, tagBox, "ORIGINAL TAGS (the source file's, verbatim, read-only)");
    for (int stem = 0; stem < a3t::numStems; ++stem)
        paintStemRow(g, stem);

    g.setFont(fontOf(line, smallFontLines));
    for (const auto& cell : cells)
    {
        g.setColour(palette::textDim);
        g.drawText(trackedit::info(cell.field).name, cell.caption, juce::Justification::centredLeft, true);
    }
    const trackedit::Group groups[] = {trackedit::Group::credits, trackedit::Group::dj};
    for (size_t i = 0; i < groupHeads.size() && i < std::size(groups); ++i)
    {
        const auto head = groupHeads[i];
        g.setColour(palette::outline);
        g.fillRect(head.withHeight(1));
        g.setColour(palette::textDim);
        g.setFont(fontOf(line, titleFontLines, true));
        g.drawText(trackedit::groupName(groups[i]), head, juce::Justification::centredLeft, false);
    }
    if (tagRows() == 0)
    {
        g.setColour(palette::textDim);
        g.setFont(fontOf(line, smallFontLines));
        g.drawText(track != nullptr ? "The file records no tags of its original" : "No track", tags.getBounds(),
                   juce::Justification::centredTop, true);
    }
}
