// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "EventDocument.h"

#include <StemEvents.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <optional>
#include <vector>

// The editor of the selected event: its stem, beat, ACTIVE and origin, and per type the shot (shape,
// length, tempo, direction, seed), the start direction or the width, and the path. Adds any type at
// the playhead and deletes an event or its path; Undo and Redo. Every edit goes through the
// EventDocument, which refuses what the format or StemDeck refuse; a refusal is shown, nothing
// changes. The values and steps are StemDeck's (motionlite, stemevents), and an edit makes the
// event a hand one, as StemDeck's own edits do. Without a track or a beat grid nothing edits and the
// panel says why: events are in beats, and there is no silent fallback to seconds.
// The REC row arms 3D REC (red when armed), turns snapping of recorded points on the grid on or off
// (1/4, 1/8, 1/16; off by default), and holds the width slider REC records a width path with. The
// panel only says what was chosen; SphereRec in the window records.
class EventPanel : public juce::Component
{
public:
    enum class Field
    {
        header,
        beat,
        bar,
        origin,
        shape,
        bars,
        speed,
        direction,
        seed,
        azimuth,
        elevation,
        width,
        path
    };

    EventPanel();

    // nullptr: no track. The document outlives the panel's use of it (the window owns both).
    void setDocument(EventDocument*, bool hasGrid);
    void setPlayheadBeat(std::optional<double>);
    void setBeatsPerBar(int);
    // Shows the document's selection again (after a selection or an edit made elsewhere).
    void refresh();

    // After every edit the panel made in the document.
    std::function<void()> onEdited;

    // Why nothing can be edited (no track, no grid); empty when the panel works.
    juce::String reason() const;
    // The last refused edit; cleared by the next accepted one.
    juce::String notice() const { return lastNotice; }
    bool canAdd() const;
    bool canEdit() const;
    // The stem the panel shows: the selected event's, else the one chosen for adding.
    int shownStem() const { return stem; }

    juce::String shownText(Field) const;
    bool isShown(Field) const;
    juce::Rectangle<int> reasonArea() const { return noticeLabel.getBounds(); }

    // What the controls do, callable from a test.
    void chooseStem(int stemIndex);
    void enterBeat(const juce::String&);
    void nudge(double beats);
    void setActive(bool);
    void chooseShape(a3t::Shape);
    void pressShotKey(stemevents::ShotKey);
    void chooseBars(double);
    void chooseSpeed(double);
    void pressNewSeed();
    void enterAzimuth(const juce::String&);
    void enterElevation(const juce::String&);
    void enterWidth(const juce::String&);
    void pressDeletePath();
    void pressDeleteEvent();
    void pressAdd(a3t::EventType);
    void pressUndo();
    void pressRedo();

    // 3D REC and its snap; the division in beats (1/4 note = 1 beat), nullopt: free.
    bool recArmed() const { return recButton.getToggleState(); }
    void pressRec();
    void setRecArmed(bool);
    std::optional<double> snapDivision() const;
    void chooseSnap(std::optional<double> divisionBeats);
    static std::vector<double> snapChoices(); // 1/4, 1/8, 1/16 in beats
    juce::Rectangle<int> recArea() const { return recButton.getBounds(); }
    std::function<void(bool armed)> onRecChanged;
    std::function<void(std::optional<double>)> onSnapChanged;

    // The width slider, a REC control: a drag is one gesture (begin, moves, end) of widths.
    enum class Gesture
    {
        begin,
        move,
        end
    };
    std::function<void(Gesture, double width)> onWidthGesture;
    // The shown stem's width at the playhead, while nobody drags the slider.
    void setShownWidth(double);
    void dragWidth(Gesture, double width); // what the slider does, callable from a test
    // A message from elsewhere (REC stopped at a limit, a refused save), shown as a refusal is.
    void showNotice(const juce::String&);

    // StemDeck's one-shot lengths (bars) and tempo steps, shortest first.
    static std::vector<double> lengthChoices();
    static std::vector<double> speedChoices();

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    const a3t::Event* selectedEvent() const;
    void edit(const std::function<void(a3t::Event&)>& change);
    void finish(const EventDocument::Edit&);
    void refuse(const juce::String&);
    void showFields();
    void showShot(const a3t::Event&);
    void showDirection(const a3t::Event&);
    void showWidth(const a3t::Event&);
    void showAvailability();
    void showWidthSliderEnabled(bool);
    std::optional<double> numberIn(const juce::String&);
    a3t::Event newEventAtPlayhead(a3t::EventType) const;

    EventDocument* document = nullptr;
    bool grid = false;
    std::optional<double> playheadBeat;
    int beatsPerBar = 4;
    int stem = 0;
    juce::String lastNotice;

    juce::Label header, noticeLabel;
    juce::Label stemCaption{{}, "Stem"}, beatCaption{{}, "Beat"};
    juce::ComboBox stemBox;
    juce::Label beatField, barLabel, originLabel;
    juce::TextButton barBack{"-1 bar"}, beatBack{"-1"}, beatForward{"+1"}, barForward{"+1 bar"};
    juce::ToggleButton activeToggle{"Active"};

    // shot
    juce::Label shapeCaption{{}, "Shape"}, lengthCaption{{}, "Length"}, tempoCaption{{}, "Tempo"},
        seedCaption{{}, "Seed"};
    juce::TextButton shapeButtons[4];
    juce::TextButton shorterButton{"Shorter"}, longerButton{"Longer"}, slowerButton{"Slower"}, fasterButton{"Faster"};
    juce::ComboBox barsBox, speedBox;
    juce::TextButton forwardButton{"Forward"}, reverseButton{"Reverse"};
    juce::Label seedLabel;
    juce::TextButton newSeedButton{"New seed"};

    // setpos, setwidth
    juce::Label azimuthCaption{{}, "Azimuth"}, elevationCaption{{}, "Elevation"}, widthCaption{{}, "Width"},
        pathCaption{{}, "Path"};
    juce::Label azimuthField, elevationField, widthField, pathLabel;
    juce::TextButton deletePathButton{"Delete path"};

    juce::TextButton deleteEventButton{"Delete event"}, undoButton{"Undo"}, redoButton{"Redo"};

    // REC row
    juce::TextButton recButton{juce::String::fromUTF8("\xe2\x97\x8f 3D REC")};
    juce::TextButton snapButton{"Snap"};
    juce::ComboBox snapBox;
    juce::Label recWidthCaption{{}, "Width"};
    juce::Slider widthSlider{juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight};
    bool draggingWidth = false;
    juce::TextButton addButtons[5];

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EventPanel)
};
