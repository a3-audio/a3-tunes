// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "PreviewMode.h"
#include "StripModel.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

// Play/Pause, the position (m:ss.mmm of the length, and bar.beat), where the preview is heard
// (PHONES | SPEAKERS, shown only: the choice is in Settings, OUTPUT), the 3D preview switch (on by
// default; greyed where it does not apply) with its mode key beside it (FULL | DECK, PreviewMode.h) and the Stem/Original switch (two exclusive buttons), Settings... at the right end; "Fold sidecar into file" beside Play while a track shows the rig's sidecar. It shows what it is told; the window decides what a press does.
class TransportBar : public juce::Component
{
public:
    TransportBar();

    void setPlaying(bool);
    bool showsPlaying() const { return playing; }
    void setMode(StripMode);
    StripMode shownMode() const { return originalButton.getToggleState() ? StripMode::original : StripMode::stems; }
    void setPosition(double seconds, double lengthSeconds, const juce::String& barBeat);
    juce::String positionText() const { return position.getText(); }
    void setEnabledForTrack(bool hasTrack);
    // An original-only track: the Stems key greys.
    void setStemsAvailable(bool);
    bool stemsAvailable() const { return stemsButton.isEnabled(); }
    // A set built from its stems alone (no original): the Original key greys.
    void setOriginalAvailable(bool);
    bool originalAvailable() const { return originalButton.isEnabled(); }
    void setFoldShown(bool);
    bool foldShown() const { return foldButton.isVisible(); }
    // The 3D preview switch: on or off, and whether it applies to what plays (stems, not the original).
    void setPreviewOn(bool);
    bool showsPreviewOn() const { return previewButton.getToggleState(); }
    void setPreviewEnabled(bool);
    bool previewEnabled() const { return previewButton.isEnabled(); }
    // The preview's mode key beside it (FULL | DECK), greyed with it.
    void setPreviewMode(PreviewMode);
    PreviewMode shownPreviewMode() const;
    juce::String previewModeText() const { return previewModeButton.getButtonText(); }
    bool previewModeEnabled() const { return previewModeButton.isEnabled(); }
    // In the bar's coordinates, wherever the LISTEN keys sit.
    juce::Rectangle<int> previewArea() const { return getLocalArea(&previewButton, previewButton.getLocalBounds()); }
    juce::Rectangle<int> previewModeArea() const
    {
        return getLocalArea(&previewModeButton, previewModeButton.getLocalBounds());
    }
    // Where the preview is heard: a short word, and the whole line as its tooltip.
    void setOutput(const juce::String& word, const juce::String& line);
    juce::String outputText() const { return outputLabel.getText(); }
    juce::Rectangle<int> outputArea() const { return outputLabel.getBounds(); }

    // What a click does, callable from a test.
    void pressPlayPause();
    void pressMode(StripMode);
    void pressFold();
    void pressPreview(); // flips the switch, then tells onPreview
    void pressPreviewMode(); // FULL <-> DECK, then tells onPreviewMode
    void pressSettings();

    std::function<void()> onPlayPause;
    std::function<void(StripMode)> onMode;
    std::function<void()> onFold;
    std::function<void(bool on)> onPreview;
    std::function<void(PreviewMode)> onPreviewMode;
    std::function<void()> onSettings;

    // LISTEN (the mockup's tile): STEMS, ORIGINAL, 3D and its mode as one group. The window may
    // add it to another parent (the editor's LISTEN tile); keepListenKeys takes it back. The calls
    // above work wherever it sits.
    juce::Component& listenKeys() { return listenGroup; }
    void keepListenKeys();

    void paint(juce::Graphics&) override;
    void resized() override;
    void childrenChanged() override;

private:
    class ListenGroup : public juce::Component
    {
    public:
        void resized() override;
    };

    juce::TextButton playButton{"Play"};
    ListenGroup listenGroup;
    juce::TextButton stemsButton{"STEMS"};
    juce::TextButton originalButton{"ORIGINAL"};
    juce::TextButton foldButton{"Fold sidecar into file"};
    juce::TextButton previewButton{"3D"};
    juce::TextButton previewModeButton{"FULL"};
    juce::TextButton settingsButton{"Settings..."};
    juce::Label position;
    juce::Label outputLabel;
    bool playing = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TransportBar)
};
