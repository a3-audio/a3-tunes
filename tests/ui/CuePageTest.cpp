// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// Loops slice 6: the editor's CUE page (mockup tunes-pages-stem-grid-cue, #cue): the zoomed waveform with the cue
// flags and the loop bands, the toolbar, the list of the eight pads with their names, the detail box, its own undo.
#include "TrackPagesFixture.h"
#include "ui/CuePage.h"
#include "ui/HotCues.h"
#include "ui/LoopModel.h"
#include "ui/Palette.h"

#include <gtest/gtest.h>

using namespace pagetest;

namespace
{
struct Cues
{
    Track t;
    TrackEdit edit{t.loaded->open.data};
    HotCues cues;
    LoopModel loops;
    CuePage page;
    int edited = 0;
    juce::StringArray said;

    Cues()
    {
        cues.put(0, 2.5, 8.0);      // A: a plain cue (beat 4 at 120 BPM from 0.5 s)
        cues.setName(0, "Intro");
        cues.put(1, 4.5, 8.0);      // B: a loop of four beats
        loops.setLoop(1, {4.5, 6.5}, 8.0);
        cues.markSaved();
        loops.markSaved();
        page.setLineHeight(line);
        page.setSize(width, height);
        page.setTrack(t.loaded, &edit, &cues, &loops);
        page.setPlayheadSeconds(4.0);
        page.onEdited = [this] { ++edited; };
        page.onStatus = [this](const juce::String& text) { said.add(text); };
    }
};
} // namespace

// A page that crashes on its first paint has passed a suite before: this one paints, and the pixels say what it
// shows. The flags in their cue's colour, B's loop as a band, the list's eight rows.
TEST(CuePage, PaintsFlagsLoopBandsAndTheListOfEightPads)
{
    Cues c;
    c.cues.setColour(0, juce::Colour(0xffe0609c));
    c.page.refresh();
    const auto image = paint(c.page);
    const auto& view = c.page.view();
    ASSERT_FALSE(view.getBounds().isEmpty());
    const auto flag = c.page.flagArea(0);
    ASSERT_FALSE(flag.isEmpty()) << "A's flag is in view";
    const auto flagColour = image.getPixelAt(flag.getX() + 1, flag.getCentreY());
    EXPECT_GT(flagColour.getRed(), flagColour.getGreen() + 60) << "A's flag in its colour";
    const auto band = c.page.loopArea(1);
    ASSERT_FALSE(band.isEmpty()) << "B's loop is in view";
    EXPECT_FALSE(c.page.handleArea(1, CuePage::Edge::in).isEmpty());
    EXPECT_FALSE(c.page.handleArea(1, CuePage::Edge::out).isEmpty());
    EXPECT_TRUE(c.page.loopArea(0).isEmpty()) << "A is a plain cue";
    EXPECT_GT(uitest::pixelsUnlike(image, view.getBounds(), palette::background), view.getWidth() * 10) << "the waveform";
    for (int pad = 0; pad < HotCues::pads; ++pad)
    {
        EXPECT_FALSE(c.page.rowArea(pad).isEmpty()) << pad;
        EXPECT_TRUE(c.page.getLocalBounds().contains(c.page.rowArea(pad))) << pad;
        EXPECT_GT(uitest::distinctColours(image, c.page.rowArea(pad)), 2) << "row " << pad << " is painted";
    }
    EXPECT_EQ(c.page.nameField(0).getText(), "Intro");
    EXPECT_EQ(c.page.kindText(0), "cue");
    EXPECT_EQ(c.page.kindText(1), "1 BAR");
    EXPECT_EQ(c.page.timeText(1), "0:04.5");
    EXPECT_EQ(c.page.barText(1), "bar 3.1") << "beat 8 from the first beat";
    EXPECT_EQ(c.page.timeText(4), juce::String::fromUTF8("\xe2\x80\x93"));
}

// At the laptop's page size too: every part inside the page, nothing overlapping.
TEST(CuePage, LaysOutAt1366AsAt1920)
{
    Cues c;
    for (const auto size : {juce::Point<int>{1366, 640}, juce::Point<int>{1920, 980}})
    {
        c.page.setSize(size.x, size.y);
        const auto image = paint(c.page);
        const auto parts = {c.page.view().getBounds(), c.page.bar().getBounds(), c.page.rowArea(0), c.page.rowArea(7),
                            c.page.detailArea()};
        for (const auto& part : parts)
        {
            EXPECT_FALSE(part.isEmpty()) << size.x;
            EXPECT_TRUE(c.page.getLocalBounds().contains(part)) << size.x;
        }
        EXPECT_FALSE(c.page.view().getBounds().intersects(c.page.bar().getBounds()));
        EXPECT_FALSE(c.page.bar().getBounds().intersects(c.page.rowArea(0)));
        EXPECT_FALSE(c.page.rowArea(7).intersects(c.page.detailArea()));
        EXPECT_GT(uitest::distinctColours(image, c.page.detailArea()), 2);
    }
}

TEST(CuePage, ANameTypedInTheListOrTheDetailNamesThePad)
{
    Cues c;
    c.page.typeName(1, "Drop");
    EXPECT_EQ(c.cues.nameOf(1), "Drop");
    EXPECT_TRUE(c.cues.dirty());
    EXPECT_EQ(c.edited, 1);
    c.page.select(1);
    EXPECT_EQ(c.page.detailName().getText(), "Drop");
    c.page.detailName().setText("Big drop", juce::dontSendNotification);
    c.page.commitTyping();
    EXPECT_EQ(c.cues.nameOf(1), "Big drop");
    EXPECT_EQ(c.page.nameField(1).getText(), "Big drop");
    c.page.typeName(5, "nowhere");
    EXPECT_EQ(c.cues.nameOf(5), "") << "an empty pad has no name";
}

TEST(CuePage, ASwatchColoursTheSelectedPad)
{
    Cues c;
    c.page.select(0);
    c.page.pickColour(1);
    EXPECT_EQ(c.cues.colourOf(0), palette::cueColour(1));
    EXPECT_TRUE(c.said.joinIntoString("|").contains("colour")) << c.said.joinIntoString("|");
}

TEST(CuePage, MakeLoopTakesTheSteppersLengthAndTheStepperDoublesAndHalves)
{
    Cues c;
    c.page.select(0);
    EXPECT_EQ(c.page.stepperText(), "4 BARS");
    c.page.press(CuePage::Action::shorter);
    EXPECT_EQ(c.page.stepperText(), "2 BARS");
    c.page.press(CuePage::Action::makeLoop);
    ASSERT_TRUE(c.loops.hasLoop(0));
    EXPECT_DOUBLE_EQ(c.loops.rangeOf(0)->in, 2.5) << "from the cue";
    EXPECT_NEAR(*c.loops.lengthBeats(0, {120.0, 0.5}), 8.0, 1e-9);
    c.page.press(CuePage::Action::halveLoop);
    EXPECT_NEAR(*c.loops.lengthBeats(0, {120.0, 0.5}), 4.0, 1e-9);
    c.page.press(CuePage::Action::doubleLoop);
    EXPECT_NEAR(*c.loops.lengthBeats(0, {120.0, 0.5}), 8.0, 1e-9);
    c.page.press(CuePage::Action::halveLoop);
    c.page.press(CuePage::Action::halveLoop);
    EXPECT_EQ(c.page.kindText(0), "2 BEATS");
    c.page.press(CuePage::Action::typeCue);
    EXPECT_FALSE(c.loops.hasLoop(0)) << "TYPE CUE: a plain cue again";
    EXPECT_TRUE(c.cues.isSet(0));
}

TEST(CuePage, MovingACueMovesItsLoopAndUndoRedoStepBack)
{
    Cues c;
    c.page.select(1);
    EXPECT_FALSE(c.page.key(CuePage::Action::undo).isEnabled());
    c.page.press(CuePage::Action::barLater);
    EXPECT_DOUBLE_EQ(c.cues.timeOf(1), 6.5);
    EXPECT_DOUBLE_EQ(c.loops.rangeOf(1)->in, 6.5);
    EXPECT_NEAR(c.loops.rangeOf(1)->out, 8.0, 1e-9) << "held inside the track";
    c.page.press(CuePage::Action::beatEarlier);
    EXPECT_DOUBLE_EQ(c.cues.timeOf(1), 6.0);
    EXPECT_TRUE(c.page.key(CuePage::Action::undo).isEnabled());
    c.page.press(CuePage::Action::undo);
    EXPECT_DOUBLE_EQ(c.cues.timeOf(1), 6.5);
    c.page.press(CuePage::Action::undo);
    EXPECT_DOUBLE_EQ(c.cues.timeOf(1), 4.5);
    EXPECT_DOUBLE_EQ(c.loops.rangeOf(1)->out, 6.5);
    EXPECT_FALSE(c.page.key(CuePage::Action::undo).isEnabled());
    c.page.press(CuePage::Action::redo);
    EXPECT_DOUBLE_EQ(c.cues.timeOf(1), 6.5);
}

TEST(CuePage, SetAtPlayheadInAndOutFollowTheGridWithQuantize)
{
    Cues c;
    c.page.setQuantize(true);
    c.page.select(3);
    c.page.setPlayheadSeconds(1.1);
    c.page.press(CuePage::Action::setAtPlayhead);
    EXPECT_DOUBLE_EQ(c.cues.timeOf(3), 1.0) << "on the nearest beat";
    c.page.setPlayheadSeconds(2.9);
    c.page.press(CuePage::Action::loopOut);
    ASSERT_TRUE(c.loops.hasLoop(3));
    EXPECT_DOUBLE_EQ(c.loops.rangeOf(3)->out, 3.0);
    c.page.setPlayheadSeconds(1.6);
    c.page.press(CuePage::Action::loopIn);
    EXPECT_DOUBLE_EQ(c.loops.rangeOf(3)->in, 1.5);
    EXPECT_DOUBLE_EQ(c.cues.timeOf(3), 1.5) << "the cue sits at the loop's in";
}

TEST(CuePage, DraggingAHandleMovesTheEdgeSnappedAsOneUndoStep)
{
    Cues c;
    c.page.setQuantize(true);
    const auto out = c.page.handleArea(1, CuePage::Edge::out).getCentre().toFloat();
    const auto to = c.page.view().getX() + c.page.view().xForSeconds(7.07);
    c.page.dragFrom(out);
    c.page.dragTo({to, out.y});
    c.page.dragTo({to + 1.0f, out.y});
    c.page.dragEnd();
    EXPECT_DOUBLE_EQ(c.loops.rangeOf(1)->out, 7.0) << "snapped onto the beat";
    c.page.press(CuePage::Action::undo);
    EXPECT_DOUBLE_EQ(c.loops.rangeOf(1)->out, 6.5) << "the whole drag is one step";
    // The in handle moves the cue with it.
    const auto in = c.page.handleArea(1, CuePage::Edge::in).getCentre().toFloat();
    c.page.dragFrom(in);
    c.page.dragTo({c.page.view().getX() + c.page.view().xForSeconds(3.98), in.y});
    c.page.dragEnd();
    EXPECT_DOUBLE_EQ(c.loops.rangeOf(1)->in, 4.0);
    EXPECT_DOUBLE_EQ(c.cues.timeOf(1), 4.0);
}

TEST(CuePage, DeleteRemovesCueAndLoopAndUndoBringsThemBack)
{
    Cues c;
    c.page.select(1);
    c.page.press(CuePage::Action::deleteCue);
    EXPECT_FALSE(c.cues.isSet(1));
    EXPECT_FALSE(c.loops.hasLoop(1));
    EXPECT_TRUE(c.said.joinIntoString("|").contains("deleted")) << c.said.joinIntoString("|");
    c.page.press(CuePage::Action::undo);
    EXPECT_TRUE(c.cues.isSet(1));
    EXPECT_TRUE(c.loops.hasLoop(1));
}

TEST(CuePage, WithoutAnEditNoKeyWorks)
{
    Track t;
    CuePage page;
    page.setLineHeight(line);
    page.setSize(width, height);
    page.setTrack(t.loaded, nullptr, nullptr, nullptr);
    paint(page);
    EXPECT_FALSE(page.key(CuePage::Action::setAtPlayhead).isEnabled());
    page.press(CuePage::Action::makeLoop); // nothing to do it on: no crash
}
