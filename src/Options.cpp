// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "Options.h"

#include <a3t/Attachments.h>

namespace
{
// Reads the value of an option that takes one; false (with `error` set) when it is missing.
bool takeValue(const juce::StringArray& args, int& i, juce::String& value, juce::String& error)
{
    if (i + 1 >= args.size())
    {
        error = "option " + args[i] + " needs a value";
        return false;
    }
    value = args[++i];
    return true;
}

// Relative paths are taken from the working directory; juce::File itself wants an absolute one.
juce::File resolvePath(const juce::String& value)
{
    return juce::File::getCurrentWorkingDirectory().getChildFile(value);
}
}

juce::StringArray commandLineArguments(int argc, const char* const* argv)
{
    juce::StringArray args;
    for (int i = 1; i < argc; ++i)
        args.add(juce::String::fromUTF8(argv[i]));
    return args;
}

std::optional<PrepareOptions> parsePrepare(const juce::StringArray& args, juce::String& error)
{
    PrepareOptions options;
    bool haveInput = false;
    bool haveOut = false;

    for (int i = 0; i < args.size(); ++i)
    {
        const auto& arg = args[i];
        juce::String value;

        if (arg == "--dry-run")
            options.dryRun = true;
        else if (arg == "--force")
            options.force = true;
        else if (arg == "--separator-tool")
            options.separatorTool = true;
        else if (arg == "--no-analyze")
            options.analyze = false;
        else if (arg == "--no-enrich")
            options.enrich = false;
        else if (arg == "--no-key")
            options.key = false;
        else if (arg == "--models" || arg == "--out" || arg == "--tools-dir" || arg == "--endpoint")
        {
            if (!takeValue(args, i, value, error))
                return std::nullopt;
            if (arg == "--models")
                options.models = value;
            else if (arg == "--out")
                options.out = resolvePath(value), haveOut = true;
            else if (arg == "--endpoint")
                options.endpoint = value;
            else
                options.toolsDir = resolvePath(value);
        }
        else if (arg.startsWith("--"))
        {
            error = "unknown option " + arg;
            return std::nullopt;
        }
        else if (haveInput)
        {
            error = "only one input file is allowed, got a second: " + arg;
            return std::nullopt;
        }
        else
        {
            options.input = resolvePath(arg);
            haveInput = true;
        }
    }

    if (!haveInput)
    {
        error = "missing input file";
        return std::nullopt;
    }
    if (!haveOut)
    {
        error = "missing --out <dir>";
        return std::nullopt;
    }
    if (options.toolsDir != juce::File() && !options.separatorTool)
    {
        error = "--tools-dir is where --separator-tool finds the stemseparator program; give both or neither";
        return std::nullopt;
    }
    if (options.endpoint.isNotEmpty() && options.separatorTool)
    {
        error = "--endpoint and --separator-tool exclude each other: the server or the program separates";
        return std::nullopt;
    }
    return options;
}

std::optional<SetupOptions> parseSetup(const juce::StringArray& args, juce::String& error)
{
    SetupOptions options;
    for (int i = 0; i < args.size(); ++i)
    {
        const auto& arg = args[i];
        juce::String value;
        if (arg != "--separator" && arg != "--venv" && arg != "--tools-dir")
        {
            error = arg.startsWith("--") ? "unknown option " + arg : "unexpected argument " + arg;
            return std::nullopt;
        }
        if (!takeValue(args, i, value, error))
            return std::nullopt;
        if (arg == "--separator")
            options.checkout = resolvePath(value);
        else if (arg == "--venv")
            options.venv = resolvePath(value);
        else
            options.toolsDir = resolvePath(value);
    }
    if (options.checkout == juce::File())
    {
        error = "missing --separator <a3-stem-separator checkout>";
        return std::nullopt;
    }
    return options;
}

std::optional<AnalyzeOptions> parseAnalyze(const juce::StringArray& args, juce::String& error)
{
    AnalyzeOptions options;
    bool haveTarget = false;
    for (const auto& arg : args)
    {
        if (arg == "--force")
            options.force = true;
        else if (arg.startsWith("--"))
        {
            error = "unknown option " + arg;
            return std::nullopt;
        }
        else if (haveTarget)
        {
            error = "only one file or folder is allowed, got a second: " + arg;
            return std::nullopt;
        }
        else
        {
            options.target = resolvePath(arg);
            haveTarget = true;
        }
    }
    if (!haveTarget)
    {
        error = "missing <file-or-dir>";
        return std::nullopt;
    }
    return options;
}

std::optional<AddSectionsOptions> parseAddSections(const juce::StringArray& args, juce::String& error)
{
    AddSectionsOptions options;
    bool haveTarget = false;
    for (const auto& arg : args)
    {
        if (arg == "--dry-run")
            options.dryRun = true;
        else if (arg.startsWith("--"))
        {
            error = "unknown option " + arg;
            return std::nullopt;
        }
        else if (haveTarget)
        {
            error = "only one file or folder is allowed, got a second: " + arg;
            return std::nullopt;
        }
        else
        {
            options.target = resolvePath(arg);
            haveTarget = true;
        }
    }
    if (!haveTarget)
    {
        error = "missing <file-or-dir>";
        return std::nullopt;
    }
    return options;
}

std::optional<EnrichOptions> parseEnrich(const juce::StringArray& args, juce::String& error)
{
    EnrichOptions options;
    bool haveTarget = false;
    for (int i = 0; i < args.size(); ++i)
    {
        const auto& arg = args[i];
        juce::String value;
        if (arg == "--apply")
            options.apply = true;
        else if (arg == "--min-score")
        {
            if (!takeValue(args, i, value, error))
                return std::nullopt;
            const auto score = value.getDoubleValue();
            if (score <= 0.0 || score > 1.0)
            {
                error = "--min-score must be a number above 0 and up to 1";
                return std::nullopt;
            }
            options.minScore = score;
        }
        else if (arg.startsWith("--"))
        {
            error = "unknown option " + arg;
            return std::nullopt;
        }
        else if (haveTarget)
        {
            error = "only one file or folder is allowed, got a second: " + arg;
            return std::nullopt;
        }
        else
        {
            options.target = resolvePath(arg);
            haveTarget = true;
        }
    }
    if (!haveTarget)
    {
        error = "missing <file-or-dir>";
        return std::nullopt;
    }
    return options;
}

std::optional<AddWaveformOptions> parseAddWaveform(const juce::StringArray& args, juce::String& error)
{
    AddWaveformOptions options;
    bool haveTarget = false;
    for (int i = 0; i < args.size(); ++i)
    {
        const auto& arg = args[i];
        juce::String value;
        if (arg == "--dry-run")
            options.dryRun = true;
        else if (arg == "--columns-per-second")
        {
            if (!takeValue(args, i, value, error))
                return std::nullopt;
            const auto columns = value.getIntValue();
            if (!value.containsOnly("0123456789") || columns < 1 || columns > a3t::maxColumnsPerSecond)
            {
                error = "--columns-per-second must be a whole number from 1 to " + juce::String(a3t::maxColumnsPerSecond);
                return std::nullopt;
            }
            options.columnsPerSecond = columns;
        }
        else if (arg.startsWith("--"))
        {
            error = "unknown option " + arg;
            return std::nullopt;
        }
        else if (haveTarget)
        {
            error = "only one file or folder is allowed, got a second: " + arg;
            return std::nullopt;
        }
        else
        {
            options.target = resolvePath(arg);
            haveTarget = true;
        }
    }
    if (!haveTarget)
    {
        error = "missing <file-or-dir>";
        return std::nullopt;
    }
    return options;
}

juce::File defaultAnalysisCache()
{
    return juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile(".config/StemDeck/analysis.xml");
}

namespace
{
std::optional<eventrules::RuleSet> ruleSetNamed(const juce::String& name)
{
    if (name == "v1")
        return eventrules::RuleSet::v1;
    if (name == "v2")
        return eventrules::RuleSet::v2;
    if (name == "v3")
        return eventrules::RuleSet::v3;
    if (name == "v4")
        return eventrules::RuleSet::v4;
    return std::nullopt;
}
} // namespace

std::optional<EventsOptions> parseEvents(const juce::StringArray& args, juce::String& error)
{
    EventsOptions options;
    options.cache = defaultAnalysisCache();
    bool haveLibrary = false;
    for (int i = 0; i < args.size(); ++i)
    {
        const auto& arg = args[i];
        juce::String value;
        if (arg == "--replace")
            options.replace = true;
        else if (arg == "--dry-run")
            options.dryRun = true;
        else if (arg == "--rules" || arg == "--only" || arg == "--cache")
        {
            if (!takeValue(args, i, value, error))
                return std::nullopt;
            if (arg == "--only")
                options.only = value;
            else if (arg == "--cache")
                options.cache = resolvePath(value);
            else if (value == "v5")
            {
                options.rules = eventrules::RuleSet::v4;
                options.analysisRules = true;
            }
            else if (const auto rules = ruleSetNamed(value))
            {
                options.rules = *rules;
                options.analysisRules = false;
            }
            else
            {
                error = "--rules is v1, v2, v3, v4 or v5, not " + value;
                return std::nullopt;
            }
        }
        else if (arg.startsWith("--"))
        {
            error = "unknown option " + arg;
            return std::nullopt;
        }
        else if (haveLibrary)
        {
            error = "only one library folder is allowed, got a second: " + arg;
            return std::nullopt;
        }
        else
        {
            options.library = resolvePath(arg);
            haveLibrary = true;
        }
    }
    if (!haveLibrary)
    {
        error = "missing <library>";
        return std::nullopt;
    }
    return options;
}

std::optional<RephaseOptions> parseRephase(const juce::StringArray& args, juce::String& error)
{
    RephaseOptions options;
    bool haveTarget = false;
    for (const auto& arg : args)
    {
        if (arg == "--write")
            options.write = true;
        else if (arg.startsWith("--"))
        {
            error = "unknown option " + arg;
            return std::nullopt;
        }
        else if (haveTarget)
        {
            error = "only one file or folder is allowed, got a second: " + arg;
            return std::nullopt;
        }
        else
        {
            options.target = resolvePath(arg);
            haveTarget = true;
        }
    }
    if (!haveTarget)
    {
        error = "missing <file-or-dir>";
        return std::nullopt;
    }
    return options;
}
