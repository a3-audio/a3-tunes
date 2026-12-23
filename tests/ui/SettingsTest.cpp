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
    for (const auto* zone : {&loaded.settings.output.main, &loaded.settings.output.booth})
    {
        EXPECT_EQ(zone->layout, juce::File()) << "none: the default layout";
        EXPECT_TRUE(zone->sub) << "the layout's sub plays where it has one";
        EXPECT_EQ(zone->crossoverHz, 0.0f) << "the layout's own crossover";
        EXPECT_EQ(zone->weight, DecoderWeight::inPhase) << "what the shipped layouts store";
        EXPECT_EQ(zone->order, 3) << "what the layouts are designed for";
    }
    EXPECT_TRUE(loaded.settings.output.phonesEq.isEmpty()) << "no headphone curve";
    EXPECT_EQ(loaded.settings.output.phonesOrder, 3);
    EXPECT_EQ(loaded.settings.output.staticPan, StaticPan::sides);
    EXPECT_EQ(loaded.settings.audioBlock, 128) << "the block measured inside the budget with two decks";
}

// The block is one of the offered choices; anything else in the file (hand-edited, another version's)
// is the default, and the rest of the file is read as it is. A file without it (version 4 before the
// block) takes the default too.
TEST(Settings, ABlockNotOfferedIsTheDefault)
{
    tiny::TempDir temp;
    const auto file = settingsFileIn(temp.dir.getChildFile("config"));
    for (const auto* block : {"100", "1024", "\"big\"", "-64", "{}"})
    {
        const auto loaded = loadKept(file, juce::String("{\"version\": 4, \"preview\": {\"on\": false}, \"audio\": {\"block\": ")
                                               + block + "}}");
        EXPECT_TRUE(loaded.problem.isEmpty()) << loaded.problem;
        EXPECT_EQ(loaded.settings.audioBlock, 128) << block;
        EXPECT_FALSE(loaded.settings.previewOn) << "the rest is read";
    }
    EXPECT_EQ(loadKept(file, "{\"version\": 4, \"audio\": {\"block\": 512}}").settings.audioBlock, 512);
    EXPECT_EQ(loadKept(file, "{\"version\": 4}").settings.audioBlock, 128);
}

TEST(Settings, ARoundTripKeepsEveryField)
{
    tiny::TempDir temp;
    const auto file = settingsFileIn(temp.dir.getChildFile("config"));
    Settings settings;
    settings.libraryRoots = {juce::File("/music/a"), juce::File("/music/b")};
    settings.rootsImported = true;
    settings.previewOn = false;
    settings.showTooltips = false;
    settings.previewMode = PreviewMode::deck;
    settings.models = "sw4";
    settings.provider = SeparationProvider::modal;
    settings.costMode = CostModel::Mode::perGpuSecond;
    settings.usdPerGpuSecond = 0.000306;
    settings.checkedEndpoint = "https://sep.example.org";
    settings.knownSets = {{"space4", 3, true, "scnet_xl_ihf: none stated"}, {"sw4", 1, false, "bs_roformer_sw: unclear"}};
    settings.checkedCostHint = {0.25, true};
    settings.separationNoticeSeen = true;
    settings.output.main = {juce::File("/home/u/.config/a3/engine/spatial/room"), false, 95.0f};
    settings.output.booth = {juce::File("/home/u/.config/a3-tunes/layouts/Booth pair"), true, 120.0f};
    settings.output.main.weight = DecoderWeight::maxRe;
    settings.output.main.order = 2;
    settings.output.booth.weight = DecoderWeight::basic;
    settings.output.booth.order = 1;
    settings.output.phonesOrder = 2;
    settings.output.staticPan = StaticPan::mono;
    settings.output.phonesEq = "Sennheiser-HD650";
    settings.audioBlock = 256;
    settings.settingsPage = "separation.models";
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
        [](Settings& c) { c.output.main.weight = DecoderWeight::basic; },
        [](Settings& c) { c.output.main.order = 3; },
        [](Settings& c) { c.output.booth.weight = DecoderWeight::inPhase; },
        [](Settings& c) { c.output.booth.order = 2; },
        [](Settings& c) { c.output.phonesOrder = 1; },
        [](Settings& c) { c.output.staticPan = StaticPan::front; },
        [](Settings& c) { c.output.main.layout = juce::File("/usr/share/a3-engine/spatial"); },
        [](Settings& c) { c.output.main.sub = true; },
        [](Settings& c) { c.output.main.crossoverHz = 80.0f; },
        [](Settings& c) { c.output.booth.layout = juce::File(); },
        [](Settings& c) { c.output.booth.sub = false; },
        [](Settings& c) { c.output.booth.crossoverHz = 0.0f; },
        [](Settings& c) { c.output.phonesEq = {}; },
        [](Settings& c) { c.audioBlock = 512; },
        [](Settings& c) { c.settingsPage = "output.main"; },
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
        "{\"version\": 5, \"preview\": {\"on\": false}}",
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
    EXPECT_EQ((int)json["version"], settingsVersion);
    auto again = loadSettings(file).settings;
    EXPECT_TRUE(again.separationNoticeSeen);
    again.separationNoticeSeen = false;
    EXPECT_EQ(again, expected) << "nothing of version 1 lost on the way to version " << settingsVersion;
}

// A version 2 file (Tunes with the separation settings) is read whole: every field keeps its value,
// the output takes its default (phones, no layout), and the next save writes version 3, which
// reads back the same.
TEST(Settings, AVersionTwoFileIsTakenOverWithoutLosingAnything)
{
    tiny::TempDir temp;
    const auto file = settingsFileIn(temp.dir.getChildFile("config"));
    const auto loaded = loadKept(
        file, "{\"version\": 2, \"library\": {\"roots\": [\"/music/a\"], \"rootsImported\": true}, "
              "\"preview\": {\"on\": false, \"mode\": \"deck\"}, \"separation\": {\"models\": \"sw4\", "
              "\"provider\": \"modal\", \"cost\": {\"mode\": \"per-gpu-second\", \"usdPerGpuSecond\": 0.000306}, "
              "\"noticeSeen\": true, \"lastCheck\": {\"endpoint\": \"https://sep.example.org\", \"costHint\": "
              "{\"factor\": 0.25, \"measured\": true}, \"modelSets\": [{\"name\": \"sw4\", \"checkpointRuns\": 1, "
              "\"default\": true, \"licences\": \"bs_roformer_sw: unclear\"}]}}}");
    EXPECT_TRUE(loaded.writable) << loaded.problem;
    EXPECT_TRUE(loaded.problem.isEmpty()) << loaded.problem;
    Settings expected;
    expected.libraryRoots = {juce::File("/music/a")};
    expected.rootsImported = true;
    expected.previewOn = false;
    expected.previewMode = PreviewMode::deck;
    expected.models = "sw4";
    expected.provider = SeparationProvider::modal;
    expected.costMode = CostModel::Mode::perGpuSecond;
    expected.usdPerGpuSecond = 0.000306;
    expected.separationNoticeSeen = true;
    expected.checkedEndpoint = "https://sep.example.org";
    expected.checkedCostHint = {0.25, true};
    expected.knownSets = {{"sw4", 1, true, "bs_roformer_sw: unclear"}};
    EXPECT_EQ(loaded.settings, expected);
    EXPECT_EQ(loaded.settings.output, OutputSettings{});

    SettingsStore store(file);
    ASSERT_TRUE(store.update([](Settings& s) { s.output.main.sub = false; })) << store.problem();
    EXPECT_EQ((int)juce::JSON::parse(file.loadFileAsString())["version"], settingsVersion);
    auto again = loadSettings(file).settings;
    EXPECT_FALSE(again.output.main.sub);
    again.output = {};
    EXPECT_EQ(again, expected) << "nothing of version 2 lost on the way to version " << settingsVersion;
}

// A version 3 file (Tunes 15.4b: phones or speakers) is read whole: its speaker layout becomes MAIN's,
// the phones/speakers switch is gone (all three outputs play), and the next save writes version 4
// without the old keys.
TEST(Settings, AVersionThreeFileIsTakenOverWithoutLosingAnything)
{
    tiny::TempDir temp;
    const auto file = settingsFileIn(temp.dir.getChildFile("config"));
    const auto loaded = loadKept(file, "{\"version\": 3, \"preview\": {\"on\": false}, \"output\": {\"kind\": "
                                       "\"speakers\", \"layout\": \"/usr/share/a3-engine/spatial\"}}");
    EXPECT_TRUE(loaded.writable) << loaded.problem;
    EXPECT_TRUE(loaded.problem.isEmpty()) << loaded.problem;
    Settings expected;
    expected.previewOn = false;
    expected.output.main.layout = juce::File("/usr/share/a3-engine/spatial");
    EXPECT_EQ(loaded.settings, expected);

    SettingsStore store(file);
    ASSERT_TRUE(store.update([](Settings& s) { s.output.booth.sub = false; })) << store.problem();
    EXPECT_EQ((int)juce::JSON::parse(file.loadFileAsString())["version"], 4);
    auto again = loadSettings(file).settings;
    EXPECT_FALSE(again.output.booth.sub);
    again.output.booth.sub = true;
    EXPECT_EQ(again, expected) << "nothing of version 3 lost on the way to version 4";
}

// The output as it was before the OUTPUT rework (2026-12-09: kind, ports, booth, boothLayout,
// boothChannel) is read once: its layout is MAIN's, its booth layout BOOTH's; the switch, the routing
// and the Booth's channels are routing PipeWire does now. The next save writes only the new keys.
TEST(Settings, TheOldOutputIsTakenOverOnceAndItsKeysDropped)
{
    tiny::TempDir temp;
    const auto file = settingsFileIn(temp.dir.getChildFile("config"));
    const auto loaded = loadKept(file, "{\"version\": 4, \"output\": {\"kind\": \"phones\", \"layout\": \"/l/room\", "
                                       "\"ports\": [\"system:playback_1\"], \"booth\": true, \"boothLayout\": \"/l/pair\", "
                                       "\"boothChannel\": 5}}");
    EXPECT_TRUE(loaded.problem.isEmpty()) << loaded.problem;
    EXPECT_EQ(loaded.settings.output.main.layout, juce::File("/l/room"));
    EXPECT_EQ(loaded.settings.output.booth.layout, juce::File("/l/pair"));
    EXPECT_TRUE(loaded.settings.output.main.sub);
    EXPECT_EQ(loaded.settings.output.main.weight, DecoderWeight::inPhase);

    SettingsStore store(file);
    ASSERT_TRUE(store.update([](Settings& s) { s.output.main.weight = DecoderWeight::basic; })) << store.problem();
    const auto output = juce::JSON::parse(file.loadFileAsString())["output"];
    for (const auto* old : {"kind", "layout", "ports", "booth", "boothLayout", "boothChannel"})
        EXPECT_FALSE(output.hasProperty(old) && !output[old].isObject()) << old << " is dropped";
    const auto again = loadSettings(file).settings;
    EXPECT_EQ(again.output.main.layout, juce::File("/l/room"));
    EXPECT_EQ(again.output.booth.layout, juce::File("/l/pair"));
    EXPECT_EQ(again.output.main.weight, DecoderWeight::basic);
}

// A file with both (a hand edit) reads the new keys: the old ones are only a way in.
TEST(Settings, TheNewOutputKeysWinOverTheOldOnes)
{
    tiny::TempDir temp;
    const auto file = settingsFileIn(temp.dir.getChildFile("config"));
    const auto loaded = loadKept(file, "{\"version\": 4, \"output\": {\"layout\": \"/l/old\", \"boothLayout\": \"/l/oldb\", "
                                       "\"main\": {\"layout\": \"/l/new\"}, \"booth\": {\"layout\": \"/l/newb\"}}}");
    EXPECT_EQ(loaded.settings.output.main.layout, juce::File("/l/new"));
    EXPECT_EQ(loaded.settings.output.booth.layout, juce::File("/l/newb"));
}

// An output value this version cannot use falls back by itself, field by field; the rest of the file
// is read as it is.
TEST(Settings, UnknownOutputValuesFallBackFieldByField)
{
    tiny::TempDir temp;
    const auto file = settingsFileIn(temp.dir.getChildFile("config"));
    const auto loaded = loadKept(file, "{\"version\": 4, \"preview\": {\"on\": false}, \"output\": {\"weight\": \"loud\", "
                                       "\"main\": {\"layout\": \"relative/room\", \"sub\": \"yes\", \"crossover\": 500}, "
                                       "\"booth\": {\"layout\": 3, \"sub\": false, \"crossover\": 10}, "
                                       "\"phonesEq\": \"Koss-PortaPro\"}}");
    EXPECT_TRUE(loaded.writable) << loaded.problem;
    EXPECT_FALSE(loaded.settings.previewOn);
    EXPECT_EQ(loaded.settings.output.main.weight, DecoderWeight::inPhase);
    EXPECT_EQ(loaded.settings.output.main.layout, juce::File());
    EXPECT_TRUE(loaded.settings.output.main.sub);
    EXPECT_EQ(loaded.settings.output.main.crossoverHz, 0.0f) << "IEM's crossover is 20 to 300 Hz";
    EXPECT_EQ(loaded.settings.output.booth.layout, juce::File());
    EXPECT_FALSE(loaded.settings.output.booth.sub) << "a good value beside bad ones is kept";
    EXPECT_EQ(loaded.settings.output.booth.crossoverHz, 0.0f);
    EXPECT_TRUE(loaded.settings.output.phonesEq.isEmpty()) << "a curve IEM does not have is none";

    const auto good = loadKept(file, "{\"version\": 4, \"output\": {\"main\": {\"crossover\": 300}, \"booth\": {\"crossover\": 20}, "
                                     "\"phonesEq\": \"AKG-K141MK2\"}}");
    EXPECT_EQ(good.settings.output.main.crossoverHz, 300.0f);
    EXPECT_EQ(good.settings.output.booth.crossoverHz, 20.0f);
    EXPECT_EQ(good.settings.output.phonesEq, "AKG-K141MK2");
}

// Before each zone had a weight and an order of its own, MAIN and BOOTH shared one "weight" and everything was
// order 3: such a file keeps sounding as it did. The next save writes the zones' own and drops the shared one.
TEST(Settings, AFileWithTheSharedWeightKeepsItForBothZonesAtOrderThree)
{
    tiny::TempDir temp;
    const auto file = settingsFileIn(temp.dir.getChildFile("config"));
    for (const auto& [word, weight] : {std::pair{"basic", DecoderWeight::basic}, {"maxrE", DecoderWeight::maxRe},
                                        {"inPhase", DecoderWeight::inPhase}})
    {
        const auto loaded = loadKept(file, juce::String("{\"version\": 4, \"output\": {\"weight\": \"") + word
                                               + "\", \"main\": {\"crossover\": 90}, \"phonesOn\": true}}");
        EXPECT_EQ(loaded.settings.output.main.weight, weight) << word;
        EXPECT_EQ(loaded.settings.output.booth.weight, weight) << word << ", with no \"booth\" in the file";
        EXPECT_EQ(loaded.settings.output.main.order, 3);
        EXPECT_EQ(loaded.settings.output.booth.order, 3);
        EXPECT_EQ(loaded.settings.output.phonesOrder, 3);
        EXPECT_FLOAT_EQ(loaded.settings.output.main.crossoverHz, 90.0f);
    }

    loadKept(file, "{\"version\": 4, \"output\": {\"weight\": \"maxrE\", \"main\": {}, \"booth\": {}}}");
    SettingsStore store(file);
    ASSERT_TRUE(store.update([](Settings& s) { s.output.booth.order = 1; })) << store.problem();
    EXPECT_FALSE(juce::JSON::parse(file.loadFileAsString())["output"].hasProperty("weight"));
    const auto again = loadSettings(file).settings;
    EXPECT_EQ(again.output.main.weight, DecoderWeight::maxRe);
    EXPECT_EQ(again.output.booth.weight, DecoderWeight::maxRe);
    EXPECT_EQ(again.output.booth.order, 1);
    EXPECT_EQ(again.output.main.order, 3);
}

TEST(Settings, TheStaticPanIsReadByItsWordAndIsSidesOtherwise)
{
    tiny::TempDir temp;
    const auto file = settingsFileIn(temp.dir.getChildFile("config"));
    const auto read = [&](const juce::String& entry) {
        return loadKept(file, "{\"version\": 4, \"output\": {" + entry + "\"phonesOn\": false}}").settings.output;
    };
    EXPECT_EQ(read("\"staticPan\": \"mono\", ").staticPan, StaticPan::mono);
    EXPECT_EQ(read("\"staticPan\": \"front\", ").staticPan, StaticPan::front);
    EXPECT_EQ(read("\"staticPan\": \"sides\", ").staticPan, StaticPan::sides);
    for (const auto* other : {"", "\"staticPan\": \"cross\", ", "\"staticPan\": 1, "})
    {
        EXPECT_EQ(read(other).staticPan, StaticPan::sides) << other;
        EXPECT_FALSE(read(other).phonesOn) << "the rest is read";
    }
}

// A zone's own weight wins over the shared one; an order that is not 1, 2 or 3 is 3, by itself.
TEST(Settings, AZonesOwnWeightWinsAndAnUnknownOrderIsThree)
{
    tiny::TempDir temp;
    const auto file = settingsFileIn(temp.dir.getChildFile("config"));
    const auto loaded = loadKept(file, "{\"version\": 4, \"output\": {\"weight\": \"maxrE\", \"main\": {\"weight\": \"basic\", "
                                       "\"order\": 2}, \"booth\": {\"weight\": \"loud\", \"order\": 1}, \"phonesOrder\": 2}}");
    EXPECT_EQ(loaded.settings.output.main.weight, DecoderWeight::basic);
    EXPECT_EQ(loaded.settings.output.main.order, 2);
    EXPECT_EQ(loaded.settings.output.booth.weight, DecoderWeight::maxRe) << "an unknown word: the shared one";
    EXPECT_EQ(loaded.settings.output.booth.order, 1);
    EXPECT_EQ(loaded.settings.output.phonesOrder, 2);
    for (const auto* order : {"0", "4", "-1", "2.5", "\"2\"", "true", "{}"})
    {
        const auto bad = loadKept(file, juce::String("{\"version\": 4, \"output\": {\"main\": {\"order\": ") + order
                                            + ", \"sub\": false}, \"phonesOrder\": " + order + "}}");
        EXPECT_EQ(bad.settings.output.main.order, 3) << order;
        EXPECT_EQ(bad.settings.output.phonesOrder, 3) << order;
        EXPECT_FALSE(bad.settings.output.main.sub) << "the rest is read";
    }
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

// The phones' MIX (the header's pot): MASTER (1) without a file or the field, kept through a save, and
// anything that is not a number from 0 to 1 is MASTER while the rest is read.
TEST(Settings, ThePhonesMixIsMasterAtFirstKeptWhenSavedAndFallsBackToMaster)
{
    tiny::TempDir temp;
    const auto file = settingsFileIn(temp.dir.getChildFile("config"));
    EXPECT_EQ(loadSettings(file).settings.phonesMix, 1.0f);
    EXPECT_EQ(loadKept(file, "{\"version\": 4}").settings.phonesMix, 1.0f);
    for (const auto mix : {0.0f, 0.35f, 1.0f})
    {
        Settings settings;
        settings.phonesMix = mix;
        juce::String problem;
        ASSERT_TRUE(saveSettings(file, settings, problem)) << problem;
        EXPECT_EQ(loadSettings(file).settings, settings) << mix;
        EXPECT_FLOAT_EQ(loadSettings(file).settings.phonesMix, mix);
    }
    auto changed = Settings{};
    changed.phonesMix = 0.5f;
    EXPECT_NE(changed, Settings{}) << "MIX takes part in ==";
    for (const auto* value : {"\"half\"", "-0.1", "1.5", "{}"})
    {
        const auto loaded = loadKept(file, juce::String("{\"version\": 4, \"preview\": {\"on\": false}, \"phones\": {\"mix\": ")
                                               + value + "}}");
        EXPECT_TRUE(loaded.problem.isEmpty()) << loaded.problem;
        EXPECT_EQ(loaded.settings.phonesMix, 1.0f) << value;
        EXPECT_FALSE(loaded.settings.previewOn) << "the rest is read";
    }
    EXPECT_FLOAT_EQ(loadKept(file, "{\"version\": 4, \"phones\": {\"mix\": 0.25}}").settings.phonesMix, 0.25f);
}

// The tempo row's range and KEY ("tempo": {"range", "keyLock"}): ±8 and KEY on without a file or the
// fields (decided 2026-12-09), kept through a save; a range that is not 8, 16 or 50, or a KEY that is not
// true or false, is the default while the rest is read.
TEST(Settings, TheTempoRangeAndKeyAreEightAndOnAtFirstKeptWhenSavedAndFallBack)
{
    tiny::TempDir temp;
    const auto file = settingsFileIn(temp.dir.getChildFile("config"));
    EXPECT_EQ(loadSettings(file).settings.tempoRange, tempo::Range::narrow);
    EXPECT_TRUE(loadSettings(file).settings.keyLock);
    EXPECT_EQ(loadKept(file, "{\"version\": 4}").settings.tempoRange, tempo::Range::narrow);
    EXPECT_TRUE(loadKept(file, "{\"version\": 4}").settings.keyLock);
    for (const auto range : {tempo::Range::middle, tempo::Range::wide, tempo::Range::narrow})
        for (const auto keyLock : {false, true})
        {
            Settings settings;
            settings.tempoRange = range;
            settings.keyLock = keyLock;
            juce::String problem;
            ASSERT_TRUE(saveSettings(file, settings, problem)) << problem;
            EXPECT_EQ(loadSettings(file).settings, settings) << tempo::percent(range) << " " << keyLock;
            EXPECT_EQ(loadSettings(file).settings.tempoRange, range);
            EXPECT_EQ(loadSettings(file).settings.keyLock, keyLock);
        }
    EXPECT_TRUE(juce::JSON::parse(file.loadFileAsString())["tempo"].hasProperty("range")) << "saved as tempo.range";
    EXPECT_TRUE(juce::JSON::parse(file.loadFileAsString())["tempo"].hasProperty("keyLock")) << "saved as tempo.keyLock";
    auto changed = Settings{};
    changed.tempoRange = tempo::Range::wide;
    EXPECT_NE(changed, Settings{}) << "the range takes part in ==";
    changed = Settings{};
    changed.keyLock = false;
    EXPECT_NE(changed, Settings{}) << "KEY takes part in ==";
    for (const auto* value : {"{\"range\": 10, \"keyLock\": \"no\"}", "{\"range\": \"8\", \"keyLock\": 0}", "3"})
    {
        const auto loaded = loadKept(file, juce::String("{\"version\": 4, \"preview\": {\"on\": false}, \"tempo\": ")
                                               + value + "}");
        EXPECT_TRUE(loaded.problem.isEmpty()) << loaded.problem;
        EXPECT_EQ(loaded.settings.tempoRange, tempo::Range::narrow) << value;
        EXPECT_TRUE(loaded.settings.keyLock) << value;
        EXPECT_FALSE(loaded.settings.previewOn) << "the rest is read";
    }
    const auto read = loadKept(file, "{\"version\": 4, \"tempo\": {\"range\": 50, \"keyLock\": false}}").settings;
    EXPECT_EQ(read.tempoRange, tempo::Range::wide);
    EXPECT_FALSE(read.keyLock);
}

// The PLAY page's layout (DECKS | SPLIT | BROWSE): DECKS without a file or without the field (an older
// file of version 4), each kept through a save, and anything else in the file DECKS while the rest is read.
TEST(Settings, ThePlayLayoutIsDecksAtFirstKeptWhenSavedAndFallsBackToDecks)
{
    tiny::TempDir temp;
    const auto file = settingsFileIn(temp.dir.getChildFile("config"));
    EXPECT_EQ(loadSettings(file).settings.playLayout, PlayLayout::decks);
    EXPECT_EQ(loadKept(file, "{\"version\": 4}").settings.playLayout, PlayLayout::decks);
    for (const auto layout : {PlayLayout::split, PlayLayout::browse, PlayLayout::decks})
    {
        Settings settings;
        settings.playLayout = layout;
        juce::String problem;
        ASSERT_TRUE(saveSettings(file, settings, problem)) << problem;
        EXPECT_EQ(loadSettings(file).settings, settings) << playlayout::word(layout);
        EXPECT_EQ(loadSettings(file).settings.playLayout, layout);
    }
    auto changed = Settings{};
    changed.playLayout = PlayLayout::browse;
    EXPECT_NE(changed, Settings{}) << "the layout takes part in ==";
    for (const auto* value : {"\"sideways\"", "3", "{}", "\"SPLIT\""})
    {
        const auto loaded = loadKept(file, juce::String("{\"version\": 4, \"preview\": {\"on\": false}, \"play\": {\"layout\": ")
                                               + value + "}}");
        EXPECT_TRUE(loaded.problem.isEmpty()) << loaded.problem;
        EXPECT_EQ(loaded.settings.playLayout, PlayLayout::decks) << value;
        EXPECT_FALSE(loaded.settings.previewOn) << "the rest is read";
    }
    EXPECT_EQ(loadKept(file, "{\"version\": 4, \"play\": {\"layout\": \"split\"}}").settings.playLayout, PlayLayout::split);
}

// MAIN, BOOTH and PHONES each have an on switch; on is what a file without it means, and off survives a save.
TEST(Settings, TheOutputsSwitchesAreSavedAndOnWithoutThem)
{
    tiny::TempDir temp;
    const auto file = temp.dir.getChildFile("settings.json");
    EXPECT_TRUE(loadSettings(file).settings.output.main.on);
    EXPECT_TRUE(loadSettings(file).settings.output.phonesOn);
    SettingsStore store(file);
    ASSERT_TRUE(store.update([](Settings& s) {
        s.output.booth.on = false;
        s.output.phonesOn = false;
    })) << store.problem();
    const auto again = loadSettings(file).settings.output;
    EXPECT_TRUE(again.main.on);
    EXPECT_FALSE(again.booth.on);
    EXPECT_FALSE(again.phonesOn);
    EXPECT_NE(again, OutputSettings{});
}

// The library list's columns and its tree's open nodes (2026-12-20): kept in "library", as words and keys; the
// default (empty) before the DJ chose; a value that is no list of strings is left out, a list past the cap cut.
TEST(Settings, TheLibrarysColumnsAndOpenNodesAreKept)
{
    tiny::TempDir temp;
    const auto file = settingsFileIn(temp.dir.getChildFile("config"));
    SettingsStore store(file);
    EXPECT_TRUE(store.get().libraryColumns.isEmpty());
    EXPECT_TRUE(store.get().libraryOpen.isEmpty());
    ASSERT_TRUE(store.update([](Settings& s) {
        s.libraryColumns = juce::StringArray{"title", "bpm", "key"};
        s.libraryOpen = juce::StringArray{"folder:/music", "tags:Genre"};
    })) << store.problem();
    const auto again = loadSettings(file).settings;
    EXPECT_EQ(again.libraryColumns, (juce::StringArray{"title", "bpm", "key"}));
    EXPECT_EQ(again.libraryOpen, (juce::StringArray{"folder:/music", "tags:Genre"}));
    EXPECT_EQ(again.libraryRoots, store.get().libraryRoots);

    const auto odd = loadKept(file, "{\"version\": 4, \"library\": {\"columns\": \"title\", \"open\": [3, \"tags:Genre\"]}}");
    EXPECT_TRUE(odd.writable) << odd.problem;
    EXPECT_TRUE(odd.settings.libraryColumns.isEmpty());
    EXPECT_EQ(odd.settings.libraryOpen, juce::StringArray{"tags:Genre"});
}

TEST(Settings, TheOpenNodesAreCappedSoTheFileStaysSmall)
{
    Settings settings;
    juce::StringArray many;
    for (int i = 0; i < 500; ++i)
        many.add("folder:/music/" + juce::String(i));
    many.add("folder:/" + juce::String::repeatedString("x", 2000));
    setLibraryOpen(settings, many);
    EXPECT_EQ(settings.libraryOpen.size(), maxLibraryOpenNodes);
    for (const auto& key : settings.libraryOpen)
        EXPECT_LE(key.length(), maxLibraryOpenKeyLength);
}

// The Settings window's page (2026-12-20): kept in "settingsWindow" as the page's word, none at first; a value that
// is no string, or longer than any word, is none (the window then opens on its first page).
TEST(Settings, TheSettingsWindowsPageIsKept)
{
    tiny::TempDir temp;
    const auto file = settingsFileIn(temp.dir.getChildFile("config"));
    SettingsStore store(file);
    EXPECT_TRUE(store.get().settingsPage.isEmpty());
    ASSERT_TRUE(store.update([](Settings& s) { s.settingsPage = "output.booth"; })) << store.problem();
    EXPECT_EQ(loadSettings(file).settings.settingsPage, "output.booth");

    const auto number = loadKept(file, "{\"version\": 4, \"settingsWindow\": {\"page\": 3}}");
    EXPECT_TRUE(number.writable) << number.problem;
    EXPECT_TRUE(number.settings.settingsPage.isEmpty());
    const auto longer = loadKept(file, "{\"version\": 4, \"settingsWindow\": {\"page\": \""
                                           + juce::String::repeatedString("x", maxSettingsPageLength + 1) + "\"}}");
    EXPECT_TRUE(longer.settings.settingsPage.isEmpty());
}

// Hover tips ("interface": {"tooltips"}): on without a file or without the key (a file from before the
// switch); a stored false is kept; anything but a bool is the default.
TEST(Settings, TheTooltipsAreOnUnlessSwitchedOff)
{
    tiny::TempDir temp;
    const auto file = settingsFileIn(temp.dir.getChildFile("config"));
    EXPECT_TRUE(Settings{}.showTooltips);
    EXPECT_TRUE(loadSettings(file).settings.showTooltips);
    EXPECT_TRUE(loadKept(file, "{\"version\": 4, \"preview\": {\"on\": false}}").settings.showTooltips) << "an old file";
    for (const auto* value : {"\"no\"", "0", "{}"})
        EXPECT_TRUE(loadKept(file, juce::String("{\"version\": 4, \"interface\": {\"tooltips\": ") + value + "}}")
                        .settings.showTooltips) << value;
    for (const auto on : {false, true})
    {
        Settings settings;
        settings.showTooltips = on;
        juce::String problem;
        ASSERT_TRUE(saveSettings(file, settings, problem)) << problem;
        EXPECT_EQ(loadSettings(file).settings.showTooltips, on);
        EXPECT_EQ(loadSettings(file).settings, settings);
    }
    SettingsStore store(file);
    EXPECT_TRUE(store.update([](Settings& s) { s.showTooltips = false; }));
    EXPECT_FALSE(loadSettings(file).settings.showTooltips);
}

TEST(Settings, LoadLockDefaultsOnAndRoundTrips)
{
    tiny::TempDir temp;
    const auto file = settingsFileIn(temp.dir.getChildFile("config"));
    EXPECT_TRUE(loadSettings(file).settings.loadLock);
    EXPECT_TRUE(loadKept(file, "{\"version\": 4}").settings.loadLock) << "a file from before it";
    EXPECT_TRUE(loadKept(file, "{\"version\": 4, \"play\": {\"loadLock\": \"no\"}}").settings.loadLock);
    EXPECT_FALSE(loadKept(file, "{\"version\": 4, \"play\": {\"loadLock\": false}}").settings.loadLock);
    Settings settings;
    settings.loadLock = false;
    EXPECT_NE(settings, Settings{});
    juce::String problem;
    ASSERT_TRUE(saveSettings(file, settings, problem)) << problem;
    EXPECT_EQ(loadSettings(file).settings, settings);
}

TEST(Settings, TheBendIsFourPercentAndKeepsOnlyItsSizes)
{
    tiny::TempDir temp;
    const auto file = settingsFileIn(temp.dir.getChildFile("config"));
    EXPECT_EQ(loadKept(file, "{\"version\": 4}").settings.bendPercent, 4) << "a file from before it";
    for (const auto* odd : {"3", "0", "-4", "4.5", "\"8\""})
        EXPECT_EQ(loadKept(file, juce::String("{\"version\": 4, \"play\": {\"bendPercent\": ") + odd + "}}").settings.bendPercent, 4)
            << odd;
    EXPECT_EQ(loadKept(file, "{\"version\": 4, \"play\": {\"bendPercent\": 2}}").settings.bendPercent, 2);
    Settings settings;
    settings.bendPercent = 8;
    EXPECT_NE(settings, Settings{});
    juce::String problem;
    ASSERT_TRUE(saveSettings(file, settings, problem)) << problem;
    EXPECT_EQ(loadSettings(file).settings, settings);
    EXPECT_EQ(loadSettings(file).settings.bendPercent, 8);
}

TEST(Settings, TheBeatJumpIs16BeatsAndKeepsOnlyItsSizes)
{
    tiny::TempDir temp;
    const auto file = settingsFileIn(temp.dir.getChildFile("config"));
    EXPECT_EQ(loadKept(file, "{\"version\": 4}").settings.jumpBeats, 16) << "a file from before it";
    for (const auto* odd : {"3", "0", "-4", "64", "4.5", "\"8\""})
        EXPECT_EQ(loadKept(file, juce::String("{\"version\": 4, \"play\": {\"jumpBeats\": ") + odd + "}}").settings.jumpBeats, 16)
            << odd;
    Settings settings;
    settings.jumpBeats = 4;
    EXPECT_NE(settings, Settings{});
    juce::String problem;
    ASSERT_TRUE(saveSettings(file, settings, problem)) << problem;
    EXPECT_EQ(loadSettings(file).settings, settings);
    EXPECT_EQ(loadSettings(file).settings.jumpBeats, 4);
}

TEST(Settings, TheBeatLoopIs4BeatsAndKeepsOnlyItsSizes)
{
    tiny::TempDir temp;
    const auto file = settingsFileIn(temp.dir.getChildFile("config"));
    EXPECT_EQ(loadKept(file, "{\"version\": 4}").settings.loopBeats, 4) << "a file from before it";
    for (const auto* odd : {"3", "0", "-4", "32", "4.5", "\"8\""})
        EXPECT_EQ(loadKept(file, juce::String("{\"version\": 4, \"play\": {\"loopBeats\": ") + odd + "}}").settings.loopBeats, 4)
            << odd;
    Settings settings;
    settings.loopBeats = 16;
    EXPECT_NE(settings, Settings{});
    juce::String problem;
    ASSERT_TRUE(saveSettings(file, settings, problem)) << problem;
    EXPECT_EQ(loadSettings(file).settings, settings);
    EXPECT_EQ(loadSettings(file).settings.loopBeats, 16);
}

TEST(Settings, EndWarningDefaultsAre30And10AndTheTimeModeIsRemain)
{
    tiny::TempDir temp;
    const auto file = settingsFileIn(temp.dir.getChildFile("config"));
    EXPECT_EQ(Settings{}.endLimits, (decktime::Limits{30, 10}));
    EXPECT_EQ(Settings{}.timeMode, decktime::Mode::remain);
    const auto kept = loadKept(file, "{\"version\": 4, \"play\": {\"timeMode\": \"sideways\", \"endWarningSeconds\": -3, "
                                     "\"endBlinkSeconds\": \"soon\"}}").settings;
    EXPECT_EQ(kept, Settings{}) << "what cannot be meant is the default";
    EXPECT_EQ(loadKept(file, "{\"version\": 4, \"play\": {\"endWarningSeconds\": 9999}}").settings.endLimits.warningSeconds, 30);
    Settings settings;
    settings.timeMode = decktime::Mode::elapsed;
    settings.endLimits = {45, 0};
    EXPECT_NE(settings, Settings{});
    juce::String problem;
    ASSERT_TRUE(saveSettings(file, settings, problem)) << problem;
    EXPECT_EQ(loadSettings(file).settings, settings);
}
