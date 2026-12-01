// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The speaker layout editor (15.4d): IEM's AllRADecoder editor in a window of its own, saving layouts
// of Tunes' own as A3 Core stores them, never writing anywhere else.
#include "ui/LayoutEditor.h"
#include "ui/Palette.h"
#include "MessagePump.h"
#include "SpeakerFixtures.h"
#include "TinyA3mkv.h"
#include "UiTestImages.h"

#include <ZoneFiles.h>

#include <gtest/gtest.h>

namespace
{
struct Machine
{
    tiny::TempDir temp;
    LayoutPlaces places = speakerfix::emptyPlaces(temp.dir);

    // A3 Core's Default 4.1, installed.
    juce::File installCore() const
    {
        speakerfix::copyLayout("default-4.1", places.coreInstalled);
        return places.coreInstalled;
    }

    LayoutEditTarget fresh() const { return {{}, {}, false, places.tunes}; }
    LayoutEditTarget fromCore() const { return {places.coreInstalled, "Default 4.1", false, places.tunes}; }
};

std::vector<a3::Loudspeaker> threeOnly()
{
    return {{45, 0, 1, false, 2}, {-45, 0, 1, false, 3}, {180, 0, 1, false, 4}};
}
} // namespace

TEST(LayoutEditor, ANewLayoutIsSavedAsTheCoreStoresOneAndReadsBack)
{
    Machine m;
    LayoutEditor editor(m.fresh());
    EXPECT_EQ(editor.subChannel(), 0) << "IEM's example has a loudspeaker on channel 1";
    EXPECT_TRUE(editor.message().contains(m.places.tunes.getFullPathName())) << editor.message();
    juce::File savedTo;
    bool replacedOne = true;
    editor.onSaved = [&](const juce::File& saved, bool replaced) {
        savedTo = saved;
        replacedOne = replaced;
    };
    editor.setLoudspeakers(speakerfix::loudspeakersOf("default-4.1"));
    editor.chooseSub(1);
    editor.setCrossover(120.0f);
    editor.enterName("Club 4-1");
    ASSERT_TRUE(editor.pressSave()) << editor.message();

    EXPECT_EQ(savedTo, m.places.tunes.getChildFile("Club 4-1"));
    EXPECT_FALSE(replacedOne);
    EXPECT_EQ(speakerfix::entriesIn(m.places.tunes), juce::StringArray{"Club 4-1"}) << "nothing staged left behind";
    EXPECT_EQ(speakerfix::entriesIn(savedTo),
              juce::StringArray({"main.decoder.json", "main.parameters.json", "variant.json"}));
    juce::String error;
    const auto zone = a3::loadZone(savedTo, "main", error);
    ASSERT_TRUE(zone) << error;
    EXPECT_EQ(zone->layout.subChannel, 1);
    EXPECT_EQ(zone->layout.topChannels, (std::vector<int>{2, 3, 4, 5}));
    EXPECT_EQ((double)zone->parameters["lowPassFrequency"], 120.0);
    EXPECT_EQ(a3::zoneVariantName(savedTo, {}), "Club 4-1");
    EXPECT_FALSE(editor.messageIsProblem());

    const auto found = findSpeakerLayouts(m.places);
    ASSERT_EQ(found.size(), 1u);
    EXPECT_EQ(found[0].describe(), "Club 4-1 (5 outputs, A3 Tunes)");
}

// IEM refuses fewer than four loudspeakers: its words are shown, nothing is written.
TEST(LayoutEditor, WhatIemRefusesIsSaidAndNothingIsWritten)
{
    Machine m;
    LayoutEditor editor(m.fresh());
    bool saved = false;
    editor.onSaved = [&](const juce::File&, bool) { saved = true; };
    editor.setLoudspeakers(threeOnly());
    editor.enterName("Three");
    EXPECT_FALSE(editor.pressSave());
    EXPECT_FALSE(saved);
    EXPECT_TRUE(editor.messageIsProblem());
    EXPECT_TRUE(editor.message().startsWith("Not saved: IEM cannot make a decoder of this table")) << editor.message();
    EXPECT_TRUE(editor.message().contains("less than 4 loudspeakers")) << editor.message();
    EXPECT_TRUE(speakerfix::entriesIn(m.places.tunes).isEmpty());
}

// A design IEM makes but a3-core would not load (the sub on a top's channel) is staged, refused by the
// read back, and gone: no folder, no staging folder.
TEST(LayoutEditor, ALayoutThatDoesNotLoadIsNeverLeftBehind)
{
    Machine m;
    LayoutEditor editor(m.fresh());
    editor.setLoudspeakers(speakerfix::loudspeakersOf("default-4.1"));
    editor.chooseSub(2);
    editor.enterName("Clash");
    EXPECT_FALSE(editor.pressSave());
    EXPECT_TRUE(editor.message().startsWith("Not saved: main.decoder.json: ")) << editor.message();
    EXPECT_TRUE(speakerfix::entriesIn(m.places.tunes).isEmpty()) << speakerfix::entriesIn(m.places.tunes).joinIntoString(",");
}

TEST(LayoutEditor, NamesThatCollideOrHoldAPathAreRefused)
{
    Machine m;
    speakerfix::copyLayout("booth-6.1", m.places.tunes.getChildFile("Booth"));
    LayoutEditor editor(m.fresh());
    editor.setLoudspeakers(speakerfix::loudspeakersOf("default-4.1"));
    for (const auto* name : {"", "Booth", "booth", "../escape", "a/b", ".hidden", "a..b"})
    {
        editor.enterName(name);
        EXPECT_FALSE(editor.pressSave()) << name;
        EXPECT_TRUE(editor.messageIsProblem()) << name;
        EXPECT_EQ(editor.message(), "Not saved: " + a3::zoneVariantNameRefusal(m.places.tunes, juce::String(name).trim()) + ".")
            << name;
    }
    EXPECT_EQ(speakerfix::entriesIn(m.places.tunes), juce::StringArray{"Booth"});
    EXPECT_EQ(speakerfix::entriesIn(m.places.tunes.getParentDirectory()), juce::StringArray{"layouts"})
        << "nothing escaped the folder";
}

// A dot inside a name is fine ("Club 5.1"): the layout is saved, found, replaced under its name and listed.
TEST(LayoutEditor, ANameWithAnInnerDotIsSavedFoundAndReplaced)
{
    Machine m;
    LayoutEditor editor(m.fresh());
    bool replacedOne = true;
    editor.onSaved = [&](const juce::File&, bool replaced) { replacedOne = replaced; };
    editor.setLoudspeakers(speakerfix::loudspeakersOf("default-4.1"));
    editor.enterName("Club 5.1");
    ASSERT_TRUE(editor.pressSave()) << editor.message();
    EXPECT_FALSE(replacedOne);
    EXPECT_EQ(speakerfix::entriesIn(m.places.tunes), juce::StringArray{"Club 5.1"});
    const auto found = findSpeakerLayouts(m.places);
    ASSERT_EQ(found.size(), 1u);
    EXPECT_EQ(found[0].describe(), "Club 5.1 (4 outputs, A3 Tunes)");

    LayoutEditor again({m.places.tunes.getChildFile("Club 5.1"), "Club 5.1", true, m.places.tunes});
    again.onSaved = [&](const juce::File&, bool replaced) { replacedOne = replaced; };
    again.setLoudspeakers(speakerfix::loudspeakersOf("default-4.1"));
    ASSERT_TRUE(again.pressSave()) << again.message();
    EXPECT_TRUE(replacedOne);
    EXPECT_EQ(speakerfix::entriesIn(m.places.tunes), juce::StringArray{"Club 5.1"});
}

// A3 Core's layout is a start: its folder is never written, the copy is a new layout of Tunes' own.
TEST(LayoutEditor, ALayoutOfTheCoresIsNeverWritten)
{
    Machine m;
    const auto core = m.installCore();
    const auto before = speakerfix::filesIn(core);
    LayoutEditor editor(m.fromCore());
    EXPECT_EQ(editor.subChannel(), 1) << "the start's own sub";
    EXPECT_EQ(editor.name(), "") << "a copy needs a name of its own";
    EXPECT_TRUE(editor.message().contains("never changed")) << editor.message();
    editor.chooseSub(0);
    editor.enterName("Default 4-1 no sub");
    ASSERT_TRUE(editor.pressSave()) << editor.message();
    EXPECT_EQ(speakerfix::filesIn(core), before);
    EXPECT_TRUE(speakerfix::entriesIn(m.places.coreUser).isEmpty());
    const auto copy = m.places.tunes.getChildFile("Default 4-1 no sub");
    juce::String error;
    const auto zone = a3::loadZone(copy, "main", error);
    ASSERT_TRUE(zone) << error;
    EXPECT_EQ(zone->layout.subChannel, 0);
    EXPECT_EQ(editor.target().source, copy) << "after the save, the editor edits what it saved";
    EXPECT_TRUE(editor.target().sourceIsOwn);
}

TEST(LayoutEditor, AnOwnLayoutIsReplacedUnderItsNameOrKeptUnderAnother)
{
    Machine m;
    const auto booth = m.places.tunes.getChildFile("Booth");
    speakerfix::copyLayout("booth-6.1", booth);
    LayoutEditor editor({booth, "Booth 6.1", true, m.places.tunes});
    EXPECT_EQ(editor.name(), "Booth");
    bool replacedOne = false;
    editor.onSaved = [&](const juce::File&, bool replaced) { replacedOne = replaced; };
    editor.setLoudspeakers(speakerfix::loudspeakersOf("default-4.1"));
    ASSERT_TRUE(editor.pressSave()) << editor.message();
    EXPECT_TRUE(replacedOne);
    juce::String error;
    auto zone = a3::loadZone(booth, "main", error);
    ASSERT_TRUE(zone) << error;
    EXPECT_EQ(zone->layout.numOutputs(), 5) << "the new table";
    EXPECT_EQ(speakerfix::entriesIn(m.places.tunes), juce::StringArray{"Booth"});

    editor.enterName("Booth small");
    ASSERT_TRUE(editor.pressSave()) << editor.message();
    EXPECT_FALSE(replacedOne);
    EXPECT_EQ(speakerfix::entriesIn(m.places.tunes), juce::StringArray({"Booth", "Booth small"}));
}

// IEM's noise buttons have nothing to play here: they say where the noise is played instead of
// pretending.
TEST(LayoutEditor, TheNoiseButtonsSayWhereNoiseIsPlayed)
{
    Machine m;
    m.installCore();
    LayoutEditor editor(m.fromCore());
    editor.setSize(1000, 800);
    std::function<void(juce::Component&)> pressNoise = [&](juce::Component& parent) {
        for (auto* child : parent.getChildren())
        {
            if (auto* button = dynamic_cast<juce::TextButton*>(child); button != nullptr && button->getButtonText() == "Noise")
                return button->onClick();
            pressNoise(*child);
        }
    };
    ASSERT_NE(editor.iemEditor(), nullptr);
    pressNoise(*editor.iemEditor());
    EXPECT_TRUE(editor.message().contains("A3 Tunes does not play it")) << editor.message();
}

// On the display (the GUI runner's Xvfb): the window opens with IEM's editor, its OpenGL 3D view
// included, paints, holds the whole editor at every size, and closes without a crash.
TEST(LayoutEditor, TheWindowOpensPaintsAndClosesOnTheDisplay)
{
    Machine m;
    m.installCore();
    auto window = std::make_unique<LayoutEditorWindow>(m.fromCore());
    window->setVisible(true);
    uitest::pumpFor(300);
    auto& editor = window->editor();
    auto* iem = editor.iemEditor();
    ASSERT_NE(iem, nullptr);
    for (const auto size : {juce::Point<int>(648, 594), juce::Point<int>(1280, 800), juce::Point<int>(1920, 1080),
                            juce::Point<int>(480, 700)})
    {
        editor.setSize(size.x, size.y);
        uitest::pumpFor(100);
        const auto placed = iem->getBoundsInParent();
        EXPECT_TRUE(editor.getLocalBounds().contains(placed)) << placed.toString() << " at " << size.x << "x" << size.y;
        EXPECT_GT(placed.getWidth(), size.x / 2) << "the editor is not a postage stamp at " << size.x << "x" << size.y;
        int saveHeight = 0;
        for (auto* child : editor.getChildren())
            if (auto* button = dynamic_cast<juce::TextButton*>(child); button != nullptr)
                saveHeight = button->getHeight();
        ASSERT_GT(saveHeight, 0);
        for (auto* child : editor.getChildren())
            if (dynamic_cast<juce::TextEditor*>(child) != nullptr || dynamic_cast<juce::ComboBox*>(child) != nullptr)
            {
                EXPECT_GE(child->getHeight(), saveHeight - 2) << size.x << "x" << size.y;
                EXPECT_LE(child->getHeight(), saveHeight + 2) << "a row, not more: " << size.x << "x" << size.y;
                EXPECT_LE(child->getBottom(), placed.getY()) << "the bar is above IEM's editor";
            }
        const auto image = editor.createComponentSnapshot(editor.getLocalBounds(), true, 1.0f);
        EXPECT_GT(uitest::pixelsUnlike(image, placed, palette::panel), placed.getWidth() * placed.getHeight() / 20)
            << "IEM's editor paints at " << size.x << "x" << size.y;
        EXPECT_GT(uitest::pixelsUnlike(image, editor.getLocalBounds().withBottom(placed.getY()), palette::panel), 500)
            << "the bar paints at " << size.x << "x" << size.y;
    }
    bool closed = false;
    window->onClose = [&] { closed = true; };
    window->closeButtonPressed();
    EXPECT_TRUE(closed);
    window.reset();
    uitest::pumpFor(100);
}

// Not a check: with A3TUNES_TEST_PICTURES naming a folder, writes the editor window as a user meets it,
// started from A3 Core's Default 4.1: layout-editor.png as JUCE paints it (the 3D view is OpenGL and
// not in a component snapshot), layout-editor-screen.png from the display itself (ffmpeg's x11grab,
// when there is one), and layout-editor-refused.png after a refused save.
TEST(LayoutEditor, PicturesWhenAsked)
{
    const auto folder = juce::File(juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_PICTURES", {}));
    if (folder == juce::File())
        GTEST_SKIP() << "A3TUNES_TEST_PICTURES is not set";
    Machine m;
    m.installCore();
    LayoutEditorWindow window(m.fromCore());
    window.setTopLeftPosition(0, 0);
    window.setVisible(true);
    window.toFront(true);
    uitest::pumpFor(1500);
    const auto write = [&](const juce::String& name) {
        auto& editor = window.editor();
        const auto image = editor.createComponentSnapshot(editor.getLocalBounds(), true, 1.0f);
        const auto out = folder.getChildFile(name);
        out.deleteFile();
        juce::FileOutputStream stream(out);
        ASSERT_TRUE(stream.openedOk());
        EXPECT_TRUE(juce::PNGImageFormat().writeImageToStream(image, stream));
    };
    write("layout-editor.png");
    const auto display = juce::SystemStats::getEnvironmentVariable("DISPLAY", {});
    if (display.isNotEmpty())
    {
        const auto area = window.getScreenBounds();
        const auto out = folder.getChildFile("layout-editor-screen.png");
        const auto command = "ffmpeg -loglevel error -y -f x11grab -video_size " + juce::String(area.getWidth()) + "x"
                             + juce::String(area.getHeight()) + " -i '" + display + "+" + juce::String(area.getX()) + ","
                             + juce::String(area.getY()) + "' -frames:v 1 '" + out.getFullPathName() + "'";
        [[maybe_unused]] const auto result = std::system(command.toRawUTF8());
    }
    window.editor().enterName(".hidden");
    window.editor().pressSave();
    write("layout-editor-refused.png");
}
