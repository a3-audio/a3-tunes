// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <juce_core/juce_core.h>

#include <optional>

struct ToolResult
{
    int exitCode = -1; // -1: the tool could not be started or was killed by a signal
    juce::String out, err;
    bool timedOut = false;
    bool interrupted = false; // stopped because an interrupt was requested (exitCode -1)
};

// ---- interrupt ------------------------------------------------------------------------------
// One process-wide flag. SIGINT and SIGTERM set it once the handlers are installed; a running
// ProcessToolRunner call then kills its tool's process group, reaps it and returns, so the caller
// unwinds normally and its clean-up runs.
void installInterruptHandlers();
void requestInterrupt(); // what the handlers do; async-signal-safe
bool interruptRequested();
void clearInterrupt();

// Runs external tools. Later stages take a ToolRunner& so tests can script the results.
class ToolRunner
{
public:
    virtual ~ToolRunner() = default;

    // `extraEnvironment` is added to the child's environment only. Its values never appear in
    // the argument list, in `err`, or in any message of the runner.
    virtual ToolResult run(const juce::File& exe,
                           const juce::StringArray& args,
                           const juce::StringPairArray& extraEnvironment,
                           int timeoutMs) = 0;
};

// Real implementation over posix_spawn (not juce::ChildProcess: that cannot give the child its
// own environment or process group). On timeout the whole process group is killed, so
// descendants of the tool go with it.
class ProcessToolRunner : public ToolRunner
{
public:
    ToolResult run(const juce::File& exe,
                   const juce::StringArray& args,
                   const juce::StringPairArray& extraEnvironment,
                   int timeoutMs) override;
};

ToolResult runTool(const juce::File& exe,
                   const juce::StringArray& args,
                   const juce::StringPairArray& extraEnvironment,
                   int timeoutMs);

// Replaces every non-empty value of `values` in `text` by "***", the longest value first, so a
// value that contains another is never left half visible.
juce::String redactValues(juce::String text, const juce::StringPairArray& values);

// Where packages install their tools: /usr/lib/a3tunes (Tunes' own, so Tunes needs no StemDeck
// installed), then /usr/lib/stemdeck.
juce::Array<juce::File> packageToolDirs();

// Search order: `toolsDir` (the explicit --tools-dir, if it is a directory), then PATH,
// then `packageDirs` in their order.
std::optional<juce::File> findTool(const juce::String& name, const juce::File& toolsDir,
                                   const juce::Array<juce::File>& packageDirs = packageToolDirs());

// The last `count` lines of a tool's output: what a failure message quotes.
juce::String lastLines(const juce::String& text, int count);
