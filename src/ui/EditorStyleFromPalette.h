// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The editor widgets (a3-analysis' EventPanel, a3-library's SphereView) take their colours from an
// EditorStyle; a3tunes-gui fills it from its own palette, so they look as the rest of the window.
#pragma once

#include "Palette.h"

#include <EditorStyle.h>

inline EditorStyle editorStyleFromPalette()
{
    EditorStyle style;
    style.background = palette::background;
    style.panel = palette::panel;
    style.outline = palette::outline;
    style.text = palette::text;
    style.textDim = palette::textDim;
    style.selected = palette::selected;
    style.rec = palette::rec;
    style.recIdle = palette::recIdle;
    style.recIdleText = palette::recIdleText;
    for (int stem = 0; stem < (int)style.stems.size(); ++stem)
        style.stems[(size_t)stem] = palette::stem(stem);
    style.well = palette::well;
    style.scale = 1.0f;
    return style;
}

// LIVE's spheres are watched, not edited: the dome, its selected stem ringed in light (orange is CUE and deck A there).
inline EditorStyle domeStyleFromPalette()
{
    auto style = editorStyleFromPalette();
    style.sphereLook = SphereLook::dome;
    style.selected = palette::text;
    return style;
}
