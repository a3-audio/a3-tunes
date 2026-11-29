// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// a3tunes-gui: the editor's window.
//   a3tunes-gui [--library <dir>] [--open <file.a3mkv>] [--screenshot <out.png>] [--smoke]
// --smoke and --screenshot paint the window once and quit (0 when it painted, 2 otherwise).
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
            return fail(error);

        window = std::make_unique<MainWindow>(options->library);
        window->onCloseRequested = [this] { systemRequestedQuit(); };
        window->showOnDesktop();

        if (options->open != juce::File())
        {
            const auto loaded = loadTrack(options->open);
            if (loaded.track == nullptr)
                return fail(options->open.getFullPathName() + ": " + loaded.error);
            window->showTrack(loaded.track);
        }

        if (options->screenshot != juce::File())
            finish(writeScreenshot(options->screenshot) ? exitOk : exitFailure);
        else if (options->smoke)
            finish(snapshot().isValid() ? exitOk : exitFailure);
    }

    void shutdown() override { window.reset(); }

private:
    std::unique_ptr<MainWindow> window;

    juce::Image snapshot() const
    {
        auto* content = window->getContentComponent();
        if (content == nullptr || content->getLocalBounds().isEmpty())
            return {};
        return content->createComponentSnapshot(content->getLocalBounds(), true, 1.0f);
    }

    bool writeScreenshot(const juce::File& file) const
    {
        const auto image = snapshot();
        if (!image.isValid())
            return false;
        file.deleteFile();
        juce::FileOutputStream out(file);
        juce::PNGImageFormat png;
        return out.openedOk() && png.writeImageToStream(image, out);
    }

    void fail(const juce::String& error)
    {
        std::cerr << "a3tunes-gui: " << error << "\n";
        finish(exitFailure);
    }

    void finish(int code)
    {
        setApplicationReturnValue(code);
        juce::MessageManager::callAsync([] { quit(); });
    }
};
} // namespace

START_JUCE_APPLICATION(A3TunesGui)
