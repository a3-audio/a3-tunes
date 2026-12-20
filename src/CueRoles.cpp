// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "CueRoles.h"

namespace cueroles
{
namespace
{
struct Entry
{
    Role role;
    juce::uint32 colour;
    const char* name;
};

// The palette (CueRoles.h says why each colour): the one place a cue colour is defined.
constexpr Entry entries[] = {
    {Role::manual, 0xff28e214, ""},          // the CDJ's cue point green, as PHRASE
    {Role::intro, 0xffffffff, "INTRO"},      // white
    {Role::phrase, 0xff28e214, "PHRASE"},    // green
    {Role::build, 0xffffe600, "BUILD"},      // yellow
    {Role::drop, 0xffff2d2d, "DROP"},        // red
    {Role::breakdown, 0xff3a6cff, "BREAK"},  // blue
    {Role::outro, 0xffc04cff, "OUTRO"},      // violet
};

const Entry& entryOf(Role role)
{
    for (const auto& entry : entries)
        if (entry.role == role)
            return entry;
    return entries[0];
}

// The words a DJ uses beside ANALYZE's own, folded: upper case, no space, '-' or '_'.
struct Word
{
    const char* word;
    Role role;
};
constexpr Word otherWords[] = {{"PEAK", Role::drop}, {"BREAKDOWN", Role::breakdown}, {"BUILDUP", Role::build}};

juce::String folded(const juce::String& name)
{
    return name.toUpperCase().removeCharacters(" -_\t");
}
} // namespace

Role roleOfName(const juce::String& name)
{
    const auto word = folded(name);
    if (word.isEmpty())
        return Role::manual;
    for (const auto& entry : entries)
        if (entry.role != Role::manual && word == entry.name)
            return entry.role;
    for (const auto& other : otherWords)
        if (word == other.word)
            return other.role;
    return Role::manual;
}

juce::uint32 colourOf(Role role)
{
    return entryOf(role).colour;
}

juce::String colourText(Role role)
{
    return "#" + juce::String::toHexString((int)(colourOf(role) & 0xffffff)).paddedLeft('0', 6);
}

const char* nameOf(Role role)
{
    return entryOf(role).name;
}
} // namespace cueroles
