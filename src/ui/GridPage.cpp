// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "GridPage.h"

#include "Palette.h"

#include <cmath>

using trackedit::Field;

namespace
{
// In the window's lines (the mockup's units at a 26 unit line).
constexpr float gapLines = 0.3f;
constexpr float padLines = 0.3f;
constexpr float captionLines = 0.75f;
constexpr float wholeLines = 4.6f;   // the whole track's box
constexpr float infoLines = 3.2f;    // the info box under the toolbar
constexpr float infoColumnLines = 9.0f;
constexpr float titleFontLines = 0.44f, valueFontLines = 0.62f;
constexpr float cornerLines = 0.2f;
constexpr float frameWidthLines = 0.08f; // the zoomed part's frame over the whole track

juce::String utf8(const char* text)
{
    return juce::String::fromUTF8(text);
}

int lines(int line, float count)
{
    return juce::roundToInt((float)line * count);
}

juce::FontOptions fontOf(int line, float count, bool bold = false)
{
    return juce::FontOptions((float)line * count, bold ? juce::Font::bold : juce::Font::plain);
}

double nowSeconds()
{
    return juce::Time::getMillisecondCounterHiRes() / 1000.0;
}
} // namespace

GridPage::GridPage()
{
    whole.onSeek = [this](double seconds) {
        if (onSeek)
            onSeek(seconds);
    };
    zoomed.onSeek = whole.onSeek;
    addAndMakeVisible(whole);
    addAndMakeVisible(zoomed);

    bpm.setJustification(juce::Justification::centred);
    bpm.setColour(juce::TextEditor::backgroundColourId, palette::background);
    bpm.setColour(juce::TextEditor::outlineColourId, palette::outline);
    bpm.setColour(juce::TextEditor::focusedOutlineColourId, palette::selected);
    bpm.setColour(juce::TextEditor::textColourId, palette::text);
    bpm.setSelectAllWhenFocused(true);
    bpm.setTooltip("The grid's tempo: type it and press Return");
    bpm.onReturnKey = [this] { typeBpm(bpm.getText()); };
    bpm.onEscapeKey = [this] { refresh(); };

    toolbar.addSection("BPM");
    toolbar.addControl(bpm, 1.3f);
    addKey(Action::bpmDown, utf8("\xe2\x97\x80 .01"), "The tempo 0.01 BPM slower");
    addKey(Action::bpmUp, utf8(".01 \xe2\x96\xb6"), "The tempo 0.01 BPM faster");
    addKey(Action::tap, "TAP", "Tap the beat: the tempo of your taps");
    addKey(Action::doubleBpm, utf8("\xc3\x97" "2"), "Double the tempo (the analysis found half time)");
    addKey(Action::halveBpm, utf8("\xc3\xb7" "2"), "Halve the tempo (the analysis found double time)");
    toolbar.addSection("SHIFT");
    addKey(Action::beatEarlier, utf8("\xe2\x97\x80 BEAT"), "The grid a beat earlier");
    addKey(Action::beatLater, utf8("BEAT \xe2\x96\xb6"), "The grid a beat later");
    addKey(Action::msEarlier, utf8("\xe2\x97\x80 10ms"), "The grid 10 ms earlier");
    addKey(Action::msLater, utf8("10ms \xe2\x96\xb6"), "The grid 10 ms later");
    toolbar.addSection("BAR 1");
    addKey(Action::setOne, "SET 1 HERE", "A bar's one at the playhead", 1.45f);
    addKey(Action::barEarlier, utf8("\xe2\x97\x80 BAR"), "Bar one a bar earlier (the bars are numbered from it)");
    addKey(Action::barLater, utf8("BAR \xe2\x96\xb6"), "Bar one a bar later");
    toolbar.addSection({});
    addKey(Action::undo, "UNDO", "Undo the last grid edit");
    addKey(Action::redo, "REDO", "Redo it");
    toolbar.addSection("TRACK");
    addKey(Action::save, "SAVE", "Writes the edits into the file (Ctrl+S); the audio is copied unchanged");
    addKey(Action::revert, "REVERT", "Back to the values the file holds");
    addAndMakeVisible(toolbar);
    showKeys();
}

void GridPage::addKey(Action action, const juce::String& text, const juce::String& tip, float widthInKeys)
{
    auto& key = toolbar.addKey(text, tip, widthInKeys);
    key.onClick = [this, action] { press(action); };
    keys[action] = &key;
}

juce::TextButton& GridPage::key(Action action)
{
    return *keys.at(action);
}

void GridPage::setLineHeight(int lineHeight)
{
    if (lineHeight == line || lineHeight <= 0)
        return;
    line = lineHeight;
    bpm.applyFontToAllText(fontOf(line, valueFontLines));
    resized();
}

void GridPage::setTrack(std::shared_ptr<const LoadedTrack> newTrack, TrackEdit* newEdit)
{
    track = std::move(newTrack);
    edit = newEdit;
    whole.setTrack(track);
    zoomed.setTrack(track);
    zoomed.setGrid(edit != nullptr ? &edit->grid() : nullptr);
    refresh();
}

void GridPage::refresh()
{
    bpm.setFont(fontOf(line, valueFontLines));
    bpm.setText(edit != nullptr ? edit->text(Field::bpm) : juce::String(), juce::dontSendNotification);
    bpm.setReadOnly(!editable());
    zoomed.gridChanged();
    showKeys();
    repaint();
}

void GridPage::setPlayheadSeconds(double seconds)
{
    if (seconds == playhead)
        return;
    playhead = seconds;
    whole.setPlayheadSeconds(seconds);
    zoomed.setPlayheadSeconds(seconds);
    repaint(wholeBox);
}

void GridPage::showKeys()
{
    const auto grid = editable() ? edit->grid().grid() : std::optional<a3t::Grid>();
    toolbar.setTitle(grid ? "Grid  " + utf8("\xc2\xb7") + "  " + juce::String(grid->bpm, 2) + " BPM"
                          : juce::String(track != nullptr ? "No grid" : ""));
    for (auto& [action, key] : keys)
    {
        auto enabled = editable();
        if (action == Action::undo)
            enabled = enabled && edit->grid().canUndo();
        else if (action == Action::redo)
            enabled = enabled && edit->grid().canRedo();
        else if (action == Action::revert)
            enabled = enabled && edit->dirty();
        else if (action != Action::save && action != Action::tap)
            enabled = enabled && grid.has_value();
        key->setEnabled(enabled);
    }
    TrackPageBar::setLit(key(Action::save), editable() && edit->dirty());
}

void GridPage::typeBpm(const juce::String& text)
{
    if (!editable())
        return;
    const auto before = edit->text(Field::bpm);
    if (const auto why = edit->setText(Field::bpm, text); why.isNotEmpty())
    {
        if (onStatus)
            onStatus("BPM not taken: " + why);
        return refresh();
    }
    if (edit->text(Field::bpm) != before)
        edited("Grid tempo " + edit->text(Field::bpm) + " BPM");
    else
        refresh();
}

void GridPage::commitTyping()
{
    if (editable() && bpm.getText() != edit->text(Field::bpm))
        typeBpm(bpm.getText());
}

void GridPage::tapAt(double seconds)
{
    if (!editable())
        return;
    const auto tempo = taps.tap(seconds);
    if (!tempo)
    {
        if (onStatus)
            onStatus("TAP: keep tapping on the beat");
        return;
    }
    const auto said = "TAP: " + juce::String(*tempo, 2) + " BPM";
    if (edit->grid().tapBpm(*tempo))
        edited(said);
    else if (onStatus)
        onStatus(edit->grid().why().isNotEmpty() ? "TAP: " + edit->grid().why() : said);
}

void GridPage::press(Action action)
{
    if (action == Action::save || action == Action::revert)
    {
        const auto& callback = action == Action::save ? onSave : onRevert;
        if (callback)
            callback();
        return;
    }
    if (!editable())
        return;
    if (action == Action::tap)
        return tapAt(nowSeconds());
    if (!apply(action))
    {
        if (onStatus && edit->grid().why().isNotEmpty())
            onStatus(edit->grid().why());
        return refresh();
    }
    juce::String said;
    switch (action)
    {
        case Action::beatEarlier: said = "Grid moved a beat earlier"; break;
        case Action::beatLater: said = "Grid moved a beat later"; break;
        case Action::msEarlier: said = "Grid moved 10 ms earlier"; break;
        case Action::msLater: said = "Grid moved 10 ms later"; break;
        case Action::setOne: said = "Bar one set at the playhead"; break;
        case Action::barEarlier: said = "Bar one a bar earlier"; break;
        case Action::barLater: said = "Bar one a bar later"; break;
        case Action::undo: said = "Grid edit undone"; break;
        case Action::redo: said = "Grid edit redone"; break;
        default: said = "Grid tempo " + edit->text(Field::bpm) + " BPM"; break;
    }
    edited(said);
}

bool GridPage::apply(Action action)
{
    auto& grid = edit->grid();
    switch (action)
    {
        case Action::bpmDown: return grid.nudgeBpm(-1);
        case Action::bpmUp: return grid.nudgeBpm(1);
        case Action::doubleBpm: return grid.scaleBpm(2.0);
        case Action::halveBpm: return grid.scaleBpm(0.5);
        case Action::beatEarlier: return grid.shiftBeats(-1);
        case Action::beatLater: return grid.shiftBeats(1);
        case Action::msEarlier: return grid.shiftSeconds(-beatgrid::nudgeSeconds);
        case Action::msLater: return grid.shiftSeconds(beatgrid::nudgeSeconds);
        case Action::setOne: return grid.setBarOneAt(playhead);
        case Action::barEarlier: return grid.shiftBars(-1);
        case Action::barLater: return grid.shiftBars(1);
        case Action::undo: return grid.undo();
        case Action::redo: return grid.redo();
        default: return false;
    }
}

void GridPage::edited(const juce::String& said)
{
    refresh();
    if (onStatus)
        onStatus(said);
    if (onGridEdited)
        onGridEdited();
}

juce::String GridPage::methodText() const
{
    const auto& grid = editable() ? edit->grid().grid() : std::optional<a3t::Grid>();
    if (!grid)
        return "-";
    const auto method = grid->method.value_or("not recorded");
    if (method == "manual")
        return "set by hand";
    if (method == "btrack")
        return "analysis (BTrack)";
    return method == "unknown" ? juce::String("analysis") : method;
}

juce::String GridPage::tempoText() const
{
    const auto& grid = editable() ? edit->grid().grid() : std::optional<a3t::Grid>();
    return grid ? juce::String(grid->bpm, 2) + " BPM, constant" : juce::String("-");
}

juce::String GridPage::firstBeatText() const
{
    const auto& grid = editable() ? edit->grid().grid() : std::optional<a3t::Grid>();
    return grid ? juce::String(grid->firstBeat, 3) + " s" : juce::String("-");
}

juce::String GridPage::stateText() const
{
    if (track == nullptr)
        return "-";
    if (!editable())
        return "read-only";
    const auto& grid = edit->grid().grid();
    if (!grid)
        return "no grid";
    juce::String state = grid->corrected ? "corrected by hand" : "as analysed";
    return edit->grid().dirty() ? state + ", not saved" : state;
}

juce::Rectangle<int> GridPage::zoomFrame() const
{
    if (whole.lengthSeconds() <= 0.0)
        return {};
    const auto from = whole.xForSeconds(zoomed.startSeconds());
    const auto to = whole.xForSeconds(zoomed.startSeconds() + zoomed.spanSeconds());
    return juce::Rectangle<float>(from, 0.0f, std::max(1.0f, to - from), (float)whole.getHeight())
        .translated((float)whole.getX(), (float)whole.getY())
        .toNearestInt();
}

void GridPage::resized()
{
    auto area = getLocalBounds();
    const auto gap = lines(line, gapLines);
    infoBox = area.removeFromBottom(lines(line, infoLines));
    area.removeFromBottom(gap);
    toolbar.setBounds(area.removeFromBottom(TrackPageBar::heightFor(line)));
    area.removeFromBottom(gap);
    wholeBox = area.removeFromTop(lines(line, wholeLines));
    area.removeFromTop(gap);
    whole.setBounds(wholeBox.reduced(lines(line, padLines)).withTrimmedTop(lines(line, captionLines)));
    zoomed.setBounds(area);
}

void GridPage::paint(juce::Graphics& g)
{
    const auto corner = (float)line * cornerLines;
    for (const auto& box : {wholeBox, infoBox})
    {
        g.setColour(palette::panel);
        g.fillRoundedRectangle(box.toFloat(), corner);
        g.setColour(palette::outline);
        g.drawRoundedRectangle(box.toFloat().reduced(0.5f), corner, 1.0f);
    }
    g.setColour(palette::textDim);
    g.setFont(fontOf(line, titleFontLines, true));
    g.drawText("WHOLE TRACK", wholeBox.reduced(lines(line, padLines)).removeFromTop(lines(line, captionLines)),
               juce::Justification::centredLeft, true);

    auto info = infoBox.reduced(lines(line, padLines * 2.0f), lines(line, padLines));
    const std::pair<const char*, juce::String> values[] = {
        {"METHOD", methodText()}, {"TEMPO", tempoText()}, {"FIRST BEAT", firstBeatText()}, {"STATE", stateText()}};
    for (const auto& [name, value] : values)
    {
        auto column = info.removeFromLeft(lines(line, infoColumnLines));
        column = column.withSizeKeepingCentre(column.getWidth(), lines(line, captionLines + valueFontLines * 1.6f));
        g.setColour(palette::textDim);
        g.setFont(fontOf(line, titleFontLines, true));
        g.drawText(name, column.removeFromTop(lines(line, captionLines)), juce::Justification::centredLeft, true);
        const auto corrected = juce::String(name) == "STATE" && value.startsWith("corrected");
        g.setColour(corrected ? palette::section : palette::text);
        g.setFont(fontOf(line, valueFontLines, true));
        g.drawText(value, column, juce::Justification::centredLeft, true);
    }
}

void GridPage::paintOverChildren(juce::Graphics& g)
{
    const auto frame = zoomFrame();
    if (frame.isEmpty())
        return;
    g.setColour(palette::selected);
    g.drawRoundedRectangle(frame.toFloat(), (float)line * cornerLines, std::max(1.0f, (float)line * frameWidthLines));
}
