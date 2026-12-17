// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "AnalyzeStore.h"

#include <a3t/Reader.h>
#include <a3t/Writer.h>

namespace analyzestore
{
namespace
{
// A new object with the same members: the opened data's extra is shared with whoever holds it.
juce::var withMember(const juce::var& extra, const char* name, const juce::var& value)
{
    auto* made = new juce::DynamicObject();
    if (const auto* old = extra.getDynamicObject())
        for (const auto& property : old->getProperties())
            made->setProperty(property.name, property.value);
    made->setProperty(name, value);
    return juce::var(made);
}
} // namespace

std::optional<analyze::Result> read(const a3t::A3tData& data)
{
    const auto* extra = data.analysis.extra.getDynamicObject();
    if (extra == nullptr || !extra->hasProperty(key))
        return std::nullopt;
    auto parsed = analyze::parse(extra->getProperty(key));
    if (auto* result = std::get_if<analyze::Result>(&parsed))
        return std::move(*result);
    return std::nullopt;
}

juce::String store(const juce::File& a3mkv, const analyze::Result& result)
{
    const auto opened = a3t::openTrack(a3mkv);
    if (opened.status != a3t::Status::ok)
        return opened.error.isNotEmpty() ? opened.error : juce::String("not a readable .a3mkv");

    auto data = opened.data;
    data.analysis.extra = withMember(data.analysis.extra, key, analyze::toVar(result));
    if (const auto written = a3t::rewriteMetadata(a3mkv, data); !written.ok)
        return written.error;

    const auto readBack = a3t::openTrack(a3mkv);
    if (readBack.status != a3t::Status::ok)
        return "written, but the file does not open again: " + readBack.error;
    const auto stored = read(readBack.data);
    if (!stored || !(*stored == result))
        return "written, but reading it back gives another analysis";
    return {};
}
} // namespace analyzestore
