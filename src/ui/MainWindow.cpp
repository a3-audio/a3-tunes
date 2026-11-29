// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "MainWindow.h"

namespace
{
constexpr int minimumWidth = 900, minimumHeight = 560;

const juce::Colour background{0xff16181d};
const juce::Colour quietText{0xff7d8494};

// Stands where the library list will be: names the folder, so a fresh window is not blank.
class LibraryPlaceholder : public juce::Component
{
public:
    explicit LibraryPlaceholder(const juce::File& root) : root(root) {}

    void paint(juce::Graphics& g) override
    {
        g.fillAll(background);
        g.setColour(quietText);
        g.setFont(juce::FontOptions((float)getHeight() * 0.03f));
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

MainWindow::MainWindow(const juce::File& libraryRoot)
    : juce::DocumentWindow("A3 Tunes", background, juce::DocumentWindow::allButtons, false)
{
    setUsingNativeTitleBar(true);
    setContentOwned(new LibraryPlaceholder(libraryRoot), false);
    setResizable(true, true);
    setResizeLimits(minimumWidth, minimumHeight, 1 << 15, 1 << 15);
    setBounds(initialBounds());
}

void MainWindow::showOnDesktop()
{
    addToDesktop();
    setVisible(true);
    toFront(true);
}

void MainWindow::closeButtonPressed()
{
    if (onCloseRequested)
        onCloseRequested();
}
