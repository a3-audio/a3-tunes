// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The tag editor (mockup tunes-tag-editor-2026-12-17): its hold key, its keyboard, the editor itself.
#include "UiTestImages.h"
#include "ui/HoldKey.h"
#include "ui/OnScreenKeyboard.h"
#include "ui/Palette.h"
#include "ui/TagEditor.h"

#include <gtest/gtest.h>

namespace
{
struct Held
{
    HoldKey key{"HOLD TO DELETE"};
    double now = 0.0;
    int fired = 0;

    explicit Held(int holdMs)
    {
        key.setSize(400, 80);
        key.setHoldMs(holdMs);
        key.clock = [this] { return now; };
        key.onFire = [this] { ++fired; };
    }
};
} // namespace

TEST(HoldKey, FiresOnceWhenHeldThrough)
{
    Held h(1000);
    h.key.setState(juce::Button::buttonDown);
    h.now = 500.0;
    h.key.tick();
    EXPECT_EQ(h.fired, 0);
    EXPECT_NEAR(h.key.progress(), 0.5f, 0.01f);
    h.now = 1000.0;
    h.key.tick();
    EXPECT_EQ(h.fired, 1);
    h.now = 1500.0;
    h.key.tick();
    EXPECT_EQ(h.fired, 1) << "once a press";
    h.key.setState(juce::Button::buttonNormal);
    EXPECT_EQ(h.key.progress(), 0.0f);
    EXPECT_EQ(h.fired, 1) << "letting go does not fire again";
}

TEST(HoldKey, LettingGoEarlyDoesNothing)
{
    Held h(1000);
    h.key.setState(juce::Button::buttonDown);
    h.now = 900.0;
    h.key.tick();
    h.key.setState(juce::Button::buttonNormal);
    h.now = 2000.0;
    h.key.tick();
    EXPECT_EQ(h.fired, 0);
    EXPECT_EQ(h.key.progress(), 0.0f);
}

TEST(HoldKey, WithoutAHoldATapFires)
{
    Held h(0);
    h.key.triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil(30);
    EXPECT_EQ(h.fired, 1);
}

TEST(HoldKey, PaintsItsProgress)
{
    Held h(1000);
    h.key.setState(juce::Button::buttonDown);
    h.now = 500.0;
    h.key.tick();
    const auto image = h.key.createComponentSnapshot(h.key.getLocalBounds());
    const auto left = image.getPixelAt(20, 10), right = image.getPixelAt(380, 10);
    EXPECT_NE(left.getARGB(), right.getARGB()) << "the held half is filled";
}

TEST(OnScreenKeyboard, RowsAreTheMockups)
{
    const auto letters = keyboard::rows(false);
    ASSERT_EQ(letters.size(), 5u);
    EXPECT_EQ(letters[0].joinIntoString(""), "1234567890");
    EXPECT_EQ(letters[1].joinIntoString(""), "QWERTYUIOP");
    EXPECT_EQ(letters[2].joinIntoString(""), "ASDFGHJKL");
    EXPECT_EQ(letters[3][0], keyboard::shift);
    EXPECT_EQ(letters[3][letters[3].size() - 1], keyboard::del);
    EXPECT_EQ(letters[4], (juce::StringArray{keyboard::symbols, "-", keyboard::space, "&", keyboard::cancel, keyboard::ok}));
    for (const auto& row : keyboard::rows(true))
        EXPECT_FALSE(row.contains(",")) << "a tag holds no comma";
    EXPECT_GT(keyboard::widthOf(keyboard::space), keyboard::widthOf("Q"));
}

TEST(OnScreenKeyboard, TypesIntoTheField)
{
    juce::TextEditor field;
    OnScreenKeyboard keys;
    keys.setSize(1800, 400);
    keys.setTarget(&field);
    keys.press("V");
    keys.press("O");
    keys.press("C");
    EXPECT_EQ(field.getText(), "Voc") << "a name starts with a capital, then lower case";
    keys.press(keyboard::shift);
    EXPECT_TRUE(keys.shiftLit());
    keys.press("A");
    keys.press("L");
    EXPECT_EQ(field.getText(), "VocAl") << "SHIFT is for one letter";
    EXPECT_FALSE(keys.shiftLit());
    keys.press(keyboard::del);
    keys.press(keyboard::space);
    keys.press("-");
    EXPECT_EQ(field.getText(), "VocA -");
}

TEST(OnScreenKeyboard, OkAndCancelAskTheOwner)
{
    juce::TextEditor field;
    OnScreenKeyboard keys;
    keys.setSize(1800, 400);
    keys.setTarget(&field);
    int ok = 0, cancel = 0;
    keys.onOk = [&] { ++ok; };
    keys.onCancel = [&] { ++cancel; };
    keys.press(keyboard::ok);
    keys.press(keyboard::cancel);
    EXPECT_EQ(ok, 1);
    EXPECT_EQ(cancel, 1);
    ASSERT_NE(keys.key("Q"), nullptr);
    keys.press(keyboard::symbols);
    EXPECT_TRUE(keys.symbolLayer());
    EXPECT_EQ(keys.key("Q"), nullptr);
    EXPECT_NE(keys.key(keyboard::letters), nullptr);
}

// ---- The editor ------------------------------------------------------------------------------------------------

namespace
{
using tagedit::Change;

tags::Vocabulary words()
{
    return tags::Vocabulary({{"Genre", juce::StringArray{"Deep House", "Techno"}},
                             {"Components", juce::StringArray{"Vocal", "Pads", "Choir"}},
                             {"Situation", juce::StringArray{"Peak", "Chill"}}});
}

// The window's part: a library of files in memory, written as the window writes them, the editor told after.
struct Editor
{
    TagEditor editor;
    std::vector<tagedit::TrackTags> files{{juce::File("/lib/a.a3mkv"), {"Vocal", "Peak", "vocal chop"}},
                                          {juce::File("/lib/b.a3mkv"), {"Choir", "vocal chop", "opener"}},
                                          {juce::File("/lib/c.a3mkv"), {"vocal", "Deep House", "Vocal Chop"}}};
    std::vector<tags::Vocabulary> saved;
    juce::StringArray shown, said;
    int closed = 0;

    Editor()
    {
        editor.setSize(1900, 1000);
        editor.setLineHeight(26);
        editor.onVocabularyChanged = [this](const tags::Vocabulary& v) { saved.push_back(v); };
        editor.onShowTracks = [this](const juce::String& t) { shown.add(t); };
        editor.onStatus = [this](const juce::String& t) { said.add(t); };
        editor.onClose = [this] { ++closed; };
        editor.open(words(), [this](const std::vector<Change>& c) { return write(c); },
                    [this](const std::vector<tagedit::TrackTags>& b) { return restore(b); });
        tell();
        editor.selectGroup(1);
    }

    void tell()
    {
        std::vector<juce::StringArray> lib;
        for (const auto& f : files)
            lib.push_back(f.myTags);
        editor.setLibrary(lib);
    }

    tagedit::WriteReport write(const std::vector<Change>& changes)
    {
        tagedit::WriteReport report;
        for (auto& f : files)
        {
            auto after = f.myTags;
            for (const auto& c : changes)
                after = tagedit::apply(c, after);
            if (after != f.myTags)
            {
                report.before.push_back(f);
                f.myTags = after;
            }
        }
        tell();
        return report;
    }

    tagedit::WriteReport restore(const std::vector<tagedit::TrackTags>& before)
    {
        for (const auto& b : before)
            for (auto& f : files)
                if (f.file == b.file)
                    f.myTags = b.myTags;
        tell();
        return {};
    }

    void type(const juce::String& name)
    {
        editor.nameField().setText(name, false);
        editor.confirmName();
    }
};
} // namespace

TEST(TagEditor, ShowsTheGroupsTagsWithTheirUse)
{
    Editor e;
    EXPECT_EQ(e.editor.shownTags(), (juce::StringArray{"Vocal", "Pads", "Choir"}));
    EXPECT_EQ(e.editor.countShown("Vocal"), 2);
    EXPECT_EQ(e.editor.countShown("Pads"), 0);
    EXPECT_TRUE(e.editor.headText().contains("3 tracks"));
    EXPECT_TRUE(e.editor.headText().contains("3 groups"));
    EXPECT_TRUE(e.editor.headText().contains("7 tags"));
}

TEST(TagEditor, ARenameFollowsTheTracks)
{
    Editor e;
    e.editor.selectTag("Vocal");
    e.editor.startNaming(TagEditor::Naming::renameTag);
    EXPECT_EQ(e.editor.mode(), TagEditor::Mode::naming);
    EXPECT_EQ(e.editor.nameField().getText(), "Vocal");
    e.type("Vocals");
    EXPECT_EQ(e.editor.mode(), TagEditor::Mode::overview);
    EXPECT_EQ(e.files[0].myTags, (juce::StringArray{"Vocals", "Peak", "vocal chop"}));
    EXPECT_EQ(e.files[2].myTags, (juce::StringArray{"Vocals", "Deep House", "Vocal Chop"}));
    ASSERT_FALSE(e.saved.empty());
    EXPECT_EQ(e.saved.back().groups()[1].tags, (juce::StringArray{"Vocals", "Pads", "Choir"}));
    EXPECT_EQ(e.editor.selectedTag(), "Vocals");
}

TEST(TagEditor, ANameOfTheSameGroupAsksBeforeMerging)
{
    Editor e;
    e.editor.selectTag("Choir");
    e.editor.startNaming(TagEditor::Naming::renameTag);
    e.type("vocal");
    EXPECT_EQ(e.editor.mode(), TagEditor::Mode::confirmMerge);
    EXPECT_TRUE(e.editor.dialogText().contains("Vocal")) << e.editor.dialogText();
    EXPECT_EQ(e.files[1].myTags[0], "Choir") << "nothing written before the answer";
    e.editor.confirmMerge();
    EXPECT_EQ(e.files[1].myTags, (juce::StringArray{"Vocal", "vocal chop", "opener"}));
    EXPECT_EQ(e.editor.shownTags(), (juce::StringArray{"Vocal", "Pads"}));
}

TEST(TagEditor, ANameOfAnotherGroupIsRefused)
{
    Editor e;
    e.editor.selectTag("Choir");
    e.editor.startNaming(TagEditor::Naming::renameTag);
    e.type("Peak");
    EXPECT_EQ(e.editor.mode(), TagEditor::Mode::naming) << "the strip stays for another name";
    EXPECT_TRUE(e.said.joinIntoString("\n").contains("Situation"));
    EXPECT_TRUE(e.saved.empty());
}

TEST(TagEditor, NewTagsAndGroupsAreNamedOnTheKeyboard)
{
    Editor e;
    e.editor.startNaming(TagEditor::Naming::newTag);
    e.editor.keys().press("G");
    e.editor.keys().press("U");
    e.editor.confirmName();
    EXPECT_EQ(e.editor.shownTags(), (juce::StringArray{"Vocal", "Pads", "Choir", "Gu"}));
    e.editor.startNaming(TagEditor::Naming::newGroup);
    e.type("Energy");
    EXPECT_EQ(e.editor.vocabulary().groups().back().name, "Energy");
    EXPECT_EQ(e.editor.selectedGroup(), 3);
}

TEST(TagEditor, AnUnusedTagGoesWithOneTap)
{
    Editor e;
    e.editor.selectTag("Pads");
    e.editor.askDeleteTag();
    EXPECT_EQ(e.editor.mode(), TagEditor::Mode::overview);
    EXPECT_EQ(e.editor.shownTags(), (juce::StringArray{"Vocal", "Choir"}));
}

TEST(TagEditor, ATagInUseNeedsTheDialogAndAHold)
{
    Editor e;
    e.editor.selectTag("Vocal");
    e.editor.askDeleteTag();
    EXPECT_EQ(e.editor.mode(), TagEditor::Mode::deleting);
    EXPECT_TRUE(e.editor.dialogText().contains("Used by 2 tracks")) << e.editor.dialogText();
    EXPECT_EQ(e.editor.holdKey().holdMs(), 1000);
    EXPECT_EQ(e.editor.showTracksKey().getButtonText(), "SHOW THE 2 TRACKS");
    EXPECT_EQ(e.editor.shownTags().size(), 3) << "not before the hold";
    ASSERT_TRUE(e.editor.holdKey().onFire);
    e.editor.holdKey().onFire();
    EXPECT_EQ(e.editor.mode(), TagEditor::Mode::overview);
    EXPECT_EQ(e.files[0].myTags, (juce::StringArray{"Peak", "vocal chop"}));
    EXPECT_EQ(e.files[2].myTags, (juce::StringArray{"Deep House", "Vocal Chop"}));
}

TEST(TagEditor, TheDialogShowsTheTracksOrMergesInstead)
{
    Editor e;
    e.editor.selectTag("Vocal");
    e.editor.askDeleteTag();
    e.editor.showTracksKey().triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil(30);
    EXPECT_EQ(e.shown, juce::StringArray{"Vocal"});

    e.editor.askDeleteTag();
    e.editor.mergeInsteadKey().triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil(30);
    EXPECT_EQ(e.editor.mode(), TagEditor::Mode::picking);
    EXPECT_EQ(e.editor.choices(), (juce::StringArray{"Pads", "Choir"})) << "only tags of the same group";
    e.editor.choose("Choir");
    EXPECT_EQ(e.files[0].myTags, (juce::StringArray{"Choir", "Peak", "vocal chop"}));
    EXPECT_EQ(e.editor.shownTags(), (juce::StringArray{"Pads", "Choir"}));
}

TEST(TagEditor, MoveToGroupOffersTheOtherGroups)
{
    Editor e;
    e.editor.selectTag("Choir");
    e.editor.pick(TagEditor::Picking::moveTo);
    EXPECT_EQ(e.editor.choices(), (juce::StringArray{"Genre", "Situation"}));
    e.editor.choose("Situation");
    EXPECT_EQ(e.editor.vocabulary().groupOf("Choir"), 2);
}

TEST(TagEditor, ArrowsReorderGroupsAndTags)
{
    Editor e;
    e.editor.moveGroup(1, -1);
    EXPECT_EQ(e.editor.vocabulary().groups()[0].name, "Components");
    EXPECT_EQ(e.editor.selectedGroup(), 0) << "the selection moves with it";
    e.editor.selectTag("Choir");
    e.editor.moveTag(-1);
    EXPECT_EQ(e.editor.shownTags(), (juce::StringArray{"Vocal", "Choir", "Pads"}));
    e.editor.setOrder(tags::Order::az);
    EXPECT_EQ(e.editor.shownTags(), (juce::StringArray{"Choir", "Pads", "Vocal"}));
    EXPECT_FALSE(e.editor.earlierKey().isEnabled()) << "by hand only in MANUAL";
    e.editor.setOrder(tags::Order::mostUsed);
    EXPECT_EQ(e.editor.shownTags()[0], "Vocal");
}

TEST(TagEditor, AColourIsChosenOrNone)
{
    Editor e;
    e.editor.setColour(4);
    EXPECT_EQ(e.editor.vocabulary().colourOf(1), 4);
    e.editor.setColour(tags::noColour);
    EXPECT_EQ(e.editor.vocabulary().colourOf(1), tags::noColour);
}

TEST(TagEditor, TheLibrarysFreeTagsAreAddedOrHidden)
{
    Editor e;
    EXPECT_EQ(e.editor.suggestionsShown(), (juce::StringArray{"vocal chop", "opener"}));
    EXPECT_EQ(e.editor.addGroup(), 1) << "ADD goes to the selected group";
    e.editor.hideSuggestion("opener");
    EXPECT_EQ(e.editor.suggestionsShown(), juce::StringArray{"vocal chop"});
    EXPECT_TRUE(e.editor.vocabulary().isHidden("opener"));
    e.editor.addSuggestion("vocal chop");
    EXPECT_EQ(e.editor.vocabulary().groupOf("Vocal Chop"), 1);
    EXPECT_TRUE(e.editor.suggestionsShown().isEmpty());
    EXPECT_EQ(e.editor.countShown("vocal chop"), 3) << "the tracks have it already: no file is written";
}

TEST(TagEditor, AddAllTakesEveryShownSuggestionIntoTheChosenGroup)
{
    Editor e;
    e.editor.pick(TagEditor::Picking::addTo);
    e.editor.choose("Situation");
    EXPECT_EQ(e.editor.addGroup(), 2);
    e.editor.addAll();
    EXPECT_EQ(e.editor.vocabulary().groupOf("opener"), 2);
    EXPECT_EQ(e.editor.vocabulary().groupOf("vocal chop"), 2);
}

TEST(TagEditor, UndoTakesBackTheLastStepUntilDone)
{
    Editor e;
    e.editor.selectTag("Vocal");
    e.editor.startNaming(TagEditor::Naming::renameTag);
    e.type("Vocals");
    EXPECT_TRUE(e.editor.canUndo());
    e.editor.undo();
    EXPECT_EQ(e.files[0].myTags, (juce::StringArray{"Vocal", "Peak", "vocal chop"}));
    EXPECT_EQ(e.editor.shownTags(), (juce::StringArray{"Vocal", "Pads", "Choir"}));
    EXPECT_EQ(e.saved.back().groups()[1].tags[0], "Vocal") << "the owner keeps the vocabulary as undone";
    EXPECT_FALSE(e.editor.canUndo());
    e.editor.setColour(2);
    e.editor.done();
    EXPECT_EQ(e.closed, 1);
    EXPECT_FALSE(e.editor.isOpen());
}

TEST(TagEditor, DeleteGroupTakesItsTagsOffTheTracks)
{
    Editor e;
    e.editor.selectGroup(2);
    e.editor.askDeleteGroup();
    EXPECT_EQ(e.editor.mode(), TagEditor::Mode::deleting);
    EXPECT_TRUE(e.editor.dialogText().contains("Used by 1 track")) << e.editor.dialogText();
    e.editor.deleteNow();
    EXPECT_EQ(e.editor.vocabulary().groups().size(), 2u);
    EXPECT_EQ(e.files[0].myTags, (juce::StringArray{"Vocal", "vocal chop"}));
}

// The three states of the mockup, painted; written as tag-editor-*.png when A3TUNES_TEST_PICTURES names a folder.
TEST(TagEditor, PaintsTheMockupsThreeStates)
{
    Editor e;
    e.editor.selectTag("Vocal");
    const auto folder = juce::File(juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_PICTURES", {}));
    const auto shoot = [&](const char* name) {
        const auto image = e.editor.createComponentSnapshot(e.editor.getLocalBounds());
        EXPECT_GT(uitest::distinctColours(image), 8) << name;
        EXPECT_GT(uitest::pixelsUnlike(image, image.getBounds(), palette::background), 10000) << name;
        if (folder.getFullPathName().isNotEmpty() && folder.isDirectory())
        {
            juce::PNGImageFormat png;
            juce::FileOutputStream out(folder.getChildFile(juce::String("tag-editor-") + name + ".png"));
            out.setPosition(0);
            out.truncate();
            png.writeImageToStream(image, out);
        }
    };
    shoot("Overview");
    e.editor.startNaming(TagEditor::Naming::renameTag);
    EXPECT_TRUE(e.editor.keys().isVisible());
    shoot("Rename");
    e.editor.cancel();
    e.editor.askDeleteTag();
    EXPECT_TRUE(e.editor.holdKey().isVisible());
    shoot("Delete");
}
