// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// A separated track into the library folder: the names, replace and keep both, and never a half file.
#include "ui/LibraryPlacement.h"
#include "TinyA3mkv.h"

#include <gtest/gtest.h>

#include <sys/stat.h>

namespace
{
struct Folders
{
    tiny::TempDir temp;
    juce::File library = temp.dir.getChildFile("library");
    juce::File staging = temp.dir.getChildFile("staging");

    Folders()
    {
        library.createDirectory();
        staging.createDirectory();
    }

    juce::File staged(const juce::String& content = "the new track") const
    {
        const auto file = staging.getChildFile("Song.a3mkv");
        EXPECT_TRUE(file.replaceWithText(content));
        return file;
    }

    juce::StringArray names() const
    {
        juce::StringArray result;
        for (const auto& f : library.findChildFiles(juce::File::findFilesAndDirectories, false, "*",
                                                    juce::File::FollowSymlinks::no))
            result.add(f.getFileName());
        result.sort(false);
        return result;
    }
};
} // namespace

TEST(LibraryPlacement, TheTargetIsTheInputsNameAsA3mkv)
{
    const juce::File folder("/music");
    EXPECT_EQ(libraryTargetFor(folder, juce::File("/drops/My Song.flac")), juce::File("/music/My Song.a3mkv"));
    EXPECT_EQ(libraryTargetFor(folder, juce::File("/drops/a.b.wav")), juce::File("/music/a.b.a3mkv"));
}

TEST(LibraryPlacement, KeepBothTakesTheFirstFreeNumber)
{
    Folders f;
    EXPECT_EQ(keepBothTargetFor(f.library, "Song").getFileName(), "Song (2).a3mkv");
    f.library.getChildFile("Song (2).a3mkv").replaceWithText("x");
    f.library.getChildFile("Song (3).a3mkv").replaceWithText("x");
    EXPECT_EQ(keepBothTargetFor(f.library, "Song").getFileName(), "Song (4).a3mkv");
}

TEST(LibraryPlacement, ANewNameMovesTheFileInWholeAndLeavesNothingElse)
{
    Folders f;
    const auto staged = f.staged();
    const auto placed = placeInLibrary(staged, f.library, "Song", PlaceChoice::newName);
    ASSERT_TRUE(placed.ok) << placed.problem;
    EXPECT_EQ(placed.file, f.library.getChildFile("Song.a3mkv"));
    EXPECT_FALSE(placed.tookAnotherName);
    EXPECT_EQ(placed.file.loadFileAsString(), "the new track");
    EXPECT_FALSE(staged.exists());
    EXPECT_EQ(f.names(), juce::StringArray({"Song.a3mkv"})) << "no part file is left";
}

TEST(LibraryPlacement, ReplaceTakesTheOldFilesName)
{
    Folders f;
    f.library.getChildFile("Song.a3mkv").replaceWithText("the old track");
    const auto placed = placeInLibrary(f.staged(), f.library, "Song", PlaceChoice::replace);
    ASSERT_TRUE(placed.ok) << placed.problem;
    EXPECT_EQ(placed.file.getFileName(), "Song.a3mkv");
    EXPECT_EQ(placed.file.loadFileAsString(), "the new track");
    EXPECT_EQ(f.names(), juce::StringArray({"Song.a3mkv"}));
}

TEST(LibraryPlacement, KeepBothLeavesTheOldFileAlone)
{
    Folders f;
    f.library.getChildFile("Song.a3mkv").replaceWithText("the old track");
    const auto placed = placeInLibrary(f.staged(), f.library, "Song", PlaceChoice::keepBoth);
    ASSERT_TRUE(placed.ok) << placed.problem;
    EXPECT_EQ(placed.file.getFileName(), "Song (2).a3mkv");
    EXPECT_EQ(placed.file.loadFileAsString(), "the new track");
    EXPECT_EQ(f.library.getChildFile("Song.a3mkv").loadFileAsString(), "the old track");
    EXPECT_EQ(f.names(), juce::StringArray({"Song (2).a3mkv", "Song.a3mkv"}));
}

// Asked when the job started, the name was free; it is not when the job ends: no clobbering.
TEST(LibraryPlacement, ANameThatAppearedMeanwhileIsNeverWrittenOver)
{
    Folders f;
    f.library.getChildFile("Song.a3mkv").replaceWithText("copied in meanwhile");
    const auto placed = placeInLibrary(f.staged(), f.library, "Song", PlaceChoice::newName);
    ASSERT_TRUE(placed.ok) << placed.problem;
    EXPECT_TRUE(placed.tookAnotherName);
    EXPECT_EQ(placed.file.getFileName(), "Song (2).a3mkv");
    EXPECT_EQ(f.library.getChildFile("Song.a3mkv").loadFileAsString(), "copied in meanwhile");
}

TEST(LibraryPlacement, AFailedPlacementLeavesNothingInTheFolder)
{
    Folders f;
    const auto staged = f.staged();
    ASSERT_EQ(::chmod(f.library.getFullPathName().toRawUTF8(), 0500), 0);
    const auto placed = placeInLibrary(staged, f.library, "Song", PlaceChoice::newName);
    ::chmod(f.library.getFullPathName().toRawUTF8(), 0700);
    EXPECT_FALSE(placed.ok);
    EXPECT_TRUE(placed.problem.isNotEmpty());
    EXPECT_TRUE(f.names().isEmpty()) << f.names().joinIntoString(", ");
    EXPECT_TRUE(staged.existsAsFile()) << "the paid result stays where it was";
}

TEST(LibraryPlacement, AMissingFolderIsAProblemNotACrash)
{
    Folders f;
    const auto staged = f.staged();
    const auto placed = placeInLibrary(staged, f.library.getChildFile("gone"), "Song", PlaceChoice::newName);
    EXPECT_FALSE(placed.ok);
    EXPECT_TRUE(staged.existsAsFile());
}

// The rename onto the name fails after the file is already beside it: it goes back, nothing stays.
TEST(LibraryPlacement, AFailedRenameTakesThePartFileBackOut)
{
    Folders f;
    const auto blocking = f.library.getChildFile("Song.a3mkv");
    ASSERT_TRUE(blocking.createDirectory().wasOk()); // a folder of that name, not empty
    ASSERT_TRUE(blocking.getChildFile("inside").replaceWithText("x"));
    const auto staged = f.staged();
    const auto placed = placeInLibrary(staged, f.library, "Song", PlaceChoice::replace);
    EXPECT_FALSE(placed.ok);
    EXPECT_TRUE(placed.problem.contains("Song.a3mkv")) << placed.problem;
    EXPECT_EQ(f.names(), juce::StringArray({"Song.a3mkv"})) << "no part file is left beside it";
    EXPECT_EQ(staged.loadFileAsString(), "the new track") << "the paid result is back where it was";
}
