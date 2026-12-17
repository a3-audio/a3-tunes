// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The STEM page's model (mockup tunes-pages-stem-grid-cue, approved 2026-12-12): what of a track's a3t.json a
// DJ edits by hand. Every field of `track` (format spec 5.1) but its source and audio (they describe the file),
// the analysis' key, the tempo (the grid's: one value with the GRID page, through the BeatGridEdit inside), and each
// stem's label and colour. `track.tags`, the original's tags, are never written. Text in, text out: a typed
// value is taken or refused with the reason, and a refused one leaves the field as it was. Pure (a3t's model
// and juce_core only), so the CLI's runner tests it.
#pragma once

#include "BeatGridEdit.h"

#include <a3t/Model.h>

#include <array>
#include <optional>
#include <vector>

namespace trackedit
{
enum class Field
{
    title,
    artist,
    albumArtist,
    album,
    genre,
    label,
    year,
    isrc,
    trackNo,
    discNo,
    remixer,
    composer,
    lyricist,
    comment,
    key,
    bpm,
    rating,
    colour,
    gainDb,
    playCount,
    dateAdded,
    myTags
};
constexpr int fieldCount = 22;

// The mockup's blocks: the main one, CREDITS, DJ.
enum class Group
{
    main,
    credits,
    dj
};

struct FieldInfo
{
    Field field;
    const char* name; // the page's caption
    Group group;
    bool wide;        // takes both columns of the grid
};

// In the page's order.
const std::vector<FieldInfo>& fields();
const FieldInfo& info(Field);
const char* groupName(Group);

// The status line's word on stemSource (format v1.2): one record for the file, not one a stem.
juce::String stemSourceText(const std::optional<a3t::StemSource>&);

// A stem's colour as the format stores it ("#rrggbb") as opaque ARGB; none for anything else.
std::optional<juce::uint32> colourOf(const juce::String&);
juce::String hexOf(juce::uint32 argb);
} // namespace trackedit

class TrackEdit
{
public:
    TrackEdit() = default;
    explicit TrackEdit(const a3t::A3tData&);

    juce::String text(trackedit::Field) const;
    // Empty: taken (trimmed); else why not, and the field keeps its value.
    juce::String setText(trackedit::Field, const juce::String&);

    juce::String stemLabel(int stem) const;
    juce::String stemColour(int stem) const;
    void setStemLabel(int stem, const juce::String&);
    void setStemColour(int stem, const juce::String&);

    BeatGridEdit& grid() { return gridEdit; }
    const BeatGridEdit& grid() const { return gridEdit; }

    bool fieldsDirty() const { return !(now == baseline); }
    bool dirty() const { return fieldsDirty() || gridEdit.dirty(); }
    // Back to the values as loaded or last saved (the grid too).
    void revert();
    void markSaved();
    // The TAGS page wrote `myTags` into the file: they are the saved and the shown value; other edits stay as they are.
    void takeSavedMyTags(const juce::StringArray&);
    // MY TAGS as edited now (saved or not): where the TAGS page starts from, so a tap keeps what STEM typed.
    juce::StringArray myTags() const { return now.track.myTags; }

    // The edited values into `data`: track's fields (not its tags, source or audio), the analysis' key, tempo
    // and grid, the stems' labels and colours. Everything else stays as `data` has it.
    void applyTo(a3t::A3tData&) const;

private:
    struct Values
    {
        a3t::TrackInfo track; // tags, audio and source unused
        std::optional<a3t::Key> key;
        std::array<a3t::StemLabel, a3t::numStems> stems;
        bool operator==(const Values&) const;
    };

    juce::String setKey(const juce::String&);

    Values baseline, now;
    BeatGridEdit gridEdit;
};
