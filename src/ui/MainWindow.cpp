// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "MainWindow.h"

#include "CurlHttpTransport.h"
#include "DiscogsToken.h"
#include "DropDecision.h"
#include "DropPlan.h"
#include "DeckCommands.h"
#include "DeckEngine.h"
#include "DeckHeader.h"
#include "DeckLoads.h"
#include "EditorSession.h"
#include "EventDocument.h"
#include "EditorStyleFromPalette.h"
#include "EventPanel.h"
#include "EventPublisher.h"
#include "HotCuePads.h"
#include "HotCues.h"
#include "JumpTile.h"
#include "LoopBand.h"
#include "LoopModel.h"
#include "LibraryColumns.h"
#include "LibraryIndex.h"
#include "LibraryNeighbour.h"
#include "LibraryList.h"
#include "LoadLock.h"
#include "MixerPanel.h"
#include "OutputLevels.h"
#include "OriginalOnlyBar.h"
#include "Quantize.h"
#include "QuantizeKeys.h"
#include "Palette.h"
#include "SaveEvents.h"
#include "SeparationQueue.h"
#include "AnalyzeJob.h"
#include "SeparationSettings.h"
#include "ShiftKey.h"
#include "ShotKeys.h"
#include "DeckTempoRow.h"
#include "DeckSync.h"
#include "SphereRec.h"
#include "StemLanes.h"
#include "SphereView.h"
#include "StemDirections.h"
#include "GearKey.h"
#include "LibraryDivider.h"
#include "TabBar.h"
#include "TagEdits.h"
#include "Tags.h"
#include "TrackPages.h"
#include "TransportBar.h"
#include "TunesAutoDj.h"
#include "WaveformStrip.h"
#include "DeckOverview.h"
#include "DualView.h"
#include "EditPage.h"
#include "EditFlow.h"
#include "EventDrag.h"
#include "EventTile.h"
#include "NextTile.h"
#include "StartTile.h"
#include "LengthTile.h"
#include "WidthPair.h"
#include "InvertedCopy.h"
#include "WidthTile.h"
#include "ShotDefaults.h"
#include "ShotStart.h"
#include "ShotSettings.h"
#include "DeckDome.h"
#include "SphereBlobs.h"
#include "Surface.h"

#include <SeparationServer.h>
#include <a3t/Events.h>
#include <algorithm>
#include <optional>
#include <utility>

#include <array>
#include <atomic>
#include <cmath>
#include <limits>
#include <set>
#include <thread>

namespace
{
constexpr int minimumWidth = 900, minimumHeight = 560;
constexpr int refreshHz = 30;
constexpr int syncHz = 60;
constexpr float lineHeightPerFont = 1.7f;  // of the default font's height
constexpr bool beatJumpPlace = true;        // LIVE's pads leave BEAT JUMP its place
const char* const deckAnalysisCacheName = "deck-analysis-cache.xml"; // the decks' grids and sections
constexpr float statusLines = 0.85f;      // the slim status line at the very bottom, in line heights
constexpr float deckBarBorderOfGap = 0.25f; // EDIT's deck select bar: the selected deck's border, of the key gap
constexpr float originalOnlyLines = 1.4f;  // the original-only bar, in line heights
constexpr float dropEdgeLines = 0.2f;      // the drop highlight's frame, in line heights
constexpr float dropTintAlpha = 0.1f;      // the highlight's wash over the window

const juce::String dropHintText = "Drop to open: WAV, AIFF, FLAC (original only) or .a3mkv";
const juce::String noFolderText = "Add a library folder in Settings first: separated tracks go to the first one";
const juce::String readOnlyText = "Original only: read-only, no events to edit or save (no stems, grid or events)";

juce::Rectangle<int> initialBounds()
{
    const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
    if (display == nullptr)
        return {minimumWidth, minimumHeight};
    const auto area = display->userBounds.toNearestInt();
    return area.withSizeKeepingCentre(std::max(minimumWidth, area.getWidth() * 4 / 5),
                                      std::max(minimumHeight, area.getHeight() * 4 / 5));
}

// The header's SHIFT key: a page key's width, a share of the row's height.
constexpr float shiftKeyWidthShare = 1.6f;
int shiftKeyWidthFor(int rowHeight)
{
    return juce::roundToInt((float)rowHeight * shiftKeyWidthShare);
}
} // namespace

class MainWindow::Content : public juce::Component,
                            public juce::FileDragAndDropTarget,
                            public juce::DragAndDropTarget,
                            private juce::Timer,
                            private Quantize::Listener
{
public:
    // The editor of a deck not shown, kept as it was (the shown deck's slot is empty).
    struct ParkedEditor
    {
        std::unique_ptr<EventDocument> document;
        std::unique_ptr<EventPublisher> publisher; // after the document: it goes first
        std::unique_ptr<SphereRec> rec;            // likewise
        SaveBase saveBase;
        int stemCount = 0;
        juce::String trackNote;
    };

    Content(MainWindow& owner, const juce::File& libraryRoot, const juce::File& indexFile, SettingsPlace place)
        : owner(owner), indexFile(indexFile), store(place.folder == juce::File() ? juce::File() : settingsFileIn(place.folder)),
          tokenPlace(std::move(place.token)), workRoot(place.workRoot),
          session(place.folder == juce::File() ? juce::File() : place.folder.getChildFile(deckAnalysisCacheName))
    {
        output = std::make_unique<ZoneOutputs>(&session.decks(), place.layouts);
        output->onChange = [this] { showOutput(); };
        setWantsKeyboardFocus(true);
        addAndMakeVisible(tabBar);
        addAndMakeVisible(gear);
        addChildComponent(divider);
        addAndMakeVisible(outputLevels);
        status.setColour(juce::Label::textColourId, palette::textDim);
        problem.setColour(juce::Label::textColourId, palette::selected);
        problem.setJustificationType(juce::Justification::centredRight);
        for (auto* header : headers)
            addAndMakeVisible(header);
        for (auto* row : padRows)
            addAndMakeVisible(row);
        for (auto* tile : jumpTiles)
            addChildComponent(tile);
        headers[0]->setSelected(true);
        addAndMakeVisible(transport);
        for (auto* row : deckShots)
            addChildComponent(row);
        for (auto* row : tempoRows)
            addChildComponent(row);
        addAndMakeVisible(shiftKey);
        addAndMakeVisible(quantizeKeys);
        quantize.addListener(this);
        addChildComponent(originalOnly);
        addAndMakeVisible(strip);
        strip.setNameColumn(false); // EDIT: a lane is chosen by a tap on it (mockup tunes-edit-3d)
        strip.setDeckLanes(true);   // events as the PLAY viewer draws them: each fills its lane, loops over them
        addChildComponent(panel);   // the editor's logic; its controls are EDIT's bars now
        for (const auto view : {SphereView::View::top, SphereView::View::side, SphereView::View::tilt})
        {
            auto& viewer = viewerFor(view);
            addAndMakeVisible(viewer);
            viewer.setTabsShown(false); // all three are always shown: no view keys
            viewer.setView(view);
            viewer.setAllWidthsShown(true); // every stem's width always visible (2026-12-18)
        }
        for (auto* bar : editBars())
            addChildComponent(bar);
        setUpListenKey();
        setUpNavKeys();
        for (int d = 0; d < DeckEngine::decks; ++d)
        {
            auto& own = *deckSpheres[(size_t)d];
            own.setTabsShown(false); // a deck's own: seen from above, no REC, nothing to drag
            own.setView(SphereView::View::top);
            addChildComponent(own);
            addChildComponent(*deckBlobs[(size_t)d]);
        }
        for (auto& dualStrip : dualStrips)
            addChildComponent(dualStrip);
        for (auto& overview : overviews)
            addChildComponent(overview);
        addAndMakeVisible(mixer);
        for (auto* lanes : stemLanes)
            addChildComponent(lanes);
        addAndMakeVisible(library);
        addAndMakeVisible(status);
        addAndMakeVisible(problem);
        wire();
        quantizeChanged(); // the panel's SNAP from the start
        outputLevels.setMix(store.get().phonesMix);
        applyTempoDefaults();
        applyTooltips();
        showPage();
        if (session.decks().spatialProblem().isNotEmpty())
            showProblem("3D preview unavailable, the stems play as a plain sum: " + session.decks().spatialProblem(), true);

        if (store.problem().isNotEmpty())
            showProblem(store.problem());
        juce::String error;
        if (!index.load(indexFile, error))
        {
            // Kept as it is for a look: this run neither reads nor overwrites it.
            indexWritable = false;
            showProblem("Library index not read, starting empty: " + error);
        }
        else
            store.update([this](Settings& s) { importRootsOnce(s, index.roots()); });
        if (libraryRoot.isDirectory())
            store.update([&libraryRoot](Settings& s) { addLibraryRoot(s, libraryRoot); });
        else if (libraryRoot != juce::File())
            showProblem(libraryRoot.getFullPathName() + " is not a folder");
        index.setRoots(store.get().libraryRoots);
        loadVocabulary();
        applyPreviewDefaults();
        showOutput();
        showLibrary();
        startScan();
        startTimerHz(refreshHz);
        syncTicker.tick = [this] {
            deckSync.tick(DeckSync::nowSeconds());
            autoDj.tick();
        };
        syncTicker.startTimerHz(syncHz);
    }

    ~Content() override
    {
        quantize.removeListener(this);
        listenKey.setLookAndFeel(nullptr);
        for (auto& row : navKeys)
            for (auto& key : row)
                key.setLookAndFeel(nullptr);
        settingsWindow.reset();
        syncTicker.stopTimer();
        stopTimer();
        scanCancel.store(true);
        if (scanThread.joinable())
            scanThread.join();
    }

    // Runs `then` once the unsaved edits are saved or dropped; not at all on cancel or a refused save.
    void afterUnsavedEdits(std::function<void()> then)
    {
        if (!liveUnsaved())
            return then();
        juce::Component::SafePointer<Content> self(this);
        owner.askAboutUnsaved([self, then](UnsavedChoice choice) {
            auto* content = self.getComponent();
            if (content == nullptr || choice == UnsavedChoice::cancel)
                return;
            if (choice == UnsavedChoice::save && !content->saveEdits())
                return;
            then();
        });
    }

    bool hasUnsavedEdits() const { return liveUnsaved() || parkedUnsaved() >= 0; }
    bool unsavedOn(int deck) const
    {
        const auto& doc = deck == session.transport().selected() ? document : parked[(size_t)deck].document;
        return (doc != nullptr && doc->dirty()) || hotCues[(size_t)deck].dirty() || loops[(size_t)deck].dirty()
               || trackPages.dirty(deck);
    }
    bool liveUnsaved() const { return unsavedOn(session.transport().selected()); }
    // A deck not shown whose edits are not saved; -1: none.
    int parkedUnsaved() const
    {
        for (int deck = 0; deck < DeckEngine::decks; ++deck)
            if (deck != session.transport().selected() && unsavedOn(deck))
                return deck;
        return -1;
    }

    // Every deck's unsaved edits, each shown and asked about in turn; then `then`.
    void afterAllUnsavedEdits(std::function<void()> then)
    {
        juce::Component::SafePointer<Content> self(this);
        afterUnsavedEdits([self, then] {
            auto* content = self.getComponent();
            if (content == nullptr)
                return;
            const auto other = content->parkedUnsaved();
            if (other < 0)
                return then();
            content->selectDeck(other);
            content->afterAllUnsavedEdits(then);
        });
    }

    // An original-only track has nothing events could be saved into (decided: read-only editor).
    bool readOnly() const
    {
        const auto track = session.track();
        return track != nullptr && track->originalOnly();
    }

    void refuseReadOnly() { showStatus(readOnlyText); }

    // Every unsaved edit of the shown track: the events and hot cues, then the STEM and GRID pages' (TrackPages).
    bool saveEdits()
    {
        if (readOnly())
        {
            refuseReadOnly();
            return false;
        }
        trackPages.commitTyping();
        const auto deck = (size_t)session.transport().selected();
        const auto events = document != nullptr && (document->dirty() || hotCues[deck].dirty() || loops[deck].dirty());
        const auto fields = trackPages.dirty();
        if (!events && !fields)
            return false;
        return (!events || saveEventEdits()) && (!fields || saveTrackEdits());
    }

    bool saveEventEdits()
    {
        auto& hot = hotCues[(size_t)session.transport().selected()];
        auto& deckLoops = loops[(size_t)session.transport().selected()];
        if (rec != nullptr)
            rec->release();
        // The pads and their loops go together: a loop takes its cue's name and colour.
        const auto pads = hot.dirty() || deckLoops.dirty();
        const auto saved = saveEvents(saveBase, document->events(), pads ? &hot : nullptr, pads ? &deckLoops : nullptr);
        if (!saved.ok())
        {
            showProblem(saved.error);
            return false;
        }
        saveBase.stamp = saved.stamp;
        document->markSaved();
        hot.markSaved();
        deckLoops.markSaved();
        showProblem({});
        showStatus("Saved " + saveBase.file.getFileName()
                   + ": events, hot cues and loops written, audio and attachments copied unchanged");
        return true;
    }

    // "Fold sidecar into file": only after the confirmation, which says what happens.
    void foldSidecar()
    {
        if (document == nullptr || saveBase.sidecar.state != RigSidecar::State::applied)
            return;
        if (rec != nullptr)
            rec->release();
        juce::Component::SafePointer<Content> self(this);
        owner.askToFold(foldQuestion(saveBase), [self](bool fold) {
            if (auto* content = self.getComponent(); content != nullptr && fold)
                content->foldNow();
        });
    }

    void foldNow()
    {
        if (document == nullptr || saveBase.sidecar.state != RigSidecar::State::applied)
            return;
        auto& hot = hotCues[(size_t)session.transport().selected()];
        auto& deckLoops = loops[(size_t)session.transport().selected()];
        const auto pads = hot.dirty() || deckLoops.dirty();
        const auto folded = ::foldSidecar(saveBase, document->events(), {}, pads ? &hot : nullptr, pads ? &deckLoops : nullptr);
        if (!folded.ok())
            return showProblem(folded.error);
        // The file is the whole truth now: from here a save goes into it.
        saveBase.stamp = folded.stamp;
        saveBase.sidecar = {};
        trackNote = {};
        transport.setFoldShown(false);
        document->markSaved();
        hot.markSaved();
        deckLoops.markSaved();
        showProblem({});
        showStatus("Folded the rig's sidecar into " + saveBase.file.getFileName() + "; the sidecar was set aside as "
                   + folded.setAside.getFullPathName() + " (nothing deleted)");
    }

    // Into the selected deck. `note` goes beside the status once the file is open: what a drop left out.
    void openFile(const juce::File& file, const juce::String& note = {})
    {
        openFileInto(session.transport().selected(), file, note);
    }

    // ---- Load Lock: every load of the DJ's passes loadInto (the Auto-DJ's openStemsInto does not) -------------

    // One load uses SHIFT's latch up, whether it was needed or not.
    void openFileInto(int deck, const juce::File& file, const juce::String& note = {})
    {
        loadInto(deck, file, note, shiftKey.state().take(juce::ModifierKeys::currentModifiers.isShiftDown()));
    }

    // Refused, it leaves everything as it is: the selected deck, the unsaved edits and their question.
    void loadInto(int deck, const juce::File& file, const juce::String& note, bool shift)
    {
        if (!loadAllowedOrSaid(deck, shift))
            return;
        selectDeck(deck);
        afterUnsavedEdits([this, file, note, shift] { openFileNow(file, note, shift); });
    }

    bool loadAllowed(int deck, bool shift)
    {
        return loadlock::allows(session.decks().deck(deck).player().isPlaying(), store.get().loadLock, shift);
    }

    bool loadAllowedOrSaid(int deck, bool shift)
    {
        const auto allowed = loadAllowed(deck, shift);
        if (!allowed)
            showStatus("Deck " + deckLetter(deck) + " plays: SHIFT + LOAD loads anyway");
        return allowed;
    }

    static juce::String deckLetter(int deck) { return deck == 0 ? "A" : "B"; }

    void openFileNow(const juce::File& file, const juce::String& note, bool shift)
    {
        showStatus("Opening " + file.getFileName());
        const auto deck = session.transport().selected();
        session.openInto(deck, file, [this, deck, file, note](const juce::String& error) {
            if (error.isNotEmpty())
                return showProblem(file.getFileName() + ": " + error);
            selectDeck(deck); // a finished load shows its deck
            showTrack(session.track());
            transport.setMode(session.mode());
            const auto& track = *session.track();
            showProblem(note);
            if (track.originalOnly())
                return showStatus("Original only: " + track.file.getFileName() + " (no stems, grid or events; read-only)"
                                  + (track.separable ? juce::String() : "; not separable: " + track.notSeparable));
            // The deck bar names the file; the status line only reports actions (mockup tunes-edit-3d).
            showStatus({});
            if (track.open.status == a3t::Status::damaged || !track.waveform)
                showProblem(juce::String(track.open.status == a3t::Status::damaged ? "a3t.json unreadable (damaged)" : "")
                            + (track.open.status == a3t::Status::damaged && !track.waveform ? "; " : "")
                            + (track.waveform ? "" : "no waveform"));
        }, [this, deck, shift] { return loadAllowedOrSaid(deck, shift); }); // PLAY may have come while it was read
    }

    void showTrack(std::shared_ptr<const LoadedTrack> track)
    {
        strip.setTrack(track);
        strip.setMode(session.mode());
        showEvents(*track);
        showDeckViews(track);
    }

    // A track (the selected deck's) and the shown document in the strip, the editor and the transport.
    void showDeckViews(const std::shared_ptr<const LoadedTrack>& track)
    {
        strip.setTrack(track);
        showHotCues(session.transport().selected());
        if (track == nullptr)
        {
            panel.setDocument(nullptr, false);
            transport.setEnabledForTrack(false);
            transport.setFoldShown(false);
            enableShots();
            editorDirections.clear();
            for (auto* viewer : viewers)
            {
                viewer->setDirections({});
                viewer->setTrail({});
            }
            refreshBar();
            refreshTransport();
            return;
        }
        strip.setMode(session.mode());
        transport.setEnabledForTrack(true);
        transport.setStemsAvailable(track->hasStems());
        transport.setOriginalAvailable(track->hasOriginal());
        transport.setMode(session.mode());
        transport.setFoldShown(saveBase.sidecar.state == RigSidecar::State::applied);
        enableShots();
        const auto& data = track->open.data;
        panel.setDocument(document.get(), beatToSeconds(data, 0.0).has_value());
        panel.setBeatsPerBar(data.analysis.grid ? data.analysis.grid->beatsPerBar : 4);
        armRecForPage();
        if (document != nullptr)
        {
            strip.setEvents(document->events());
            strip.setSelectedEvent(document->selected());
        }
        showProblem({});
        refreshEditor();
        refreshBar();
        refreshTransport();
    }

    // The deck the views work on: the shown one's editor is parked (its document, publisher, REC
    // and save state, its edits kept), the other's taken out; nothing is published again, so the
    // decks play on undisturbed.
    void selectDeck(int deck)
    {
        const auto now = session.transport().selected();
        if (deck == now || deck < 0 || deck >= DeckEngine::decks)
            return;
        if (rec != nullptr)
            rec->release();
        stopListening(); // the listen loop is this deck's: nothing could end it once the other is shown
        deckStem[(size_t)now] = panel.selectedStem();
        park(parked[(size_t)now]);
        session.transport().select(deck);
        unpark(parked[(size_t)deck]);
        panel.setSelectedStem(deckStem[(size_t)deck]);
        trackPages.selectDeck(deck);
        for (int d = 0; d < DeckEngine::decks; ++d)
            headers[(size_t)d]->setSelected(d == deck);
        showDeckViews(session.track());
        showDeckParts();
        resized();
    }

    void park(ParkedEditor& into)
    {
        into.document = std::move(document);
        into.publisher = std::move(publisher);
        into.rec = std::move(rec);
        into.saveBase = saveBase;
        into.stemCount = stemCount;
        into.trackNote = trackNote;
    }

    void unpark(ParkedEditor& from)
    {
        document = std::move(from.document);
        publisher = std::move(from.publisher);
        rec = std::move(from.rec);
        saveBase = from.saveBase;
        stemCount = from.stemCount;
        trackNote = from.trackNote;
    }

    // A jump the hand did not make in a view (a cue): every view that shows the deck's playhead follows it again, at
    // its fixed place, instead of keeping the distance a wheel scroll had left. The edit strip and the track pages
    // show the selected deck.
    void recentreViews(int deck)
    {
        dualStrips[(size_t)deck].recentre();
        if (deck != session.transport().selected())
            return;
        strip.recentre();
        trackPages.gridPage().view().recentre();
        trackPages.cuePage().view().recentre();
    }

    // A hot cue pad of `deck`, shown or not: an empty pad sets a cue at the playhead (on the grid's
    // nearest beat with QUANTIZE); a set one goes there and plays at once, also from a stop. Only
    // that deck moves.
    void pressHotCue(int deck, int pad)
    {
        const auto track = session.trackOf(deck);
        if (track == nullptr)
            return;
        if (track->originalOnly())
            return refuseReadOnly();
        auto& player = session.decks().deck(deck).player();
        const auto grid = player.getBeatGrid();
        const auto at = hotcues::cueTime(player.getPosition(), {grid.bpm, grid.firstBeat}, quantize.shotsOnBeat());
        // SHIFT (the header's SHIFT key or the keyboard's Shift) and a pad deletes that cue: the DELETE key's job.
        if (shiftKey.state().take(juce::ModifierKeys::currentModifiers.isShiftDown()))
            hotCues[(size_t)deck].setDeleteArmed(true);
        const auto press = cueloops::press(hotCues[(size_t)deck], loops[(size_t)deck], pad, at, player.getLength());
        const auto letter = HotCues::letter(pad);
        if (press.action == HotCues::Action::jump)
        {
            if (press.loopStarted)
                putLoopIntoPlayer(deck, true);
            else
            {
                if (press.loopEnded)
                    player.clearLoop();
                DeckTransport::seekPlayerToSeconds(player, press.seconds);
            }
            recentreViews(deck);
            deckCommands.start(deck);
        }
        if (press.action == HotCues::Action::set)
            showStatus(press.loopStored ? "Loop stored on hot cue " + letter + " (in at " + DeckHeader::clock(press.seconds) + ")"
                                        : "Hot cue " + letter + " set at " + DeckHeader::clock(press.seconds));
        if (press.action == HotCues::Action::deleted)
            showStatus("Hot cue " + letter + " deleted");
        showHotCues(deck);
        refreshTransport();
    }

    // SHIFT as the keys show it: the header's latch or the keyboard's.
    bool shiftOn()
    {
        return shiftKey.state().latched() || juce::ModifierKeys::currentModifiers.isShiftDown();
    }

    // A deck whose loops can be played: loaded, with stems.
    bool loopable(int deck) const
    {
        const auto track = session.trackOf(deck);
        return track != nullptr && !track->originalOnly();
    }

    static hotcues::Grid gridOf(const StemDeckPlayer& player)
    {
        const auto grid = player.getBeatGrid();
        return grid.isValid() ? hotcues::Grid{grid.bpm, grid.firstBeat} : hotcues::Grid{};
    }

    // The deck's loop model into its player, never by setLoop: the model has quantised it already, and the player's
    // own QUANTIZE could put it elsewhere. `fromIn`: the playhead goes to the loop's in (a start, a reloop); else (an
    // edit of the running loop) only when it lies before it, and it keeps its place in the beat.
    void putLoopIntoPlayer(int deck, bool fromIn)
    {
        auto& player = session.decks().deck(deck).player();
        const auto& model = loops[(size_t)deck];
        if (!model.running() || !model.current())
        {
            if (player.hasLoop())
                player.clearLoop();
            return;
        }
        const auto range = *model.current();
        if (fromIn || player.getPosition() < range.in)
            player.restoreLoop(range.in, range.out);
        else
            player.resizeLoop(range.in, range.out);
    }

    // The model's loop as the player's, the playhead where it is: before the loop it plays into it.
    void loopInPlace(int deck)
    {
        if (const auto range = loops[(size_t)deck].current())
            session.decks().deck(deck).player().resizeLoop(range->in, range->out);
    }

    // BEAT JUMP: the playhead of `deck`, playing or not, by the size's whole beats; a running loop goes along.
    void beatJump(int deck, beatjump::Direction direction)
    {
        auto& player = session.decks().deck(deck).player();
        const auto bpm = gridOf(player).bpm;
        if (session.trackOf(deck) == nullptr || bpm <= 0.0)
            return showStatus("BEAT JUMP needs a track with a beat grid");
        if (deck == session.transport().selected())
            stopListening(); // its loop would hold the playhead back
        auto& model = loops[(size_t)deck];
        beatjump::Place place{player.getPosition(), player.getLength(), bpm, {}};
        if (model.running() && model.current())
            place.loop = beatjump::Place::Loop{model.current()->in, model.current()->out};
        const auto shift = beatjump::shiftSeconds(place, direction, store.get().jumpBeats);
        if (!shift)
            return showStatus("No BEAT JUMP: " + juce::String(place.loop ? "the loop" : "it") + " would go "
                              + (direction == beatjump::Direction::back ? "before the track's start" : "past the track's end"));
        // The loop first going forward, the playhead first going back: in between it is never behind the loop's end, where
        // the audio thread would fold it.
        const auto loopMoved = model.moveCurrent(*shift, place.length);
        if (loopMoved && *shift > 0.0)
            loopInPlace(deck);
        DeckTransport::seekPlayerToSeconds(player, std::max(0.0, place.position + *shift));
        if (loopMoved && *shift < 0.0)
            loopInPlace(deck);
        if (loopMoved)
            showLoops(deck);
        recentreViews(deck);
        refreshTransport();
    }

    void setJumpBeats(int beats)
    {
        store.update([beats](Settings& s) { s.jumpBeats = beats; });
        showHeaders();
    }

    // LIVE's IN: the next loop's start at the playhead, on the grid's nearest beat with QUANTIZE.
    void pressLoopIn(int deck)
    {
        if (!loopable(deck))
            return;
        const auto& player = session.decks().deck(deck).player();
        const auto at = hotcues::cueTime(player.getPosition(), gridOf(player), quantize.shotsOnBeat());
        loops[(size_t)deck].markIn(at);
        showStatus("Loop in at " + DeckHeader::clock(at));
        showLoops(deck);
    }

    // LIVE's OUT: the loop's end at the playhead; the loop runs from its in.
    void pressLoopOut(int deck)
    {
        if (!loopable(deck))
            return;
        const auto& player = session.decks().deck(deck).player();
        auto& model = loops[(size_t)deck];
        const auto result = model.markOut(player.getPosition(), gridOf(player), quantize.shotsOnBeat(), player.getLength());
        if (result == LoopModel::Out::noIn)
            return showStatus("OUT: press IN first");
        if (result == LoopModel::Out::tooShort)
            return showStatus("OUT not taken: it lies before IN");
        putLoopIntoPlayer(deck, true);
        showStatus("Loop " + loopLengthText(deck, *model.current()) + " from " + DeckHeader::clock(model.current()->in));
        showLoops(deck);
    }

    // LIVE's LOOP: a running loop ends (the playhead goes on), a stored one runs again from its in (reloop).
    void pressLoop(int deck)
    {
        if (!loopable(deck))
            return;
        const auto toggled = loops[(size_t)deck].toggle();
        if (toggled == LoopModel::Toggle::none)
            return showStatus("LOOP: no loop yet (IN, then OUT)");
        putLoopIntoPlayer(deck, true);
        showStatus(toggled == LoopModel::Toggle::ended ? juce::String("Loop off") : juce::String("Reloop"));
        showLoops(deck);
    }

    // The beat loop: the size's beats from the playhead (the grid's nearest beat with QUANTIZE), nothing jumps. While a
    // loop runs that one gets the length, from its in; it has it already: it ends.
    void beatLoop(int deck)
    {
        if (!loopable(deck))
            return;
        auto& player = session.decks().deck(deck).player();
        const auto grid = gridOf(player);
        if (grid.bpm <= 0.0)
            return showStatus("A loop in beats needs a track with a beat grid");
        if (deck == session.transport().selected())
            stopListening();
        auto& model = loops[(size_t)deck];
        const auto beats = store.get().loopBeats;
        if (isLoopSize(model.runningBeats(grid), beats))
            return pressLoop(deck);
        if (model.running())
            return loopResized(deck, model.setCurrentBeats(beats, grid, player.getLength()));
        const auto at = hotcues::cueTime(player.getPosition(), grid, quantize.shotsOnBeat());
        loopResized(deck, model.startBeats(at, beats, grid, player.getLength()) ? LoopModel::Resize::done
                                                                                 : LoopModel::Resize::pastEnd);
    }

    // ÷2 and ×2 of the running loop, from its in.
    void scaleLoop(int deck, double factor)
    {
        if (!loopable(deck))
            return;
        if (deck == session.transport().selected())
            stopListening();
        const auto& player = session.decks().deck(deck).player();
        loopResized(deck, loops[(size_t)deck].scaleCurrent(factor, gridOf(player), player.getLength()));
    }

    void loopResized(int deck, LoopModel::Resize result)
    {
        const auto& model = loops[(size_t)deck];
        switch (result)
        {
            case LoopModel::Resize::none: return showStatus("Half or double: no loop runs");
            case LoopModel::Resize::tooShort: return showStatus("A loop is at least 1/4 BEAT long");
            case LoopModel::Resize::pastEnd: return showStatus("Not looped: it would go past the track's end");
            case LoopModel::Resize::done: break;
        }
        loopInPlace(deck);
        showStatus("Loop " + loopLengthText(deck, *model.current()) + " from " + DeckHeader::clock(model.current()->in));
        showLoops(deck);
    }

    static bool isLoopSize(std::optional<double> beats, int size)
    {
        constexpr double tolerance = 1e-3; // beats: a loop from a file is rounded
        return beats && std::abs(*beats - size) < tolerance;
    }

    void setLoopBeats(int beats)
    {
        store.update([beats](Settings& s) { s.loopBeats = beats; });
        showHeaders();
    }

    // The tile's LOOP, IN and OUT: with SHIFT the beat loop, half and double.
    void loopKeyPressed(int deck, void (Content::*plain)(int), const std::function<void()>& shifted)
    {
        if (shiftKey.state().take(juce::ModifierKeys::currentModifiers.isShiftDown()))
            shifted();
        else
            (this->*plain)(deck);
        showLoopKeys(deck);
    }

    juce::String loopLengthText(int deck, LoopModel::Range range)
    {
        const auto grid = gridOf(session.decks().deck(deck).player());
        if (grid.bpm <= 0.0)
            return juce::String(range.length(), 2) + " s";
        return cueloops::beatsText(range.length() * grid.bpm / 60.0);
    }

    // What shows the deck's loops: its pads and strips (the cues), its LOOP, IN and OUT.
    void showLoops(int deck)
    {
        showHotCues(deck);
    }

    void showLoopKeys(int deck)
    {
        const auto& model = loops[(size_t)deck];
        const auto grid = gridOf(session.decks().deck(deck).player());
        const auto beats = store.get().loopBeats;
        tempoRows[(size_t)deck]->showLoop({loopable(deck), model.running(), model.markedIn().has_value(),
                                           model.current().has_value(), grid.bpm > 0.0, shiftOn(), beats,
                                           isLoopSize(model.runningBeats(grid), beats)});
    }

    void toggleHotCueDelete(int deck)
    {
        if (session.trackOf(deck) == nullptr)
            return;
        hotCues[(size_t)deck].toggleDelete();
        showHotCues(deck);
    }

    // Alt+1..8: the selected deck's pads A-H; Alt+Delete: its DELETE. (ShotKeys leaves Alt alone.)
    bool hotCueKey(const juce::KeyPress& key)
    {
        if (dynamic_cast<juce::TextEditor*>(juce::Component::getCurrentlyFocusedComponent()) != nullptr)
            return false;
        const auto deck = session.transport().selected();
        const auto code = key.getKeyCode();
        if (code >= '1' && code < '1' + HotCues::pads)
            pressHotCue(deck, code - '1');
        else if (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey)
            toggleHotCueDelete(deck);
        else
            return false;
        return true;
    }

    // The deck's pads, and the cue flags and lines of its strips: the shown deck's editing strip and
    // the dual view's strip and overview of the deck.
    void showHotCues(int deck)
    {
        const auto track = session.trackOf(deck);
        padRows[(size_t)deck]->show(hotCues[(size_t)deck], track != nullptr && !track->originalOnly());
        showLoopKeys(deck);
        trackPages.padsChanged();
        if (track == nullptr)
            return;
        const auto cues = hotCues[(size_t)deck].mergedInto(track->open.data.cues);
        const auto shownLoops = cueloops::shown(hotCues[(size_t)deck], loops[(size_t)deck]);
        if (deck == session.transport().selected())
        {
            strip.setCues(cues);
            strip.setLoops(shownLoops);
        }
        dualStrips[(size_t)deck].setCues(cues);
        dualStrips[(size_t)deck].setLoops(shownLoops);
        overviews[(size_t)deck].setCues(cues);
        overviews[(size_t)deck].setLoops(shownLoops);
    }

    static decktime::Deck timeOf(const StemDeckPlayer& player)
    {
        return {player.getPosition(), player.getLength(), player.getSpeed(), player.isPlaying(), player.hasLoop()};
    }

    // Which time stands large, for both decks and for the next start.
    void swapTimes()
    {
        store.update([](Settings& s) { s.timeMode = decktime::other(s.timeMode); });
        showHeaders();
    }

    void showHeaders()
    {
        DeckLoads loads;
        for (int d = 0; d < DeckEngine::decks; ++d)
        {
            if (const auto loaded = session.trackOf(d))
                loads.set(d, loaded->file);
            const auto& host = session.decks().deck(d);
            const auto& player = host.player();
            const auto track = session.trackOf(d);
            DeckHeader::Shown shown;
            shown.loaded = track != nullptr;
            if (track != nullptr)
            {
                const auto& title = track->open.data.track.title;
                shown.title = title.isNotEmpty() ? title : track->file.getFileNameWithoutExtension();
            }
            shown.seconds = player.getPosition();
            shown.lengthSeconds = player.getLength();
            shown.playing = deckCommands.playing(d);
            const auto time = timeOf(player);
            shown.remainingSeconds = decktime::remaining(time);
            shown.timeMode = store.get().timeMode;
            const auto grid = player.getBeatGrid();
            if (grid.isValid())
                shown.bpm = grid.bpm * player.getSpeed();
            if (track != nullptr)
                shown.beat = secondsToBeat(track->open.data, shown.seconds);
            shown.tempoChange = tempoRows[(size_t)d]->percentReadout();
            headers[(size_t)d]->show(shown);
            tempoRows[(size_t)d]->showTransport(shown.loaded, shown.playing);
            jumpTiles[(size_t)d]->show({shown.loaded && grid.isValid(), store.get().jumpBeats});
            showLoopKeys(d);
            auto lamps = deckCommands.lamps(d, DeckSync::nowSeconds());
            lamps.loadLocked = !loadAllowed(d, shiftOn());
            lamps.end = decktime::warningFor(time, store.get().endLimits);
            overviews[(size_t)d].setEndEdge(lamps.endBlinks() && lamps.beatOn);
            headers[(size_t)d]->showLamps(lamps);
            tempoRows[(size_t)d]->showLamps(lamps);
            // The player let the loop go on its own (a new set by CONTINUE, a load): the model follows it.
            if (loops[(size_t)d].running() && !player.hasLoop() && loops[(size_t)d].end())
                showLoops(d);
            padRows[(size_t)d]->show(hotCues[(size_t)d], track != nullptr && !track->originalOnly());
        }
        library.setDeckLoads(loads);
        showNavKeys();
    }

    // The editor of a track new on `deck`, shown or not, and the deck's hot cues and loops from its file; the last
    // track's go with their edits.
    ParkedEditor editorFor(int deck, const LoadedTrack& track)
    {
        ParkedEditor editor;
        editor.saveBase = saveBaseOf(track);
        editor.trackNote = track.sidecar.note;
        editor.stemCount = track.stemCount();
        editor.document = std::make_unique<EventDocument>(track.events);
        hotCues[(size_t)deck] = HotCues(track.open.data.cues);
        loops[(size_t)deck] = LoopModel(track.open.data.loops);
        cueloops::adoptLoopStarts(hotCues[(size_t)deck], loops[(size_t)deck]);
        session.decks().deck(deck).player().clearLoop(); // the last track's loop is not this one's
        // Every edit, undo and redo of the document reaches the deck's one-shot engine (a REC gesture
        // at the timer), as the track's events: none of the last track's shots fires on this one.
        editor.publisher = publisherFor(session.decks().deck(deck), *editor.document);
        editor.rec = std::make_unique<SphereRec>(*editor.document);
        editor.rec->setSnap(quantize.pathSnap());
        return editor;
    }

    // A new document for the track's events; the last one's edits are dropped (saving is plan 6b).
    void showEvents(const LoadedTrack& track)
    {
        listening = false; // the last track's loop went with it
        rec.reset();
        publisher.reset();
        auto editor = editorFor(session.transport().selected(), track);
        unpark(editor);
        transport.setFoldShown(track.sidecar.state == RigSidecar::State::applied);
        showProblem({});
        const auto& data = track.open.data;
        panel.setDocument(document.get(), beatToSeconds(data, 0.0).has_value());
        panel.setBeatsPerBar(data.analysis.grid ? data.analysis.grid->beatsPerBar : 4);
        armRecForPage();
        strip.setEvents(document->events());
        trackPages.setTrack(session.transport().selected(), session.track());
        refreshEditor();
    }

    // A track the Auto-DJ loaded: into the views when its deck is the shown one, else into the deck's parked editor.
    // Neither the shown deck nor the library's selection moves, and nothing is asked.
    void loadedByAutoDj(int deck)
    {
        const auto track = session.trackOf(deck);
        if (deck == session.transport().selected())
            showTrack(track);
        else
        {
            auto& editor = parked[(size_t)deck];
            editor.rec.reset();
            editor.publisher.reset(); // before the document it listens to
            editor = editorFor(deck, *track);
            trackPages.setTrack(deck, track);
            enableShots();
            showHotCues(deck);
        }
        refreshTempoRows(); // the new track's 0 % now, not after SYNC set its tempo
        showHeaders();
    }

    // The viewers at the playhead and the selection, after any change of either; on the PLAY tab the dual
    // view's strips, overviews and blobs.
    void refreshEditor()
    {
        if (dualPage())
            return refreshDual();
        if (document == nullptr)
            return;
        // While the deck plays, the poses its spatial engine plays (the panning, the live shots too); stopped, the
        // events' at the playhead, so an edit shows at once.
        const auto deck = session.transport().selected();
        dualview::DeckInput shown{&document->events(), stemCount, playheadBeat};
        if (session.decks().deck(deck).player().isPlaying())
            shown.played = playedPoses(deck);
        shown.laneWidths = laneWidths(deck);
        editorDirections = dualview::directionsFor(shown);
        // Every viewer shows all four stems in full (2026-12-18) and the selected event's path; the editor's stem
        // (plan 11, Task 5.5) is the strip's, its markers outlined.
        const auto stem = panel.selectedStem();
        showLaneWidths(deck);
        const auto trail = selectedTrail();
        for (auto* viewer : viewers)
        {
            viewer->setDirections(editorDirections);
            viewer->setSelectedStem(-1);
            viewer->setTrail(trail);
        }
        strip.setSelectedStem(stem);
        showEditBars();
    }

    // ---- the EDIT page's bars (mockup tunes-edit-3d) ----------------------------------------------

    // 3D is armed whenever the 3D editor is shown (no REC key): TOP and SIDE record positions.
    void armRecForPage()
    {
        panel.setRecArmed(!dualPage() && !readOnly());
    }

    const a3t::Event* selectedEvent() const
    {
        if (document == nullptr || document->selected() < 0)
            return nullptr;
        return &document->events()[(size_t)document->selected()];
    }

    // EDIT's bars and tiles, shown with the page.
    std::vector<juce::Component*> editBars()
    {
        return {&eventTile, &startTile, &lengthTile, &shotSettings, &widthTile, &nextTile, &listenKey,
                &navKeys[0][0], &navKeys[0][1], &navKeys[1][0], &navKeys[1][1]};
    }

    // The workflow row from the document and its selection.
    void showEditBars()
    {
        const auto* event = selectedEvent();
        const auto writable = document != nullptr && !readOnly();
        const auto canAdd = writable && panel.canAdd();
        const auto accent = palette::stem(panel.selectedStem());
        EventTile::Shown tile;
        tile.accent = accent;
        tile.canAdd = canAdd;
        tile.canEdit = writable && panel.canEdit();
        tile.canInvert = event != nullptr && event->type == a3t::EventType::shot;
        tile.good = event != nullptr && event->good;
        tile.canUndo = canAdd && document->canUndo();
        tile.canRedo = canAdd && document->canRedo();
        if (event != nullptr)
        {
            const auto dot = juce::String::fromUTF8(" \xc2\xb7 ");
            tile.status = "Stem " + juce::String(event->stem + 1) + dot + EventTile::kindWord(event->type) + dot
                          + editflow::barText(event->beat, beatsPerBarShown());
            tile.stem = palette::stem(event->stem);
        }
        eventTile.show(tile);
        startTile.show(startShown(accent, tile.canEdit));
        shotSettings.show(settingsShown(tile.canEdit, canAdd));
        lengthTile.show(lengthShown(shotSettings.shown()));
        widthTile.show(widthShown(tile.canEdit));
        nextTile.show(nextShown());
        listenKey.setEnabled(listening || event != nullptr);
    }

    // START POSITION: the selected stem's start at the selected event. A position event's start is its own; a shot's
    // is where the stem stands at its beat (set through the position there); a width's is shown only.
    StartTile::Shown startShown(juce::Colour accent, bool canEdit) const
    {
        StartTile::Shown shown;
        shown.accent = accent;
        shown.stem = panel.selectedStem();
        if (document == nullptr)
            return shown;
        const auto* event = selectedEvent();
        const auto beat = event != nullptr ? event->beat : playheadBeat.value_or(0.0);
        const auto pose = a3t::poseAt(document->events(), shown.stem, beat, {});
        shown.azimuth = event != nullptr && event->type == a3t::EventType::setpos ? event->azimuth : pose.azimuth;
        shown.elevation = event != nullptr && event->type == a3t::EventType::setpos ? event->elevation : pose.elevation;
        shown.editable = canEdit && event != nullptr
                         && (event->type == a3t::EventType::setpos || event->type == a3t::EventType::shot);
        return shown;
    }

    NextTile::Shown nextShown() const
    {
        NextTile::Shown shown;
        const auto count = document != nullptr ? (int)document->events().size() : 0;
        const auto selected = document != nullptr ? document->selected() : -1;
        shown.count = editflow::countText(selected, count);
        const auto next = editflow::step(selected, count, true);
        const auto prev = editflow::step(selected, count, false);
        shown.canNext = next >= 0 && next != selected;
        shown.canPrev = prev >= 0 && prev != selected;
        if (shown.canNext)
        {
            const auto& event = document->events()[(size_t)next];
            shown.next = "next: Stem " + juce::String(event.stem + 1) + juce::String::fromUTF8(" \xc2\xb7 ")
                         + editflow::barText(event.beat, beatsPerBarShown());
        }
        return shown;
    }

    // The selected shot when it is a shot: what the settings tiles edit; null: they edit the defaults.
    const a3t::Event* selectedShot() const
    {
        const auto* event = selectedEvent();
        return event != nullptr && event->type == a3t::EventType::shot ? event : nullptr;
    }

    // The settings tiles: the selected shot's values, else the defaults for the next new shot (NEW), each with its
    // curve and the height pots' values in force, from the stem's pose where the shot starts.
    ShotSettings::Shown settingsShown(bool canEdit, bool canAdd) const
    {
        ShotSettings::Shown shown;
        const auto* shot = selectedShot();
        auto values = shot != nullptr ? *shot : shotDefaults.appliedTo({});
        if (shot == nullptr)
        {
            values.stem = panel.selectedStem();
            values.beat = playheadBeat.value_or(0.0);
        }
        shown.shape = values.shape;
        shown.bars = values.bars;
        shown.speed = values.speed;
        shown.reversed = values.reversed;
        shown.elevBase = values.elevBase;
        shown.elevDepth = values.elevDepth;
        shown.elevRate = values.elevRate;
        shown.elevInvert = values.elevInvert;
        if (shot != nullptr)
            shown.seed = shot->seed;
        shown.isNew = shot == nullptr;
        shown.enabled = shot != nullptr ? canEdit : canAdd;
        shown.accent = palette::stem(values.stem);
        const auto perBar = beatsPerBarShown();
        if (shot != nullptr)
            shown.lengthFoot = "ends " + editflow::barText(editflow::endBeat(*shot, perBar), perBar);
        return shown;
    }

    // LENGTH: what the shot's other tiles show, its length and where it ends.
    static LengthTile::Shown lengthShown(const ShotSettings::Shown& settings)
    {
        LengthTile::Shown shown;
        shown.bars = settings.bars;
        shown.foot = settings.lengthFoot;
        shown.accent = settings.accent;
        shown.isNew = settings.isNew;
        shown.enabled = settings.enabled;
        return shown;
    }

    // WIDTH: the selected shot's own width and where it ends, else its lane's live width (not saved with the file).
    WidthTile::Shown widthShown(bool canEdit)
    {
        WidthTile::Shown shown;
        const auto* shot = selectedShot();
        const auto stem = shot != nullptr ? shot->stem : panel.selectedStem();
        shown.accent = palette::stem(stem);
        shown.degrees = laneDefault(session.transport().selected(), stem).width;
        shown.foot = "lane W, not saved";
        if (shot == nullptr)
            return shown;
        shown.enabled = canEdit;
        if (const auto* own = widthpair::widthOf(*document, *shot))
        {
            const auto perBar = beatsPerBarShown();
            shown.own = true;
            shown.degrees = own->width;
            shown.foot = "to " + editflow::barText(editflow::endBeat(*shot, perBar), perBar);
        }
        return shown;
    }

    // An AZIMUTH or ELEVATION key: the selected shot takes its fields as one undo step, each through the panel as a
    // pot or key always wrote it; with no shot selected the defaults take them (no edit).
    void settingsFields(const ShotFields& fields)
    {
        if (selectedShot() == nullptr)
        {
            applyFields(fields, shotDefaults);
            return showEditBars();
        }
        document->beginGroup();
        if (fields.shape)
            panel.chooseShape(*fields.shape);
        if (fields.reversed)
            panel.pressShotKey(*fields.reversed ? stemevents::ShotKey::reverse : stemevents::ShotKey::forward);
        if (fields.speed)
            panel.chooseSpeed(*fields.speed);
        if (fields.elevBase)
            panel.chooseElevationBase(*fields.elevBase);
        if (fields.elevDepth)
            panel.chooseElevationDepth(*fields.elevDepth);
        if (fields.elevRate)
            panel.chooseElevationRate(*fields.elevRate);
        if (fields.elevInvert)
            panel.chooseElevationInvert(*fields.elevInvert);
        document->endGroup();
    }

    // The RATE pot: the selected shot changes (one undo step), or the defaults do (no edit).
    void settingsRate(std::optional<a3t::NoteValue> rate)
    {
        if (selectedShot() != nullptr)
            return panel.chooseElevationRate(rate);
        shotDefaults.elevRate = rate;
        showEditBars();
    }

    // A workflow tile press went through the panel: a refusal goes to the status line, else what it did.
    void reportEdit(const juce::String& done)
    {
        if (panel.notice().isNotEmpty())
            return showProblem(panel.notice());
        showProblem({});
        showStatus(done);
    }

    // + NEW: a shot with the defaults on the editor's stem at the playhead (on the beat while QUANTIZE is on), at the
    // pose the stem has there. Selected, as the deck selects what it places. The editor makes no other kind
    // (2026-12-18); position and width events a file brings stay editable.
    void addShot()
    {
        if (readOnly())
            return refuseReadOnly();
        if (document == nullptr || !panel.canAdd())
            return;
        if (!playheadBeat)
            return showProblem("No playhead beat to add at");
        a3t::Event event;
        event.type = a3t::EventType::shot;
        event.stem = panel.selectedStem();
        event.beat = quantize.placeBeat(*playheadBeat);
        event.origin = a3t::Origin::hand;
        const auto pose = a3t::poseAt(document->events(), event.stem, event.beat, {});
        event.azimuth = pose.azimuth;
        event.elevation = pose.elevation;
        event.width = pose.width;
        event.seed = (std::uint64_t)juce::Random::getSystemRandom().nextInt64();
        event = shotDefaults.appliedTo(event);
        const auto result = document->insertEvent(event);
        if (!result.ok())
            return showProblem(juce::String(result.error));
        document->select(result.index);
        panel.refresh();
        if (panel.onEdited)
            panel.onEdited();
        reportEdit(panel.shownText(EventPanel::Field::header) + " added");
    }

    void moveEvent(EventTile::Move move)
    {
        const auto perBar = (double)beatsPerBarShown();
        const auto beats = move == EventTile::Move::barBack      ? -perBar
                           : move == EventTile::Move::barForward ? perBar
                           : move == EventTile::Move::beatBack   ? -1.0
                                                                 : 1.0;
        withWidthPair([this, beats] { panel.nudge(beats); });
        reportEdit(selectedEvent() != nullptr ? "Moved to " + panel.shownText(EventPanel::Field::bar) : juce::String());
    }

    // The handles on the EDIT lanes' blocks (EventDrag.h): wherever the panel could edit the event once it is selected.
    void wireEventHandles()
    {
        strip.canDragEvent = [this](int index) {
            return document != nullptr && !readOnly() && panel.canAdd() && index >= 0
                   && index < (int)document->events().size()
                   && document->events()[(size_t)index].type != a3t::EventType::unknown;
        };
        strip.onEventDragged = [this](int index, eventdrag::Zone zone, eventdrag::Span span) {
            dragEvent(index, zone, span);
        };
    }

    // A block's handle let go: the MOVE keys' nudge and LENGTH's bars, as one undo step with the shot's start position
    // and width pair (withWidthPair). It makes a rules' event a hand one, as those do; a refusal (an event of that
    // kind already on the beat) leaves everything and says why.
    void dragEvent(int index, eventdrag::Zone zone, eventdrag::Span span)
    {
        if (readOnly())
            return refuseReadOnly();
        if (document == nullptr || index < 0 || index >= (int)document->events().size())
            return;
        document->select(index);
        panel.refresh();
        const auto before = document->events()[(size_t)index];
        withWidthPair([this, before, span] {
            if (span.beat != before.beat)
                panel.nudge(span.beat - before.beat);
            const auto* now = selectedEvent();
            const auto moved = now != nullptr && std::abs(now->beat - span.beat) <= EventDocument::slotTolerance;
            if (moved && span.bars != before.bars)
                panel.chooseBars(span.bars);
        });
        reportEdit(eventdrag::doneText(zone, span, beatsPerBarShown()));
    }

    int beatsPerBarShown() const
    {
        const auto track = session.track();
        if (track == nullptr || !track->open.data.analysis.grid)
            return 4;
        return track->open.data.analysis.grid->beatsPerBar;
    }

    void deleteSelectedEvent()
    {
        if (selectedEvent() == nullptr)
            return;
        const auto title = panel.shownText(EventPanel::Field::header);
        withWidthPair([this] { panel.pressDeleteEvent(); });
        reportEdit(title + " deleted");
    }

    void undoOrRedo(bool redo)
    {
        if (readOnly())
            return refuseReadOnly();
        if (rec != nullptr)
            rec->release();
        redo ? panel.pressRedo() : panel.pressUndo();
        reportEdit(redo ? "Redone" : "Undone");
    }

    // A length key or the SPEED pot: the selected shot changes (one undo step), or the defaults do (no edit).
    void settingsBars(double bars)
    {
        if (selectedShot() != nullptr)
            return withWidthPair([this, bars] { panel.chooseBars(bars); });
        shotDefaults.bars = bars;
        showEditBars();
    }

    void settingsSpeed(a3t::NoteValue speed)
    {
        if (selectedShot() != nullptr)
            return panel.chooseSpeed(speed);
        shotDefaults.speed = speed;
        showEditBars();
    }

    // DUPLICATE: a copy of the selected event where it ends, selected. INVERTED (`inverted`, a shot only): the copy
    // runs it back (invertedcopy), with the positions around it.
    void duplicateSelectedEvent(bool inverted = false)
    {
        if (readOnly())
            return refuseReadOnly();
        const auto* event = selectedEvent();
        if (event == nullptr || !panel.canEdit() || (inverted && event->type != a3t::EventType::shot))
            return;
        const auto original = *event;
        document->beginGroup(); // the copy, its positions and its width pair: one undo step
        auto made = inverted ? invertedcopy::insert(*document, original,
                                                    laneDefault(session.transport().selected(), original.stem),
                                                    beatsPerBarShown())
                             : invertedcopy::Result{editflow::duplicateOf(original, beatsPerBarShown())};
        if (!inverted)
            made.error = document->insertEvent(made.copy).error;
        const auto duplicate = made.copy;
        const auto widthRefused = made.error.empty() && original.type == a3t::EventType::shot
                                      ? widthpair::copy(*document, original, duplicate, beatsPerBarShown())
                                      : std::string();
        document->endGroup();
        if (!made.error.empty())
            return showProblem(juce::String(made.error));
        if (!made.notice.empty())
            panel.showNotice("The copy's position: " + juce::String(made.notice));
        document->select(document->indexAt(duplicate.stem, duplicate.beat, duplicate.type));
        if (!widthRefused.empty())
            panel.showNotice("The copy's width: " + juce::String(widthRefused));
        panel.refresh();
        if (panel.onEdited)
            panel.onEdited();
        reportEdit(panel.shownText(EventPanel::Field::header) + (inverted ? " duplicated inverted" : " duplicated"));
    }

    // GOOD (and T): the selected event's thumbs-up on or off, one undo step. It changes nothing else of the event
    // (its origin stays: the rules' own count is what the thumbs-ups measure) and keeps it from a rules re-run.
    void toggleGood()
    {
        if (readOnly())
            return refuseReadOnly();
        const auto* event = selectedEvent();
        if (event == nullptr || !panel.canEdit())
            return;
        auto marked = *event;
        marked.good = !marked.good;
        const auto result = document->replaceEvent(document->selected(), marked);
        if (!result.ok())
            return showProblem(juce::String(result.error));
        panel.refresh();
        if (panel.onEdited)
            panel.onEdited();
        reportEdit(marked.good ? "Marked good" : "Thumbs-up taken off");
    }

    // NEXT and PREV: the next or the last event in the document's order, selected as a tap on its block selects it.
    void stepEvent(bool forward)
    {
        if (document == nullptr)
            return;
        const auto index = editflow::step(document->selected(), (int)document->events().size(), forward);
        if (index < 0)
            return;
        document->select(index);
        panel.refresh();
        strip.setSelectedEvent(index);
        seekToSelected();
        refreshEditor();
        if (listening)
            listenToSelected();
    }

    // NEXT and PREV take the playhead along (decided 2026-12-17): to the selected event's beat.
    void seekToSelected()
    {
        const auto track = session.track();
        const auto* event = selectedEvent();
        if (track == nullptr || event == nullptr)
            return;
        if (const auto seconds = beatToSeconds(track->open.data, event->beat))
        {
            session.transport().seekFrames((juce::int64)(*seconds * editorSampleRate));
            recentreViews(session.transport().selected());
            refreshTransport();
        }
    }

    // START POSITION: the selected position's start; a drag is one undo step. For a shot, the position at its beat.
    void setStart(double azimuth, double elevation)
    {
        const auto* event = selectedEvent();
        if (event != nullptr && event->type == a3t::EventType::shot)
            return setShotStart(*event, azimuth, elevation);
        if (event == nullptr || event->type != a3t::EventType::setpos)
            return;
        if (event->azimuth != azimuth)
            panel.enterAzimuth(juce::String(azimuth));
        if (selectedEvent()->elevation != elevation)
            panel.enterElevation(juce::String(elevation));
    }

    // Decided 2026-12-17: a shot's start is the position event at its beat, edited when one sits there, else made; the
    // shot stays selected. A position reset there (same slot) is replaced by a position: a reset ignores az/el.
    void setShotStart(a3t::Event shot, double azimuth, double elevation)
    {
        if (readOnly())
            return refuseReadOnly();
        const auto at = document->indexAt(shot.stem, shot.beat, a3t::EventType::setpos);
        auto position = at >= 0 ? document->events()[(size_t)at] : a3t::Event{};
        if (at < 0 || position.type != a3t::EventType::setpos)
        {
            position = a3t::Event{};
            position.type = a3t::EventType::setpos;
            position.stem = shot.stem;
            position.beat = shot.beat;
            position.width = a3t::poseAt(document->events(), shot.stem, shot.beat, {}).width;
        }
        position.origin = a3t::Origin::hand;
        position.azimuth = juce::jlimit(-180.0, 180.0, azimuth);
        position.elevation = juce::jlimit(-90.0, 90.0, elevation);
        const auto result = at >= 0 ? document->replaceEvent(at, position) : document->insertEvent(position);
        if (!result.ok())
            return showProblem(juce::String(result.error));
        document->select(document->indexAt(shot.stem, shot.beat, a3t::EventType::shot));
        panel.refresh();
        if (panel.onEdited)
            panel.onEdited();
    }

    // A pot's turn (START POSITION, WIDTH): its edits one undo step.
    void potGesture(bool begin)
    {
        if (document == nullptr)
            return;
        if (begin)
            document->beginGroup();
        else if (document->inGroup())
            document->endGroup();
    }

    // ---- WIDTH: the selected shot's width pair (widthpair, decided 2026-12-18) ---------------------

    void setShotWidth(double degrees)
    {
        editShotWidth([this, degrees](const a3t::Event& shot) {
            return widthpair::set(*document, shot, degrees, beatsPerBarShown());
        });
    }

    // A double-tap: the lane's width, the pair gone.
    void clearShotWidth()
    {
        editShotWidth([this](const a3t::Event& shot) {
            widthpair::clear(*document, shot, beatsPerBarShown());
            return std::string();
        });
    }

    void editShotWidth(const std::function<std::string(const a3t::Event&)>& edit)
    {
        if (readOnly())
            return refuseReadOnly();
        const auto* selected = selectedShot();
        if (selected == nullptr)
            return;
        const auto shot = *selected;
        document->beginGroup();
        const auto refused = edit(shot);
        document->endGroup();
        document->select(document->indexAt(shot.stem, shot.beat, a3t::EventType::shot));
        if (!refused.empty())
            panel.showNotice("The width: " + juce::String(refused));
        panel.refresh();
        if (panel.onEdited)
            panel.onEdited();
    }

    // A panel edit of the selected shot (LENGTH, MOVE, DELETE) with the shot's width pair kept in step, and on a MOVE
    // its start position too (shotstart): one undo step, the shot still selected (none after a delete).
    void withWidthPair(const std::function<void()>& panelEdit)
    {
        const auto* selected = selectedShot();
        if (selected == nullptr)
            return panelEdit();
        const auto before = *selected;
        const auto perBar = beatsPerBarShown();
        document->beginGroup();
        panelEdit();
        std::string refused;
        if (const auto* after = selectedShot())
        {
            const auto now = *after;
            refused = widthpair::follow(*document, before, now, perBar);
            if (const auto startRefused = shotstart::follow(*document, before, now); !startRefused.empty())
                panel.showNotice("The shot's start position: " + juce::String(startRefused));
            document->select(document->indexAt(now.stem, now.beat, a3t::EventType::shot));
        }
        else if (document->indexAt(before.stem, before.beat, a3t::EventType::shot) < 0)
        {
            widthpair::clear(*document, before, perBar);
            document->select(-1);
        }
        document->endGroup();
        if (!refused.empty())
            panel.showNotice("The shot's width: " + juce::String(refused));
        panel.refresh();
        if (panel.onEdited)
            panel.onEdited();
    }

    // ---- the lanes' W: each stem's live width (decided 2026-12-18) --------------------------------

    // The deck's setting the engine falls back to where no width event holds (StemDeck's width knob's): live, not
    // saved with the file.
    a3t::StemPose laneDefault(int deck, int stem)
    {
        a3t::StemPose pose;
        if (stem >= 0 && stem < DeckMotion::stems)
            pose.width = (double)session.decks().deck(deck).spatialPorts().settings().width[(size_t)stem].load();
        return pose;
    }

    std::vector<double> laneWidths(int deck)
    {
        std::vector<double> widths;
        for (int stem = 0; stem < DeckMotion::stems; ++stem)
            widths.push_back(laneDefault(deck, stem).width);
        return widths;
    }

    void showLaneWidths(int deck)
    {
        for (int stem = 0; stem < Mixer::stems; ++stem)
            stemLanes[(size_t)deck]->showWidth(stem, laneDefault(deck, stem).width);
    }

    // A lane's W turned: the stem's live width; nothing is recorded.
    void setLaneWidth(int deck, int stem, double degrees)
    {
        if (stem < 0 || stem >= DeckMotion::stems)
            return;
        session.decks().deck(deck).spatialPorts().settings().width[(size_t)stem].store((float)degrees);
        refreshEditor();
    }

    // ---- LISTEN EVENT: the selected event's span looped on its deck until a second tap ------------

    void setUpListenKey()
    {
        listenKey.setButtonText(juce::String::fromUTF8("\xe2\x96\xb6 LISTEN EVENT"));
        listenKey.setTooltip("Loop the selected event until tapped again (NEXT and PREV move the loop along)");
        listenKey.setWantsKeyboardFocus(false);
        listenKey.setColour(juce::TextButton::buttonColourId, palette::section);
        listenKey.setColour(juce::TextButton::buttonOnColourId, palette::listening);
        listenKey.setColour(juce::TextButton::textColourOffId, palette::background);
        listenKey.setColour(juce::TextButton::textColourOnId, palette::background);
        listenKey.setLookAndFeel(&listenLook);
        listenKey.onClick = [this] { listening ? stopListening() : listenToSelected(); };
        addChildComponent(listenKey);
    }

    // ---- EDIT's deck bar: < and > load the previous / next track of the whole library onto the deck ----

    void setUpNavKeys()
    {
        static const char* const texts[] = {"<", ">"};
        for (int d = 0; d < DeckEngine::decks; ++d)
            for (int step = 0; step < 2; ++step)
            {
                auto& key = navKeys[(size_t)d][(size_t)step];
                key.setButtonText(texts[step]);
                key.setWantsKeyboardFocus(false);
                key.setColour(juce::TextButton::buttonColourId, palette::section);
                key.setColour(juce::TextButton::textColourOffId, palette::background);
                key.setLookAndFeel(&navLook);
                key.onClick = [this, d, step] { loadNeighbour(d, step == 0); };
                addChildComponent(key);
            }
    }

    // The library's tracks in their stable path order (ALL, not the filtered view); a missing file is no neighbour.
    void rememberLibraryOrder()
    {
        libraryOrder.clear();
        for (const auto& track : index.tracks())
            if (!track.missing)
                libraryOrder.push_back(track.file);
    }

    libraryneighbour::Neighbours neighboursOf(int deck) const
    {
        const auto loaded = session.trackOf(deck);
        return libraryneighbour::around(libraryOrder, loaded != nullptr ? loaded->file : juce::File());
    }

    // A deck that plays while the Auto-DJ is on: < and > mix to the track beside it in the Auto-DJ's list, as StemDeck's do;
    // nothing is loaded over it. The waiting deck's go on loading by hand: that track is the next one then.
    bool mixesToNeighbour(int deck) const { return autoDj.isEnabled() && deckCommands.playing(deck); }

    void loadNeighbour(int deck, bool previous)
    {
        if (mixesToNeighbour(deck))
        {
            if (deck == autoDj.playingDeck())
                autoDj.mixTo(besideOf(previous));
            return showAutoDj();
        }
        const auto n = neighboursOf(deck);
        const auto& wanted = previous ? n.previous : n.next;
        if (wanted)
            openFileInto(deck, *wanted);
    }

    static TunesAutoDj::Beside besideOf(bool previous)
    {
        return previous ? TunesAutoDj::Beside::previous : TunesAutoDj::Beside::next;
    }

    // A key is off at its end of the library (no wrap); the Auto-DJ's list goes round.
    void showNavKeys()
    {
        static const char* const loads[] = {"Previous track in the library", "Next track in the library"};
        static const char* const mixes[] = {"Auto-DJ: mix to the previous track in its list now",
                                            "Auto-DJ: mix to the next track in its list now"};
        for (int d = 0; d < DeckEngine::decks; ++d)
        {
            const auto n = neighboursOf(d);
            const auto mixing = mixesToNeighbour(d);
            for (const auto previous : {true, false})
            {
                auto& key = navKeys[(size_t)d][previous ? 0 : 1];
                key.setEnabled(mixing ? d == autoDj.playingDeck() && autoDj.canMixTo(besideOf(previous))
                                      : (previous ? n.previous : n.next).has_value());
                key.setTooltip((mixing ? mixes : loads)[previous ? 0 : 1]);
            }
        }
    }

    void listenToSelected()
    {
        const auto track = session.track();
        const auto* event = selectedEvent();
        if (track == nullptr || event == nullptr)
            return showProblem("Select an event to listen to");
        const auto& data = track->open.data;
        auto& player = session.decks().deck(session.transport().selected()).player();
        const auto trackStart = secondsToBeat(data, 0.0);
        const auto trackEnd = secondsToBeat(data, player.getLength());
        if (!trackStart || !trackEnd)
            return showProblem("No beat grid to loop the event on");
        const auto perBar = beatsPerBarShown();
        const auto span =
            editflow::listenLoop(event->beat, editflow::endBeat(*event, perBar), *trackStart, *trackEnd, perBar);
        const auto in = span ? beatToSeconds(data, span->start) : std::nullopt;
        const auto out = span ? beatToSeconds(data, span->end) : std::nullopt;
        if (!in || !out || *out <= *in)
            return showProblem("The event lies outside the track: nothing to loop");
        player.restoreLoop(*in, *out);
        if (!player.hasLoop())
            return showProblem("The event lies outside the track: nothing to loop");
        DeckTransport::seekPlayerToSeconds(player, *in);
        recentreViews(session.transport().selected());
        deckCommands.start(session.transport().selected());
        showListening(true);
        showStatus("Listening: " + panel.shownText(EventPanel::Field::header) + " loops");
    }

    // The deck's own loop (a hot cue's) comes back if one runs.
    void stopListening()
    {
        if (!listening)
            return;
        const auto deck = session.transport().selected();
        session.decks().deck(deck).player().clearLoop();
        putLoopIntoPlayer(deck, false);
        showListening(false);
    }

    void showListening(bool on)
    {
        listening = on;
        listenKey.setToggleState(on, juce::dontSendNotification);
        listenKey.setButtonText(juce::String::fromUTF8(on ? "\xe2\x96\xa0 STOP LISTENING" : "\xe2\x96\xb6 LISTEN EVENT"));
        refreshTransport();
    }

    void wireEditBars()
    {
        eventTile.onMove = [this](EventTile::Move move) { moveEvent(move); };
        eventTile.onNew = [this] { addShot(); };
        eventTile.onDuplicate = [this] { duplicateSelectedEvent(); };
        eventTile.onDuplicateInverted = [this] { duplicateSelectedEvent(true); };
        eventTile.onDelete = [this] { deleteSelectedEvent(); };
        eventTile.onGood = [this] { toggleGood(); };
        startTile.onStart = [this](double azimuth, double elevation) { setStart(azimuth, elevation); };
        startTile.onGesture = [this](StartTile::Gesture gesture) { potGesture(gesture == StartTile::Gesture::begin); };
        widthTile.onWidth = [this](double degrees) { setShotWidth(degrees); };
        widthTile.onLane = [this] { clearShotWidth(); };
        widthTile.onGesture = [this](WidthTile::Gesture gesture) { potGesture(gesture == WidthTile::Gesture::begin); };
        nextTile.onNext = [this] { stepEvent(true); };
        nextTile.onPrev = [this] { stepEvent(false); };
        lengthTile.onBars = [this](double bars) { settingsBars(bars); };
        shotSettings.onSpeedChoice = [this](a3t::NoteValue speed) { settingsSpeed(speed); };
        eventTile.onUndo = [this] { undoOrRedo(false); };
        eventTile.onRedo = [this] { undoOrRedo(true); };
        shotSettings.onFields = [this](const ShotFields& fields) { settingsFields(fields); };
        shotSettings.onNewSeed = [this] { panel.pressNewSeed(); };
        shotSettings.onRate = [this](std::optional<a3t::NoteValue> rate) { settingsRate(rate); };
    }

    // The selected event's path, as the viewers draw it.
    std::vector<SphereView::Direction> selectedTrail() const
    {
        std::vector<SphereView::Direction> trail;
        if (document != nullptr && document->selected() >= 0)
            for (const auto& point : trailOf(document->events()[(size_t)document->selected()]))
                trail.push_back({point.azimuth, point.elevation});
        return trail;
    }

    // ---- the dual view (the PLAY tab) -------------------------------------------------------------

    bool dualPage() const { return tabBar.model().active() == tabs::Tab::play; }

    // The events a deck shows: its own document (the shown deck's, or the one parked while the other
    // is shown), the file's as they were read when it has none; null without a track.
    const std::vector<a3t::Event>* eventsOf(int deck) const
    {
        const auto* shown = deck == session.transport().selected() ? document.get() : parked[(size_t)deck].document.get();
        if (shown != nullptr)
            return &shown->events();
        const auto track = session.trackOf(deck);
        return track != nullptr ? &track->events : nullptr;
    }

    void refreshDual()
    {
        const auto selectedDeck = session.transport().selected();
        std::array<dualview::DeckInput, DeckEngine::decks> inputs;
        for (int d = 0; d < DeckEngine::decks; ++d)
        {
            const auto track = session.trackOf(d);
            auto& dualStrip = dualStrips[(size_t)d];
            if (shownTrack[(size_t)d] != track)
            {
                shownTrack[(size_t)d] = track;
                dualStrip.setTrack(track);
                overviews[(size_t)d].setTrack(track);
                showHotCues(d);
            }
            dualStrip.setMode(session.modeFor(d));
            const auto seconds = session.decks().deck(d).player().getPosition();
            dualStrip.setPlayheadSeconds(seconds);
            overviews[(size_t)d].setPlayheadSeconds(seconds);
            overviews[(size_t)d].setShownPart(dualStrip.shownSeconds());
            const auto* events = eventsOf(d);
            if (events != nullptr && dualStrip.shownEvents() != *events)
                dualStrip.setEvents(*events);
            const auto isSelected = d == selectedDeck;
            const auto wantedEvent = isSelected && document != nullptr ? document->selected() : -1;
            if (dualStrip.selectedEvent() != wantedEvent)
                dualStrip.setSelectedEvent(wantedEvent);
            dualStrip.setSelectedStem(stemOf(d));
            if (track == nullptr)
                continue;
            inputs[(size_t)d] = {events, track->stemCount(), secondsToBeat(track->open.data, seconds), playedPoses(d),
                                 laneWidths(d)};
        }
        for (int d = 0; d < DeckEngine::decks; ++d)
        {
            const auto blobs = dualview::blobsFor(inputs[(size_t)d], d);
            deckBlobs[(size_t)d]->setBlobs(blobs);
            deckBlobs[(size_t)d]->setSelected(d, stemOf(d));
            deckDomes[(size_t)d].show(session.trackOf(d).get(), dualview::directionsFor(inputs[(size_t)d]), stemOf(d),
                                      session.decks().deck(d).player().getPosition(),
                                      juce::Time::getMillisecondCounterHiRes() / 1000.0);
            showDeckMixer(d);
        }
        showSelectedTrail();
    }

    // A deck's S|O switch in its title (the mode it plays) and the W pot of each of its stems (the stem's live width).
    void showDeckMixer(int deck)
    {
        const auto track = session.trackOf(deck);
        headers[(size_t)deck]->showMode(track != nullptr, track != nullptr && track->hasStems(), session.modeFor(deck));
        showLaneWidths(deck);
    }

    // The stem a deck's editor works on: the panel's for the selected deck, the one it was left on for
    // the other.
    int stemOf(int deck) const
    {
        return deck == session.transport().selected() ? panel.selectedStem() : deckStem[(size_t)deck];
    }

    // Each deck's keys take presses while its track has stems to move.
    void enableShots()
    {
        for (int d = 0; d < DeckEngine::decks; ++d)
        {
            const auto track = session.trackOf(d);
            deckShots[(size_t)d]->setEnabled(track != nullptr && !track->originalOnly());
        }
    }

    // Where deck `deck`'s spatial engine plays its stems now, as the audio thread last published it
    // (DeckMotion::posePlayed, StemDeck's viewer's source too); empty while no block runs through
    // a spatial engine (none, or the decks not prepared), and the blobs show the events' poses.
    std::vector<StemDirection> playedPoses(int deck)
    {
        const auto& decks = session.decks();
        if (!decks.prepared() || decks.spatialProblem().isNotEmpty())
            return {};
        const auto& motion = decks.deck(deck).spatialPorts().motion();
        std::vector<StemDirection> poses;
        for (int stem = 0; stem < DeckMotion::stems; ++stem)
        {
            const auto pose = motion.posePlayed(stem);
            poses.push_back({pose.azimuth, pose.elevation, pose.width});
        }
        return poses;
    }

    // The selected event's path on the selected deck's sphere, as the editor draws it.
    void showSelectedTrail()
    {
        const auto trail = selectedTrail();
        const auto selected = session.transport().selected();
        for (int d = 0; d < DeckEngine::decks; ++d)
            deckSpheres[(size_t)d]->setTrail(d == selected ? trail : std::vector<SphereView::Direction>{});
    }

    // An empty text clears a file's problem; a device problem stays, as the device stays unusable,
    // and else the shown track's note about the rig's sidecar.
    void showProblem(const juce::String& text, bool aboutTheDevice = false)
    {
        if (aboutTheDevice)
            deviceProblem = text;
        const auto& standing = deviceProblem.isNotEmpty() ? deviceProblem : trackNote;
        problem.setText(text.isNotEmpty() ? text : standing, juce::dontSendNotification);
        resized();
        if (text.isNotEmpty() && owner.onStatus)
            owner.onStatus(text);
    }

    void showStatus(const juce::String& text)
    {
        status.setText(text, juce::dontSendNotification);
        if (owner.onStatus)
            owner.onStatus(text);
    }

    void refreshTransport()
    {
        auto& engine = session.transport();
        const auto track = session.track();
        const auto seconds = (double)engine.positionFrames() / editorSampleRate;
        const auto length = track != nullptr && track->open.layout.sampleRate > 0
                                ? (double)track->open.layout.lengthFrames / track->open.layout.sampleRate
                                : 0.0;
        strip.setPlayheadSeconds(seconds);
        trackPages.setPlayheadSeconds(seconds);
        trackPages.setQuantize(quantize.shotsOnBeat());
        playheadBeat = track != nullptr ? secondsToBeat(track->open.data, seconds) : std::nullopt;
        panel.setPlayheadBeat(playheadBeat);
        if (rec != nullptr && rec->pressed() && engine.playing() && playheadBeat)
        {
            rec->tick(*playheadBeat);
            afterRec();
        }
        if (publisher != nullptr)
            publisher->drain();
        transport.setPreviewEnabled(engine.previewApplies());
        for (auto* row : deckShots)
            row->refresh();
        refreshEditor();
        transport.setPosition(seconds, length, track != nullptr ? barBeatText(track->open.data, seconds) : "-");
        transport.setPlaying(engine.playing());
        showHeaders();
        refreshTempoRows();
        refreshStemLanes();
        showAutoDj();
        session.decks().releaseRetired();
        if (separation.busy())
            refreshBar(); // the elapsed time
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::escapeKey && strip.cancelDrag())
            return true; // a block's handle let go of: the drag leaves nothing
        if (key == juce::KeyPress::spaceKey)
        {
            deckCommands.play(session.transport().selected());
            return true;
        }
        if (key.getModifiers().isCommandDown())
            return commandKey(key);
        if (key.getModifiers().isAltDown())
            return beatJumpKey(key) || loopKey(key) || hotCueKey(key);
        if (loopKey(key) || cueKey(key) || bendKey(key) || mixNowKey(key) || headphoneKey(key))
            return true;
        if (readOnly())
        {
            // The shot engine never sees them (the host gives it none); the keys only say why.
            const auto taken = selectedShots().takeKey(key);
            if (taken)
                refuseReadOnly();
            return taken;
        }
        if (goodKey(key))
            return true;
        return selectedShots().takeKey(key);
    }

    // T: the thumbs-up of the selected event, on the 3D page and not while a text field has the keyboard. A key held
    // down presses once (the keyboard's repeat is not a press), as the shot keys do.
    bool goodKey(const juce::KeyPress& key)
    {
        constexpr int thumbsKey = 'T';
        const auto isT = juce::CharacterFunctions::toUpperCase(key.getTextCharacter()) == thumbsKey && !key.getModifiers().isShiftDown();
        const auto typing = dynamic_cast<juce::TextEditor*>(juce::Component::getCurrentlyFocusedComponent()) != nullptr;
        if (!isT || !threeDPage() || typing)
            return false;
        if (!goodHeld || !juce::KeyPress::isKeyCurrentlyDown(thumbsKey))
            toggleGood();
        goodHeld = true;
        return true;
    }

    // X, held: CUE of the deck selected at the press. Not while typing.
    bool cueKey(const juce::KeyPress& key)
    {
        const auto isX = juce::CharacterFunctions::toUpperCase(key.getTextCharacter()) == cueKeyCode && !key.getModifiers().isShiftDown();
        const auto typing = dynamic_cast<juce::TextEditor*>(juce::Component::getCurrentlyFocusedComponent()) != nullptr;
        if (!isX || typing)
            return false;
        if (cueKeyDeck >= 0)
            return true; // the keyboard's repeat
        cueKeyDeck = session.transport().selected();
        deckCommands.cue(cueKeyDeck, true);
        return true;
    }

    // M: MIX NOW, on every page. Not while typing. Pressed again while it waits it changes nothing: so may the
    // keyboard's repeat.
    bool mixNowKey(const juce::KeyPress& key)
    {
        const auto isM = juce::CharacterFunctions::toUpperCase(key.getTextCharacter()) == 'M' && !key.getModifiers().isShiftDown();
        const auto typing = dynamic_cast<juce::TextEditor*>(juce::Component::getCurrentlyFocusedComponent()) != nullptr;
        if (!isM || typing)
            return false;
        mixNow();
        return true;
    }

    // F9 and F10: the headphone keys of channel A and B, on every page. The keyboard's repeat does not switch again.
    bool headphoneKey(const juce::KeyPress& key)
    {
        for (size_t d = 0; d < headphoneKeyCodes.size(); ++d)
        {
            if (key != juce::KeyPress(headphoneKeyCodes[d]))
                continue;
            if (!headphoneKeyHeld[d] || !juce::KeyPress::isKeyCurrentlyDown(headphoneKeyCodes[d]))
                mixer.toggleCue((int)d);
            headphoneKeyHeld[d] = true;
            return true;
        }
        return false;
    }

    // Alt+Left and Alt+Right: BEAT JUMP of the selected deck, on every page. Not while typing; the keyboard's repeat does
    // not jump again.
    bool beatJumpKey(const juce::KeyPress& key)
    {
        const auto typing = dynamic_cast<juce::TextEditor*>(juce::Component::getCurrentlyFocusedComponent()) != nullptr;
        for (auto& jump : jumpKeys)
        {
            if (key != juce::KeyPress(jump.code, juce::ModifierKeys::altModifier, 0) || typing)
                continue;
            if (!jump.held || !juce::KeyPress::isKeyCurrentlyDown(jump.code))
                beatJump(session.transport().selected(), jump.direction);
            jump.held = true;
            return true;
        }
        return false;
    }

    // L: the beat loop; Alt with - and +: the running loop half and twice as long (on = too, where + needs Shift). The
    // selected deck's, on every page; not while typing, and the keyboard's repeat does not press again. Not Alt+Up and
    // Alt+Down: the library's list takes the arrows for its rows, Alt or not.
    bool loopKey(const juce::KeyPress& key)
    {
        if (dynamic_cast<juce::TextEditor*>(juce::Component::getCurrentlyFocusedComponent()) != nullptr)
            return false;
        const auto code = key.getKeyCode();
        const auto alt = key.getModifiers().isAltDown();
        const auto isL = !alt && !key.getModifiers().isShiftDown() && juce::CharacterFunctions::toUpperCase(key.getTextCharacter()) == 'L';
        const auto half = alt && (code == '-' || code == juce::KeyPress::numberPadSubtract);
        const auto twice = alt && (code == '+' || code == '=' || code == juce::KeyPress::numberPadAdd);
        if (!isL && !half && !twice)
            return false;
        if (code == loopKeyHeld && juce::KeyPress::isKeyCurrentlyDown(code))
            return true;
        loopKeyHeld = code;
        const auto deck = session.transport().selected();
        if (isL)
            beatLoop(deck);
        else
            scaleLoop(deck, half ? 0.5 : 2.0);
        return true;
    }

    void releaseCueKey()
    {
        if (const auto deck = std::exchange(cueKeyDeck, -1); deck >= 0)
            deckCommands.cue(deck, false);
    }

    // The window lost the keyboard: the keys held there are never let go of here.
    void keyboardLost()
    {
        releaseCueKey();
        deckCommands.releaseCues();
        releaseBendKeys(true);
        deckSync.releaseBends();
        headphoneKeyHeld.fill(false);
        for (auto& jump : jumpKeys)
            jump.held = false;
        loopKeyHeld = 0;
    }

    bool keyStateChanged(bool) override
    {
        if (!juce::KeyPress::isKeyCurrentlyDown(cueKeyCode))
            releaseCueKey();
        releaseBendKeys(false);
        if (goodHeld && !juce::KeyPress::isKeyCurrentlyDown('T'))
            goodHeld = false;
        for (size_t d = 0; d < headphoneKeyCodes.size(); ++d)
            headphoneKeyHeld[d] = headphoneKeyHeld[d] && juce::KeyPress::isKeyCurrentlyDown(headphoneKeyCodes[d]);
        for (auto& jump : jumpKeys)
            jump.held = jump.held && juce::KeyPress::isKeyCurrentlyDown(jump.code);
        if (loopKeyHeld != 0 && !juce::KeyPress::isKeyCurrentlyDown(loopKeyHeld))
            loopKeyHeld = 0;
        for (auto* row : deckShots)
            row->keysReleased();
        return false;
    }

    // The keyboard's row: the selected deck's.
    ShotKeys& selectedShots() { return *deckShots[(size_t)session.transport().selected()]; }

    // The PLAY page's frames: each deck's in its colour, the library's in the outline's (mockup play-mirrored); in a
    // deck's the raised tiles its parts stand in.
    void paint(juce::Graphics& g) override
    {
        g.fillAll(palette::background);
        if (!dualPage())
            return paintDeckBar(g);
        const auto border = (float)dualLayout.border, gap = (float)dualLayout.gap;
        const auto tileCorner = surface::tileCorner((float)dualLayout.keyHeight, gap);
        const auto frame = [&g, border](juce::Rectangle<int> area, juce::Colour colour, float corner) {
            const auto inside = area.toFloat().reduced(border * 0.5f);
            g.setColour(palette::frameGround);
            g.fillRoundedRectangle(inside, corner);
            g.setColour(colour);
            g.drawRoundedRectangle(inside, corner, border);
        };
        const auto deckCorner = surface::frameCorner(tileCorner, gap, border);
        frame(dualLayout.deck[0].frame, palette::deckA, deckCorner);
        frame(dualLayout.deck[1].frame, palette::deckB, deckCorner);
        frame(dualLayout.library, palette::outline, gap);
        for (const auto& deck : dualLayout.deck)
            for (const auto& tile : {deck.title, deck.lanes, deck.overviewTile, deck.shotTile, deck.hotTile, deck.jumpTile,
                                     deck.pitchTile, deck.playTile, deck.polar, deck.volume, deck.eq, deck.filter})
                if (g.clipRegionIntersects(tile)) // a playhead's or a meter's repaint meets a few of them
                    surface::paintTile(g, tile.toFloat(), tileCorner);
    }

    // EDIT's deck select bar: a box a deck, the selected one edged in its colour.
    void paintDeckBar(juce::Graphics& g) const
    {
        const auto selected = session.transport().selected();
        const auto border = std::max(1.0f, (float)editLayout.keys.gap * deckBarBorderOfGap);
        for (int d = 0; d < DeckEngine::decks; ++d)
        {
            const auto box = editLayout.deckBar[d];
            editpage::paintBox(g, box, editLayout.keys);
            if (d != selected)
                continue;
            g.setColour(d == 0 ? palette::deckA : palette::deckB);
            g.drawRoundedRectangle(box.toFloat().reduced(border * 0.5f), (float)editLayout.keys.gap, border * 2.0f);
        }
    }

    // Over the children: the drop highlight covers the whole window, as the whole window takes it.
    void paintOverChildren(juce::Graphics& g) override
    {
        if (dragDeck >= 0)
        {
            g.setColour(palette::selected);
            g.drawRect(dualLayout.deck[dragDeck].frame,std::max(2, juce::roundToInt((float)lineHeight() * dropEdgeLines)));
        }
        if (!dropHover)
            return;
        const auto line = (float)lineHeight();
        const auto bounds = getLocalBounds().toFloat();
        g.setColour(palette::selected.withAlpha(dropTintAlpha));
        g.fillRect(bounds);
        g.setColour(palette::selected);
        g.drawRect(bounds, std::max(2.0f, line * dropEdgeLines));
        const auto font = juce::FontOptions().withHeight(line * 0.8f);
        const auto width = juce::GlyphArrangement::getStringWidth(juce::Font(font), dropHintText) + line * 2.0f;
        const auto label = bounds.withSizeKeepingCentre(width, line * 2.0f);
        g.setColour(palette::panel);
        g.fillRoundedRectangle(label, line * 0.3f);
        g.setColour(palette::selected);
        g.drawRoundedRectangle(label, line * 0.3f, std::max(1.0f, line * 0.06f));
        g.setColour(palette::text);
        g.setFont(font);
        g.drawText(dropHintText, label, juce::Justification::centred);
    }

    // Any file is taken, so a refusal can say why; an empty drag (nothing but text) is not.
    bool isInterestedInFileDrag(const juce::StringArray& files) override { return !files.isEmpty(); }

    void fileDragEnter(const juce::StringArray&, int, int) override { setDropHover(true); }
    void fileDragExit(const juce::StringArray&) override { setDropHover(false); }

    void filesDropped(const juce::StringArray& files, int, int) override
    {
        setDropHover(false);
        juce::ModifierKeys::getCurrentModifiersRealtime(); // SHIFT as it is at the drop: a drag from outside sends no keys
        for (const auto& path : files)
            if (juce::File(path).isDirectory())
                return dropIntoLibrary(files); // folders go to the library, nothing opens
        const auto shown = session.track();
        const auto decision = decideDrop(files, shown != nullptr ? shown->file : juce::File());
        if (!decision.open)
            return showProblem(decision.note()); // the shown track stays as it is
        if (decision.alreadyOpen)
            showStatus(decision.note());
        else
            openFile(decision.open->file, decision.note());
        if (decision.separable.size() > 1)
            offerToSeparate(decision.separable);
    }

    // ---- rows of the library dropped on a deck: loaded there, no question -----------------------------

    bool isInterestedInDragSource(const SourceDetails& details) override
    {
        return LibraryList::isTrackDrag(details.description);
    }

    void itemDragMove(const SourceDetails& details) override { setDragDeck(deckUnder(details.localPosition)); }
    void itemDragExit(const SourceDetails&) override { setDragDeck(-1); }

    void itemDropped(const SourceDetails& details) override
    {
        setDragDeck(-1);
        const auto deck = deckUnder(details.localPosition);
        const auto file = library.fileOfDrag(details.description);
        if (deck < 0 || file == juce::File())
            return;
        openFileInto(deck, file);
    }

    // The deck whose frame is at `point` on the PLAY tab; -1 elsewhere.
    int deckUnder(juce::Point<int> point) const
    {
        return dualPage() ? dualview::deckAt(dualLayout, point) : -1;
    }

    void setDragDeck(int deck)
    {
        if (dragDeck == deck)
            return;
        dragDeck = deck;
        repaint();
    }

    void setDropHover(bool hover)
    {
        if (dropHover == hover)
            return;
        dropHover = hover;
        repaint();
    }

    int lineHeight() const { return juce::roundToInt(juce::FontOptions().getHeight() * lineHeightPerFont); }

    // The page the tabs ask for: PLAY (the decks over the library) or EDIT (the editor). The key row and
    // the status line belong to both.
    void showPage()
    {
        const auto dual = dualPage();
        const auto edit = threeDPage(); // STEM and GRID are TrackPages'
        // LIVE's keys are the decks' own (mockup play-mirrored); EDIT has no transport, LISTEN or mixer
        // (mockup tunes-edit-3d): the decks' PLAY and CUE are in its deck select bar.
        transport.setVisible(false);
        mixer.setVisible(dual);
        showTrackPage();
        strip.setVisible(edit);
        for (auto* viewer : viewers)
            viewer->setVisible(edit); // the editor's viewers are EDIT's; LIVE has a sphere a deck
        for (auto* c : editBars())
            c->setVisible(edit);
        listenKey.toFront(false); // over the HOTCUES tile the pads paint
        for (int d = 0; d < DeckEngine::decks; ++d)
        {
            deckSpheres[(size_t)d]->setVisible(dual);
            deckBlobs[(size_t)d]->setVisible(dual);
        }
        showDeckParts();
        for (int d = 0; d < DeckEngine::decks; ++d)
        {
            dualStrips[(size_t)d].setVisible(dual);
            overviews[(size_t)d].setVisible(dual);
            headers[(size_t)d]->setVisible(true);
            headers[(size_t)d]->setMirrored(dual && d == 1); // EDIT's deck bar: the letter at the left in both
        }
        if (dual && !library.isVisible())
            checkLibrary(); // the library's page opens: a folder may have changed meanwhile
        library.setVisible(dual);
        divider.setVisible(dual);
        library.setPlayBrowser(dual);
        for (auto* header : headers)
            header->setTitleBar(dual);
        armRecForPage();
        resized();
        repaint();
        refreshEditor();
    }

    void resized() override
    {
        auto area = getLocalBounds();
        const auto line = lineHeight();
        auto statusArea = area.removeFromBottom(juce::roundToInt((float)line * statusLines));
        problem.setBounds(statusArea.removeFromRight(problem.getText().isEmpty() ? 0 : statusArea.getWidth() / 2));
        status.setBounds(statusArea);
        if (originalOnly.isVisible())
            originalOnly.setBounds(area.removeFromBottom(juce::roundToInt((float)line * originalOnlyLines)));
        // The PLAY page's layout gives the key row on both pages: the tabs, then MAIN, BOOTH, PHONES and MIX.
        const auto layout = dualview::layoutFor(area, line, deckShare, beatJumpPlace);
        dualLayout = layout;
        dualArea = area;
        divider.setBounds(layout.divider);
        auto keyRow = layout.header;
        gear.setBounds(layout.gear);
        keyRow.removeFromRight(layout.gear.getWidth() + layout.gap);
        outputLevels.setBounds(keyRow.removeFromRight(OutputLevels::widthFor(keyRow.getHeight())));
        tabBar.setBounds(keyRow.removeFromLeft(std::min(keyRow.getWidth(), TabBar::widthFor(keyRow.getHeight()))));
        keyRow.removeFromLeft(layout.gap);
        shiftKey.setBounds(keyRow.removeFromLeft(std::min(keyRow.getWidth(), shiftKeyWidthFor(keyRow.getHeight()))));
        keyRow.removeFromLeft(layout.gap);
        quantizeKeys.setBounds(keyRow.removeFromLeft(std::min(keyRow.getWidth(), QuantizeKeys::widthFor(keyRow.getHeight()))));
        const auto page = area.withTrimmedTop(layout.header.getBottom() - area.getY() + layout.gap);
        library.setBounds(dualPage() ? layout.library : page);

        layoutEditPage(page, line);
        layoutTrackPage(page, line);
        if (dualPage())
            layoutDualPage(layout);
        refreshStemLanes();
    }

    // The EDIT page (editpage::layoutFor, feedback 2026-12-18): the deck select bar, the selected deck's lanes, the
    // three viewers and the HOTCUE tile, the workflow row. Also
    // done for LIVE (it sets the bounds the editor's parts keep while hidden); layoutDualPage then moves the
    // shared ones.
    void layoutEditPage(juce::Rectangle<int> area, int line)
    {
        editLayout = editpage::layoutFor(area, line);
        const auto& l = editLayout;
        for (size_t v = 0; v < viewers.size(); ++v)
            viewers[v]->setBounds(l.viewers[v]);
        for (auto* stemControls : stemLanes)
            stemControls->setBounds(l.laneControls);
        strip.setBounds(l.strip);
        eventTile.setBounds(l.tile(editpage::Tile::event));
        eventTile.setKeys(l.keys);
        startTile.setBounds(l.tile(editpage::Tile::start));
        startTile.setKeys(l.keys);
        shotSettings.setKeys(l.keys);
        lengthTile.setBounds(l.tile(editpage::Tile::length));
        lengthTile.setKeys(l.keys);
        shotSettings.setTiles({l.tile(editpage::Tile::motion), l.tile(editpage::Tile::height)});
        widthTile.setBounds(l.tile(editpage::Tile::width));
        widthTile.setKeys(l.keys);
        nextTile.setBounds(l.tile(editpage::Tile::next));
        nextTile.setKeys(l.keys);
        listenKey.setBounds(l.listen);
        listenLook.letterHeight = editpage::keyFont(l.keys, listenKey.getButtonText(), l.listen.getWidth()).getHeight();
        navLook.letterHeight = editpage::keyFont(l.keys, ">", l.prevKey[0].getWidth()).getHeight();
        panel.setBounds(l.tile(editpage::Tile::event)); // hidden: the editor's logic, its controls are the bars
        const auto border = std::max(1, juce::roundToInt((float)l.keys.gap * deckBarBorderOfGap));
        for (int d = 0; d < DeckEngine::decks; ++d)
        {
            auto headerArea = l.deckBar[d].reduced(border * 2);
            headerArea.setRight(l.prevKey[d].getX() - l.keys.gap);
            headers[(size_t)d]->setBounds(headerArea);
            navKeys[(size_t)d][0].setBounds(l.prevKey[d]);
            navKeys[(size_t)d][1].setBounds(l.nextKey[d]);
            const auto hotcue = l.hotcue;
            padRows[(size_t)d]->setBounds(hotcue);
            padRows[(size_t)d]->setEditTile(l.keys, l.hotcuePads - hotcue.getPosition());
            deckShots[(size_t)d]->setTileGrid(0, 0, 0);
            deckShots[(size_t)d]->setBounds({});
        }
        transport.setBounds({});
        mixer.clearTiles();
    }

    // The PLAY tab's page (dualview::layoutFor): each deck's parts in its frame, the library under them.
    void layoutDualPage(const dualview::Layout& layout)
    {
        juce::Rectangle<int> desk;
        for (int d = 0; d < DeckEngine::decks; ++d)
        {
            const auto& deck = layout.deck[d];
            headers[(size_t)d]->setBounds(deck.title);
            headers[(size_t)d]->setTitleParts(inside(deck.titleParts, deck.title.getPosition()));
            padRows[(size_t)d]->setBounds(deck.hotTile);
            padRows[(size_t)d]->setTileGrid(layout.keyWidth, layout.padHeight, layout.gap);
            jumpTiles[(size_t)d]->setGap(layout.gap);
            jumpTiles[(size_t)d]->setBounds(deck.jumpTile);
            dualStrips[(size_t)d].setBounds(deck.strip);
            stemLanes[(size_t)d]->setBounds(deck.laneControls);
            overviews[(size_t)d].setBounds(deck.overview);
            deckShots[(size_t)d]->setBounds(deck.shotTile);
            deckShots[(size_t)d]->setTileGrid(layout.keyWidth, layout.keyHeight, layout.gap);
            tempoRows[(size_t)d]->setBounds(deck.playTile.getUnion(deck.pitchTile));
            tempoRows[(size_t)d]->setTileGrid(layout.keyWidth, layout.keyHeight, layout.gap);
            deckSpheres[(size_t)d]->setBounds(deck.sphere);
            deckBlobs[(size_t)d]->setBounds(deck.sphere);
            for (const auto& tile : {deck.volume, deck.eq, deck.filter})
                desk = desk.isEmpty() ? tile : desk.getUnion(tile);
        }
        mixer.setBounds(desk);
        const auto local = [&desk](juce::Rectangle<int> r) { return r - desk.getPosition(); };
        for (int d = 0; d < DeckEngine::decks; ++d)
        {
            const auto& deck = layout.deck[d];
            mixer.setTiles(d, {local(deck.volume), local(deck.eq), local(deck.filter), local(deck.phonesKey)});
        }
    }

    static dualview::TitleParts inside(dualview::TitleParts parts, juce::Point<int> origin)
    {
        for (auto* part : {&parts.letter, &parts.name, &parts.tempo, &parts.time, &parts.modes})
            *part -= origin;
        return parts;
    }

    // What each deck has of its own on the page: on PLAY (with lanes) both decks' stem controls; on EDIT
    // the selected deck's beside the editor's strip.
    void showDeckParts()
    {
        const auto dual = dualPage();
        const auto lanes = dual;
        const auto selected = session.transport().selected();
        const auto deckRows = dual;
        for (int d = 0; d < DeckEngine::decks; ++d)
        {
            stemLanes[(size_t)d]->setVisible(lanes || (threeDPage() && d == selected));
            auto& row = *deckShots[(size_t)d];
            row.setDeckRow(dual);
            row.setActive(deckRows && d == selected);
            row.setVisible(deckRows); // EDIT: no row of 3D keys (the keyboard's keys still work)
            tempoRows[(size_t)d]->setVisible(deckRows); // EDIT: none (the editor)
            jumpTiles[(size_t)d]->setVisible(deckRows);
            padRows[(size_t)d]->setVisible(dual || (threeDPage() && d == selected)); // EDIT: the selected deck's HOTCUE tile
        }
    }

    // The stem controls' rows beside the lanes of the strip they stand at: its stem rows (none for an
    // original or no track: the controls split their height alike).
    static void placeLaneRows(StemLanes& lanes, const WaveformStrip& lanesOf)
    {
        std::vector<juce::Rectangle<int>> rows;
        if (lanesOf.mode() == StripMode::stems)
            for (int r = 0; r < lanesOf.rowCount(); ++r)
            {
                const auto row = lanesOf.rowArea(r).translated(0, lanesOf.getY() - lanes.getY());
                rows.push_back({0, row.getY(), lanes.getWidth(), row.getHeight()});
            }
        lanes.setLaneRows(std::move(rows));
    }

    // The controls follow the desk (a value set elsewhere) and their strip's rows (a track loaded).
    // The tempo rows as settings.json has them (range, KEY), KEY on both decks' players.
    void applyTooltips()
    {
        if (store.get().showTooltips == (tooltips != nullptr))
            return;
        tooltips = store.get().showTooltips ? std::make_unique<juce::TooltipWindow>() : nullptr;
    }

    void applyTempoDefaults()
    {
        const auto& settings = store.get();
        for (int d = 0; d < DeckEngine::decks; ++d)
        {
            tempoRows[(size_t)d]->setRange(settings.tempoRange);
            tempoRows[(size_t)d]->setKeyLock(settings.keyLock);
            session.decks().deck(d).player().setKeyLock(settings.keyLock);
        }
    }

    // A deck's tempo row: what its fader and keys do to its player, and what settings.json keeps (the range
    // and KEY last chosen, for both rows at the next start).
    void wireTempoRow(int deck)
    {
        auto& row = *tempoRows[(size_t)deck];
        auto& player = session.decks().deck(deck).player();
        row.onTempo = [this, deck, &player](double ratio) {
            if (!deckSync.follows(deck)) // following, the leader sets the tempo (a new track's 0 % too)
                player.setSpeed(ratio);
        };
        row.onBend = [this, deck](pitchbend::Direction direction, bool down) { bend(deck, direction, down); };
        row.onSync = [this, deck, &row, &player] {
            if (!deckSync.pressSync(deck))
                row.takeRatio(player.getSpeed()); // released: it keeps the tempo it plays, the fader takes it
            refreshTempoRows();
        };
        row.onKeyLock = [this, &player](bool on) {
            player.setKeyLock(on);
            store.update([on](Settings& s) { s.keyLock = on; });
        };
        row.onMaster = [this, deck] {
            deckSync.pressMaster(deck);
            refreshTempoRows();
        };
        row.onRange = [this](tempo::Range range) { store.update([range](Settings& s) { s.tempoRange = range; }); };
    }

    void bend(int deck, pitchbend::Direction direction, bool down)
    {
        deckSync.bend(deck, direction, down, store.get().bendPercent);
    }

    // Comma and full stop, held: the bend keys of the deck selected at the press. Not while typing.
    bool bendKey(const juce::KeyPress& key)
    {
        const auto typing = dynamic_cast<juce::TextEditor*>(juce::Component::getCurrentlyFocusedComponent()) != nullptr;
        for (auto& held : bendKeys)
        {
            if (key.getTextCharacter() != (juce::juce_wchar)held.code || typing)
                continue;
            if (held.deck < 0) // else the keyboard's repeat
            {
                held.deck = session.transport().selected();
                bend(held.deck, held.direction, true);
            }
            return true;
        }
        return false;
    }

    void releaseBendKeys(bool all)
    {
        for (auto& key : bendKeys)
            if (key.deck >= 0 && (all || !juce::KeyPress::isKeyCurrentlyDown(key.code)))
                bend(std::exchange(key.deck, -1), key.direction, false);
    }

    // SYNC on or off without a press; off, the deck keeps the tempo it plays and the fader takes it.
    void setSynced(int deck, bool on)
    {
        deckSync.setSynced(deck, on);
        if (!deckSync.synced(deck))
            tempoRows[(size_t)deck]->takeRatio(session.decks().deck(deck).player().getSpeed());
        refreshTempoRows();
    }

    // The readout's grid, a new track at 0 % (decided 2026-12-09), SYNC and MASTER as they stand.
    void refreshTempoRows()
    {
        for (int d = 0; d < DeckEngine::decks; ++d)
        {
            auto& row = *tempoRows[(size_t)d];
            const auto& host = session.decks().deck(d);
            if (host.loadGeneration() != tempoLoads[(size_t)d])
            {
                tempoLoads[(size_t)d] = host.loadGeneration();
                row.startTrack();
                deckSync.trackLoaded(d); // SYNC stays on with the new track's grid, drops without one
            }
            const auto grid = host.player().getBeatGrid();
            row.setGridBpm(grid.isValid() ? std::optional<double>(grid.bpm) : std::nullopt);
            DeckTempoRow::SyncShown shown;
            shown.synced = deckSync.synced(d);
            shown.syncWhy = shown.synced ? juce::String() : deckSync.syncWhy(d);
            shown.follows = deckSync.follows(d);
            shown.playedRatio = host.player().getSpeed();
            shown.master = deckSync.master() == d;
            row.showSync(shown);
        }
    }

    void refreshStemLanes()
    {
        const auto selected = session.transport().selected();
        for (int d = 0; d < DeckEngine::decks; ++d)
        {
            auto& lanes = *stemLanes[(size_t)d];
            const auto track = session.trackOf(d);
            lanes.setEnabled(track != nullptr && track->hasStems());
            lanes.refresh();
            placeLaneRows(lanes, dualPage() || d != selected ? dualStrips[(size_t)d] : strip);
        }
    }

    bool scanning() const { return isScanning; }
    void checkLibrary() { startScan(ScanKind::ifChanged); }

    void openSettings()
    {
        if (settingsWindow == nullptr)
        {
            settingsWindow = std::make_unique<SettingsWindow>(store, tokenPlace, output.get(), &block);
            auto& panel = settingsWindow->panel();
            panel.onRootsChanged = [this] { rootsChanged(); };
            panel.onRescan = [this] { startScan(); };
            panel.onTooltipsChanged = [this] { applyTooltips(); };
            settingsWindow->centreAroundComponent(&owner, settingsWindow->getWidth(), settingsWindow->getHeight());
        }
        settingsWindow->panel().refreshTokenStatus();
        settingsWindow->panel().refreshOutput();
        if (owner.isOnDesktop())
        {
            settingsWindow->addToDesktop();
            settingsWindow->setVisible(true);
            settingsWindow->toFront(true);
        }
    }

    // The clients are there: the saved output plays now; what cannot play goes to the status line (the file
    // keeps the choice: on another machine it may play).
    void attachOutputs(ZonePorts ports)
    {
        output->attachPorts(std::move(ports));
        if (!output->apply(store.get().output))
            showProblem(output->problem());
        showOutput();
    }

    void attachBlockDevice(BlockDevice device)
    {
        block.attach(std::move(device));
        block.start(store.get().audioBlock);
    }

    // The transport's indicator, and the header's pots: MAIN and BOOTH while their zone has a layout to
    // play (the phones always play).
    void showOutput()
    {
        transport.setOutput(output->indicator(), output->summary());
        outputLevels.setAvailable(Mixer::Output::main, output->portsOf(OutputZone::main).size() > 0);
        outputLevels.setAvailable(Mixer::Output::booth, output->portsOf(OutputZone::booth).size() > 0);
        outputLevels.setAvailable(Mixer::Output::phones, true);
    }

    // ---- the editor's STEM and GRID pages (TrackPages) -----------------------------------------------

    // The STEM or GRID page when one is shown; none on LIVE and on 3D.
    std::optional<TrackPages::Page> trackPage() const
    {
        if (dualPage())
            return std::nullopt;
        switch (tabBar.model().activeSub())
        {
            case tabs::Sub::stem: return TrackPages::Page::stem;
            case tabs::Sub::grid: return TrackPages::Page::grid;
            case tabs::Sub::cue: return TrackPages::Page::cue;
            case tabs::Sub::tags: return TrackPages::Page::tags;
            default: return std::nullopt;
        }
    }

    bool threeDPage() const { return !dualPage() && !trackPage(); }

    void showTrackPage()
    {
        const auto page = trackPage();
        if (page && (!trackPages.isVisible() || trackPages.page() != *page))
            trackPages.showPage(*page);
        trackPages.setVisible(page.has_value());
    }

    // Under the decks' headers and hot cue rows, which stay for choosing the deck.
    void layoutTrackPage(juce::Rectangle<int> page, int line)
    {
        trackPages.setLineHeight(line);
        // The deck select bar (EDIT's, shared) stays under the header; the pages take what is under it.
        const auto barBottom = std::max(editLayout.deckBar[0].getBottom(), editLayout.deckBar[1].getBottom());
        trackPages.setBounds(page.withTop(barBottom + editLayout.keys.gap).withTrimmedBottom(editLayout.gap));
    }

    void wireTrackPages()
    {
        addChildComponent(trackPages);
        trackPages.onSave = [this] {
            trackPages.commitTyping();
            if (!readOnly() && !liveUnsaved())
                return showStatus("Nothing to save");
            saveEdits();
        };
        trackPages.onStatus = [this](const juce::String& text) { showStatus(text); };
        trackPages.stemPage().onLookup = [this](const enrichment::TrackIdentity& identity,
                                                std::function<void(enrichment::LookupResult)> done) { lookUp(identity, std::move(done)); };
        trackPages.onSeek = [this](double seconds) {
            session.transport().seekFrames((juce::int64)(seconds * editorSampleRate));
            recentreViews(session.transport().selected());
            refreshTransport();
        };
        trackPages.onGridEdited = [this](int deck) { giveDeckTheGrid(deck); };
        for (int d = 0; d < DeckEngine::decks; ++d)
            trackPages.setPads(d, &hotCues[(size_t)d], &loops[(size_t)d]);
        trackPages.onPadsEdited = [this](int deck) {
            putLoopIntoPlayer(deck, false); // the running loop as edited, the playhead kept inside it
            showLoops(deck);
        };
        trackPages.onTagsChanged = [this](juce::StringArray myTags) { writeTags(myTags); };
        trackPages.tagsPage().onVocabularyChanged = [this](const tags::Vocabulary& changed) { vocabularyChanged(changed); };
        wireTagEditor();
        auto& newSet = trackPages.stemPage().newSetDialog();
        newSet.onStatus = [this](const juce::String& text) { showStatus(text); };
        newSet.onCreated = [this](const juce::File& file, const juce::String& message) { newSetCreated(file, message); };
    }

    // ---- the Auto-DJ -------------------------------------------------------------------------------------------

    // The window's decks, library and status line as the Auto-DJ plays them.
    class AutoDjWindow : public AutoDjHost
    {
    public:
        explicit AutoDjWindow(Content& content) : owner(content) {}

        AutoDj::DeckView deckView(int deck) const override
        {
            const auto& player = playerOf(deck);
            const auto grid = player.getBeatGrid();
            AutoDj::DeckView view;
            view.loaded = player.isLoaded() && player.isReady();
            view.playing = owner.deckCommands.playing(deck);
            view.position = player.getPosition();
            view.length = player.getLength();
            view.gridBpm = grid.isValid() ? grid.bpm : 0.0;
            view.firstBeat = grid.firstBeat;
            view.rate = player.getEffectiveRate();
            view.looping = player.hasLoop();
            const auto track = owner.session.trackOf(deck);
            if (track == nullptr || track->levels == nullptr)
                return view;
            view.levels = &track->levels->envelopes;
            if (const auto& audible = track->levels->audible)
            {
                view.audibleStart = audible->start;
                view.audibleEnd = audible->end;
            }
            return view;
        }
        std::string trackOn(int deck) const override
        {
            const auto track = owner.session.trackOf(deck);
            return track != nullptr ? track->file.getFullPathName().toStdString() : std::string();
        }
        bool playsOriginal(int deck) const override { return owner.session.modeFor(deck) == StripMode::original; }
        int loadsDone(int deck) const override { return owner.session.decks().deck(deck).loadGeneration(); }
        bool hasUnsavedEdits(int deck) const override { return owner.unsavedOn(deck); }
        bool djLoads() const override { return owner.session.loading() && !owner.session.loadingStems(); }

        std::vector<std::string> shownTracks() const override
        {
            std::vector<std::string> tracks;
            for (const auto& file : owner.library.shownStemSets())
                tracks.push_back(file.getFullPathName().toStdString());
            return tracks;
        }

        void load(int deck, const std::string& track) override
        {
            loadError.reset();
            owner.session.openStemsInto(
                deck, juce::File(juce::String::fromUTF8(track.c_str())), [this, deck] { return !hasUnsavedEdits(deck); },
                [this, deck](const juce::String& error) {
                    if (error.isNotEmpty())
                        loadError = error;
                    else
                        owner.loadedByAutoDj(deck);
                });
        }
        void cancelLoad() override { owner.session.cancelStemsLoad(); }
        bool loadRuns() const override { return owner.session.loadingStems(); }
        std::optional<juce::String> takeLoadError() override { return std::exchange(loadError, std::nullopt); }

        void holdBack(int deck, int stem, bool silent) override { desk().stemHeldBack(deck, stem).store(silent); }
        void mute(int deck, int stem) override { desk().stemMute(deck, stem).store(true); }
        void levelToUnity(int deck) override
        {
            desk().channel(deck).volume.store(1.0f); // also where the slider stands at the top already
            owner.mixer.slider(MixerPanel::Control::volume, deck).setValue(1.0, juce::sendNotificationSync);
        }
        void setSynced(int deck, bool on) override { owner.setSynced(deck, on); }
        void start(int deck, double seconds) override
        {
            auto& player = playerOf(deck);
            DeckTransport::seekPlayerToSeconds(player, seconds);
            owner.recentreViews(deck);
            owner.deckCommands.start(deck);
        }
        void stop(int deck) override { playerOf(deck).pause(); }
        void say(const juce::String& text) override { owner.showStatus(text); }

    private:
        StemDeckPlayer& playerOf(int deck) const { return owner.session.decks().deck(deck).player(); }
        Mixer& desk() { return owner.session.decks().mixer(); }

        Content& owner;
        std::optional<juce::String> loadError;
    };

    static juce::String autoDjModeText(AutoDjList::Mode mode)
    {
        return mode == AutoDjList::Mode::repeatAll ? "REPEAT ALL" : mode == AutoDjList::Mode::repeatOne ? "REPEAT ONE" : "SHUFFLE";
    }

    void wireAutoDj()
    {
        const auto pickOf = [](const LibraryList::PickedRow& row) {
            return TunesAutoDj::Pick{row.file.getFullPathName().toStdString(), row.occurrence};
        };
        library.onAutoDj = [this, pickOf] {
            const auto row = library.pickedRow();
            autoDj.setEnabled(!autoDj.isEnabled(), row ? std::optional<TunesAutoDj::Pick>(pickOf(*row)) : std::nullopt);
            showAutoDj();
        };
        library.onAutoDjMode = [this] {
            using Mode = AutoDjList::Mode;
            const auto now = autoDj.mode();
            autoDj.setMode(now == Mode::repeatAll ? Mode::repeatOne : now == Mode::repeatOne ? Mode::shuffle : Mode::repeatAll);
            showAutoDj();
        };
        library.onMixNow = [this] { mixNow(); };
        library.onPick = [this, pickOf](const LibraryList::PickedRow& row) {
            autoDj.pick(pickOf(row));
            showAutoDj();
        };
        library.onRowsChanged = [this] { autoDj.listChanged(); };
        showAutoDj();
    }

    void mixNow()
    {
        autoDj.mixNow();
        showAutoDj();
    }

    // The library's keys, its hint line and the NEXT badge.
    void showAutoDj()
    {
        showAutoDjState();
        // On the playing deck's beat: the other deck's keys blink on it.
        const auto playing = autoDj.playingDeck();
        library.showMixNowBeat(deckCommands.lamps(1 - playing, DeckSync::nowSeconds()).beatOn);
    }

    void showAutoDjState()
    {
        const auto now = autoDj.shown();
        if (autoDjShown == now)
            return;
        autoDjShown = now;
        LibraryList::AutoDjState state;
        state.on = now.on;
        if (now.mixPercent)
            state.keyText = "MIX " + juce::String(*now.mixPercent) + " %";
        state.modeText = autoDjModeText(now.mode);
        state.notice = now.notice;
        if (!now.next.empty())
            state.next = juce::File(juce::String::fromUTF8(now.next.c_str()));
        state.nextOccurrence = now.nextOccurrence;
        state.canMixNow = now.canMixNow;
        state.mixNowArmed = now.mixNowArmed;
        library.showAutoDj(state);
    }

    // ---- NEW a3mkv (the STEM page's dialog) -------------------------------------------------------------------

    // The set is only shown and selected in the library, never loaded: the scan that takes it in selects it.
    void newSetCreated(const juce::File& file, const juce::String& message)
    {
        newSetToSelect = file;
        newSetMessage = message;
        showStatus(message);
        startScan();
    }

    void selectNewSet()
    {
        if (newSetToSelect == juce::File())
            return;
        const auto selected = library.selectFile(newSetToSelect);
        showStatus(newSetMessage + (selected ? " It is selected in the library." : ""));
        newSetToSelect = juce::File();
    }

    // ---- EDIT TAGS (mockup tunes-tag-editor-2026-12-17) ----------------------------------------------------------

    void wireTagEditor()
    {
        auto& editor = trackPages.tagEditor();
        trackPages.onEditTags = [this] { openTagEditor(); };
        editor.onVocabularyChanged = [this](const tags::Vocabulary& changed) {
            vocabularyChanged(changed);
            trackPages.tagsPage().setVocabulary(changed);
        };
        editor.onStatus = [this](const juce::String& text) { showStatus(text); };
        editor.onShowTracks = [this](const juce::String& tag) { showTracksTagged(tag); };
    }

    void openTagEditor()
    {
        if (tagWriteRunning || nextTagWrite)
            return showStatus("A tag is still being written: EDIT TAGS again in a moment");
        auto& editor = trackPages.tagEditor();
        editor.open(
            vocabulary, [this](const std::vector<tagedit::Change>& changes) { return rewriteTags(changes); },
            [this](const std::vector<tagedit::TrackTags>& before) { return restoreTags(before); });
        editor.setLibrary(libraryTags());
        trackPages.showTagEditor();
        showStatus("EDIT TAGS: changes are written into the tracks at once; UNDO until you leave this page");
    }

    // The present tracks' myTags, as the index holds them (the editor's counts and suggestions).
    std::vector<juce::StringArray> libraryTags() const
    {
        std::vector<juce::StringArray> out;
        for (const auto& track : index.tracks())
            if (!track.missing)
                out.push_back(track.myTags);
        return out;
    }

    // Every present track the changes touch: its own myTags through them (rewriteMyTags, in place); the index, the
    // decks and the editor take the files as they now are.
    tagedit::WriteReport rewriteTags(const std::vector<tagedit::Change>& changes)
    {
        juce::Array<juce::File> files;
        for (const auto& track : index.tracks())
            if (!track.missing
                && std::any_of(changes.begin(), changes.end(), [&](const tagedit::Change& c) { return tagedit::affects(c, track.myTags); }))
                files.add(track.file);
        tagedit::WriteReport report;
        for (const auto& file : files)
        {
            juce::StringArray before;
            const auto saved = rewriteMyTags(file, [&changes](juce::StringArray myTags) {
                for (const auto& change : changes)
                    myTags = tagedit::apply(change, myTags);
                return myTags;
            }, before);
            if (saved.ok())
                report.before.push_back({file, before});
            else
                report.refused.add(saved.error.fromFirstOccurrenceOf("Not saved: ", false, false));
        }
        tagsWritten(report.before);
        return report;
    }

    tagedit::WriteReport restoreTags(const std::vector<tagedit::TrackTags>& before)
    {
        tagedit::WriteReport report;
        for (const auto& track : before)
        {
            juce::StringArray was;
            const auto saved = rewriteMyTags(track.file, [&track](juce::StringArray) { return track.myTags; }, was);
            if (saved.ok())
                report.before.push_back({track.file, was});
            else
                report.refused.add(saved.error.fromFirstOccurrenceOf("Not saved: ", false, false));
        }
        tagsWritten(report.before);
        if (!report.refused.isEmpty())
            showProblem("Not undone on " + juce::String(report.refused.size()) + " files: " + report.refused.joinIntoString("; "));
        return report;
    }

    // Files the tag editor wrote: the index reads them again, a deck holding one takes it as saved.
    void tagsWritten(const std::vector<tagedit::TrackTags>& written)
    {
        bool indexChanged = false;
        for (const auto& track : written)
            indexChanged = index.refreshFile(track.file) || indexChanged;
        for (int deck = 0; deck < DeckEngine::decks; ++deck)
        {
            const auto loaded = session.trackOf(deck);
            if (loaded == nullptr
                || std::none_of(written.begin(), written.end(), [&](const tagedit::TrackTags& t) { return t.file == loaded->file; }))
                continue;
            auto updated = std::make_shared<LoadedTrack>(*loaded);
            updated->open.data = a3t::openTrack(loaded->file).data;
            updated->stamp = stampOf(loaded->file);
            if (saveBase.file == loaded->file)
                saveBase.stamp = updated->stamp;
            session.updateTrack(deck, updated);
            trackPages.trackSaved(deck, updated);
            trackPages.tagsSaved(deck, updated->open.data.track.myTags);
        }
        if (indexChanged)
        {
            showLibrary();
            saveIndex();
        }
        trackPages.tagEditor().setLibrary(libraryTags());
    }

    // SHOW THE N TRACKS: the editor closes, PLAY's library shows its TAGS view filtered on the tag alone.
    void showTracksTagged(const juce::String& tag)
    {
        trackPages.closeTagEditor();
        tabBar.select(tabs::Tab::play);
        library.setView(LibraryList::View::tags);
        library.clearTags();
        library.toggleTag(tag);
        showStatus(tag + ": " + library.countText());
    }

    // ---- TAGS (mockup tunes-tags-2026-12-17) ------------------------------------------------------------------

    // The vocabulary lies beside the library index (tags.json); a file that cannot be read is kept as it is and
    // this run works with the defaults without writing over it.
    juce::File vocabularyFile() const
    {
        return indexFile == juce::File() ? juce::File() : tags::vocabularyFileBeside(indexFile);
    }

    // The ANALYZE chain's last step, on in every run the window starts: the Discogs token as Settings keeps it, the
    // vocabulary beside the index, Discogs reached as Settings' token check reaches it.
    enrichset::Place enrichPlace() const
    {
        enrichset::Place place;
        place.enabled = true;
        place.environment = tokenPlace.environment;
        place.home = tokenPlace.home;
        place.vocabularyFile = vocabularyFile();
        place.makeTransport = tokenPlace.makeDiscogsWeb;
        return place;
    }

    void loadVocabulary()
    {
        juce::String error;
        if (vocabularyFile() != juce::File() && !vocabulary.load(vocabularyFile(), error))
        {
            vocabularyWritable = false;
            showProblem("Tags not read, the default groups for now: " + error);
        }
        library.setVocabulary(vocabulary);
        trackPages.tagsPage().setVocabulary(vocabulary);
    }

    void vocabularyChanged(const tags::Vocabulary& changed)
    {
        vocabulary = changed;
        library.setVocabulary(vocabulary);
        juce::String error;
        if (vocabularyWritable && vocabularyFile() != juce::File() && !vocabulary.save(vocabularyFile(), error))
            showProblem("The tags were not saved: " + error);
    }

    // A tap on the TAGS page: myTags alone into the shown file; the page shows them at once. Review M4: the write runs
    // on its own thread (a file whose new head does not fit its reserve is copied whole, which takes seconds), one at
    // a time; taps made meanwhile are coalesced, the last one asked is written next. The deck, the pages and the
    // library's row take the file as it now is when the write is back.
    struct TagWrite
    {
        juce::File file;
        juce::StringArray myTags;
    };

    void writeTags(const juce::StringArray& myTags)
    {
        const auto track = session.track();
        if (track == nullptr)
            return;
        nextTagWrite = TagWrite{track->file, myTags};
        trackPages.tagsPage().setMyTags(myTags);
        if (!tagWriteRunning)
            startTagWrite();
    }

    void startTagWrite()
    {
        if (!nextTagWrite)
            return;
        const auto write = *std::exchange(nextTagWrite, std::nullopt);
        if (saveBase.file != write.file)
            return showProblem("Tags not written: " + write.file.getFileName() + " is no longer the selected track");
        tagWriteRunning = true;
        juce::Component::SafePointer<Content> self(this);
        tagPool.addJob([self, base = saveBase, write] {
            auto saved = saveMyTags(base, write.myTags);
            juce::MessageManager::callAsync([self, write, saved = std::move(saved)] {
                if (self != nullptr)
                    self->tagWriteDone(write, saved);
            });
        });
    }

    void tagWriteDone(const TagWrite& write, const SaveResult& saved)
    {
        tagWriteRunning = false;
        const auto track = session.track();
        const auto stillShown = track != nullptr && track->file == write.file;
        if (!saved.ok())
        {
            nextTagWrite.reset(); // built on what did not land
            showProblem(saved.error);
            if (stillShown && trackPages.edit() != nullptr)
                trackPages.tagsPage().setMyTags(trackPages.edit()->myTags());
            return;
        }
        if (stillShown)
        {
            saveBase.stamp = saved.stamp;
            const auto deck = session.transport().selected();
            auto updated = std::make_shared<LoadedTrack>(*track);
            updated->open.data = a3t::openTrack(track->file).data;
            updated->stamp = saved.stamp;
            session.updateTrack(deck, updated);
            trackPages.trackSaved(deck, updated);
            trackPages.tagsSaved(updated->open.data.track.myTags);
            if (nextTagWrite)
                trackPages.tagsPage().setMyTags(nextTagWrite->myTags); // a tap made meanwhile stays shown
        }
        if (index.refreshFile(write.file))
        {
            showLibrary();
            saveIndex();
        }
        showProblem({});
        const auto set = tags::setTags(write.myTags, vocabulary);
        showStatus("Tags of " + write.file.getFileName() + ": "
                   + (set.isEmpty() ? juce::String("none") : set.joinIntoString(", ")));
        startTagWrite();
    }

    // LOOK UP, on its own thread (a request takes seconds and MusicBrainz asks for a pause between two): the
    // token is read here, at the press, and never kept. The answer comes back on the message thread.
    void lookUp(const enrichment::TrackIdentity& identity, std::function<void(enrichment::LookupResult)> done)
    {
        juce::StringPairArray environment;
        environment.set("DISCOGS_TOKEN", juce::SystemStats::getEnvironmentVariable("DISCOGS_TOKEN", {}));
        juce::String problem;
        const auto token = discogs::readToken(environment, juce::File::getSpecialLocation(juce::File::userHomeDirectory), problem);
        lookupPool.addJob([identity, token = token.value_or(std::string()), done = std::move(done)] {
            CurlTransportSettings settings;
            settings.connectTimeoutMs = 10000;
            settings.requestTimeoutMs = 20000;
            CurlHttpTransport transport(settings);
            auto result = enrichment::lookupAll(identity, token, transport, enrichment::sleepingWaiter());
            juce::MessageManager::callAsync([done, result = std::move(result)] { done(result); });
        });
    }

    // The deck plays to the edited grid at once (sync, quantize, the beat shown); the file only at SAVE.
    void giveDeckTheGrid(int deck)
    {
        const auto* edit = trackPages.editOf(deck);
        if (edit == nullptr || !edit->grid().grid())
            return;
        const auto& grid = *edit->grid().grid();
        session.decks().deck(deck).player().setBeatGrid(BeatGrid{grid.bpm, grid.firstBeat});
    }

    bool undoTrackPage(bool redo)
    {
        auto* edit = trackPages.edit();
        if (edit == nullptr)
        {
            refuseReadOnly();
            return true;
        }
        trackPages.gridPage().press(redo ? GridPage::Action::redo : GridPage::Action::undo);
        return true;
    }

    // The pages' edits into the file, then the deck's track is the file as it now is (no reload: it plays on).
    bool saveTrackEdits()
    {
        const auto saved = trackPages.save(saveBase);
        if (!saved.ok())
        {
            showProblem(saved.error);
            return false;
        }
        saveBase.stamp = saved.stamp;
        const auto deck = session.transport().selected();
        if (const auto track = session.track())
        {
            auto updated = std::make_shared<LoadedTrack>(*track);
            updated->open.data = a3t::openTrack(track->file).data;
            updated->stamp = saved.stamp;
            session.updateTrack(deck, updated);
            trackPages.trackSaved(deck, updated);
            showDeckViews(session.track());
        }
        showProblem({});
        showStatus("Saved " + saveBase.file.getFileName()
                   + ": track fields, stems and grid written, audio and attachments copied unchanged");
        return true;
    }

    // ---- separation (Plan 15.3) ----------------------------------------------------------------

    // The bar: a running job wins; then the shown original's own last word (a refusal here, or how
    // its job ended); else what separating it would do and cost.
    void refreshBar()
    {
        const auto track = session.track();
        const auto original = track != nullptr && track->originalOnly();
        const auto& job = separation.snapshot();
        if (separation.busy())
            originalOnly.showRunning(runningText(job),
                                     elapsedText(juce::Time::getMillisecondCounterHiRes() - job.startedMs));
        else if (original && refusedFile == track->file)
            originalOnly.showFailed(refusal, {}, track->separable);
        else if (original && job.input == track->file
                 && (job.state == SeparationState::failed || job.state == SeparationState::cancelled))
            originalOnly.showFailed(job.message, {}, track->separable);
        else if (original)
            showSeparationOffer(*track);
        const auto shown = original || separation.busy();
        if (originalOnly.isVisible() != shown)
        {
            originalOnly.setVisible(shown);
            resized();
        }
    }

    static juce::String runningText(const SeparationSnapshot& job)
    {
        auto text = (job.analyseOnly ? "Analysing " : "Separating ") + job.input.getFileName();
        if (job.total > 1)
            text << " (" << job.number << " of " << job.total << ")";
        return text + ": " + separationStageText(job.stage);
    }

    void showSeparationOffer(const LoadedTrack& track)
    {
        const juce::String original = "Original only: no stems, grid or events.";
        if (!track.separable)
            return originalOnly.showUnavailable(original, "Not separable: " + track.notSeparable);
        const auto& roots = store.get().libraryRoots;
        if (roots.isEmpty())
            return originalOnly.showUnavailable(original, noFolderText);
        const auto& layout = track.open.layout;
        const auto seconds = layout.sampleRate > 0 ? (double)layout.lengthFrames / layout.sampleRate : 0.0;
        juce::String ignored;
        const auto endpoint = readSeparationEndpoint(tokenPlace.home, ignored).value_or(juce::String());
        originalOnly.showReady(original + " Separate stems makes " + libraryTargetFor(roots[0], track.file).getFileName()
                                   + " in " + roots[0].getFileName() + ".",
                               trackCostHint(store.get(), endpoint, seconds));
    }

    // The shown original, by its key.
    void separateShown()
    {
        const auto track = session.track();
        if (track == nullptr || !track->originalOnly() || !track->separable)
            return;
        requestSeparation({track->file});
    }

    // Several separable originals dropped at once: the library's drop, as a folder.
    void offerToSeparate(const std::vector<juce::File>& files)
    {
        juce::StringArray paths;
        for (const auto& file : files)
            paths.add(file.getFullPathName());
        dropIntoLibrary(paths);
    }

    // Originals or folders of them dropped (DropPlan.h): planned, asked once (with the one-time notice
    // when it is due), then queued: separation and the ANALYZE chain per track, unattended.
    void dropIntoLibrary(const juce::StringArray& paths)
    {
        const auto& roots = store.get().libraryRoots;
        if (roots.isEmpty())
            return showProblem(noFolderText);
        juce::String problem;
        if (!resolveSeparationEndpoint({}, tokenPlace.environment, tokenPlace.home, problem))
            return showProblem("Separation not started: " + problem + " (Settings, SEPARATION)");
        const auto plan = planDrop(collectDroppedAudio(paths), roots[0], libraryFacts(roots));
        if (plan.nothingToDo())
            return showStatus(plan.nothingText());
        juce::String ignored;
        const auto endpoint = readSeparationEndpoint(tokenPlace.home, ignored).value_or(juce::String());
        auto question = plan.question(roots[0], trackCostHint(store.get(), endpoint, plan.separateSeconds));
        const auto notice = plan.toSeparate > 0 && separationNoticeDue(store.get());
        if (notice)
            question = separationNoticeText(store.get().provider) + "\n\n" + question;
        juce::Component::SafePointer<Content> self(this);
        owner.askToQueue(question, [self, plan, notice](bool yes) {
            auto* content = self.getComponent();
            if (content == nullptr || !yes)
                return;
            if (notice)
                content->store.update([](Settings& s) { s.separationNoticeSeen = true; });
            content->queuePlan(plan);
        });
    }

    void queuePlan(const DropPlan& plan)
    {
        for (const auto& track : plan.tracks)
        {
            if (track.work == DropWork::skip)
                continue;
            const auto analyseOnly = track.work == DropWork::analyseOnly;
            separation.add({analyseOnly ? track.set : track.source.file, track.set.getParentDirectory(),
                            store.get().models, PlaceChoice::newName, analyseOnly, track.work == DropWork::addStems});
        }
        showStatus("Queued " + juce::String(plan.queued()) + " of "
                   + juce::String((int)plan.tracks.size()) + " dropped tracks; " + juce::String(plan.skipped())
                   + " skipped");
    }

    void queueRunEnded(const QueueReport& report)
    {
        showStatus(report.summary());
        if (!report.problems.empty() && report.jobs() > 1 && owner.tellReport)
            owner.tellReport("Separation and analysis finished", report.details());
    }

    // What the CLI would refuse before any request is refused here, before the notice; then the
    // notice (once ever), then each file's name in the library folder, then the queue.
    void requestSeparation(std::vector<juce::File> files)
    {
        if (files.empty())
            return;
        if (store.get().libraryRoots.isEmpty())
            return refuseSeparation(files.front(), noFolderText);
        juce::String problem;
        if (!resolveSeparationEndpoint({}, tokenPlace.environment, tokenPlace.home, problem))
            return refuseSeparation(files.front(), "Separation not started: " + problem + " (Settings, SEPARATION)");
        juce::Component::SafePointer<Content> self(this);
        afterNotice([self, files] {
            if (auto* content = self.getComponent())
                content->placeAndQueue(files, 0);
        });
    }

    void refuseSeparation(const juce::File& file, const juce::String& text)
    {
        refusal = text;
        refusedFile = file;
        if (owner.onStatus)
            owner.onStatus(text);
        refreshBar();
    }

    void afterNotice(std::function<void()> then)
    {
        if (!separationNoticeDue(store.get()))
            return then();
        juce::Component::SafePointer<Content> self(this);
        owner.askNotice(separationNoticeText(store.get().provider), [self, then](bool acknowledged) {
            auto* content = self.getComponent();
            if (content == nullptr || !acknowledged)
                return;
            content->store.update([](Settings& s) { s.separationNoticeSeen = true; });
            then();
        });
    }

    // File `next` and the ones after it: a taken name asks first.
    void placeAndQueue(std::vector<juce::File> files, size_t next)
    {
        if (next >= files.size())
            return;
        const auto file = files[next];
        const auto folder = store.get().libraryRoots[0];
        const auto target = libraryTargetFor(folder, file);
        if (!target.exists())
        {
            queueSeparation(file, folder, PlaceChoice::newName);
            return placeAndQueue(std::move(files), next + 1);
        }
        juce::Component::SafePointer<Content> self(this);
        owner.askCollision(target.getFileName(), [self, files, next, file, folder](std::optional<PlaceChoice> choice) {
            auto* content = self.getComponent();
            if (content == nullptr)
                return;
            if (choice)
                content->queueSeparation(file, folder, *choice);
            content->placeAndQueue(files, next + 1);
        });
    }

    void queueSeparation(const juce::File& file, const juce::File& folder, PlaceChoice choice)
    {
        if (refusedFile == file)
            refusedFile = juce::File();
        if (!separation.add({file, folder, store.get().models, choice}))
            return showStatus(file.getFileName() + " is being separated already");
        showStatus("Separating " + file.getFileName() + " into " + folder.getFullPathName());
    }

    // SHIFT (the header's key or the keyboard's) and ANALYZE: sets that hold an analysis are analysed again,
    // as SHIFT turns a pad press into its other action.
    void analyse(juce::Array<juce::File> files)
    {
        const auto force = shiftKey.state().take(juce::ModifierKeys::currentModifiers.isShiftDown());
        if (!analyzeJob.start(files, force, setsOnTheDecks()))
            return showStatus("ANALYZE: one run at a time; the running one goes on");
        analysing = std::move(files);
        showProblem({});
        showStatus("ANALYZE: " + juce::String(analysing.size()) + (analysing.size() == 1 ? " track" : " tracks")
                   + (force ? " to the separation server, analysed again" : " to the separation server"));
    }

    // The sets the decks hold (the pages edit the selected deck's): ANALYZE writes theirs into a sidecar, not the file.
    juce::Array<juce::File> setsOnTheDecks() const
    {
        juce::Array<juce::File> sets;
        for (int deck = 0; deck < DeckEngine::decks; ++deck)
            if (const auto loaded = session.trackOf(deck); loaded != nullptr)
                sets.addIfNotAlreadyThere(loaded->file);
        return sets;
    }

    void analysisFinished(const AnalyzeReport& report)
    {
        // The analysed files were rewritten in place: the index and a deck holding one take them as saved.
        std::vector<tagedit::TrackTags> rewritten;
        for (const auto& file : analysing)
            rewritten.push_back({file, {}});
        analysing.clear();
        if (report.analysed > 0)
            tagsWritten(rewritten);
        if (!report.ok)
            return showProblem("ANALYZE failed: " + report.message);
        showStatus("ANALYZE: " + report.message);
    }

    void separationFinished(const SeparationSnapshot& job)
    {
        if (job.state != SeparationState::done)
        {
            showStatus(job.input.getFileName()
                       + (job.state == SeparationState::cancelled ? ": separation cancelled" : ": separation failed")
                       + " (the bar says why); nothing was written to the library");
            if (owner.onStatus)
                owner.onStatus(job.message);
            return refreshBar();
        }
        startScan(); // the library index takes the new file
        const auto deck = session.transport().selected();
        const auto track = session.track();
        const auto shown = track != nullptr && track->file == job.input;
        // SHIFT is for the next press, not for a job that ends.
        if (shown && loadAllowed(deck, false))
            return loadInto(deck, job.result, job.message, false);
        if (shown)
            return showStatus((job.message.isEmpty() ? juce::String() : job.message + "; ") + job.result.getFileName()
                              + " is in the library; deck " + deckLetter(deck) + " plays on");
        if (job.notAnalysed || job.stemsMissing.isNotEmpty())
            return showStatus(job.message);
        showStatus((job.analyseOnly ? "Analysed " : "Separated ") + job.input.getFileName() + ": "
                   + job.result.getFileName() + " is in the library");
    }

    MainWindow& owner;
    TabBar tabBar;
    GearKey gear;
    LibraryDivider divider;
    juce::Rectangle<int> dualArea; // what the PLAY page's layout was given, for the divider's share
    // On the desktop, so it also serves the Settings window; without one, no setTooltip in the GUI shows anything.
    // JUCE has no off switch for a TooltipWindow, so "tooltips off" is: there is none.
    std::unique_ptr<juce::TooltipWindow> tooltips;
    juce::File indexFile;
    SettingsStore store;
    TokenPlace tokenPlace;
    juce::File workRoot; // where separation jobs stage their files
    std::unique_ptr<SettingsWindow> settingsWindow;
    LibraryIndex index;
    bool indexWritable = true;
    tags::Vocabulary vocabulary;      // the TAGS page's and the library filter's groups and tags
    bool vocabularyWritable = true;   // false: tags.json could not be read and is not written over
    EditorSession session;
    // After the session, whose preview it hands the decoder to: it goes first.
    std::unique_ptr<ZoneOutputs> output;
    TransportBar transport;
    MixerPanel mixer{session.decks().mixer()};
    StemLanes lanesA{session.decks().mixer(), 0}, lanesB{session.decks().mixer(), 1};
    std::array<StemLanes*, DeckEngine::decks> stemLanes{&lanesA, &lanesB};
    OutputLevels outputLevels{session.decks().mixer()};
    BlockControl block;
    WaveformStrip strip;
    std::unique_ptr<EventDocument> document;
    std::unique_ptr<EventPublisher> publisher; // after the document: it goes first
    std::unique_ptr<SphereRec> rec;            // after the document: it goes first
    SaveBase saveBase;
    int stemCount = 0;
    std::array<ParkedEditor, DeckEngine::decks> parked;
    std::array<std::shared_ptr<const LoadedTrack>, DeckEngine::decks> shownTrack; // what the dual view's strips hold
    std::array<int, DeckEngine::decks> deckStem{}; // the stem each deck's editor was left on
    DeckHeader deckA{"A"}, deckB{"B"};
    std::array<DeckHeader*, DeckEngine::decks> headers{&deckA, &deckB};
    HotCuePads padsA{"A"}, padsB{"B"};
    std::array<HotCuePads*, DeckEngine::decks> padRows{&padsA, &padsB};
    JumpTile jumpA{"A"}, jumpB{"B"};
    std::array<JumpTile*, DeckEngine::decks> jumpTiles{&jumpA, &jumpB};
    ShiftKey shiftKey; // the header's one SHIFT, for both decks and both pages
    Quantize quantize; // the header's one QUANTIZE and its step, for the shot keys, the hot cues and REC
    QuantizeKeys quantizeKeys{quantize};
    std::array<HotCues, DeckEngine::decks> hotCues; // each deck's pads, whether its deck is shown or not
    std::array<LoopModel, DeckEngine::decks> loops;  // each deck's loops, likewise
    std::optional<double> playheadBeat;
    const EditorStyle editorStyle = editorStyleFromPalette(); // before the widgets that read it
    EventPanel panel{editorStyle};
    // The editor's viewers (EDIT), in SphereView::View's and editpage::Viewer's order: TOP, SIDE, 3D.
    SphereView viewTop{editorStyle}, viewSide{editorStyle}, viewTilt{editorStyle};
    std::array<SphereView*, editpage::viewerCount> viewers{&viewTop, &viewSide, &viewTilt};
    std::vector<StemDirection> editorDirections; // what the viewers show: the stems at the playhead
    SphereView& viewerFor(SphereView::View view) { return *viewers[(size_t)view]; }
    EventTile eventTile;            // EDIT's workflow row: 1 EVENT (with MOVE, UNDO, REDO)
    StartTile startTile;            // 2 START POSITION
    LengthTile lengthTile;          // 3 LENGTH
    ShotSettings shotSettings;      // 4 AZIMUTH (with SPEED), 6 ELEVATION
    WidthTile widthTile;            // 7 WIDTH, between 6 ELEVATION and 8 NEXT
    NextTile nextTile;              // 8 NEXT
    editpage::KeyLook listenLook;   // before the key that uses it: it goes last
    juce::TextButton listenKey;     // LISTEN EVENT, under the hot cue pads
    editpage::KeyLook navLook;      // before the keys that use it
    std::array<std::array<juce::TextButton, 2>, DeckEngine::decks> navKeys; // a deck's < and > in EDIT's deck bar
    std::vector<juce::File> libraryOrder; // the whole library by path, for them
    bool listening = false;         // LISTEN EVENT loops the selected event
    bool goodHeld = false;          // the T key is down: the keyboard's repeat does not toggle again
    ShotDefaults shotDefaults;      // what the next new shot gets, while no shot is selected
    editpage::Layout editLayout;    // EDIT's rects as last laid out
    const EditorStyle domeStyle = domeStyleFromPalette(); // LIVE's own spheres; the editor's stay flat
    SphereView sphereA{domeStyle}, sphereB{domeStyle};
    std::array<SphereView*, DeckEngine::decks> deckSpheres{&sphereA, &sphereB};
    std::array<DeckDome, DeckEngine::decks> deckDomes{DeckDome{sphereA, session.decks().mixer(), 0},
                                                      DeckDome{sphereB, session.decks().mixer(), 1}};
    SphereBlobs blobsA{sphereA, 0}, blobsB{sphereB, 1};
    std::array<SphereBlobs*, DeckEngine::decks> deckBlobs{&blobsA, &blobsB};
    std::array<WaveformStrip, DeckEngine::decks> dualStrips; // the dual view's own, one a deck
    std::array<DeckOverview, DeckEngine::decks> overviews;
    LibraryList library;
    // The frames' share of the PLAY page (the divider), for this run.
    std::optional<float> deckShare; // where the divider was dragged to; none: where the layout puts it
    OriginalOnlyBar originalOnly;
    TrackPages trackPages; // the editor's STEM, GRID and CUE pages
    juce::ThreadPool lookupPool{1}; // LOOK UP's requests: one at a time, joined at quit
    // The TAGS page's writes (review M4): one at a time, off the message thread; the next one waits here, coalesced.
    std::optional<TagWrite> nextTagWrite;
    bool tagWriteRunning = false;
    juce::ThreadPool tagPool{1};
    // After the bar: it goes first, so a job's last report never reaches a bar that is gone.
    SeparationQueue separation{
        prepareRunner({tokenPlace.home, tokenPlace.environment, tokenPlace.makeClient, workRoot, enrichPlace(), analyzekey::libKeyFinderPlace()}), {},
        analyzeRunner({tokenPlace.home, tokenPlace.environment, tokenPlace.makeClient, workRoot, enrichPlace(), analyzekey::libKeyFinderPlace()})};
    // The library's ANALYZE: `a3tunes analyze` on the selected sets, one run at a time.
    AnalyzeJob analyzeJob{AnalyzePlace{tokenPlace.home, tokenPlace.environment, tokenPlace.makeClient, enrichPlace(), analyzekey::libKeyFinderPlace()}};
    juce::Array<juce::File> analysing; // the running run's sets
    juce::String refusal;  // why the last Separate press was refused before any job
    juce::File refusedFile; // the original it was refused for
    ShotKeys shotsA{shotHost(0)}, shotsB{shotHost(1)};
    std::array<ShotKeys*, DeckEngine::decks> deckShots{&shotsA, &shotsB};
    DeckTempoRow tempoA{0}, tempoB{1};
    std::array<DeckTempoRow*, DeckEngine::decks> tempoRows{&tempoA, &tempoB};
    std::array<int, DeckEngine::decks> tempoLoads{}; // the decks' load generations the rows have seen
    DeckSync deckSync{session.decks()};             // SYNC between A and B, local only
    DeckCommands deckCommands{session.decks()};     // PLAY and CUE, for the keys and the keyboard alike
    static constexpr int cueKeyCode = 'X';
    int cueKeyDeck = -1; // the deck whose CUE the keyboard holds; -1: none
    struct BendKey
    {
        int code;
        pitchbend::Direction direction;
        int deck = -1; // the deck the keyboard bends; -1: not held
    };
    std::array<BendKey, 2> bendKeys{{{',', pitchbend::Direction::slower}, {'.', pitchbend::Direction::faster}}};
    const std::array<int, DeckEngine::decks> headphoneKeyCodes{juce::KeyPress::F9Key, juce::KeyPress::F10Key};
    std::array<bool, DeckEngine::decks> headphoneKeyHeld{};
    struct JumpKey
    {
        int code;
        beatjump::Direction direction;
        bool held = false;
    };
    std::array<JumpKey, 2> jumpKeys{{{juce::KeyPress::leftKey, beatjump::Direction::back},
                                     {juce::KeyPress::rightKey, beatjump::Direction::forward}}};
    int loopKeyHeld = 0; // the key code of the loop key the keyboard holds; 0: none
    // The follow step, on the message thread at StemDeck's rhythm (its updateSync runs at 60 Hz).
    struct SyncTicker : juce::Timer
    {
        std::function<void()> tick;
        void timerCallback() override { tick(); }
    } syncTicker;
    AutoDjWindow autoDjWindow{*this};
    TunesAutoDj autoDj{autoDjWindow}; // off at every start
    std::optional<TunesAutoDj::Shown> autoDjShown; // what the library shows of it
    juce::Label status;  // what happens now
    juce::Label problem; // the last thing that went wrong; a file's goes when the next track opens
    juce::String deviceProblem;
    juce::String trackNote; // the rig's sidecar of the shown track (RigSidecar::note)
    bool dropHover = false;  // files are being dragged over the window
    int dragDeck = -1;       // the deck a dragged library row would load into; -1: none
    dualview::Layout dualLayout; // the PLAY tab's rects as last laid out

private:
    // What deck `deck`'s shot keys work on: its preview's shot engine, its document (the shown one or
    // the parked one), its editor's stem, its playhead now (not the timer's); 3D REC only while it is
    // the selected deck. An on-screen press selects the deck first (onTouched), so a press always
    // finds it selected.
    ShotKeys::Host shotHost(int deck)
    {
        ShotKeys::Host host;
        const auto isSelected = [this, deck] { return deck == session.transport().selected(); };
        const auto deckReadOnly = [this, deck] {
            const auto track = session.trackOf(deck);
            return track != nullptr && track->originalOnly();
        };
        host.motion = [this, deck, deckReadOnly]() -> DeckMotion* {
            if (deckReadOnly())
                return nullptr;
            if (session.decks().spatialProblem().isNotEmpty())
                return nullptr;
            return &session.decks().deck(deck).spatialPorts().motion();
        };
        host.document = [this, deck, isSelected, deckReadOnly] {
            if (deckReadOnly())
                return (EventDocument*)nullptr;
            return isSelected() ? document.get() : parked[(size_t)deck].document.get();
        };
        host.stem = [this, deck] { return stemOf(deck); };
        host.shift = [this](bool keyboardShift) { return shiftKey.state().take(keyboardShift); };
        host.quantize = [this] { return quantize.shotsOnBeat(); };
        host.playing = [this, deck] { return session.decks().deck(deck).player().isPlaying(); };
        host.beatNow = [this, deck] {
            const auto track = session.trackOf(deck);
            const auto seconds = session.decks().deck(deck).player().getPosition();
            const auto beat = track != nullptr ? secondsToBeat(track->open.data, seconds) : std::nullopt;
            return beat.value_or(std::numeric_limits<double>::quiet_NaN());
        };
        host.recArmed = [this, isSelected] { return isSelected() && panel.recArmed(); };
        host.editing = [this, isSelected] {
            return isSelected() && !dualPage();
        };
        host.typing = [] {
            return dynamic_cast<juce::TextEditor*>(juce::Component::getCurrentlyFocusedComponent()) != nullptr;
        };
        return host;
    }

    void wire()
    {
        tabBar.onEffect = [this](tabs::Effect effect) {
            if (effect == tabs::Effect::showPage || effect == tabs::Effect::mark)
                showPage();
        };
        gear.onClick = [this] { openSettings(); };
        deckCommands.onChange = [this](int deck, bool moved) {
            if (moved)
                recentreViews(deck);
            refreshTransport();
        };
        // The divider's share is kept for the session; saving it waits for the Settings branch (OUTPUT plan).
        divider.onDrag = [this](int top) {
            deckShare = dualview::deckShareFor(dualArea, lineHeight(), top);
            resized();
        };
        divider.onReset = [this] {
            deckShare.reset();
            resized();
        };
        library.onOpen = [this](const juce::File& file) { openFile(file); };
        library.onLoad = [this](int deck, const juce::File& file) { openFileInto(deck, file); };
        for (int d = 0; d < DeckEngine::decks; ++d)
        {
            headers[(size_t)d]->onSelect = [this, d] { selectDeck(d); };
            headers[(size_t)d]->onTimeTap = [this] { swapTimes(); };
            headers[(size_t)d]->onPlay = [this, d] { deckCommands.play(d); };
            headers[(size_t)d]->onCue = [this, d](bool down) { deckCommands.cue(d, down); };
            // PLAY and CUE are the tempo row's on the PLAY page (mockup play-mirrored), innermost by the mixer.
            tempoRows[(size_t)d]->onPlay = [this, d] { deckCommands.play(d); };
            tempoRows[(size_t)d]->onCue = [this, d](bool down) { deckCommands.cue(d, down); };
            tempoRows[(size_t)d]->onLoad = [this, d] { library.pressLoad(d); };
            tempoRows[(size_t)d]->onLoop = [this, d] { loopKeyPressed(d, &Content::pressLoop, [this, d] { beatLoop(d); }); };
            tempoRows[(size_t)d]->onLoopIn = [this, d] { loopKeyPressed(d, &Content::pressLoopIn, [this, d] { scaleLoop(d, 0.5); }); };
            tempoRows[(size_t)d]->onLoopOut = [this, d] { loopKeyPressed(d, &Content::pressLoopOut, [this, d] { scaleLoop(d, 2.0); }); };
            tempoRows[(size_t)d]->onLoopSize = [this](int beats) { setLoopBeats(beats); };
            // Deck B is deck A mirrored about the page's centre line.
            const auto mirrored = d == 1;
            headers[(size_t)d]->setMirrored(mirrored);
            padRows[(size_t)d]->setMirrored(mirrored);
            tempoRows[(size_t)d]->setMirrored(mirrored);
            deckShots[(size_t)d]->setMirrored(mirrored);
            dualStrips[(size_t)d].setDeckLanes(true); // events fill their lanes, loops lie over them
            padRows[(size_t)d]->onPad = [this, d](int pad) { pressHotCue(d, pad); };
            jumpTiles[(size_t)d]->onJump = [this, d](beatjump::Direction direction) { beatJump(d, direction); };
            jumpTiles[(size_t)d]->onSize = [this](int beats) { setJumpBeats(beats); };
            wireTempoRow(d);
            padRows[(size_t)d]->onDelete = [this, d] { toggleHotCueDelete(d); };
        }
        originalOnly.onSeparate = [this] { separateShown(); };
        originalOnly.onCancel = [this] {
            separation.cancel();
            showStatus("Cancelling the separation: the server's job is deleted");
        };
        separation.onChange = [this] { refreshBar(); };
        separation.onPlaced = [this](const juce::File&) { startScan(); }; // stage 1's set shows while its stems are made
        separation.onFinished = [this](const SeparationSnapshot& job) { separationFinished(job); };
        separation.onDrained = [this](const QueueReport& report) { queueRunEnded(report); };
        library.onAnalyze = [this](juce::Array<juce::File> files) { analyse(std::move(files)); };
        analyzeJob.onProgress = [this](const juce::String& line) { showStatus("ANALYZE: " + line); };
        analyzeJob.onFinished = [this](const AnalyzeReport& report) { analysisFinished(report); };
        library.onNewPlaylist = [this] { newPlaylist(); };
        wireLibrary();
        wireAutoDj();
        outputLevels.onMixChosen = [this](float mix) { store.update([mix](Settings& s) { s.phonesMix = mix; }); };
        library.onAddToPlaylist = [this](int playlist, std::vector<int> tracks) { addToPlaylist(playlist, tracks); };
        transport.onPlayPause = [this] { deckCommands.play(session.transport().selected()); };
        transport.onMode = [this](StripMode mode) { switchMode(mode); };
        transport.onFold = [this] { foldSidecar(); };
        transport.onSettings = [this] { openSettings(); };
        transport.onPreview = [this](bool on) {
            session.transport().setPreviewOn(on);
            showStatus(on ? "3D preview on: the stems binaurally, where the events place them"
                          : "3D preview off: the stems as a plain stereo sum");
        };
        transport.onPreviewMode = [this](PreviewMode mode) {
            session.decks().setEnvelopeHeld(mode == PreviewMode::full);
            showStatus(mode == PreviewMode::deck
                           ? "3D preview DECK: as StemDeck plays it, a stem rests in the bed and a shot lifts it"
                           : "3D preview FULL: every stem 3D where the events place it, shots move it");
        };
        for (int d = 0; d < DeckEngine::decks; ++d)
        {
            auto& row = *deckShots[(size_t)d];
            row.onRecorded = [this] {
                if (document == nullptr)
                    return;
                strip.setEvents(document->events());
                strip.setSelectedEvent(document->selected());
                panel.refresh();
                refreshEditor();
            };
            row.onStemKey = [this](int stem) { panel.chooseStem(stem); };
            row.onTouched = [this, d] { selectDeck(d); };
        }
        strip.onSelectStem = [this](int stem) { panel.chooseStem(stem); };
        strip.onSeek = [this](double seconds) {
            session.transport().seekFrames((juce::int64)(seconds * editorSampleRate));
            recentreViews(session.transport().selected());
            refreshTransport();
        };
        wireDualView();
        wireEditBars();
        wireEventHandles();
        wireTrackPages();
        session.onProgress = [this](const juce::String& text) { showStatus(text); };
        // A mode switch without a device reloads the deck, which takes its own events with the set: the edited ones go
        // again. Through a device it switches sets without a reload, and the events stay.
        session.onDeckReloaded = [this](int deck) {
            if (publisher != nullptr && deck == session.transport().selected())
                republishInto(session.decks().deck(deck), *publisher);
        };
        // A tap selects the event; SHIFT and a tap deletes it (one undo step).
        strip.onSelectEvent = [this](int index) {
            if (document == nullptr)
                return;
            document->select(index);
            panel.refresh();
            refreshEditor();
            if (shiftKey.state().take(juce::ModifierKeys::currentModifiers.isShiftDown()))
                return deleteSelectedEvent();
            if (listening)
                listenToSelected();
        };
        panel.onStemSelected = [this](int) {
            if (document == nullptr)
                return;
            strip.setSelectedEvent(document->selected());
            refreshEditor();
        };
        panel.onEdited = [this] {
            strip.setEvents(document->events());
            strip.setSelectedEvent(document->selected());
            refreshEditor();
        };
        panel.onRecChanged = [this](bool armed) {
            if (!armed && rec != nullptr)
                rec->release();
            // TOP sets the azimuth, SIDE the elevation; 3D only shows (2026-12-18).
            viewTop.setRecArmed(armed);
            viewSide.setRecArmed(armed);
        };
        // The panel's SNAP is QUANTIZE too: one switch, one step.
        panel.onSnapChanged = [this](std::optional<double> division) {
            quantize.setOn(division.has_value());
            if (division)
                quantize.setStep(*division);
        };
        viewTop.onBlob = [this](SphereView::Blob phase, SphereView::Direction direction) {
            auto value = recStart();
            value.azimuth = direction.azimuth;
            recBlob(phase, value);
        };
        viewSide.onBlob = [this](SphereView::Blob phase, SphereView::Direction direction) {
            auto value = recStart();
            value.elevation = direction.elevation;
            recBlob(phase, value);
        };
        // The title's S|O and each stem's W work on their own deck: chosen first, as a header press does; a stem's W
        // chooses its stem too and sets its live width (2026-12-18: it records no width events any more; a shot's
        // own width is WIDTH's).
        for (int d = 0; d < DeckEngine::decks; ++d)
            stemLanes[(size_t)d]->onWidth = [this, d](int stem, StemLanes::Drag drag, double width) {
                if (drag == StemLanes::Drag::begin)
                {
                    selectDeck(d);
                    panel.chooseStem(stem);
                }
                setLaneWidth(d, stem, width);
            };
        for (int d = 0; d < DeckEngine::decks; ++d)
            headers[(size_t)d]->onMode = [this, d](StripMode mode) {
                selectDeck(d);
                switchMode(mode);
            };
    }

    void timerCallback() override { refreshTransport(); }

    // QUANTIZE or its step changed: REC records paths on the new step, the panel's SNAP shows it, CUE snaps or not.
    void quantizeChanged() override
    {
        if (rec != nullptr)
            rec->setSnap(quantize.pathSnap());
        if (panel.snapDivision() != quantize.pathSnap())
            panel.chooseSnap(quantize.pathSnap());
        for (int d = 0; d < DeckEngine::decks; ++d) // CUE's snap is the player's own; a load keeps it
            session.decks().deck(d).player().setQuantize(quantize.shotsOnBeat());
    }

    // Ctrl+S, Ctrl+Z, Ctrl+Shift+Z (and Ctrl+Y, as many editors take it). No Ctrl+R: 3D is armed whenever
    // the 3D editor is shown.
    bool commandKey(const juce::KeyPress& key)
    {
        const auto code = juce::CharacterFunctions::toLowerCase((juce::juce_wchar)key.getKeyCode());
        if (code == ',')
        {
            openSettings();
            return true;
        }
        if (code == 's')
        {
            saveEdits();
            return true;
        }
        if (trackPage() && (code == 'z' || code == 'y'))
            return undoTrackPage(code == 'y' || key.getModifiers().isShiftDown());
        if (readOnly() && (code == 'z' || code == 'y'))
        {
            refuseReadOnly();
            return true;
        }
        const auto redo = code == 'y' || (code == 'z' && key.getModifiers().isShiftDown());
        if (code == 'z' || code == 'y')
        {
            if (rec != nullptr)
                rec->release();
            redo ? panel.pressRedo() : panel.pressUndo();
            return true;
        }
        return false;
    }

    // One step of a REC gesture at the playhead, then the views.
    // Where the stem REC works on stands: the selected position's start, else where the viewers show it. A drag in
    // TOP or SIDE changes one of its two angles and keeps the other.
    SphereRec::Value recStart() const
    {
        SphereRec::Value value;
        const auto stem = panel.shownStem();
        const auto* event = selectedEvent();
        if (event != nullptr && event->stem == stem && event->type == a3t::EventType::setpos)
        {
            value.azimuth = event->azimuth;
            value.elevation = event->elevation;
        }
        else if ((size_t)stem < editorDirections.size())
        {
            value.azimuth = editorDirections[(size_t)stem].azimuth;
            value.elevation = editorDirections[(size_t)stem].elevation;
        }
        return value;
    }

    void recBlob(SphereView::Blob phase, const SphereRec::Value& value)
    {
        const auto step = phase == SphereView::Blob::down   ? EventPanel::Gesture::begin
                          : phase == SphereView::Blob::move ? EventPanel::Gesture::move
                                                            : EventPanel::Gesture::end;
        recPosition(step, value);
    }

    // TOP's and SIDE's drags record positions; only WIDTH gives a shot a width (2026-12-18), so nothing records one.
    void recPosition(EventPanel::Gesture step, const SphereRec::Value& value)
    {
        if (rec == nullptr || readOnly() || !panel.canAdd())
            return;
        const auto beat = playheadBeat.value_or(std::numeric_limits<double>::quiet_NaN());
        if (step == EventPanel::Gesture::begin)
            rec->press(SphereRec::Target::position, value, beat, session.transport().playing(), panel.shownStem());
        else if (step == EventPanel::Gesture::move)
            rec->move(value, beat);
        else
            rec->release();
        afterRec();
    }

    // The dual view's strips and overviews: a press chooses the deck it is on, as its header does.
    void wireDualView()
    {
        for (int d = 0; d < DeckEngine::decks; ++d)
        {
            const auto seekDeck = [this, d](double seconds) {
                selectDeck(d);
                DeckTransport::seekPlayerToSeconds(session.decks().deck(d).player(), seconds);
                recentreViews(d);
                refreshTransport();
            };
            dualStrips[(size_t)d].onSeek = seekDeck;
            overviews[(size_t)d].onSeek = seekDeck;
            dualStrips[(size_t)d].onSelectStem = [this, d](int stem) {
                selectDeck(d);
                panel.chooseStem(stem);
            };
            dualStrips[(size_t)d].onSelectEvent = [this, d](int index) {
                selectDeck(d);
                if (document == nullptr)
                    return;
                document->select(index);
                panel.refresh();
                refreshEditor();
            };
        }
    }

    void afterRec()
    {
        strip.setEvents(document->events());
        strip.setSelectedEvent(document->selected());
        if (rec->notice().isNotEmpty() && rec->notice() != panel.notice())
            panel.showNotice(rec->notice());
        else
            panel.refresh();
        refreshEditor();
    }

    void switchMode(StripMode mode)
    {
        strip.setMode(mode);
        session.setMode(mode, [this](const juce::String& error) {
            if (error.isNotEmpty())
            {
                strip.setMode(session.mode());
                transport.setMode(session.mode());
                return showProblem("The " + modeName(session.mode()) + " stay: " + error);
            }
            transport.setPreviewEnabled(session.transport().previewApplies());
            showStatus("Playing the " + modeName(session.playingMode()));
        });
    }

    void showLibrary()
    {
        trackPages.stemPage().newSetDialog().setLibraryFolders(index.roots());
        library.setRoots(index.roots());
        library.setPlaylists(index.playlists);
        library.setTracks(index.tracks());
        rememberLibraryOrder();
        showNavKeys();
    }

    void saveIndex()
    {
        if (!indexWritable)
            return;
        juce::String error;
        if (!index.save(indexFile, error))
            showProblem("The library index was not saved: " + error);
    }

    // The settings' folders changed: a removed one's tracks go now, then the library is scanned.
    void rootsChanged()
    {
        for (const auto& root : index.roots())
            if (!store.get().libraryRoots.contains(root))
                index.removeRoot(root);
        index.setRoots(store.get().libraryRoots);
        showLibrary();
        saveIndex();
        startScan();
    }

    void applyPreviewDefaults()
    {
        const auto& settings = store.get();
        session.transport().setPreviewOn(settings.previewOn);
        transport.setPreviewOn(settings.previewOn);
        session.decks().setEnvelopeHeld(settings.previewMode == PreviewMode::full);
        transport.setPreviewMode(settings.previewMode);
    }

    // The library's strip and the window's look (2026-12-20): REFRESH, column choice, the tree's open nodes, a
    // playlist's rename; the choices are the settings'.
    void wireLibrary()
    {
        library.setShownColumns(librarycolumns::idsOf(store.get().libraryColumns));
        library.setOpenNodes(store.get().libraryOpen);
        library.onRefresh = [this] { startScan(ScanKind::full); };
        library.onColumnsChanged = [this](juce::Array<int> shown) {
            store.update([&shown](Settings& s) { s.libraryColumns = librarycolumns::wordsOf(shown); });
        };
        library.onOpenNodesChanged = [this](juce::StringArray keys) {
            store.update([&keys](Settings& s) { setLibraryOpen(s, keys); });
        };
        library.onRenamePlaylist = [this](int playlist, const juce::String& name) { return renamePlaylist(playlist, name); };
    }

    enum class ScanKind
    {
        full,     // every file looked at (start, REFRESH, Settings' folders)
        ifChanged // only the folders' times, a rescan when one changed (the window's look)
    };

    void startScan(ScanKind kind = ScanKind::full)
    {
        if (isScanning)
        {
            // The running scan walks the folders as they were; one more follows it (a look needs none).
            scanAgain = scanAgain || kind == ScanKind::full;
            return;
        }
        if (scanThread.joinable())
            scanThread.join();
        if (index.roots().isEmpty())
            return;
        isScanning = true;
        const auto scanningText = "Scanning " + juce::String(index.roots().size()) + " folder(s)";
        if (kind == ScanKind::full)
            showStatus(scanningText);
        juce::Component::SafePointer<Content> self(this);
        scanThread = std::thread([this, self, kind, scanningText, copy = index]() mutable {
            const auto started = juce::Time::getMillisecondCounterHiRes();
            // Only the destructor cancels; it joins before members go.
            if (kind == ScanKind::ifChanged)
            {
                const auto said = [self, scanningText] {
                    juce::MessageManager::callAsync([self, scanningText] {
                        if (auto* content = self.getComponent())
                            content->showStatus(scanningText + ": a folder changed");
                    });
                };
                const auto check = copy.rescanIfChanged(scanCancel, said);
                if (check == LibraryIndex::Check::cancelled)
                    return;
                if (check == LibraryIndex::Check::unchanged)
                {
                    juce::MessageManager::callAsync([self] {
                        if (auto* content = self.getComponent())
                            content->scanUnchanged();
                    });
                    return;
                }
            }
            else if (!copy.rescan(scanCancel))
                return;
            const auto ms = juce::Time::getMillisecondCounterHiRes() - started;
            juce::MessageManager::callAsync([self, copy = std::move(copy), ms]() mutable {
                if (auto* content = self.getComponent())
                    content->scanFinished(std::move(copy), ms);
            });
        });
    }

    // A look found every folder as it was: nothing to show, nothing to save.
    void scanUnchanged()
    {
        isScanning = false;
        if (std::exchange(scanAgain, false))
            rootsChanged();
    }

    void scanFinished(LibraryIndex scanned, double ms)
    {
        scanned.playlists = index.playlists; // changed here meanwhile, not by the scan
        index = std::move(scanned);
        isScanning = false;
        if (std::exchange(scanAgain, false))
            return rootsChanged();
        saveIndex();
        showLibrary();
        auto text = juce::String((int)index.tracks().size()) + " tracks in the library (scanned in "
                    + juce::String(ms / 1000.0, 1) + " s)";
        if (index.lastScanHitTheCap())
            text << "; stopped at " << maxLibraryFiles << " files";
        if (!index.playlistProblems().isEmpty())
            text << "; playlists not read: " << index.playlistProblems().joinIntoString("; ");
        showStatus(text);
        selectNewSet();
    }

    void newPlaylist()
    {
        std::set<juce::String> names;
        for (const auto& playlist : index.playlists)
            names.insert(playlist.name);
        if ((int)index.playlists.size() >= maxPlaylists)
            return showProblem("No more than " + juce::String(maxPlaylists) + " playlists");
        int n = 1;
        while (names.count("Playlist " + juce::String(n)) > 0)
            ++n;
        Playlist playlist;
        playlist.name = "Playlist " + juce::String(n);
        index.playlists.push_back(playlist);
        saveIndex();
        library.setPlaylists(index.playlists);
        showStatus("New playlist: " + playlist.name);
    }

    // The library's rename: the index renames the playlist and its file; empty when done, else why not.
    juce::String renamePlaylist(int playlist, const juce::String& name)
    {
        if (!indexWritable)
            return "The library index is not written this run: no playlist is renamed";
        if (playlist < 0 || playlist >= (int)index.playlists.size())
            return "No such playlist";
        const auto before = index.playlists[(size_t)playlist].name;
        juce::String error;
        if (!index.renamePlaylist(indexFile, playlist, name, error))
            return error;
        library.setPlaylists(index.playlists);
        showStatus("Playlist \"" + before + "\" is \"" + name + "\" now");
        return {};
    }

    void addToPlaylist(int playlist, const std::vector<int>& tracks)
    {
        if (playlist < 0 || playlist >= (int)index.playlists.size())
            return;
        auto& entries = index.playlists[(size_t)playlist].entries;
        for (auto track : tracks)
            if ((int)entries.size() < maxPlaylistEntries)
                entries.push_back(index.entryFor(track));
        saveIndex();
        library.setPlaylists(index.playlists);
        showStatus(juce::String((int)tracks.size()) + " added to " + index.playlists[(size_t)playlist].name);
    }

    std::atomic<bool> scanCancel{false};
    std::thread scanThread;
    bool isScanning = false;
    bool scanAgain = false;
    juce::File newSetToSelect;  // NEW a3mkv's set, selected once a scan has taken it in
    juce::String newSetMessage;
};

MainWindow::MainWindow(const juce::File& libraryRoot, const juce::File& indexFile, SettingsPlace place)
    : juce::DocumentWindow("A3 Tunes", palette::background, juce::DocumentWindow::allButtons, false)
{
    setUsingNativeTitleBar(true);
    askAboutUnsaved = [this](std::function<void(UnsavedChoice)> reply) {
        auto options = juce::MessageBoxOptions::makeOptionsYesNoCancel(
            juce::MessageBoxIconType::QuestionIcon, "Unsaved edits",
            "This track has edits that are not saved.", "Save", "Discard", "Cancel", this);
        // JUCE's results: 1 the first button, 2 the second, 0 the last (cancel, or the dialog closed).
        juce::AlertWindow::showAsync(options, [reply](int result) {
            reply(result == 1 ? UnsavedChoice::save : result == 2 ? UnsavedChoice::discard : UnsavedChoice::cancel);
        });
    };
    askToFold = [this](const juce::String& question, std::function<void(bool)> reply) {
        auto options = juce::MessageBoxOptions::makeOptionsOkCancel(juce::MessageBoxIconType::QuestionIcon,
                                                                    "Fold sidecar into file", question, "Fold",
                                                                    "Cancel", this);
        juce::AlertWindow::showAsync(options, [reply](int result) { reply(result == 1); });
    };
    askNotice = [this](const juce::String& notice, std::function<void(bool)> reply) {
        auto options = juce::MessageBoxOptions::makeOptionsOkCancel(juce::MessageBoxIconType::InfoIcon,
                                                                    "Before the first separation", notice,
                                                                    "OK, understood", "Cancel", this);
        juce::AlertWindow::showAsync(options, [reply](int result) { reply(result == 1); });
    };
    askCollision = [this](const juce::String& fileName, std::function<void(std::optional<PlaceChoice>)> reply) {
        auto options = juce::MessageBoxOptions::makeOptionsYesNoCancel(
            juce::MessageBoxIconType::QuestionIcon, "Name taken",
            fileName + " is already in the library folder. Replace it with the new one, keep both (the new one "
                       "gets a number), or cancel?",
            "Replace", "Keep both", "Cancel", this);
        // JUCE's results: 1 the first button, 2 the second, 0 the last (cancel, or the dialog closed).
        juce::AlertWindow::showAsync(options, [reply](int result) {
            reply(result == 1   ? std::optional<PlaceChoice>(PlaceChoice::replace)
                  : result == 2 ? std::optional<PlaceChoice>(PlaceChoice::keepBoth)
                                : std::nullopt);
        });
    };
    askToQueue = [this](const juce::String& question, std::function<void(bool)> reply) {
        auto options = juce::MessageBoxOptions::makeOptionsOkCancel(juce::MessageBoxIconType::QuestionIcon,
                                                                    "Separate and analyse the dropped tracks", question,
                                                                    "Start", "Cancel", this);
        juce::AlertWindow::showAsync(options, [reply](int result) { reply(result == 1); });
    };
    tellReport = [this](const juce::String& title, const juce::String& text) {
        auto options = juce::MessageBoxOptions::makeOptionsOk(juce::MessageBoxIconType::InfoIcon, title, text, "OK", this);
        juce::AlertWindow::showAsync(options, std::function<void(int)>());
    };
    content = new Content(*this, libraryRoot, indexFile, std::move(place));
    setContentOwned(content, false);
    setResizable(true, true);
    setResizeLimits(minimumWidth, minimumHeight, 1 << 15, 1 << 15);
    setBounds(initialBounds());
}

MainWindow::~MainWindow() = default;

void MainWindow::showOnDesktop()
{
    addToDesktop();
    setVisible(true);
    toFront(true);
    content->grabKeyboardFocus();
}

TrackPages& MainWindow::trackPages()
{
    return content->trackPages;
}

void MainWindow::openFile(const juce::File& file)
{
    content->openFile(file);
}

void MainWindow::showTrack(std::shared_ptr<const LoadedTrack> track)
{
    content->showTrack(std::move(track));
}

void MainWindow::showStatus(const juce::String& text)
{
    content->showStatus(text);
}

void MainWindow::showProblem(const juce::String& text)
{
    content->showProblem(text);
}

void MainWindow::showDeviceProblem(const juce::String& text)
{
    content->showProblem(text, true);
}

juce::String MainWindow::status() const
{
    const auto problem = content->problem.getText();
    return content->status.getText() + (problem.isEmpty() ? juce::String() : " | " + problem);
}

void MainWindow::checkLibrary()
{
    content->checkLibrary();
}

// Back to the front: files may have been copied into a library folder meanwhile. Away from it: the held keys are let go.
void MainWindow::activeWindowStatusChanged()
{
    juce::DocumentWindow::activeWindowStatusChanged();
    if (content == nullptr)
        return;
    if (!isActiveWindow())
        return content->keyboardLost();
    content->checkLibrary();
}

bool MainWindow::scanning() const
{
    return content->scanning();
}

bool MainWindow::idle() const
{
    const auto& session = content->session;
    return !content->scanning() && !session.loading()
           && (session.track() == nullptr || session.mode() == session.playingMode());
}

TabBar& MainWindow::tabBar()
{
    return content->tabBar;
}

GearKey& MainWindow::gearKey()
{
    return content->gear;
}

LibraryDivider& MainWindow::libraryDivider()
{
    return content->divider;
}

WaveformStrip& MainWindow::strip()
{
    return content->strip;
}

ShotSettings& MainWindow::shotSettings()
{
    return content->shotSettings;
}

EventTile& MainWindow::eventTile()
{
    return content->eventTile;
}

LengthTile& MainWindow::lengthTile()
{
    return content->lengthTile;
}

WidthTile& MainWindow::widthTile()
{
    return content->widthTile;
}

const std::vector<StemDirection>& MainWindow::viewerDirections() const
{
    return content->editorDirections;
}

StartTile& MainWindow::startTile()
{
    return content->startTile;
}

NextTile& MainWindow::nextTile()
{
    return content->nextTile;
}

juce::TextButton& MainWindow::listenKey()
{
    return content->listenKey;
}

EventPanel& MainWindow::eventPanel()
{
    return content->panel;
}

SphereView& MainWindow::viewer(SphereView::View view)
{
    return content->viewerFor(view);
}

SphereBlobs& MainWindow::sphereBlobs(int deck)
{
    return *content->deckBlobs[(size_t)deck];
}

SphereView& MainWindow::deckSphere(int deck)
{
    return *content->deckSpheres[(size_t)deck];
}

WaveformStrip& MainWindow::dualStrip(int deck)
{
    return content->dualStrips[(size_t)deck];
}

DeckOverview& MainWindow::deckOverview(int deck)
{
    return content->overviews[(size_t)deck];
}

EventDocument* MainWindow::document()
{
    return content->document.get();
}

LibraryList& MainWindow::library()
{
    return content->library;
}

TransportBar& MainWindow::transport()
{
    return content->transport;
}

ShotKeys& MainWindow::shotKeys()
{
    return content->selectedShots();
}

DeckTempoRow& MainWindow::tempoRow(int deck)
{
    return *content->tempoRows[(size_t)deck];
}

ShotKeys& MainWindow::shotKeys(int deck)
{
    return *content->deckShots[(size_t)deck];
}

EditorSession& MainWindow::session()
{
    return content->session;
}

const DeckSync& MainWindow::deckSync() const
{
    return content->deckSync;
}

Quantize& MainWindow::quantize()
{
    return content->quantize;
}

QuantizeKeys& MainWindow::quantizeKeys()
{
    return content->quantizeKeys;
}

ShiftKey& MainWindow::shiftKey()
{
    return content->shiftKey;
}

HotCuePads& MainWindow::hotCuePads(int deck)
{
    return *content->padRows[(size_t)deck];
}

JumpTile& MainWindow::jumpTile(int deck)
{
    return *content->jumpTiles[(size_t)deck];
}

const HotCues& MainWindow::hotCues(int deck) const
{
    return content->hotCues[(size_t)deck];
}

const LoopModel& MainWindow::loops(int deck) const
{
    return content->loops[(size_t)deck];
}

void MainWindow::pressLoopIn(int deck)
{
    content->pressLoopIn(deck);
}

void MainWindow::pressLoopOut(int deck)
{
    content->pressLoopOut(deck);
}

void MainWindow::beatLoop(int deck)
{
    content->beatLoop(deck);
}

void MainWindow::scaleLoop(int deck, double factor)
{
    content->scaleLoop(deck, factor);
}

void MainWindow::pressLoop(int deck)
{
    content->pressLoop(deck);
}

juce::TextButton& MainWindow::neighbourKey(int deck, bool previous)
{
    return content->navKeys[(size_t)deck][previous ? 0 : 1];
}

DeckHeader& MainWindow::deckHeader(int deck)
{
    return *content->headers[(size_t)deck];
}

void MainWindow::openFileInto(int deck, const juce::File& file)
{
    content->openFileInto(deck, file);
}

void MainWindow::selectDeck(int deck)
{
    content->selectDeck(deck);
}

void MainWindow::refreshTransport()
{
    content->refreshTransport();
}

bool MainWindow::keyPressedInContent(const juce::KeyPress& key)
{
    return content->keyPressed(key);
}

void MainWindow::keysReleasedInContent()
{
    content->keyStateChanged(false);
}

void MainWindow::closeButtonPressed()
{
    content->afterAllUnsavedEdits([this] {
        if (onCloseRequested)
            onCloseRequested();
    });
}

void MainWindow::openSettings()
{
    content->openSettings();
}

void MainWindow::attachOutputs(ZonePorts ports)
{
    content->attachOutputs(std::move(ports));
}

ZoneOutputs& MainWindow::output()
{
    return *content->output;
}

MixerPanel& MainWindow::mixerPanel()
{
    return content->mixer;
}

StemLanes& MainWindow::stemLanes(int deck)
{
    return *content->stemLanes[(size_t)deck];
}

OutputLevels& MainWindow::outputLevels()
{
    return content->outputLevels;
}

void MainWindow::attachBlockDevice(BlockDevice device)
{
    content->attachBlockDevice(std::move(device));
}

juce::TooltipWindow* MainWindow::tooltipWindow()
{
    return content->tooltips.get();
}

SettingsPanel* MainWindow::settingsPanel()
{
    return content->settingsWindow != nullptr ? &content->settingsWindow->panel() : nullptr;
}

OriginalOnlyBar& MainWindow::originalOnlyBar()
{
    return content->originalOnly;
}

SeparationQueue& MainWindow::separation()
{
    return content->separation;
}

bool MainWindow::dropHighlighted() const
{
    return content->dropHover;
}

void MainWindow::foldSidecar()
{
    content->foldSidecar();
}

bool MainWindow::saveEdits()
{
    return content->saveEdits();
}

bool MainWindow::hasUnsavedEdits() const
{
    return content->hasUnsavedEdits();
}
