// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// What a drop of original tracks (files, or whole folders) asks of the library, decided before anything
// runs: every audio file below the dropped folders, where its set goes (the first library folder plus the
// path the track had below the folder dropped, so dropping /x/Techno puts its sets into <root>/Techno/...),
// and what is left to do for each: separate it (and then analyse it), only analyse the set already in the
// library, or nothing. A set of the same name anywhere in the library counts as made: a second drop of the
// same folder pays for nothing twice. The window asks once, from the plan's question, and queues the rest.
// Pure: the library and the files are reached through DropFacts, so the rules are tested with fakes.
#pragma once

#include <juce_core/juce_core.h>

#include <functional>
#include <optional>
#include <vector>

struct DroppedAudio
{
    juce::File file;
    juce::String subfolder; // below the library folder: "" for a dropped file, "Techno/Deep" below a dropped "Techno"
};

// Dropped files as they are; dropped folders searched through, their audio files (.wav, .aif, .aiff,
// .flac; hidden files and folders left out) in path order. Anything else dropped is left out.
std::vector<DroppedAudio> collectDroppedAudio(const juce::StringArray& paths);

// <root>/<subfolder>/<name without extension>.a3mkv
juce::File dropTargetFor(const juce::File& root, const DroppedAudio&);

// What a header says about a track, read without decoding.
struct AudioHeader
{
    double sampleRate = 0;
    int channels = 0;
    double seconds = 0;
};

// The library and the files, as the plan sees them.
struct DropFacts
{
    // A set named `fileName` ("Song.a3mkv") anywhere in the library, if there is one.
    std::function<std::optional<juce::File>(const juce::String& fileName)> existingSet;
    // The set holds the server's analysis.
    std::function<bool(const juce::File& set)> analysed;
    // nullopt: the file does not read as audio.
    std::function<std::optional<AudioHeader>(const juce::File&)> header;
};

// The library's own facts: one scan of `roots` for .a3mkv names, the file's stored analysis, JUCE's header.
DropFacts libraryFacts(const juce::Array<juce::File>& roots);

enum class DropWork
{
    separate,    // no set yet: separation, then the ANALYZE chain
    analyseOnly, // the set is there without an analysis: the ANALYZE chain on it
    skip         // done already, or not separable
};

struct PlannedTrack
{
    DroppedAudio source;
    juce::File set; // separate: where the new set goes; analyseOnly and a made skip: the set that is there
    DropWork work = DropWork::skip;
    juce::String why; // skip: one line
};

struct DropPlan
{
    std::vector<PlannedTrack> tracks;
    int toSeparate = 0, toAnalyse = 0;
    int alreadyDone = 0;     // a set of that name is in the library and analysed
    int notSeparable = 0;    // the header refuses it (rate, channels, length, unreadable)
    double separateSeconds = 0; // the audio of the tracks to separate, for the cost estimate

    bool nothingToDo() const { return toSeparate == 0 && toAnalyse == 0; }
    int skipped() const { return alreadyDone + notSeparable; }
    // The one confirmation: what runs, what is skipped and the cost estimate `costHint` (for separateSeconds).
    juce::String question(const juce::File& root, const juce::String& costHint) const;
    // "Nothing to do: 3 tracks dropped, 3 already in the library and analysed".
    juce::String nothingText() const;
};

DropPlan planDrop(const std::vector<DroppedAudio>&, const juce::File& root, const DropFacts&);
