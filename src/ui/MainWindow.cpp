// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "MainWindow.h"

#include "Palette.h"
#include "WaveformStrip.h"

namespace
{
constexpr int minimumWidth = 900, minimumHeight = 560;
constexpr float stripHeightShare = 0.4f;

// Stands where the library list will be: names the folder, so a fresh window is not blank.
class LibraryPlaceholder : public juce::Component
{
public:
    explicit LibraryPlaceholder(const juce::File& root) : root(root) {}

    void paint(juce::Graphics& g) override
    {
        g.fillAll(palette::background);
        g.setColour(palette::textDim);
        g.setFont(juce::FontOptions((float)getHeight() * 0.05f));
        const auto text = root == juce::File() ? juce::String("No library folder") : "Library: " + root.getFullPathName();
        g.drawFittedText(text, getLocalBounds().reduced(getWidth() / 20), juce::Justification::centred, 2);
    }

private:
    juce::File root;
};

juce::Rectangle<int> initialBounds()
{
    const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
    if (display == nullptr)
        return {minimumWidth, minimumHeight};
    const auto area = display->userBounds.toNearestInt();
    return area.withSizeKeepingCentre(std::max(minimumWidth, area.getWidth() * 4 / 5),
                                      std::max(minimumHeight, area.getHeight() * 4 / 5));
}
} // namespace

class MainWindow::Content : public juce::Component
{
public:
    explicit Content(const juce::File& root) : library(root)
    {
        addAndMakeVisible(library);
        addChildComponent(strip);
    }

    void paint(juce::Graphics& g) override { g.fillAll(palette::background); }

    void resized() override
    {
        auto area = getLocalBounds();
        if (strip.isVisible())
            strip.setBounds(area.removeFromBottom(juce::roundToInt((float)area.getHeight() * stripHeightShare)));
        library.setBounds(area);
    }

    LibraryPlaceholder library;
    WaveformStrip strip;
};

MainWindow::MainWindow(const juce::File& libraryRoot)
    : juce::DocumentWindow("A3 Tunes", palette::background, juce::DocumentWindow::allButtons, false)
{
    setUsingNativeTitleBar(true);
    content = new Content(libraryRoot);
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
}

void MainWindow::showTrack(std::shared_ptr<const LoadedTrack> track)
{
    content->strip.setTrack(std::move(track));
    content->strip.setVisible(true);
    content->resized();
}

WaveformStrip& MainWindow::strip()
{
    return content->strip;
}

void MainWindow::closeButtonPressed()
{
    if (onCloseRequested)
        onCloseRequested();
}
