// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// NEW a3mkv without the UI: four generated stems (and a mix) into one set, the refusals naming the file, and a
// library folder that holds the new set and nothing else, or nothing new at all.
#include "NewA3mkv.h"
#include "TestAudio.h"

#include <a3t/Reader.h>

#include <gtest/gtest.h>

namespace
{
constexpr double seconds = 2.0;
constexpr juce::int64 frames = 88200; // two seconds at 44.1 kHz

struct TempDir
{
    juce::File dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                         .getChildFile("a3tunes-newa3mkv-" + juce::Uuid().toString());
    TempDir() { dir.createDirectory(); }
    ~TempDir() { dir.deleteRecursively(); }
};

// Everything in `folder`, hidden files included.
juce::StringArray namesIn(const juce::File& folder)
{
    juce::StringArray names;
    for (const auto& file : folder.findChildFiles(juce::File::findFilesAndDirectories, false, "*"))
        names.add(file.getFileName());
    names.sort(false);
    return names;
}

struct Sources
{
    TempDir sources, library;
    newa3mkv::Request request;

    Sources()
    {
        const char* const names[] = {"kick and hats", "sub", "pads 2", "voice"};
        for (size_t s = 0; s < 4; ++s)
        {
            request.stems[s] = tone(names[s] + juce::String(".flac"), seconds, {});
            request.labels[s] = newa3mkv::defaultLabel(request.stems[s]);
        }
        request.data.track.title = "Night Drive";
        request.data.track.artist = "Bec";
        request.data.track.genre = "Techno";
        request.folder = library.dir;
    }

    juce::File tone(const juce::String& name, double length, testaudio::Format format)
    {
        const auto file = sources.dir.getChildFile(name);
        format.flac = file.hasFileExtension("flac");
        EXPECT_TRUE(testaudio::writeSine(file, length, 0.25f, format));
        return file;
    }

    newa3mkv::Result create(std::function<bool()> cancelled = [] { return false; })
    {
        return newa3mkv::create(request, [this](const juce::String& line) { lines.add(line); }, cancelled);
    }

    juce::StringArray lines;
};
} // namespace

TEST(NewA3mkv, FourStemsBecomeOneSetWithTheUsersLabels)
{
    Sources s;
    s.request.labels[2] = "my own name";
    s.request.labels[3] = {};
    const auto result = s.create();
    ASSERT_TRUE(result.ok) << result.message;
    EXPECT_EQ(result.file, s.library.dir.getChildFile("Bec - Night Drive.a3mkv"));
    EXPECT_EQ(namesIn(s.library.dir), juce::StringArray{"Bec - Night Drive.a3mkv"}) << "the new set and nothing else";

    const auto opened = a3t::openTrack(result.file);
    ASSERT_EQ(opened.status, a3t::Status::ok);
    EXPECT_EQ(opened.layout.audioTracks, 5) << "a silent original and the four stems";
    EXPECT_EQ(opened.layout.sampleRate, 44100);
    EXPECT_EQ(opened.layout.lengthFrames, frames);
    EXPECT_EQ(opened.data.stems[0].label, "kick and hats");
    EXPECT_EQ(opened.data.stems[1].label, "sub");
    EXPECT_EQ(opened.data.stems[2].label, "my own name");
    EXPECT_EQ(opened.data.stems[3].label, "");
    EXPECT_EQ(opened.data.track.title, "Night Drive");
    EXPECT_EQ(opened.data.track.artist, "Bec");
    EXPECT_EQ(opened.data.track.genre, "Techno");
    EXPECT_EQ(opened.data.track.audio.source, a3t::noOriginalSource);
    ASSERT_TRUE(opened.data.stemSource.has_value());
    EXPECT_EQ(opened.data.stemSource->method, "loose-files");
    EXPECT_FALSE(opened.data.analysis.grid.has_value()) << "no grid until ANALYZE";
    EXPECT_TRUE(opened.data.events.empty());
    EXPECT_TRUE(result.message.contains("Bec - Night Drive.a3mkv")) << result.message;
}

TEST(NewA3mkv, TheMixBecomesTheOriginal)
{
    Sources s;
    s.request.original = s.tone("mix.wav", seconds, {});
    const auto result = s.create();
    ASSERT_TRUE(result.ok) << result.message;
    const auto opened = a3t::openTrack(result.file);
    ASSERT_EQ(opened.status, a3t::Status::ok);
    EXPECT_EQ(opened.layout.audioTracks, 5);
    EXPECT_EQ(opened.layout.lengthFrames, frames);
    EXPECT_NE(opened.data.track.audio.source, a3t::noOriginalSource);
    EXPECT_EQ(namesIn(s.library.dir), juce::StringArray{"Bec - Night Drive.a3mkv"});
}

TEST(NewA3mkv, AStemAtAnotherRateIsRefusedNamingIt)
{
    Sources s;
    testaudio::Format at48;
    at48.sampleRate = 48000.0;
    s.request.stems[2] = s.tone("pads at 48.wav", seconds, at48);
    const auto result = s.create();
    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.message.contains("Stem 3")) << result.message;
    EXPECT_TRUE(result.message.contains("pads at 48.wav")) << result.message;
    EXPECT_TRUE(result.message.contains("48000")) << result.message;
    EXPECT_TRUE(namesIn(s.library.dir).isEmpty());
}

TEST(NewA3mkv, AStemOfAnotherLengthIsRefusedWithBothLengths)
{
    Sources s;
    s.request.stems[1] = s.tone("sub long.flac", (double)(frames + 10) / 44100.0, {});
    const auto result = s.create();
    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.message.contains("Stem 2")) << result.message;
    EXPECT_TRUE(result.message.contains("sub long.flac")) << result.message;
    EXPECT_TRUE(result.message.contains("88210")) << result.message;
    EXPECT_TRUE(result.message.contains("88200")) << result.message;
    EXPECT_TRUE(namesIn(s.library.dir).isEmpty());
}

TEST(NewA3mkv, AnOriginalOfAnotherLengthIsRefused)
{
    Sources s;
    s.request.original = s.tone("mix.wav", 3.0, {});
    const auto result = s.create();
    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.message.contains("ORIGINAL")) << result.message;
    EXPECT_TRUE(result.message.contains("mix.wav")) << result.message;
    EXPECT_TRUE(namesIn(s.library.dir).isEmpty());
}

TEST(NewA3mkv, AnUnreadableOrUnsupportedFileIsRefusedNamingIt)
{
    Sources s;
    const auto broken = s.sources.dir.getChildFile("voice.wav");
    ASSERT_TRUE(broken.replaceWithText("not audio"));
    s.request.stems[3] = broken;
    auto result = s.create();
    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.message.contains("Stem 4")) << result.message;
    EXPECT_TRUE(result.message.contains("voice.wav")) << result.message;

    const auto mp3 = s.sources.dir.getChildFile("voice.mp3");
    ASSERT_TRUE(mp3.replaceWithText("not audio either"));
    s.request.stems[3] = mp3;
    result = s.create();
    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.message.contains(".mp3")) << result.message;
    EXPECT_TRUE(namesIn(s.library.dir).isEmpty());
}

TEST(NewA3mkv, AnExistingFileIsNeverOverwritten)
{
    Sources s;
    const auto there = s.library.dir.getChildFile("Bec - Night Drive.a3mkv");
    ASSERT_TRUE(there.replaceWithText("someone's set"));
    const auto result = s.create();
    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.message.contains("already")) << result.message;
    EXPECT_EQ(there.loadFileAsString(), "someone's set");
    EXPECT_EQ(namesIn(s.library.dir), juce::StringArray{"Bec - Night Drive.a3mkv"});
}

TEST(NewA3mkv, NoStemsNoTitleOrNoFolderIsRefusedBeforeAnythingIsRead)
{
    Sources s;
    auto request = s.request;
    request.stems[1] = juce::File();
    EXPECT_FALSE(newa3mkv::hasAllStems(request));
    EXPECT_TRUE(newa3mkv::hasAllStems(s.request));
    auto result = newa3mkv::create(request, {}, {});
    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.message.contains("Stem 2")) << result.message;

    request = s.request;
    request.data.track.title = "  ";
    result = newa3mkv::create(request, {}, {});
    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.message.containsIgnoreCase("title")) << result.message;

    request = s.request;
    request.folder = s.library.dir.getChildFile("gone");
    result = newa3mkv::create(request, {}, {});
    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.message.contains("gone")) << result.message;
    EXPECT_TRUE(namesIn(s.library.dir).isEmpty());
}

TEST(NewA3mkv, ACancelBeforeTheWriteLeavesNothing)
{
    Sources s;
    const auto result = s.create([] { return true; });
    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.cancelled);
    EXPECT_TRUE(namesIn(s.library.dir).isEmpty());
}

TEST(NewA3mkv, ACancelDuringTheWriteLeavesNothing)
{
    Sources s;
    bool cancel = false;
    const auto result = newa3mkv::create(
        s.request, [&cancel](const juce::String& line) { cancel = cancel || line.startsWith("Writing"); },
        [&cancel] { return cancel; });
    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.cancelled);
    EXPECT_TRUE(namesIn(s.library.dir).isEmpty()) << namesIn(s.library.dir).joinIntoString(", ");
}

TEST(NewA3mkv, ProgressNamesEveryStep)
{
    Sources s;
    ASSERT_TRUE(s.create().ok);
    EXPECT_TRUE(s.lines.joinIntoString("\n").contains("Stem 1")) << s.lines.joinIntoString("\n");
    EXPECT_TRUE(s.lines.joinIntoString("\n").contains("Writing")) << s.lines.joinIntoString("\n");
}

TEST(NewA3mkv, FileNamesAreLegalAndNamedAfterArtistAndTitle)
{
    using newa3mkv::fileNameFor;
    EXPECT_EQ(fileNameFor("Bec", "Night Drive"), "Bec - Night Drive.a3mkv");
    EXPECT_EQ(fileNameFor("", "Night Drive"), "Night Drive.a3mkv");
    EXPECT_EQ(fileNameFor("AC/DC", "Back: in Black?"), "AC_DC - Back_ in Black_.a3mkv");
    EXPECT_EQ(fileNameFor(" x ", "a\tb\nc"), "x - abc.a3mkv");
    EXPECT_EQ(fileNameFor("", "..hidden."), "hidden.a3mkv");
    EXPECT_EQ(fileNameFor("Bec", " "), "");
    const auto longName = fileNameFor("", juce::String::repeatedString(juce::String::fromUTF8("\xc3\xa4"), 300));
    EXPECT_LE(longName.getNumBytesAsUTF8(), 200u);
    EXPECT_TRUE(longName.endsWith(".a3mkv"));
    EXPECT_TRUE(juce::CharPointer_UTF8::isValidString(longName.toRawUTF8(), (int)longName.getNumBytesAsUTF8()));
}

TEST(NewA3mkv, DefaultsComeFromTheFileNames)
{
    EXPECT_EQ(newa3mkv::defaultLabel(juce::File("/x/Some Song - 02 - whatever.flac")), "Some Song - 02 - whatever");
    EXPECT_EQ(newa3mkv::defaultTitle(juce::File("/x/the mix.wav"), juce::File("/x/a.flac")), "the mix");
    EXPECT_EQ(newa3mkv::defaultTitle(juce::File(), juce::File("/x/a.flac")), "a");
    EXPECT_EQ(newa3mkv::defaultTitle(juce::File(), juce::File()), "");
}

TEST(NewA3mkv, TheMixTagsGiveTheFieldsAndAreKeptVerbatim)
{
    Sources s;
    const auto plain = s.tone("plain mix.flac", seconds, {});
    const auto mix = s.sources.dir.getChildFile("the mix.flac");
    if (!testaudio::tagWithFfmpeg(plain, mix, {{"title", "Tagged Title"}, {"artist", "Tagged Artist"}, {"URL", "x"}}))
        GTEST_SKIP() << "ffmpeg not available: cannot write tags to read back";

    const auto fields = newa3mkv::fieldsOfMix(mix);
    EXPECT_EQ(fields.title, "Tagged Title");
    EXPECT_EQ(fields.artist, "Tagged Artist");
    EXPECT_EQ(newa3mkv::fieldsOfMix(plain).title, "plain mix") << "without a title tag: the file's name";

    s.request.original = mix;
    const auto result = s.create();
    ASSERT_TRUE(result.ok) << result.message;
    const auto opened = a3t::openTrack(result.file);
    EXPECT_EQ(opened.data.track.title, "Night Drive") << "what the user typed wins";
    bool hasUrl = false;
    for (const auto& tag : opened.data.track.tags)
        hasUrl = hasUrl || (tag.name.equalsIgnoreCase("URL") && tag.value == "x");
    EXPECT_TRUE(hasUrl) << "the mix's tags are the set's ORIGINAL TAGS";
}
