// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "CuePage.h"

#include "DeckHeader.h"
#include "LoopBand.h"
#include "Palette.h"

#include <algorithm>
#include <cmath>

namespace
{
// In the window's lines (the mockup's units at a 26 unit line).
constexpr float gapLines = 0.3f;
constexpr float padLines = 0.35f;
constexpr float captionLines = 0.8f;
constexpr float rowLines = 1.9f;          // a pad's row in the list
constexpr float rowGapLines = 0.2f;
constexpr float columnGapLines = 0.9f;
constexpr float detailLines = 3.0f;       // the detail box
constexpr float letterLines = 1.4f;       // a row's letter box
constexpr float timeLines = 3.2f, barLines = 3.4f, kindLines = 4.2f;
constexpr float nameLines = 9.0f;         // the detail box's name field
constexpr float swatchLines = 1.05f;
constexpr float typeKeyLines = 2.6f;
constexpr float valueLines = 3.6f;
constexpr float colourLabelLines = 3.6f; // COLOUR before the swatches
constexpr float titleFontLines = 0.44f, valueFontLines = 0.6f;
constexpr float cornerLines = 0.2f;
constexpr float flagLines = 0.85f;        // a flag's label height
constexpr float flagLineWidthLines = 0.08f;
constexpr float handleWidthLines = 0.45f, handleHeightLines = 1.5f;
constexpr float grabLines = 0.5f;         // how near a press must be to a handle or a flag line
constexpr double barBeats = 4.0;
constexpr double minStepBeats = 0.25, maxStepBeats = 128.0;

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

const juce::String dash = juce::String::fromUTF8("\xe2\x80\x93");

void styleField(juce::TextEditor& field)
{
    field.setColour(juce::TextEditor::backgroundColourId, palette::panel);
    field.setColour(juce::TextEditor::outlineColourId, palette::outline);
    field.setColour(juce::TextEditor::focusedOutlineColourId, palette::selected);
    field.setColour(juce::TextEditor::textColourId, palette::text);
    field.setJustification(juce::Justification::centredLeft);
    field.setTextToShowWhenEmpty(dash, palette::textDim);
    field.setSelectAllWhenFocused(true);
}

void fillBox(juce::Graphics& g, juce::Rectangle<int> box, float corner, juce::Colour ground)
{
    g.setColour(ground);
    g.fillRoundedRectangle(box.toFloat(), corner);
    g.setColour(palette::outline);
    g.drawRoundedRectangle(box.toFloat().reduced(0.5f), corner, 1.0f);
}
} // namespace

CuePage::CuePage()
{
    zoomed.setInterceptsMouseClicks(false, false); // the page takes the presses: handles, flags, seeks
    addAndMakeVisible(zoomed);

    toolbar.addSection("CUE");
    addKey(Action::setAtPlayhead, "SET AT PLAYHEAD", "The selected pad's cue at the playhead (on the beat with QUANTIZE)",
           1.9f);
    addKey(Action::barEarlier, utf8("\xe2\x97\x80 BAR"), "The cue a bar earlier (its loop with it)");
    addKey(Action::barLater, utf8("BAR \xe2\x96\xb6"), "The cue a bar later");
    addKey(Action::beatEarlier, utf8("\xe2\x97\x80 BEAT"), "The cue a beat earlier");
    addKey(Action::beatLater, utf8("BEAT \xe2\x96\xb6"), "The cue a beat later");
    toolbar.addSection("LOOP");
    addKey(Action::loopIn, "IN", "The loop's start at the playhead; the cue sits there");
    addKey(Action::loopOut, "OUT", "The loop's end at the playhead (a plain cue becomes a loop from it)");
    addKey(Action::shorter, utf8("\xe2\x97\x80"), "A shorter loop length (halved)", 0.6f);
    stepper = &toolbar.addKey({}, "The length MAKE LOOP gives, and the selected loop's", 1.2f);
    stepper->setEnabled(false);
    addKey(Action::longer, utf8("\xe2\x96\xb6"), "A longer loop length (doubled)", 0.6f);
    addKey(Action::doubleLoop, utf8("\xc3\x97" "2"), "The selected loop twice as long", 0.7f);
    addKey(Action::halveLoop, utf8("\xc3\xb7" "2"), "The selected loop half as long", 0.7f);
    addKey(Action::makeLoop, "MAKE LOOP", "The selected cue becomes a loop of the length shown (none set: at the playhead)",
           1.45f);
    toolbar.addSection({});
    addKey(Action::deleteCue, "DELETE", "The selected pad's cue and its loop go");
    addKey(Action::undo, "UNDO", "Undo the last cue edit");
    addKey(Action::redo, "REDO", "Redo it");
    toolbar.addSection("TRACK");
    addKey(Action::save, "SAVE", "Writes the edits into the file (Ctrl+S); the audio is copied unchanged");
    addAndMakeVisible(toolbar);

    for (int pad = 0; pad < HotCues::pads; ++pad)
    {
        auto field = std::make_unique<juce::TextEditor>(HotCues::letter(pad) + " name");
        styleField(*field);
        field->setTooltip("Pad " + HotCues::letter(pad) + "'s name: type it and press Return");
        field->onReturnKey = [this, pad] { typeName(pad, names[(size_t)pad]->getText()); };
        field->onFocusLost = field->onReturnKey;
        field->onEscapeKey = [this] { showFields(); };
        addAndMakeVisible(*field);
        names[(size_t)pad] = std::move(field);
    }
    styleField(detailNameField);
    detailNameField.setColour(juce::TextEditor::backgroundColourId, palette::background);
    detailNameField.setTooltip("The selected pad's name: type it and press Return");
    detailNameField.onReturnKey = [this] { typeName(selectedPad, detailNameField.getText()); };
    detailNameField.onFocusLost = detailNameField.onReturnKey;
    detailNameField.onEscapeKey = [this] { showFields(); };
    addAndMakeVisible(detailNameField);

    for (auto* key : {&typeCueKey, &typeLoopKey})
    {
        key->setColour(juce::TextButton::buttonOnColourId, palette::deckB);
        key->setColour(juce::TextButton::textColourOnId, palette::background);
        key->setWantsKeyboardFocus(false);
        addAndMakeVisible(key);
    }
    typeCueKey.setTooltip("A plain cue: a press jumps there and plays");
    typeLoopKey.setTooltip("A loop: a press jumps to its start and loops (the length shown)");
    typeCueKey.onClick = [this] { press(Action::typeCue); };
    typeLoopKey.onClick = [this] {
        if (editable() && !loops->hasLoop(selectedPad))
            press(Action::makeLoop);
    };
    showKeys();
}

CuePage::~CuePage() = default;

void CuePage::addKey(Action action, const juce::String& text, const juce::String& tip, float widthInKeys)
{
    auto& key = toolbar.addKey(text, tip, widthInKeys);
    key.onClick = [this, action] { press(action); };
    keys[action] = &key;
}

juce::TextButton& CuePage::key(Action action)
{
    return *keys.at(action);
}

void CuePage::setLineHeight(int lineHeight)
{
    if (lineHeight == line || lineHeight <= 0)
        return;
    line = lineHeight;
    resized();
}

void CuePage::setTrack(std::shared_ptr<const LoadedTrack> newTrack, TrackEdit* newEdit, HotCues* newCues,
                       LoopModel* newLoops)
{
    if (newTrack != track || newCues != cues)
    {
        undoStack.clear();
        redoStack.clear();
        drag.reset();
    }
    track = std::move(newTrack);
    edit = newEdit;
    cues = newCues;
    loops = newLoops;
    zoomed.setTrack(track);
    zoomed.setGrid(edit != nullptr ? &edit->grid() : nullptr);
    refresh();
}

void CuePage::refresh()
{
    zoomed.gridChanged();
    showFields();
    showKeys();
    repaint();
}

void CuePage::setPlayheadSeconds(double seconds)
{
    if (seconds == playhead)
        return;
    playhead = seconds;
    zoomed.setPlayheadSeconds(seconds);
    repaint(zoomed.getBounds());
}

void CuePage::setQuantize(bool on)
{
    quantize = on;
}

void CuePage::select(int pad)
{
    if (pad < 0 || pad >= HotCues::pads || pad == selectedPad)
        return;
    commitTyping();
    selectedPad = pad;
    if (editable() && loops->hasLoop(pad) && grid())
        if (const auto beats = loops->lengthBeats(pad, *grid()))
            stepBeats = *beats;
    refresh();
}

std::optional<hotcues::Grid> CuePage::grid() const
{
    if (edit == nullptr || !edit->grid().grid() || edit->grid().grid()->bpm <= 0.0)
        return std::nullopt;
    return hotcues::Grid{edit->grid().grid()->bpm, edit->grid().grid()->firstBeat};
}

double CuePage::beatSeconds() const
{
    const auto g = grid();
    return g ? 60.0 / g->bpm : 0.0;
}

double CuePage::lengthSeconds() const
{
    if (track == nullptr || track->open.layout.sampleRate <= 0)
        return 0.0;
    return (double)track->open.layout.lengthFrames / (double)track->open.layout.sampleRate;
}

double CuePage::snapped(double seconds) const
{
    const auto g = grid();
    return hotcues::cueTime(seconds, g.value_or(hotcues::Grid{}), quantize);
}

// The cue at `seconds`, its loop with it (its length kept, held inside the track).
bool CuePage::moveCue(int pad, double seconds)
{
    const auto length = lengthSeconds();
    const auto range = loops->rangeOf(pad);
    cues->put(pad, seconds, length);
    if (!range)
        return true;
    const auto in = cues->timeOf(pad);
    return loops->setLoop(pad, {in, in + range->length()}, length);
}

bool CuePage::setEdge(int pad, Edge edge, double seconds)
{
    const auto length = lengthSeconds();
    auto range = loops->rangeOf(pad);
    if (!range)
    {
        if (edge == Edge::in || !cues->isSet(pad))
            return false;
        range = LoopModel::Range{cues->timeOf(pad), cues->timeOf(pad)};
    }
    if (edge == Edge::in)
    {
        if (!loops->setLoop(pad, {seconds, range->out}, length))
            return false;
        cues->put(pad, loops->rangeOf(pad)->in, length);
        return true;
    }
    return loops->setLoop(pad, {range->in, seconds}, length);
}

void CuePage::remember()
{
    undoStack.push_back({*cues, *loops});
    redoStack.clear();
}

void CuePage::press(Action action)
{
    if (action == Action::save)
    {
        commitTyping();
        if (onSave)
            onSave();
        return;
    }
    if (action == Action::shorter || action == Action::longer)
    {
        stepBeats = std::clamp(action == Action::shorter ? stepBeats / 2.0 : stepBeats * 2.0, minStepBeats, maxStepBeats);
        if (editable() && loops->hasLoop(selectedPad) && grid())
        {
            remember();
            if (loops->setLengthBeats(selectedPad, stepBeats, *grid(), lengthSeconds()))
                return edited("Loop " + HotCues::letter(selectedPad) + ": " + kindText(selectedPad));
            undoStack.pop_back();
        }
        return showKeys();
    }
    if (!editable())
        return;
    commitTyping();
    if (action == Action::undo || action == Action::redo)
    {
        auto& from = action == Action::undo ? undoStack : redoStack;
        auto& to = action == Action::undo ? redoStack : undoStack;
        if (from.empty())
            return;
        to.push_back({*cues, *loops});
        cues->takePads(from.back().cues);
        loops->takePads(from.back().loops);
        from.pop_back();
        return edited(action == Action::undo ? "Cue edit undone" : "Cue edit redone");
    }
    remember();
    juce::String said;
    if (!apply(action, said))
    {
        undoStack.pop_back();
        if (onStatus && said.isNotEmpty())
            onStatus(said);
        return refresh();
    }
    edited(said);
}

bool CuePage::apply(Action action, juce::String& said)
{
    const auto pad = selectedPad;
    const auto letter = HotCues::letter(pad);
    const auto length = lengthSeconds();
    const auto step = [&](double beats, const juce::String& how) {
        if (!cues->isSet(pad) || !grid())
            return false;
        said = "Cue " + letter + " " + how;
        return moveCue(pad, cues->timeOf(pad) + beats * beatSeconds());
    };
    switch (action)
    {
        case Action::setAtPlayhead:
            said = "Cue " + letter + " set at " + DeckHeader::clock(snapped(playhead));
            return moveCue(pad, snapped(playhead));
        case Action::barEarlier: return step(-barBeats, "a bar earlier");
        case Action::barLater: return step(barBeats, "a bar later");
        case Action::beatEarlier: return step(-1.0, "a beat earlier");
        case Action::beatLater: return step(1.0, "a beat later");
        case Action::loopIn:
            if (!loops->hasLoop(pad))
            {
                said = "Loop " + letter + ": IN at " + DeckHeader::clock(snapped(playhead));
                return moveCue(pad, snapped(playhead));
            }
            said = "Loop " + letter + ": in at " + DeckHeader::clock(snapped(playhead));
            if (!setEdge(pad, Edge::in, snapped(playhead)))
            {
                said = "IN not taken: it lies after the loop's out";
                return false;
            }
            return true;
        case Action::loopOut:
            said = "Loop " + letter + ": out at " + DeckHeader::clock(snapped(playhead));
            if (!setEdge(pad, Edge::out, snapped(playhead)))
            {
                said = cues->isSet(pad) ? "OUT not taken: it lies before the cue" : "OUT: set the cue first";
                return false;
            }
            return true;
        case Action::doubleLoop:
        case Action::halveLoop:
            if (!loops->scale(pad, action == Action::doubleLoop ? 2.0 : 0.5, length))
                return false;
            said = "Loop " + letter + ": " + kindText(pad);
            return true;
        case Action::makeLoop:
        {
            if (!grid())
            {
                said = "MAKE LOOP needs the track's grid (IN and OUT work without)";
                return false;
            }
            if (!cues->isSet(pad))
                cues->put(pad, snapped(playhead), length);
            const auto in = cues->timeOf(pad);
            if (!loops->setLoop(pad, {in, in + stepBeats * beatSeconds()}, length))
            {
                said = "MAKE LOOP: no room before the track's end";
                return false;
            }
            said = "Loop " + letter + ": " + kindText(pad) + " from " + DeckHeader::clock(in);
            return true;
        }
        case Action::typeCue:
            if (!loops->hasLoop(pad))
                return false;
            loops->removeLoop(pad);
            said = "Cue " + letter + " is a plain cue";
            return true;
        case Action::deleteCue:
            if (!cues->isSet(pad) && !loops->hasLoop(pad))
                return false;
            cues->remove(pad);
            loops->removeLoop(pad);
            said = "Cue " + letter + " deleted";
            return true;
        default: return false;
    }
}

void CuePage::edited(const juce::String& said)
{
    refresh();
    if (onStatus)
        onStatus(said);
    if (onEdited)
        onEdited();
}

void CuePage::typeName(int pad, const juce::String& text)
{
    if (!editable() || pad < 0 || pad >= HotCues::pads || !cues->isSet(pad) || cues->nameOf(pad) == text.trim())
        return showFields();
    remember();
    cues->setName(pad, text.trim());
    edited("Cue " + HotCues::letter(pad) + " named " + (text.trim().isEmpty() ? dash : text.trim()));
}

void CuePage::commitTyping()
{
    if (!editable())
        return;
    for (int pad = 0; pad < HotCues::pads; ++pad)
        if (cues->isSet(pad) && names[(size_t)pad]->getText().trim() != cues->nameOf(pad))
            typeName(pad, names[(size_t)pad]->getText());
    if (cues->isSet(selectedPad) && detailNameField.getText().trim() != cues->nameOf(selectedPad))
        typeName(selectedPad, detailNameField.getText());
}

void CuePage::pickColour(int index)
{
    if (!editable() || !cues->isSet(selectedPad) || index < 0 || index >= palette::cueColours)
        return;
    if (cues->colourOf(selectedPad) == palette::cueColour(index))
        return;
    remember();
    cues->setColour(selectedPad, palette::cueColour(index));
    edited("Cue " + HotCues::letter(selectedPad) + " has a new colour");
}

void CuePage::showFields()
{
    for (int pad = 0; pad < HotCues::pads; ++pad)
    {
        auto& field = *names[(size_t)pad];
        const auto set = editable() && cues->isSet(pad);
        field.setReadOnly(!set);
        if (!field.hasKeyboardFocus(true))
            field.setText(set ? cues->nameOf(pad) : juce::String(), juce::dontSendNotification);
        field.applyFontToAllText(fontOf(line, valueFontLines));
    }
    const auto set = editable() && cues->isSet(selectedPad);
    detailNameField.setReadOnly(!set);
    if (!detailNameField.hasKeyboardFocus(true))
        detailNameField.setText(set ? cues->nameOf(selectedPad) : juce::String(), juce::dontSendNotification);
    detailNameField.applyFontToAllText(fontOf(line, valueFontLines));
}

void CuePage::showKeys()
{
    const auto can = editable();
    const auto set = can && cues->isSet(selectedPad);
    const auto looped = can && loops->hasLoop(selectedPad);
    const auto hasGrid = grid().has_value();
    for (auto& [action, key] : keys)
    {
        auto enabled = can;
        switch (action)
        {
            case Action::barEarlier:
            case Action::barLater:
            case Action::beatEarlier:
            case Action::beatLater: enabled = set && hasGrid; break;
            case Action::loopOut: enabled = set; break;
            case Action::doubleLoop:
            case Action::halveLoop: enabled = looped; break;
            case Action::shorter: enabled = can && hasGrid && stepBeats > minStepBeats; break;
            case Action::longer: enabled = can && hasGrid && stepBeats < maxStepBeats; break;
            case Action::makeLoop: enabled = can && hasGrid; break;
            case Action::deleteCue: enabled = set || looped; break;
            case Action::undo: enabled = can && !undoStack.empty(); break;
            case Action::redo: enabled = can && !redoStack.empty(); break;
            default: break;
        }
        key->setEnabled(enabled);
    }
    TrackPageBar::setLit(key(Action::makeLoop), can && hasGrid && set && !looped);
    stepper->setButtonText(stepperText());
    // Both keys stay pressable while the pad is set, so the lit one reads as lit, not dimmed.
    typeCueKey.setEnabled(set);
    typeLoopKey.setEnabled(set && hasGrid);
    typeCueKey.setToggleState(set && !looped, juce::dontSendNotification);
    typeLoopKey.setToggleState(looped, juce::dontSendNotification);

    juce::String title;
    if (track != nullptr)
    {
        title = "Cue " + HotCues::letter(selectedPad);
        if (set && cues->nameOf(selectedPad).isNotEmpty())
            title << "  " << utf8("\xc2\xb7") << "  " << cues->nameOf(selectedPad);
        title << "  " << utf8("\xc2\xb7") << "  " << (looped ? "loop" : set ? "cue" : "empty");
    }
    toolbar.setTitle(title);
}

juce::String CuePage::stepperText() const
{
    return cueloops::beatsText(stepBeats);
}

juce::String CuePage::timeText(int pad) const
{
    return editable() && cues->isSet(pad) ? DeckHeader::clock(cues->timeOf(pad)) : dash;
}

juce::String CuePage::barText(int pad) const
{
    const auto g = grid();
    if (!editable() || !cues->isSet(pad) || !g)
        return {};
    const auto beat = (long long)std::floor((cues->timeOf(pad) - g->firstBeat) / (60.0 / g->bpm) + 1e-6);
    const auto bar = (long long)std::floor((double)beat / barBeats);
    return "bar " + juce::String(bar + 1) + "." + juce::String(beat - bar * (long long)barBeats + 1);
}

juce::String CuePage::kindText(int pad) const
{
    if (!editable() || !cues->isSet(pad))
        return {};
    if (!loops->hasLoop(pad))
        return "cue";
    if (const auto g = grid())
        return cueloops::beatsText(*loops->lengthBeats(pad, *g));
    return juce::String(loops->rangeOf(pad)->length(), 2) + " s";
}

juce::Colour CuePage::colourOf(int pad) const
{
    return cues->colourOf(pad);
}

float CuePage::viewX(double seconds) const
{
    return (float)zoomed.getX() + zoomed.xForSeconds(seconds);
}

std::array<std::optional<CuePage::PadFlag>, (size_t)HotCues::pads> CuePage::padFlags() const
{
    std::array<std::optional<PadFlag>, (size_t)HotCues::pads> shown;
    if (!editable())
        return shown;
    const auto view = zoomed.getBounds().toFloat();
    std::vector<int> pads;
    std::vector<cueflag::Mark> marks;
    for (int pad = 0; pad < HotCues::pads; ++pad)
    {
        if (!cues->isSet(pad))
            continue;
        const auto x = viewX(cues->timeOf(pad));
        if (x < view.getX() || x > view.getRight())
            continue;
        const auto label = HotCues::letter(pad) + (loops->hasLoop(pad) ? " " + utf8("\xe2\x86\xbb") : juce::String());
        pads.push_back(pad);
        marks.push_back({x, label, colourOf(pad), cues->nameOf(pad)});
    }
    const auto height = (float)line * flagLines;
    const auto band = juce::Rectangle<float>(view.getX(), view.getY() + height * 0.3f, view.getWidth(), height * (float)cueflag::maxRows);
    const auto placed = cueflag::layout(marks, band, height);
    for (size_t i = 0; i < pads.size(); ++i)
        shown[(size_t)pads[i]] = PadFlag{marks[i], placed[i]};
    return shown;
}

juce::Rectangle<int> CuePage::flagArea(int pad) const
{
    if (pad < 0 || pad >= HotCues::pads)
        return {};
    const auto flags = padFlags();
    return flags[(size_t)pad] ? flags[(size_t)pad]->placed.box.toNearestInt() : juce::Rectangle<int>();
}

juce::Rectangle<int> CuePage::loopArea(int pad) const
{
    if (!editable() || !loops->hasLoop(pad))
        return {};
    const auto range = *loops->rangeOf(pad);
    const auto view = zoomed.getBounds().toFloat();
    const auto left = std::max(view.getX(), viewX(range.in)), right = std::min(view.getRight(), viewX(range.out));
    if (right <= left)
        return {};
    return juce::Rectangle<float>(left, view.getY(), right - left, view.getHeight()).toNearestInt();
}

juce::Rectangle<int> CuePage::handleArea(int pad, Edge edge) const
{
    if (!editable() || !loops->hasLoop(pad))
        return {};
    const auto range = *loops->rangeOf(pad);
    const auto x = viewX(edge == Edge::in ? range.in : range.out);
    const auto view = zoomed.getBounds().toFloat();
    if (x < view.getX() || x > view.getRight())
        return {};
    const auto width = (float)line * handleWidthLines, height = (float)line * handleHeightLines;
    return juce::Rectangle<float>(x - width / 2.0f, view.getCentreY() - height / 2.0f, width, height).toNearestInt();
}

juce::Rectangle<int> CuePage::swatchArea(int index) const
{
    auto area = detailBox.reduced(lines(line, padLines * 2.0f), 0);
    area.removeFromLeft(lines(line, 4.5f) + lines(line, 2.4f) + lines(line, nameLines) + lines(line, columnGapLines)
                        + lines(line, colourLabelLines));
    const auto side = lines(line, swatchLines);
    const auto step = side + lines(line, rowGapLines * 1.5f);
    return {area.getX() + index * step, detailBox.getCentreY() - side / 2, side, side};
}

void CuePage::resized()
{
    auto area = getLocalBounds();
    const auto gap = lines(line, gapLines);
    detailBox = area.removeFromBottom(lines(line, detailLines));
    area.removeFromBottom(gap);
    const auto listHeight = lines(line, captionLines) + 4 * lines(line, rowLines) + 3 * lines(line, rowGapLines)
                            + 2 * lines(line, padLines);
    listBox = area.removeFromBottom(listHeight);
    area.removeFromBottom(gap);
    toolbar.setBounds(area.removeFromBottom(TrackPageBar::heightFor(line)));
    area.removeFromBottom(gap);
    zoomed.setBounds(area);

    // The list: two columns, A B in the first row (the mockup's order).
    auto inner = listBox.reduced(lines(line, padLines));
    inner.removeFromTop(lines(line, captionLines));
    const auto columnGap = lines(line, columnGapLines);
    const auto columnWidth = (inner.getWidth() - columnGap) / 2;
    for (int pad = 0; pad < HotCues::pads; ++pad)
    {
        const auto column = pad % 2, row = pad / 2;
        rows[(size_t)pad] = {inner.getX() + column * (columnWidth + columnGap),
                             inner.getY() + row * (lines(line, rowLines) + lines(line, rowGapLines)), columnWidth,
                             lines(line, rowLines)};
        auto parts = rows[(size_t)pad].reduced(lines(line, padLines), lines(line, rowGapLines));
        parts.removeFromLeft(lines(line, letterLines) + lines(line, padLines));
        parts.removeFromRight(lines(line, timeLines + barLines + kindLines));
        names[(size_t)pad]->setBounds(parts.reduced(0, lines(line, rowGapLines)));
    }

    // The detail box: SELECTED, NAME, the swatches, TYPE, IN OUT LENGTH, ON PRESS.
    auto detail = detailBox.reduced(lines(line, padLines * 2.0f), 0);
    detail.removeFromLeft(lines(line, 4.5f)); // SELECTED · B
    const auto fieldHeight = lines(line, rowLines - 2.0f * rowGapLines);
    detail.removeFromLeft(lines(line, 2.4f)); // NAME
    detailNameField.setBounds(detail.removeFromLeft(lines(line, nameLines)).withSizeKeepingCentre(lines(line, nameLines), fieldHeight));
    detail.setX(swatchArea(palette::cueColours - 1).getRight() + lines(line, columnGapLines));
    detail.removeFromLeft(lines(line, 2.2f)); // TYPE
    const auto typeWidth = lines(line, typeKeyLines);
    typeCueKey.setBounds(detail.removeFromLeft(typeWidth).withSizeKeepingCentre(typeWidth, fieldHeight));
    detail.removeFromLeft(lines(line, rowGapLines));
    typeLoopKey.setBounds(detail.removeFromLeft(typeWidth).withSizeKeepingCentre(typeWidth, fieldHeight));
    showFields();
}

void CuePage::paint(juce::Graphics& g)
{
    const auto corner = (float)line * cornerLines;
    fillBox(g, listBox, corner, palette::panel);
    fillBox(g, detailBox, corner, palette::panel);
    const auto inner = listBox.reduced(lines(line, padLines));
    g.setColour(palette::textDim);
    g.setFont(fontOf(line, titleFontLines, true));
    g.drawText("HOT CUES OF THE SELECTED DECK  " + utf8("\xe2\x80\x94") + "  tap a row to select it  " + utf8("\xc2\xb7")
                   + "  " + utf8("\xe2\x86\xbb") + " = the cue holds a loop, pressing the cue starts it",
               inner.withHeight(lines(line, captionLines)), juce::Justification::centredLeft, true);

    for (int pad = 0; pad < HotCues::pads; ++pad)
    {
        const auto row = rows[(size_t)pad];
        g.setColour(palette::background);
        g.fillRoundedRectangle(row.toFloat(), corner);
        if (pad == selectedPad)
        {
            g.setColour(palette::selected);
            g.drawRoundedRectangle(row.toFloat().reduced(1.0f), corner, std::max(1.0f, (float)line * flagLineWidthLines));
        }
        auto parts = row.reduced(lines(line, padLines), lines(line, rowGapLines));
        const auto set = editable() && cues->isSet(pad);
        const auto letterBox = parts.removeFromLeft(lines(line, letterLines))
                                   .withSizeKeepingCentre(lines(line, letterLines), lines(line, letterLines));
        g.setColour(set ? colourOf(pad) : palette::key);
        g.fillRoundedRectangle(letterBox.toFloat(), corner);
        g.setColour(set ? cueflag::inkOn(colourOf(pad)) : palette::textDim);
        g.setFont(fontOf(line, valueFontLines, true));
        g.drawText(HotCues::letter(pad), letterBox, juce::Justification::centred, false);
        auto right = parts.removeFromRight(lines(line, timeLines + barLines + kindLines));
        g.setColour(palette::text);
        g.setFont(fontOf(line, valueFontLines));
        g.drawText(timeText(pad), right.removeFromLeft(lines(line, timeLines)), juce::Justification::centred, false);
        g.setColour(palette::textDim);
        g.drawText(barText(pad), right.removeFromLeft(lines(line, barLines)), juce::Justification::centred, false);
        const auto looped = set && loops->hasLoop(pad);
        g.setColour(looped ? colourOf(pad) : palette::textDim);
        g.setFont(fontOf(line, valueFontLines, looped));
        g.drawText(looped ? utf8("\xe2\x86\xbb ") + kindText(pad) : kindText(pad), right, juce::Justification::centred, false);
    }

    // The detail box's labels and values.
    auto detail = detailBox.reduced(lines(line, padLines * 2.0f), 0);
    g.setColour(palette::textDim);
    g.setFont(fontOf(line, titleFontLines, true));
    g.drawText("SELECTED  " + utf8("\xc2\xb7") + "  " + HotCues::letter(selectedPad), detail.removeFromLeft(lines(line, 4.5f)),
               juce::Justification::centredLeft, false);
    g.drawText("NAME", detail.removeFromLeft(lines(line, 2.4f)), juce::Justification::centredLeft, false);
    const auto swatches = swatchArea(0);
    g.drawText("COLOUR", juce::Rectangle<int>(swatches.getX() - lines(line, colourLabelLines), detailBox.getY(),
                                              lines(line, colourLabelLines), detailBox.getHeight()),
               juce::Justification::centredLeft, false);
    const auto set = editable() && cues->isSet(selectedPad);
    for (int index = 0; index < palette::cueColours; ++index)
    {
        const auto swatch = swatchArea(index).toFloat();
        g.setColour(palette::cueColour(index));
        g.fillRoundedRectangle(swatch, corner);
        if (set && cues->colourOf(selectedPad) == palette::cueColour(index))
        {
            g.setColour(palette::text);
            g.drawRoundedRectangle(swatch.expanded((float)line * flagLineWidthLines * 2.0f), corner,
                                   std::max(1.0f, (float)line * flagLineWidthLines));
        }
    }
    g.drawText("TYPE", typeCueKey.getBounds().withX(typeCueKey.getX() - lines(line, 2.2f)).withWidth(lines(line, 2.2f)),
               juce::Justification::centredLeft, false);
    auto values = detailBox.withLeft(typeLoopKey.getRight() + lines(line, columnGapLines))
                      .withTrimmedRight(lines(line, padLines * 2.0f));
    const auto looped = set && loops->hasLoop(selectedPad);
    const auto range = looped ? loops->rangeOf(selectedPad) : std::optional<LoopModel::Range>();
    const std::pair<const char*, juce::String> shown[] = {
        {"IN", set ? DeckHeader::clock(range ? range->in : cues->timeOf(selectedPad)) : dash},
        {"OUT", range ? DeckHeader::clock(range->out) : dash},
        {"LENGTH", looped ? kindText(selectedPad) : dash},
        {"ON PRESS", looped ? juce::String("START LOOP") : set ? juce::String("JUMP AND PLAY") : dash}};
    for (const auto& [name, value] : shown)
    {
        if (values.getWidth() <= 0)
            break;
        auto column = values.removeFromLeft(lines(line, valueLines + (juce::String(name) == "ON PRESS" ? 2.0f : 0.0f)));
        column = column.withSizeKeepingCentre(column.getWidth(), lines(line, captionLines + valueFontLines * 1.6f));
        g.setColour(palette::textDim);
        g.setFont(fontOf(line, titleFontLines, true));
        g.drawText(name, column.removeFromTop(lines(line, captionLines)), juce::Justification::centredLeft, true);
        g.setColour(juce::String(name) == "ON PRESS" && looped ? palette::selected : palette::text);
        g.setFont(fontOf(line, valueFontLines, true));
        g.drawText(value, column, juce::Justification::centredLeft, true);
    }
}

// Over the waveform: each pad loop's band and handles, each set pad's line and flag.
void CuePage::paintOverChildren(juce::Graphics& g)
{
    if (!editable())
        return;
    const auto view = zoomed.getBounds().toFloat();
    g.saveState();
    g.reduceClipRegion(zoomed.getBounds());
    const auto corner = (float)line * cornerLines;
    for (int pad = 0; pad < HotCues::pads; ++pad)
    {
        if (!loops->hasLoop(pad))
            continue;
        const auto range = *loops->rangeOf(pad);
        const auto from = viewX(range.in), to = viewX(range.out);
        const auto left = std::max(view.getX(), from), right = std::min(view.getRight(), to);
        if (right <= left)
            continue;
        const auto running = loops->running() && loops->currentPad() == pad;
        loopband::paint(g, {left, view.getY(), right - left, view.getHeight()}, {range.in, range.out, colourOf(pad), true},
                        from >= view.getX(), to <= view.getRight());
        g.setColour(colourOf(pad));
        for (const auto edge : {Edge::in, Edge::out})
            if (const auto handle = handleArea(pad, edge); !handle.isEmpty())
                g.fillRoundedRectangle(handle.toFloat(), corner);
        g.setFont(fontOf(line, titleFontLines, true));
        g.drawText(kindText(pad) + (running ? "  " + utf8("\xe2\x96\xb6") : juce::String()),
                   juce::Rectangle<float>(left, view.getY() + (float)line * flagLines * 1.4f, right - left, (float)line)
                       .reduced((float)line * padLines, 0.0f),
                   juce::Justification::centredRight, true);
    }
    std::vector<cueflag::Mark> marks;
    std::vector<cueflag::Placed> placed;
    for (const auto& flag : padFlags())
        if (flag)
        {
            marks.push_back(flag->mark);
            placed.push_back(flag->placed);
        }
    cueflag::paintAll(g, marks, placed, view.getY(), view.getBottom());
    g.restoreState();
}

void CuePage::dragFrom(juce::Point<float> point)
{
    drag.reset();
    if (!zoomed.getBounds().toFloat().contains(point))
        return;
    const auto grab = (float)line * grabLines;
    if (editable())
    {
        // The selected pad first: its handles win where two loops touch.
        std::vector<int> order{selectedPad};
        for (int pad = 0; pad < HotCues::pads; ++pad)
            if (pad != selectedPad)
                order.push_back(pad);
        for (const auto pad : order)
            for (const auto edge : {Edge::in, Edge::out})
                if (const auto handle = handleArea(pad, edge); !handle.isEmpty() && handle.toFloat().expanded(grab).contains(point))
                {
                    drag = Drag{pad, edge, false, 0.0};
                    return select(pad);
                }
        const auto flags = padFlags();
        for (const auto pad : order)
        {
            const auto& flag = flags[(size_t)pad];
            if (!flag)
                continue;
            const auto onLine = std::abs(point.x - flag->placed.lineX) <= grab;
            if (flag->placed.box.expanded(grab).contains(point) || onLine)
            {
                drag = Drag{pad, std::nullopt, false, zoomed.secondsAtX(point.x - (float)zoomed.getX()) - cues->timeOf(pad)};
                return select(pad);
            }
        }
    }
    zoomed.clickAt(point - zoomed.getPosition().toFloat());
}

void CuePage::dragTo(juce::Point<float> point)
{
    if (!drag || !editable())
        return;
    const auto seconds = zoomed.secondsAtX(point.x - (float)zoomed.getX());
    if (!drag->moved)
    {
        remember();
        drag->moved = true;
    }
    const auto changed = drag->edge ? setEdge(drag->pad, *drag->edge, snapped(seconds))
                                    : moveCue(drag->pad, snapped(seconds - drag->grabOffset));
    if (changed)
    {
        refresh();
        if (onEdited)
            onEdited();
    }
}

void CuePage::dragEnd()
{
    if (drag && drag->moved && editable())
    {
        const auto pad = drag->pad;
        if (onStatus)
            onStatus(drag->edge ? "Loop " + HotCues::letter(pad) + ": " + kindText(pad) + " from "
                                      + DeckHeader::clock(loops->rangeOf(pad)->in)
                                : "Cue " + HotCues::letter(pad) + " moved to " + DeckHeader::clock(cues->timeOf(pad)));
    }
    drag.reset();
}

void CuePage::mouseDown(const juce::MouseEvent& e)
{
    for (int pad = 0; pad < HotCues::pads; ++pad)
        if (rows[(size_t)pad].contains(e.getPosition()))
            return select(pad);
    if (editable() && cues->isSet(selectedPad))
        for (int index = 0; index < palette::cueColours; ++index)
            if (swatchArea(index).contains(e.getPosition()))
                return pickColour(index);
    dragFrom(e.position);
}

void CuePage::mouseDrag(const juce::MouseEvent& e)
{
    dragTo(e.position);
}

void CuePage::mouseUp(const juce::MouseEvent&)
{
    dragEnd();
}

void CuePage::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (zoomed.getBounds().contains(e.getPosition()))
        zoomed.mouseWheelMove(e.getEventRelativeTo(&zoomed), wheel);
}
