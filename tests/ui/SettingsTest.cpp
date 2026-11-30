// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/Settings.h"
#include "TinyA3mkv.h"

#include <gtest/gtest.h>

#include <sys/stat.h>

namespace
{
int modeOf(const juce::File& file)
{
    struct stat st {};
    return ::stat(file.getFullPathName().toRawUTF8(), &st) == 0 ? (int)(st.st_mode & 0777) : -1;
}

juce::MemoryBlock bytesOf(const juce::File& file)
{
    juce::MemoryBlock bytes;
    file.loadFileAsData(bytes);
    return bytes;
}

// What loadSettings says of a file holding `text`, and that the file is kept as it was.
LoadedSettings loadKept(const juce::File& file, const juce::String& text)
{
    file.getParentDirectory().createDirectory();
    file.replaceWithText(text);
    const auto before = bytesOf(file);
    auto loaded = loadSettings(file);
    EXPECT_EQ(bytesOf(file), before);
    return loaded;
}
} // namespace

TEST(Settings, AMissingFileIsTheDefaults)
{
    tiny::TempDir temp;
    const auto loaded = loadSettings(settingsFileIn(temp.dir.getChildFile("config")));
    EXPECT_TRUE(loaded.writable);
    EXPECT_TRUE(loaded.problem.isEmpty()) << loaded.problem;
    EXPECT_EQ(loaded.settings, Settings{});
    EXPECT_TRUE(loaded.settings.previewOn);
    EXPECT_EQ(loaded.settings.previewMode, PreviewMode::full);
    EXPECT_EQ(loaded.settings.models, "space4");
    EXPECT_TRUE(loaded.settings.libraryRoots.isEmpty());
    EXPECT_FALSE(loaded.settings.rootsImported);
}

TEST(Settings, ARoundTripKeepsEveryField)
{
    tiny::TempDir temp;
    const auto file = settingsFileIn(temp.dir.getChildFile("config"));
    Settings settings;
    settings.libraryRoots = {juce::File("/music/a"), juce::File("/music/b")};
    settings.rootsImported = true;
    settings.previewOn = false;
    settings.previewMode = PreviewMode::deck;
    settings.models = "sw4";
    juce::String problem;
    ASSERT_TRUE(saveSettings(file, settings, problem)) << problem;
    const auto loaded = loadSettings(file);
    EXPECT_TRUE(loaded.writable);
    EXPECT_EQ(loaded.settings, settings);
    EXPECT_EQ((int)juce::JSON::parse(file.loadFileAsString())["version"], settingsVersion);
}

TEST(Settings, TheFileIsOwnerOnlyAndWrittenWhole)
{
    tiny::TempDir temp;
    const auto folder = temp.dir.getChildFile("config/a3-tunes");
    const auto file = settingsFileIn(folder);
    juce::String problem;
    ASSERT_TRUE(saveSettings(file, {}, problem)) << problem;
    ASSERT_TRUE(saveSettings(file, {}, problem)) << problem;
    EXPECT_EQ(modeOf(folder), 0700) << "the folder holds the token too";
    EXPECT_EQ(modeOf(file), 0600);
    EXPECT_EQ(folder.findChildFiles(juce::File::findFilesAndDirectories, false, "*", juce::File::FollowSymlinks::no).size(), 1)
        << "no temporary left beside it";
}

TEST(Settings, ACorruptFileIsKeptAndTheRunUsesTheDefaults)
{
    tiny::TempDir temp;
    const auto file = settingsFileIn(temp.dir.getChildFile("config"));
    const juce::String cases[] = {
        "{not json",
        "[1, 2]",
        "{\"library\": {}}",
        "{\"version\": 2, \"preview\": {\"on\": false}}",
        "{\"version\": 1, \"library\": {\"roots\": \"/music\"}}",
    };
    for (const auto& text : cases)
    {
        const auto loaded = loadKept(file, text);
        EXPECT_FALSE(loaded.writable) << text;
        EXPECT_EQ(loaded.settings, Settings{}) << text;
        EXPECT_TRUE(loaded.problem.contains(file.getFullPathName())) << loaded.problem;
        EXPECT_TRUE(loaded.problem.contains("default")) << loaded.problem;
    }
    const auto large = loadKept(file, "{\"version\": 1, \"pad\": \"" + juce::String::repeatedString("x", 70000) + "\"}");
    EXPECT_FALSE(large.writable);
}

TEST(Settings, UnknownValuesFallBackFieldByField)
{
    tiny::TempDir temp;
    const auto file = settingsFileIn(temp.dir.getChildFile("config"));
    const auto loaded = loadKept(file, "{\"version\": 1, \"library\": {\"roots\": [\"relative/path\", 3, \"/ok\"]}, "
                                       "\"preview\": {\"mode\": \"sideways\"}, \"separation\": {\"models\": \"a b\"}}");
    EXPECT_TRUE(loaded.writable) << loaded.problem;
    EXPECT_EQ(loaded.settings.libraryRoots, juce::Array<juce::File>{juce::File("/ok")});
    EXPECT_EQ(loaded.settings.previewMode, PreviewMode::full);
    EXPECT_EQ(loaded.settings.models, "space4");
}

TEST(Settings, TheIndexRootsAreImportedOnce)
{
    Settings settings;
    const juce::Array<juce::File> indexRoots{juce::File("/music/a"), juce::File("/music/b")};
    EXPECT_TRUE(importRootsOnce(settings, indexRoots));
    EXPECT_EQ(settings.libraryRoots, indexRoots);
    EXPECT_TRUE(settings.rootsImported);

    removeLibraryRoot(settings, juce::File("/music/a"));
    EXPECT_FALSE(importRootsOnce(settings, indexRoots)) << "a removed folder never comes back from the index";
    EXPECT_EQ(settings.libraryRoots, juce::Array<juce::File>{juce::File("/music/b")});
}

TEST(Settings, LibraryRootsAreAbsoluteAndListedOnce)
{
    Settings settings;
    EXPECT_TRUE(addLibraryRoot(settings, juce::File("/music")));
    EXPECT_FALSE(addLibraryRoot(settings, juce::File("/music")));
    EXPECT_FALSE(addLibraryRoot(settings, juce::File()));
    EXPECT_TRUE(removeLibraryRoot(settings, juce::File("/music")));
    EXPECT_FALSE(removeLibraryRoot(settings, juce::File("/music")));
    EXPECT_TRUE(settings.libraryRoots.isEmpty());
}

TEST(Settings, TheStoreSavesEveryChangeAndNeverOverACorruptFile)
{
    tiny::TempDir temp;
    const auto file = settingsFileIn(settingsFolderIn(temp.dir));
    EXPECT_EQ(file, temp.dir.getChildFile(".config/a3-tunes/settings.json"));
    {
        SettingsStore store(file);
        EXPECT_TRUE(store.writable());
        EXPECT_TRUE(store.update([](Settings& s) { s.previewOn = false; }));
        EXPECT_FALSE(store.update([](Settings& s) { s.previewOn = false; })) << "nothing changed";
    }
    EXPECT_FALSE(loadSettings(file).settings.previewOn);

    file.replaceWithText("{broken");
    SettingsStore store(file);
    EXPECT_FALSE(store.writable());
    EXPECT_TRUE(store.problem().contains("default")) << store.problem();
    EXPECT_FALSE(store.update([](Settings& s) { s.models = "sw4"; }));
    EXPECT_EQ(store.get().models, "sw4") << "kept for this run";
    EXPECT_EQ(file.loadFileAsString(), "{broken");

    SettingsStore memory;
    EXPECT_FALSE(memory.update([](Settings& s) { s.models = "sw4"; })) << "in memory only";
    EXPECT_EQ(memory.get().models, "sw4");
    EXPECT_TRUE(settingsFolderIn({}) == juce::File());
}
