// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/LibraryColumns.h"
#include "ui/LibraryList.h"
#include "ui/OnScreenKeyboard.h"
#include "ui/Palette.h"
#include "UiTestImages.h"

#include <gtest/gtest.h>

#include <stdexcept>

namespace
{
IndexedTrack track(const juce::String& path, const juce::String& title, const juce::String& artist, double seconds,
                   const juce::String& uuid, bool missing = false)
{
    IndexedTrack t;
    t.file = juce::File(path);
    t.uuid = uuid;
    t.info.title = title;
    t.info.artist = artist;
    t.info.lengthSeconds = seconds;
    t.info.status = a3t::Status::ok;
    t.missing = missing;
    return t;
}

std::vector<IndexedTrack> threeTracks()
{
    return {track("/lib/a.a3mkv", "Humanoid", "Bec", 240.0, "ua"),
            track("/lib/b.a3mkv", "Gone", "Nobody", 300.0, "ub", true),
            track("/lib/sub/c.a3mkv", "Damaio", "ENVY", 180.0, "uc")};
}

// The brightest red+green+blue sum in an area: text in `palette::text` is brighter than dim text.
int brightest(const juce::Image& image, juce::Rectangle<int> area)
{
    const juce::Image::BitmapData pixels(image, juce::Image::BitmapData::readOnly);
    area = area.getIntersection(image.getBounds());
    int best = 0;
    for (int y = area.getY(); y < area.getBottom(); ++y)
        for (int x = area.getX(); x < area.getRight(); ++x)
        {
            const auto c = pixels.getPixelColour(x, y);
            best = std::max(best, c.getRed() + c.getGreen() + c.getBlue());
        }
    return best;
}

juce::StringArray titles(const LibraryList& list)
{
    juce::StringArray out;
    for (int row = 0; row < list.rowCount(); ++row)
        out.add(list.textAt(row, LibraryList::title));
    return out;
}
} // namespace

TEST(LibraryList, PaintsOneRowPerTrackAndAMissingRowDimmer)
{
    LibraryList list;
    list.setSize(900, 400);
    list.setTracks(threeTracks());
    ASSERT_EQ(list.rowCount(), 3);

    const auto image = list.createComponentSnapshot(list.getLocalBounds());
    for (int row = 0; row < 3; ++row)
    {
        const auto area = list.rowBounds(row);
        ASSERT_FALSE(area.isEmpty()) << row;
        EXPECT_GT(uitest::pixelsUnlike(image, area, image.getPixelAt(area.getX(), area.getY())), 20) << "row " << row << " has text";
    }
    EXPECT_TRUE(list.rowBounds(3).isEmpty() || uitest::pixelsUnlike(image, list.rowBounds(3), palette::well) == 0);
    EXPECT_LT(brightest(image, list.rowBounds(1)), brightest(image, list.rowBounds(2)))
        << "the missing row is drawn dimmer";
    EXPECT_EQ(list.textAt(1, LibraryList::status), "missing");
    EXPECT_EQ(list.textAt(0, LibraryList::length), "4:00");
}

TEST(LibraryList, OnOpenFiresForTheSelectedFile)
{
    LibraryList list;
    list.setSize(900, 400);
    list.setTracks(threeTracks());
    juce::File opened;
    list.onOpen = [&opened](const juce::File& file) { opened = file; };

    list.selectRow(2);
    list.openSelected();
    EXPECT_EQ(opened, juce::File("/lib/sub/c.a3mkv"));

    opened = juce::File();
    list.openRow(1);
    EXPECT_EQ(opened, juce::File()) << "a missing file is not opened";
}

TEST(LibraryList, SearchFiltersAndSortingOrdersTheRows)
{
    LibraryList list;
    list.setSize(900, 400);
    list.setTracks(threeTracks());

    list.sortBy(LibraryList::title, true);
    EXPECT_EQ(titles(list), (juce::StringArray{"Damaio", "Gone", "Humanoid"}));
    list.sortBy(LibraryList::length, false);
    EXPECT_EQ(titles(list), (juce::StringArray{"Gone", "Humanoid", "Damaio"}));

    list.setSearchText("envy");
    EXPECT_EQ(titles(list), juce::StringArray{"Damaio"});
    list.setSearchText("");
    EXPECT_EQ(list.rowCount(), 3);
}

TEST(LibraryList, APlaylistShowsItsOwnOrderWithoutAbsentFilesAndDroppedTracksAreAdded)
{
    LibraryList list;
    list.setSize(900, 400);
    const auto tracks = threeTracks();
    list.setTracks(tracks);
    Playlist set;
    set.name = "Set";
    PlaylistEntry c, a, foreign;
    c.uuid = "uc";
    c.path = "/moved/c.a3mkv";
    a.uuid = "ua";
    a.path = "/lib/a.a3mkv";
    foreign.path = "/elsewhere/song.mp3";
    foreign.title = "Foreign";
    set.entries = {c, a, foreign};
    list.setPlaylists({set});

    // An entry whose file is not there (decided 2026-12-20) is not shown; the playlist keeps it, so it is back once
    // its file is.
    list.showPlaylist(0);
    EXPECT_EQ(titles(list), (juce::StringArray{"Damaio", "Humanoid"}));

    int addedTo = -1;
    std::vector<int> added;
    list.onAddToPlaylist = [&](int playlist, std::vector<int> trackIndices) {
        addedTo = playlist;
        added = std::move(trackIndices);
    };
    list.showAll();
    juce::SparseSet<int> rows;
    rows.addRange({0, 1});
    rows.addRange({2, 3});
    list.dropTracks(0, list.dragDescription(rows));
    EXPECT_EQ(addedTo, 0);
    EXPECT_EQ(added, (std::vector<int>{0, 2}));

    added.clear();
    list.dropTracks(0, juce::var("something else"));
    EXPECT_TRUE(added.empty()) << "a foreign drag adds nothing";
}

// A folder shows its own files, not its sub-folders' (decided 2026-12-20: the sub-folders are in the tree under
// it; "All tracks" is everything).
TEST(LibraryList, AFolderShowsItsOwnFiles)
{
    LibraryList list;
    list.setSize(900, 400);
    list.setTracks(threeTracks());
    list.setRoots({juce::File("/lib/sub"), juce::File("/lib")});
    list.showFolder(0);
    EXPECT_EQ(titles(list), juce::StringArray{"Damaio"});
    list.showFolder(1);
    EXPECT_EQ(titles(list), (juce::StringArray{"Humanoid", "Gone"}));
    list.showFolder(juce::File("/lib/sub"));
    EXPECT_EQ(titles(list), juce::StringArray{"Damaio"});
}

// ---- the PLAY page's browser: badges, the rows' A and B keys, taller rows, drags onto a deck ------

namespace
{
std::vector<IndexedTrack> fourTracks()
{
    auto tracks = threeTracks();
    tracks.push_back(track("/lib/d.a3mkv", "Ostrich", "Mara", 200.0, "ud"));
    return tracks; // rows by path: Humanoid, Gone (missing), Damaio, Ostrich
}

int pixelsNear(const juce::Image& image, juce::Rectangle<int> area, juce::Colour colour)
{
    const juce::Image::BitmapData pixels(image, juce::Image::BitmapData::readOnly);
    area = area.getIntersection(image.getBounds());
    int count = 0;
    for (int y = area.getY(); y < area.getBottom(); ++y)
        for (int x = area.getX(); x < area.getRight(); ++x)
        {
            const auto c = pixels.getPixelColour(x, y);
            count += std::abs(c.getRed() - colour.getRed()) + std::abs(c.getGreen() - colour.getGreen())
                             + std::abs(c.getBlue() - colour.getBlue()) < 30;
        }
    return count;
}

// A press and release of the left button at `at` (in `root`'s coordinates) on whatever is there.
void clickAt(juce::Component& root, juce::Point<int> at)
{
    auto* target = root.getComponentAt(at);
    ASSERT_NE(target, nullptr);
    const auto local = target->getLocalPoint(&root, at).toFloat();
    auto source = juce::Desktop::getInstance().getMainMouseSource();
    const auto now = juce::Time::getCurrentTime();
    const juce::MouseEvent down(source, local, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),
                                juce::MouseInputSource::defaultPressure, 0.0f, 0.0f, 0.0f, 0.0f, target, target, now, local,
                                now, 1, false);
    target->mouseDown(down);
    const juce::MouseEvent up(source, local, juce::ModifierKeys(), juce::MouseInputSource::defaultPressure, 0.0f, 0.0f,
                              0.0f, 0.0f, target, target, now, local, now, 1, false);
    target->mouseUp(up);
}
} // namespace

TEST(LibraryList, ATrackOnADeckCarriesItsBadgeAndIsDrawnDimmer)
{
    LibraryList list;
    list.setSize(900, 400);
    list.setTracks(fourTracks());
    DeckLoads loads;
    loads.set(0, juce::File("/lib/a.a3mkv"));
    loads.set(1, juce::File("/lib/sub/c.a3mkv"));
    list.setDeckLoads(loads);
    EXPECT_EQ(list.badgeAt(0), "A");
    EXPECT_EQ(list.badgeAt(2), "B");
    EXPECT_EQ(list.badgeAt(3), "");
    EXPECT_TRUE(list.rowIsOnADeck(0));
    EXPECT_FALSE(list.rowIsOnADeck(3));
    EXPECT_EQ(list.textAt(0, LibraryList::title), "Humanoid") << "the badge is not part of the title";

    const auto image = list.createComponentSnapshot(list.getLocalBounds());
    EXPECT_GT(pixelsNear(image, list.badgeArea(0), palette::selected), 10) << "A in orange";
    EXPECT_GT(pixelsNear(image, list.badgeArea(2), palette::deckB), 10) << "B in light grey";
    EXPECT_EQ(pixelsNear(image, list.badgeArea(3), palette::selected), 0);
    EXPECT_TRUE(list.cellBounds(0, LibraryList::title).contains(list.badgeArea(0))) << "left in the title's cell";
    EXPECT_LT(brightest(image, list.cellBounds(0, LibraryList::artist)), brightest(image, list.cellBounds(3, LibraryList::artist)))
        << "the loaded row is dimmer than one that is not";

    list.setDeckLoads({});
    EXPECT_EQ(list.badgeAt(0), "");
}

// The list has no load keys of its own (2026-12-12): a deck's LOAD key does it (pressLoad), a click on a row only
// selects it.
TEST(LibraryList, TheListHasNoLoadKeysOfItsOwn)
{
    LibraryList list;
    list.setVisible(true); // a hidden component takes no clicks (getComponentAt)
    list.setSize(900, 400);
    list.setTracks(fourTracks());
    std::vector<std::pair<int, juce::File>> loaded;
    list.onLoad = [&loaded](int deck, const juce::File& file) { loaded.emplace_back(deck, file); };

    for (const auto playBrowser : {false, true})
    {
        list.setPlayBrowser(playBrowser);
        for (auto* child : list.getChildren())
            if (auto* button = dynamic_cast<juce::TextButton*>(child))
                EXPECT_FALSE(button->getButtonText().startsWith("LOAD")) << "no LOAD A or LOAD B";
        const auto row = list.rowBounds(3);
        clickAt(list, {row.getRight() - 6, row.getCentreY()});
        clickAt(list, list.cellBounds(2, LibraryList::title).getCentre());
        EXPECT_TRUE(loaded.empty()) << "a click on a row only selects it";
    }

    list.selectRow(3);
    list.pressLoad(1);
    ASSERT_EQ(loaded.size(), 1u) << "a deck's LOAD key loads the highlighted row";
    EXPECT_EQ(loaded[0], std::make_pair(1, juce::File("/lib/d.a3mkv")));
}

TEST(LibraryList, TheRowsGrowWithTheScaleAndTheirTextDoesNot)
{
    LibraryList list;
    list.setSize(900, 600);
    list.setTracks(fourTracks());
    const auto usual = list.rowBounds(0).getHeight();
    ASSERT_GT(usual, 0);
    list.setRowScale(2.0f);
    EXPECT_NEAR(list.rowBounds(0).getHeight(), 2 * usual, 1);
    EXPECT_EQ(list.rowHeight(), list.rowBounds(0).getHeight());
    list.setRowScale(1.0f);
    EXPECT_EQ(list.rowBounds(0).getHeight(), usual);
}

TEST(LibraryList, ADragOfRowsNamesItsFirstTrack)
{
    LibraryList list;
    list.setSize(900, 400);
    list.setTracks(fourTracks());
    juce::SparseSet<int> rows;
    rows.addRange({2, 4});
    EXPECT_EQ(list.fileOfDrag(list.dragDescription(rows)), juce::File("/lib/sub/c.a3mkv"));
    juce::SparseSet<int> missing;
    missing.addRange({1, 2});
    EXPECT_EQ(list.fileOfDrag(list.dragDescription(missing)), juce::File()) << "a missing track loads nowhere";
    EXPECT_EQ(list.fileOfDrag(juce::var("something else")), juce::File());
    EXPECT_EQ(list.fileOfDrag(juce::var("a3tunes-tracks:99")), juce::File());
}

// The library's strip (mockup play-mirrored, 2026-12-09): BROWSE | PLAYLIST | TAGS, then the search,
// over the sources (left) and the table (right). TAGS is the tag filter's page (mockup tunes-tags-2026-12-17).
TEST(LibraryList, AStripOfViewKeysAndTheSearchStandsOverSourcesAndTable)
{
    LibraryList list;
    list.setSize(1904, 300);
    EXPECT_EQ(list.view(), LibraryList::View::browse);
    const auto strip = list.stripArea();
    EXPECT_EQ(strip.getY(), 0);
    EXPECT_EQ(strip.getWidth(), list.getWidth());
    juce::Rectangle<int> previous;
    for (const auto view : {LibraryList::View::browse, LibraryList::View::playlist, LibraryList::View::tags})
    {
        const auto& key = list.viewKey(view);
        EXPECT_TRUE(key.isVisible());
        EXPECT_TRUE(strip.contains(key.getBounds()));
        EXPECT_GT(key.getX(), previous.getRight() - 1) << key.getButtonText();
        previous = key.getBounds();
    }
    EXPECT_EQ(list.viewKey(LibraryList::View::browse).getButtonText(), "BROWSE");
    EXPECT_EQ(list.viewKey(LibraryList::View::playlist).getButtonText(), "PLAYLIST");
    EXPECT_EQ(list.viewKey(LibraryList::View::tags).getButtonText(), "TAGS");
    EXPECT_TRUE(list.viewKey(LibraryList::View::browse).getToggleState());
    EXPECT_TRUE(list.viewKey(LibraryList::View::tags).isEnabled()) << "the tag filter's page";
    EXPECT_TRUE(strip.contains(list.searchBox().getBounds())) << "the search in the strip";
    EXPECT_GT(list.searchBox().getX(), previous.getRight());
    EXPECT_GE(list.sourcesArea().getY(), strip.getBottom());
    EXPECT_GE(list.tableArea().getY(), strip.getBottom());
    EXPECT_LE(list.sourcesArea().getRight(), list.tableArea().getX()) << "sources left, table right";
}

// BROWSE: every source (all tracks, the folders, the playlists); PLAYLIST: the playlists alone on the left,
// the first one's tracks on the right.
TEST(LibraryList, PlaylistShowsThePlaylistsLeftAndTheirTracksRight)
{
    LibraryList list;
    list.setSize(1200, 400);
    list.setTracks(threeTracks());
    list.setRoots({juce::File("/lib")});
    Playlist set, warm;
    set.name = "Set";
    warm.name = "Warm up";
    PlaylistEntry a;
    a.uuid = "ua";
    a.path = "/lib/a.a3mkv";
    set.entries = {a};
    list.setPlaylists({set, warm});
    EXPECT_TRUE(list.sourcesShown().contains("All tracks"));
    EXPECT_TRUE(list.sourcesShown().contains("lib"));
    EXPECT_TRUE(list.sourcesShown().contains("Set"));

    list.setView(LibraryList::View::playlist);
    EXPECT_TRUE(list.viewKey(LibraryList::View::playlist).getToggleState());
    EXPECT_FALSE(list.viewKey(LibraryList::View::browse).getToggleState());
    EXPECT_EQ(list.sourcesShown(), (juce::StringArray{"Set", "Warm up"}));
    EXPECT_EQ(titles(list), juce::StringArray{"Humanoid"}) << "the first playlist's tracks";

    list.setView(LibraryList::View::browse);
    EXPECT_TRUE(list.sourcesShown().contains("All tracks"));
    EXPECT_EQ(list.rowCount(), 3) << "back to all tracks";
}

namespace
{
IndexedTrack tagged(const juce::String& path, const juce::String& title, juce::StringArray myTags)
{
    auto t = track(path, title, "Someone", 200.0, title.toLowerCase());
    t.myTags = myTags;
    return t;
}

// Four tracks over a small vocabulary.
void fillTagged(LibraryList& list)
{
    list.setVocabulary(tags::Vocabulary({{"Genre", juce::StringArray{"Deep House", "Melodic", "Techno"}},
                                         {"Situation", juce::StringArray{"Peak", "Chill"}}}));
    list.setTracks({tagged("/lib/a.a3mkv", "Glow", {"Deep House", "Peak"}),
                    tagged("/lib/b.a3mkv", "Tidal", {"Melodic", "Peak"}),
                    tagged("/lib/c.a3mkv", "Lanterns", {"Deep House", "Chill"}),
                    tagged("/lib/d.a3mkv", "Night", {"rolling"})});
}
} // namespace

// TAGS (mockup 2b): the chips on the left, over the table the big count and the active filter.
TEST(LibraryList, TheTagsViewShowsTheChipsAndTheCount)
{
    LibraryList list;
    list.setSize(1904, 500);
    fillTagged(list);
    list.setView(LibraryList::View::tags);
    EXPECT_EQ(list.view(), LibraryList::View::tags);
    EXPECT_TRUE(list.tagPanelScroller().isVisible());
    EXPECT_GE(list.tagPanelScroller().getY(), list.stripArea().getBottom());
    EXPECT_LE(list.tagPanelScroller().getRight(), list.tableArea().getX()) << "chips left, tracks right";
    EXPECT_EQ(list.tagPanel().chipCount(), 6) << "five vocabulary tags and the free one (My tags)";
    EXPECT_EQ(list.countText(), "4 of 4 tracks");
    EXPECT_EQ(list.filterText(), "");

    const auto image = list.createComponentSnapshot(list.getLocalBounds());
    EXPECT_GT(uitest::pixelsUnlike(image, list.tagPanelScroller().getBounds(), palette::panel), 100) << "the chips paint";
    EXPECT_GT(uitest::pixelsUnlike(image, list.countArea(), palette::background), 50) << "the count paints";
    int orange = 0;
    for (int y = list.countArea().getY(); y < list.countArea().getBottom(); ++y)
        for (int x = list.countArea().getX(); x < list.clearKey().getX(); ++x)
            if (const auto c = image.getPixelAt(x, y); c.getRed() > c.getBlue() + 80)
                ++orange;
    EXPECT_GT(orange, 30) << "the big number, in the selection's orange";

    list.setView(LibraryList::View::browse);
    EXPECT_FALSE(list.tagPanelScroller().isVisible());
}

// Review M5: more chips than the panel's height scroll; none is left out.
TEST(LibraryList, TheTagPanelScrollsInsteadOfDroppingChips)
{
    LibraryList list;
    list.setSize(1904, 300);
    std::vector<IndexedTrack> tracks;
    for (int i = 0; i < 120; ++i)
        tracks.push_back(tagged("/lib/t" + juce::String(i) + ".a3mkv", "T" + juce::String(i),
                                {"free tag number " + juce::String(i)}));
    list.setTracks(tracks);
    list.setView(LibraryList::View::tags);
    auto& panel = list.tagPanel();
    EXPECT_GT(panel.getHeight(), list.tagPanelScroller().getHeight()) << "taller than the view: it scrolls";
    for (int i = 0; i < 120; ++i)
    {
        auto* chip = panel.chip("free tag number " + juce::String(i));
        ASSERT_NE(chip, nullptr);
        EXPECT_FALSE(chip->getBounds().isEmpty()) << i;
        EXPECT_TRUE(chip->isVisible()) << i;
    }
}

// Any of within a group, all of between groups; a chip's count is what a tap on it would leave.
TEST(LibraryList, TappingChipsNarrowsTheRows)
{
    LibraryList list;
    list.setSize(1904, 500);
    fillTagged(list);
    list.setView(LibraryList::View::tags);
    list.toggleTag("Deep House");
    list.toggleTag("Melodic");
    EXPECT_EQ(list.rowCount(), 3);
    list.toggleTag("Peak");
    EXPECT_EQ(titles(list), (juce::StringArray{"Glow", "Tidal"}));
    EXPECT_EQ(list.countText(), "2 of 4 tracks");
    EXPECT_EQ(list.filterText(), "Deep House or Melodic and Peak");
    auto* techno = list.tagPanel().chip("Techno");
    ASSERT_NE(techno, nullptr);
    EXPECT_EQ(techno->count(), 2) << "Deep House or Melodic or Techno, and Peak";
    auto* chill = list.tagPanel().chip("Chill");
    ASSERT_NE(chill, nullptr);
    EXPECT_EQ(chill->count(), 3);
    auto* rolling = list.tagPanel().chip("rolling");
    ASSERT_NE(rolling, nullptr);
    EXPECT_EQ(rolling->count(), 0);
    EXPECT_TRUE(rolling->isDimmed()) << "nothing left after it: dimmed";
    EXPECT_TRUE(rolling->isEnabled()) << "and still tappable";
    EXPECT_TRUE(list.tagPanel().chip("Peak")->isOn());

    rolling->triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    EXPECT_EQ(list.rowCount(), 0);
}

// One filter state: it stays when the view changes, BROWSE shows it narrowed and says so; CLEAR ends it.
TEST(LibraryList, TheFilterIsOneStateAcrossViewsAndClearEndsIt)
{
    LibraryList list;
    list.setSize(1904, 500);
    fillTagged(list);
    list.setView(LibraryList::View::tags);
    list.toggleTag("Chill");
    list.setView(LibraryList::View::browse);
    EXPECT_EQ(titles(list), juce::StringArray{"Lanterns"});
    EXPECT_TRUE(list.hintText().contains("Chill")) << "BROWSE says the tags narrow it";
    list.setView(LibraryList::View::tags);
    EXPECT_TRUE(list.tagPanel().chip("Chill")->isOn());
    list.clearKey().triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    EXPECT_EQ(list.rowCount(), 4);
    EXPECT_FALSE(list.tagPanel().chip("Chill")->isOn());
}

// A tag the TAGS page set on a track reaches the filter with the track's new entry.
TEST(LibraryList, NewTracksKeepTheFilterAndRecount)
{
    LibraryList list;
    list.setSize(1904, 500);
    fillTagged(list);
    list.toggleTag("Peak");
    EXPECT_EQ(list.rowCount(), 2);
    list.setTracks({tagged("/lib/a.a3mkv", "Glow", {"Peak"}), tagged("/lib/d.a3mkv", "Night", {"Peak", "rolling"}),
                    tagged("/lib/e.a3mkv", "Other", {})});
    EXPECT_EQ(list.rowCount(), 2);
    EXPECT_EQ(list.countText(), "2 of 3 tracks");
}

// ANALYZE (2026-12-18): at the strip's right end, right of the search; greyed until a row is selected. In the PLAY
// page's browser too since 2026-12-20 (the library is only ever seen there).
TEST(LibraryList, AnalyzeStandsAtTheStripsRightEndAndIsLiveOnlyWithASelection)
{
    LibraryList list;
    list.setSize(1904, 300);
    auto& key = list.analyzeKey();
    EXPECT_EQ(key.getButtonText(), "ANALYZE");
    EXPECT_TRUE(key.isVisible());
    EXPECT_TRUE(list.stripArea().contains(key.getBounds()));
    EXPECT_GT(key.getX(), list.searchBox().getRight());
    EXPECT_FALSE(key.isEnabled()) << "no row selected";
    juce::Array<juce::File> asked;
    list.onAnalyze = [&](juce::Array<juce::File> files) { asked = files; };
    list.pressAnalyze();
    EXPECT_TRUE(asked.isEmpty());

    // 2026-12-20: the PLAY browser is where the library is used: ANALYZE is there too, beside REFRESH.
    list.setPlayBrowser(true);
    EXPECT_TRUE(key.isVisible()) << "the PLAY browser has ANALYZE";
    EXPECT_TRUE(list.stripArea().contains(key.getBounds()));
    EXPECT_GT(key.getX(), list.searchBox().getRight());
    EXPECT_FALSE(key.getBounds().intersects(list.refreshKey().getBounds()));
}

// ---- 2026-12-20: sub-folders in the tree, the TAGS branch, the header's column menu, REFRESH, renaming ---------

namespace
{
std::vector<IndexedTrack> nestedTracks()
{
    auto tracks = threeTracks();
    tracks.push_back(track("/lib/sub/deep/e.a3mkv", "Echo", "Deep", 210.0, "ue"));
    return tracks;
}

juce::StringArray childKeys(juce::TreeViewItem* item)
{
    juce::StringArray out;
    for (int i = 0; item != nullptr && i < item->getNumSubItems(); ++i)
        out.add(item->getSubItem(i)->getUniqueName());
    return out;
}
} // namespace

TEST(LibraryList, TheFoldersTreeShowsSubFoldersAsAnExpandableTree)
{
    LibraryList list;
    list.setSize(1200, 500);
    list.setTracks(nestedTracks());
    list.setRoots({juce::File("/lib")});
    auto* root = list.treeItem("folder:/lib");
    ASSERT_NE(root, nullptr);
    EXPECT_EQ(childKeys(root), juce::StringArray{"folder:/lib/sub"});
    EXPECT_EQ(childKeys(list.treeItem("folder:/lib/sub")), juce::StringArray{"folder:/lib/sub/deep"});
    EXPECT_FALSE(root->isOpen()) << "closed until opened";
    EXPECT_TRUE(list.sourcesShown().contains("sub"));

    list.clickTreeItem("folder:/lib/sub/deep");
    EXPECT_EQ(titles(list), juce::StringArray{"Echo"}) << "a sub-folder shows its own files";
    list.clickTreeItem("folder:/lib/sub");
    EXPECT_EQ(titles(list), juce::StringArray{"Damaio"});
}

// The tree's open nodes are told (to be saved) and given back (at start, and through every rebuild).
TEST(LibraryList, TheTreeRemembersWhatIsOpen)
{
    LibraryList list;
    list.setSize(1200, 500);
    list.setTracks(nestedTracks());
    list.setRoots({juce::File("/lib")});
    juce::StringArray told;
    list.onOpenNodesChanged = [&](juce::StringArray keys) { told = keys; };
    list.treeItem("folder:/lib")->setOpen(true);
    EXPECT_EQ(told, juce::StringArray{"folder:/lib"});
    list.setTracks(nestedTracks()); // a rescan's rebuild
    ASSERT_NE(list.treeItem("folder:/lib"), nullptr);
    EXPECT_TRUE(list.treeItem("folder:/lib")->isOpen()) << "kept through a rebuild";
    EXPECT_FALSE(list.treeItem("folder:/lib/sub")->isOpen());

    LibraryList later;
    later.setOpenNodes({"folder:/lib", "folder:/lib/sub"});
    later.setTracks(nestedTracks());
    later.setRoots({juce::File("/lib")});
    EXPECT_TRUE(later.treeItem("folder:/lib")->isOpen());
    EXPECT_TRUE(later.treeItem("folder:/lib/sub")->isOpen());
    EXPECT_EQ(later.openNodes(), (juce::StringArray{"folder:/lib", "folder:/lib/sub"}));
}

// BROWSE's tree has a TAGS branch: the groups as the TAGS view has them, each tag under its group; a click on a
// tag is a tap on its chip (one filter for both).
TEST(LibraryList, TheBrowseTreeHasTheTagsAndATagFiltersLikeItsChip)
{
    LibraryList list;
    list.setSize(1904, 500);
    fillTagged(list);
    ASSERT_NE(list.treeItem("tags"), nullptr);
    EXPECT_EQ(childKeys(list.treeItem("tags")), (juce::StringArray{"tags:Genre", "tags:Situation", "tags:My tags"}));
    EXPECT_EQ(childKeys(list.treeItem("tags:Genre")), (juce::StringArray{"tag:Deep House", "tag:Melodic", "tag:Techno"}));
    EXPECT_EQ(childKeys(list.treeItem("tags:My tags")), juce::StringArray{"tag:rolling"});

    list.clickTreeItem("tag:Peak");
    EXPECT_TRUE(list.tagFilter().isOn("Peak"));
    EXPECT_EQ(titles(list), (juce::StringArray{"Glow", "Tidal"}));
    EXPECT_TRUE(list.hintText().contains("Peak"));
    list.setView(LibraryList::View::tags);
    EXPECT_TRUE(list.tagPanel().chip("Peak")->isOn()) << "the chip shows the tree's choice";
    list.setView(LibraryList::View::browse);
    list.clickTreeItem("tag:Peak");
    EXPECT_FALSE(list.tagFilter().active());
    EXPECT_EQ(list.rowCount(), 4);

    list.setView(LibraryList::View::playlist);
    EXPECT_EQ(list.treeItem("tags"), nullptr) << "PLAYLIST lists the playlists alone";
}

// A right click on the header: every column, ticked when shown; a tick shows or hides it, never the last one.
TEST(LibraryList, TheHeadersMenuOffersEveryColumn)
{
    LibraryList list;
    list.setSize(1904, 400);
    list.setTracks(threeTracks());
    const auto menuItems = [&list] {
        std::vector<std::pair<int, bool>> out;
        const auto menu = list.headerMenu();
        for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
            out.emplace_back(it.getItem().itemID, it.getItem().isTicked);
        return out;
    };
    const auto items = menuItems();
    ASSERT_EQ(items.size(), librarycolumns::all().size());
    for (const auto& [id, ticked] : items)
        EXPECT_EQ(ticked, librarycolumns::shownAtFirst().contains(id)) << id;
    EXPECT_EQ(list.shownColumns(), librarycolumns::shownAtFirst());

    juce::Array<int> told;
    list.onColumnsChanged = [&](juce::Array<int> shown) { told = shown; };
    list.chooseColumn(librarycolumns::folder);
    EXPECT_TRUE(list.shownColumns().contains(librarycolumns::folder));
    EXPECT_EQ(told, list.shownColumns());
    EXPECT_FALSE(list.cellBounds(0, librarycolumns::folder).isEmpty()) << "the column is in the table";
    EXPECT_EQ(list.textAt(0, librarycolumns::folder), "/lib");

    list.setShownColumns({librarycolumns::title});
    EXPECT_TRUE(list.cellBounds(0, librarycolumns::artist).isEmpty());
    list.chooseColumn(librarycolumns::title);
    EXPECT_EQ(list.shownColumns(), juce::Array<int>{librarycolumns::title}) << "the last column stays";
}

TEST(LibraryList, ANumericColumnSortsByNumber)
{
    LibraryList list;
    list.setSize(1200, 400);
    auto tracks = threeTracks();
    tracks[0].details.bpm = 124.0;
    tracks[1].details.bpm = 90.0;
    tracks[2].details.bpm = 128.0;
    list.setTracks(tracks);
    list.setShownColumns({librarycolumns::title, librarycolumns::bpm});
    list.sortBy(librarycolumns::bpm, true);
    EXPECT_EQ(titles(list), (juce::StringArray{"Gone", "Humanoid", "Damaio"}));
}

// REFRESH (2026-12-20): at the strip's right, a key as ANALYZE is; on the library page and in the PLAY browser.
TEST(LibraryList, RefreshStandsInTheStripAndAsksForARescan)
{
    LibraryList list;
    list.setSize(1904, 300);
    auto& key = list.refreshKey();
    EXPECT_EQ(key.getButtonText(), "REFRESH");
    int asked = 0;
    list.onRefresh = [&] { ++asked; };
    for (const auto playBrowser : {false, true})
    {
        list.setPlayBrowser(playBrowser);
        EXPECT_TRUE(key.isVisible()) << playBrowser;
        EXPECT_TRUE(list.stripArea().contains(key.getBounds())) << playBrowser;
        EXPECT_GT(key.getX(), list.searchBox().getRight()) << playBrowser;
        EXPECT_TRUE(list.analyzeKey().isVisible()) << playBrowser;
        EXPECT_FALSE(key.getBounds().intersects(list.analyzeKey().getBounds())) << playBrowser;
    }
    EXPECT_EQ(key.findColour(juce::TextButton::buttonColourId), list.analyzeKey().findColour(juce::TextButton::buttonColourId))
        << "one key face";
    key.triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    EXPECT_EQ(asked, 1);
}

namespace
{
struct Renaming
{
    LibraryList list;
    std::vector<std::pair<int, juce::String>> asked;
    juce::String answer; // what the window says to a rename: empty, done

    Renaming()
    {
        list.setSize(1904, 600);
        list.setTracks(threeTracks());
        Playlist warm, peak;
        warm.name = "Warmup";
        peak.name = "Peak";
        list.setPlaylists({warm, peak});
        list.onRenamePlaylist = [this](int playlist, const juce::String& name) {
            asked.emplace_back(playlist, name);
            return answer;
        };
    }
};
} // namespace

// A double click on a playlist's name edits it there, with the on-screen keyboard; OK or Enter renames.
TEST(LibraryList, ADoubleClickOnAPlaylistRenamesIt)
{
    Renaming r;
    r.list.doubleClickTreeItem("playlist:0");
    ASSERT_TRUE(r.list.isRenaming());
    EXPECT_EQ(r.list.renameField().getText(), "Warmup");
    EXPECT_TRUE(r.list.renameField().isVisible());
    EXPECT_TRUE(r.list.renameKeyboard().isVisible()) << "the tag editor's keyboard";
    EXPECT_TRUE(r.list.sourcesArea().contains(r.list.renameField().getBounds())) << "over the name in the tree";
    r.list.renameField().setText("Opening");
    r.list.renameKeyboard().press(keyboard::ok);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    ASSERT_EQ(r.asked.size(), 1u);
    EXPECT_EQ(r.asked[0], std::make_pair(0, juce::String("Opening")));
    EXPECT_FALSE(r.list.isRenaming());
    EXPECT_FALSE(r.list.renameKeyboard().isVisible());
}

TEST(LibraryList, ARenameRefusesAnEmptyOrTakenNameAndEscapeCancels)
{
    Renaming r;
    r.list.startRename(0);
    for (const auto* name : {"", "  ", "Peak", "peak", "a/b"})
    {
        r.list.renameField().setText(name);
        r.list.confirmRename();
        EXPECT_TRUE(r.list.isRenaming()) << name;
        EXPECT_TRUE(r.list.hintText().isNotEmpty()) << "says why: " << name;
    }
    EXPECT_TRUE(r.asked.empty()) << "refused before the window is asked";

    r.answer = "cannot move the file";
    r.list.renameField().setText("Closing");
    r.list.confirmRename();
    EXPECT_EQ(r.asked.size(), 1u);
    EXPECT_TRUE(r.list.isRenaming()) << "the window refused: still editing";
    EXPECT_TRUE(r.list.hintText().contains("cannot move the file"));

    r.list.renameKeyboard().press(keyboard::cancel);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    EXPECT_FALSE(r.list.isRenaming());
    EXPECT_EQ(r.asked.size(), 1u);

    r.list.startRename(1);
    EXPECT_TRUE(r.list.renameField().keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    EXPECT_FALSE(r.list.isRenaming()) << "Esc cancels";
    r.list.startRename(1);
    r.list.renameField().setText("Peak hour");
    EXPECT_TRUE(r.list.renameField().keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    ASSERT_EQ(r.asked.size(), 2u);
    EXPECT_EQ(r.asked[1], std::make_pair(1, juce::String("Peak hour"))) << "Enter confirms";
}

// NEW PLAYLIST names the new one "Playlist N": the name is edited at once.
TEST(LibraryList, ANewPlaylistStartsInItsRename)
{
    Renaming r;
    r.list.onNewPlaylist = [&r] {
        Playlist warm, peak, fresh;
        warm.name = "Warmup";
        peak.name = "Peak";
        fresh.name = "Playlist 1";
        r.list.setPlaylists({warm, peak, fresh});
    };
    r.list.newPlaylistKey().triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    ASSERT_TRUE(r.list.isRenaming());
    EXPECT_EQ(r.list.renameField().getText(), "Playlist 1");
    r.list.renameField().setText("Afterhours");
    r.list.confirmRename();
    ASSERT_EQ(r.asked.size(), 1u);
    EXPECT_EQ(r.asked[0], std::make_pair(2, juce::String("Afterhours")));
}

// Not a check: the BROWSE view at the laptop's and the full HD size, with sub-folders, the TAGS branch open, a
// header with more columns and REFRESH, when A3TUNES_TEST_PICTURES names a folder.
TEST(LibraryList, PicturesOfTheBrowseViewWhenAsked)
{
    const auto folder = juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_PICTURES", {});
    if (folder.isEmpty())
        GTEST_SKIP() << "A3TUNES_TEST_PICTURES is not set";
    LibraryList list;
    list.setVocabulary(tags::Vocabulary({{"Genre", juce::StringArray{"Deep House", "Melodic", "Techno"}},
                                         {"Situation", juce::StringArray{"Peak", "Chill"}}}));
    auto tracks = nestedTracks();
    tracks.push_back(tagged("/lib/sub/deep/f.a3mkv", "Lanterns", {"Deep House", "Chill"}));
    tracks.push_back(tagged("/lib/house/g.a3mkv", "Glow", {"Deep House", "Peak"}));
    for (size_t i = 0; i < tracks.size(); ++i)
    {
        tracks[i].details.bpm = 118.0 + 2.0 * (double)i;
        tracks[i].details.key = juce::String((int)i + 3) + "A";
        tracks[i].details.genre = i % 2 == 0 ? "Deep House" : "Techno";
    }
    list.setTracks(tracks);
    list.setRoots({juce::File("/lib")});
    Playlist warm, peak;
    warm.name = "Warmup";
    peak.name = "Peak time";
    list.setPlaylists({warm, peak});
    list.setOpenNodes({"folder:/lib", "folder:/lib/sub", "tags:Genre", "tags:Situation"});
    list.setShownColumns({librarycolumns::title, librarycolumns::artist, librarycolumns::bpm, librarycolumns::key,
                          librarycolumns::genre, librarycolumns::length, librarycolumns::status});
    list.clickTreeItem("folder:/lib/sub/deep");
    list.clickTreeItem("tag:Deep House");
    for (const auto size : {juce::Point<int>{1920, 1080}, juce::Point<int>{1366, 768}})
    {
        list.setSize(size.x, size.y / 2);
        juce::MessageManager::getInstance()->runDispatchLoopUntil(50); // the tree lays its items out asynchronously
        const auto image = list.createComponentSnapshot(list.getLocalBounds());
        const auto out = juce::File(folder).getChildFile("library-browse-" + juce::String(size.x) + "x" + juce::String(size.y) + ".png");
        out.deleteFile();
        juce::FileOutputStream stream(out);
        ASSERT_TRUE(stream.openedOk());
        EXPECT_TRUE(juce::PNGImageFormat().writeImageToStream(image, stream));
    }
    list.startRename(1);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    const auto image = list.createComponentSnapshot(list.getLocalBounds());
    const auto out = juce::File(folder).getChildFile("library-rename-1366x768.png");
    out.deleteFile();
    juce::FileOutputStream stream(out);
    ASSERT_TRUE(stream.openedOk());
    EXPECT_TRUE(juce::PNGImageFormat().writeImageToStream(image, stream));
}

// A playlist entry whose track the library lists as missing (an index from before 2026-12-20) is not shown either.
TEST(LibraryList, APlaylistHidesAnEntryWhoseFileIsMissing)
{
    LibraryList list;
    list.setSize(900, 400);
    list.setTracks(threeTracks()); // "Gone" is missing
    Playlist set;
    set.name = "Set";
    PlaylistEntry gone, a;
    gone.uuid = "ub";
    gone.path = "/lib/b.a3mkv";
    a.uuid = "ua";
    a.path = "/lib/a.a3mkv";
    set.entries = {gone, a};
    list.setPlaylists({set});
    list.showPlaylist(0);
    EXPECT_EQ(titles(list), juce::StringArray{"Humanoid"});
}

// ---- 2026-12-23: the selection stays on its file, not on its row number ---------------------------------------

namespace
{
// Shown by path: Alpha, Bravo, Charlie, Delta. Their artists sort the other way round.
std::vector<IndexedTrack> alphaToDelta()
{
    return {track("/lib/a.a3mkv", "Alpha", "Zed", 240.0, "ua"), track("/lib/b.a3mkv", "Bravo", "Yan", 200.0, "ub"),
            track("/lib/c.a3mkv", "Charlie", "Xia", 180.0, "uc"), track("/lib/d.a3mkv", "Delta", "Wim", 160.0, "ud")};
}

juce::StringArray selectedTitles(const LibraryList& list)
{
    juce::StringArray out;
    for (const auto& file : list.selectedFiles())
        for (const auto& t : alphaToDelta())
            if (t.file == file)
                out.add(t.info.title);
    return out;
}

PlaylistEntry entryOf(const IndexedTrack& t)
{
    PlaylistEntry entry;
    entry.uuid = t.uuid;
    entry.path = t.file.getFullPathName();
    return entry;
}

juce::TableListBox& tableOf(LibraryList& list)
{
    for (auto* child : list.getChildren())
        if (auto* table = dynamic_cast<juce::TableListBox*>(child))
            return *table;
    throw std::runtime_error("the list has no table");
}
} // namespace

TEST(LibraryList, TheSelectionFollowsItsFileThroughASort)
{
    LibraryList list;
    list.setSize(900, 400);
    list.setTracks(alphaToDelta());
    list.selectRow(1);
    list.sortBy(LibraryList::artist, true);
    EXPECT_EQ(list.selectedRow(), 2);
    EXPECT_EQ(selectedTitles(list), juce::StringArray{"Bravo"});
    list.sortBy(LibraryList::artist, false);
    EXPECT_EQ(list.selectedRow(), 1);
    EXPECT_EQ(selectedTitles(list), juce::StringArray{"Bravo"});
}

TEST(LibraryList, TheSelectionFollowsItsFileThroughASearchAndClearsWhenHidden)
{
    LibraryList list;
    list.setSize(900, 400);
    list.setTracks(alphaToDelta());
    list.selectRow(2);
    list.setSearchText("charlie");
    EXPECT_EQ(list.selectedRow(), 0);
    EXPECT_EQ(selectedTitles(list), juce::StringArray{"Charlie"});
    list.setSearchText("");
    EXPECT_EQ(list.selectedRow(), 2);

    // Row 0 of the hits exists, but it is another track: nothing is selected, and ANALYZE says so.
    list.selectRow(0);
    EXPECT_TRUE(list.analyzeKey().isEnabled());
    list.setSearchText("delta");
    ASSERT_EQ(list.rowCount(), 1);
    EXPECT_EQ(list.selectedRow(), -1);
    EXPECT_FALSE(list.analyzeKey().isEnabled());
}

TEST(LibraryList, TheSelectionFollowsItsFileThroughATagFilter)
{
    auto tracks = alphaToDelta();
    tracks[1].myTags = {"Peak"};
    tracks[3].myTags = {"Peak"};
    LibraryList list;
    list.setSize(900, 400);
    list.setTracks(tracks);
    list.selectRow(3);
    list.toggleTag("Peak");
    ASSERT_EQ(list.rowCount(), 2);
    EXPECT_EQ(list.selectedRow(), 1);
    list.clearTags();
    EXPECT_EQ(list.selectedRow(), 3);
}

TEST(LibraryList, TheSelectionFollowsItsFileThroughARescan)
{
    LibraryList list;
    list.setSize(900, 400);
    auto tracks = alphaToDelta();
    list.setTracks(tracks);
    list.selectRow(2);

    tracks.insert(tracks.begin(), track("/lib/0.a3mkv", "New", "Vic", 100.0, "u0"));
    list.setTracks(tracks);
    EXPECT_EQ(list.selectedRow(), 3);
    EXPECT_EQ(selectedTitles(list), juce::StringArray{"Charlie"});

    tracks.erase(tracks.begin() + 3); // its file is gone
    list.setTracks(tracks);
    EXPECT_EQ(list.selectedRow(), -1);
}

TEST(LibraryList, SeveralSelectedTracksStaySelectedThroughASort)
{
    LibraryList list;
    list.setSize(900, 400);
    list.setTracks(alphaToDelta());
    juce::SparseSet<int> rows;
    rows.addRange({0, 2});
    tableOf(list).setSelectedRows(rows);
    list.sortBy(LibraryList::artist, true);
    EXPECT_EQ(selectedTitles(list), (juce::StringArray{"Bravo", "Alpha"}));
}

// A playlist may hold a track twice: one selected row stays one row, the entry it was.
TEST(LibraryList, ATrackTwiceInAPlaylistKeepsItsOneSelectedEntry)
{
    const auto tracks = alphaToDelta();
    LibraryList list;
    list.setSize(900, 400);
    list.setTracks(tracks);
    Playlist set;
    set.name = "Set";
    set.entries = {entryOf(tracks[0]), entryOf(tracks[1]), entryOf(tracks[0]), entryOf(tracks[2])};
    list.setPlaylists({set});
    list.showPlaylist(0);
    list.selectRow(2);
    list.sortBy(LibraryList::title, false); // Charlie, Bravo, Alpha, Alpha
    EXPECT_EQ(list.selectedRow(), 3);
    EXPECT_EQ(tableOf(list).getNumSelectedRows(), 1);
    list.sortBy(0, true);
    EXPECT_EQ(list.selectedRow(), 2);
}

TEST(LibraryList, ShownFilesAreTheRowsInTheirOrder)
{
    const auto tracks = alphaToDelta();
    LibraryList list;
    list.setSize(900, 400);
    EXPECT_TRUE(list.shownFiles().isEmpty());
    list.setTracks(tracks);
    list.sortBy(LibraryList::artist, true);
    EXPECT_EQ(list.shownFiles(),
              (juce::Array<juce::File>{tracks[3].file, tracks[2].file, tracks[1].file, tracks[0].file}));
    list.setSearchText("bravo");
    EXPECT_EQ(list.shownFiles(), juce::Array<juce::File>{tracks[1].file});
    list.setSearchText("");

    // A playlist's track twice is two rows; a missing file is left out, as in selectedFiles.
    Playlist set;
    set.name = "Set";
    set.entries = {entryOf(tracks[0]), entryOf(tracks[1]), entryOf(tracks[0])};
    list.setPlaylists({set});
    list.sortBy(0, true);
    list.showPlaylist(0);
    EXPECT_EQ(list.shownFiles(), (juce::Array<juce::File>{tracks[0].file, tracks[1].file, tracks[0].file}));
    list.showAll();
    list.setTracks(threeTracks());
    EXPECT_EQ(list.shownFiles(), (juce::Array<juce::File>{juce::File("/lib/a.a3mkv"), juce::File("/lib/sub/c.a3mkv")}));
}

// ---- the Auto-DJ in the strip and the rows ------------------------------------------------------------------------

namespace
{
struct AutoDjInTheList : ::testing::Test
{
    LibraryList list;
    std::vector<LibraryList::PickedRow> picks;
    int rowsChanges = 0;

    AutoDjInTheList()
    {
        list.setSize(1600, 400);
        auto tracks = threeTracks();
        tracks[1].missing = false;
        for (auto& t : tracks)
            t.info.fiveTrack = true;
        list.setTracks(tracks);
        list.onPick = [this](const LibraryList::PickedRow& picked) { picks.push_back(picked); };
        list.onRowsChanged = [this] { ++rowsChanges; };
    }

    LibraryList::AutoDjState on(const juce::File& next, int occurrence = 0)
    {
        LibraryList::AutoDjState state;
        state.on = true;
        state.modeText = "REPEAT ALL";
        state.next = next;
        state.nextOccurrence = occurrence;
        return state;
    }
    int greens(juce::Rectangle<int> area)
    {
        const auto image = list.createComponentSnapshot(list.getLocalBounds());
        int count = 0;
        for (int y = area.getY(); y < area.getBottom(); ++y)
            for (int x = area.getX(); x < area.getRight(); ++x)
                count += image.getPixelAt(x, y) == palette::section;
        return count;
    }
};
} // namespace

TEST_F(AutoDjInTheList, TheKeysStandInTheStripBesideRefresh)
{
    list.showAutoDj(on({}));
    for (const auto width : {900, 1366, 1920})
    {
        list.setSize(width, 400);
        const juce::Component* const keys[] = {&list.viewKey(LibraryList::View::tags), &list.searchBox(), &list.mixNowKey(),
                                               &list.autoDjKey(), &list.autoDjModeKey(), &list.refreshKey(), &list.analyzeKey()};
        for (int k = 0; k + 1 < (int)std::size(keys); ++k)
            EXPECT_LT(keys[k]->getRight(), keys[k + 1]->getX()) << k << " at " << width;
        for (const auto* key : keys)
            EXPECT_TRUE(list.stripArea().contains(key->getBounds()));
        EXPECT_EQ(list.autoDjKey().getHeight(), list.refreshKey().getHeight());
        EXPECT_GT(list.searchBox().getWidth(), list.autoDjKey().getWidth() / 2) << width;
        EXPECT_GT(list.refreshKey().getWidth(), 0) << width;
    }
}

TEST_F(AutoDjInTheList, TheKeysShowTheStateAndAskTheWindow)
{
    int presses = 0, modes = 0;
    list.onAutoDj = [&] { ++presses; };
    list.onAutoDjMode = [&] { ++modes; };
    list.autoDjKey().onClick();
    list.autoDjModeKey().onClick();
    EXPECT_EQ(presses, 1);
    EXPECT_EQ(modes, 1);
    EXPECT_FALSE(list.autoDjKey().getToggleState()) << "lit by the window's word, not by the press";
    auto state = on({});
    state.keyText = "MIX 40 %";
    list.showAutoDj(state);
    EXPECT_TRUE(list.autoDjKey().getToggleState());
    EXPECT_EQ(list.autoDjKey().getButtonText(), "MIX 40 %");
    EXPECT_EQ(list.autoDjModeKey().getButtonText(), "REPEAT ALL");
}

// MIX NOW: greyed unless the window says it can; armed, it blinks in AUTO-DJ's green on the beat it is given.
TEST_F(AutoDjInTheList, MixNowKeyFollowsTheStateAndPaints)
{
    const auto greens = [this](juce::Rectangle<int> area) {
        const auto image = list.createComponentSnapshot(area);
        int count = 0;
        for (int y = 0; y < image.getHeight(); ++y)
            for (int x = 0; x < image.getWidth(); ++x)
                count += image.getPixelAt(x, y).getGreen() > image.getPixelAt(x, y).getRed() + 60;
        return count;
    };
    auto& key = list.mixNowKey();
    int presses = 0;
    list.onMixNow = [&] { ++presses; };
    key.onClick();
    EXPECT_EQ(presses, 1);
    EXPECT_EQ(key.getButtonText(), "MIX NOW");
    EXPECT_FALSE(key.isEnabled());
    for (const auto width : {900, 1366, 1920})
    {
        list.setSize(width, 400);
        auto state = on({});
        state.canMixNow = true;
        list.showAutoDj(state);
        EXPECT_TRUE(key.isEnabled());
        const auto greenKey = key.getWidth() * key.getHeight() / 3;
        EXPECT_LT(greens(key.getBounds()), greenKey) << width;
        state.mixNowArmed = true;
        list.showAutoDj(state);
        list.showMixNowBeat(true);
        EXPECT_GT(greens(key.getBounds()), greenKey) << width;
        list.showMixNowBeat(false);
        EXPECT_LT(greens(key.getBounds()), greenKey) << width;
        state.mixNowArmed = state.canMixNow = false;
        list.showAutoDj(state);
        EXPECT_FALSE(key.isEnabled());
        EXPECT_FALSE(key.getToggleState());
    }
}

TEST_F(AutoDjInTheList, TheNextTracksRowHasTheBadgeAndTheHintNamesIt)
{
    list.showAutoDj(on(juce::File("/lib/sub/c.a3mkv")));
    ASSERT_TRUE(list.isNextRow(2));
    EXPECT_EQ(list.hintText(), "Next: ENVY - Damaio");
    const auto badge = list.nextBadgeArea(2);
    EXPECT_GT(greens(badge), badge.getWidth() * badge.getHeight() / 3);
    EXPECT_FALSE(badge.intersects(list.badgeArea(2))) << "the deck's letter has its own place";
    EXPECT_TRUE(list.nextBadgeArea(1).isEmpty());

    list.sortBy(LibraryList::title, true); // Damaio, Gone, Humanoid
    EXPECT_TRUE(list.isNextRow(0)) << "it goes with its row";
    list.setSearchText("bec");
    EXPECT_FALSE(list.isNextRow(0));
    EXPECT_EQ(list.hintText(), "Next: c") << "not shown: the file's name";

    auto waits = on(juce::File("/lib/a.a3mkv"));
    waits.notice = "Auto-DJ waits for deck B: unsaved edits";
    list.showAutoDj(waits);
    EXPECT_EQ(list.hintText(), waits.notice);
    list.showAutoDj({});
    EXPECT_FALSE(list.isNextRow(0));
    EXPECT_FALSE(list.hintText().contains("Next"));
}

TEST_F(AutoDjInTheList, APickIsTheDjsRowAndNothingElse)
{
    list.selectRow(1);
    ASSERT_EQ(picks.size(), 1u);
    EXPECT_EQ(picks[0].file, juce::File("/lib/b.a3mkv"));
    picks.clear();
    list.sortBy(LibraryList::title, true);
    list.setSearchText("n");
    list.setSearchText({});
    EXPECT_TRUE(list.selectFile(juce::File("/lib/a.a3mkv")));
    list.setView(LibraryList::View::playlist);
    list.setView(LibraryList::View::browse);
    EXPECT_EQ(picks.size(), 0u) << "a refresh, the window's own selection, another source";
}

TEST_F(AutoDjInTheList, ATrackTwiceInAPlaylistIsPickedByItsRow)
{
    Playlist set;
    set.name = "Set";
    PlaylistEntry a, c;
    a.uuid = "ua";
    c.uuid = "uc";
    set.entries = {a, c, a};
    list.setPlaylists({set});
    list.showPlaylist(0);
    ASSERT_EQ(list.rowCount(), 3);
    list.selectRow(2);
    ASSERT_FALSE(picks.empty());
    EXPECT_EQ(picks.back().occurrence, 1);
    list.showAutoDj(on(juce::File("/lib/a.a3mkv"), 1));
    EXPECT_FALSE(list.isNextRow(0));
    EXPECT_TRUE(list.isNextRow(2));
    EXPECT_EQ(list.shownStemSets().size(), 3);
}

TEST_F(AutoDjInTheList, TheShownSetsAreThoseWithStemsAndEveryChangeIsTold)
{
    auto tracks = threeTracks(); // b is missing
    tracks[0].info.fiveTrack = true;
    tracks[1].info.fiveTrack = true;
    list.setTracks(tracks); // c has no stems
    EXPECT_EQ(list.shownStemSets(), juce::Array<juce::File>{juce::File("/lib/a.a3mkv")});
    const auto before = rowsChanges;
    list.setSearchText("x");
    EXPECT_GT(rowsChanges, before);
    EXPECT_TRUE(list.shownStemSets().isEmpty());
}
