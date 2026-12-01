// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// Files only their owner may read: the Modal token and the settings beside it in ~/.config/a3-tunes.
#pragma once

#include <juce_core/juce_core.h>

#include <optional>
#include <string>

// Makes the folder (and its parents) if needed and sets it to mode 0700; refused unless it is a
// real directory that belongs to the user.
bool ensureOwnerOnlyDirectory(const juce::File& dir, juce::String& problem);

// Writes a fresh 0600 temporary beside `file` and renames it over it, so the content is never
// readable by others, not even for a moment, and a crash never leaves half a file. `problem` names
// files, never the content.
bool writeOwnerOnlyFile(const juce::File& file, const std::string& content, juce::String& problem);

// The whole content of `file`, refused unless it is a regular file (no symbolic link) that belongs
// to the user and that nobody else may read. `problem` names the file, never its content.
std::optional<juce::String> readOwnerOnlyFile(const juce::File& file, juce::String& problem);
