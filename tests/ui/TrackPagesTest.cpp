// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The editor's STEM and GRID pages in the window: the keys show them, they paint, SAVE writes through the window.
#include "TrackPagesFixture.h"
#include "MessagePump.h"
#include "ui/DeckHeader.h"
#include "ui/EditorSession.h"
#include "ui/LibraryList.h"
#include "ui/MixerPanel.h"
#include "ui/WaveformStrip.h"
#include "ui/MainWindow.h"
#include "ui/Palette.h"
#include "ui/TabBar.h"
#include "ui/TrackPages.h"

#include <gtest/gtest.h>

using namespace pagetest;
using trackedit::Field;

// ---- in the window ------------------------------------------------------------------------------------------

namespace
{
struct WindowFixture
{
    Track t;
    std::unique_ptr<MainWindow> window;

    WindowFixture()
    {
        window = std::make_unique<MainWindow>(juce::File(), t.temp.dir.getChildFile("state/library.json"));
        window->setSize(width, 1080);
        window->askAboutUnsaved = [](std::function<void(MainWindow::UnsavedChoice)> reply) {
            reply(MainWindow::UnsavedChoice::discard);
        };
    }

    bool open()
    {
        window->openFile(t.file);
        return uitest::pumpUntil([&] {
            return window->session().track() != nullptr && window->session().track()->file == t.file
                   && !window->session().loading();
        });
    }

    juce::Image snapshot()
    {
        auto* content = window->getContentComponent();
        return content->createComponentSnapshot(content->getLocalBounds());
    }
};
} // namespace

TEST(TrackPages, TheStemKeyShowsTheStemPageAndItPaints)
{
    WindowFixture w;
    ASSERT_TRUE(w.open());
    w.window->tabBar().select(tabs::Sub::stem);
    auto& pages = w.window->trackPages();
    EXPECT_TRUE(pages.isVisible());
    EXPECT_EQ(pages.page(), TrackPages::Page::stem);
    EXPECT_FALSE(w.window->strip().isVisible()) << "the 3D page's parts are gone";
    EXPECT_FALSE(w.window->mixerPanel().isVisible());
    EXPECT_TRUE(w.window->deckHeader(0).isVisible()) << "the decks' headers stay for choosing the deck";
    EXPECT_TRUE(w.window->status().contains("a3-stem-separator, model set space4")) << w.window->status();
    const auto image = w.snapshot();
    const auto area = pages.getBounds();
    EXPECT_GT(uitest::distinctColours(image, area), 10);
    EXPECT_GT(pixelsLike(image, area, palette::stem(0)), 100) << "the first stem's waveform in its colour";

    w.window->tabBar().select(tabs::Sub::threeD);
    EXPECT_FALSE(pages.isVisible());
    EXPECT_TRUE(w.window->strip().isVisible());
}

TEST(TrackPages, TheGridKeyShowsTheGridPageAndItPaints)
{
    WindowFixture w;
    ASSERT_TRUE(w.open());
    w.window->tabBar().select(tabs::Sub::grid);
    auto& pages = w.window->trackPages();
    ASSERT_TRUE(pages.isVisible());
    EXPECT_EQ(pages.page(), TrackPages::Page::grid);
    const auto image = w.snapshot();
    const auto view = pages.gridPage().view().getBounds() + pages.getPosition();
    EXPECT_GT(uitest::pixelsUnlike(image, view, palette::background), 100);
}

TEST(TrackPages, SaveWritesTheFieldsAndTheGridAndTheDeckFollows)
{
    WindowFixture w;
    ASSERT_TRUE(w.open());
    w.window->tabBar().select(tabs::Sub::stem);
    auto& pages = w.window->trackPages();
    pages.stemPage().typeInto(Field::genre, "Techno");
    EXPECT_TRUE(w.window->hasUnsavedEdits());

    w.window->tabBar().select(tabs::Sub::grid);
    pages.gridPage().press(GridPage::Action::beatLater);
    const auto grid = w.window->session().decks().deck(0).player().getBeatGrid();
    EXPECT_NEAR(grid.firstBeat, 1.0, 1e-9) << "the deck plays to the edited grid at once";

    const auto ctrl = juce::ModifierKeys::commandModifier;
    EXPECT_TRUE(w.window->keyPressedInContent(juce::KeyPress('z', ctrl, 0))) << "Ctrl+Z undoes the grid edit here";
    EXPECT_NEAR(pages.edit()->grid().grid()->firstBeat, 0.5, 1e-9);
    EXPECT_TRUE(w.window->keyPressedInContent(juce::KeyPress('z', ctrl | juce::ModifierKeys::shiftModifier, 0)));
    EXPECT_NEAR(pages.edit()->grid().grid()->firstBeat, 1.0, 1e-9);

    pages.gridPage().press(GridPage::Action::save);
    EXPECT_FALSE(w.window->hasUnsavedEdits()) << w.window->status();
    const auto saved = a3t::openTrack(w.t.file).data;
    EXPECT_EQ(saved.track.genre, "Techno");
    ASSERT_TRUE(saved.analysis.grid.has_value());
    EXPECT_NEAR(saved.analysis.grid->firstBeat, 1.0, 1e-9);
    EXPECT_TRUE(saved.analysis.grid->corrected);
    EXPECT_EQ(saved.track.tags.size(), 3u);
    EXPECT_EQ(w.window->session().track()->open.data.track.genre, "Techno") << "the deck's track is the file's now";
    EXPECT_TRUE(w.window->status().contains("Saved")) << w.window->status();

    // A second save after another edit uses the new stamp.
    pages.gridPage().press(GridPage::Action::msLater);
    EXPECT_TRUE(w.window->saveEdits()) << w.window->status();
    EXPECT_NEAR(a3t::openTrack(w.t.file).data.analysis.grid->firstBeat, 1.01, 1e-9);
}

TEST(TrackPages, CtrlSTakesWhatIsTypedInAField)
{
    WindowFixture w;
    ASSERT_TRUE(w.open());
    w.window->tabBar().select(tabs::Sub::stem);
    auto& field = w.window->trackPages().stemPage().field(Field::label);
    field.setText("Drumcode", juce::dontSendNotification); // typed, no Return, still focused
    const auto ctrl = juce::ModifierKeys::commandModifier;
    EXPECT_TRUE(w.window->keyPressedInContent(juce::KeyPress('s', ctrl, 0)));
    EXPECT_EQ(a3t::openTrack(w.t.file).data.track.label, "Drumcode") << w.window->status();
}

TEST(TrackPages, RevertGoesBackToTheFile)
{
    WindowFixture w;
    ASSERT_TRUE(w.open());
    w.window->tabBar().select(tabs::Sub::grid);
    auto& pages = w.window->trackPages();
    pages.gridPage().press(GridPage::Action::beatLater);
    pages.gridPage().press(GridPage::Action::revert);
    EXPECT_FALSE(w.window->hasUnsavedEdits());
    EXPECT_NEAR(w.window->session().decks().deck(0).player().getBeatGrid().firstBeat, 0.5, 1e-9)
        << "the deck's grid goes back too";
}


// Pictures of both pages (A3TUNES_TEST_PICTURES: the folder; A3TUNES_TEST_SET_A: a real .a3mkv, opened read-only,
// else the fixture).
TEST(TrackPages, PicturesWhenAsked)
{
    const auto folder = juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_PICTURES", {});
    if (folder.isEmpty())
        GTEST_SKIP() << "A3TUNES_TEST_PICTURES is not set";
    WindowFixture w;
    const auto set = juce::File(juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_SET_A", w.t.file.getFullPathName()));
    w.window->openFile(set);
    ASSERT_TRUE(uitest::pumpUntil([&] { return w.window->session().track() != nullptr && !w.window->session().loading(); },
                                  120000));
    w.window->session().transport().seekFrames(44100 * 60);
    for (const auto& [sub, name] : {std::pair{tabs::Sub::stem, "tunes-stem.png"}, std::pair{tabs::Sub::grid, "tunes-grid.png"}})
    {
        w.window->tabBar().select(sub);
        w.window->refreshTransport();
        const auto out = juce::File(folder).getChildFile(name);
        out.deleteFile();
        juce::FileOutputStream stream(out);
        ASSERT_TRUE(juce::PNGImageFormat().writeImageToStream(w.snapshot(), stream));
    }
}

namespace
{
// The window with the track's folder as its library, so the library lists the track.
void withLibrary(WindowFixture& w)
{
    w.window = std::make_unique<MainWindow>(w.t.temp.dir, w.t.temp.dir.getChildFile("state/library.json"));
    w.window->setSize(width, 1080);
    w.window->askAboutUnsaved = [](std::function<void(MainWindow::UnsavedChoice)> reply) {
        reply(MainWindow::UnsavedChoice::discard);
    };
}
} // namespace

// EDIT > TAGS (mockup tunes-tags-2026-12-17): a tap writes the tag into the file at once, the library's row and the
// tag filter know it, and the STEM page's MY TAGS shows it (it is the same myTags).
TEST(TrackPages, TheTagsKeyShowsTheTagsPageAndATapWritesTheFile)
{
    WindowFixture w;
    withLibrary(w);
    ASSERT_TRUE(uitest::pumpUntil([&] { return !w.window->scanning(); }));
    ASSERT_TRUE(w.open());
    w.window->tabBar().select(tabs::Sub::tags);
    auto& pages = w.window->trackPages();
    ASSERT_EQ(pages.page(), TrackPages::Page::tags);
    auto& page = pages.tagsPage();
    EXPECT_TRUE(page.isVisible());
    EXPECT_FALSE(pages.stemPage().isVisible());
    ASSERT_NE(page.chip("Deep House"), nullptr) << "the default vocabulary";

    page.tap("Deep House");
    EXPECT_TRUE(page.chip("Deep House")->isOn()) << "shown at once, the file follows";
    ASSERT_TRUE(uitest::pumpUntil([&] { return pages.edit()->text(Field::myTags) == "Deep House"; }));
    EXPECT_EQ(a3t::openTrack(w.t.file).data.track.myTags, juce::StringArray{"Deep House"});
    EXPECT_FALSE(pages.dirty()) << "a written tag is no unsaved edit";

    page.tap("Peak");
    ASSERT_TRUE(uitest::pumpUntil([&] { return pages.edit()->text(Field::myTags) == "Deep House, Peak"; }));
    EXPECT_EQ(a3t::openTrack(w.t.file).data.track.myTags, (juce::StringArray{"Deep House", "Peak"}))
        << "the second write is not refused as changed on disk";

    auto& library = w.window->library();
    ASSERT_EQ(library.rowCount(), 1);
    library.toggleTag("Peak");
    EXPECT_EQ(library.countText(), "1 of 1 tracks") << "the library's entry was read again";
    EXPECT_TRUE(library.tagPanel().chip("Peak")->isOn());
}

// Review M4: the write runs off the message thread (its result comes back through the message loop), and taps made
// meanwhile are kept: the last one asked is written next, nothing is lost.
TEST(TrackPages, TagTapsAreWrittenOffTheMessageThreadAndNoneIsLost)
{
    WindowFixture w;
    ASSERT_TRUE(w.open());
    w.window->tabBar().select(tabs::Sub::tags);
    auto& pages = w.window->trackPages();
    auto& page = pages.tagsPage();
    page.tap("Deep House");
    page.tap("Peak");
    page.tap("Vocal");
    EXPECT_TRUE(page.chip("Deep House")->isOn());
    EXPECT_TRUE(page.chip("Vocal")->isOn()) << "every tap shows at once";
    EXPECT_EQ(pages.edit()->text(Field::myTags), "") << "the result comes back through the message loop, not in the tap";
    ASSERT_TRUE(uitest::pumpUntil([&] { return pages.edit()->text(Field::myTags) == "Deep House, Peak, Vocal"; }));
    EXPECT_EQ(a3t::openTrack(w.t.file).data.track.myTags, (juce::StringArray{"Deep House", "Peak", "Vocal"}));
    EXPECT_FALSE(pages.dirty());
}

// Review M1: MY TAGS typed on STEM (not saved) is the TAGS page's starting point too, so a tap there writes it along
// instead of dropping it.
TEST(TrackPages, ATagTapKeepsTheMyTagsTypedOnStem)
{
    WindowFixture w;
    ASSERT_TRUE(w.open());
    auto& pages = w.window->trackPages();
    ASSERT_EQ(pages.edit()->setText(Field::myTags, "rare"), "");
    pages.stemPage().refresh(); // as if typed there: the field shows it
    w.window->tabBar().select(tabs::Sub::tags);
    auto& page = pages.tagsPage();
    EXPECT_EQ(page.freeText().getText(), "rare") << "TAGS shows what STEM shows";
    page.tap("Deep House");
    ASSERT_TRUE(uitest::pumpUntil([&] { return pages.edit()->text(Field::myTags) == "rare, Deep House"; }));
    EXPECT_EQ(a3t::openTrack(w.t.file).data.track.myTags, (juce::StringArray{"rare", "Deep House"}));
    EXPECT_FALSE(pages.dirty());
}

// + tag on the page reaches the library's filter: one vocabulary, saved beside the index.
TEST(TrackPages, ANewTagIsTheLibrarysToo)
{
    WindowFixture w;
    ASSERT_TRUE(w.open());
    w.window->tabBar().select(tabs::Sub::tags);
    auto& page = w.window->trackPages().tagsPage();
    page.startAdding(1);
    page.typeName("Sax");
    EXPECT_NE(w.window->library().tagPanel().chip("Sax"), nullptr);
    const auto saved = w.t.temp.dir.getChildFile("state/tags.json");
    ASSERT_TRUE(saved.existsAsFile());
    EXPECT_TRUE(saved.loadFileAsString().contains("Sax"));
}

// EDIT TAGS (mockup tunes-tag-editor-2026-12-17): the editor in the TAGS page's place; a rename rewrites every track
// that has the tag, the library and the loaded deck follow, UNDO writes them back, DONE goes back to TAGS.
namespace
{
juce::File otherTagged(WindowFixture& w)
{
    tiny::Spec spec;
    spec.stems = 1;
    spec.seconds = 0.5;
    spec.myTags = juce::StringArray{"vocal", "rolling"};
    return tiny::write(w.t.temp.dir, "other", spec);
}

TagEditor& openEditor(WindowFixture& w)
{
    w.window->tabBar().select(tabs::Sub::tags);
    auto& pages = w.window->trackPages();
    pages.tagsPage().editTagsKey().triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    return pages.tagEditor();
}
} // namespace

TEST(TrackPages, TheTagEditorRenamesATagOnEveryTrack)
{
    WindowFixture w;
    const auto other = otherTagged(w);
    withLibrary(w);
    ASSERT_TRUE(uitest::pumpUntil([&] { return !w.window->scanning(); }));
    ASSERT_TRUE(w.open());
    w.window->tabBar().select(tabs::Sub::tags);
    auto& pages = w.window->trackPages();
    pages.tagsPage().tap("Vocal");
    ASSERT_TRUE(uitest::pumpUntil([&] { return pages.edit()->text(Field::myTags) == "Vocal"; })) << "written";
    auto& editor = openEditor(w);
    ASSERT_TRUE(editor.isVisible());
    ASSERT_TRUE(editor.isOpen());
    EXPECT_FALSE(pages.tagsPage().isVisible());
    editor.selectTag("Vocal");
    EXPECT_EQ(editor.countShown("Vocal"), 2) << "the library's tracks";

    editor.startNaming(TagEditor::Naming::renameTag);
    editor.nameField().setText("Vocals", false);
    editor.confirmName();
    EXPECT_EQ(a3t::openTrack(other).data.track.myTags, (juce::StringArray{"Vocals", "rolling"}));
    EXPECT_EQ(a3t::openTrack(w.t.file).data.track.myTags, juce::StringArray{"Vocals"});
    EXPECT_EQ(pages.edit()->text(Field::myTags), "Vocals") << "the loaded deck follows";
    EXPECT_NE(w.window->library().tagPanel().chip("Vocals"), nullptr);
    w.window->library().toggleTag("Vocals");
    EXPECT_EQ(w.window->library().countText(), "2 of 2 tracks") << "the library's rows were read again";
    w.window->library().clearTags();

    editor.undo();
    EXPECT_EQ(a3t::openTrack(other).data.track.myTags, (juce::StringArray{"vocal", "rolling"})) << "as it was, case too";
    EXPECT_EQ(a3t::openTrack(w.t.file).data.track.myTags, juce::StringArray{"Vocal"});

    editor.done();
    EXPECT_FALSE(editor.isVisible());
    EXPECT_TRUE(pages.tagsPage().isVisible());
    EXPECT_TRUE(pages.tagsPage().chip("Vocal")->isOn());
    const auto saved = w.t.temp.dir.getChildFile("state/tags.json").loadFileAsString();
    EXPECT_TRUE(saved.contains("\"Vocal\"")) << saved;
    EXPECT_FALSE(saved.contains("Vocals")) << saved;
}

TEST(TrackPages, ShowTheTracksOpensTheLibraryOnThatTag)
{
    WindowFixture w;
    otherTagged(w);
    withLibrary(w);
    ASSERT_TRUE(uitest::pumpUntil([&] { return !w.window->scanning(); }));
    ASSERT_TRUE(w.open());
    auto& editor = openEditor(w);
    editor.selectTag("Vocal");
    editor.askDeleteTag();
    ASSERT_EQ(editor.mode(), TagEditor::Mode::deleting);
    editor.showTracksKey().triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    EXPECT_FALSE(editor.isOpen());
    EXPECT_EQ(w.window->tabBar().model().active(), tabs::Tab::play);
    auto& library = w.window->library();
    EXPECT_EQ(library.view(), LibraryList::View::tags);
    EXPECT_EQ(library.filterText(), "Vocal");
    EXPECT_EQ(library.countText(), "1 of 2 tracks");
}

TEST(TrackPages, LeavingTheTagsPageClosesTheEditor)
{
    WindowFixture w;
    ASSERT_TRUE(w.open());
    auto& editor = openEditor(w);
    ASSERT_TRUE(editor.isOpen());
    w.window->tabBar().select(tabs::Sub::stem);
    EXPECT_FALSE(editor.isOpen()) << "UNDO ends with the page";
    EXPECT_FALSE(editor.isVisible());
}

// Pictures of EDIT > TAGS and LIVE's library on its TAGS page for the review (A3TUNES_TEST_PICTURES: a folder).
TEST(TrackPages, TagsPicturesForTheReview)
{
    const auto folder = juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_PICTURES", {});
    if (folder.isEmpty())
        GTEST_SKIP() << "A3TUNES_TEST_PICTURES is not set";
    WindowFixture w;
    withLibrary(w);
    ASSERT_TRUE(uitest::pumpUntil([&] { return !w.window->scanning(); }));
    ASSERT_TRUE(w.open());
    w.window->tabBar().select(tabs::Sub::tags);
    auto& page = w.window->trackPages().tagsPage();
    for (const auto* tag : {"Deep House", "Melodic", "Bassline", "Pads", "Peak", "Sunrise"})
        page.tap(tag);
    page.typeFreeText("rolling, sunrise-set");
    const auto write = [&](const juce::String& name) {
        const auto out = juce::File(folder).getChildFile(name);
        out.deleteFile();
        juce::FileOutputStream stream(out);
        ASSERT_TRUE(juce::PNGImageFormat().writeImageToStream(w.snapshot(), stream));
    };
    write("tunes-tags-page.png");
    w.window->tabBar().select(tabs::Tab::play);
    auto& library = w.window->library();
    library.setView(LibraryList::View::tags);
    library.toggleTag("Deep House");
    library.toggleTag("Peak");
    write("tunes-tags-live.png");
}
