// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "InputTags.h"

#include "Prepare.h"

#include <algorithm>
#include <cctype>
#include <memory>

extern "C"
{
#include <libavformat/avformat.h>
#include <libavutil/dict.h>
#include <libavutil/log.h>
}

namespace
{
constexpr int longestValueBytes = 512;
constexpr int highestRating = 5;

bool sameName(const std::string& a, const std::string& b)
{
    return a.size() == b.size()
        && std::equal(a.begin(), a.end(), b.begin(),
                      [](char x, char y) { return std::tolower((unsigned char)x) == std::tolower((unsigned char)y); });
}

bool isControl(juce::juce_wchar c)
{
    return c < 0x20 || (c >= 0x7f && c <= 0x9f);
}

// Empty when the bytes are not valid UTF-8 or nothing is left after cleaning.
juce::String sanitise(const std::string& raw)
{
    if (!juce::CharPointer_UTF8::isValidString(raw.c_str(), (int)raw.size()))
        return {};
    juce::String clean;
    for (auto c : juce::String::fromUTF8(raw.c_str(), (int)raw.size()))
        if (!isControl(c))
            clean += juce::String::charToString(c);
    return truncateUtf8(clean.trim(), longestValueBytes).trim();
}

// The first non-empty value among the names, tried in the order given.
juce::String valueOf(const InputTags& tags, std::initializer_list<const char*> names)
{
    for (const auto* name : names)
        for (const auto& [key, value] : tags)
            if (sameName(key, name))
                if (const auto clean = sanitise(value); clean.isNotEmpty())
                    return clean;
    return {};
}

bool onlyDigits(const juce::String& text, int longest)
{
    return text.isNotEmpty() && text.length() <= longest && text.containsOnly("0123456789");
}

// "3/12" is 3; anything that is not a plain number is 0.
int numberBeforeSlash(const juce::String& text)
{
    const auto part = text.upToFirstOccurrenceOf("/", false, false).trim();
    return onlyDigits(part, 4) ? part.getIntValue() : 0;
}

// The first four characters when they are digits ("2025-06-06" is 2025); else 0.
int yearOf(const juce::String& text)
{
    const auto head = text.substring(0, 4);
    return head.length() == 4 && head.containsOnly("0123456789") ? head.getIntValue() : 0;
}

int ratingOf(const juce::String& text)
{
    if (!onlyDigits(text, 3))
        return 0;
    const auto rating = text.getIntValue();
    return rating <= highestRating ? rating : 0;
}

void setIfPresent(juce::String& field, const juce::String& value)
{
    if (value.isNotEmpty())
        field = value;
}

struct FormatCloser
{
    void operator()(AVFormatContext* c) const { avformat_close_input(&c); }
};
} // namespace

void applyInputTags(const InputTags& tags, a3t::TrackInfo& track)
{
    setIfPresent(track.title, valueOf(tags, {"title"}));
    setIfPresent(track.artist, valueOf(tags, {"artist"}));
    setIfPresent(track.album, valueOf(tags, {"album"}));
    setIfPresent(track.albumArtist, valueOf(tags, {"album_artist", "albumartist", "album artist"}));
    setIfPresent(track.genre, valueOf(tags, {"genre"}));
    setIfPresent(track.label, valueOf(tags, {"label", "publisher", "organization"}));
    setIfPresent(track.composer, valueOf(tags, {"composer"}));
    setIfPresent(track.lyricist, valueOf(tags, {"lyricist", "lyrics-writer"}));
    setIfPresent(track.remixer, valueOf(tags, {"remixer", "remixed by"}));
    setIfPresent(track.comment, valueOf(tags, {"comment", "description"}));
    setIfPresent(track.isrc, valueOf(tags, {"isrc"}));

    if (const auto year = yearOf(valueOf(tags, {"date", "year", "originaldate"})); year > 0)
        track.year = year;
    if (const auto number = numberBeforeSlash(valueOf(tags, {"track", "tracknumber"})); number > 0)
        track.trackNo = number;
    if (const auto number = numberBeforeSlash(valueOf(tags, {"disc", "discnumber"})); number > 0)
        track.discNo = number;
    if (const auto rating = ratingOf(valueOf(tags, {"rating"})); rating > 0)
        track.rating = rating;
}

InputTags readInputTags(const juce::File& file)
{
    InputTags tags;
    try
    {
        AVFormatContext* opened = nullptr;
        if (avformat_open_input(&opened, file.getFullPathName().toRawUTF8(), nullptr, nullptr) < 0)
            return tags;
        std::unique_ptr<AVFormatContext, FormatCloser> format(opened);
        const AVDictionaryEntry* entry = nullptr;
        while ((entry = av_dict_get(format->metadata, "", entry, AV_DICT_IGNORE_SUFFIX)) != nullptr)
            tags.emplace_back(entry->key, entry->value);
    }
    catch (...)
    {
        tags.clear();
    }
    return tags;
}
