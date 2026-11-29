// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "LoadedTrack.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>

class WaveformStrip;

// The one window of a3tunes-gui. It owns its content. It is not on the desktop until shown, so a
// test can build and paint it without an X window (a test runner has no JUCEApplication, hence
// no forgiving X error handler, and a window destroyed right after mapping trips Xlib's).
class MainWindow : public juce::DocumentWindow
{
public:
    explicit MainWindow(const juce::File& libraryRoot);
    ~MainWindow() override;

    void showOnDesktop();

    // Shows the track in the waveform strip.
    void showTrack(std::shared_ptr<const LoadedTrack>);
    WaveformStrip& strip();

    // The close button only asks: the application decides whether to quit.
    std::function<void()> onCloseRequested;
    void closeButtonPressed() override;

private:
    class Content;
    Content* content = nullptr; // owned by the window (setContentOwned)

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MainWindow)
};
