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
    settings.provider = SeparationProvider::modal;
    settings.costMode = CostModel::Mode::perGpuSecond;
    settings.usdPerGpuSecond = 0.000306;
    settings.checkedEndpoint = "https://sep.example.org";
    settings.knownSets = {{"space4", 3, true, "scnet_xl_ihf: none stated"}, {"sw4", 1, false, "bs_roformer_sw: unclear"}};
    settings.checkedCostHint = {0.25, true};
    settings.separationNoticeSeen = true;
    juce::String problem;
    ASSERT_TRUE(saveSettings(file, settings, problem)) << problem;
    const auto loaded = loadSettings(file);
    EXPECT_TRUE(loaded.writable);
    EXPECT_EQ(loaded.settings, settings);
    const std::vector<std::function<void(Settings&)>> changes{
        [](Settings& c) { c.provider = SeparationProvider::gpuHost; },
        [](Settings& c) { c.costMode = CostModel::Mode::none; },
        [](Settings& c) { c.usdPerGpuSecond = 0.001; },
        [](Settings& c) { c.checkedEndpoint = "https://other.example.org"; },
        [](Settings& c) { c.knownSets.pop_back(); },
        [](Settings& c) { c.knownSets[0].licences = "other"; },
        [](Settings& c) { c.checkedCostHint.measured = false; },
        [](Settings& c) { c.separationNoticeSeen = false; },
    };
    for (size_t i = 0; i < changes.size(); ++i)
    {
        auto changed = settings;
        changes[i](changed);
        EXPECT_NE(changed, settings) << "change " << i << " takes part in ==";
    }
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
        "{\"version\": 3, \"preview\": {\"on\": false}}",
        "{\"version\": 0, \"preview\": {\"on\": false}}",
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

// A settings file of the first version (Tunes 03.3) is read whole: every field it has keeps its
// value, the separation fields get their defaults, and the next save writes version 2.
TEST(Settings, AVersionOneFileIsTakenOverWithoutLosingAnything)
{
    tiny::TempDir temp;
    const auto file = settingsFileIn(temp.dir.getChildFile("config"));
    const auto loaded = loadKept(file, "{\"version\": 1, \"library\": {\"roots\": [\"/music/a\", \"/music/b\"], "
                                       "\"rootsImported\": true}, \"preview\": {\"on\": false, \"mode\": \"deck\"}, "
                                       "\"separation\": {\"models\": \"sw4\"}}");
    EXPECT_TRUE(loaded.writable) << loaded.problem;
    EXPECT_TRUE(loaded.problem.isEmpty()) << loaded.problem;
    Settings expected;
    expected.libraryRoots = {juce::File("/music/a"), juce::File("/music/b")};
    expected.rootsImported = true;
    expected.previewOn = false;
    expected.previewMode = PreviewMode::deck;
    expected.models = "sw4";
    EXPECT_EQ(loaded.settings, expected);
    EXPECT_EQ(loaded.settings.provider, SeparationProvider::ownServer);
    EXPECT_EQ(loaded.settings.costMode, CostModel::Mode::none);
    EXPECT_FALSE(loaded.settings.separationNoticeSeen) << "a user of version 1 has not seen the notice";

    SettingsStore store(file);
    ASSERT_TRUE(store.update([](Settings& s) { s.separationNoticeSeen = true; })) << store.problem();
    const auto json = juce::JSON::parse(file.loadFileAsString());
    EXPECT_EQ((int)json["version"], 2);
    auto again = loadSettings(file).settings;
    EXPECT_TRUE(again.separationNoticeSeen);
    again.separationNoticeSeen = false;
    EXPECT_EQ(again, expected) << "nothing of version 1 lost on the way to version 2";
}

TEST(Settings, TheNoticeFlagPersistsAndNeverResetsItself)
{
    tiny::TempDir temp;
    const auto file = settingsFileIn(temp.dir.getChildFile("config"));
    {
        SettingsStore store(file);
        EXPECT_FALSE(store.get().separationNoticeSeen);
        EXPECT_TRUE(store.update([](Settings& s) { s.separationNoticeSeen = true; }));
    }
    {
        SettingsStore store(file);
        EXPECT_TRUE(store.get().separationNoticeSeen);
        EXPECT_TRUE(store.update([](Settings& s) { s.models = "sw4"; }));
    }
    EXPECT_TRUE(loadSettings(file).settings.separationNoticeSeen) << "another change keeps the flag";
}

TEST(Settings, UnknownSeparationValuesFallBackFieldByField)
{
    tiny::TempDir temp;
    const auto file = settingsFileIn(temp.dir.getChildFile("config"));
    const auto loaded = loadKept(
        file, "{\"version\": 2, \"separation\": {\"provider\": \"sideways\", \"cost\": {\"mode\": \"free\", "
              "\"usdPerGpuSecond\": -3}, \"noticeSeen\": \"yes\", \"lastCheck\": {\"endpoint\": \"https://s.example.org\", "
              "\"costHint\": {\"factor\": -1}, \"modelSets\": [{\"name\": \"a b\", \"checkpointRuns\": 3}, "
              "{\"name\": \"space4\", \"checkpointRuns\": 0}, {\"name\": \"sw4\", \"checkpointRuns\": 1}, 7]}}}");
    EXPECT_TRUE(loaded.writable) << loaded.problem;
    const auto& s = loaded.settings;
    EXPECT_EQ(s.provider, SeparationProvider::ownServer);
    EXPECT_EQ(s.costMode, CostModel::Mode::none);
    EXPECT_EQ(s.usdPerGpuSecond, 0.0);
    EXPECT_FALSE(s.separationNoticeSeen) << "only a JSON true counts as acknowledged";
    EXPECT_EQ(s.checkedEndpoint, "https://s.example.org");
    EXPECT_EQ(s.checkedCostHint.gpuSecondsPerAudioSecondPerRun, 0.0);
    ASSERT_EQ(s.knownSets.size(), 1u) << "only the well-formed set is kept";
    EXPECT_EQ(s.knownSets[0].name, "sw4");
}

TEST(Settings, NoSecretIsEverWrittenToTheFile)
{
    tiny::TempDir temp;
    const auto file = settingsFileIn(temp.dir.getChildFile("config"));
    Settings settings;
    settings.checkedEndpoint = "https://sep.example.org";
    settings.knownSets = {{"space4", 3, true, "x"}};
    juce::String problem;
    ASSERT_TRUE(saveSettings(file, settings, problem)) << problem;
    const auto text = file.loadFileAsString();
    for (const auto* word : {"token", "secret", "Bearer", "password"})
        EXPECT_FALSE(text.containsIgnoreCase(word)) << word << " in " << text;
}
