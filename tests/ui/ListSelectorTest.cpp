// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// Every list of the window wears the one selector (ListRow.h): the row's ground, from its first to its last pixel
// column, says selected or under the mouse; no outline, no orange. Each page is painted and its pixels are read.
#include "MessagePump.h"
#include "SpeakerFixtures.h"
#include "TrackPagesFixture.h"
#include "ui/CuePage.h"
#include "ui/HotCues.h"
#include "ui/LibraryList.h"
#include "ui/ListRow.h"
#include "ui/LoopModel.h"
#include "ui/MainWindow.h"
#include "ui/NewA3mkvDialog.h"
#include "ui/Palette.h"
#include "ui/SettingsWindow.h"
#include "ui/StemPage.h"
#include "ui/TagEditor.h"

#include <gtest/gtest.h>

using namespace pagetest;

namespace
{
const auto idle = listrow::faceOf(false).ground;
const auto selectedGround = listrow::faceOf(true).ground;
const auto hoverGround = listrow::faceOf(false, true).ground;

// The first and the last pixel column of `row` are its ground, top to bottom.
void expectGround(const juce::Image& image, juce::Rectangle<int> row, juce::Colour ground, const juce::String& what)
{
    ASSERT_FALSE(row.isEmpty()) << what;
    ASSERT_TRUE(image.getBounds().contains(row)) << what;
    for (const auto x : {row.getX(), row.getRight() - 1})
        for (int y = row.getY(); y < row.getBottom(); ++y)
            ASSERT_EQ(image.getPixelAt(x, y), ground) << what << " at " << x << ", " << y;
}

bool whiteIn(const juce::Image& image, juce::Rectangle<int> area)
{
    for (int y = area.getY(); y < area.getBottom(); ++y)
        for (int x = area.getX(); x < area.getRight(); ++x)
            if (image.getPixelAt(x, y).getBrightness() > 0.95f)
                return true;
    return false;
}

IndexedTrack track(const juce::String& path, const juce::String& title, const juce::String& tag, bool missing = false)
{
    IndexedTrack t;
    t.file = juce::File(path);
    t.uuid = path;
    t.info.title = title;
    t.info.artist = "Artist";
    t.info.status = a3t::Status::ok;
    t.myTags = {tag};
    t.missing = missing;
    return t;
}

struct Library
{
    LibraryList list;

    Library()
    {
        list.setSize(1904, 600);
        list.setVocabulary(tags::Vocabulary({{"Genre", juce::StringArray{"Deep House", "Techno"}}}));
        list.setTracks({track("/lib/a.a3mkv", "Humanoid", "Techno"), track("/lib/b.a3mkv", "Damaio", "Techno"),
                        track("/lib/c.a3mkv", "Glow", "Deep House"), track("/lib/d.a3mkv", "Gone", "Techno", true)});
        list.setRoots({juce::File("/lib")});
        Playlist warm;
        warm.name = "Warmup";
        list.setPlaylists({warm});
        list.setOpenNodes({"tags:Genre"});
        uitest::pumpFor(30); // the tree lays its items out asynchronously
    }
    juce::Rectangle<int> sourceRow(const juce::String& key)
    {
        // Its own row: getItemPosition's height counts an open item's children.
        const auto* item = list.treeItem(key);
        return {list.sourcesArea().getX(), list.sourcesArea().getY() + item->getItemPosition(true).getY(),
                list.sourcesArea().getWidth(), item->getItemHeight()};
    }
    void hoverSource(const juce::String& key)
    {
        list.treeHover().moveTo((sourceRow(key).getCentre() - list.sourcesArea().getPosition()));
    }
    void hoverTrack(int row) { list.tableHover().moveTo(list.rowBounds(row).getCentre() - list.tableArea().getPosition()); }
    juce::Image picture() { return paint(list); }
};

juce::Rectangle<int> treeRow(juce::TreeView& tree, const juce::TreeViewItem& item)
{
    const auto at = item.getItemPosition(true);
    return {0, at.getY(), tree.getWidth(), at.getHeight()};
}
} // namespace

// ---- the library ------------------------------------------------------------------------------------------------

TEST(LibraryList, TheSelectionReachesBothEdges)
{
    Library l;
    l.list.selectRow(1);
    const auto image = l.picture();
    expectGround(image, l.list.rowBounds(1), selectedGround, "the selected track");
    expectGround(image, l.list.rowBounds(0), idle, "a track");
    expectGround(image, l.sourceRow("all"), selectedGround, "the shown source, its indent too");
    expectGround(image, l.sourceRow("folder:/lib"), idle, "a folder");
    EXPECT_FALSE(orangeIn(image, l.list.rowBounds(1)));
}

TEST(LibraryList, TheRowUnderTheMouseIsLighterAndASelectedOneStaysAsItIs)
{
    Library l;
    l.list.selectRow(1);
    l.hoverTrack(2);
    l.hoverSource("folder:/lib");
    auto image = l.picture();
    expectGround(image, l.list.rowBounds(2), hoverGround, "the track under the mouse");
    expectGround(image, l.sourceRow("folder:/lib"), hoverGround, "the folder under the mouse");
    l.hoverTrack(1);
    l.hoverSource("all");
    image = l.picture();
    expectGround(image, l.list.rowBounds(1), selectedGround, "selected and under the mouse");
    expectGround(image, l.list.rowBounds(2), idle, "left again");
    expectGround(image, l.sourceRow("all"), selectedGround, "the shown source under the mouse");
    l.hoverTrack(3);
    image = l.picture();
    expectGround(image, l.list.rowBounds(3), listrow::faceOf(false, false, false, true).ground, "a missing one does not answer");
}

TEST(LibraryList, AMissingRowsStatusIsAsReadableAsTheRestOfTheRow)
{
    Library l;
    const auto image = l.picture();
    const auto brightest = [&](int column) {
        const auto cell = l.list.cellBounds(3, column);
        float best = 0.0f;
        for (int y = cell.getY(); y < cell.getBottom(); ++y)
            for (int x = cell.getX(); x < cell.getRight(); ++x)
                best = std::max(best, image.getPixelAt(x, y).getBrightness());
        return best;
    };
    EXPECT_EQ(l.list.textAt(3, LibraryList::status), "missing");
    EXPECT_NEAR(brightest(LibraryList::status), brightest(LibraryList::artist), 0.05f);
}

TEST(LibraryList, ATrackOnADeckTurnsWhiteOnTheSelectedRow)
{
    Library l;
    DeckLoads loads;
    loads.set(0, juce::File("/lib/a.a3mkv"));
    l.list.setDeckLoads(loads);
    const auto artist = l.list.cellBounds(0, LibraryList::artist);
    EXPECT_FALSE(whiteIn(l.picture(), artist));
    l.list.selectRow(0);
    EXPECT_TRUE(whiteIn(l.picture(), artist));
}

// "Library" groups as FOLDERS, PLAYLISTS and TAGS do: it opens and closes and is never the shown source.
TEST(LibraryList, LibraryIsAHeadingOverAllTracks)
{
    Library l;
    auto* library = l.list.treeItem("library");
    ASSERT_NE(library, nullptr);
    EXPECT_FALSE(library->canBeSelected());
    ASSERT_EQ(library->getNumSubItems(), 1);
    EXPECT_EQ(library->getSubItem(0)->getUniqueName(), "all");
    EXPECT_TRUE(library->isOpen());
    const auto heading = l.sourceRow("library"), all = l.sourceRow("all"), folders = l.sourceRow("folders");
    EXPECT_EQ(all.getY(), heading.getBottom());
    EXPECT_EQ(folders.getY(), all.getBottom());
    EXPECT_EQ(l.list.treeItem("library")->getItemPosition(true).getX(), l.list.treeItem("folders")->getItemPosition(true).getX());
    EXPECT_EQ(l.list.treeItem("all")->getItemPosition(true).getX(),
              l.list.treeItem("folder:/lib")->getItemPosition(true).getX());
    EXPECT_GT(uitest::pixelsUnlike(l.picture(), heading, idle), 10) << "its name is painted";

    l.list.clickTreeItem("folder:/lib");
    l.list.clickTreeItem("library");
    EXPECT_FALSE(library->isOpen());
    EXPECT_TRUE(l.list.treeItem("folder:/lib")->isSelected()) << "the shown source stays";
    l.list.clickTreeItem("library");
    EXPECT_TRUE(library->isOpen());
}

TEST(LibraryList, ThePlaylistViewHasItsHeadingToo)
{
    Library l;
    l.list.setView(LibraryList::View::playlist);
    uitest::pumpFor(30);
    ASSERT_NE(l.list.treeItem("playlists"), nullptr);
    EXPECT_EQ(l.list.treeItem("library"), nullptr);
    EXPECT_EQ(l.sourceRow("playlist:0").getY(), l.sourceRow("playlists").getBottom());
    const auto image = l.picture();
    EXPECT_GT(uitest::pixelsUnlike(image, l.sourceRow("playlists"), idle), 10);
    expectGround(image, l.sourceRow("playlist:0"), selectedGround, "the shown playlist");
}

TEST(LibraryList, ASwitchedOnTagLooksLikeTheSelectedRow)
{
    Library l;
    l.list.clickTreeItem("tag:Techno");
    l.list.clickTreeItem("tag:Deep House");
    const auto image = l.picture();
    for (const auto* key : {"tag:Techno", "tag:Deep House", "all"})
    {
        expectGround(image, l.sourceRow(key), selectedGround, key);
        EXPECT_FALSE(orangeIn(image, l.sourceRow(key))) << key;
        EXPECT_TRUE(whiteIn(image, l.sourceRow(key))) << key;
    }
}

// ---- Settings ---------------------------------------------------------------------------------------------------

TEST(SettingsWindow, ItsPagesAndFoldersWearTheOneSelector)
{
    tiny::TempDir temp;
    const auto home = temp.dir.getChildFile("home");
    home.createDirectory();
    MainWindow window({}, home.getChildFile("library.json"),
                      {settingsFolderIn(home), {home, {}, {}}, {}, speakerfix::emptyPlaces(temp.dir.getChildFile("machine"))});
    window.openSettings();
    auto& panel = *window.settingsPanel();
    for (const auto* name : {"one", "two", "three"})
    {
        const auto folder = temp.dir.getChildFile(name);
        folder.createDirectory();
        panel.addRoot(folder);
    }
    uitest::pumpFor(30);

    auto& tree = panel.pageTree();
    auto& shown = panel.pageItem(SettingsPanel::Page::folders);
    auto& other = panel.pageItem(SettingsPanel::Page::discogs);
    panel.pageHover().moveTo(treeRow(tree, other).getCentre());
    auto image = paint(tree);
    expectGround(image, treeRow(tree, shown), selectedGround, "the shown page");
    expectGround(image, treeRow(tree, other), hoverGround, "the page under the mouse");
    expectGround(image, treeRow(tree, panel.pageItem(SettingsPanel::Page::ambisonic)), idle, "a page");

    auto& folders = panel.folderList();
    panel.selectRoot(1);
    panel.folderHover().moveTo(folders.getRowPosition(2, true).getCentre());
    image = paint(folders);
    EXPECT_EQ(folders.getRowPosition(0, true).getX(), 0) << "no outline round the list";
    expectGround(image, folders.getRowPosition(0, true), idle, "a folder");
    expectGround(image, folders.getRowPosition(1, true), selectedGround, "the selected folder");
    expectGround(image, folders.getRowPosition(2, true), hoverGround, "the folder under the mouse");
}

// ---- the track pages --------------------------------------------------------------------------------------------

TEST(StemPage, ItsRowsWearTheOneSelector)
{
    Track t;
    TrackEdit edit(t.loaded->open.data);
    StemPage page;
    page.setLineHeight(line);
    page.setSize(width, height);
    page.setTrack(t.loaded, &edit);
    page.selectStem(1);
    page.stemHover().moveTo(page.stemRowArea(3).getCentre());
    const auto image = paint(page);
    // Its first columns are the stem's colour; the ground runs from there to the last column.
    const auto ground = [&](int stem) {
        const auto row = page.stemRowArea(stem);
        int x = row.getX();
        while (x < row.getRight() && image.getPixelAt(x, row.getY()) == page.stemColour(stem))
            ++x;
        EXPECT_GT(x, row.getX()) << stem << ": the stem's own colour";
        return row.withLeft(x);
    };
    expectGround(image, ground(0), idle, "a stem");
    expectGround(image, ground(1), selectedGround, "the selected stem");
    expectGround(image, ground(3), hoverGround, "the stem under the mouse");
    EXPECT_EQ(page.stemRowArea(1).getY(), page.stemRowArea(0).getBottom()) << "one list, no gaps";

    auto& tagList = page.tagList();
    page.tagHover().moveTo(tagList.getRowPosition(1, true).getCentre());
    const auto tagImage = paint(tagList);
    expectGround(tagImage, tagList.getRowPosition(0, true), idle, "a tag");
    expectGround(tagImage, tagList.getRowPosition(1, true), hoverGround, "the tag under the mouse");
}

TEST(CuePage, ItsRowsWearTheOneSelector)
{
    Track t;
    TrackEdit edit(t.loaded->open.data);
    HotCues cues;
    LoopModel loops;
    cues.put(0, 2.5, 8.0);
    CuePage page;
    page.setLineHeight(line);
    page.setSize(width, height);
    page.setTrack(t.loaded, &edit, &cues, &loops);
    page.select(1);
    page.rowHover().moveTo(page.rowArea(4).getCentre());
    const auto image = paint(page);
    expectGround(image, page.rowArea(0), idle, "a pad");
    expectGround(image, page.rowArea(1), selectedGround, "the selected pad");
    expectGround(image, page.rowArea(4), hoverGround, "the pad under the mouse");
    EXPECT_FALSE(orangeIn(image, page.rowArea(1))) << "an empty pad: no outline";
    EXPECT_EQ(page.rowArea(2).getY(), page.rowArea(0).getBottom()) << "one list, no gaps";
}

TEST(TagEditor, ItsGroupRowsWearTheOneSelector)
{
    TagEditor editor;
    editor.setSize(1900, 1000);
    editor.setLineHeight(26);
    editor.open(tags::Vocabulary({{"Genre", juce::StringArray{"Techno"}}, {"Mood", juce::StringArray{"Dark"}},
                                  {"Situation", juce::StringArray{"Peak"}}}),
                {}, {});
    editor.selectGroup(1);
    editor.groupHover().moveTo(editor.groupRow(2).getBounds().getCentre());
    const auto expectRow = [&](int group, juce::Colour ground, const char* what) {
        auto& row = editor.groupRow(group);
        expectGround(paint(row), row.getLocalBounds(), ground, what);
    };
    expectRow(0, idle, "a group");
    expectRow(1, selectedGround, "the selected group");
    expectRow(2, hoverGround, "the group under the mouse");
    EXPECT_EQ(editor.groupRow(1).getY(), editor.groupRow(0).getBottom()) << "one list, no gaps";
}

TEST(NewA3mkvDialog, ItsStemsStandOnTheListsGround)
{
    NewA3mkvDialog dialog;
    dialog.setLineHeight(line);
    dialog.setSize(width, height);
    dialog.open();
    const auto image = paint(dialog);
    for (int stem = 0; stem < a3t::numStems; ++stem)
        EXPECT_EQ(image.getPixelAt(dialog.stemNumberArea(stem).getX(), dialog.stemNumberArea(stem).getY()), idle) << stem;
}

// Not a check: every state of a row at once (selected, under the mouse, missing, on a deck, two tags on), when
// A3TUNES_TEST_PICTURES names a folder.
TEST(LibraryList, SelectorPictureWhenAsked)
{
    const auto folder = juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_PICTURES", {});
    if (folder.isEmpty())
        GTEST_SKIP() << "A3TUNES_TEST_PICTURES is not set";
    Library l;
    l.list.setSize(1366, 420);
    uitest::pumpFor(30);
    DeckLoads loads;
    loads.set(0, juce::File("/lib/a.a3mkv"));
    l.list.setDeckLoads(loads);
    l.list.clickTreeItem("tag:Techno");
    l.list.selectRow(1);
    l.hoverTrack(0);
    l.hoverSource("folder:/lib");
    const auto out = juce::File(folder).getChildFile("list-selector.png");
    out.deleteFile();
    juce::FileOutputStream stream(out);
    ASSERT_TRUE(stream.openedOk());
    EXPECT_TRUE(juce::PNGImageFormat().writeImageToStream(l.picture(), stream));
}
