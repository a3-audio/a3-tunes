// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "Settings.h"

#include <OwnerOnlyFile.h>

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
    if ((int)version != settingsVersion)
    {
        why = "has settings version " + version.toString() + ", not " + juce::String(settingsVersion);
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
    }
    if (const auto& preview = root["preview"]; !preview.isVoid())
    {
        settings.previewOn = (bool)preview.getProperty("on", true);
        if (const auto mode = modeOfWord(preview.getProperty("mode", "full").toString()))
            settings.previewMode = *mode;
    }
    if (const auto& separation = root["separation"]; !separation.isVoid())
    {
        const auto models = separation.getProperty("models", settings.models).toString();
        if (models.isNotEmpty() && models.containsOnly("abcdefghijklmnopqrstuvwxyz0123456789_-"))
            settings.models = models;
    }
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
    auto preview = std::make_unique<juce::DynamicObject>();
    preview->setProperty("on", settings.previewOn);
    preview->setProperty("mode", modeWord(settings.previewMode));
    auto separation = std::make_unique<juce::DynamicObject>();
    separation->setProperty("models", settings.models);
    auto root = std::make_unique<juce::DynamicObject>();
    root->setProperty("version", settingsVersion);
    root->setProperty("library", library.release());
    root->setProperty("preview", preview.release());
    root->setProperty("separation", separation.release());
    return juce::JSON::toString(juce::var(root.release())) + "\n";
}
} // namespace

bool Settings::operator==(const Settings& other) const
{
    return libraryRoots == other.libraryRoots && rootsImported == other.rootsImported && previewOn == other.previewOn
           && previewMode == other.previewMode && models == other.models;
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
