// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "EventPanel.h"

#include "Palette.h"
#include "StripModel.h"

#include <MotionLite.h>

#include <algorithm>
#include <cmath>

namespace
{
constexpr int rows = 10;
constexpr int stemBoxIdBase = 1, choiceIdBase = 1;
constexpr int shapeGroup = 11, directionGroup = 12;
// Shares of a row's height.
constexpr float gapShare = 0.14f;
constexpr float fontShare = 0.5f;
constexpr float headerFontShare = 0.58f;
constexpr float stemMarkShare = 0.18f;
constexpr float disabledAlpha = 0.35f; // as a disabled key draws // of the row height: the stem's colour bar beside the header

// StemDeck's pad names (OneShotKeys.cpp): ping is the pad CROSS, the file keeps "ping".
const char* const shapeNames[] = {"ORBIT", "CROSS", "RISE", "SCAT"};

// The grid of recorded points: a 1/4 note is a beat.
const char* const snapNames[] = {"1/4", "1/8", "1/16"};

const a3t::EventType addTypes[] = {a3t::EventType::shot, a3t::EventType::setpos, a3t::EventType::resetpos,
                                   a3t::EventType::setwidth, a3t::EventType::resetwidth};

juce::String typeName(a3t::EventType type)
{
    switch (type)
    {
    case a3t::EventType::shot: return "Shot";
    case a3t::EventType::setpos: return "Pos set";
    case a3t::EventType::resetpos: return "Pos reset";
    case a3t::EventType::setwidth: return "Width set";
    case a3t::EventType::resetwidth: return "Width reset";
    case a3t::EventType::unknown: break;
    }
    return "Unknown type";
}

// Whole numbers without a point, else up to three decimals.
juce::String numberText(double value)
{
    if (std::abs(value - std::round(value)) < 1e-9)
        return juce::String((long long)std::llround(value));
    auto text = juce::String(value, 3);
    while (text.endsWithChar('0'))
        text = text.dropLastCharacters(1);
    return text;
}

juce::String fractionText(double value)
{
    if (value == 0.25)
        return "1/4";
    if (value == 0.5)
        return "1/2";
    return numberText(value);
}

// -180 <= azimuth < 180, as StemDeck keeps a stem's home.
double wrapDegrees(double degrees)
{
    return degrees - 360.0 * std::floor((degrees + 180.0) / 360.0);
}

template <typename Point>
juce::String pathText(const std::vector<Point>& path)
{
    if (path.empty())
        return "none";
    return juce::String((int)path.size()) + (path.size() == 1 ? " point, " : " points, ")
           + numberText(path.back().beatOffset) + " beats";
}

motionlite::Shape toMotion(a3t::Shape shape)
{
    return static_cast<motionlite::Shape>(shape); // the same four, in the same order
}

a3t::Shape toFormat(motionlite::Shape shape)
{
    return static_cast<a3t::Shape>(shape);
}

std::vector<double> stepsFrom(double start, double (*down)(double), double (*up)(double))
{
    auto value = start;
    while (down(value) != value)
        value = down(value);
    std::vector<double> steps{value};
    while (up(value) != value)
        steps.push_back(value = up(value));
    return steps;
}

void fillChoices(juce::ComboBox& box, const std::vector<double>& values, const juce::String& prefix,
                 const juce::String& suffix)
{
    for (size_t i = 0; i < values.size(); ++i)
        box.addItem(prefix + fractionText(values[i]) + suffix, choiceIdBase + (int)i);
}

int choiceId(const std::vector<double>& values, double value)
{
    for (size_t i = 0; i < values.size(); ++i)
        if (values[i] == value)
            return choiceIdBase + (int)i;
    return 0;
}

// Lays `parts` side by side in `row`, each as wide as its weight says.
void layRow(juce::Rectangle<int> row, std::initializer_list<std::pair<juce::Component*, float>> parts, int gap)
{
    float total = 0.0f;
    for (const auto& part : parts)
        total += part.second;
    const auto width = (float)(row.getWidth() - gap * ((int)parts.size() - 1));
    for (const auto& [component, weight] : parts)
    {
        const auto w = juce::roundToInt(width * weight / total);
        if (component != nullptr)
            component->setBounds(row.removeFromLeft(w));
        else
            row.removeFromLeft(w);
        row.removeFromLeft(gap);
    }
}
} // namespace

std::vector<double> EventPanel::lengthChoices()
{
    return stepsFrom(motionlite::validLength(0.0), motionlite::shorterLength, motionlite::longerLength);
}

std::vector<double> EventPanel::speedChoices()
{
    return stepsFrom(motionlite::defaultSpeed, motionlite::slowerSpeed, motionlite::fasterSpeed);
}

std::vector<double> EventPanel::snapChoices()
{
    return {1.0, 0.5, 0.25};
}

EventPanel::EventPanel()
{
    header.setColour(juce::Label::textColourId, palette::text);
    noticeLabel.setColour(juce::Label::textColourId, palette::selected);
    for (auto* caption : {&stemCaption, &beatCaption, &shapeCaption, &lengthCaption, &tempoCaption, &seedCaption,
                          &azimuthCaption, &elevationCaption, &widthCaption, &pathCaption, &barLabel, &originLabel})
        caption->setColour(juce::Label::textColourId, palette::textDim);
    for (auto* value : {&seedLabel, &pathLabel})
        value->setColour(juce::Label::textColourId, palette::text);

    // Typed values sit in a well, so they read as fields.
    for (auto* field : {&beatField, &azimuthField, &elevationField, &widthField})
    {
        field->setEditable(true, true, false);
        field->setColour(juce::Label::textColourId, palette::text);
        field->setColour(juce::Label::backgroundColourId, palette::background);
        field->setColour(juce::Label::outlineColourId, palette::outline);
        field->setJustificationType(juce::Justification::centred);
    }
    beatField.onTextChange = [this] { enterBeat(beatField.getText()); };
    azimuthField.onTextChange = [this] { enterAzimuth(azimuthField.getText()); };
    elevationField.onTextChange = [this] { enterElevation(elevationField.getText()); };
    widthField.onTextChange = [this] { enterWidth(widthField.getText()); };

    for (int s = 0; s < a3t::numStems; ++s)
        stemBox.addItem(rowName(s + 1), stemBoxIdBase + s);
    stemBox.onChange = [this] { chooseStem(stemBox.getSelectedId() - stemBoxIdBase); };

    barBack.onClick = [this] { nudge(-(double)beatsPerBar); };
    beatBack.onClick = [this] { nudge(-1.0); };
    beatForward.onClick = [this] { nudge(1.0); };
    barForward.onClick = [this] { nudge((double)beatsPerBar); };
    activeToggle.onClick = [this] { setActive(activeToggle.getToggleState()); };

    for (int i = 0; i < 4; ++i)
    {
        shapeButtons[i].setButtonText(shapeNames[i]);
        shapeButtons[i].setRadioGroupId(shapeGroup);
        shapeButtons[i].onClick = [this, i] { chooseShape((a3t::Shape)i); };
    }
    for (auto* button : {&forwardButton, &reverseButton})
        button->setRadioGroupId(directionGroup);
    for (auto& button : shapeButtons)
        button.setColour(juce::TextButton::buttonOnColourId, palette::selected);
    for (auto* button : {&forwardButton, &reverseButton})
        button->setColour(juce::TextButton::buttonOnColourId, palette::selected);

    shorterButton.onClick = [this] { pressShotKey(stemevents::ShotKey::shorter); };
    longerButton.onClick = [this] { pressShotKey(stemevents::ShotKey::longer); };
    slowerButton.onClick = [this] { pressShotKey(stemevents::ShotKey::slower); };
    fasterButton.onClick = [this] { pressShotKey(stemevents::ShotKey::faster); };
    forwardButton.onClick = [this] { pressShotKey(stemevents::ShotKey::forward); };
    reverseButton.onClick = [this] { pressShotKey(stemevents::ShotKey::reverse); };
    fillChoices(barsBox, lengthChoices(), {}, " bar");
    fillChoices(speedBox, speedChoices(), "x", {});
    barsBox.onChange = [this] { chooseBars(lengthChoices()[(size_t)(barsBox.getSelectedId() - choiceIdBase)]); };
    speedBox.onChange = [this] { chooseSpeed(speedChoices()[(size_t)(speedBox.getSelectedId() - choiceIdBase)]); };
    newSeedButton.onClick = [this] { pressNewSeed(); };

    deletePathButton.onClick = [this] { pressDeletePath(); };
    deleteEventButton.onClick = [this] { pressDeleteEvent(); };
    undoButton.onClick = [this] { pressUndo(); };
    redoButton.onClick = [this] { pressRedo(); };
    recButton.setColour(juce::TextButton::buttonColourId, palette::recIdle);
    recButton.setColour(juce::TextButton::textColourOffId, palette::recIdleText);
    recButton.setColour(juce::TextButton::buttonOnColourId, palette::rec);
    recButton.setColour(juce::TextButton::textColourOnId, juce::Colours::white);
    recButton.onClick = [this] { pressRec(); };
    snapButton.setColour(juce::TextButton::buttonOnColourId, palette::selected);
    snapButton.setColour(juce::TextButton::textColourOnId, palette::background);
    snapButton.onClick = [this] { chooseSnap(snapDivision() ? std::nullopt : std::optional<double>(snapChoices()[(size_t)(snapBox.getSelectedId() - choiceIdBase)])); };
    for (size_t i = 0; i < snapChoices().size(); ++i)
        snapBox.addItem(snapNames[i], choiceIdBase + (int)i);
    snapBox.setSelectedId(choiceIdBase + (int)snapChoices().size() - 1, juce::dontSendNotification); // 1/16
    snapBox.onChange = [this] { chooseSnap(snapChoices()[(size_t)(snapBox.getSelectedId() - choiceIdBase)]); };
    recWidthCaption.setColour(juce::Label::textColourId, palette::textDim);
    widthSlider.setRange(a3t::minWidthDegrees, a3t::maxWidthDegrees, 1.0);
    widthSlider.setTextValueSuffix(juce::String::fromUTF8("\xc2\xb0"));
    widthSlider.setValue(a3t::defaultWidthDegrees, juce::dontSendNotification);
    widthSlider.setColour(juce::Slider::trackColourId, palette::rec);
    widthSlider.setColour(juce::Slider::thumbColourId, palette::text);
    widthSlider.onDragStart = [this] { dragWidth(Gesture::begin, widthSlider.getValue()); };
    widthSlider.onValueChange = [this] {
        if (draggingWidth)
            dragWidth(Gesture::move, widthSlider.getValue());
    };
    widthSlider.onDragEnd = [this] { dragWidth(Gesture::end, widthSlider.getValue()); };

    for (int i = 0; i < 5; ++i)
    {
        addButtons[i].setButtonText("+ " + typeName(addTypes[i]));
        addButtons[i].onClick = [this, i] { pressAdd(addTypes[i]); };
    }

    for (auto* c : std::initializer_list<juce::Component*>{
             &header, &noticeLabel, &stemCaption, &stemBox, &activeToggle, &originLabel, &beatCaption, &beatField,
             &barLabel, &barBack, &beatBack, &beatForward, &barForward, &shapeCaption, &lengthCaption, &shorterButton,
             &barsBox, &longerButton, &tempoCaption, &slowerButton, &speedBox, &fasterButton, &forwardButton,
             &reverseButton, &seedCaption, &seedLabel, &newSeedButton, &azimuthCaption, &azimuthField,
             &elevationCaption, &elevationField, &widthCaption, &widthField, &pathCaption, &pathLabel,
             &deletePathButton, &deleteEventButton, &undoButton, &redoButton, &recButton, &snapButton, &snapBox,
             &recWidthCaption, &widthSlider})
        addAndMakeVisible(c);
    for (auto& button : shapeButtons)
        addAndMakeVisible(button);
    for (auto& button : addButtons)
        addAndMakeVisible(button);
    refresh();
}

void EventPanel::setDocument(EventDocument* newDocument, bool hasGrid)
{
    document = newDocument;
    grid = hasGrid;
    lastNotice = {};
    refresh();
}

void EventPanel::setPlayheadBeat(std::optional<double> beat)
{
    playheadBeat = beat;
}

void EventPanel::setBeatsPerBar(int perBar)
{
    beatsPerBar = perBar >= 1 && perBar <= 32 ? perBar : 4;
    refresh();
}

juce::String EventPanel::reason() const
{
    if (document == nullptr)
        return "No track open.";
    if (!grid)
        return "This file has no beat grid: events are placed in beats, so they cannot be edited here.";
    return {};
}

bool EventPanel::canAdd() const
{
    return reason().isEmpty();
}

const a3t::Event* EventPanel::selectedEvent() const
{
    if (document == nullptr || document->selected() < 0)
        return nullptr;
    return &document->events()[(size_t)document->selected()];
}

bool EventPanel::canEdit() const
{
    const auto* event = selectedEvent();
    return canAdd() && event != nullptr && event->type != a3t::EventType::unknown;
}

void EventPanel::refresh()
{
    if (const auto* event = selectedEvent())
        stem = event->stem;
    showFields();
    showAvailability();
    resized();
    repaint();
}

void EventPanel::showFields()
{
    const auto* event = selectedEvent();
    noticeLabel.setText(reason().isNotEmpty() ? reason() : lastNotice, juce::dontSendNotification);
    stemBox.setSelectedId(stemBoxIdBase + stem, juce::dontSendNotification);
    if (event == nullptr)
    {
        header.setText(canAdd() ? "No event selected: click a marker in the strip, or add one at the playhead"
                                : "No event",
                       juce::dontSendNotification);
        for (auto* label : {&beatField, &barLabel, &originLabel})
            label->setText({}, juce::dontSendNotification);
        a3t::Event none;
        none.type = a3t::EventType::unknown;
        showShot(none);
        showDirection(none);
        showWidth(none);
        return;
    }
    header.setText(rowName(event->stem + 1) + "  ·  " + typeName(event->type) + "  ·  beat " + numberText(event->beat),
                   juce::dontSendNotification);
    beatField.setText(numberText(event->beat), juce::dontSendNotification);
    const auto whole = (long long)std::floor(event->beat + 1e-9);
    const auto bar = (long long)std::floor((double)whole / beatsPerBar);
    barLabel.setText("bar " + juce::String(bar + 1) + "." + juce::String(whole - bar * beatsPerBar + 1),
                     juce::dontSendNotification);
    originLabel.setText(event->origin == a3t::Origin::prepared ? "prepared" : "hand", juce::dontSendNotification);
    activeToggle.setToggleState(event->active, juce::dontSendNotification);
    showShot(*event);
    showDirection(*event);
    showWidth(*event);
}

void EventPanel::showShot(const a3t::Event& event)
{
    const auto shown = selectedEvent() != nullptr && event.type == a3t::EventType::shot;
    for (auto& button : shapeButtons)
        button.setVisible(shown);
    for (auto* c : std::initializer_list<juce::Component*>{&shapeCaption, &lengthCaption, &shorterButton, &barsBox,
                                                           &longerButton, &tempoCaption, &slowerButton, &speedBox,
                                                           &fasterButton, &forwardButton, &reverseButton,
                                                           &seedCaption, &seedLabel, &newSeedButton})
        c->setVisible(shown);
    if (!shown)
        return;
    shapeButtons[(int)event.shape].setToggleState(true, juce::dontSendNotification);
    barsBox.setSelectedId(choiceId(lengthChoices(), event.bars), juce::dontSendNotification);
    speedBox.setSelectedId(choiceId(speedChoices(), event.speed), juce::dontSendNotification);
    (event.reversed ? reverseButton : forwardButton).setToggleState(true, juce::dontSendNotification);
    seedLabel.setText(juce::String(event.seed), juce::dontSendNotification);
}

void EventPanel::showDirection(const a3t::Event& event)
{
    const auto shown = event.type == a3t::EventType::setpos;
    for (auto* c : std::initializer_list<juce::Component*>{&azimuthCaption, &azimuthField, &elevationCaption,
                                                           &elevationField})
        c->setVisible(shown);
    azimuthField.setText(numberText(event.azimuth), juce::dontSendNotification);
    elevationField.setText(numberText(event.elevation), juce::dontSendNotification);
}

void EventPanel::showWidth(const a3t::Event& event)
{
    const auto isWidth = event.type == a3t::EventType::setwidth;
    const auto hasPath = isWidth || event.type == a3t::EventType::setpos;
    widthCaption.setVisible(isWidth);
    widthField.setVisible(isWidth);
    widthField.setText(numberText(event.width), juce::dontSendNotification);
    for (auto* c : std::initializer_list<juce::Component*>{&pathCaption, &pathLabel, &deletePathButton})
        c->setVisible(hasPath);
    pathLabel.setText(isWidth ? pathText(event.widthPath) : pathText(event.path), juce::dontSendNotification);
    deletePathButton.setEnabled(!(isWidth ? event.widthPath.empty() : event.path.empty()));
}

void EventPanel::showAvailability()
{
    const auto editable = canEdit();
    for (auto* c : std::initializer_list<juce::Component*>{
             &beatField, &barBack, &beatBack, &beatForward, &barForward, &activeToggle, &shorterButton, &longerButton,
             &barsBox, &slowerButton, &fasterButton, &speedBox, &forwardButton, &reverseButton, &newSeedButton,
             &azimuthField, &elevationField, &widthField, &deleteEventButton})
        c->setEnabled(editable);
    for (auto& button : shapeButtons)
        button.setEnabled(editable);
    if (!editable)
        deletePathButton.setEnabled(false);
    for (auto* label : {&beatField, &azimuthField, &elevationField, &widthField})
        label->setEditable(editable, editable, false);
    stemBox.setEnabled(canAdd());
    for (auto& button : addButtons)
        button.setEnabled(canAdd());
    if (!canAdd() && recArmed())
        setRecArmed(false);
    recButton.setEnabled(canAdd());
    showWidthSliderEnabled(canAdd() && recArmed());
    undoButton.setEnabled(canAdd() && document->canUndo());
    redoButton.setEnabled(canAdd() && document->canRedo());
    // Without a selection only the stem (where to add) and the add keys remain.
    const auto shown = selectedEvent() != nullptr;
    for (auto* c : std::initializer_list<juce::Component*>{&activeToggle, &originLabel, &beatCaption, &beatField,
                                                           &barLabel, &barBack, &beatBack, &beatForward, &barForward,
                                                           &deleteEventButton})
        c->setVisible(shown);
}

juce::String EventPanel::shownText(Field field) const
{
    switch (field)
    {
    case Field::header: return header.getText();
    case Field::beat: return beatField.getText();
    case Field::bar: return barLabel.getText();
    case Field::origin: return originLabel.getText();
    case Field::shape:
        for (const auto& button : shapeButtons)
            if (button.getToggleState())
                return button.getButtonText();
        return {};
    case Field::bars: return barsBox.getText();
    case Field::speed: return speedBox.getText();
    case Field::direction: return reverseButton.getToggleState() ? "Reverse" : "Forward";
    case Field::seed: return seedLabel.getText();
    case Field::azimuth: return azimuthField.getText();
    case Field::elevation: return elevationField.getText();
    case Field::width: return widthField.getText();
    case Field::path: return pathLabel.getText();
    }
    return {};
}

bool EventPanel::isShown(Field field) const
{
    switch (field)
    {
    case Field::shape: return shapeButtons[0].isVisible();
    case Field::bars: return barsBox.isVisible();
    case Field::speed: return speedBox.isVisible();
    case Field::direction: return forwardButton.isVisible();
    case Field::seed: return seedLabel.isVisible();
    case Field::azimuth: return azimuthField.isVisible();
    case Field::elevation: return elevationField.isVisible();
    case Field::width: return widthField.isVisible();
    case Field::path: return pathLabel.isVisible();
    case Field::header:
    case Field::beat:
    case Field::bar:
    case Field::origin: return true;
    }
    return false;
}

void EventPanel::refuse(const juce::String& why)
{
    lastNotice = why;
    refresh();
}

void EventPanel::finish(const EventDocument::Edit& result)
{
    if (!result.ok())
        return refuse(result.error);
    lastNotice = {};
    refresh();
    if (onEdited)
        onEdited();
}

void EventPanel::edit(const std::function<void(a3t::Event&)>& change)
{
    if (!canEdit())
        return;
    const auto& original = *selectedEvent();
    auto changed = original;
    change(changed);
    if (changed == original)
        return refresh(); // a clamped key, or the value it already had: no step
    changed.origin = a3t::Origin::hand;
    finish(document->replaceEvent(document->selected(), std::move(changed)));
}

std::optional<double> EventPanel::numberIn(const juce::String& text)
{
    const auto trimmed = text.trim();
    if (trimmed.isEmpty() || !trimmed.containsOnly("0123456789.-+eE"))
    {
        refuse("Not a number: " + trimmed);
        return std::nullopt;
    }
    const auto value = trimmed.getDoubleValue();
    if (!std::isfinite(value))
    {
        refuse("Not a number: " + trimmed);
        return std::nullopt;
    }
    return value;
}

void EventPanel::chooseStem(int stemIndex)
{
    if (stemIndex < 0 || stemIndex >= a3t::numStems || !canAdd())
        return;
    if (!canEdit())
    {
        stem = stemIndex;
        return refresh();
    }
    edit([stemIndex](a3t::Event& e) { e.stem = stemIndex; });
}

void EventPanel::enterBeat(const juce::String& text)
{
    if (!canEdit())
        return;
    if (const auto beat = numberIn(text))
        edit([beat](a3t::Event& e) { e.beat = *beat; });
}

void EventPanel::nudge(double beats)
{
    edit([beats](a3t::Event& e) { e.beat += beats; });
}

void EventPanel::setActive(bool active)
{
    edit([active](a3t::Event& e) { e.active = active; });
}

void EventPanel::chooseShape(a3t::Shape shape)
{
    edit([shape](a3t::Event& e) { e.shape = shape; });
}

void EventPanel::pressShotKey(stemevents::ShotKey key)
{
    edit([key](a3t::Event& e) {
        const auto shot = stemevents::afterKey({toMotion(e.shape), e.bars, e.reversed, e.speed}, key);
        e.shape = toFormat(shot.shape);
        e.bars = shot.lengthBars;
        e.reversed = shot.reversed;
        e.speed = shot.speed;
    });
}

void EventPanel::chooseBars(double bars)
{
    edit([bars](a3t::Event& e) { e.bars = bars; });
}

void EventPanel::chooseSpeed(double speed)
{
    edit([speed](a3t::Event& e) { e.speed = speed; });
}

void EventPanel::pressNewSeed()
{
    edit([](a3t::Event& e) {
        auto& random = juce::Random::getSystemRandom();
        std::uint64_t seed = 0;
        while (seed == 0 || seed == e.seed)
            seed = (std::uint64_t)random.nextInt64();
        e.seed = seed;
    });
}

void EventPanel::enterAzimuth(const juce::String& text)
{
    if (!canEdit())
        return;
    if (const auto value = numberIn(text))
        edit([value](a3t::Event& e) { e.azimuth = wrapDegrees(*value); });
}

void EventPanel::enterElevation(const juce::String& text)
{
    if (!canEdit())
        return;
    if (const auto value = numberIn(text))
        edit([value](a3t::Event& e) { e.elevation = juce::jlimit(-90.0, 90.0, *value); });
}

void EventPanel::enterWidth(const juce::String& text)
{
    if (!canEdit())
        return;
    if (const auto value = numberIn(text))
        edit([value](a3t::Event& e) { e.width = juce::jlimit(a3t::minWidthDegrees, a3t::maxWidthDegrees, *value); });
}

void EventPanel::pressDeletePath()
{
    edit([](a3t::Event& e) {
        if (e.type == a3t::EventType::setwidth)
            e.widthPath.clear();
        else
            e.path.clear();
    });
}

void EventPanel::pressDeleteEvent()
{
    if (!canEdit())
        return;
    finish(document->eraseEvent(document->selected()));
}

a3t::Event EventPanel::newEventAtPlayhead(a3t::EventType type) const
{
    a3t::Event event;
    event.type = type;
    event.stem = stem;
    // As StemDeck places an event while the deck stands (EventRecorder's eventAtPlayhead with
    // quantize): on the nearest beat, never before the first.
    event.beat = std::max(0.0, std::round(*playheadBeat));
    event.origin = a3t::Origin::hand;
    const auto pose = a3t::poseAt(document->events(), stem, event.beat, {});
    event.azimuth = pose.azimuth;
    event.elevation = pose.elevation;
    event.width = pose.width;
    event.seed = (std::uint64_t)juce::Random::getSystemRandom().nextInt64();
    return event;
}

void EventPanel::pressAdd(a3t::EventType type)
{
    if (!canAdd())
        return;
    if (!playheadBeat)
        return refuse("No playhead beat to add at");
    const auto result = document->insertEvent(newEventAtPlayhead(type));
    if (result.ok())
        document->select(result.index);
    finish(result);
}

void EventPanel::pressUndo()
{
    if (!canAdd() || !document->undo())
        return;
    lastNotice = {};
    refresh();
    if (onEdited)
        onEdited();
}

void EventPanel::pressRedo()
{
    if (!canAdd() || !document->redo())
        return;
    lastNotice = {};
    refresh();
    if (onEdited)
        onEdited();
}

// A slider draws the same enabled or not; dimmed, it does not look like it would record.
void EventPanel::showWidthSliderEnabled(bool enabled)
{
    widthSlider.setEnabled(enabled);
    widthSlider.setAlpha(enabled ? 1.0f : disabledAlpha);
}

void EventPanel::pressRec()
{
    setRecArmed(!recArmed());
}

void EventPanel::setRecArmed(bool armed)
{
    armed = armed && canAdd();
    if (armed == recArmed())
        return;
    recButton.setToggleState(armed, juce::dontSendNotification);
    showWidthSliderEnabled(armed);
    if (onRecChanged)
        onRecChanged(armed);
}

std::optional<double> EventPanel::snapDivision() const
{
    if (!snapButton.getToggleState())
        return std::nullopt;
    return snapChoices()[(size_t)(snapBox.getSelectedId() - choiceIdBase)];
}

void EventPanel::chooseSnap(std::optional<double> division)
{
    if (division)
    {
        const auto choices = snapChoices();
        const auto found = std::find(choices.begin(), choices.end(), *division);
        if (found == choices.end())
            return;
        snapBox.setSelectedId(choiceIdBase + (int)(found - choices.begin()), juce::dontSendNotification);
    }
    snapButton.setToggleState(division.has_value(), juce::dontSendNotification);
    if (onSnapChanged)
        onSnapChanged(division);
}

void EventPanel::setShownWidth(double width)
{
    if (!draggingWidth)
        widthSlider.setValue(width, juce::dontSendNotification);
}

void EventPanel::dragWidth(Gesture gesture, double width)
{
    if (!recArmed())
        return;
    if (gesture == Gesture::begin)
        draggingWidth = true;
    else if (!draggingWidth)
        return;
    if (gesture == Gesture::end)
        draggingWidth = false;
    if (onWidthGesture)
        onWidthGesture(gesture, width);
}

void EventPanel::showNotice(const juce::String& text)
{
    lastNotice = text;
    refresh();
}

void EventPanel::paint(juce::Graphics& g)
{
    g.fillAll(palette::panel);
    if (selectedEvent() == nullptr)
        return;
    // The stem's identity beside the header: its colour, as in the strip and the sphere.
    const auto line = header.getBounds().toFloat();
    const auto mark = line.getHeight() * stemMarkShare;
    g.setColour(palette::stem(stem));
    g.fillRect(line.withX(line.getX() - mark * 2.0f).withWidth(mark));
}

void EventPanel::resized()
{
    auto area = getLocalBounds();
    const auto line = getHeight() / rows;
    const auto gap = juce::jmax(2, juce::roundToInt((float)line * gapShare));
    area.reduce(gap * 2, gap);
    const auto font = juce::FontOptions((float)line * fontShare);
    for (auto* label : {&stemCaption, &beatCaption, &shapeCaption, &lengthCaption, &tempoCaption, &seedCaption,
                        &azimuthCaption, &elevationCaption, &widthCaption, &pathCaption, &barLabel, &originLabel,
                        &seedLabel, &pathLabel, &beatField, &azimuthField, &elevationField, &widthField, &noticeLabel,
                        &recWidthCaption})
        label->setFont(font);
    header.setFont(juce::FontOptions((float)line * headerFontShare, juce::Font::bold));

    const auto next = [&] { return area.removeFromTop(line).reduced(0, gap / 2); };
    header.setBounds(next().withTrimmedLeft(gap * 2));
    noticeLabel.setBounds(next());
    layRow(next(), {{&stemCaption, 1.0f}, {&stemBox, 2.0f}, {&activeToggle, 1.5f}, {nullptr, 0.5f}, {&originLabel, 1.5f}},
           gap);
    layRow(next(),
           {{&beatCaption, 1.0f}, {&beatField, 1.4f}, {&barLabel, 1.2f}, {&barBack, 1.0f}, {&beatBack, 0.8f},
            {&beatForward, 0.8f}, {&barForward, 1.0f}},
           gap);

    const auto typeRow1 = next(), typeRow2 = next(), typeRow3 = next();
    layRow(typeRow1, {{&shapeCaption, 1.0f}, {&shapeButtons[0], 1.0f}, {&shapeButtons[1], 1.0f},
                      {&shapeButtons[2], 1.0f}, {&shapeButtons[3], 1.0f}},
           gap);
    layRow(typeRow2, {{&lengthCaption, 1.0f}, {&shorterButton, 1.0f}, {&barsBox, 1.1f}, {&longerButton, 1.0f},
                      {&tempoCaption, 1.0f}, {&slowerButton, 1.0f}, {&speedBox, 1.0f}, {&fasterButton, 1.0f}},
           gap);
    layRow(typeRow3, {{nullptr, 1.0f}, {&forwardButton, 1.0f}, {&reverseButton, 1.0f}, {&seedCaption, 0.7f},
                      {&seedLabel, 2.0f}, {&newSeedButton, 1.1f}},
           gap);
    // A setpos or setwidth uses the same rows as a shot; only one set is visible.
    layRow(typeRow1, {{&azimuthCaption, 1.0f}, {&azimuthField, 1.0f}, {&elevationCaption, 1.0f},
                      {&elevationField, 1.0f}, {nullptr, 1.0f}},
           gap);
    layRow(typeRow1, {{&widthCaption, 1.0f}, {&widthField, 1.0f}, {nullptr, 3.0f}}, gap);
    layRow(typeRow2, {{&pathCaption, 1.0f}, {&pathLabel, 2.5f}, {&deletePathButton, 1.2f}, {nullptr, 0.3f}}, gap);

    layRow(next(), {{&recButton, 1.4f}, {&snapButton, 0.8f}, {&snapBox, 0.8f}, {nullptr, 0.2f}, {&recWidthCaption, 0.7f},
                    {&widthSlider, 2.6f}},
           gap);
    widthSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, line * 2, line - gap);
    layRow(next(), {{&deleteEventButton, 1.4f}, {nullptr, 1.6f}, {&undoButton, 1.0f}, {&redoButton, 1.0f}}, gap);
    layRow(next(), {{&addButtons[0], 1.0f}, {&addButtons[1], 1.0f}, {&addButtons[2], 1.0f}, {&addButtons[3], 1.0f},
                    {&addButtons[4], 1.0f}},
           gap);
}
