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
