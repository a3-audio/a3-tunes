// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// A3 Tunes' settings: ~/.config/a3-tunes/settings.json, the one owner of the library folders and
// of the defaults the window starts with. Versioned JSON; a missing file is the defaults. A file
// that cannot be read as this version (corrupt, newer, too large) is never written over: the run
// goes on with the defaults and says so. Written as the token is: a fresh 0600 file in the 0700
// folder, then renamed over the old one. No token is ever in it (SeparationToken and ModalToken
// have their own files), and neither is the separation server's address: that lives in
// separation.endpoint (SeparationServer.h), which the CLI reads too.
//
// Version 2 (Plan 13.6h) adds the separation fields, version 3 (Plan 15.4b) the output, version 4
// (Plan 15.4c) the speakers' ports. An older file is read whole, its missing fields take their
// defaults, and the next save writes version 4;
// an older Tunes then refuses the file without writing over it (its version check), so neither
// side loses anything. The output's "booth", "boothLayout" and "boothChannel" and the "audio" block came
// later within version 4, as fields with defaults: an older Tunes of version 4 reads past them (and drops
// them when it saves). The PLAY page's layout ("play": {"layout"}), the phones' MIX ("phones": {"mix"}) and the
// tempo rows' range and KEY ("tempo": {"range", "keyLock"}) came the same way.
#pragma once

#include "AudioBlock.h"
#include "PlayLayout.h"
#include "PreviewMode.h"
#include "TempoModel.h"

#include <SeparationCost.h>

#include <juce_core/juce_core.h>

#include <functional>
#include <vector>

constexpr int settingsVersion = 4;
constexpr int oldestSettingsVersion = 1;
constexpr juce::int64 maxSettingsBytes = 64 << 10;

// Where the separation server runs; fills the help texts and the cost preset only (Plan 13.6 C).
enum class SeparationProvider
{
    ownServer, // the image under Docker on the user's own GPU machine or dedicated server
    modal,     // the image deployed into the user's own Modal account (C.1)
    gpuHost    // any other host that runs the image (an hourly GPU cloud, ...)
};

// One model set as the last successful "Check connection" read it, so the model box offers the
// server's sets and their licences without asking it again.
struct KnownModelSet
{
    juce::String name;
    int checkpointRuns = 0;
    bool isDefault = false;
    juce::String licences; // "model: licence; ..." as the server states them

    bool operator==(const KnownModelSet& other) const
    {
        return name == other.name && checkpointRuns == other.checkpointRuns && isDefault == other.isDefault
               && licences == other.licences;
    }
};
constexpr int maxKnownModelSets = 64;

// Where the preview is heard (SpeakerOutput.h): the phones, binaural, or the speakers of one layout.
enum class OutputKind
{
    phones,
    speakers
};

// The most ports a saved routing holds: the engine's limit of a zone's outputs (a3::parseLayout), for
// the speakers and their Booth together.
constexpr int maxSpeakerPorts = 2 * 31;
// The highest first channel the Booth may be given.
constexpr int maxBoothChannel = 64;

struct OutputSettings
{
    OutputKind kind = OutputKind::phones;
    juce::File layout; // the layout's folder (SpeakerLayouts.h); none: the first one found, when speakers are chosen
    // The playback port each of the layout's outputs is linked to, in its ports' order (sub, then the
    // tops: a3::zonePortNames); an empty entry leaves that output unlinked. None saved (or a list for
    // another layout's count): the default, outputs 1:1 onto the graph's first playback ports.
    juce::StringArray ports;
    // The Booth (the mix before MAIN, at BOOTH) on channels of its own, beside the phones or the speakers.
    bool booth = false;
    // The layout the Booth is decoded for (a second decoder, as a3-core's booth zone; SpeakerOutput.h).
    // None: on the phones Main's sum as a pair (the Booth before it had a decoder); on the speakers the
    // main layout's own booth, as a3-core defaults its booth to the main variant.
    juce::File boothLayout;
    // The Booth's first device channel, 1..maxBoothChannel; 0: right after what Main uses (3 beside the
    // phones, the speakers' last + 1 beside them).
    int boothChannel = 0;

    bool operator==(const OutputSettings& other) const
    {
        return kind == other.kind && layout == other.layout && ports == other.ports && booth == other.booth
               && boothLayout == other.boothLayout && boothChannel == other.boothChannel;
    }
    bool operator!=(const OutputSettings& other) const { return !(*this == other); }
};

struct Settings
{
    juce::Array<juce::File> libraryRoots;
    // The library index's roots were taken over once (the first start with this file): roots the
    // user removed since never come back from the index.
    bool rootsImported = false;
    bool previewOn = true;                      // the 3D key at start
    PreviewMode previewMode = PreviewMode::full; // FULL | DECK at start
    juce::String models = "space4";             // what `prepare --models` takes

    SeparationProvider provider = SeparationProvider::ownServer;
    CostModel::Mode costMode = CostModel::Mode::none;
    double usdPerGpuSecond = 0; // used when costMode is perGpuSecond
    // The last successful check: which address it asked (the sets are offered only while the
    // address is still that one), its model sets and its cost hint.
    juce::String checkedEndpoint;
    std::vector<KnownModelSet> knownSets;
    CostHint checkedCostHint;
    // The one-time notice (models' licences, privacy, cost) was acknowledged; never shown again.
    bool separationNoticeSeen = false;

    OutputSettings output;
    // The audio block, frames per callback (AudioBlock.h): one of audioblock::choices().
    int audioBlock = audioblock::defaultFrames;
    // The PLAY page's layout at start (PlayLayout.h): DECKS, SPLIT or BROWSE.
    PlayLayout playLayout = PlayLayout::decks;
    // The phones' MIX at start ("phones": {"mix"}): 0 the cue, 1 Main (MASTER, the phones as they were).
    float phonesMix = 1.0f;
    // The decks' tempo rows at start ("tempo": {"range", "keyLock"}): the fader's range (±8 / ±16 / ±50 %)
    // and KEY (key lock), as last chosen on either deck; ±8 and on at first (decided 2026-12-09).
    tempo::Range tempoRange = tempo::defaultRange;
    bool keyLock = true;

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
