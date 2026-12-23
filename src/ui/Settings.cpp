// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "Settings.h"

#include "HeadphoneEq.h"

#include <OwnerOnlyFile.h>

#include <cmath>

namespace
{
juce::String modeWord(PreviewMode mode)
{
    return mode == PreviewMode::deck ? "deck" : "full";
}

std::optional<PreviewMode> modeOfWord(const juce::String& word)
{
    if (word == "full")
        return PreviewMode::full;
    if (word == "deck")
        return PreviewMode::deck;
    return std::nullopt;
}

const juce::String setNameCharacters = "abcdefghijklmnopqrstuvwxyz0123456789_-";
constexpr int longestSetName = 64;
constexpr int longestLicences = 4000;
constexpr int mostCheckpointRuns = 64;
constexpr double highestUsdPerGpuSecond = 1.0;
constexpr double highestCostFactor = 100.0;

bool isSetName(const juce::String& name)
{
    return name.isNotEmpty() && name.length() <= longestSetName && name.containsOnly(setNameCharacters);
}

juce::String providerWord(SeparationProvider provider)
{
    switch (provider)
    {
        case SeparationProvider::modal: return "modal";
        case SeparationProvider::gpuHost: return "gpu-host";
        case SeparationProvider::ownServer: break;
    }
    return "own-server";
}

std::optional<SeparationProvider> providerOfWord(const juce::String& word)
{
    for (auto provider : {SeparationProvider::ownServer, SeparationProvider::modal, SeparationProvider::gpuHost})
        if (word == providerWord(provider))
            return provider;
    return std::nullopt;
}

juce::String costModeWord(CostModel::Mode mode)
{
    return mode == CostModel::Mode::perGpuSecond ? "per-gpu-second" : "none";
}

std::optional<CostModel::Mode> costModeOfWord(const juce::String& word)
{
    if (word == "none")
        return CostModel::Mode::none;
    if (word == "per-gpu-second")
        return CostModel::Mode::perGpuSecond;
    return std::nullopt;
}

// A number within [low, high], else nullopt (a string, NaN, out of range).
std::optional<double> numberWithin(const juce::var& value, double low, double high)
{
    if (!value.isDouble() && !value.isInt() && !value.isInt64())
        return std::nullopt;
    const auto number = (double)value;
    if (!std::isfinite(number) || number < low || number > high)
        return std::nullopt;
    return number;
}

std::optional<KnownModelSet> knownSetFrom(const juce::var& entry)
{
    if (entry.getDynamicObject() == nullptr)
        return std::nullopt;
    KnownModelSet set;
    set.name = entry["name"].toString();
    const auto runs = numberWithin(entry["checkpointRuns"], 1, mostCheckpointRuns);
    if (!isSetName(set.name) || !runs || *runs != std::floor(*runs))
        return std::nullopt;
    set.checkpointRuns = (int)*runs;
    set.isDefault = entry["default"].isBool() && (bool)entry["default"];
    set.licences = entry["licences"].toString().substring(0, longestLicences);
    return set;
}

void readSeparation(const juce::var& separation, Settings& settings)
{
    if (separation.isVoid())
        return;
    const auto models = separation.getProperty("models", settings.models).toString();
    if (isSetName(models))
        settings.models = models;
    if (const auto provider = providerOfWord(separation["provider"].toString()))
        settings.provider = *provider;
    const auto& cost = separation["cost"];
    if (const auto mode = costModeOfWord(cost["mode"].toString()))
        settings.costMode = *mode;
    if (const auto usd = numberWithin(cost["usdPerGpuSecond"], 0, highestUsdPerGpuSecond))
        settings.usdPerGpuSecond = *usd;
    // Only a JSON true acknowledges the notice: anything else shows it once more.
    settings.separationNoticeSeen = separation["noticeSeen"].isBool() && (bool)separation["noticeSeen"];

    const auto& check = separation["lastCheck"];
    if (check.getDynamicObject() == nullptr)
        return;
    settings.checkedEndpoint = check["endpoint"].toString().substring(0, 2048);
    if (const auto factor = numberWithin(check["costHint"]["factor"], 0, highestCostFactor))
    {
        settings.checkedCostHint.gpuSecondsPerAudioSecondPerRun = *factor;
        settings.checkedCostHint.measured = check["costHint"]["measured"].isBool() && (bool)check["costHint"]["measured"];
    }
    if (const auto* sets = check["modelSets"].getArray())
        for (const auto& entry : *sets)
            if (const auto set = knownSetFrom(entry); set && (int)settings.knownSets.size() < maxKnownModelSets)
                settings.knownSets.push_back(*set);
}

juce::var separationJson(const Settings& settings)
{
    auto cost = std::make_unique<juce::DynamicObject>();
    cost->setProperty("mode", costModeWord(settings.costMode));
    cost->setProperty("usdPerGpuSecond", settings.usdPerGpuSecond);
    auto hint = std::make_unique<juce::DynamicObject>();
    hint->setProperty("factor", settings.checkedCostHint.gpuSecondsPerAudioSecondPerRun);
    hint->setProperty("measured", settings.checkedCostHint.measured);
    juce::Array<juce::var> sets;
    for (const auto& set : settings.knownSets)
    {
        auto entry = std::make_unique<juce::DynamicObject>();
        entry->setProperty("name", set.name);
        entry->setProperty("checkpointRuns", set.checkpointRuns);
        entry->setProperty("default", set.isDefault);
        entry->setProperty("licences", set.licences);
        sets.add(juce::var(entry.release()));
    }
    auto check = std::make_unique<juce::DynamicObject>();
    check->setProperty("endpoint", settings.checkedEndpoint);
    check->setProperty("costHint", hint.release());
    check->setProperty("modelSets", sets);
    auto separation = std::make_unique<juce::DynamicObject>();
    separation->setProperty("models", settings.models);
    separation->setProperty("provider", providerWord(settings.provider));
    separation->setProperty("cost", cost.release());
    separation->setProperty("noticeSeen", settings.separationNoticeSeen);
    separation->setProperty("lastCheck", check.release());
    return juce::var(separation.release());
}

juce::String weightWord(DecoderWeight weight)
{
    switch (weight)
    {
        case DecoderWeight::basic: return "basic";
        case DecoderWeight::maxRe: return "maxrE";
        case DecoderWeight::inPhase: break;
    }
    return "inPhase";
}

DecoderWeight readWeight(const juce::var& value, DecoderWeight otherwise)
{
    for (auto weight : {DecoderWeight::basic, DecoderWeight::maxRe, DecoderWeight::inPhase})
        if (value.isString() && value.toString() == weightWord(weight))
            return weight;
    return otherwise;
}

// One of the orders offered; anything else (a hand edit, a file from before the orders) is 3.
int readOrder(const juce::var& value)
{
    if (!value.isInt() && !value.isInt64())
        return ambisonic::highestOrder;
    return ambisonic::offered((int)value) ? (int)value : ambisonic::highestOrder;
}

juce::String panWord(StaticPan pan)
{
    switch (pan)
    {
        case StaticPan::mono: return "mono";
        case StaticPan::front: return "front";
        case StaticPan::sides: break;
    }
    return "sides";
}

StaticPan readPan(const juce::var& value)
{
    for (auto pan : {StaticPan::mono, StaticPan::front})
        if (value.isString() && value.toString() == panWord(pan))
            return pan;
    return StaticPan::sides;
}

// A folder named by an absolute path; anything else is none.
juce::File readFolder(const juce::var& value)
{
    if (value.isString() && juce::File::isAbsolutePath(value.toString()))
        return juce::File(value.toString());
    return {};
}

// A crossover within IEM's range; anything else is the layout's own (0).
float readCrossover(const juce::var& value)
{
    const auto hz = numberWithin(value, lowestCrossoverHz, highestCrossoverHz);
    return hz ? (float)*hz : 0.0f;
}

ZoneSettings readZone(const juce::var& zone, DecoderWeight sharedWeight)
{
    ZoneSettings settings;
    if (const auto& on = zone["on"]; on.isBool())
        settings.on = (bool)on;
    settings.layout = readFolder(zone["layout"]);
    if (const auto& sub = zone["sub"]; sub.isBool())
        settings.sub = (bool)sub;
    settings.crossoverHz = readCrossover(zone["crossover"]);
    settings.order = readOrder(zone["order"]);
    settings.weight = readWeight(zone["weight"], sharedWeight);
    return settings;
}

// The output before the rework (kind, layout, ports, booth, boothLayout, boothChannel): its layouts are
// MAIN's and BOOTH's; the rest was routing, which PipeWire does now.
void readOldOutput(const juce::var& output, OutputSettings& settings)
{
    settings.main.layout = readFolder(output["layout"]);
    settings.booth.layout = readFolder(output["boothLayout"]);
}

// Each zone from its own object when there is one, else from the old keys; every value on its own.
void readOutput(const juce::var& output, Settings& settings)
{
    if (output.getDynamicObject() == nullptr)
        return;
    auto& read = settings.output;
    readOldOutput(output, read);
    // The one weight of both zones, from before each had its own.
    const auto sharedWeight = readWeight(output["weight"], ZoneSettings{}.weight);
    read.main.weight = read.booth.weight = sharedWeight;
    if (output["main"].isObject())
        read.main = readZone(output["main"], sharedWeight);
    if (output["booth"].isObject())
        read.booth = readZone(output["booth"], sharedWeight);
    if (const auto& phonesOn = output["phonesOn"]; phonesOn.isBool())
        read.phonesOn = (bool)phonesOn;
    read.phonesOrder = readOrder(output["phonesOrder"]);
    read.staticPan = readPan(output["staticPan"]);
    const auto eq = output["phonesEq"].toString();
    read.phonesEq = headphoneeq::known(eq) ? eq : juce::String();
}

juce::var zoneJson(const ZoneSettings& zone)
{
    auto object = std::make_unique<juce::DynamicObject>();
    object->setProperty("on", zone.on);
    object->setProperty("layout", zone.layout == juce::File() ? juce::String() : zone.layout.getFullPathName());
    object->setProperty("sub", zone.sub);
    object->setProperty("crossover", zone.crossoverHz);
    object->setProperty("order", zone.order);
    object->setProperty("weight", weightWord(zone.weight));
    return juce::var(object.release());
}

juce::var outputJson(const OutputSettings& output)
{
    auto object = std::make_unique<juce::DynamicObject>();
    object->setProperty("main", zoneJson(output.main));
    object->setProperty("booth", zoneJson(output.booth));
    object->setProperty("phonesOn", output.phonesOn);
    object->setProperty("phonesOrder", output.phonesOrder);
    object->setProperty("staticPan", panWord(output.staticPan));
    object->setProperty("phonesEq", output.phonesEq.isEmpty() ? juce::String("off") : output.phonesEq);
    return juce::var(object.release());
}

// The block when it is one of the choices; anything else (a hand edit, another version's) is the default.
int readBlock(const juce::var& audio)
{
    const auto& block = audio["block"];
    if (!block.isInt() && !block.isInt64())
        return audioblock::defaultFrames;
    return audioblock::offered((int)block) ? (int)block : audioblock::defaultFrames;
}

// The PLAY page's layout when it is one of the words; anything else (a hand edit, a newer Tunes') is DECKS.
PlayLayout readPlayLayout(const juce::var& play)
{
    const auto& layout = play["layout"];
    if (!layout.isString())
        return PlayLayout::decks;
    return playlayout::fromWord(layout.toString()).value_or(PlayLayout::decks);
}

// Seconds from 0 to the most the page takes; anything else (a hand edit, a newer Tunes') is `otherwise`.
int readSeconds(const juce::var& value, int otherwise)
{
    if (!value.isInt() && !value.isInt64())
        return otherwise;
    const auto seconds = (juce::int64)value;
    return seconds >= 0 && seconds <= decktime::mostWarningSeconds ? (int)seconds : otherwise;
}

void readDecks(const juce::var& play, Settings& settings)
{
    if (const auto& lock = play["loadLock"]; lock.isBool())
        settings.loadLock = (bool)lock;
    if (const auto& mode = play["timeMode"]; mode.isString())
        settings.timeMode = decktime::modeOf(mode.toString()).value_or(decktime::Mode::remain);
    settings.endLimits.warningSeconds = readSeconds(play["endWarningSeconds"], settings.endLimits.warningSeconds);
    settings.endLimits.blinkSeconds = readSeconds(play["endBlinkSeconds"], settings.endLimits.blinkSeconds);
    if (const auto& bend = play["bendPercent"]; bend.isInt() && pitchbend::isSize((int)bend))
        settings.bendPercent = (int)bend;
    if (const auto& jump = play["jumpBeats"]; jump.isInt() && beatjump::isSize((int)jump))
        settings.jumpBeats = (int)jump;
    if (const auto& loop = play["loopBeats"]; loop.isInt() && beatloop::isSize((int)loop))
        settings.loopBeats = (int)loop;
}

// MIX when it is a number from 0 to 1; anything else (a hand edit, a newer Tunes') is MASTER.
float readPhonesMix(const juce::var& phones)
{
    const auto& mix = phones["mix"];
    if (!mix.isDouble() && !mix.isInt() && !mix.isInt64())
        return 1.0f;
    const auto value = (double)mix;
    return value >= 0.0 && value <= 1.0 ? (float)value : 1.0f;
}

// The tempo rows' range when it is 8, 16 or 50, and KEY when it is true or false; anything else (a hand
// edit, a newer Tunes') is the default (±8, on).
void readTempo(const juce::var& tempoBlock, Settings& settings)
{
    const auto& range = tempoBlock["range"];
    if (range.isInt() || range.isInt64())
        settings.tempoRange = tempo::rangeOf((int)range).value_or(tempo::defaultRange);
    if (const auto& keyLock = tempoBlock["keyLock"]; keyLock.isBool())
        settings.keyLock = (bool)keyLock;
}

// A list of strings, the rest left out; anything else is none.
juce::StringArray stringsIn(const juce::var& value)
{
    juce::StringArray out;
    if (const auto* list = value.getArray())
        for (const auto& item : *list)
            if (item.isString())
                out.add(item.toString());
    return out;
}

juce::var stringList(const juce::StringArray& strings)
{
    juce::Array<juce::var> out;
    for (const auto& s : strings)
        out.add(s);
    return out;
}

// The Settings window's page as its word, when it is a string no longer than a word can be; anything else is none.
juce::String readSettingsPage(const juce::var& window)
{
    const auto& page = window["page"];
    return page.isString() && page.toString().length() <= maxSettingsPageLength ? page.toString() : juce::String();
}

LoadedSettings unreadable(const juce::File& file, const juce::String& why)
{
    LoadedSettings loaded;
    loaded.writable = false;
    loaded.problem = file.getFullPathName() + " " + why + ": running with the default settings; the file is kept as it is "
                     "and not saved over";
    return loaded;
}

// The file's fields over the defaults; nullopt for a shape this version does not read.
std::optional<Settings> settingsFrom(const juce::var& root, juce::String& why)
{
    Settings settings;
    const auto* object = root.getDynamicObject();
    if (object == nullptr)
    {
        why = "is not a JSON object";
        return std::nullopt;
    }
    const auto& version = root["version"];
    if (!version.isInt() && !version.isInt64())
    {
        why = "has no version";
        return std::nullopt;
    }
    if ((int)version < oldestSettingsVersion || (int)version > settingsVersion)
    {
        why = "has settings version " + version.toString() + ", not " + juce::String(oldestSettingsVersion) + " to "
              + juce::String(settingsVersion);
        return std::nullopt;
    }

    if (const auto& library = root["library"]; !library.isVoid())
    {
        const auto& roots = library["roots"];
        if (!roots.isVoid() && !roots.isArray())
        {
            why = "has library roots that are not a list";
            return std::nullopt;
        }
        if (const auto* list = roots.getArray())
            for (const auto& path : *list)
                if (path.isString() && juce::File::isAbsolutePath(path.toString()))
                    addLibraryRoot(settings, juce::File(path.toString()));
        settings.rootsImported = (bool)library.getProperty("rootsImported", false);
        for (const auto& word : stringsIn(library["columns"]))
            if (settings.libraryColumns.size() < maxLibraryColumns)
                settings.libraryColumns.addIfNotAlreadyThere(word);
        setLibraryOpen(settings, stringsIn(library["open"]));
    }
    if (const auto& preview = root["preview"]; !preview.isVoid())
    {
        settings.previewOn = (bool)preview.getProperty("on", true);
        if (const auto mode = modeOfWord(preview.getProperty("mode", "full").toString()))
            settings.previewMode = *mode;
    }
    if (const auto& tooltips = root["interface"]["tooltips"]; tooltips.isBool())
        settings.showTooltips = (bool)tooltips;
    readSeparation(root["separation"], settings);
    readOutput(root["output"], settings);
    settings.audioBlock = readBlock(root["audio"]);
    settings.playLayout = readPlayLayout(root["play"]);
    readDecks(root["play"], settings);
    settings.phonesMix = readPhonesMix(root["phones"]);
    readTempo(root["tempo"], settings);
    settings.settingsPage = readSettingsPage(root["settingsWindow"]);
    return settings;
}

juce::String jsonOf(const Settings& settings)
{
    juce::Array<juce::var> roots;
    for (const auto& root : settings.libraryRoots)
        roots.add(root.getFullPathName());
    auto library = std::make_unique<juce::DynamicObject>();
    library->setProperty("roots", roots);
    library->setProperty("rootsImported", settings.rootsImported);
    library->setProperty("columns", stringList(settings.libraryColumns));
    library->setProperty("open", stringList(settings.libraryOpen));
    auto preview = std::make_unique<juce::DynamicObject>();
    preview->setProperty("on", settings.previewOn);
    preview->setProperty("mode", modeWord(settings.previewMode));
    auto hints = std::make_unique<juce::DynamicObject>();
    hints->setProperty("tooltips", settings.showTooltips);
    auto root = std::make_unique<juce::DynamicObject>();
    root->setProperty("version", settingsVersion);
    root->setProperty("library", library.release());
    root->setProperty("preview", preview.release());
    root->setProperty("interface", hints.release());
    root->setProperty("separation", separationJson(settings));
    root->setProperty("output", outputJson(settings.output));
    auto audio = std::make_unique<juce::DynamicObject>();
    audio->setProperty("block", settings.audioBlock);
    root->setProperty("audio", audio.release());
    auto play = std::make_unique<juce::DynamicObject>();
    play->setProperty("layout", playlayout::word(settings.playLayout));
    play->setProperty("loadLock", settings.loadLock);
    play->setProperty("timeMode", decktime::word(settings.timeMode));
    play->setProperty("endWarningSeconds", settings.endLimits.warningSeconds);
    play->setProperty("endBlinkSeconds", settings.endLimits.blinkSeconds);
    play->setProperty("bendPercent", settings.bendPercent);
    play->setProperty("jumpBeats", settings.jumpBeats);
    play->setProperty("loopBeats", settings.loopBeats);
    root->setProperty("play", play.release());
    auto phones = std::make_unique<juce::DynamicObject>();
    phones->setProperty("mix", settings.phonesMix);
    root->setProperty("phones", phones.release());
    auto tempoBlock = std::make_unique<juce::DynamicObject>();
    tempoBlock->setProperty("range", tempo::percent(settings.tempoRange));
    tempoBlock->setProperty("keyLock", settings.keyLock);
    root->setProperty("tempo", tempoBlock.release());
    auto window = std::make_unique<juce::DynamicObject>();
    window->setProperty("page", settings.settingsPage);
    root->setProperty("settingsWindow", window.release());
    return juce::JSON::toString(juce::var(root.release())) + "\n";
}
} // namespace

bool Settings::operator==(const Settings& other) const
{
    return libraryRoots == other.libraryRoots && rootsImported == other.rootsImported && previewOn == other.previewOn && showTooltips == other.showTooltips
           && previewMode == other.previewMode && models == other.models && provider == other.provider
           && costMode == other.costMode && usdPerGpuSecond == other.usdPerGpuSecond
           && checkedEndpoint == other.checkedEndpoint && knownSets == other.knownSets
           && checkedCostHint.gpuSecondsPerAudioSecondPerRun == other.checkedCostHint.gpuSecondsPerAudioSecondPerRun
           && checkedCostHint.measured == other.checkedCostHint.measured
           && separationNoticeSeen == other.separationNoticeSeen && output == other.output
           && audioBlock == other.audioBlock && playLayout == other.playLayout
           && loadLock == other.loadLock && timeMode == other.timeMode && endLimits == other.endLimits
           && bendPercent == other.bendPercent && jumpBeats == other.jumpBeats && loopBeats == other.loopBeats
           && phonesMix == other.phonesMix && tempoRange == other.tempoRange && keyLock == other.keyLock
           && libraryColumns == other.libraryColumns && libraryOpen == other.libraryOpen
           && settingsPage == other.settingsPage;
}

juce::File settingsFolderIn(const juce::File& home)
{
    return home == juce::File() ? juce::File() : home.getChildFile(".config/a3-tunes");
}

juce::File settingsFileIn(const juce::File& folder)
{
    return folder.getChildFile("settings.json");
}

LoadedSettings loadSettings(const juce::File& file)
{
    if (!file.exists())
        return {};
    if (!file.existsAsFile())
        return unreadable(file, "is not a file");
    if (file.getSize() > maxSettingsBytes)
        return unreadable(file, "is larger than " + juce::String(maxSettingsBytes / 1024) + " KiB");
    juce::var root;
    if (const auto parsed = juce::JSON::parse(file.loadFileAsString(), root); parsed.failed())
        return unreadable(file, "is not valid JSON (" + parsed.getErrorMessage() + ")");
    juce::String why;
    auto settings = settingsFrom(root, why);
    if (!settings)
        return unreadable(file, why);
    LoadedSettings loaded;
    loaded.settings = *settings;
    return loaded;
}

bool saveSettings(const juce::File& file, const Settings& settings, juce::String& problem)
{
    if (!ensureOwnerOnlyDirectory(file.getParentDirectory(), problem))
        return false;
    return writeOwnerOnlyFile(file, jsonOf(settings).toStdString(), problem);
}

bool importRootsOnce(Settings& settings, const juce::Array<juce::File>& indexRoots)
{
    if (settings.rootsImported)
        return false;
    settings.rootsImported = true;
    for (const auto& root : indexRoots)
        addLibraryRoot(settings, root);
    return true;
}

bool addLibraryRoot(Settings& settings, const juce::File& folder)
{
    if (!juce::File::isAbsolutePath(folder.getFullPathName()) || settings.libraryRoots.contains(folder)
        || settings.libraryRoots.size() >= maxSettingsRoots)
        return false;
    settings.libraryRoots.add(folder);
    return true;
}

void setLibraryOpen(Settings& settings, const juce::StringArray& keys)
{
    settings.libraryOpen.clear();
    for (const auto& key : keys)
        if (key.isNotEmpty() && key.length() <= maxLibraryOpenKeyLength && settings.libraryOpen.size() < maxLibraryOpenNodes)
            settings.libraryOpen.addIfNotAlreadyThere(key);
}

bool removeLibraryRoot(Settings& settings, const juce::File& folder)
{
    const auto before = settings.libraryRoots.size();
    settings.libraryRoots.removeAllInstancesOf(folder);
    return settings.libraryRoots.size() != before;
}

SettingsStore::SettingsStore(juce::File file) : where(std::move(file))
{
    if (where == juce::File())
        return;
    auto loaded = loadSettings(where);
    current = loaded.settings;
    canWrite = loaded.writable;
    lastProblem = loaded.problem;
}

bool SettingsStore::update(const std::function<void(Settings&)>& change)
{
    auto next = current;
    change(next);
    if (next == current)
        return false;
    current = next;
    if (where == juce::File() || !canWrite)
        return false;
    juce::String problem;
    if (!saveSettings(where, current, problem))
    {
        lastProblem = "settings not saved: " + problem;
        return false;
    }
    lastProblem.clear();
    return true;
}
