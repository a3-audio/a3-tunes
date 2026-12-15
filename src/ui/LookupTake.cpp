// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "LookupTake.h"

#include <cmath>

namespace lookuptake
{
namespace
{
using trackedit::Field;

std::optional<Field> fieldNamed(const std::string& name)
{
    if (name == "genre") return Field::genre;
    if (name == "label") return Field::label;
    if (name == "album") return Field::album;
    if (name == "year") return Field::year;
    if (name == "isrc") return Field::isrc;
    return std::nullopt;
}

enrichment::CurrentFields currentOf(const TrackEdit& edit)
{
    enrichment::CurrentFields have;
    have.genre = edit.text(Field::genre).toStdString();
    have.label = edit.text(Field::label).toStdString();
    have.album = edit.text(Field::album).toStdString();
    have.albumArtist = edit.text(Field::albumArtist).toStdString();
    have.isrc = edit.text(Field::isrc).toStdString();
    have.year = edit.text(Field::year).getIntValue();
    return have;
}
} // namespace

enrichment::TrackIdentity identityOf(const TrackEdit& edit)
{
    enrichment::TrackIdentity id;
    id.artist = edit.text(Field::artist).toStdString();
    id.title = edit.text(Field::title).toStdString();
    id.album = edit.text(Field::album).toStdString();
    id.label = edit.text(Field::label).toStdString();
    id.isrc = edit.text(Field::isrc).toStdString();
    id.year = edit.text(Field::year).getIntValue();
    return id;
}

std::vector<enrichment::Change> offered(const TrackEdit& edit, const enrichment::Fields& found)
{
    return enrichment::offeredChanges(currentOf(edit), found);
}

Taken take(TrackEdit& edit, const enrichment::Fields& found)
{
    Taken taken;
    for (const auto& change : offered(edit, found))
    {
        const auto field = fieldNamed(change.field);
        if (!field)
            continue;
        const auto reason = edit.setText(*field, juce::String(change.value));
        if (reason.isEmpty())
            taken.fields.push_back(change.field);
        else
            taken.refused.push_back(change.field + ": " + reason.toStdString());
    }
    return taken;
}

std::string labelOf(const enrichment::Candidate& candidate)
{
    std::string label = candidate.source + " " + std::to_string((int)std::lround(candidate.score * 100.0)) + "%  " + candidate.summary;
    std::string words;
    for (const auto* list : {&candidate.fields.genres, &candidate.fields.styles})
        for (const auto& word : *list)
            words += (words.empty() ? "" : ", ") + word;
    return words.empty() ? label : label + "  " + words;
}

std::string statusOf(const Taken& taken, const std::string& source)
{
    std::string text;
    if (taken.fields.empty())
        text = "Nothing new to take from " + source;
    else
    {
        std::string names;
        for (const auto& name : taken.fields)
            names += (names.empty() ? "" : ", ") + name;
        text = "Took " + names + " from " + source + ". SAVE keeps them";
    }
    for (const auto& refusal : taken.refused)
        text += "; " + refusal;
    return text;
}
} // namespace lookuptake
