// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "ToolRunner.h"

#include <deque>
#include <functional>
#include <vector>

// Records every call and answers with the scripted results in order (the last one repeats), or,
// when `handler` is set, with what it returns (it may write files as the tool would).
class FakeToolRunner : public ToolRunner
{
public:
    struct Call
    {
        juce::File exe;
        juce::StringArray args;
        juce::StringPairArray environment;
        int timeoutMs;
    };

    std::vector<Call> calls;
    std::deque<ToolResult> scripted;
    std::function<ToolResult(const Call&)> handler;

    ToolResult run(const juce::File& exe,
                   const juce::StringArray& args,
                   const juce::StringPairArray& extraEnvironment,
                   int timeoutMs) override
    {
        calls.push_back({exe, args, extraEnvironment, timeoutMs});
        if (handler)
            return handler(calls.back());
        if (scripted.empty())
            return {};
        auto result = scripted.front();
        if (scripted.size() > 1)
            scripted.pop_front();
        return result;
    }
};
