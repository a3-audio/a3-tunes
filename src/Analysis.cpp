// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "Analysis.h"

#include "SectionAnalysis.h"

namespace
{
AnalysisResult failure(const juce::String& error)
{
    AnalysisResult result;
    result.error = error;
    return result;
}

StemSet stemSetOf(const std::array<juce::File, 4>& stems, const std::array<juce::String, 4>& labels,
                  juce::AudioFormatManager& formats)
{
    StemSet set;
    set.name = "track";
    for (size_t s = 0; s < stems.size(); ++s)
    {
        set.files[s] = stems[s];
        set.stemNames[s] = labels[s];
    }
    std::unique_ptr<juce::AudioFormatReader> first(formats.createReaderFor(stems[0]));
    if (first != nullptr && first->sampleRate > 0)
        set.lengthSeconds = (double)first->lengthInSamples / first->sampleRate;
    return set;
}

// The analysis reads the stems itself; checked first so that an unreadable stem is named rather
// than reported as "no beat grid".
juce::String unreadableStem(const std::array<juce::File, 4>& stems, juce::AudioFormatManager& formats)
{
    for (const auto& stem : stems)
    {
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(stem));
        if (reader == nullptr || reader->lengthInSamples <= 0)
            return "cannot read the stem " + stem.getFullPathName();
    }
    return {};
}
} // namespace

AnalysisResult runAnalysis(const std::array<juce::File, 4>& stems, const std::array<juce::String, 4>& labels,
                           const std::function<bool()>& shouldAbort)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    if (auto problem = unreadableStem(stems, formats); problem.isNotEmpty())
        return failure(problem);

    const auto set = stemSetOf(stems, labels, formats);
    const auto grid = TempoAnalysis::analyse(set, formats, shouldAbort);
    if (!grid.isValid())
        return failure("no beat grid found in the stems (nothing rhythmic?)");

    const auto features = SectionAnalysis::analyse(set, formats, grid, shouldAbort);
    if (!features)
        return failure("the section analysis failed on the stems");

    AnalysisResult result;
    result.ok = true;
    result.grid = grid;
    result.sections = toSectionFeatures(*features);
    return result;
}

std::optional<a3t::SectionFeatures> runSectionAnalysis(const std::array<juce::File, 4>& stems,
                                                       const std::array<juce::String, 4>& labels, const BeatGrid& grid,
                                                       juce::String& problem, const std::function<bool()>& shouldAbort)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    problem = unreadableStem(stems, formats);
    if (problem.isNotEmpty())
        return std::nullopt;
    const auto features = SectionAnalysis::analyse(stemSetOf(stems, labels, formats), formats, grid, shouldAbort);
    if (!features)
    {
        problem = "the section analysis failed on the stems";
        return std::nullopt;
    }
    return toSectionFeatures(*features);
}

a3t::SectionFeatures toSectionFeatures(const sections::Features& features)
{
    a3t::SectionFeatures converted;
    converted.startSeconds = features.startSeconds;
    converted.hopSeconds = features.hopSeconds;
    converted.rms.reserve(features.frames.size() * sections::numStems);
    converted.onsets.reserve(features.frames.size() * sections::numStems);
    for (const auto& frame : features.frames)
    {
        converted.rms.insert(converted.rms.end(), frame.rms.begin(), frame.rms.end());
        converted.onsets.insert(converted.onsets.end(), frame.onsets.begin(), frame.onsets.end());
    }
    return converted;
}
