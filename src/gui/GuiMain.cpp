// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// a3tunes-gui: the editor's window.
//   a3tunes-gui [--library <dir>] [--index <library.json>] [--open <file.a3mkv>] [--screenshot <out.png>] [--smoke]
// --smoke paints the window once and quits; --screenshot waits until the library scan and the open
// are done, writes the window's content and quits (0 when it painted, 2 otherwise). Neither opens
// the audio. The status line is also written to stdout. The outputs are three JACK clients of
// Tunes' own (ZoneClients): "A3 Tunes", with the ports
// named as A3 Core names a zone's (main_sub, main_top_1, ...; booth_...; phones_L, phones_R). Tunes
// links none of them: the routing is PipeWire's. There is no JUCE audio device.
// The block (Settings, OUTPUT, Processing; AudioBlock.h) is forced before the clients open, as A3
// Core's engine does: pw-metadata's clock.force-quantum, and PIPEWIRE_LATENCY for the JACK clients
// this process opens from then on. A change forces the new block and opens the clients again.
#include "ui/EditorSession.h"
#include "ui/GuiOptions.h"
#include "ui/ZoneClients.h"
#include "ui/LibraryIndex.h"
#include "ui/MainWindow.h"
#include "ui/TunesLook.h"

#include <Prepare.h>

#include <cstdlib>
#include <iostream>

namespace
{
constexpr int exitOk = 0, exitFailure = 2;
constexpr int screenshotPollMs = 100;
constexpr int screenshotTimeoutMs = 30 * 60 * 1000; // a first scan of a big library on a busy disk is slow
constexpr int commandTimeoutMs = 5000;               // pw-metadata answers at once; a hung one is a failure

// Runs a command, its output discarded: the exit code, -1 when it could not start or did not end.
int runCommand(const audioblock::Command& command)
{
    juce::StringArray words;
    for (const auto& word : command)
        words.add(word);
    juce::ChildProcess process;
    if (!process.start(words, 0))
        return -1;
    if (!process.waitForProcessToFinish(commandTimeoutMs))
    {
        process.kill();
        return -1;
    }
    return (int)process.getExitCode();
}

class A3TunesGui : public juce::JUCEApplication, private juce::Timer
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

        look = std::make_unique<TunesLookAsDefault>();
        const auto index = options->index != juce::File() ? options->index : defaultIndexFile();
        // The settings and the token live in the user's home (none: the settings stay in memory).
        const auto environment = processPrepareEnvironment();
        window = std::make_unique<MainWindow>(options->library, index,
                                              SettingsPlace{settingsFolderIn(environment.home),
                                                            {environment.home, environment.variables},
                                                            {},
                                                            layoutPlacesIn(environment.home)});
        window->onStatus = [](const juce::String& text) { std::cout << "a3tunes-gui: " << text << std::endl; };
        window->onCloseRequested = [] { quit(); };
        window->showOnDesktop();

        if (options->open != juce::File())
            window->openFile(options->open);

        if (options->smoke)
            return finish(snapshot().isValid() ? exitOk : exitFailure);
        if (options->screenshot != juce::File())
        {
            screenshot = options->screenshot;
            waitedMs = 0;
            return startTimer(screenshotPollMs);
        }
        openAudio();
    }

    // A quit from the system (or the close button) asks about unsaved edits first.
    void systemRequestedQuit() override
    {
        if (window == nullptr)
            return quit();
        window->closeButtonPressed();
    }

    void shutdown() override
    {
        stopTimer();
        clients.reset(); // they play the window's engine
        window.reset();
        look.reset(); // no component wears it any more
    }

private:
    std::unique_ptr<TunesLookAsDefault> look; // before the window: it goes last
    std::unique_ptr<MainWindow> window;
    std::unique_ptr<ZoneClients> clients;
    juce::File screenshot;
    int waitedMs = 0;

    // The block first (the clients take its latency when they open), then the three clients; a problem goes
    // to the status line, not a dialog, and the window stays usable without sound.
    void openAudio()
    {
        clients = std::make_unique<ZoneClients>(window->session().decks());
        window->attachBlockDevice(blockDevice());
        window->attachOutputs(clients->hooks());
        if (clients->blockSize() > 0)
            window->showStatus("Audio: JACK, " + juce::String(ZoneClients::sampleRate, 0) + " Hz, "
                               + juce::String(clients->blockSize()) + " frames");
    }

    BlockDevice blockDevice()
    {
        BlockDevice device;
        device.run = runCommand;
        device.setClientLatency = [](const juce::String& latency) { ::setenv("PIPEWIRE_LATENCY", latency.toRawUTF8(), 1); };
        device.reopen = [this](int) { return clients->reopenAll(); };
        device.current = [this] { return clients->blockSize(); };
        device.sampleRate = editorSampleRate;
        return device;
    }

    void timerCallback() override
    {
        waitedMs += screenshotPollMs;
        if (!window->idle() && waitedMs < screenshotTimeoutMs)
            return;
        stopTimer();
        if (!window->idle())
            return fail("still busy after " + juce::String(screenshotTimeoutMs / 1000) + " s");
        window->refreshTransport();
        finish(writeScreenshot(screenshot) ? exitOk : exitFailure);
    }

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
