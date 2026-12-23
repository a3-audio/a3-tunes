// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "DeckTempoRow.h"

#include "DeskLook.h"
#include "DualView.h"
#include "Palette.h"
#include "TunesLook.h"

#include <algorithm>

namespace
{
// Shares of the row's own size (no pixel sizes).
constexpr float gapShare = 0.07f;          // between the parts and around them, of the keys' line
constexpr float keyIndentShare = 1.4f;     // a key's indents and air, of its letters' height (ShotKeys')
constexpr float readoutSqueeze = 0.5f;      // a tile's readout line: the narrowest its letters get squeezed to
constexpr float bpmLineShare = 0.46f;      // the readout's BPM letters, of the keys' line inside the gaps
constexpr float percentLineShare = 0.34f;  // its percentage's
constexpr float syncedFaderAlpha = 0.55f;  // the greyed fader while synced (the mockup's)

juce::String deckLetter(int deck)
{
    return juce::String::charToString((juce::juce_wchar)('A' + deck));
}

juce::Colour deckColour(int deck)
{
    return deck == 0 ? palette::deckA : palette::deckB;
}

int widthOf(const juce::Font& font, const juce::String& text)
{
    return juce::GlyphArrangement::getStringWidthInt(font, text);
}

const juce::String syncTip = "SYNC: follow the other deck's tempo and beat (local, in Tunes only)";
const juce::String masterTip = "MASTER: the deck a synced deck follows; pressed on the master: off";
} // namespace

// The keys' letters: JUCE's size, or (a row too narrow for them) a size that lets every word fit.
class DeckTempoRow::KeyLook : public TunesLook
{
public:
    float letterScale = 1.0f;

    juce::Font getTextButtonFont(juce::TextButton& key, int buttonHeight) override
    {
        const auto own = TunesLook::getTextButtonFont(key, buttonHeight);
        return own.withHeight(own.getHeight() * letterScale);
    }
};

DeckTempoRow::DeckTempoRow(int deckIndex)
    : deck(deckIndex), keyLook(std::make_unique<KeyLook>()), potLook(std::make_unique<desk::KnobLook>())
{
    const auto letter = deckLetter(deck);
    for (auto* key : {&play, &cue, &sync, &master, &keyLock, &range, &reset, &load, &loop, &loopIn, &loopOut})
    {
        key->setWantsKeyboardFocus(false);
        key->setLookAndFeel(keyLook.get());
        key->setColour(juce::TextButton::textColourOnId, palette::background);
        addAndMakeVisible(key);
    }
    play.setName(letter + " PLAY");
    cue.setName(letter + " CUE");
    play.setTooltip("Play or pause deck " + letter);
    cue.setTooltip("CUE (X on the selected deck): paused, sets the cue at the playhead; on the cue, "
                   "plays while held; playing, back to the cue and stands");
    decklamps::setUp(play, cue);
    play.onClick = [this] {
        if (onPlay)
            onPlay();
    };
    cueEdges.onEdge = [this](bool down) {
        if (onCue)
            onCue(down);
    };
    reset.setVisible(false);
    load.setVisible(false); // a tile's key
    load.setName(letter + " LOAD");
    load.setTooltip("LOAD: the library's highlighted track onto deck " + letter);
    load.onClick = [this] {
        if (onLoad)
            onLoad();
    };
    // The loop keys: a tile's, as LOAD.
    loop.setName(letter + " LOOP");
    loopIn.setName(letter + " LOOP IN");
    loopOut.setName(letter + " LOOP OUT");
    loop.setTooltip("LOOP: ends the running loop; with none running, starts the last loop again from its start");
    loopIn.setTooltip("IN: the loop's start at the playhead (on the beat with QUANTIZE)");
    loopOut.setTooltip("OUT: the loop's end at the playhead; the loop plays from IN");
    loop.setColour(juce::TextButton::buttonOnColourId, deckColour(deck));
    loopIn.setColour(juce::TextButton::buttonOnColourId, palette::section);
    for (auto* key : {&loop, &loopIn, &loopOut})
    {
        key->setVisible(false);
        key->setEnabled(false);
    }
    loop.onClick = [this] {
        if (onLoop)
            onLoop();
    };
    loopIn.onClick = [this] {
        if (onLoopIn)
            onLoopIn();
    };
    loopOut.onClick = [this] {
        if (onLoopOut)
            onLoopOut();
    };
    sync.setName(letter + " SYNC");
    master.setName(letter + " MASTER");
    sync.setColour(juce::TextButton::buttonOnColourId, deckColour(deck));
    master.setColour(juce::TextButton::buttonOnColourId, deckColour(deck));
    sync.setTooltip(syncTip);
    master.setTooltip(masterTip);
    sync.onClick = [this] {
        if (onSync)
            onSync();
    };
    master.onClick = [this] {
        if (onMaster)
            onMaster();
    };

    keyLock.setName(letter + " KEY");
    keyLock.setClickingTogglesState(true);
    keyLock.setToggleState(true, juce::dontSendNotification); // on at first (decided 2026-12-09)
    keyLock.setColour(juce::TextButton::buttonOnColourId, palette::section);
    keyLock.setTooltip("KEY (key lock, a CDJ's MASTER TEMPO): a tempo change keeps the pitch");
    keyLock.onClick = [this] {
        if (onKeyLock)
            onKeyLock(keyLock.getToggleState());
    };

    range.setName(letter + " tempo range");
    range.setTooltip("The tempo fader's range: " + tempo::rangeWord(tempo::Range::narrow) + ", "
                     + tempo::rangeWord(tempo::Range::middle) + ", " + tempo::rangeWord(tempo::Range::wide));
    range.onClick = [this] {
        tempoModel.setRange(tempo::next(tempoModel.range()));
        showModel();
        if (onRange)
            onRange(tempoModel.range());
    };

    reset.setName(letter + " tempo reset");
    reset.setTooltip("The tempo back to 0 %");
    reset.onClick = [this] {
        tempoModel.reset();
        showModel();
        if (onTempo)
            onTempo(tempoModel.ratio());
    };

    tempoFader.setName(letter + " tempo");
    tempoFader.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    tempoFader.setLookAndFeel(potLook.get());
    tempoFader.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    tempoFader.setRange(-1.0, 1.0);
    tempoFader.setValue(0.0, juce::dontSendNotification);
    tempoFader.setDoubleClickReturnValue(true, 0.0);
    tempoFader.setTooltip("Tempo of deck " + letter + ": clockwise faster (double click: 0 %)");
    tempoFader.getProperties().set(desk::bipolar, true);
    tempoFader.setColour(juce::Slider::rotarySliderOutlineColourId, palette::outline);
    tempoFader.setColour(juce::Slider::rotarySliderFillColourId, deckColour(deck));
    tempoFader.setColour(juce::Slider::thumbColourId, palette::text);
    tempoFader.onValueChange = [this] { faderMoved(); };
    addAndMakeVisible(tempoFader);
    showModel();
}

DeckTempoRow::~DeckTempoRow()
{
    for (auto* key : {&play, &cue, &sync, &master, &keyLock, &range, &reset, &load, &loop, &loopIn, &loopOut})
        key->setLookAndFeel(nullptr);
    tempoFader.setLookAndFeel(nullptr);
}

void DeckTempoRow::setMirrored(bool shouldMirror)
{
    if (mirrored == shouldMirror)
        return;
    mirrored = shouldMirror;
    resized();
    repaint();
}

void DeckTempoRow::setTileGrid(int keyWidth, int keyHeight, int gap)
{
    tileKeyWidth = keyWidth;
    tileKeyHeight = keyHeight;
    tileGap = gap;
    for (auto* key : {&load, &loop, &loopIn, &loopOut})
        key->setVisible(tiled());
    resized();
    repaint();
}

void DeckTempoRow::showTransport(bool loaded, bool playing)
{
    play.setButtonText(playing ? "PAUSE" : "PLAY");
    play.setEnabled(loaded);
    cue.setEnabled(loaded);
}

void DeckTempoRow::showLamps(const DeckLamps& lamps)
{
    decklamps::show(lamps, play, cue);
}

void DeckTempoRow::showLoop(const LoopShown& now)
{
    loop.setEnabled(now.loaded && (now.running || now.hasLoop));
    loop.setToggleState(now.loaded && now.running, juce::dontSendNotification);
    loopIn.setEnabled(now.loaded);
    loopIn.setToggleState(now.loaded && now.inMarked, juce::dontSendNotification);
    loopOut.setEnabled(now.loaded);
}

void DeckTempoRow::startTrack()
{
    tempoModel.reset();
    showModel();
    if (onTempo)
        onTempo(tempoModel.ratio());
}

void DeckTempoRow::setRange(tempo::Range chosen)
{
    tempoModel.setRange(chosen);
    showModel();
}

void DeckTempoRow::setKeyLock(bool on)
{
    keyLock.setToggleState(on, juce::dontSendNotification);
}

void DeckTempoRow::setGridBpm(std::optional<double> bpm)
{
    if (gridBpm == bpm)
        return;
    gridBpm = bpm;
    repaint();
}

void DeckTempoRow::showSync(const SyncShown& now)
{
    shown = now;
    sync.setEnabled(now.syncWhy.isEmpty());
    sync.setTooltip(now.syncWhy.isEmpty() ? syncTip : now.syncWhy);
    sync.setToggleState(now.synced, juce::dontSendNotification);
    master.setEnabled(now.masterWhy.isEmpty());
    master.setTooltip(now.masterWhy.isEmpty() ? masterTip : now.masterWhy);
    master.setToggleState(now.master, juce::dontSendNotification);
    const auto following = now.synced && now.follows.has_value();
    if (now.synced && !following && !tempoFader.isMouseButtonDown())
        tempoModel.setRatio(now.playedRatio); // synced but leading (the master): the fader is its own again
    tempoFader.setEnabled(!following);
    tempoFader.setAlpha(following ? syncedFaderAlpha : 1.0f);
    showModel();
}

void DeckTempoRow::takeRatio(double ratio)
{
    tempoModel.setRatio(ratio);
    showModel();
}

// What the fader and the readout stand for: the played tempo while synced, else the fader's.
void DeckTempoRow::showModel()
{
    range.setButtonText(tempo::rangeWord(tempoModel.range()));
    auto shownModel = tempoModel;
    if (shown.synced)
        shownModel.setRatio(shown.playedRatio);
    tempoFader.setValue(shownModel.position(), juce::dontSendNotification);
    repaint();
}

void DeckTempoRow::faderMoved()
{
    if (shown.synced && shown.follows)
        return;
    tempoModel.setPosition(tempoFader.getValue());
    repaint();
    if (onTempo)
        onTempo(tempoModel.ratio());
}

juce::String DeckTempoRow::bpmReadout() const
{
    const auto ratio = shown.synced ? shown.playedRatio : tempoModel.ratio();
    return tempo::bpmText(gridBpm, ratio) + " BPM";
}

juce::String DeckTempoRow::percentReadout() const
{
    if (!shown.synced)
        return tempo::percentText(tempoModel.ratio());
    const auto text = tempo::percentText(shown.playedRatio);
    return shown.follows ? text + " (follows " + deckLetter(*shown.follows) + ")" : text;
}

juce::Font DeckTempoRow::readoutFont(bool bpmLine) const
{
    const auto inner = (float)keyLineHeight() * (1.0f - 2.0f * gapShare);
    return juce::FontOptions(inner * (bpmLine ? bpmLineShare : percentLineShare) * keyLook->letterScale);
}

void DeckTempoRow::paint(juce::Graphics& g)
{
    if (tiled())
    {
        for (const auto box : {pitchBox(), loopBox(), tileArea(true)})
        {
            const auto tile = box.toFloat();
            g.setColour(palette::panel);
            g.fillRoundedRectangle(tile, (float)tileGap);
            g.setColour(palette::outline);
            g.drawRoundedRectangle(tile.reduced(0.5f), (float)tileGap, 1.0f);
        }
    }
    else
        g.fillAll(palette::panel);

    auto area = readout;
    const auto bpmFont = readoutFont(true), percentFont = readoutFont(false);
    const auto top = area.removeFromTop(area.getHeight() / 2);
    g.setColour(palette::text);
    g.setFont(bpmFont);
    if (tiled()) // one key wide beside the pot: each line squeezed to fit, never cut
        g.drawFittedText(bpmReadout(), top, juce::Justification::centred, 1, readoutSqueeze);
    else
        g.drawSingleLineText(bpmReadout(), top.getRight(), top.getBottom() - juce::roundToInt(bpmFont.getDescent()),
                             juce::Justification::right);
    g.setColour(palette::textDim);
    g.setFont(percentFont);
    if (tiled())
        g.drawFittedText(percentReadout(), area, juce::Justification::centred, 1, readoutSqueeze);
    else
        g.drawSingleLineText(percentReadout(), area.getRight(), area.getY() + juce::roundToInt(percentFont.getAscent()),
                             juce::Justification::right);
}

float DeckTempoRow::keyWidth(const juce::TextButton&, const juce::String& word, const juce::Font& font) const
{
    return (float)widthOf(font, word) + font.getHeight() * keyIndentShare;
}

// As wide as its widest lines: the highest BPM and the longest percentage, a synced one with its deck.
float DeckTempoRow::readoutWidth() const
{
    const auto bpmFont = readoutFont(true), percentFont = readoutFont(false);
    auto widest = widthOf(bpmFont, "000.0 BPM");
    for (int d = 0; d < 2; ++d)
        widest = std::max(widest, widthOf(percentFont, "+50.0% (follows " + deckLetter(d) + ")"));
    return (float)widest + 2.0f;
}

int DeckTempoRow::keyLineHeight() const
{
    return tiled() ? tileKeyHeight : getHeight();
}

// The pitch column as two tiles over each other: the seam runs through the gap between the second and third key
// row, with a thin slit of its own.
juce::Rectangle<int> DeckTempoRow::pitchBox() const
{
    if (!tiled())
        return {};
    const auto column = tileArea(false);
    const auto seam = column.getY() + 2 * tileGap + 2 * tileKeyHeight + tileGap / 2;
    return column.withBottom(seam - std::max(1, tileGap / 6));
}

juce::Rectangle<int> DeckTempoRow::loopBox() const
{
    if (!tiled())
        return {};
    const auto column = tileArea(false);
    const auto seam = column.getY() + 2 * tileGap + 2 * tileKeyHeight + tileGap / 2;
    return column.withTop(seam + std::max(1, tileGap / 6));
}

// A tile's rectangle: PLAY's is the inner one (the right on deck A), PITCH's the outer.
juce::Rectangle<int> DeckTempoRow::tileArea(bool playTile) const
{
    const auto width = 2 * tileKeyWidth + 3 * tileGap;
    const auto atRight = playTile != mirrored;
    return {atRight ? getWidth() - width : 0, 0, width, 4 * tileKeyHeight + 5 * tileGap};
}

void DeckTempoRow::layoutTiles()
{
    const auto cell = [this](juce::Rectangle<int> tile, int column, int row, int columns = 1, int rows = 1) {
        return juce::Rectangle<int>(tile.getX() + tileGap + column * (tileKeyWidth + tileGap),
                                    tile.getY() + tileGap + row * (tileKeyHeight + tileGap),
                                    columns * tileKeyWidth + (columns - 1) * tileGap,
                                    rows * tileKeyHeight + (rows - 1) * tileGap);
    };
    const auto playTile = tileArea(true), pitchTile = tileArea(false);
    sync.setBounds(cell(playTile, 0, 0));
    master.setBounds(cell(playTile, 1, 0));
    cue.setBounds(cell(playTile, 0, 1, 2));
    play.setBounds(cell(playTile, 0, 2, 2));
    load.setBounds(cell(playTile, 0, 3, 2));
    // The pitch column is two tiles (2026-12-12): PITCH (the pot one key row high and the readout beside it, then the
    // range and KEY) over LOOP (LOOP across both columns, then IN and OUT).
    const auto potCell = cell(pitchTile, 0, 0);
    const auto side = std::min(potCell.getWidth(), potCell.getHeight());
    tempoFader.setBounds(potCell.withSizeKeepingCentre(side, side));
    readout = cell(pitchTile, 1, 0);
    range.setBounds(cell(pitchTile, 0, 1));
    keyLock.setBounds(cell(pitchTile, 1, 1));
    loop.setBounds(cell(pitchTile, 0, 2, 2));
    loopIn.setBounds(cell(pitchTile, 0, 3));
    loopOut.setBounds(cell(pitchTile, 1, 3));
    // The letters: the widest key word (MASTER, PAUSE, a range) must fit one key's width.
    keyLook->letterScale = 1.0f;
    const auto font = keyLook->getTextButtonFont(play, tileKeyHeight);
    auto widest = 0.0f;
    for (const auto& word : {juce::String("MASTER"), juce::String("PAUSE"), tempo::rangeWord(tempo::Range::wide)})
        if (word != "PAUSE")
            widest = std::max(widest, (float)widthOf(font, word) + font.getHeight() * keyIndentShare);
    if (widest > (float)tileKeyWidth)
        keyLook->letterScale = (float)tileKeyWidth / widest;
}

// One line: the readout and the pot at the outer end, the keys from the inner end (the mixer's side) outwards.
void DeckTempoRow::resized()
{
    if (tiled())
        return layoutTiles();
    auto line = getLocalBounds();
    const auto gap = std::max(1, juce::roundToInt((float)line.getHeight() * gapShare));
    line.reduce(gap, gap);
    const auto potSide = line.getHeight();
    const auto takeOuter = [this, &line](int width) {
        return mirrored ? line.removeFromRight(width) : line.removeFromLeft(width);
    };
    const auto takeInner = [this, &line](int width) {
        return mirrored ? line.removeFromLeft(width) : line.removeFromRight(width);
    };

    // From the mixer outwards, each with the widest word it shows.
    const std::vector<std::pair<juce::TextButton*, juce::String>> keys{
        {&play, "PAUSE"}, {&cue, cue.getButtonText()}, {&sync, sync.getButtonText()}, {&master, master.getButtonText()},
        {&keyLock, keyLock.getButtonText()}, {&range, tempo::rangeWord(tempo::Range::wide)}};
    const auto partsWidth = [&] {
        const auto font = keyLook->getTextButtonFont(play, line.getHeight());
        auto width = readoutWidth() + (float)potSide;
        for (const auto& [key, word] : keys)
            width += keyWidth(*key, word, font);
        return width;
    };
    keyLook->letterScale = 1.0f;
    const auto room = (float)line.getWidth() - (float)((int)keys.size() + 2) * (float)gap;
    const auto wide = partsWidth();
    if (wide > room) // the widths grow with the letters: this scale fits
        keyLook->letterScale = room / wide;

    readout = takeOuter(juce::roundToInt(readoutWidth()));
    takeOuter(gap);
    tempoFader.setBounds(takeOuter(potSide));
    takeOuter(gap);
    const auto font = keyLook->getTextButtonFont(play, line.getHeight());
    for (const auto& [key, word] : keys)
    {
        key->setBounds(takeInner(juce::roundToInt(keyWidth(*key, word, font))));
        takeInner(gap);
    }
}
