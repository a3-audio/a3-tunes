// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "NewA3mkv.h"

#include "InputAudio.h"
#include "InputTags.h"
#include "Separator.h"

#include <a3t/Audio.h>
#include <a3t/Writer.h>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <optional>
#include <unistd.h>
#include <vector>

namespace newa3mkv
{
namespace
{
constexpr size_t maxNameBytes = 200;
const juce::String extension = ".a3mkv";
// What FAT and exFAT refuse in a name, besides the path separator: a library on a USB stick takes the name too.
const juce::String refusedCharacters = "/\\:*?\"<>|";

// One source as the checks see it: what the row is called and the file.
struct Source
{
    juce::String role; // "Stem 2", "ORIGINAL"
    juce::File file;
    juce::int64 frames = 0;

    juce::String name() const { return role + " (" + file.getFileName() + ")"; }
};

std::vector<Source> sourcesOf(const Request& request)
{
    std::vector<Source> sources;
    for (size_t s = 0; s < request.stems.size(); ++s)
        sources.push_back({"Stem " + juce::String((int)s + 1), request.stems[s]});
    if (request.original != juce::File())
        sources.push_back({"ORIGINAL", request.original});
    return sources;
}

juce::String cleanPart(const juce::String& text)
{
    juce::String clean;
    for (auto p = text.getCharPointer(); !p.isEmpty(); ++p)
    {
        const auto c = *p;
        if (c < 0x20 || c == 0x7f)
            continue;
        clean += refusedCharacters.containsChar(c) ? juce::juce_wchar('_') : c;
    }
    return clean.trim();
}

// Cut to `bytes` of UTF-8 without splitting a character.
juce::String cutToBytes(const juce::String& text, size_t bytes)
{
    auto cut = text;
    while (cut.getNumBytesAsUTF8() > bytes)
        cut = cut.dropLastCharacters(1);
    return cut;
}

juce::String stripDotsAndSpaces(juce::String name)
{
    name = name.trimCharactersAtStart(". ").trimCharactersAtEnd(". ");
    return name;
}

Result refusal(const juce::String& message)
{
    Result result;
    result.message = message;
    return result;
}

Result cancelledResult()
{
    Result result;
    result.cancelled = true;
    result.message = "NEW a3mkv cancelled; nothing was written";
    return result;
}

// Why the request cannot even be checked: a stem not chosen, no title, no folder.
juce::String whyIncomplete(const Request& request)
{
    for (size_t s = 0; s < request.stems.size(); ++s)
        if (request.stems[s] == juce::File())
            return "Stem " + juce::String((int)s + 1) + ": no file chosen";
    if (fileNameFor(request.data.track.artist, request.data.track.title).isEmpty())
        return "Type a title: the file is named after artist and title";
    if (!request.folder.isDirectory())
        return "The library folder " + request.folder.getFullPathName() + " is not there";
    return {};
}

juce::String alreadyThere(const juce::File& target)
{
    return target.getFileName() + " is in " + target.getParentDirectory().getFullPathName()
           + " already; nothing is overwritten. Change the title or the artist";
}

// The source's format, rate and exact length (counted as the writer counts it); why not, naming it.
juce::String check(Source& source)
{
    juce::String problem;
    const auto reader = openInputAudio(source.file, problem);
    if (reader == nullptr)
        return source.role + ": " + problem;
    if ((int)reader->sampleRate != sampleRate)
        return source.name() + " is at " + juce::String((int)reader->sampleRate) + " Hz; every file must be at "
               + juce::String(sampleRate) + " Hz (convert it first, nothing is resampled here)";
    const auto counted = a3t::countFramesQuickly(source.file);
    if (!counted || *counted <= 0)
        return source.name() + " holds no audio that can be counted";
    source.frames = *counted;
    return {};
}

juce::String lengthMismatch(const Source& first, const Source& other)
{
    return other.name() + " is " + juce::String(other.frames) + " frames long, " + first.name() + " "
           + juce::String(first.frames) + ": the stems and the original must be exactly as long (nothing is cut or padded)";
}

a3t::StemSource looseFiles()
{
    a3t::StemSource source;
    source.method = "loose-files";
    source.createdAt = utcTimestamp(juce::Time::getCurrentTime());
    return source;
}

a3t::WriteRequest writeRequestOf(const Request& request, const juce::File& output)
{
    a3t::WriteRequest write;
    write.original = request.original;
    write.noOriginal = request.original == juce::File();
    write.stems.assign(request.stems.begin(), request.stems.end());
    write.convert = a3t::ConvertTarget::flac44k24();
    write.output = output;
    write.data = request.data;
    if (write.data.revision == 0)
        write.data.revision = 1;
    for (size_t s = 0; s < request.labels.size(); ++s)
        write.data.stems[s].label = request.labels[s].trim();
    write.data.stemSource = looseFiles();
    if (!write.noOriginal && write.data.track.tags.empty())
        write.data.track.tags = sourceTagsOf(readInputTags(request.original)).tags;
    return write;
}

// A name in the target's folder no library scan takes for a set: hidden, and not ending in .a3mkv.
juce::File temporaryFor(const juce::File& target)
{
    return target.getSiblingFile("." + target.getFileName() + "." + juce::Uuid().toString() + ".new");
}

// rename(2) that refuses an existing target: renameat2's RENAME_NOREPLACE, else (a file system without it) a hard
// link, which fails on an existing name too; only where neither exists, a check right before the rename.
juce::String renameNoReplace(const juce::File& from, const juce::File& to)
{
    const auto source = from.getFullPathName().toRawUTF8();
    const auto target = to.getFullPathName().toRawUTF8();
    if (::renameat2(AT_FDCWD, source, AT_FDCWD, target, RENAME_NOREPLACE) == 0)
        return {};
    if (errno == EEXIST)
        return alreadyThere(to);
    if (errno != EINVAL && errno != ENOSYS)
        return "cannot name " + to.getFullPathName() + ": " + juce::String(std::strerror(errno));
    if (::link(source, target) == 0)
        return ::unlink(source) == 0 ? juce::String() : "cannot remove " + from.getFullPathName();
    if (errno == EEXIST)
        return alreadyThere(to);
    if (to.exists())
        return alreadyThere(to);
    return from.moveFileTo(to) ? juce::String() : "cannot name " + to.getFullPathName();
}

// Every source checked in turn, then all as long as the first stem: a refusal or a cancel, none when they are fine.
std::optional<Result> checkAll(std::vector<Source>& sources, const std::function<void(const juce::String&)>& say,
                               const std::function<bool()>& stop)
{
    for (auto& source : sources)
    {
        if (stop())
            return cancelledResult();
        say("Checking " + source.name());
        if (const auto why = check(source); why.isNotEmpty())
            return refusal(why);
    }
    for (const auto& source : sources)
        if (source.frames != sources.front().frames)
            return refusal(lengthMismatch(sources.front(), source));
    return std::nullopt;
}
} // namespace

bool hasAllStems(const Request& request)
{
    for (const auto& stem : request.stems)
        if (stem == juce::File())
            return false;
    return true;
}

juce::String defaultLabel(const juce::File& stem)
{
    return stem.getFileNameWithoutExtension();
}

juce::String defaultTitle(const juce::File& original, const juce::File& firstStem)
{
    if (original != juce::File())
        return original.getFileNameWithoutExtension();
    return firstStem != juce::File() ? firstStem.getFileNameWithoutExtension() : juce::String();
}

juce::String fileNameFor(const juce::String& artist, const juce::String& title)
{
    const auto cleanTitle = cleanPart(title);
    if (cleanTitle.isEmpty())
        return {};
    const auto cleanArtist = cleanPart(artist);
    const auto stem = cleanArtist.isNotEmpty() ? cleanArtist + " - " + cleanTitle : cleanTitle;
    const auto name = stripDotsAndSpaces(cutToBytes(stripDotsAndSpaces(stem), maxNameBytes - extension.length()));
    return name.isNotEmpty() ? name + extension : juce::String();
}

a3t::TrackInfo fieldsOfMix(const juce::File& original)
{
    a3t::TrackInfo fields;
    fields.title = defaultTitle(original, {});
    applyInputTags(readInputTags(original), fields);
    return fields;
}

juce::File targetOf(const Request& request)
{
    const auto name = fileNameFor(request.data.track.artist, request.data.track.title);
    return name.isNotEmpty() ? request.folder.getChildFile(name) : juce::File();
}

Result create(const Request& request, const std::function<void(const juce::String&)>& progress,
              const std::function<bool()>& cancelled)
{
    const auto say = [&progress](const juce::String& line) {
        if (progress)
            progress(line);
    };
    const auto stop = [&cancelled] { return cancelled && cancelled(); };

    if (const auto why = whyIncomplete(request); why.isNotEmpty())
        return refusal(why);
    const auto target = targetOf(request);
    if (target.exists())
        return refusal(alreadyThere(target));

    auto sources = sourcesOf(request);
    if (auto refused = checkAll(sources, say, stop))
        return *refused;
    if (stop())
        return cancelledResult();

    say("Writing " + target.getFileName());
    const auto temporary = temporaryFor(target);
    const auto written = a3t::writeTrack(writeRequestOf(request, temporary));
    if (!written.ok)
    {
        temporary.deleteFile();
        return refusal("Writing " + target.getFileName() + " failed: " + written.error);
    }
    if (stop())
    {
        temporary.deleteFile();
        return cancelledResult();
    }
    if (const auto why = renameNoReplace(temporary, target); why.isNotEmpty())
    {
        temporary.deleteFile();
        return refusal(why);
    }
    Result result;
    result.ok = true;
    result.file = target;
    result.message = "Created " + target.getFileName() + ". Run ANALYZE to add the grid, key and 3D events.";
    return result;
}
} // namespace newa3mkv
