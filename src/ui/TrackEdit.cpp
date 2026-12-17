// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "TrackEdit.h"

#include <cmath>

using trackedit::Field;
using trackedit::Group;

namespace
{
constexpr int maxRating = 5;
constexpr double maxGainDb = 99.0;
constexpr double newKeyConfidence = 1.0; // a key typed by hand is sure

bool isCamelot(const juce::String& token)
{
    const auto letter = token.getLastCharacter();
    if (token.length() < 2 || token.length() > 3 || (letter != 'A' && letter != 'B' && letter != 'a' && letter != 'b'))
        return false;
    const auto number = token.dropLastCharacters(1);
    return number.containsOnly("0123456789") && number.getIntValue() >= 1 && number.getIntValue() <= 12;
}

// An unsigned count: empty is 0.
std::optional<int> countOf(const juce::String& text)
{
    if (text.isEmpty())
        return 0;
    if (!text.containsOnly("0123456789") || text.length() > 9)
        return std::nullopt;
    return text.getIntValue();
}

std::optional<double> numberOf(const juce::String& text)
{
    const auto t = text.retainCharacters("0123456789.-+eE");
    if (t != text || text.isEmpty())
        return std::nullopt;
    const auto value = text.getDoubleValue();
    return std::isfinite(value) ? std::optional<double>(value) : std::nullopt;
}

bool isIsoDate(const juce::String& text)
{
    if (text.length() < 10 || text[4] != '-' || text[7] != '-')
        return false;
    return text.substring(0, 4).containsOnly("0123456789") && text.substring(5, 7).containsOnly("0123456789")
           && text.substring(8, 10).containsOnly("0123456789");
}

// The track's string field, or its count field; null for the others. For a const track and a mutable one.
template <class Track>
auto textField(Track& track, Field field) -> decltype(&track.title)
{
    switch (field)
    {
        case Field::title: return &track.title;
        case Field::artist: return &track.artist;
        case Field::albumArtist: return &track.albumArtist;
        case Field::album: return &track.album;
        case Field::genre: return &track.genre;
        case Field::label: return &track.label;
        case Field::isrc: return &track.isrc;
        case Field::remixer: return &track.remixer;
        case Field::composer: return &track.composer;
        case Field::lyricist: return &track.lyricist;
        case Field::comment: return &track.comment;
        case Field::colour: return &track.colour;
        default: return nullptr;
    }
}

template <class Track>
auto countField(Track& track, Field field) -> decltype(&track.year)
{
    switch (field)
    {
        case Field::year: return &track.year;
        case Field::trackNo: return &track.trackNo;
        case Field::discNo: return &track.discNo;
        case Field::playCount: return &track.playCount;
        case Field::rating: return &track.rating;
        default: return nullptr;
    }
}

// The track's own fields of `from` over `into`: everything but tags, audio, source and unknown keys.
void copyFields(const a3t::TrackInfo& from, a3t::TrackInfo& into)
{
    for (const auto& info : trackedit::fields())
        if (auto* text = textField(into, info.field))
            *text = *textField(from, info.field);
        else if (auto* count = countField(into, info.field))
            *count = *countField(from, info.field);
    into.gainDb = from.gainDb;
    into.dateAdded = from.dateAdded;
    into.myTags = from.myTags;
}

bool sameKey(const std::optional<a3t::Key>& a, const std::optional<a3t::Key>& b)
{
    if (a.has_value() != b.has_value())
        return false;
    return !a || (a->camelot == b->camelot && a->musical == b->musical && a->confidence == b->confidence);
}
} // namespace

namespace trackedit
{
const std::vector<FieldInfo>& fields()
{
    static const std::vector<FieldInfo> all{
        {Field::title, "TITLE", Group::main, true},
        {Field::artist, "ARTIST", Group::main, false},
        {Field::albumArtist, "ALBUM ARTIST", Group::main, false},
        {Field::album, "ALBUM", Group::main, true},
        {Field::genre, "GENRE", Group::main, false},
        {Field::label, "LABEL", Group::main, false},
        {Field::year, "YEAR", Group::main, false},
        {Field::isrc, "ISRC", Group::main, false},
        {Field::trackNo, "TRACK", Group::main, false},
        {Field::discNo, "DISC", Group::main, false},
        {Field::remixer, "REMIXER", Group::credits, false},
        {Field::composer, "COMPOSER", Group::credits, false},
        {Field::lyricist, "LYRICIST", Group::credits, false},
        {Field::comment, "COMMENT", Group::credits, false},
        {Field::key, "KEY", Group::dj, false},
        {Field::bpm, "BPM", Group::dj, false},
        {Field::rating, "RATING", Group::dj, false},
        {Field::colour, "COLOUR", Group::dj, false},
        {Field::gainDb, "GAIN dB", Group::dj, false},
        {Field::playCount, "PLAYS", Group::dj, false},
        {Field::dateAdded, "ADDED", Group::dj, false},
        {Field::myTags, "MY TAGS", Group::dj, false},
    };
    return all;
}

const FieldInfo& info(Field field)
{
    for (const auto& each : fields())
        if (each.field == field)
            return each;
    return fields().front();
}

const char* groupName(Group group)
{
    switch (group)
    {
        case Group::credits: return "CREDITS";
        case Group::dj: return "DJ";
        case Group::main: break;
    }
    return "";
}

juce::String stemSourceText(const std::optional<a3t::StemSource>& source)
{
    if (!source)
        return "How the stems were made is not recorded in this file";
    auto text = "Stems made by " + source->method;
    if (source->modelSet && source->modelSet->isNotEmpty())
        text << ", model set " << *source->modelSet;
    if (source->createdAt && a3t::isUtcTimestamp(*source->createdAt))
        text << ", " << source->createdAt->substring(0, 10) << " " << source->createdAt->substring(11, 16) << " UTC";
    return text + " (one record for the file)";
}

std::optional<juce::uint32> colourOf(const juce::String& text)
{
    if (text.length() != 7 || text[0] != '#' || !text.substring(1).containsOnly("0123456789abcdefABCDEF"))
        return std::nullopt;
    return 0xff000000u | (juce::uint32)text.substring(1).getHexValue32();
}

juce::String hexOf(juce::uint32 argb)
{
    return "#" + juce::String::toHexString((int)(argb & 0xffffffu)).paddedLeft('0', 6);
}
} // namespace trackedit

bool TrackEdit::Values::operator==(const Values& other) const
{
    const auto& a = track;
    const auto& b = other.track;
    for (const auto& info : trackedit::fields())
        if (auto* text = textField(a, info.field); text != nullptr && *text != *textField(b, info.field))
            return false;
        else if (auto* count = countField(a, info.field); count != nullptr && *count != *countField(b, info.field))
            return false;
    if (a.gainDb != b.gainDb || a.dateAdded != b.dateAdded || a.myTags != b.myTags || !sameKey(key, other.key))
        return false;
    for (size_t i = 0; i < stems.size(); ++i)
        if (stems[i].label != other.stems[i].label || stems[i].colour != other.stems[i].colour)
            return false;
    return true;
}

TrackEdit::TrackEdit(const a3t::A3tData& data) : gridEdit(data.analysis.grid, data.analysis.bpm)
{
    copyFields(data.track, baseline.track);
    baseline.key = data.analysis.key;
    baseline.stems = data.stems;
    now = baseline;
}

juce::String TrackEdit::text(Field field) const
{
    const auto& track = now.track;
    if (const auto* text = textField(track, field))
        return *text;
    switch (field)
    {
        case Field::playCount:
        case Field::rating: return juce::String(*countField(track, field));
        case Field::year:
        case Field::trackNo:
        case Field::discNo:
        {
            const auto value = *countField(track, field);
            return value > 0 ? juce::String(value) : juce::String();
        }
        case Field::gainDb: return juce::String(track.gainDb, 1);
        case Field::dateAdded: return track.dateAdded;
        case Field::myTags: return track.myTags.joinIntoString(", ");
        case Field::bpm: return gridEdit.bpm() ? juce::String(*gridEdit.bpm(), 2) : juce::String();
        case Field::key:
        {
            if (!now.key)
                return {};
            juce::StringArray parts{now.key->camelot, now.key->musical};
            parts.removeEmptyStrings();
            return parts.joinIntoString(" ");
        }
        default: return {};
    }
}

juce::String TrackEdit::setText(Field field, const juce::String& typed)
{
    const auto value = typed.trim();
    if (auto* text = textField(now.track, field))
    {
        *text = value;
        return {};
    }
    switch (field)
    {
        case Field::year:
        case Field::trackNo:
        case Field::discNo:
        case Field::playCount:
        case Field::rating:
        {
            const auto count = countOf(value);
            if (!count)
                return "A whole number, or empty";
            if (field == Field::rating && *count > maxRating)
                return "A rating from 0 to 5";
            *countField(now.track, field) = *count;
            return {};
        }
        case Field::gainDb:
        {
            const auto gain = value.isEmpty() ? std::optional<double>(0.0) : numberOf(value);
            if (!gain || std::abs(*gain) > maxGainDb)
                return "A gain in dB, such as -6.5";
            now.track.gainDb = *gain;
            return {};
        }
        case Field::dateAdded:
            if (value.isNotEmpty() && !isIsoDate(value))
                return "A date as 2026-12-12 (ISO 8601)";
            now.track.dateAdded = value;
            return {};
        case Field::myTags:
        {
            juce::StringArray tags;
            tags.addTokens(value, ",", {});
            tags.trim();
            tags.removeEmptyStrings();
            now.track.myTags = tags;
            return {};
        }
        case Field::bpm:
        {
            const auto bpm = numberOf(value);
            if (!bpm)
                return "A tempo in BPM, such as 128.00";
            gridEdit.setBpm(*bpm);
            return gridEdit.why();
        }
        case Field::key: return setKey(value);
        default: return {};
    }
}

juce::String TrackEdit::setKey(const juce::String& value)
{
    if (value.isEmpty())
    {
        now.key.reset();
        return {};
    }
    juce::StringArray tokens;
    tokens.addTokens(value, " ", {});
    tokens.removeEmptyStrings();
    juce::String camelot, musical;
    for (const auto& token : tokens)
        if (isCamelot(token) && camelot.isEmpty())
            camelot = token.toUpperCase();
        else if (musical.isEmpty())
            musical = token;
        else
            return "A key as 8A, Am or both";
    auto key = now.key.value_or(a3t::Key{{}, {}, newKeyConfidence, {}});
    key.camelot = camelot;
    key.musical = musical;
    now.key = key;
    return {};
}

juce::String TrackEdit::stemLabel(int stem) const
{
    return stem >= 0 && stem < a3t::numStems ? now.stems[(size_t)stem].label : juce::String();
}

juce::String TrackEdit::stemColour(int stem) const
{
    return stem >= 0 && stem < a3t::numStems ? now.stems[(size_t)stem].colour : juce::String();
}

void TrackEdit::setStemLabel(int stem, const juce::String& label)
{
    if (stem >= 0 && stem < a3t::numStems)
        now.stems[(size_t)stem].label = label.trim();
}

void TrackEdit::setStemColour(int stem, const juce::String& colour)
{
    if (stem >= 0 && stem < a3t::numStems)
        now.stems[(size_t)stem].colour = colour;
}

void TrackEdit::revert()
{
    now = baseline;
    gridEdit.revert();
}

void TrackEdit::markSaved()
{
    baseline = now;
    gridEdit.markSaved();
}

void TrackEdit::takeSavedMyTags(const juce::StringArray& myTags)
{
    baseline.track.myTags = myTags;
    now.track.myTags = myTags;
}

void TrackEdit::applyTo(a3t::A3tData& data) const
{
    copyFields(now.track, data.track);
    if (now.key)
    {
        const auto extra = data.analysis.key ? data.analysis.key->extra : now.key->extra;
        data.analysis.key = now.key;
        data.analysis.key->extra = extra;
    }
    else
        data.analysis.key.reset();
    for (size_t i = 0; i < now.stems.size(); ++i)
    {
        data.stems[i].label = now.stems[i].label;
        data.stems[i].colour = now.stems[i].colour;
    }
    gridEdit.applyTo(data.analysis);
}
