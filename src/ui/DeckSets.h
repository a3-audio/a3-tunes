// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "LoadedTrack.h"
#include "StripModel.h"

#include <StemSet.h>

// The set a deck (a3-deck's DeckHost) plays for an open track in a mode. Stems of an .a3mkv: its
// audio tracks 1..N-1 on the deck's slots, as StemDeck's library lists the file. The Original of an
// .a3mkv, and every mode of a damaged one (only its original plays): audio track 0 on slot 0
// (StemSet::a3mkvOriginal). A plain WAV, AIFF or FLAC (original only): the file on slot 0, played
// as StemDeck plays a single stereo file. Pure: no file is opened.
StemSet stemSetFor(const LoadedTrack&, StripMode);

// The mode a deck can play the track in: the original without stems, the stems without an original
// (an .a3mkv built from stems alone: its track 0 is silent), else the mode asked for.
StripMode playableMode(const LoadedTrack&, StripMode requested);
