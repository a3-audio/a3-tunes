// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "LoadedTrack.h"

#include <vector>

// What a save needs to know of the file the events were read from.
struct SaveBase
{
    juce::File file;
    FileStamp stamp;            // as read; the file must still be that
    juce::String uuid;
    bool sidecarApplied = false; // the shown events include the rig's sidecar
};

SaveBase saveBaseOf(const LoadedTrack&);

struct SaveResult
{
    juce::String error; // empty: saved
    FileStamp stamp;    // the written file's, for the next save

    bool ok() const { return error.isEmpty(); }
};

// Writes `events` into the file in place of its events, by the route `a3t merge` takes
// (a3t::rewriteMetadata): a3t.json is read again from the file itself (without a sidecar), only its
// events change and its revision goes up by one; the audio and the other attachments are copied
// packet for packet into a temporary beside the file, which is verified and renamed over it. On any
// failure the file is untouched and no temporary is left. Refused, before anything is written,
// when the file changed since it was read (another program saved it), a rig sidecar was shown with
// the events (merge it first), the file is no longer the one read (uuid), it holds more than the
// reader keeps (a save would drop the rest), or the events break the format's rules. The result is
// read back and compared.
SaveResult saveEvents(const SaveBase&, std::vector<a3t::Event> events);
