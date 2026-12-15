// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <StemEvents.h>
#include <a3t/Model.h>

#include <optional>

// The settings the next new shot gets on the EDIT page (decided 2026-12-12): the settings box shows and edits them
// while no shot is selected ("(NEW)"); ADD SHOT puts them into the shot it adds. They start as the deck's shot
// (ORBIT, 4 bars, x1, forward) and step as the deck's keys do (stemevents::afterKey). The seed is not one of them:
// each new shot draws its own.
struct ShotDefaults
{
    a3t::Shape shape = a3t::Shape::orbit;
    double bars = 4.0;
    double speed = 1.0;
    bool reversed = false;
    // The height modulation (unset: the shape's own; see a3t::Event).
    std::optional<double> elevBase, elevDepth;
    double elevRate = 1.0;
    bool elevInvert = false;

    // A length, tempo or direction key, as on the deck.
    void press(stemevents::ShotKey);
    // `shot` with these settings; its type, beat, stem and seed as they were.
    a3t::Event appliedTo(a3t::Event shot) const;
};
