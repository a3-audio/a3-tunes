// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// What a metadata lookup does to the STEM page's edit (TrackEdit): the identity it asks with, and taking an answer
// into the fields that are still empty. Never a replacement; the values stay unsaved until SAVE and REVERT undoes
// them. Pure, so the CLI's runner tests it.
#pragma once

#include "Enrichment.h"
#include "TrackEdit.h"

#include <string>
#include <vector>

namespace lookuptake
{
// Artist, title, album, label, ISRC and year as the page shows them.
enrichment::TrackIdentity identityOf(const TrackEdit&);

// What taking `found` would write: the empty fields only.
std::vector<enrichment::Change> offered(const TrackEdit&, const enrichment::Fields& found);

struct Taken
{
    std::vector<std::string> fields; // the names that were filled, in the order of offered()
    std::vector<std::string> refused; // "field: reason" when the edit would not take a value
};
Taken take(TrackEdit&, const enrichment::Fields& found);

// One line for the candidate menu: "Discogs 90%  Artist - Album (2019)  Electronic, Techno".
std::string labelOf(const enrichment::Candidate&);
// The status line after a take.
std::string statusOf(const Taken&, const std::string& source);
} // namespace lookuptake
