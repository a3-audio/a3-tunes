// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// a3tunes-gui: the editor's window.
//   a3tunes-gui [--library <dir>] [--index <library.json>] [--open <file.a3mkv>] [--screenshot <out.png>] [--smoke]
// --smoke paints the window once and quits; --screenshot waits until the library scan and the open
// are done, writes the window's content and quits (0 when it painted, 2 otherwise). Neither opens
// the audio device. The status line is also written to stdout. Speakers (Settings, OUTPUT) play on
// JACK ports of their own, client "A3 Tunes", ports named as the Core names a zone's (main_sub,
// main_top_1, ...), linked to the chosen playback ports; the engine leaves the device for them and
// comes back with the phones. Where that client cannot open, the speakers play on the device's
// first channels: as many as the layout has outputs, never fewer.
// The block (Settings, OUTPUT, Block; AudioBlock.h) is forced before the device opens, as A3 Core's
// engine does: pw-metadata's clock.force-quantum, and PIPEWIRE_LATENCY for the JACK clients this
// process opens from then on. A change forces the new block and opens the device again.
#include "ui/EditorSession.h"
#include "ui/GuiOptions.h"
#include "ui/JackSpeakers.h"
#include "ui/LibraryIndex.h"
#include "ui/MainWindow.h"

#include <Prepare.h>

#include <juce_audio_devices/juce_audio_devices.h>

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
        speakers.reset(); // its client plays the window's engine
        devices.removeAudioCallback(&player);
        player.setSource(nullptr);
        devices.closeAudioDevice();
        window.reset();
    }

private:
    std::unique_ptr<MainWindow> window;
    std::unique_ptr<JackSpeakers> speakers;
    juce::AudioDeviceManager devices;
    juce::AudioSourcePlayer player;
    juce::File screenshot;
    int waitedMs = 0;

    // 0 inputs, 2 outputs at 44.1 kHz through JACK (pipewire-jack), never another device type
    // (ALSA's default would go through pipewire-pulse); a problem goes to the status line, not a
    // dialog, and the window stays usable without sound.
    void openAudio()
    {
        // Before the device opens: its JACK client takes the block's latency when it is made.
        window->attachBlockDevice(blockDevice());
        const auto error = startJack();
        if (error.isNotEmpty())
            return window->showDeviceProblem("Audio device: " + error);
        auto* device = devices.getCurrentAudioDevice();
        window->showStatus("Audio: JACK, " + device->getName() + ", " + juce::String(device->getCurrentSampleRate(), 0) + " Hz");
        player.setSource(&window->session().decks());
        devices.addAudioCallback(&player);
        speakers = std::make_unique<JackSpeakers>(window->session().decks(), [this](bool onDevice) {
            if (onDevice)
                devices.addAudioCallback(&player);
            else
                devices.removeAudioCallback(&player);
        });
        window->attachOutputDevice({[this] { return outputChannels(); }, [this](int count) { return useFirstOutputs(count); }},
                                   speakers->hooks());
    }

    BlockDevice blockDevice()
    {
        BlockDevice device;
        device.run = runCommand;
        device.setClientLatency = [](const juce::String& latency) { ::setenv("PIPEWIRE_LATENCY", latency.toRawUTF8(), 1); };
        device.reopen = [this](int frames) { return reopenDevice(frames); };
        device.current = [this] {
            auto* open = devices.getCurrentAudioDevice();
            return open != nullptr ? open->getCurrentBufferSizeSamples() : 0;
        };
        device.sampleRate = editorSampleRate;
        return device;
    }

    // The device closed and opened again with its setup (channels, rate): a new JACK client, which takes
    // the new latency, and the engine prepared at the block the graph now runs. Nothing open: nothing to do.
    juce::String reopenDevice(int frames)
    {
        if (devices.getCurrentAudioDevice() == nullptr)
            return {};
        auto setup = devices.getAudioDeviceSetup();
        setup.bufferSize = frames; // JUCE's JACK device ignores it; another device type takes it
        devices.closeAudioDevice();
        auto error = devices.setAudioDeviceSetup(setup, true);
        if (error.isEmpty() && devices.getCurrentAudioDevice() == nullptr)
            error = "no device opened";
        return error;
    }

    // The channels the device can open: JUCE's JACK device has as many as the client it is
    // connected to has ports.
    int outputChannels()
    {
        auto* device = devices.getCurrentAudioDevice();
        return device != nullptr ? device->getOutputChannelNames().size() : 0;
    }

    // Plays on channels 1..count (the speakers' outputs 1:1, or the phones' two). The device restarts;
    // a refusal puts the setup back as it was.
    juce::String useFirstOutputs(int count)
    {
        const auto before = devices.getAudioDeviceSetup();
        auto setup = before;
        setup.useDefaultOutputChannels = false;
        setup.outputChannels.clear();
        setup.outputChannels.setRange(0, count, true);
        auto error = devices.setAudioDeviceSetup(setup, true);
        auto* device = devices.getCurrentAudioDevice();
        if (error.isEmpty() && (device == nullptr || device->getActiveOutputChannels().countNumberOfSetBits() != count))
            error = "it opened " + juce::String(device != nullptr ? device->getActiveOutputChannels().countNumberOfSetBits() : 0)
                    + " of them";
        if (error.isNotEmpty())
            devices.setAudioDeviceSetup(before, true);
        return error;
    }

    juce::String startJack()
    {
        juce::AudioIODeviceType* jack = nullptr;
        for (auto* type : devices.getAvailableDeviceTypes())
            if (type->getTypeName() == "JACK")
                jack = type;
        if (jack == nullptr)
            return "this build has no JACK support";
        devices.setCurrentAudioDeviceType("JACK", false);
        jack->scanForDevices();
        const auto outputs = jack->getDeviceNames(false);
        if (outputs.isEmpty())
            return "no JACK server (is PipeWire with pipewire-jack running?)";

        juce::AudioDeviceManager::AudioDeviceSetup setup;
        setup.outputDeviceName = outputs[0];
        setup.sampleRate = editorSampleRate;
        if (auto error = devices.initialise(0, 2, nullptr, false, {}, &setup); error.isNotEmpty())
            return error;
        auto* device = devices.getCurrentAudioDevice();
        if (device == nullptr || devices.getCurrentAudioDeviceType() != "JACK")
        {
            devices.closeAudioDevice();
            return "no JACK output could be opened";
        }
        if (device->getCurrentSampleRate() != editorSampleRate)
        {
            const auto rate = device->getCurrentSampleRate();
            devices.closeAudioDevice();
            return "JACK runs at " + juce::String(rate, 0) + " Hz, not " + juce::String(editorSampleRate)
                   + "; tracks would play at the wrong speed";
        }
        return {};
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
