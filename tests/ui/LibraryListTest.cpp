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

// ANALYZE (2026-12-18): at the strip's right end on the library page, right of the search; greyed until a row is
// selected; not in the PLAY page's browser.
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

    list.setPlayBrowser(true);
    EXPECT_FALSE(key.isVisible()) << "the PLAY browser has no ANALYZE";
}
