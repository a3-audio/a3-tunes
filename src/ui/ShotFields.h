// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <a3t/Model.h>

#include <optional>

// What one press of an AZIMUTH or ELEVATION key writes (decided 2026-12-18): only the fields it names, each one of the
// shot's existing fields (a3t::Event); the others stay as they were. A height field is set to a value or to unset
// (std::optional<double>{}), so it is an optional of an optional: none at the outside means "not touched"; so is the
// height's rate (unset: one wave across the shot). Pure.
struct ShotFields
{
    std::optional<a3t::Shape> shape;
    std::optional<bool> reversed;
    std::optional<a3t::NoteValue> speed;
    std::optional<std::optional<double>> elevBase, elevDepth;
    std::optional<std::optional<a3t::NoteValue>> elevRate;
    std::optional<bool> elevInvert;
};

// Writes `fields` into anything with the shot's field names: an a3t::Event, the next new shot's ShotDefaults, what the
// tiles show.
template <typename Target>
void applyFields(const ShotFields& fields, Target& target)
{
    if (fields.shape)
        target.shape = *fields.shape;
    if (fields.reversed)
        target.reversed = *fields.reversed;
    if (fields.speed)
        target.speed = *fields.speed;
    if (fields.elevBase)
        target.elevBase = *fields.elevBase;
    if (fields.elevDepth)
        target.elevDepth = *fields.elevDepth;
    if (fields.elevRate)
        target.elevRate = *fields.elevRate;
    if (fields.elevInvert)
        target.elevInvert = *fields.elevInvert;
}
