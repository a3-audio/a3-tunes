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
// side loses anything. The "audio" block came later within version 4, as fields with defaults: an older
// Tunes of version 4 reads past them (and drops them when it saves). The output was reworked within version
// 4 (2026-12-09): "weight", "main" and "booth" ({"layout", "sub", "crossover"}) and "phonesEq"; the keys
// before it ("kind", "layout", "ports", "booth" as a flag, "boothLayout", "boothChannel") are read once,
// the layouts taken over, and not written again. The PLAY page's layout ("play": {"layout"}), the phones' MIX ("phones": {"mix"}) and the
// tempo rows' range and KEY ("tempo": {"range", "keyLock"}) came the same way. Each zone's "weight" and "order" and
// "phonesOrder" (2026-12-23): a zone without a weight takes the one "weight" MAIN and BOOTH shared before, which is
// read and no longer written; without an order it is 3, as everything was. "staticPan" came with
// them: a file without it is "sides" (before, everything still was at the front).
#pragma once

#include "AmbisonicOrder.h"
#include "AudioBlock.h"
#include "BeatJump.h"
#include "BeatLoop.h"
#include "DeckTime.h"
#include "PitchBend.h"
#include "PlayLayout.h"
#include "PreviewMode.h"
#include "StaticPan.h"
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

// IEM SimpleDecoder's weighting (its "weights" parameter: 0 basic, 1 maxrE, 2 inphase), one per zone. The
// shipped layouts store in-phase.
enum class DecoderWeight
{
    basic,   // no weighting: the sharpest image, the strongest side lobes
    maxRe,   // max-rE: the energy tighter toward the source, smoother in a room
    inPhase  // no negative lobes: the widest image, the least precise
};

// One loudspeaker zone (MAIN or BOOTH): which layout it decodes, its sub and its crossover. Both zones
// are built the same way and play at once, each on a JACK client of its own (ZoneClients.h).
struct ZoneSettings
{
    juce::File layout;        // the layout's folder (SpeakerLayouts.h); none: the default (ZoneOutputs.h)
    bool sub = true;          // the layout's sub plays where it has one; off: no sub port, the tops full range
    float crossoverHz = 0.0f; // the sub's low pass and the tops' high pass, 20..300 Hz; 0: the layout's own
    bool on = true;           // off: no decoder, no ports; the zone is silent (last: the older aggregate lists stay valid)
    int order = ambisonic::highestOrder; // the ambisonic order it is decoded at (AmbisonicOrder.h)
    DecoderWeight weight = DecoderWeight::inPhase;

    bool operator==(const ZoneSettings& other) const
    {
        return on == other.on && layout == other.layout && sub == other.sub && crossoverHz == other.crossoverHz
               && order == other.order && weight == other.weight;
    }
    bool operator!=(const ZoneSettings& other) const { return !(*this == other); }
};

// IEM's crossover range (SimpleDecoder's lowPassFrequency and highPassFrequency).
constexpr float lowestCrossoverHz = 20.0f, highestCrossoverHz = 300.0f;

// The outputs: MAIN, BOOTH and the phones all play at once. The routing of their ports is PipeWire's
// (the 2026-12-09 rework took the old switch, port mapping and Booth channels out).
struct OutputSettings
{
    ZoneSettings main, booth;
    bool phonesOn = true;  // off: the phones have no ports
    juce::String phonesEq; // IEM's name of the headphone curve (HeadphoneEq.h); empty: none
    int phonesOrder = ambisonic::highestOrder; // the order of the phones' binaural decoder
    StaticPan staticPan = StaticPan::sides;    // what no event moves, on MAIN and BOOTH

    bool operator==(const OutputSettings& other) const
    {
        return phonesOrder == other.phonesOrder && staticPan == other.staticPan && main == other.main && booth == other.booth && phonesOn == other.phonesOn
               && phonesEq == other.phonesEq;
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
    bool showTooltips = true;                   // hover hints on keys and fields ("interface": {"tooltips"})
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
    // The Decks page's ("play": {"loadLock", "timeMode", "endWarningSeconds", "endBlinkSeconds", "bendPercent",
    // "jumpBeats"}, 2026-12-23): a playing deck keeps its track (LoadLock.h), the time a deck shows large and the end
    // warning's seconds (DeckTime.h), how far a bend key bends (PitchBend.h) and how far both decks' BEAT JUMP goes
    // (BeatJump.h; a tap on the size on LIVE sets it too). "loopBeats": both decks' beat loop (BeatLoop.h), set on LIVE.
    bool loadLock = true;
    decktime::Mode timeMode = decktime::Mode::remain;
    decktime::Limits endLimits;
    int bendPercent = pitchbend::defaultPercent;
    int jumpBeats = beatjump::defaultBeats;
    int loopBeats = beatloop::defaultBeats;
    // The phones' MIX at start ("phones": {"mix"}): 0 the cue, 1 Main (MASTER, the phones as they were).
    float phonesMix = 1.0f;
    // The decks' tempo rows at start ("tempo": {"range", "keyLock"}): the fader's range (±8 / ±16 / ±50 %)
    // and KEY (key lock), as last chosen on either deck; ±8 and on at first (decided 2026-12-09).
    tempo::Range tempoRange = tempo::defaultRange;
    bool keyLock = true;
    // The library list ("library": {"columns", "open"}, 2026-12-20): the columns shown, by their settings words
    // (LibraryColumns.h; empty: the first four), and the tree's open nodes, by key ("folder:<path>",
    // "tags:<group>"; setLibraryOpen caps them).
    juce::StringArray libraryColumns;
    juce::StringArray libraryOpen;
    // The Settings window's page at its next opening ("settingsWindow": {"page"}, 2026-12-20): the page's word
    // (SettingsPanel::pages()); empty or unknown: the first page. At most maxSettingsPageLength characters.
    juce::String settingsPage;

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

// The tree's open nodes as the settings keep them: at most maxLibraryOpenNodes, none longer than
// maxLibraryOpenKeyLength (left out), so the file stays far below maxSettingsBytes.
void setLibraryOpen(Settings&, const juce::StringArray& keys);
constexpr int maxSettingsPageLength = 64;
constexpr int maxLibraryOpenNodes = 64, maxLibraryOpenKeyLength = 256, maxLibraryColumns = 64;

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
