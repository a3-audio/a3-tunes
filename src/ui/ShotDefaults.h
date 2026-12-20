// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <StemEvents.h>
#include <a3t/Model.h>

#include <optional>

// The settings the next new shot gets on the EDIT page (decided 2026-12-12): the settings box shows and edits them
// while no shot is selected ("(NEW)"); ADD SHOT puts them into the shot it adds. They start as the deck's shot
// (ORBIT, 4 bars, a lap a bar, forward); EDIT's tiles set them. The seed is not one of them:
// each new shot draws its own.
struct ShotDefaults
{
    a3t::Shape shape = a3t::Shape::orbit;
    double bars = 4.0;
    a3t::NoteValue speed = a3t::defaultRate(a3t::Shape::orbit);
    bool reversed = false;
    // The height modulation (unset: the shape's own; see a3t::Event).
    std::optional<double> elevBase, elevDepth;
    std::optional<a3t::NoteValue> elevRate; // unset: one wave across the shot
    bool elevInvert = false;

    // `shot` with these settings; its type, beat, stem and seed as they were.
    a3t::Event appliedTo(a3t::Event shot) const;
};
