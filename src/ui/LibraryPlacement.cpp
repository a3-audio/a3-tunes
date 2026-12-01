// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "LibraryPlacement.h"

#include <Prepare.h>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>

namespace
{
const juce::String extension = ".a3mkv";
constexpr int mostKeepBothTries = 1000;

// Hidden and without the .a3mkv ending: the library scan (*.a3mkv) never lists a file on its way in.
juce::File partFileFor(const juce::File& folder, const juce::String& base)
{
    return folder.getChildFile("." + base + extension + ".part-"
                               + juce::String::toHexString(juce::Random::getSystemRandom().nextInt64()));
}

// `from` takes the name `to` only if nobody has it; false with errno EEXIST otherwise.
bool renameNoReplace(const juce::File& from, const juce::File& to)
{
    const auto* source = from.getFullPathName().toRawUTF8();
    const auto* target = to.getFullPathName().toRawUTF8();
    if (::renameat2(AT_FDCWD, source, AT_FDCWD, target, RENAME_NOREPLACE) == 0)
        return true;
    if (errno != EINVAL && errno != ENOSYS)
        return false;
    // A file system without RENAME_NOREPLACE: a hard link refuses a taken name the same way.
    if (::link(source, target) != 0)
        return false;
    ::unlink(source);
    return true;
}

juce::String lastError()
{
    return juce::String(std::strerror(errno));
}

// The part file goes back where the finished track came from, so nothing new stays in the folder
// and the paid result is not lost.
Placed giveBack(const juce::File& part, const juce::File& staged, const juce::String& problem)
{
    Placed placed;
    placed.problem = problem;
    if (!moveStem(part, staged))
        placed.problem << "; the separated file is at " << part.getFullPathName();
    return placed;
}
} // namespace

juce::File libraryTargetFor(const juce::File& folder, const juce::File& input)
{
    return folder.getChildFile(input.getFileNameWithoutExtension() + extension);
}

juce::File keepBothTargetFor(const juce::File& folder, const juce::String& base)
{
    for (int n = 2;; ++n)
    {
        const auto file = folder.getChildFile(base + " (" + juce::String(n) + ")" + extension);
        if (!file.exists())
            return file;
    }
}

Placed placeInLibrary(const juce::File& staged, const juce::File& folder, const juce::String& base, PlaceChoice choice)
{
    if (!folder.isDirectory())
        return {false, {}, false, folder.getFullPathName() + " is not a folder"};
    const auto part = partFileFor(folder, base);
    if (!moveStem(staged, part))
    {
        const auto why = lastError();
        if (staged.existsAsFile())
            part.deleteFile();
        return {false, {}, false, "cannot write into " + folder.getFullPathName() + ": " + why};
    }

    const auto plain = folder.getChildFile(base + extension);
    if (choice == PlaceChoice::replace)
    {
        if (::rename(part.getFullPathName().toRawUTF8(), plain.getFullPathName().toRawUTF8()) == 0)
            return {true, plain, false, {}};
        return giveBack(part, staged, "cannot replace " + plain.getFullPathName() + ": " + lastError());
    }

    auto target = choice == PlaceChoice::keepBoth ? keepBothTargetFor(folder, base) : plain;
    for (int tries = 0; tries < mostKeepBothTries; ++tries)
    {
        if (renameNoReplace(part, target))
            return {true, target, target != plain && choice == PlaceChoice::newName, {}};
        if (errno != EEXIST)
            break;
        target = keepBothTargetFor(folder, base);
    }
    return giveBack(part, staged, "cannot name the track " + target.getFullPathName() + ": " + lastError());
}
