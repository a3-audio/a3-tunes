// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// Runs the message loop from a test until a condition holds: what callAsync posts is delivered.
// a3-tunes builds JUCE without modal loops (runDispatchLoopUntil is not there), so this calls
// the Linux dispatcher that runDispatchLoop itself uses.
#pragma once

#include <juce_events/juce_events.h>

#include <functional>

namespace juce::detail
{
bool dispatchNextMessageOnSystemQueue(bool returnIfNoPendingMessages);
}

namespace uitest
{
// True once `done` holds; false after `timeoutMs`.
inline bool pumpUntil(const std::function<bool()>& done, int timeoutMs = 5000)
{
    const auto end = juce::Time::getMillisecondCounter() + (juce::uint32)timeoutMs;
    while (!done())
    {
        if (juce::Time::getMillisecondCounter() > end)
            return false;
        if (!juce::detail::dispatchNextMessageOnSystemQueue(true))
            juce::Thread::sleep(2);
    }
    return true;
}

// Delivers what is pending for `ms` milliseconds.
inline void pumpFor(int ms)
{
    pumpUntil([] { return false; }, ms);
}
} // namespace uitest
