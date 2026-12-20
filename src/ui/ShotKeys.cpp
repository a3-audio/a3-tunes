// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ShotKeys.h"
#include "StepperCells.h"

#include <algorithm>

#include "Palette.h"

#include <A3tAdapter.h>
#include <DeckMotion.h>
#include <EventDocument.h>
#include <ShotRecorder.h>

#include <cmath>

namespace
{
constexpr int shapeCount = 4;
const std::array<const char*, shapeCount> padNames{"ORBIT", "CROSS", "RISE", "SCAT"}; // CROSS is Shape::ping
// The keyboard's shape keys, in Shape's order: the pads' first letters.
const std::array<juce::juce_wchar, shapeCount> shapeCharacters{'o', 'c', 'r', 's'};
const std::array<const char*, shapeCount> stemCharacters{"1", "2", "3", "4"};
// The SPEED stepper belongs to no pad: from unset it steps from ORBIT's own (a lap a bar), and back onto it is unset.
constexpr auto steppedFrom = motionlite::Shape::orbit;

// Shares of the row's own size.
constexpr float gapShare = 0.15f;  // of the height
constexpr float padShare = 0.075f; // of the width
constexpr float smallShare = 0.035f;
constexpr float labelShare = 0.065f;
constexpr float armedAlpha = 0.45f;
// A deck's own row (half the page or less): the caption's share of the width and its letters' of the
// height; the keys by their words, the gaps narrower than the page's row.
constexpr float captionShare = 0.09f;
constexpr float captionFontShare = 0.3f;
constexpr float deckGapShare = 0.07f;
constexpr float keyIndentShare = 1.4f; // a key's indents and air, of its letters' height

juce::String barsNumber(double bars)
{
    if (bars < 0.5)
        return juce::String::fromUTF8("\xc2\xbc");
    return bars < 1.0 ? juce::String::fromUTF8("\xc2\xbd") : juce::String((int)bars);
}
} // namespace

// The keys' letters: LookAndFeel_V4's, or (a deck row too narrow for them) a size that lets every word fit.
class ShotKeys::KeyLook : public juce::LookAndFeel_V4
{
public:
    float letterHeight = 0.0f; // 0: V4's own

    juce::Font getTextButtonFont(juce::TextButton& key, int buttonHeight) override
    {
        const auto own = juce::LookAndFeel_V4::getTextButtonFont(key, buttonHeight);
        return letterHeight > 0.0f ? own.withHeight(std::min(own.getHeight(), letterHeight)) : own;
    }
};

ShotKeys::ShotKeys(Host newHost) : host(std::move(newHost)), keyLook(std::make_unique<KeyLook>())
{
    for (size_t p = 0; p < pads.size(); ++p)
    {
        const auto shape = (motionlite::Shape)p;
        const auto key = juce::String::charToString(juce::CharacterFunctions::toUpperCase(shapeCharacters[p]));
        pads[p].setButtonText(shapeName(shape));
        pads[p].setTooltip(juce::String(padNames[p]) + " on the editor's stem: " + key + " (next bar), Shift+" + key
                           + " (now)");
        pads[p].setWantsKeyboardFocus(false);
        pads[p].onClick = [this, shape] {
            touched();
            press(shape, shifted(juce::ModifierKeys::currentModifiers.isShiftDown()));
        };
        addAndMakeVisible(pads[p]);
    }
    shorterButton.setButtonText(juce::String::fromUTF8("\xe2\x97\x82"));
    longerButton.setButtonText(juce::String::fromUTF8("\xe2\x96\xb8"));
    shorterButton.setTooltip("Shorter (-)");
    longerButton.setTooltip("Longer (+)");
    shorterButton.onClick = [this] {
        touched();
        shorter();
    };
    longerButton.onClick = [this] {
        touched();
        longer();
    };
    for (auto* key : {&shorterButton, &longerButton})
    {
        key->setWantsKeyboardFocus(false);
        addAndMakeVisible(key);
    }
    slowerButton.setButtonText(juce::String::fromUTF8("\xe2\x97\x82"));
    fasterButton.setButtonText(juce::String::fromUTF8("\xe2\x96\xb8"));
    slowerButton.setTooltip("Slower (Down)");
    fasterButton.setTooltip("Faster (Up)");
    slowerButton.onClick = [this] {
        touched();
        slower();
    };
    fasterButton.onClick = [this] {
        touched();
        faster();
    };
    for (auto* key : {&slowerButton, &fasterButton})
    {
        key->setWantsKeyboardFocus(false);
        addChildComponent(*key);
    }
    tempoLabel.setTooltip("The stem's tempo: Up faster, Down slower; Left reversed, Right forward");
    for (auto* label : {&lengthLabel, &tempoLabel, &noteLabel})
    {
        label->setJustificationType(juce::Justification::centred);
        label->setColour(juce::Label::textColourId, palette::text);
        addAndMakeVisible(label);
    }
    noteLabel.setColour(juce::Label::textColourId, palette::selected);
    captionLabel.setJustificationType(juce::Justification::centredLeft);
    captionLabel.setColour(juce::Label::textColourId, palette::textDim);
    captionLabel.setMinimumHorizontalScale(0.6f);
    addChildComponent(captionLabel);
    for (auto* key : keys())
        key->setLookAndFeel(keyLook.get());
    refresh();
}

juce::String ShotKeys::shapeName(motionlite::Shape shape, bool reversed)
{
    if (shape != motionlite::Shape::orbit)
        return padNames[(size_t)shape];
    return reversed ? "< O" : "O >";
}

juce::String ShotKeys::lengthName(double bars)
{
    return barsNumber(bars) + (bars > 1.0 ? " BARS" : " BAR");
}

juce::String ShotKeys::bareLength(double bars)
{
    return barsNumber(bars);
}

juce::String ShotKeys::speedName(a3t::NoteValue speed)
{
    return a3t::noteValueText(speed);
}

juce::String ShotKeys::speedName(std::optional<a3t::NoteValue> stemSpeed)
{
    return stemSpeed ? speedName(*stemSpeed) : juce::String("AUTO");
}

int ShotKeys::stemNow() const
{
    const auto stem = host.stem ? host.stem() : -1;
    return stem >= 0 && stem < DeckMotion::stems ? stem : -1;
}

// As the deck: a press goes into the shot engine; with 3D REC (or in the editor), a paused deck only places it, a
// playing one records the press that starts or arms a shot (one that stops the running shape or
// takes back an armed press would restart the stem or hit the taken slot) and that the queue took.
ShotKeys::Outcome ShotKeys::press(motionlite::Shape shape, bool shift)
{
    auto* motion = host.motion ? host.motion() : nullptr;
    const auto stem = stemNow();
    if (motion == nullptr || stem < 0)
        return Outcome::ignored;
    const bool hasDocument = host.document && host.document() != nullptr;
    const bool rec = host.recArmed && host.recArmed() && hasDocument;
    const bool editing = host.editing && host.editing() && hasDocument;
    const bool playing = host.playing && host.playing();
    const auto beat = host.beatNow ? host.beatNow() : shotrecorder::noBeat;
    const auto seed = (std::uint64_t)juce::Random::getSystemRandom().nextInt64();
    const auto lengthBars = motion->lengthBars(stem);
    const auto reversed = motion->reversed(stem);
    const auto speed = motion->speed(stem);

    if ((rec || editing) && !playing)
        return record(shotrecorder::eventAtPlayhead(stem, shape, beat, lengthBars, reversed, seed, quantize(), speed),
                      Outcome::placed);

    const bool startsAShot = motion->padState(stem, shape) == motionlite::PadState::idle;
    if (!motion->press(stem, shape, shift, seed))
        return Outcome::refused;
    if (!rec || !startsAShot)
    {
        // A track without a grid cannot be recorded into (its REC stays dark): the row says why, as
        // the deck's strip does.
        const bool noGrid = host.document && host.document() != nullptr && !std::isfinite(beat);
        setNote(noGrid ? "NO GRID" : juce::String());
        return Outcome::played;
    }
    return record(shotrecorder::eventForPress(stem, shape, shift, beat, lengthBars, reversed, seed, quantize(), speed),
                  Outcome::recorded);
}

ShotKeys::Outcome ShotKeys::record(const std::optional<stemevents::Event>& event, Outcome done)
{
    if (!event)
        return refuse(Outcome::noGrid, "NO GRID");
    auto* document = host.document();
    const auto placed = document->add(a3tadapter::toA3tShot(*event));
    if (placed.result == EventDocument::Add::occupied)
        return refuse(Outcome::slotTaken, "SLOT TAKEN");
    if (placed.result == EventDocument::Add::full)
        return refuse(Outcome::listFull, "LIST FULL");
    if (!placed.ok())
        return refuse(Outcome::ignored, juce::String(placed.error));
    if (done == Outcome::placed)
        document->select(placed.index);
    setNote({});
    if (onRecorded)
        onRecorded();
    return done;
}

ShotKeys::Outcome ShotKeys::refuse(Outcome outcome, const juce::String& note)
{
    setNote(note);
    return outcome;
}

bool ShotKeys::takeKey(const juce::KeyPress& key)
{
    if (host.typing && host.typing())
        return false;
    const auto modifiers = key.getModifiers();
    if (modifiers.isCommandDown() || modifiers.isAltDown())
        return false;
    // A key still held since its press is the keyboard's repeat: taken, not pressed again.
    if (held.count(key.getKeyCode()) > 0 && juce::KeyPress::isKeyCurrentlyDown(key.getKeyCode()))
        return true;
    if (!shapeKey(key) && !setKey(key))
        return false;
    held.insert(key.getKeyCode());
    return true;
}

bool ShotKeys::shapeKey(const juce::KeyPress& key)
{
    const auto character = juce::CharacterFunctions::toLowerCase(key.getTextCharacter());
    for (size_t p = 0; p < shapeCharacters.size(); ++p)
        if (character == shapeCharacters[p])
        {
            press((motionlite::Shape)p, shifted(key.getModifiers().isShiftDown()));
            return true;
        }
    return false;
}

bool ShotKeys::setKey(const juce::KeyPress& key)
{
    const auto character = key.getTextCharacter();
    const auto code = key.getKeyCode();
    if (character == '-')
        shorter();
    else if (character == '+')
        longer();
    else if (code == juce::KeyPress::leftKey)
        setReversed(true);
    else if (code == juce::KeyPress::rightKey)
        setReversed(false);
    else if (code == juce::KeyPress::upKey)
        faster();
    else if (code == juce::KeyPress::downKey)
        slower();
    else if (character >= '1' && character < '1' + DeckMotion::stems)
    {
        if (onStemKey)
            onStemKey((int)(character - '1'));
    }
    else
        return false;
    return true;
}

void ShotKeys::keysReleased()
{
    for (auto it = held.begin(); it != held.end();)
        it = juce::KeyPress::isKeyCurrentlyDown(*it) ? std::next(it) : held.erase(it);
}

void ShotKeys::shorter()
{
    if (auto* motion = host.motion ? host.motion() : nullptr; motion != nullptr && stemNow() >= 0)
        motion->lengthDown(stemNow());
    refresh();
}

void ShotKeys::longer()
{
    if (auto* motion = host.motion ? host.motion() : nullptr; motion != nullptr && stemNow() >= 0)
        motion->lengthUp(stemNow());
    refresh();
}

void ShotKeys::setReversed(bool reversed)
{
    if (auto* motion = host.motion ? host.motion() : nullptr; motion != nullptr && stemNow() >= 0)
        if (motion->reversed(stemNow()) != reversed)
            motion->setReversed(stemNow(), reversed);
    refresh();
}

void ShotKeys::faster()
{
    if (auto* motion = host.motion ? host.motion() : nullptr; motion != nullptr && stemNow() >= 0)
        motion->setSpeed(stemNow(), motionlite::steppedStemSpeed(motion->speed(stemNow()), steppedFrom, true));
    refresh();
}

void ShotKeys::slower()
{
    if (auto* motion = host.motion ? host.motion() : nullptr; motion != nullptr && stemNow() >= 0)
        motion->setSpeed(stemNow(), motionlite::steppedStemSpeed(motion->speed(stemNow()), steppedFrom, false));
    refresh();
}

bool ShotKeys::shifted(bool keyboardShift) const
{
    return host.shift ? host.shift(keyboardShift) : keyboardShift;
}

void ShotKeys::setTileGrid(int keyWidth, int keyHeight, int gap)
{
    tileKeyWidth = keyWidth;
    tileKeyHeight = keyHeight;
    tileGap = gap;
    slowerButton.setVisible(tiled());
    fasterButton.setVisible(tiled());
    showCaption();
    resized();
    repaint();
}

// Identity stays (name, place); the state is the face: idle plain, armed half lit, running in the
// stem's colour with its beat count, as the deck's pads.
void ShotKeys::refresh()
{
    auto* motion = host.motion ? host.motion() : nullptr;
    const auto stem = stemNow();
    const bool usable = motion != nullptr && stem >= 0;
    for (auto* key : {&pads[0], &pads[1], &pads[2], &pads[3], &shorterButton, &longerButton, &slowerButton, &fasterButton})
        key->setEnabled(usable);
    if (!usable)
        return;
    const auto colour = palette::stem(stem);
    const auto plain = getLookAndFeel().findColour(juce::TextButton::buttonColourId);
    const auto ink = getLookAndFeel().findColour(juce::TextButton::textColourOffId);
    for (int p = 0; p < shapeCount; ++p)
    {
        const auto shape = (motionlite::Shape)p;
        const auto state = motion->padState(stem, shape);
        auto& key = pads[(size_t)p];
        auto name = shapeName(shape, motion->reversed(stem));
        auto face = plain;
        auto text = ink;
        if (state == motionlite::PadState::armed)
            face = plain.interpolatedWith(colour, armedAlpha);
        else if (state == motionlite::PadState::running)
        {
            face = colour;
            text = colour.contrasting();
            if (const auto progress = motion->progress(stem))
                name << " " << progress->first << "/" << progress->second;
        }
        key.setColour(juce::TextButton::buttonColourId, face);
        key.setColour(juce::TextButton::textColourOffId, text);
        if (key.getButtonText() != name)
            key.setButtonText(name);
    }
    // The tile's steppers show the bare numbers (2026-12-12): no x, no BAR(S).
    lengthLabel.setText(tiled() ? bareLength(motion->lengthBars(stem)) : lengthName(motion->lengthBars(stem)),
                        juce::dontSendNotification);
    tempoLabel.setText(speedName(motion->speed(stem)), juce::dontSendNotification);
}

ShotKeys::~ShotKeys()
{
    for (auto* key : keys())
        key->setLookAndFeel(nullptr);
}

std::vector<juce::TextButton*> ShotKeys::keys()
{
    return {&pads[0], &pads[1], &pads[2], &pads[3], &shorterButton, &longerButton, &slowerButton, &fasterButton};
}

void ShotKeys::touched()
{
    if (onTouched)
        onTouched();
}

void ShotKeys::setActive(bool active)
{
    if (isActive == active)
        return;
    isActive = active;
    repaint();
}

void ShotKeys::setDeckRow(bool deck)
{
    if (isDeckRow == deck)
        return;
    isDeckRow = deck;
    showCaption();
    resized();
}

// A deck row's note (NO GRID, SLOT TAKEN) stands where its caption is, while it stands.
void ShotKeys::setNote(const juce::String& note)
{
    noteLabel.setText(note, juce::dontSendNotification);
    showCaption();
}

void ShotKeys::showCaption()
{
    const auto noting = noteLabel.getText().isNotEmpty();
    captionLabel.setVisible(isDeckRow && !tiled() && !noting);
    noteLabel.setVisible(!isDeckRow || noting);
    noteLabel.setColour(juce::Label::backgroundColourId, tiled() ? palette::key : juce::Colours::transparentBlack);
}

void ShotKeys::paint(juce::Graphics& g)
{
    if (!tiled())
        return g.fillAll(palette::panel);
    const auto bounds = getLocalBounds().toFloat();
    const auto corner = (float)tileGap;
    g.setColour(palette::panel);
    g.fillRoundedRectangle(bounds, corner);
    g.setColour(palette::outline);
    g.drawRoundedRectangle(bounds.reduced(0.5f), corner, 1.0f);
    g.setColour(palette::key); // the stepper is one key over two cells
    g.fillRoundedRectangle(stepperArea().toFloat(), corner * 0.8f);
}

// The length stepper's key: the bottom row over both columns.
juce::Rectangle<int> ShotKeys::stepperArea() const
{
    const auto top = tileGap + 3 * (tileKeyHeight + tileGap);
    return {tileGap, top, 2 * tileKeyWidth + tileGap, tileKeyHeight};
}

// SPEED's stepper: the third row over both columns (QUANTIZE, which stood beside it, is the header's).
juce::Rectangle<int> ShotKeys::speedArea() const
{
    return stepperArea().translated(0, -(tileKeyHeight + tileGap));
}

// Two columns of four rows of the one key size (see setTileGrid); the letters shrink to fit the narrowest word.
void ShotKeys::layoutTile()
{
    const auto cell = [this](int column, int row) {
        return juce::Rectangle<int>(tileGap + column * (tileKeyWidth + tileGap), tileGap + row * (tileKeyHeight + tileGap),
                                    tileKeyWidth, tileKeyHeight);
    };
    pads[(size_t)motionlite::Shape::ping].setBounds(cell(0, 0));
    pads[(size_t)motionlite::Shape::scat].setBounds(cell(1, 0));
    pads[(size_t)motionlite::Shape::orbit].setBounds(cell(0, 1));
    pads[(size_t)motionlite::Shape::rise].setBounds(cell(1, 1));
    const auto speed = steppercells::cellsFor(speedArea(), tileGap);
    slowerButton.setBounds(speed.less);
    fasterButton.setBounds(speed.more);
    tempoLabel.setBounds(speed.readout);
    const auto stepper = stepperArea();
    const auto length = steppercells::cellsFor(stepper, tileGap);
    shorterButton.setBounds(length.less);
    longerButton.setBounds(length.more);
    lengthLabel.setBounds(length.readout);
    noteLabel.setBounds(stepper);
    captionLabel.setBounds({});
    // The letters: as large as the widest word allows in a key (a shape's name is the longest).
    keyLook->letterHeight = 0.0f;
    const auto own = keyLook->getTextButtonFont(pads[0], tileKeyHeight);
    const auto widest = (float)juce::GlyphArrangement::getStringWidthInt(own, "CROSS")
                        + own.getHeight() * keyIndentShare;
    if (widest > (float)tileKeyWidth)
        keyLook->letterHeight = own.getHeight() * (float)tileKeyWidth / widest;
    const auto font = keyLook->getTextButtonFont(pads[0], tileKeyHeight);
    for (auto* label : {&lengthLabel, &tempoLabel, &noteLabel})
        label->setFont(font);
    for (auto* key : keys())
        key->repaint();
}

void ShotKeys::resized()
{
    if (tiled())
        return layoutTile();
    if (isDeckRow)
        return layoutDeckRow();
    auto area = getLocalBounds();
    const auto gap = juce::roundToInt((float)getHeight() * gapShare);
    area.reduce(gap, gap);
    const auto width = [this](float share) { return juce::roundToInt((float)getWidth() * share); };
    for (auto& key : pads)
    {
        key.setBounds(area.removeFromLeft(width(padShare)));
        area.removeFromLeft(gap);
    }
    area.removeFromLeft(gap);
    shorterButton.setBounds(area.removeFromLeft(width(smallShare)));
    lengthLabel.setBounds(area.removeFromLeft(width(labelShare)));
    longerButton.setBounds(area.removeFromLeft(width(smallShare)));
    area.removeFromLeft(gap);
    tempoLabel.setBounds(area.removeFromLeft(width(labelShare)));
    area.removeFromLeft(gap);
    noteLabel.setBounds(area);
    const auto font = juce::FontOptions((float)area.getHeight() * 0.55f);
    for (auto* label : {&lengthLabel, &tempoLabel, &noteLabel})
        label->setFont(font);
}

// A deck's own row: "3D EVENTS" (or the note) at the left, then every key and label as wide as its word
// (the widest length and tempo words), the room left over shared out alike. Where the words are wider
// than the row at V4's letters, the letters get smaller until they fit.
void ShotKeys::layoutDeckRow()
{
    auto area = getLocalBounds();
    const auto gap = std::max(1, juce::roundToInt((float)getHeight() * deckGapShare));
    area.reduce(gap, gap);
    // Deck B mirrored: its caption at the right end, its keys the tempo first.
    const auto captionWidth = juce::roundToInt((float)getWidth() * captionShare);
    const auto captionArea = mirrored ? area.removeFromRight(captionWidth) : area.removeFromLeft(captionWidth);
    for (auto* label : {&captionLabel, &noteLabel})
    {
        label->setFont(juce::FontOptions((float)area.getHeight() * captionFontShare));
        label->setBounds(captionArea);
    }
    if (mirrored)
        area.removeFromRight(gap);
    else
        area.removeFromLeft(gap);

    auto parts = deckRowParts();
    if (mirrored)
    {
        std::reverse(parts.begin(), parts.end());
        // The length keeps its own order: shorter at the left, longer at the right (the mockup's ◀ 4 BARS ▶).
        const auto at = [&parts](const juce::Component* c) {
            return std::find_if(parts.begin(), parts.end(), [c](const RowPart& p) { return p.component == c; });
        };
        std::iter_swap(at(&shorterButton), at(&longerButton));
    }
    const auto room = (float)(area.getWidth() - gap * ((int)parts.size() - 1));
    keyLook->letterHeight = 0.0f;
    const auto own = keyLook->getTextButtonFont(pads[0], area.getHeight());
    const auto wide = deckRowWidth(parts, own);
    if (wide > room) // width grows with the letters: this height fits
        keyLook->letterHeight = own.getHeight() * room / wide;
    const auto font = keyLook->getTextButtonFont(pads[0], area.getHeight());
    for (auto* label : {&lengthLabel, &tempoLabel})
        label->setFont(font);
    const auto scale = room / std::max(1.0f, deckRowWidth(parts, font));
    for (const auto& part : parts)
    {
        part.component->setBounds(area.removeFromLeft(juce::roundToInt(partWidth(part, font) * scale)));
        area.removeFromLeft(gap);
    }
}

// What a deck row holds left to right, each with the word it must show.
std::vector<ShotKeys::RowPart> ShotKeys::deckRowParts()
{
    std::vector<RowPart> parts;
    for (auto& key : pads)
        parts.push_back({&key, key.getButtonText(), true});
    parts.push_back({&shorterButton, shorterButton.getButtonText(), true});
    parts.push_back({&lengthLabel, lengthName(16.0), false});
    parts.push_back({&longerButton, longerButton.getButtonText(), true});
    parts.push_back({&tempoLabel, speedName(a3t::NoteValue::eightBars), false}); // the widest
    return parts;
}

// A part's width at these letters: its word, and a key's indents either side (LookAndFeel_V2's, with air)
// or a label's border.
float ShotKeys::partWidth(const RowPart& part, const juce::Font& font)
{
    const auto word = (float)juce::GlyphArrangement::getStringWidthInt(font, part.word);
    if (part.isKey)
        return word + font.getHeight() * keyIndentShare;
    const auto* label = dynamic_cast<const juce::Label*>(part.component);
    return word + (float)(label != nullptr ? label->getBorderSize().getLeftAndRight() : 0) + 1.0f;
}

float ShotKeys::deckRowWidth(const std::vector<RowPart>& parts, const juce::Font& font)
{
    float width = 0.0f;
    for (const auto& part : parts)
        width += partWidth(part, font);
    return width;
}

void ShotKeys::setMirrored(bool shouldMirror)
{
    if (mirrored == shouldMirror)
        return;
    mirrored = shouldMirror;
    resized();
}
