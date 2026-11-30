// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "Separator.h"

#include "InputAudio.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <ctime>
#include <map>

namespace
{
constexpr double gpuSecondsPerAudioSecond = 0.3;
constexpr double a10UsdPerGpuSecond = 0.000306; // modal.com/pricing, 2026-10-28, as cost.py

constexpr int separationTimeoutMs = 3 * 60 * 60 * 1000;
constexpr int installTimeoutMs = 30 * 60 * 1000;
constexpr int deployTimeoutMs = 30 * 60 * 1000;
constexpr int gitTimeoutMs = 10 * 1000;

// The title the separator gets: it names the files, so a fixed one is found without guessing
// how the separator would sanitise the track's own name.
const juce::String stagingTitle = "track";

// What a failed tool said, with the token removed even if the runner did not do it.
juce::String toolFailure(const juce::String& what, const ToolResult& result, const ModalToken& token)
{
    auto message = what + (result.timedOut ? " timed out"
                                           : " failed with exit code " + juce::String(result.exitCode));
    auto said = lastLines(result.err.isNotEmpty() ? result.err : result.out, 10);
    if (said.isNotEmpty())
        message << ":\n" << said;
    return redactValues(message, environmentFor(token));
}

SeparationResult failure(const juce::String& error)
{
    SeparationResult result;
    result.error = error;
    return result;
}

// Whether `file` lies in a folder called originals below `dir`: where the separator keeps a copy
// of its input, which is no stem even when it is named like one.
bool inOriginalsFolder(const juce::File& file, const juce::File& dir)
{
    auto folders = juce::StringArray::fromTokens(file.getParentDirectory().getRelativePathFrom(dir), "/", "");
    return folders.contains("originals");
}

// The one file `<title> - <number> - <name>.flac` anywhere below `dir`, or nullopt.
std::optional<juce::File> findStem(const juce::File& dir, int number)
{
    auto pattern = stagingTitle + " - " + juce::String(number) + " - *.flac";
    auto found = dir.findChildFiles(juce::File::findFiles, true, pattern, juce::File::FollowSymlinks::no);
    found.removeIf([&](const juce::File& f) { return inOriginalsFolder(f, dir); });
    if (found.size() != 1)
        return std::nullopt;
    return found[0];
}

// "track - 1 - low.flac" becomes "1 - low.flac".
juce::String stemFileName(const juce::File& staged)
{
    return staged.getFileName().fromFirstOccurrenceOf(stagingTitle + " - ", false, false);
}

void removeAll(const std::array<juce::File, 4>& files)
{
    for (const auto& f : files)
        if (f != juce::File())
            f.deleteFile();
}

// Moves stems 1..4 from the separator's library into the work dir; on failure moves nothing.
std::optional<juce::String> collectStems(const juce::File& staging, const juce::File& workDir,
                                         std::array<juce::File, 4>& stems)
{
    std::array<juce::File, 4> staged;
    for (int i = 0; i < 4; ++i)
    {
        auto found = findStem(staging, i + 1);
        if (!found)
            return "the separator wrote no single file for stem " + juce::String(i + 1);
        staged[(size_t)i] = *found;
    }
    for (size_t i = 0; i < 4; ++i)
    {
        auto target = workDir.getChildFile(stemFileName(staged[i]));
        if (!staged[i].moveFileTo(target))
        {
            removeAll(stems);
            return "cannot move stem " + juce::String((int)i + 1) + " to " + target.getFullPathName();
        }
        stems[i] = target;
    }
    return std::nullopt;
}

// One trailing "\n" or "\r\n" removed; anything else stays, for validSeparatorVersion to judge.
juce::String withoutLineEnd(juce::String text)
{
    if (text.endsWith("\r\n"))
        return text.dropLastCharacters(2);
    if (text.endsWithChar('\n'))
        return text.dropLastCharacters(1);
    return text;
}

// `git describe --always --dirty` of the checkout, or empty: no .git, no git, or git failed.
juce::String describeCheckout(const juce::File& checkout, ToolRunner& runner)
{
    if (!checkout.getChildFile(".git").exists())
        return {};
    auto git = findTool("git", {});
    if (!git)
        return {};
    auto result = runner.run(*git, {"-C", checkout.getFullPathName(), "describe", "--always", "--dirty"}, {},
                             gitTimeoutMs);
    return result.exitCode == 0 ? withoutLineEnd(result.out) : juce::String();
}

constexpr int longestSeparatorVersion = 64;

// A describe output fit for a3t.json: one short line, no control characters; else empty.
juce::String validSeparatorVersion(const juce::String& value)
{
    if (value.isEmpty() || value.length() > longestSeparatorVersion)
        return {};
    for (auto c : value)
        if (c < 0x20 || c == 0x7f)
            return {};
    return value;
}

// The record beside the venv, or none: a stale one would name another checkout.
void recordSeparatorVersion(const juce::File& venv, const juce::String& described)
{
    auto file = separatorVersionFile(venv);
    const auto version = validSeparatorVersion(described);
    if (version.isEmpty())
        file.deleteFile();
    else if (file.getParentDirectory().createDirectory())
        file.replaceWithText(version + "\n", false, false, "\n");
}
} // namespace

namespace
{
// registry.py: the sum of the checkpoints of the set's models, in the order the window lists them.
const std::vector<std::pair<juce::String, int>>& checkpointRuns()
{
    static const std::vector<std::pair<juce::String, int>> runs = {
        {"space4", 3}, {"space4sw", 3}, {"space4polar", 3}, {"space4deux", 3},
        {"specialist", 2}, {"ensemble4", 2}, {"sw4", 1}, {"htdemucs_ft", 4},
    };
    return runs;
}
} // namespace

std::optional<int> checkpointRunsFor(const juce::String& modelSet)
{
    for (const auto& [name, runs] : checkpointRuns())
        if (name == modelSet)
            return runs;
    return std::nullopt;
}

juce::StringArray modelSetNames()
{
    juce::StringArray names;
    for (const auto& run : checkpointRuns())
        names.add(run.first);
    return names;
}

std::optional<Cost> costFor(double audioSeconds, const juce::String& modelSet)
{
    const auto runs = checkpointRunsFor(modelSet);
    if (!runs)
        return std::nullopt;
    Cost cost;
    cost.audioSeconds = audioSeconds;
    cost.modelSet = modelSet;
    cost.checkpointRuns = *runs;
    cost.gpuSeconds = audioSeconds * gpuSecondsPerAudioSecond * *runs;
    cost.usd = cost.gpuSeconds * a10UsdPerGpuSecond;
    return cost;
}

juce::String describeCostPerMinute(const Cost& perMinute)
{
    return perMinute.modelSet + ": about " + juce::String(juce::roundToInt(perMinute.gpuSeconds)) + " GPU s and $"
           + juce::String(perMinute.usd, 3) + " per minute of audio, estimate";
}

std::optional<Cost> estimateCost(const juce::File& input, const juce::String& modelSet, juce::String& problem)
{
    if (!checkpointRunsFor(modelSet))
    {
        problem = "unknown model set " + modelSet;
        return std::nullopt;
    }

    // The readers take the length from the header (WAV/AIFF chunk sizes, FLAC STREAMINFO), so
    // nothing is decoded. Only a FLAC whose header says "length unknown" (encoded from a pipe)
    // makes JUCE's reader scan the file once.
    auto reader = openInputAudio(input, problem);
    if (reader == nullptr)
        return std::nullopt;
    if (reader->lengthInSamples <= 0)
    {
        problem = input.getFullPathName() + " holds no audio";
        return std::nullopt;
    }

    return costFor((double)reader->lengthInSamples / reader->sampleRate, modelSet);
}

juce::String describeCost(const Cost& cost)
{
    return juce::String(cost.audioSeconds / 60.0, 1) + " min of audio, set " + cost.modelSet
         + ", about " + juce::String(juce::roundToInt(cost.gpuSeconds)) + " GPU s, about $"
         + juce::String(cost.usd, 2) + ", estimate";
}

juce::String utcTimestamp(juce::Time time)
{
    auto seconds = (std::time_t)(time.toMilliseconds() / 1000);
    std::tm utc{};
    gmtime_r(&seconds, &utc);
    char text[32];
    std::strftime(text, sizeof text, "%Y-%m-%dT%H:%M:%SZ", &utc);
    return text;
}

SeparationResult separate(const SeparationJob& job, const ModalToken& token, ToolRunner& runner)
{
    if (!checkpointRunsFor(job.models))
        return failure("unknown model set " + job.models);
    if (!job.separator.existsAsFile())
        return failure("no separator at " + job.separator.getFullPathName() + ": run a3tunes setup");
    if (!job.workDir.createDirectory())
        return failure("cannot create " + job.workDir.getFullPathName());

    auto staging = job.workDir.getNonexistentChildFile("separator-library", "");
    if (!staging.createDirectory())
        return failure("cannot create " + staging.getFullPathName());

    auto ran = runner.run(job.separator,
                          {job.input.getFullPathName(), "--library", staging.getFullPathName(),
                           "--models", job.models, "--title", stagingTitle, "--format", "flac"},
                          environmentFor(token), separationTimeoutMs);

    SeparationResult result;
    if (ran.exitCode != 0 || ran.timedOut)
        result.error = toolFailure("the separator", ran, token);
    else if (auto problem = collectStems(staging, job.workDir, result.stems))
        result.error = *problem;
    staging.deleteRecursively();
    if (result.error.isNotEmpty())
        return result;

    result.ok = true;
    result.source.modelSet = job.models;
    result.source.createdAt = utcTimestamp(juce::Time::getCurrentTime());
    return result;
}

bool setupSeparator(const SetupJob& job, const ModalToken& token, ToolRunner& runner, juce::String& problem)
{
    auto app = job.checkout.getChildFile("modal_app.py");
    if (!app.existsAsFile())
    {
        problem = "no modal_app.py in " + job.checkout.getFullPathName() + ": not an a3-stem-separator checkout";
        return false;
    }

    // A failed install or deploy must not leave the record of an earlier checkout behind.
    separatorVersionFile(job.venv).deleteFile();

    auto installed = runner.run(job.script, {job.checkout.getFullPathName(), job.venv.getFullPathName()}, {},
                                installTimeoutMs);
    if (installed.exitCode != 0 || installed.timedOut)
    {
        problem = toolFailure(job.script.getFileName(), installed, token);
        return false;
    }

    auto deployed = runner.run(job.venv.getChildFile("bin/modal"), {"deploy", app.getFullPathName()},
                               environmentFor(token), deployTimeoutMs);
    if (deployed.exitCode != 0 || deployed.timedOut)
    {
        problem = toolFailure("modal deploy", deployed, token);
        return false;
    }
    recordSeparatorVersion(job.venv, describeCheckout(job.checkout, runner));
    return true;
}

juce::File defaultSeparatorVenv(const juce::File& home)
{
    return home.getChildFile(".local/share/a3-tunes/separator");
}

juce::File separatorExecutable(const juce::File& venv)
{
    return venv.getChildFile("bin/stemseparator");
}

juce::File separatorVersionFile(const juce::File& venv)
{
    return venv.getChildFile("a3tunes-separator-version");
}

juce::String readSeparatorVersion(const juce::File& venv)
{
    return validSeparatorVersion(withoutLineEnd(separatorVersionFile(venv).loadFileAsString()));
}
