// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "LoadedTrack.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>

class EditorSession;
class EventDocument;
class EventPanel;
class LibraryList;
class SphereView;
class TransportBar;
class WaveformStrip;

// The one window of a3tunes-gui: the transport, the waveform strip, under it the event editor (the
// panel left, the sphere right: layout A), the library and a status line. A shown track's events
// go into an EventDocument the panel edits; selecting a marker selects its event. Nothing is saved
// yet (plan 6b).
// It loads the library index from `indexFile`, adds `libraryRoot` (if any) as a root, rescans on a
// worker thread and writes the index back (never an .a3mkv). The audio device is the
// application's: it plays session().engine(). The window is not on the desktop until shown, so a
// test can build and paint it without an X window (a test runner has no JUCEApplication, hence no
// forgiving X error handler, and a window destroyed right after mapping trips Xlib's).
class MainWindow : public juce::DocumentWindow
{
public:
    MainWindow(const juce::File& libraryRoot, const juce::File& indexFile);
    ~MainWindow() override;

    void showOnDesktop();

    void openFile(const juce::File&);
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

    WaveformStrip& strip();
    LibraryList& library();
    TransportBar& transport();
    EditorSession& session();
    EventPanel& eventPanel();
    SphereView& sphere();
    // The shown track's events being edited; null without a track.
    EventDocument* document();

    // What the 30 Hz timer does: playhead, position text, Play/Pause.
    void refreshTransport();
    bool keyPressedInContent(const juce::KeyPress&);

    // The close button only asks: the application decides whether to quit.
    std::function<void()> onCloseRequested;
    // Every status line text, for a terminal log.
    std::function<void(const juce::String&)> onStatus;
    void closeButtonPressed() override;

private:
    class Content;
    Content* content = nullptr; // owned by the window (setContentOwned)

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MainWindow)
};
