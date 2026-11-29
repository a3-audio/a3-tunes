// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// a3tunes-gui: the editor's window.
//   a3tunes-gui [--library <dir>] [--smoke]
#include "ui/GuiOptions.h"
#include "ui/MainWindow.h"

#include <iostream>

namespace
{
constexpr int exitOk = 0, exitFailure = 2;

class A3TunesGui : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "A3 Tunes"; }
    const juce::String getApplicationVersion() override { return "0.1.0"; }
    bool moreThanOneInstanceAllowed() override { return true; }

    void initialise(const juce::String&) override
    {
        juce::String error;
        const auto options = parseGuiOptions(getCommandLineParameterArray(), error);
        if (!options)
        {
            std::cerr << "a3tunes-gui: " << error << "\n";
            finish(exitFailure);
            return;
        }

        window = std::make_unique<MainWindow>(options->library);
        window->onCloseRequested = [this] { systemRequestedQuit(); };
        window->showOnDesktop();
        if (options->smoke)
            finish(paintsOnce(*window) ? exitOk : exitFailure);
    }

    void shutdown() override { window.reset(); }

private:
    std::unique_ptr<MainWindow> window;

    static bool paintsOnce(MainWindow& w)
    {
        auto* content = w.getContentComponent();
        if (content == nullptr || content->getLocalBounds().isEmpty())
            return false;
        return content->createComponentSnapshot(content->getLocalBounds()).isValid();
    }

    void finish(int code)
    {
        setApplicationReturnValue(code);
        juce::MessageManager::callAsync([] { quit(); });
    }
};
} // namespace

START_JUCE_APPLICATION(A3TunesGui)
