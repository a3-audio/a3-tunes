// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "NewA3mkvJob.h"

#include <juce_events/juce_events.h>

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace
{
// How long a destroyed job waits for its cancelled run: a write of a long set takes seconds.
constexpr int stopWaitMs = 10000;
} // namespace

struct NewA3mkvJob::Inbox
{
    NewA3mkvJob* owner = nullptr;
};

struct NewA3mkvJob::Running
{
    std::atomic<bool> stop{false};
    std::mutex lock;
    std::condition_variable ended;
    bool finished = false;

    void markFinished()
    {
        {
            std::lock_guard<std::mutex> guard(lock);
            finished = true;
        }
        ended.notify_all();
    }

    void waitAtMost(int ms)
    {
        std::unique_lock<std::mutex> guard(lock);
        ended.wait_for(guard, std::chrono::milliseconds(ms), [this] { return finished; });
    }
};

NewA3mkvJob::NewA3mkvJob() : inbox(std::make_shared<Inbox>())
{
    inbox->owner = this;
}

NewA3mkvJob::~NewA3mkvJob()
{
    inbox.reset(); // from here nothing the worker posts reaches this job
    if (running == nullptr)
        return;
    running->stop = true;
    running->waitAtMost(stopWaitMs);
}

bool NewA3mkvJob::start(newa3mkv::Request request)
{
    if (busy())
        return false;
    const auto run = ++runNumber;
    running = std::make_shared<Running>();
    std::weak_ptr<Inbox> to = inbox;
    // The thread owns copies of all it uses: the job may be gone before it ends.
    std::thread([request = std::move(request), state = running, to, run] {
        const auto post = [to](std::function<void(NewA3mkvJob&)> call) {
            juce::MessageManager::callAsync([to, call = std::move(call)] {
                if (auto in = to.lock())
                    call(*in->owner);
            });
        };
        const auto say = [&post](const juce::String& line) {
            post([line](NewA3mkvJob& job) {
                if (job.onProgress)
                    job.onProgress(line);
            });
        };
        const auto result = newa3mkv::create(request, say, [state] { return state->stop.load(); });
        state->markFinished();
        post([run, result](NewA3mkvJob& job) { job.finished(run, result); });
    }).detach();
    return true;
}

void NewA3mkvJob::cancel()
{
    if (running != nullptr)
        running->stop = true;
}

void NewA3mkvJob::finished(int run, const newa3mkv::Result& result)
{
    if (run != runNumber)
        return;
    running.reset();
    if (onFinished)
        onFinished(result);
}
