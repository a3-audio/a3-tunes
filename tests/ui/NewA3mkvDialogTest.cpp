// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// NEW a3mkv on the STEM page: the key (there without a track too), the dialog's rows and fields, CREATE live only with
// four stems, the write as a job and what it leaves in the library folder.
#include "MessagePump.h"
#include "TestAudio.h"
#include "TrackPagesFixture.h"
#include "ui/LibraryList.h"
#include "ui/NewA3mkvDialog.h"
#include "ui/Palette.h"
#include "ui/StemPage.h"

#include <a3t/Reader.h>

#include <gtest/gtest.h>

using namespace pagetest;
using trackedit::Field;

namespace
{
struct Folders
{
    tiny::TempDir sources, library;

    juce::File tone(const juce::String& name, double seconds = 1.0)
    {
        const auto file = sources.dir.getChildFile(name);
        testaudio::Format format;
        format.flac = file.hasFileExtension("flac");
        EXPECT_TRUE(testaudio::writeSine(file, seconds, 0.25f, format));
        return file;
    }

    juce::StringArray libraryNames() const
    {
        juce::StringArray names;
        for (const auto& file : library.dir.findChildFiles(juce::File::findFilesAndDirectories, false, "*"))
            names.add(file.getFileName());
        return names;
    }
};

struct Dialog
{
    Folders folders;
    NewA3mkvDialog dialog;

    Dialog()
    {
        dialog.setLineHeight(line);
        dialog.setSize(width, height);
        dialog.setLibraryFolders({folders.library.dir});
        dialog.open();
    }

    void setFourStems()
    {
        const char* const names[] = {"one.flac", "two.flac", "three.wav", "four.flac"};
        for (int s = 0; s < 4; ++s)
            dialog.setStem(s, folders.tone(names[s]));
    }
};
} // namespace

TEST(NewA3mkvDialog, TheKeyIsOnTheStemPageWithoutATrackAndOpensThePaintedDialog)
{
    StemPage page;
    page.setLineHeight(line);
    page.setSize(width, height);
    auto& key = page.newSetKey();
    EXPECT_EQ(key.getButtonText(), "NEW a3mkv");
    EXPECT_TRUE(key.isEnabled()) << "it makes a file: it needs none loaded";
    EXPECT_TRUE(page.bar().isParentOf(&key));
    EXPECT_FALSE(page.newSetDialog().isOpen());

    key.triggerClick();
    uitest::pumpUntil([&page] { return page.newSetDialog().isOpen(); }, 1000);
    ASSERT_TRUE(page.newSetDialog().isOpen());
    EXPECT_TRUE(page.newSetDialog().isVisible());
    EXPECT_EQ(page.newSetDialog().getBounds(), page.getLocalBounds()) << "over the whole page";
    const auto image = paint(page);
    const auto box = page.newSetDialog().dialogArea();
    ASSERT_FALSE(box.isEmpty());
    EXPECT_GT(uitest::distinctColours(image, box), 8) << "the dialog paints its rows, fields and keys";
    for (int stem = 0; stem < a3t::numStems; ++stem)
        EXPECT_GT(pixelsLike(image, page.newSetDialog().stemNumberArea(stem), palette::stem(stem)), 0)
            << "stem " << stem << "'s number in the colour of its index";
    EXPECT_FALSE(page.newSetDialog().createKey().isEnabled());
}

TEST(NewA3mkvDialog, CreateIsLiveOnlyWithTheFourStems)
{
    Dialog d;
    EXPECT_FALSE(d.dialog.createKey().isEnabled());
    d.dialog.setStem(0, d.folders.tone("a.flac"));
    d.dialog.setStem(1, d.folders.tone("b.flac"));
    d.dialog.setStem(2, d.folders.tone("c.flac"));
    EXPECT_FALSE(d.dialog.createKey().isEnabled());
    d.dialog.setOriginal(d.folders.tone("mix.wav"));
    EXPECT_FALSE(d.dialog.createKey().isEnabled()) << "the original is no stem";
    d.dialog.setStem(3, d.folders.tone("d.flac"));
    EXPECT_TRUE(d.dialog.createKey().isEnabled());
    d.dialog.setStem(1, juce::File());
    EXPECT_FALSE(d.dialog.createKey().isEnabled());
}

TEST(NewA3mkvDialog, TheLabelsAreTheFileNamesUntilTheUserTypesOthers)
{
    Dialog d;
    d.dialog.setStem(0, d.folders.tone("Song - kick and hats.flac"));
    EXPECT_EQ(d.dialog.labelField(0).getText(), "Song - kick and hats");
    d.dialog.typeLabel(0, "my drums");
    EXPECT_EQ(d.dialog.request().labels[0], "my drums");
    d.dialog.setStem(0, d.folders.tone("other.flac"));
    EXPECT_EQ(d.dialog.labelField(0).getText(), "my drums") << "a typed label stays";
    d.dialog.setStem(1, d.folders.tone("x.flac"));
    d.dialog.setStem(1, d.folders.tone("y.flac"));
    EXPECT_EQ(d.dialog.labelField(1).getText(), "y") << "a default follows the file";
}

TEST(NewA3mkvDialog, TheTitleComesFromTheMixElseTheFirstStemAndNamesTheFile)
{
    Dialog d;
    d.dialog.setStem(0, d.folders.tone("first stem.flac"));
    EXPECT_EQ(d.dialog.field(Field::title).getText(), "first stem");
    d.dialog.setOriginal(d.folders.tone("the mix.wav"));
    EXPECT_EQ(d.dialog.field(Field::title).getText(), "the mix") << "the mix's name over a default";
    d.dialog.typeInto(Field::title, "Night Drive");
    d.dialog.typeInto(Field::artist, "Bec");
    d.dialog.setOriginal(d.folders.tone("another mix.wav"));
    EXPECT_EQ(d.dialog.field(Field::title).getText(), "Night Drive") << "a typed title stays";
    EXPECT_TRUE(d.dialog.fileNameText().contains("Bec - Night Drive.a3mkv")) << d.dialog.fileNameText();
    EXPECT_TRUE(d.dialog.fileNameText().contains(d.folders.library.dir.getFullPathName())) << d.dialog.fileNameText();
}

TEST(NewA3mkvDialog, TheFieldsAreTheTrackGridsAndARefusalSaysWhy)
{
    Dialog d;
    for (const auto& info : trackedit::fields())
        EXPECT_FALSE(d.dialog.field(info.field).getBounds().isEmpty()) << info.name;
    d.dialog.typeInto(Field::year, "soon");
    EXPECT_TRUE(d.dialog.statusText().contains("YEAR")) << d.dialog.statusText();
    EXPECT_EQ(d.dialog.field(Field::year).getText(), "");
    d.dialog.typeInto(Field::genre, "Techno");
    EXPECT_EQ(d.dialog.request().data.track.genre, "Techno");
}

TEST(NewA3mkvDialog, AFolderOfFourStemsFillsTheRowsInPathOrder)
{
    Dialog d;
    const auto stems = d.folders.sources.dir.getChildFile("stems");
    ASSERT_TRUE(stems.createDirectory());
    for (const auto* name : {"4 d.flac", "1 a.flac", "3 c.wav", "2 b.flac"})
        ASSERT_TRUE(testaudio::writeSine(stems.getChildFile(name), 0.5, 0.25f, {}));
    d.dialog.takeFolderOfStems(stems);
    EXPECT_EQ(d.dialog.request().stems[0].getFileName(), "1 a.flac");
    EXPECT_EQ(d.dialog.request().stems[3].getFileName(), "4 d.flac");
    EXPECT_TRUE(d.dialog.createKey().isEnabled());

    const auto five = d.folders.sources.dir.getChildFile("five");
    ASSERT_TRUE(five.createDirectory());
    for (const auto* name : {"a.flac", "b.flac", "c.flac", "d.flac", "e.flac"})
        ASSERT_TRUE(testaudio::writeSine(five.getChildFile(name), 0.5, 0.25f, {}));
    d.dialog.takeFolderOfStems(five);
    EXPECT_TRUE(d.dialog.statusText().contains("5")) << d.dialog.statusText();
    EXPECT_EQ(d.dialog.request().stems[0].getFileName(), "1 a.flac") << "the rows stay as they were";
}

TEST(NewA3mkvDialog, CreateWritesTheSetAsAJobAndHandsItOver)
{
    Dialog d;
    d.setFourStems();
    d.dialog.typeLabel(2, "whatever I call it");
    d.dialog.typeInto(Field::artist, "Bec");
    d.dialog.typeInto(Field::title, "Night Drive");
    juce::File created;
    juce::String said;
    d.dialog.onCreated = [&](const juce::File& file, const juce::String& message) {
        created = file;
        said = message;
    };
    d.dialog.createKey().triggerClick();
    ASSERT_TRUE(uitest::pumpUntil([&created] { return created != juce::File(); }, 20000)) << d.dialog.statusText();
    EXPECT_EQ(created.getFileName(), "Bec - Night Drive.a3mkv");
    EXPECT_TRUE(said.contains("Run ANALYZE")) << said;
    EXPECT_EQ(d.folders.libraryNames(), juce::StringArray{"Bec - Night Drive.a3mkv"});
    EXPECT_FALSE(d.dialog.isOpen()) << "done: the dialog closes";
    const auto opened = a3t::openTrack(created);
    ASSERT_EQ(opened.status, a3t::Status::ok);
    EXPECT_EQ(opened.data.stems[0].label, "one");
    EXPECT_EQ(opened.data.stems[2].label, "whatever I call it");
}

TEST(NewA3mkvDialog, ARefusalStaysInTheDialogAndLeavesNothing)
{
    Dialog d;
    d.setFourStems();
    d.dialog.setStem(1, d.folders.tone("long.flac", 1.5));
    d.dialog.typeInto(Field::title, "x");
    bool created = false;
    d.dialog.onCreated = [&created](const juce::File&, const juce::String&) { created = true; };
    d.dialog.createKey().triggerClick();
    ASSERT_TRUE(uitest::pumpUntil([&d] { return !d.dialog.busy() && d.dialog.statusText().contains("Stem 2"); }, 20000))
        << d.dialog.statusText();
    EXPECT_FALSE(created);
    EXPECT_TRUE(d.dialog.isOpen());
    EXPECT_TRUE(d.folders.libraryNames().isEmpty());
}

TEST(NewA3mkvDialog, CancelClosesTheDialog)
{
    Dialog d;
    d.dialog.cancelKey().triggerClick();
    uitest::pumpUntil([&d] { return !d.dialog.isOpen(); }, 1000);
    EXPECT_FALSE(d.dialog.isOpen());
}

TEST(LibraryList, SelectFileSelectsItsRow)
{
    LibraryList list;
    list.setSize(900, 400);
    std::vector<IndexedTrack> tracks(2);
    tracks[0].file = juce::File("/lib/a.a3mkv");
    tracks[1].file = juce::File("/lib/b.a3mkv");
    for (auto& t : tracks)
        t.info.status = a3t::Status::ok;
    list.setTracks(tracks);
    EXPECT_TRUE(list.selectFile(juce::File("/lib/b.a3mkv")));
    EXPECT_EQ(list.selectedFiles(), juce::Array<juce::File>{juce::File("/lib/b.a3mkv")});
    EXPECT_FALSE(list.selectFile(juce::File("/lib/none.a3mkv")));
}

// Not a check: with A3TUNES_TEST_PICTURES set, the dialog filled in as a PNG in that folder, for the report.
TEST(NewA3mkvDialog, PictureWhenAsked)
{
    const auto folder = juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_PICTURES", {});
    if (folder.isEmpty())
        GTEST_SKIP() << "A3TUNES_TEST_PICTURES not set";
    StemPage page;
    page.setLineHeight(line);
    page.setSize(width, height);
    page.newSetKey().triggerClick();
    uitest::pumpUntil([&page] { return page.newSetDialog().isOpen(); }, 1000);
    Folders folders;
    auto& dialog = page.newSetDialog();
    dialog.setLibraryFolders({folders.library.dir});
    const char* const names[] = {"Night Drive - low.flac", "Night Drive - beat.flac", "Night Drive - keys.flac",
                                 "Night Drive - voice.flac"};
    for (int s = 0; s < 4; ++s)
        dialog.setStem(s, folders.tone(names[s]));
    dialog.setOriginal(folders.tone("Night Drive.wav"));
    dialog.typeInto(Field::artist, "Bec");
    dialog.typeInto(Field::genre, "Techno");
    const auto file = juce::File(folder).getChildFile("new-a3mkv-dialog.png");
    juce::FileOutputStream out(file);
    out.setPosition(0);
    out.truncate();
    ASSERT_TRUE(juce::PNGImageFormat().writeImageToStream(paint(page), out));
}
