// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "DeckTempoRow.h"

#include "DeskLook.h"
#include "DualView.h"
#include "Palette.h"

#include <algorithm>

namespace
{
// Shares of the row's own size (no pixel sizes).
constexpr float gapShare = 0.07f;          // between the parts and around them, of the keys' line
constexpr float keyIndentShare = 1.4f;     // a key's indents and air, of its letters' height (ShotKeys')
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

// The keys' letters: LookAndFeel_V4's, or (a row too narrow for them) a size that lets every word fit.
class DeckTempoRow::KeyLook : public juce::LookAndFeel_V4
{
public:
    float letterScale = 1.0f;

    juce::Font getTextButtonFont(juce::TextButton& key, int buttonHeight) override
    {
        const auto own = juce::LookAndFeel_V4::getTextButtonFont(key, buttonHeight);
        return own.withHeight(own.getHeight() * letterScale);
    }
};

DeckTempoRow::DeckTempoRow(int deckIndex)
    : deck(deckIndex), keyLook(std::make_unique<KeyLook>()), potLook(std::make_unique<desk::KnobLook>())
{
    const auto letter = deckLetter(deck);
    for (auto* key : {&play, &cue, &sync, &master, &keyLock, &range, &reset})
    {
        key->setWantsKeyboardFocus(false);
        key->setLookAndFeel(keyLook.get());
        key->setColour(juce::TextButton::textColourOnId, palette::background);
        addAndMakeVisible(key);
    }
    play.setName(letter + " PLAY");
    cue.setName(letter + " CUE");
    play.setTooltip("Play or pause deck " + letter);
    cue.setTooltip("CUE: standing, sets the cue at the playhead; playing, back to the cue and stands");
    play.onClick = [this] {
        if (onPlay)
            onPlay();
    };
    cue.onClick = [this] {
        if (onCue)
            onCue();
    };
    reset.setVisible(false);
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
    tempoFader.setColour(juce::Slider::rotarySliderOutlineColourId, palette::outline);
    tempoFader.setColour(juce::Slider::rotarySliderFillColourId, deckColour(deck));
    tempoFader.setColour(juce::Slider::thumbColourId, palette::text);
    tempoFader.onValueChange = [this] { faderMoved(); };
    addAndMakeVisible(tempoFader);
    showModel();
}

DeckTempoRow::~DeckTempoRow()
{
    for (auto* key : {&play, &cue, &sync, &master, &keyLock, &range, &reset})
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

void DeckTempoRow::showTransport(bool loaded, bool playing)
{
    play.setButtonText(playing ? "PAUSE" : "PLAY");
    play.setEnabled(loaded);
    cue.setEnabled(loaded);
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
    g.fillAll(palette::panel);

    auto area = readout;
    const auto bpmFont = readoutFont(true), percentFont = readoutFont(false);
    const auto top = area.removeFromTop(area.getHeight() / 2);
    g.setColour(palette::text);
    g.setFont(bpmFont);
    g.drawSingleLineText(bpmReadout(), top.getRight(), top.getBottom() - juce::roundToInt(bpmFont.getDescent()),
                         juce::Justification::right);
    g.setColour(palette::textDim);
    g.setFont(percentFont);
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
    return getHeight();
}

// One line: the readout and the pot at the outer end, the keys from the inner end (the mixer's side) outwards.
void DeckTempoRow::resized()
{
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
