// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <atomic>

// The GUI runner's one replacement of every form of the global operator new and delete
// (AllocationCounter.cpp, as StemDeck's spatial runner has it): it counts the allocations and frees
// of the thread that asks for it, so an audio block can be shown to make none. Other threads and
// other tests see the plain allocator.
namespace alloccount
{
extern thread_local bool counting;
extern std::atomic<int> allocations, deallocations;

// Counts this thread's allocations and frees while it lives; ended before the caller's assertions,
// whose failure messages allocate themselves.
struct Scope
{
    Scope()
    {
        allocations = 0;
        deallocations = 0;
        counting = true;
    }
    ~Scope() { counting = false; }
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;
};
} // namespace alloccount
