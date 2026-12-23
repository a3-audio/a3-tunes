// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/EditorStyleFromPalette.h"

#include <gtest/gtest.h>

// The editor widgets came from a3-analysis and a3-library: they must look as Tunes' palette says.
TEST(EditorStyleFromPalette, EveryColourIsThePalettes)
{
    const auto style = editorStyleFromPalette();
    EXPECT_EQ(style.background, palette::background);
    EXPECT_EQ(style.panel, palette::panel);
    EXPECT_EQ(style.outline, palette::outline);
    EXPECT_EQ(style.text, palette::text);
    EXPECT_EQ(style.textDim, palette::textDim);
    EXPECT_EQ(style.selected, palette::selected);
    EXPECT_EQ(style.rec, palette::rec);
    EXPECT_EQ(style.recIdle, palette::recIdle);
    EXPECT_EQ(style.recIdleText, palette::recIdleText);
    for (int stem = 0; stem < 8; ++stem)
        EXPECT_EQ(style.stem(stem), palette::stem(stem)) << "stem " << stem;
    EXPECT_EQ(style.scale, 1.0f);
    EXPECT_EQ(style.well, palette::well);
    EXPECT_EQ(style.sphereLook, SphereLook::flat) << "the EDIT page edits on the flat disc";
}

TEST(EditorStyleFromPalette, TheDomeIsThePalettesWithALightSelection)
{
    const auto style = domeStyleFromPalette();
    EXPECT_EQ(style.sphereLook, SphereLook::dome);
    EXPECT_EQ(style.selected, palette::text);
    EXPECT_NE(style.selected, palette::deckA) << "a ring in A's orange would name a deck";
    EXPECT_EQ(style.well, palette::well);
    for (int stem = 0; stem < 4; ++stem)
        EXPECT_EQ(style.stem(stem), palette::stem(stem)) << "stem " << stem;
}
