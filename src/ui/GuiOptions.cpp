// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "GuiOptions.h"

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
        if (arg == "--library")
        {
            if (i + 1 >= args.size())
            {
                error = "--library needs a folder";
                return std::nullopt;
            }
            options.library = juce::File::getCurrentWorkingDirectory().getChildFile(args[++i]);
            continue;
        }
        error = "unknown option " + arg;
        return std::nullopt;
    }
    return options;
}
