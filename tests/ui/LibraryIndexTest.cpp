// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/LibraryIndex.h"
#include "AnalyzeStore.h"
#include "TinyA3mkv.h"

#include <gtest/gtest.h>

#include <unistd.h>

namespace
{
// The fake files these tests scan: "uuid|title|artist|tag,tag" as text, read by a counting reader,
// so a scan test needs no real .a3mkv.
struct FakeReader
{
    std::shared_ptr<int> calls = std::make_shared<int>(0);

    LibraryIndex::Reader reader() const
    {
        auto counter = calls;
        return [counter](const juce::File& file) {
            ++*counter;
            const auto fields = juce::StringArray::fromTokens(file.loadFileAsString(), "|", "");
            IndexedTrack track;
            track.uuid = fields[0];
            track.info.title = fields[1].isNotEmpty() ? fields[1] : file.getFileNameWithoutExtension();
            track.info.artist = fields[2];
            track.info.status = a3t::Status::ok;
            track.tags = juce::StringArray::fromTokens(fields[3], ",", "");
            track.tags.removeEmptyStrings();
            return track;
        };
    }
};

juce::File fake(const juce::File& file, const juce::String& uuid, const juce::String& title = {},
                const juce::String& artist = {}, const juce::String& tags = {})
{
    file.getParentDirectory().createDirectory();
    EXPECT_TRUE(file.replaceWithText(uuid + "|" + title + "|" + artist + "|" + tags));
    return file;
}

juce::StringArray paths(const LibraryIndex& index)
{
    juce::StringArray out;
    for (const auto& track : index.tracks())
        out.add(track.file.getFullPathName());
    return out;
}

const IndexedTrack* byUuid(const LibraryIndex& index, const juce::String& uuid)
{
    for (const auto& track : index.tracks())
        if (track.uuid == uuid)
            return &track;
    return nullptr;
}

const std::atomic<bool> noCancel{false};
} // namespace

TEST(LibraryIndex, IndexScansNestedFoldersAndSorts)
{
    tiny::TempDir temp;
    fake(temp.dir.getChildFile("b/deep/z.a3mkv"), "u3");
    fake(temp.dir.getChildFile("a.a3mkv"), "u1");
    fake(temp.dir.getChildFile("b/m.a3mkv"), "u2");
    FakeReader fakeReader;
    LibraryIndex index(fakeReader.reader());
    index.addRoot(temp.dir);

    ASSERT_TRUE(index.rescan(noCancel));
    EXPECT_EQ(paths(index), (juce::StringArray{temp.dir.getChildFile("a.a3mkv").getFullPathName(),
                                               temp.dir.getChildFile("b/deep/z.a3mkv").getFullPathName(),
                                               temp.dir.getChildFile("b/m.a3mkv").getFullPathName()}));
    EXPECT_EQ(index.tracks()[0].uuid, "u1");
    EXPECT_GT(index.tracks()[0].size, 0);
    EXPECT_GT(index.tracks()[0].mtimeMs, 0);
}

TEST(LibraryIndex, IgnoresOtherFiles)
{
    tiny::TempDir temp;
    fake(temp.dir.getChildFile("track.a3mkv"), "u1");
    fake(temp.dir.getChildFile("track.flac"), "x");
    fake(temp.dir.getChildFile("notes.txt"), "x");
    fake(temp.dir.getChildFile("track.a3mkv.part"), "x");
    FakeReader fakeReader;
    LibraryIndex index(fakeReader.reader());
    index.addRoot(temp.dir);
    ASSERT_TRUE(index.rescan(noCancel));
    EXPECT_EQ(index.tracks().size(), 1u);
    EXPECT_EQ(*fakeReader.calls, 1);
}

TEST(LibraryIndex, DoesNotFollowASymlinkLoop)
{
    tiny::TempDir temp;
    fake(temp.dir.getChildFile("a/one.a3mkv"), "u1");
    ASSERT_EQ(symlink(temp.dir.getFullPathName().toRawUTF8(),
                      temp.dir.getChildFile("a/loop").getFullPathName().toRawUTF8()),
              0);
    ASSERT_EQ(symlink(temp.dir.getChildFile("a/one.a3mkv").getFullPathName().toRawUTF8(),
                      temp.dir.getChildFile("link.a3mkv").getFullPathName().toRawUTF8()),
              0);
    FakeReader fakeReader;
    LibraryIndex index(fakeReader.reader());
    index.addRoot(temp.dir);
    ASSERT_TRUE(index.rescan(noCancel));
    EXPECT_EQ(paths(index), juce::StringArray{temp.dir.getChildFile("a/one.a3mkv").getFullPathName()});
}

TEST(LibraryIndex, StopsAtMaxFiles)
{
    tiny::TempDir temp;
    for (int i = 0; i < 7; ++i)
        fake(temp.dir.getChildFile("t" + juce::String(i) + ".a3mkv"), "u" + juce::String(i));
    FakeReader fakeReader;
    LibraryIndex index(fakeReader.reader());
    index.setMaxFiles(5);
    index.addRoot(temp.dir);
    ASSERT_TRUE(index.rescan(noCancel));
    EXPECT_EQ(index.tracks().size(), 5u);
    EXPECT_TRUE(index.lastScanHitTheCap());
    EXPECT_EQ(maxLibraryFiles, 20000);
}

TEST(LibraryIndex, CancelStopsTheScan)
{
    tiny::TempDir temp;
    fake(temp.dir.getChildFile("one.a3mkv"), "u1");
    FakeReader fakeReader;
    LibraryIndex index(fakeReader.reader());
    index.addRoot(temp.dir);
    ASSERT_TRUE(index.rescan(noCancel));

    fake(temp.dir.getChildFile("two.a3mkv"), "u2");
    const std::atomic<bool> cancel{true};
    EXPECT_FALSE(index.rescan(cancel));
    EXPECT_EQ(index.tracks().size(), 1u) << "a cancelled scan changes nothing";
}

TEST(LibraryIndex, ZeroByteFileIsKeptAsUnreadable)
{
    tiny::TempDir temp;
    ASSERT_TRUE(temp.dir.getChildFile("empty.a3mkv").create());
    LibraryIndex index; // the real reader
    index.addRoot(temp.dir);
    ASSERT_TRUE(index.rescan(noCancel));
    ASSERT_EQ(index.tracks().size(), 1u);
    EXPECT_EQ(index.tracks()[0].info.status, a3t::Status::none);
    EXPECT_EQ(statusText(index.tracks()[0]), "unreadable");
    EXPECT_EQ(index.tracks()[0].info.title, "empty");
}

TEST(LibraryIndex, ReadsTitleArtistUuidAndTagsOfARealFile)
{
    tiny::TempDir temp;
    tiny::Spec spec;
    spec.stems = 1;
    spec.seconds = 0.5;
    spec.title = "Real";
    const auto file = tiny::write(temp.dir, "real", spec);
    const auto track = readIndexedTrack(file);
    EXPECT_FALSE(track.uuid.isEmpty());
    EXPECT_EQ(track.info.title, "Real");
    EXPECT_EQ(track.info.artist, "Fixture");
    EXPECT_EQ(track.info.status, a3t::Status::ok);
    EXPECT_NEAR(track.info.lengthSeconds, 0.5, 0.01);
    EXPECT_EQ(statusText(track), "ok");
}

TEST(LibraryIndex, UnchangedFileIsNotReadAgain)
{
    tiny::TempDir temp;
    fake(temp.dir.getChildFile("one.a3mkv"), "u1");
    const auto two = fake(temp.dir.getChildFile("two.a3mkv"), "u2");
    FakeReader fakeReader;
    LibraryIndex index(fakeReader.reader());
    index.addRoot(temp.dir);
    ASSERT_TRUE(index.rescan(noCancel));
    EXPECT_EQ(*fakeReader.calls, 2);

    ASSERT_TRUE(index.rescan(noCancel));
    EXPECT_EQ(*fakeReader.calls, 2);

    fake(two, "u2", "Changed title, so a new size");
    ASSERT_TRUE(index.rescan(noCancel));
    EXPECT_EQ(*fakeReader.calls, 3);
    EXPECT_EQ(byUuid(index, "u2")->info.title, "Changed title, so a new size");
}

TEST(LibraryIndex, MovedFileIsFoundByUuid)
{
    tiny::TempDir temp;
    const auto before = fake(temp.dir.getChildFile("old/place.a3mkv"), "moving", "Mover");
    FakeReader fakeReader;
    LibraryIndex index(fakeReader.reader());
    index.addRoot(temp.dir);
    ASSERT_TRUE(index.rescan(noCancel));

    const auto after = temp.dir.getChildFile("new/place.a3mkv");
    after.getParentDirectory().createDirectory();
    ASSERT_TRUE(before.moveFileTo(after));
    ASSERT_TRUE(index.rescan(noCancel));
    ASSERT_EQ(index.tracks().size(), 1u) << "moved, not missing plus new";
    EXPECT_EQ(index.tracks()[0].file, after);
    EXPECT_FALSE(index.tracks()[0].missing);
}

// 2026-12-20: a file deleted from a folder that is there leaves the library (the DJ deleted it); a playlist keeps
// its entry (shown as missing, from the entry's own title).
TEST(LibraryIndex, AFileDeletedFromAFolderThatIsThereLeavesTheIndex)
{
    tiny::TempDir temp;
    fake(temp.dir.getChildFile("stays.a3mkv"), "u1");
    const auto goes = fake(temp.dir.getChildFile("goes.a3mkv"), "u2", "Gone Title");
    FakeReader fakeReader;
    LibraryIndex index(fakeReader.reader());
    index.addRoot(temp.dir);
    ASSERT_TRUE(index.rescan(noCancel));
    ASSERT_TRUE(goes.deleteFile());

    ASSERT_TRUE(index.rescan(noCancel));
    ASSERT_EQ(index.tracks().size(), 1u);
    EXPECT_EQ(byUuid(index, "u2"), nullptr);
    EXPECT_FALSE(byUuid(index, "u1")->missing);
}

// A root that is not there (a stick not plugged in): its tracks leave the library at once too (decided 2026-12-20, no
// "missing" rows); plugged in again, the next rescan brings them back.
TEST(LibraryIndex, TheTracksOfAFolderThatIsNotThereLeaveTheIndexAndComeBackWithIt)
{
    tiny::TempDir temp;
    const auto stick = temp.dir.getChildFile("stick");
    const auto goes = fake(stick.getChildFile("goes.a3mkv"), "u2", "Gone Title");
    fake(temp.dir.getChildFile("home/stays.a3mkv"), "u1");
    FakeReader fakeReader;
    LibraryIndex index(fakeReader.reader());
    index.addRoot(stick);
    index.addRoot(temp.dir.getChildFile("home"));
    ASSERT_TRUE(index.rescan(noCancel));
    const auto saved = temp.dir.getChildFile("saved.a3mkv");
    ASSERT_TRUE(goes.copyFileTo(saved));
    ASSERT_TRUE(stick.deleteRecursively());

    ASSERT_TRUE(index.rescan(noCancel));
    ASSERT_EQ(index.tracks().size(), 1u);
    EXPECT_EQ(byUuid(index, "u2"), nullptr) << "no missing entry";
    for (const auto& track : index.tracks())
        EXPECT_FALSE(track.missing);

    ASSERT_TRUE(stick.createDirectory());
    ASSERT_TRUE(saved.copyFileTo(goes));
    ASSERT_TRUE(index.rescan(noCancel));
    ASSERT_NE(byUuid(index, "u2"), nullptr) << "plugged in again: back";
    EXPECT_FALSE(byUuid(index, "u2")->missing);
}

TEST(LibraryIndex, AFileDeletedDuringTheScanIsSkipped)
{
    tiny::TempDir temp;
    fake(temp.dir.getChildFile("a.a3mkv"), "ua");
    const auto doomed = fake(temp.dir.getChildFile("b.a3mkv"), "ub");
    FakeReader fakeReader;
    const auto read = fakeReader.reader();
    // Reading a (read first: path order) deletes b, which the walk has already listed.
    LibraryIndex index([read, doomed](const juce::File& file) {
        if (file != doomed)
            doomed.deleteFile();
        return read(file);
    });
    index.addRoot(temp.dir);
    ASSERT_TRUE(index.rescan(noCancel));
    ASSERT_EQ(index.tracks().size(), 1u);
    EXPECT_EQ(index.tracks()[0].uuid, "ua");
    EXPECT_EQ(*fakeReader.calls, 1) << "a vanished file is not read";
}

TEST(LibraryIndex, IndexSurvivesSaveAndLoad)
{
    tiny::TempDir temp;
    const auto music = temp.dir.getChildFile("music");
    fake(music.getChildFile("one.a3mkv"), "u1", juce::String::fromUTF8("Sch\xc3\xb6n"), "Artist", "deep,warm");
    const auto gone = fake(music.getChildFile("two.a3mkv"), "u2", "Two");
    FakeReader fakeReader;
    LibraryIndex index(fakeReader.reader());
    index.addRoot(music);
    ASSERT_TRUE(index.rescan(noCancel));
    ASSERT_TRUE(gone.deleteFile());
    ASSERT_TRUE(index.rescan(noCancel));
    Playlist playlist;
    playlist.name = "Warmup";
    playlist.entries.push_back(index.entryFor(0));
    index.playlists.push_back(playlist);

    const auto json = temp.dir.getChildFile("state/library.json");
    juce::String error;
    ASSERT_TRUE(index.save(json, error)) << error;
    EXPECT_TRUE(json.getSiblingFile("playlists").getChildFile("Warmup.m3u8").existsAsFile());

    LibraryIndex loaded(fakeReader.reader());
    ASSERT_TRUE(loaded.load(json, error)) << error;
    ASSERT_EQ(loaded.tracks().size(), index.tracks().size());
    for (size_t i = 0; i < index.tracks().size(); ++i)
    {
        const auto& a = index.tracks()[i];
        const auto& b = loaded.tracks()[i];
        EXPECT_EQ(a.uuid, b.uuid);
        EXPECT_EQ(a.file, b.file);
        EXPECT_EQ(a.size, b.size);
        EXPECT_EQ(a.mtimeMs, b.mtimeMs);
        EXPECT_EQ(a.info.title, b.info.title);
        EXPECT_EQ(a.info.artist, b.info.artist);
        EXPECT_EQ(a.info.status, b.info.status);
        EXPECT_EQ(a.tags, b.tags);
        EXPECT_EQ(a.missing, b.missing);
        EXPECT_EQ(a.analyzed, b.analyzed);
    }
    EXPECT_EQ(loaded.roots(), juce::Array<juce::File>{music});
    ASSERT_EQ(loaded.playlists.size(), 1u);
    EXPECT_EQ(loaded.playlists[0].name, "Warmup");
    EXPECT_EQ(loaded.playlists[0].entries[0].uuid, index.tracks()[0].uuid);

    const auto calls = *fakeReader.calls;
    ASSERT_TRUE(loaded.rescan(noCancel));
    EXPECT_EQ(*fakeReader.calls, calls) << "a loaded index does not read unchanged files again";
}

TEST(LibraryIndex, AMissingIndexFileIsAnEmptyLibrary)
{
    tiny::TempDir temp;
    LibraryIndex index;
    juce::String error;
    EXPECT_TRUE(index.load(temp.dir.getChildFile("none/library.json"), error)) << error;
    EXPECT_TRUE(index.tracks().empty());
}

TEST(LibraryIndex, ACorruptIndexIsRefusedNotCrashed)
{
    tiny::TempDir temp;
    const auto json = temp.dir.getChildFile("library.json");
    const std::vector<std::string> bad{
        "{\"version\":1,\"tracks\":[{\"path\":\"/a.a3mkv\"",                    // cut short
        "[1,2,3]",                                                               // not an object
        "{\"version\":2,\"tracks\":[]}",                                         // a newer index
        "{\"version\":1,\"tracks\":[17]}",                                       // an entry that is no object
        "{\"version\":1,\"tracks\":[{\"title\":\"no path\"}]}",                  // no path
        "{\"version\":1,\"tracks\":[{\"path\":\"relative/x.a3mkv\"}]}",          // not absolute
        "{\"version\":1,\"tracks\":\"many\"}",                                   // wrong type
        "\xff\xfe garbage",
    };
    for (const auto& text : bad)
    {
        ASSERT_TRUE(json.replaceWithData(text.data(), text.size()));
        LibraryIndex index;
        juce::String error;
        EXPECT_FALSE(index.load(json, error)) << text;
        EXPECT_FALSE(error.isEmpty()) << text;
        EXPECT_TRUE(index.tracks().empty()) << text;
    }
}

TEST(LibraryIndex, AnIndexOverTheByteCapIsRefusedBeforeReading)
{
    tiny::TempDir temp;
    const auto json = temp.dir.getChildFile("library.json");
    {
        juce::FileOutputStream out(json);
        ASSERT_TRUE(out.openedOk());
        out.setPosition(maxIndexBytes);
        out.writeByte('}');
    }
    LibraryIndex index;
    juce::String error;
    EXPECT_FALSE(index.load(json, error));
    EXPECT_TRUE(error.contains("large")) << error;
}

TEST(LibraryIndex, FindMatchesTitleArtistAndTags)
{
    tiny::TempDir temp;
    fake(temp.dir.getChildFile("a.a3mkv"), "u1", "Humanoid", "Bec", "techno,dark");
    fake(temp.dir.getChildFile("b.a3mkv"), "u2", "My Habit", "Aaron Hedges", "house");
    fake(temp.dir.getChildFile("c.a3mkv"), "u3", "Damaio", "ENVY", "Dark Ambient");
    FakeReader fakeReader;
    LibraryIndex index(fakeReader.reader());
    index.addRoot(temp.dir);
    ASSERT_TRUE(index.rescan(noCancel));

    EXPECT_EQ(index.find("humanoid"), std::vector<int>{0});
    EXPECT_EQ(index.find("HEDGES"), std::vector<int>{1});
    EXPECT_EQ(index.find("dark"), (std::vector<int>{0, 2}));
    EXPECT_EQ(index.find("dark envy"), std::vector<int>{2}) << "every word must match";
    EXPECT_EQ(index.find("  "), (std::vector<int>{0, 1, 2}));
    EXPECT_TRUE(index.find("nothing like it").empty());
}

TEST(LibraryIndex, APlaylistKeepsOrderAndSurvivesAMove)
{
    tiny::TempDir temp;
    const auto music = temp.dir.getChildFile("music");
    const auto first = fake(music.getChildFile("a.a3mkv"), "ua", "A");
    fake(music.getChildFile("b.a3mkv"), "ub", "B");
    FakeReader fakeReader;
    LibraryIndex index(fakeReader.reader());
    index.addRoot(music);
    ASSERT_TRUE(index.rescan(noCancel));

    Playlist playlist;
    playlist.name = "Set";
    playlist.entries = {index.entryFor(1), index.entryFor(0)}; // B before A
    index.playlists.push_back(playlist);
    const auto json = temp.dir.getChildFile("library.json");
    juce::String error;
    ASSERT_TRUE(index.save(json, error)) << error;

    const auto moved = music.getChildFile("sub/a-renamed.a3mkv");
    moved.getParentDirectory().createDirectory();
    ASSERT_TRUE(first.moveFileTo(moved));

    LibraryIndex later(fakeReader.reader());
    ASSERT_TRUE(later.load(json, error)) << error;
    ASSERT_TRUE(later.rescan(noCancel));
    ASSERT_EQ(later.playlists.size(), 1u);
    const auto& entries = later.playlists[0].entries;
    ASSERT_EQ(entries.size(), 2u);
    EXPECT_EQ(later.tracks()[(size_t)later.resolve(entries[0])].uuid, "ub");
    const auto a = later.resolve(entries[1]);
    ASSERT_GE(a, 0);
    EXPECT_EQ(later.tracks()[(size_t)a].file, moved) << "found by uuid at its new path";
}

TEST(LibraryIndex, AForeignEntryResolvesByPath)
{
    tiny::TempDir temp;
    const auto file = fake(temp.dir.getChildFile("x.a3mkv"), "ux");
    FakeReader fakeReader;
    LibraryIndex index(fakeReader.reader());
    index.addRoot(temp.dir);
    ASSERT_TRUE(index.rescan(noCancel));
    PlaylistEntry foreign;
    foreign.path = file.getFullPathName();
    EXPECT_EQ(index.resolve(foreign), 0);
    foreign.path = temp.dir.getChildFile("y.a3mkv").getFullPathName();
    EXPECT_EQ(index.resolve(foreign), -1);
}

TEST(LibraryIndex, PlaylistNamesThatAreNoFileNameAreRefused)
{
    EXPECT_TRUE(isValidPlaylistName("Warmup 2"));
    EXPECT_FALSE(isValidPlaylistName(""));
    EXPECT_FALSE(isValidPlaylistName("a/b"));
    EXPECT_FALSE(isValidPlaylistName(".hidden"));
    EXPECT_FALSE(isValidPlaylistName("line\nbreak"));

    tiny::TempDir temp;
    LibraryIndex index;
    Playlist bad;
    bad.name = "../escape";
    index.playlists.push_back(bad);
    juce::String error;
    EXPECT_FALSE(index.save(temp.dir.getChildFile("library.json"), error));
    EXPECT_FALSE(temp.dir.getChildFile("escape.m3u8").exists());
}

TEST(LibraryIndex, DefaultIndexFileIsInTheUsersShareFolder)
{
    EXPECT_TRUE(defaultIndexFile().getFullPathName().endsWith(".local/share/a3-tunes/library.json"));
}

// Settings' Remove: the folder goes and so do its tracks (they are not "missing", Tunes no longer
// looks there); a track also under a remaining root stays.
TEST(LibraryIndex, RemovingARootDropsItsTracks)
{
    tiny::TempDir temp;
    FakeReader fakes;
    const auto a = temp.dir.getChildFile("a"), b = temp.dir.getChildFile("b");
    fake(a.getChildFile("one.a3mkv"), "u1");
    fake(a.getChildFile("inner/two.a3mkv"), "u2");
    fake(b.getChildFile("three.a3mkv"), "u3");
    LibraryIndex index(fakes.reader());
    index.addRoot(a);
    index.addRoot(b);
    index.addRoot(a.getChildFile("inner"));
    ASSERT_TRUE(index.rescan(noCancel));
    ASSERT_EQ(index.tracks().size(), 3u);

    EXPECT_TRUE(index.removeRoot(a));
    EXPECT_EQ(index.roots().size(), 2);
    EXPECT_FALSE(index.roots().contains(a));
    EXPECT_EQ(byUuid(index, "u1"), nullptr);
    EXPECT_NE(byUuid(index, "u2"), nullptr) << "still under a remaining root";
    EXPECT_NE(byUuid(index, "u3"), nullptr);
    EXPECT_FALSE(index.removeRoot(a)) << "nothing left to remove";
}

TEST(LibraryIndex, SetRootsReplacesThem)
{
    LibraryIndex index;
    index.addRoot(juce::File("/x"));
    index.setRoots({juce::File("/y"), juce::File("/z"), juce::File("/y")});
    EXPECT_EQ(index.roots(), (juce::Array<juce::File>{juce::File("/y"), juce::File("/z")}));
}

// The TAGS filter needs the DJ's own tags apart from the genre (IndexedTrack::tags holds both, for the search).
TEST(LibraryIndex, KeepsMyTagsApartFromTheGenre)
{
    tiny::TempDir temp;
    tiny::Spec spec;
    spec.stems = 1;
    spec.seconds = 0.5;
    spec.myTags = juce::StringArray{"Peak", "rolling"};
    spec.genre = "Deep House";
    const auto track = readIndexedTrack(tiny::write(temp.dir, "tagged", spec));
    EXPECT_EQ(track.myTags, (juce::StringArray{"Peak", "rolling"}));
    EXPECT_TRUE(track.tags.contains("Deep House")) << "the search still finds the genre";
}

TEST(LibraryIndex, MyTagsSurviveSaveAndLoad)
{
    tiny::TempDir temp;
    IndexedTrack track;
    track.file = temp.dir.getChildFile("x.a3mkv");
    track.uuid = "u1";
    track.myTags = juce::StringArray{"Peak"};
    FakeReader fakeReader;
    auto reader = fakeReader.reader();
    LibraryIndex index([&](const juce::File& file) {
        auto read = reader(file);
        read.myTags = juce::StringArray{"Peak"};
        return read;
    });
    fake(track.file, "u1");
    index.addRoot(temp.dir);
    ASSERT_TRUE(index.rescan(noCancel));
    const auto json = temp.dir.getChildFile("state/library.json");
    juce::String error;
    ASSERT_TRUE(index.save(json, error)) << error;
    LibraryIndex loaded(fakeReader.reader());
    ASSERT_TRUE(loaded.load(json, error)) << error;
    ASSERT_EQ(loaded.tracks().size(), 1u);
    EXPECT_EQ(loaded.tracks()[0].myTags, juce::StringArray{"Peak"});
}

// An index written before myTags was in it: its entries are read again once, so the filter sees their tags.
TEST(LibraryIndex, AnEntryWithoutMyTagsIsReadAgain)
{
    tiny::TempDir temp;
    fake(temp.dir.getChildFile("music/one.a3mkv"), "u1");
    FakeReader fakeReader;
    LibraryIndex index(fakeReader.reader());
    index.addRoot(temp.dir.getChildFile("music"));
    ASSERT_TRUE(index.rescan(noCancel));
    const auto json = temp.dir.getChildFile("library.json");
    juce::String error;
    ASSERT_TRUE(index.save(json, error)) << error;
    auto root = juce::JSON::parse(json);
    for (auto& entry : *root["tracks"].getArray())
        entry.getDynamicObject()->removeProperty("myTags");
    json.replaceWithText(juce::JSON::toString(root));

    LibraryIndex loaded(fakeReader.reader());
    ASSERT_TRUE(loaded.load(json, error)) << error;
    const auto calls = *fakeReader.calls;
    ASSERT_TRUE(loaded.rescan(noCancel));
    EXPECT_EQ(*fakeReader.calls, calls + 1);
}

// A tag written by the TAGS page: that one file is read again, the others are not.
TEST(LibraryIndex, RefreshFileReadsOneFileAgain)
{
    tiny::TempDir temp;
    const auto one = fake(temp.dir.getChildFile("one.a3mkv"), "u1", "One");
    fake(temp.dir.getChildFile("two.a3mkv"), "u2", "Two");
    FakeReader fakeReader;
    LibraryIndex index(fakeReader.reader());
    index.addRoot(temp.dir);
    ASSERT_TRUE(index.rescan(noCancel));
    fake(one, "u1", "One again");
    const auto calls = *fakeReader.calls;
    EXPECT_TRUE(index.refreshFile(one));
    EXPECT_EQ(*fakeReader.calls, calls + 1);
    EXPECT_EQ(byUuid(index, "u1")->info.title, "One again");
    EXPECT_EQ(byUuid(index, "u1")->mtimeMs, one.getLastModificationTime().toMilliseconds());
    EXPECT_FALSE(index.refreshFile(temp.dir.getChildFile("other.a3mkv"))) << "not in the index";
    ASSERT_TRUE(index.rescan(noCancel));
    EXPECT_EQ(*fakeReader.calls, calls + 1) << "the refreshed entry is current";
}

TEST(LibraryIndex, AFileWithAStoredAnalysisIsMarkedAnalyzed)
{
    tiny::TempDir temp;
    tiny::Spec spec;
    spec.seconds = 0.5;
    const auto file = tiny::write(temp.dir, "real", spec);
    auto track = readIndexedTrack(file);
    EXPECT_FALSE(track.analyzed);
    EXPECT_EQ(statusColumnText(track), "ok");

    analyze::Result analysis;
    analysis.analyzer.name = "a3-analyze";
    analysis.analyzer.version = "1";
    analysis.bpm = 120;
    ASSERT_EQ(analyzestore::store(file, analysis), "");
    track = readIndexedTrack(file);
    EXPECT_TRUE(track.analyzed);
    EXPECT_EQ(statusColumnText(track), "ok ANALYZED");
    track.missing = true;
    EXPECT_EQ(statusColumnText(track), "missing");
}

// ---- the library's refresh: the cheap look at the folders' times, then a rescan when one changed ----------------

TEST(LibraryIndex, ACheckReadsNothingWhenNoFolderChanged)
{
    tiny::TempDir temp;
    fake(temp.dir.getChildFile("sub/one.a3mkv"), "u1");
    FakeReader fakeReader;
    LibraryIndex index(fakeReader.reader());
    index.addRoot(temp.dir);
    ASSERT_TRUE(index.rescan(noCancel));
    const auto calls = *fakeReader.calls;
    EXPECT_EQ(index.rescanIfChanged(noCancel), LibraryIndex::Check::unchanged);
    EXPECT_EQ(*fakeReader.calls, calls);
}

// The maintainer's case: a new file in a folder appears, a deleted one disappears; playlists stay as they were.
TEST(LibraryIndex, ACheckFindsAFileAddedAndOneDeleted)
{
    tiny::TempDir temp;
    const auto music = temp.dir.getChildFile("music");
    const auto first = fake(music.getChildFile("sub/one.a3mkv"), "u1", "One");
    FakeReader fakeReader;
    LibraryIndex index(fakeReader.reader());
    index.addRoot(music);
    ASSERT_TRUE(index.rescan(noCancel));
    Playlist set;
    set.name = "Set";
    set.entries = {index.entryFor(0)};
    index.playlists.push_back(set);

    // A directory's time has the file system's resolution: a step past it, so the change shows.
    juce::Thread::sleep(20);
    fake(music.getChildFile("sub/deeper/two.a3mkv"), "u2", "Two");
    ASSERT_EQ(index.rescanIfChanged(noCancel), LibraryIndex::Check::rescanned);
    ASSERT_NE(byUuid(index, "u2"), nullptr) << "the new file appears";
    EXPECT_EQ(index.tracks().size(), 2u);

    juce::Thread::sleep(20);
    ASSERT_TRUE(first.deleteFile());
    ASSERT_EQ(index.rescanIfChanged(noCancel), LibraryIndex::Check::rescanned);
    EXPECT_EQ(byUuid(index, "u1"), nullptr) << "the deleted file disappears";
    EXPECT_EQ(index.tracks().size(), 1u);
    ASSERT_EQ(index.playlists.size(), 1u) << "the playlists are the index's, not the scan's";
    EXPECT_EQ(index.playlists[0].entries.size(), 1u);
    EXPECT_EQ(index.rescanIfChanged(noCancel), LibraryIndex::Check::unchanged);
}

TEST(LibraryIndex, FolderStampsNameEveryFolderUnderTheRoots)
{
    tiny::TempDir temp;
    fake(temp.dir.getChildFile("a/b/one.a3mkv"), "u1");
    temp.dir.getChildFile("empty").createDirectory();
    const auto stamps = folderStampsOf({temp.dir}, noCancel);
    for (const auto* folder : {"", "a", "a/b", "empty"})
        EXPECT_EQ(stamps.count(temp.dir.getChildFile(folder).getFullPathName()), 1u) << folder;
    EXPECT_EQ(stamps.size(), 4u);
}

// ---- a playlist's rename: the name, the file with it, never over another ----------------------------------------

namespace
{
struct Playlists
{
    tiny::TempDir temp;
    juce::File json = temp.dir.getChildFile("library.json");
    LibraryIndex index;

    Playlists()
    {
        for (const auto* name : {"Warmup", "Peak"})
        {
            Playlist playlist;
            playlist.name = name;
            PlaylistEntry entry;
            entry.uuid = juce::String("u-") + name;
            entry.path = "/music/" + juce::String(name) + ".a3mkv";
            entry.title = name;
            playlist.entries = {entry};
            index.playlists.push_back(playlist);
        }
        juce::String error;
        EXPECT_TRUE(index.save(json, error)) << error;
    }

    juce::File file(const juce::String& name) const
    {
        return LibraryIndex::playlistFolder(json).getChildFile(name + ".m3u8");
    }
};
} // namespace

TEST(LibraryIndex, ARenamedPlaylistTakesItsFileAndEntriesAlong)
{
    Playlists lists;
    juce::String error;
    ASSERT_TRUE(lists.index.renamePlaylist(lists.json, 0, "Opening", error)) << error;
    EXPECT_EQ(lists.index.playlists[0].name, "Opening");
    EXPECT_FALSE(lists.file("Warmup").exists()) << "the old file goes";
    ASSERT_TRUE(lists.file("Opening").existsAsFile());

    LibraryIndex loaded;
    ASSERT_TRUE(loaded.load(lists.json, error)) << error;
    ASSERT_EQ(loaded.playlists.size(), 2u) << "no copy under the old name";
    const auto opening = loaded.playlists[0].name == "Opening" ? 0 : 1;
    EXPECT_EQ(loaded.playlists[(size_t)opening].name, "Opening");
    ASSERT_EQ(loaded.playlists[(size_t)opening].entries.size(), 1u);
    EXPECT_EQ(loaded.playlists[(size_t)opening].entries[0].uuid, "u-Warmup");
}

TEST(LibraryIndex, ARenameIsRefusedForAnEmptyAnInvalidOrATakenName)
{
    Playlists lists;
    for (const auto* name : {"", "a/b", ".hidden", "Peak", "PEAK"})
    {
        juce::String error;
        EXPECT_FALSE(lists.index.renamePlaylist(lists.json, 0, name, error)) << name;
        EXPECT_TRUE(error.isNotEmpty()) << name;
        EXPECT_EQ(lists.index.playlists[0].name, "Warmup") << name;
        EXPECT_TRUE(lists.file("Warmup").existsAsFile()) << name;
    }
    EXPECT_EQ(playlistNameProblem(lists.index.playlists, 0, "Warmup"), "") << "its own name is no problem";
    EXPECT_EQ(playlistNameProblem(lists.index.playlists, 0, "Closing"), "");
    EXPECT_TRUE(playlistNameProblem(lists.index.playlists, 0, "peak").isNotEmpty());
    juce::String error;
    EXPECT_FALSE(lists.index.renamePlaylist(lists.json, 7, "Closing", error)) << "no such playlist";
}

// A file of that name already lies in the playlist folder (another program's, or one not read): never clobbered.
TEST(LibraryIndex, ARenameNeverWritesOverAnotherFile)
{
    Playlists lists;
    ASSERT_TRUE(lists.file("Closing").replaceWithText("#EXTM3U\n/elsewhere/x.mp3\n"));
    const auto before = lists.file("Closing").loadFileAsString();
    juce::String error;
    EXPECT_FALSE(lists.index.renamePlaylist(lists.json, 0, "Closing", error));
    EXPECT_TRUE(error.contains("Closing")) << error;
    EXPECT_EQ(lists.file("Closing").loadFileAsString(), before);
    EXPECT_TRUE(lists.file("Warmup").existsAsFile());
    EXPECT_EQ(lists.index.playlists[0].name, "Warmup");
}

// A playlist made in this run and not saved yet has no file: the rename writes one.
TEST(LibraryIndex, ARenameOfAPlaylistWithoutAFileWritesOne)
{
    Playlists lists;
    Playlist fresh;
    fresh.name = "Playlist 1";
    lists.index.playlists.push_back(fresh);
    juce::String error;
    ASSERT_TRUE(lists.index.renamePlaylist(lists.json, 2, "Afterhours", error)) << error;
    EXPECT_TRUE(lists.file("Afterhours").existsAsFile());
}

// ---- every attribute the columns show is kept by the index --------------------------------------------------------

TEST(LibraryIndex, TheDetailsAreReadFromTheFile)
{
    tiny::TempDir temp;
    tiny::Spec spec;
    spec.stems = 1;
    spec.seconds = 0.5;
    spec.genre = "Deep House";
    spec.bpm = 124.0;
    a3t::StemSource source;
    source.method = "a3-stem-separator";
    spec.stemSource = source;
    const auto track = readIndexedTrack(tiny::write(temp.dir, "detailed", spec));
    EXPECT_EQ(track.details.genre, "Deep House");
    EXPECT_NEAR(track.details.bpm, 124.0, 0.01) << "the grid's tempo";
    EXPECT_EQ(track.details.stemSource, "a3-stem-separator");
}

TEST(LibraryIndex, TheDetailsSurviveSaveAndLoad)
{
    tiny::TempDir temp;
    TrackDetails details;
    details.album = "Album";
    details.albumArtist = "Various";
    details.genre = "Techno";
    details.label = "Label";
    details.remixer = "Remixer";
    details.composer = "Composer";
    details.comment = "Comment";
    details.dateAdded = "2026-12-20";
    details.key = "8A";
    details.codec = "flac";
    details.stemSource = "artist-stems";
    details.year = 1999;
    details.trackNo = 3;
    details.rating = 4;
    details.playCount = 12;
    details.sampleRate = 44100;
    details.hotCues = 5;
    details.events = 9;
    details.bpm = 126.5;
    details.lufs = -8.5;
    details.bitrate = 320000;
    FakeReader fakeReader;
    auto reader = fakeReader.reader();
    LibraryIndex index([&](const juce::File& file) {
        auto read = reader(file);
        read.details = details;
        return read;
    });
    fake(temp.dir.getChildFile("music/x.a3mkv"), "u1");
    index.addRoot(temp.dir.getChildFile("music"));
    ASSERT_TRUE(index.rescan(noCancel));
    const auto json = temp.dir.getChildFile("library.json");
    juce::String error;
    ASSERT_TRUE(index.save(json, error)) << error;
    LibraryIndex loaded(fakeReader.reader());
    ASSERT_TRUE(loaded.load(json, error)) << error;
    ASSERT_EQ(loaded.tracks().size(), 1u);
    EXPECT_TRUE(loaded.tracks()[0].details == details);

    // An index written before the details: read again once, as an entry without myTags is.
    auto root = juce::JSON::parse(json);
    for (auto& entry : *root["tracks"].getArray())
        entry.getDynamicObject()->removeProperty("details");
    json.replaceWithText(juce::JSON::toString(root));
    LibraryIndex older(fakeReader.reader());
    ASSERT_TRUE(older.load(json, error)) << error;
    const auto calls = *fakeReader.calls;
    ASSERT_TRUE(older.rescan(noCancel));
    EXPECT_EQ(*fakeReader.calls, calls + 1);
}
