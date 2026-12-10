// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// A3 Tunes' three outputs, all playing at once, each a JACK client of its own (ZoneClients.h): MAIN and
// BOOTH (a speaker layout each, decoded as A3 Core decodes its zones) and the phones (binaural, a pair).
enum class OutputZone
{
    main,
    booth,
    phones
};

// Where each zone lies in what the engine renders (DeckEngine::getNextAudioBlock): fixed places, so a
// layout with more or fewer outputs never moves another zone. A zone has at most 31 outputs, the
// engine's limit (a3::parseLayout); the phones two.
namespace zonelayout
{
constexpr int zoneWidth = 31;
constexpr int phonesWidth = 2;
constexpr int channels = 2 * zoneWidth + phonesWidth;

constexpr int first(OutputZone zone)
{
    return zone == OutputZone::main ? 0 : zone == OutputZone::booth ? zoneWidth : 2 * zoneWidth;
}
constexpr int width(OutputZone zone)
{
    return zone == OutputZone::phones ? phonesWidth : zoneWidth;
}
} // namespace zonelayout
