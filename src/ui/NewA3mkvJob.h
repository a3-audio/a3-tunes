// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// NEW a3mkv's write off the message thread: newa3mkv::create on a worker thread, its lines and its result handed to
// the owner on the message thread (MessageManager::callAsync, to a weak reference, as AnalyzeJob does). A job
// destroyed meanwhile hears nothing; its run is cancelled, and a cancelled run leaves nothing in the folder.
#pragma once

#include <NewA3mkv.h>

#include <juce_core/juce_core.h>

#include <functional>
#include <memory>

class NewA3mkvJob
{
public:
    NewA3mkvJob();
    // Cancels a running write and waits a little for it (the writer's own step cannot be interrupted; once it
    // returns, the cancelled run deletes what it wrote).
    ~NewA3mkvJob();

    // False, and nothing starts, while a run is on.
    bool start(newa3mkv::Request);
    void cancel();
    bool busy() const { return running != nullptr; }

    // On the message thread: "Checking Stem 2 (x.flac)", "Writing y.a3mkv".
    std::function<void(const juce::String& line)> onProgress;
    // On the message thread, once a run ended.
    std::function<void(const newa3mkv::Result&)> onFinished;

private:
    struct Inbox;
    struct Running;
    void finished(int run, const newa3mkv::Result&);

    std::shared_ptr<Inbox> inbox;
    std::shared_ptr<Running> running;
    int runNumber = 0;

    JUCE_DECLARE_NON_COPYABLE(NewA3mkvJob)
};
