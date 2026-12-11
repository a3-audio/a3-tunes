// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/LibraryList.h"
#include "ui/Palette.h"
#include "UiTestImages.h"

#include <gtest/gtest.h>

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
        EXPECT_GT(uitest::pixelsUnlike(image, area, palette::background), 20) << "row " << row << " has text";
    }
    EXPECT_TRUE(list.rowBounds(3).isEmpty() || uitest::pixelsUnlike(image, list.rowBounds(3), palette::background) == 0);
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

TEST(LibraryList, APlaylistShowsItsOwnOrderAndDroppedTracksAreAdded)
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

    list.showPlaylist(0);
    EXPECT_EQ(titles(list), (juce::StringArray{"Damaio", "Humanoid", "Foreign"}));
    EXPECT_EQ(list.textAt(2, LibraryList::status), "missing");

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

TEST(LibraryList, AFolderShowsTheTracksBelowIt)
{
    LibraryList list;
    list.setSize(900, 400);
    list.setTracks(threeTracks());
    list.setRoots({juce::File("/lib/sub"), juce::File("/lib")});
    list.showFolder(0);
    EXPECT_EQ(titles(list), juce::StringArray{"Damaio"});
    list.showFolder(1);
    EXPECT_EQ(list.rowCount(), 3);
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

TEST(LibraryList, ThePlayBrowserPutsAAndBKeysOnEachRow)
{
    LibraryList list;
    list.setVisible(true); // a hidden component takes no clicks (getComponentAt)
    list.setSize(900, 400);
    list.setTracks(fourTracks());
    std::vector<std::pair<int, juce::File>> loaded;
    list.onLoad = [&loaded](int deck, const juce::File& file) { loaded.emplace_back(deck, file); };

    EXPECT_TRUE(list.loadKey(0).isVisible()) << "the library page keeps LOAD A and LOAD B";
    EXPECT_TRUE(list.rowLoadArea(0, 0).isEmpty()) << "and has no row keys";

    list.setPlayBrowser(true);
    EXPECT_FALSE(list.loadKey(0).isVisible());
    EXPECT_FALSE(list.loadKey(1).isVisible());
    for (int deck = 0; deck < 2; ++deck)
    {
        const auto key = list.rowLoadArea(3, deck);
        ASSERT_FALSE(key.isEmpty()) << deck;
        EXPECT_TRUE(list.rowBounds(3).contains(key)) << "on the row";
        EXPECT_GE(key.getX(), list.cellBounds(3, LibraryList::status).getRight()) << "at its right";
    }
    EXPECT_LE(list.rowLoadArea(3, 0).getRight(), list.rowLoadArea(3, 1).getX()) << "A left of B";
    const auto image = list.createComponentSnapshot(list.getLocalBounds());
    EXPECT_GT(uitest::pixelsUnlike(image, list.rowLoadArea(3, 1), palette::background), 20) << "the key is drawn";

    clickAt(list, list.rowLoadArea(3, 1).getCentre());
    ASSERT_EQ(loaded.size(), 1u);
    EXPECT_EQ(loaded[0].first, 1);
    EXPECT_EQ(loaded[0].second, juce::File("/lib/d.a3mkv"));

    list.pressRowLoad(0, 0);
    ASSERT_EQ(loaded.size(), 2u);
    EXPECT_EQ(loaded[1], std::make_pair(0, juce::File("/lib/a.a3mkv")));
    list.pressRowLoad(1, 1);
    EXPECT_EQ(loaded.size(), 2u) << "a missing track is not loaded";

    clickAt(list, list.cellBounds(2, LibraryList::title).getCentre());
    EXPECT_EQ(loaded.size(), 2u) << "a click on the title only selects";

    list.setPlayBrowser(false);
    EXPECT_TRUE(list.loadKey(1).isVisible());
    EXPECT_TRUE(list.rowLoadArea(0, 1).isEmpty());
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
// over the sources (left) and the table (right). TAGS has no page yet: dimmed.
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
    EXPECT_FALSE(list.viewKey(LibraryList::View::tags).isEnabled()) << "no tag page yet";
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

    list.setView(LibraryList::View::tags);
    EXPECT_EQ(list.view(), LibraryList::View::browse) << "a view without a page changes nothing";
}
