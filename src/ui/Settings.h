// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// A3 Tunes' settings: ~/.config/a3-tunes/settings.json, the one owner of the library folders and
// of the defaults the window starts with. Versioned JSON; a missing file is the defaults. A file
// that cannot be read as this version (corrupt, newer, too large) is never written over: the run
// goes on with the defaults and says so. Written as the token is: a fresh 0600 file in the 0700
// folder, then renamed over the old one. The Modal token is never in it (ModalToken has its own
// file).
#pragma once

#include "PreviewMode.h"

#include <juce_core/juce_core.h>

#include <functional>

constexpr int settingsVersion = 1;
constexpr juce::int64 maxSettingsBytes = 64 << 10;

struct Settings
{
    juce::Array<juce::File> libraryRoots;
    // The library index's roots were taken over once (the first start with this file): roots the
    // user removed since never come back from the index.
    bool rootsImported = false;
    bool previewOn = true;                      // the 3D key at start
    PreviewMode previewMode = PreviewMode::full; // FULL | DECK at start
    juce::String models = "space4";             // what `prepare --models` takes

    bool operator==(const Settings&) const;
    bool operator!=(const Settings& other) const { return !(*this == other); }
};

// <home>/.config/a3-tunes, beside the token; none for an empty home.
juce::File settingsFolderIn(const juce::File& home);
// <folder>/settings.json; the folder is a temp folder in tests.
juce::File settingsFileIn(const juce::File& folder);

struct LoadedSettings
{
    Settings settings;
    bool writable = true; // false: the file is kept as it is; nothing is saved over it this run
    juce::String problem; // why it was not read; empty for a missing or a good file
};

LoadedSettings loadSettings(const juce::File& file);
// Refused (false, `problem`) when the folder cannot be made owner-only or the file not written.
bool saveSettings(const juce::File& file, const Settings&, juce::String& problem);

// The first start's move of the library folders out of library.json: when the settings never
// imported them, the index's roots join the settings' and the import is marked done. True when
// anything changed (the caller saves).
bool importRootsOnce(Settings&, const juce::Array<juce::File>& indexRoots);

// Adds a folder (absolute, not there yet, at most maxSettingsRoots); false when nothing changed.
bool addLibraryRoot(Settings&, const juce::File& folder);
bool removeLibraryRoot(Settings&, const juce::File& folder);
constexpr int maxSettingsRoots = 256;

// The settings of one run: loaded once, saved after every change while the file may be written.
// An empty file keeps them in memory only (a run without a home, and the tests that do not care).
class SettingsStore
{
public:
    explicit SettingsStore(juce::File file = {});

    const Settings& get() const { return current; }
    const juce::File& file() const { return where; }
    bool writable() const { return canWrite; }
    // Why the file was not read, or the last save failed; empty when all is well.
    const juce::String& problem() const { return lastProblem; }

    // Applies `change`; when it changed anything and the file may be written, saves. False when
    // nothing changed, or the save failed (problem()); the change stays for this run either way.
    bool update(const std::function<void(Settings&)>& change);

private:
    juce::File where;
    Settings current;
    bool canWrite = true;
    juce::String lastProblem;
};
