// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "LibraryPlacement.h"
#include "LoadedTrack.h"
#include "SettingsWindow.h"
#include "SphereView.h"
#include "ZoneOutputs.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <optional>

// Where the window keeps its settings and finds the token: the program's ~/.config/a3-tunes and
// home, a test's temp home. An empty folder keeps the settings in memory only.
// `workRoot` is where separation jobs stage their files before they move into the library; the
// system temp folder when empty. `layouts` is where speaker layouts are looked for (layoutPlacesIn
// the home for the program); none: only the phones.
struct SettingsPlace
{
    juce::File folder;
    TokenPlace token;
    juce::File workRoot;
    LayoutPlaces layouts;
};

class DeckHeader;
class DeckOverview;
class ShotSettings;
class DeckSync;
class DeckTempoRow;
class EditorSession;
class EventDocument;
class EventPanel;
class EventTile;
class StartTile;
class LengthTile;
class WidthTile;
class NextTile;
class HotCuePads;
class JumpTile;
class ShiftKey;
class HotCues;
class LoopModel;
class LibraryList;
class MixerPanel;
class OutputLevels;
class OriginalOnlyBar;
class Quantize;
class QuantizeKeys;
class SeparationQueue;
class ShotKeys;
class StemLanes;
class SphereBlobs;

class TabBar;
class TrackPages;
class GearKey;
class LibraryDivider;
class TransportBar;
class WaveformStrip;

// The one window of a3tunes-gui, in pages: a header (LIVE | STEM 3D GRID CUE | SHIFT QUANTIZE step | the output
// pots | gear) over the page, the separation bar and a slim status line at the very bottom on every page (it
// reports actions; the loaded file is named by the decks). LIVE is the two decks over the library; EDIT > 3D
// (mockup tunes-edit-workflow, 2026-12-18) is the deck select bar under the header, the selected deck's stem lanes
// across the full width, the three fixed viewers TOP, SIDE and 3D side by side with the HOTCUES tile (LISTEN EVENT
// under its pads) at their right, and the workflow row of tiles (1 EVENT with MOVE, UNDO and REDO, 2 START POSITION
// over 3 LENGTH, 4 AZIMUTH, 6 ELEVATION, 7 WIDTH, 8 NEXT; editpage has the layout); 3D is armed whenever it is shown.
// The event editor's logic is EventPanel's, its controls hidden. The gear opens the Settings window. It starts on
// BROWSE; a track that is shown brings the PLAY page up unless it is up already. A shown track's events go into
// an EventDocument the panel edits; selecting a marker selects its event. Ctrl+S saves the events into
// the file (SaveEvents) unless the rig has a sidecar beside it (then "Fold sidecar into file" first;
// the status line says the rig's edits are shown), Ctrl+Z and Ctrl+Shift+Z undo and redo.
// Under the transport the shot keys (ShotKeys) fire the deck's shots on the editor's stem, heard
// through the preview, and with 3D REC record them into the document, one undo step a press. Opening
// another track or closing with unsaved edits asks first: save, discard or cancel. In stems mode the
// stems play through the 3D preview (binaural, each where the edited events place it, the shots fired
// by the deck's shot engine), switched by the transport's 3D button, its mode (FULL | DECK) by the key
// beside it; the original always plays plain stereo. A plain WAV, AIFF or FLAC opens as an
// original-only track (loadPlainAudio): Original mode, the Stems key grey, and read-only: Ctrl+S,
// REC, undo and the shot keys do nothing but say so on the status line; a bar over the strip says
// so and holds "Separate stems..." (OriginalOnlyBar) with the cost estimate beside it.
// EDIT > STEM and GRID are TrackPages: the file's stems, track fields and original tags, and its beat grid, edited
// per deck; their SAVE is Ctrl+S's (every unsaved edit of the track), a grid edit reaches the deck at once.
// Separate stems: the server address and token are checked here first (nothing to acknowledge
// before the server is usable), then the one-time notice is asked for (once, remembered in the
// settings), then, when the name is taken in the first library folder, whether to replace it, keep
// both or cancel; then the job joins the SeparationQueue (prepare on the server path, events
// included, one job at a time). The bar shows its stage, an indeterminate progress bar, the elapsed
// time and Cancel; a failure in plain words. A finished file is in the first library folder, the
// library is rescanned, and the file opens when the original it came from is still shown.
// Files dropped anywhere on the window open as the library's Open does (DropDecision): the first
// WAV, AIFF, FLAC or .a3mkv among them; the others are refused or counted on the status line, and a
// drop that opens nothing leaves the shown track as it is. Several separable originals dropped at
// once: asked once whether to separate them all, then queued. The window lights up while files are
// dragged over it. The Settings window is its own window and takes no drops.
// The library folders are the settings' (settings.json): the first start takes the index's roots
// once, `libraryRoot` (if any) is added to them. It loads the library index from `indexFile`,
// rescans on a worker thread and writes the index back (never an .a3mkv). Settings... on the
// transport and Ctrl+, open the Settings window (non-modal, one); the preview keys start as the
// settings say. The outputs (ZoneOutputs) play session().decks() on three JACK clients of their own,
// MAIN, BOOTH and PHONES, once they are attached (attachOutputs); a zone that cannot play says why on the
// status line. The transport shows whether they run. The window is not on the desktop until shown, so a
// test can build and paint it without an X window (a test runner has no JUCEApplication, hence no
// forgiving X error handler, and a window destroyed right after mapping trips Xlib's).
class MainWindow : public juce::DocumentWindow
{
public:
    MainWindow(const juce::File& libraryRoot, const juce::File& indexFile, SettingsPlace = {});
    ~MainWindow() override;

    void showOnDesktop();

    void openFile(const juce::File&);
    // Into deck `deck` (0 = A, 1 = B): selects it, then opens as openFile does.
    void openFileInto(int deck, const juce::File&);
    // The deck the strip, the editor, the shot keys and the transport work on.
    void selectDeck(int deck);
    // Shows a loaded track in the strip without playing it.
    void showTrack(std::shared_ptr<const LoadedTrack>);
    void showStatus(const juce::String&);
    // Stays beside the status until the next track opens (a refused file, a failed switch).
    void showProblem(const juce::String&);
    // An audio device problem: it stays, as the device stays unusable.
    void showDeviceProblem(const juce::String&);
    // The status line's text, with the problem after a " | ".
    juce::String status() const;
    // Neither scanning nor loading: what --screenshot waits for.
    bool idle() const;
    bool scanning() const;
    // The library's quiet look (the window coming to the front, the PLAY page with the library shown): its folders
    // are looked at on a worker thread, and the library rescanned when one of them changed (LibraryIndex::rescanIfChanged).
    void checkLibrary();

    TabBar& tabBar();
    // The editor's STEM and GRID pages.
    TrackPages& trackPages();
    // The key row's gear: it opens the Settings window.
    GearKey& gearKey();
    // The PLAY page's divider between the decks and the library.
    LibraryDivider& libraryDivider();
    WaveformStrip& strip();
    // The desk on the PLAY page (the decks' Mixer, DeckEngine::mixer).
    MixerPanel& mixerPanel();
    // A deck's stem controls (pot, M, S per stem) at the left of its lanes; on EDIT the selected deck's.
    StemLanes& stemLanes(int deck);
    // MAIN, BOOTH and PHONES with their meters, at the tab row's right end on every page.
    OutputLevels& outputLevels();
    LibraryList& library();
    TransportBar& transport();
    // The selected deck's row of 3D event keys (the keyboard's); shotKeys(deck): that deck's own.
    ShotKeys& shotKeys();
    ShotKeys& shotKeys(int deck);
    // A deck's tempo row (SYNC, MASTER, KEY, range, fader, RESET, BPM) under its event keys on PLAY, DECKS.
    DeckTempoRow& tempoRow(int deck);
    EditorSession& session();
    // SYNC and MASTER between the decks.
    const DeckSync& deckSync() const;
    // The editor's logic (its controls hidden: EDIT's bars are its face).
    EventPanel& eventPanel();
    // EDIT's bars: the workflow row's tiles (EVENT with MOVE, UNDO, REDO; START POSITION over LENGTH; the shot's
    // MOTION with SPEED and HEIGHT; NEXT) and LISTEN EVENT under the hot cue pads.
    EventTile& eventTile();
    StartTile& startTile();
    LengthTile& lengthTile();
    ShotSettings& shotSettings();
    // 7 WIDTH, between 6 ELEVATION and 8 NEXT: the selected shot's own width, else its lane's.
    WidthTile& widthTile();
    NextTile& nextTile();
    juce::TextButton& listenKey();
    // The EDIT page's viewers under the lanes, one a view: TOP (a drag sets the azimuth), SIDE (the elevation), 3D
    // (only shows).
    SphereView& viewer(SphereView::View);
    // What the viewers show: each stem at the playhead.
    const std::vector<StemDirection>& viewerDirections() const;
    // A deck's own sphere on the PLAY page, and what is laid over it (its blobs' rings and pairs).
    SphereView& deckSphere(int deck);
    SphereBlobs& sphereBlobs(int deck);
    // The dual view (the PLAY tab): the deck's own zoomed strip and whole-track overview.
    WaveformStrip& dualStrip(int deck);
    DeckOverview& deckOverview(int deck);
    // The shown track's events being edited; null without a track.
    EventDocument* document();
    DeckHeader& deckHeader(int deck);
    // EDIT's < and > in the deck's bar.
    juce::TextButton& neighbourKey(int deck, bool previous);
    // A deck's hot cue pads (A-H, DELETE) and the cues behind them, shown deck or not.
    HotCuePads& hotCuePads(int deck);
    // BEAT JUMP under a deck's pads on LIVE.
    JumpTile& jumpTile(int deck);
    ShiftKey& shiftKey();
    // The header's QUANTIZE (after SHIFT): the window's one switch and step, and its keys.
    Quantize& quantize();
    QuantizeKeys& quantizeKeys();
    const HotCues& hotCues(int deck) const;
    // A deck's loops (the pads' and the current one), shown deck or not.
    const LoopModel& loops(int deck) const;
    // LIVE's IN, OUT and LOOP of `deck` (the PITCH tile's keys).
    void pressLoopIn(int deck);
    void pressLoopOut(int deck);
    void pressLoop(int deck);
    // SHIFT and LOOP: a loop of the size's beats where the playhead is; ÷2 and ×2 of the running loop (SHIFT and IN, OUT).
    void beatLoop(int deck);
    void scaleLoop(int deck, double factor);

    // What the 30 Hz timer does: playhead, position text, Play/Pause.
    void refreshTransport();
    bool keyPressedInContent(const juce::KeyPress&);
    void keysReleasedInContent();

    // Ctrl+S: the events into the file. False when there was nothing to save or it was refused (the
    // status line says why; the edits stay).
    bool saveEdits();
    bool hasUnsavedEdits() const;

    enum class UnsavedChoice
    {
        save,
        discard,
        cancel
    };
    // Asks what to do with unsaved edits and replies once; by default an asynchronous dialog. A test
    // answers itself.
    std::function<void(std::function<void(UnsavedChoice)> reply)> askAboutUnsaved;

    // "Fold sidecar into file" (the transport's button): asks first, then folds the rig's sidecar and
    // the shown events into the file (foldSidecar). Nothing happens without a sidecar shown.
    void foldSidecar();
    // Asks whether to fold, saying what will happen, and replies once (true: fold); by default an
    // asynchronous dialog. A test answers itself.
    std::function<void(const juce::String& question, std::function<void(bool)> reply)> askToFold;

    // The close button asks about unsaved edits first, then calls this: the application decides
    // whether to quit.
    std::function<void()> onCloseRequested;
    // Every status line text, for a terminal log.
    std::function<void(const juce::String&)> onStatus;
    void closeButtonPressed() override;

    // Opens (or brings back) the Settings window; on the desktop only when this window is.
    void openSettings();
    // Its panel; null until first opened.
    SettingsPanel* settingsPanel();
    // The window every control's tooltip goes through (a test shows a tip with it).
    juce::TooltipWindow* tooltipWindow(); // null while the tooltips are switched off in the Settings

    // The outputs' JACK clients (ZoneClients in the application): the saved output is applied now.
    void attachOutputs(ZonePorts);
    // MAIN, BOOTH and PHONES.
    ZoneOutputs& output();
    // The clients' block (AudioBlock.h): the saved one is forced now, before the clients open; Settings
    // chooses another.
    void attachBlockDevice(BlockDevice);

    // The bar over the strip while an original-only track shows or a separation runs.
    OriginalOnlyBar& originalOnlyBar();
    SeparationQueue& separation();

    // Before the first separation: the one-time notice (licences, privacy, cost); true once it is
    // acknowledged. By default an asynchronous dialog; a test answers itself.
    std::function<void(const juce::String& notice, std::function<void(bool)> reply)> askNotice;
    // The separated track's name is taken in the library folder: replace it, keep both, or cancel
    // (nullopt). By default an asynchronous dialog; a test answers itself.
    std::function<void(const juce::String& fileName, std::function<void(std::optional<PlaceChoice>)> reply)>
        askCollision;
    // Several separable originals, or folders of them, were dropped: separate and analyse them all? Asked
    // once for the lot (DropPlan's question). By default an asynchronous dialog; a test answers itself.
    std::function<void(const juce::String& question, std::function<void(bool)> reply)> askToQueue;
    // A run of the queue ended with failures: the list, said once at the end, asking nothing. By default
    // an asynchronous dialog; a test listens itself.
    std::function<void(const juce::String& title, const juce::String& text)> tellReport;
    // A file is being dragged over the window.
    bool dropHighlighted() const;

    void activeWindowStatusChanged() override;

private:
    class Content;
    Content* content = nullptr; // owned by the window (setContentOwned)

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MainWindow)
};
