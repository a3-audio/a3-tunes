// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "GuiOptions.h"

namespace
{
// The option's value at args[i + 1], as a path from the working folder; advances i.
std::optional<juce::File> pathValue(const juce::StringArray& args, int& i, juce::String& error)
{
    if (i + 1 >= args.size())
    {
        error = args[i] + " needs a path";
        return std::nullopt;
    }
    return juce::File::getCurrentWorkingDirectory().getChildFile(args[++i]);
}
} // namespace

std::optional<GuiOptions> parseGuiOptions(const juce::StringArray& args, juce::String& error)
{
    GuiOptions options;
    for (int i = 0; i < args.size(); ++i)
    {
        const auto& arg = args[i];
        if (arg == "--smoke")
        {
            options.smoke = true;
            continue;
        }

        juce::File* target = arg == "--library"      ? &options.library
                             : arg == "--open"       ? &options.open
                             : arg == "--index"      ? &options.index
                             : arg == "--screenshot" ? &options.screenshot
                                                     : nullptr;
        if (target == nullptr)
        {
            error = "unknown option " + arg;
            return std::nullopt;
        }
        const auto value = pathValue(args, i, error);
        if (!value)
            return std::nullopt;
        *target = *value;
    }
    return options;
}
