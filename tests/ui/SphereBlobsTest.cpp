// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/EditorStyleFromPalette.h"
#include "ui/Palette.h"
#include "ui/SphereBlobs.h"
#include "UiTestImages.h"

#include <SphereView.h>

#include <gtest/gtest.h>

namespace
{
struct Stage : ::testing::Test
{
    EditorStyle style = editorStyleFromPalette();
    SphereView sphere{style};
    SphereBlobs blobs{sphere};
    juce::Component parent;

    Stage()
    {
        sphere.setTabsShown(false);
        parent.setSize(400, 400);
        parent.addAndMakeVisible(sphere);
        parent.addAndMakeVisible(blobs);
        sphere.setBounds(parent.getLocalBounds());
        blobs.setBounds(parent.getLocalBounds());
    }

    juce::Image picture() { return parent.createComponentSnapshot(parent.getLocalBounds(), false, 1.0f); }

    static int near(const juce::Image& image, juce::Rectangle<int> area, juce::Colour colour)
    {
        const juce::Image::BitmapData pixels(image, juce::Image::BitmapData::readOnly);
        area = area.getIntersection(image.getBounds());
        int count = 0;
        for (int y = area.getY(); y < area.getBottom(); ++y)
            for (int x = area.getX(); x < area.getRight(); ++x)
            {
                const auto c = pixels.getPixelColour(x, y);
                if (std::abs(c.getRed() - colour.getRed()) + std::abs(c.getGreen() - colour.getGreen())
                        + std::abs(c.getBlue() - colour.getBlue()) < 40)
                    ++count;
            }
        return count;
    }

    // A box round the ring's right edge of blob `i`.
    juce::Rectangle<int> ringEdge(int i) const
    {
        const auto at = blobs.blobPoint(i);
        return juce::Rectangle<int>(5, 5).withCentre({(int)(at.x + blobs.ringRadius()), (int)at.y});
    }

    static dualview::Blob blob(int deck, int stem, float azimuth, float elevation, float width = 60.0f)
    {
        return {deck, stem, {azimuth, elevation, width}};
    }
};
} // namespace

TEST_F(Stage, ABlobSitsWhereTheSphereDrawsItsDirection)
{
    blobs.setBlobs({blob(0, 0, 0.0f, 0.0f), blob(1, 2, 90.0f, 30.0f)});
    ASSERT_EQ(blobs.blobCount(), 2);
    const auto expected = sphere.pointOf(90.0, 30.0);
    EXPECT_NEAR(blobs.blobPoint(1).x, expected.x, 0.5f);
    EXPECT_NEAR(blobs.blobPoint(1).y, expected.y, 0.5f);
}

TEST_F(Stage, EachDeckHasItsOwnColourOnTheRing)
{
    EXPECT_NE(SphereBlobs::deckColour(0), SphereBlobs::deckColour(1));
    // Two blobs on the same stem number, one per deck, far apart so the rings do not meet.
    blobs.setBlobs({blob(0, 1, -90.0f, 0.0f), blob(1, 1, 90.0f, 0.0f)});
    const auto image = picture();
    EXPECT_GT(near(image, ringEdge(0), SphereBlobs::deckColour(0)), 0) << "deck A's ring";
    EXPECT_EQ(near(image, ringEdge(0), SphereBlobs::deckColour(1)), 0);
    EXPECT_GT(near(image, ringEdge(1), SphereBlobs::deckColour(1)), 0) << "deck B's ring";
    EXPECT_EQ(near(image, ringEdge(1), SphereBlobs::deckColour(0)), 0);
}

// The overlay draws the dots too: the sphere's own would take its colour from its index, which is
// not a stem number once two decks' stems share its list.
TEST_F(Stage, TheBlobIsDrawnInItsStemColour)
{
    blobs.setBlobs({blob(0, 2, -90.0f, 0.0f)});
    const auto at = blobs.blobPoint(0);
    const auto image = picture();
    EXPECT_GT(near(image, juce::Rectangle<int>(3, 3).withCentre({(int)at.x, (int)at.y}), palette::stem(2)), 0);
}

TEST_F(Stage, ThePairShowsTheWidthAsALineThroughTheBlob)
{
    blobs.setBlobs({blob(0, 0, 0.0f, 0.0f, 120.0f)});
    const auto wide = near(picture(), parent.getLocalBounds(), palette::stem(0));
    blobs.setBlobs({blob(0, 0, 0.0f, 0.0f, 0.0f)});
    const auto narrow = near(picture(), parent.getLocalBounds(), palette::stem(0));
    EXPECT_GT(wide, narrow) << "a wide pair draws its two ends and the line between them";
}

// Deck B's blobs: deck A's ring is the selection's orange since 2026-12-09, so on one shared sphere an A
// blob's ring and the selection ring are alike. PLAY has a sphere a deck now, where blobs carry no ring
// (OnADecksOwnSphereOnlyTheSelectedBlobIsRinged).
TEST_F(Stage, TheSelectedStemIsRingedInTheSelectionColour)
{
    blobs.setBlobs({blob(1, 0, -90.0f, 0.0f), blob(1, 1, 90.0f, 0.0f)});
    blobs.setSelected(1, 1);
    EXPECT_EQ(blobs.selectedBlob(), 1);
    const auto image = picture();
    const auto at = blobs.blobPoint(1);
    const auto around = juce::Rectangle<int>((int)(blobs.ringRadius() * 3.0f), (int)(blobs.ringRadius() * 3.0f))
                            .withCentre({(int)at.x, (int)at.y});
    EXPECT_GT(near(image, around, palette::selected), 0);
    const auto other = blobs.blobPoint(0);
    const auto aroundOther = juce::Rectangle<int>((int)(blobs.ringRadius() * 3.0f), (int)(blobs.ringRadius() * 3.0f))
                                 .withCentre({(int)other.x, (int)other.y});
    EXPECT_EQ(near(image, aroundOther, palette::selected), 0);
    blobs.setSelected(1, 3);
    EXPECT_EQ(blobs.selectedBlob(), -1) << "a stem that has no blob";
}

TEST_F(Stage, TheLegendNamesTheDecksInTheirColours)
{
    blobs.setBlobs({});
    const auto image = picture();
    EXPECT_GT(near(image, blobs.legendArea(0), SphereBlobs::deckColour(0)), 0);
    EXPECT_GT(near(image, blobs.legendArea(1), SphereBlobs::deckColour(1)), 0);
    EXPECT_FALSE(blobs.legendArea(0).intersects(blobs.legendArea(1)));
}

TEST_F(Stage, ItNeverTakesAClick)
{
    EXPECT_FALSE(blobs.hitTest(200, 200)) << "the sphere under it keeps the mouse";
}

// A deck's own sphere (one per deck in the dual view): its rim in the deck's colour, its own letter
// only in the legend.
TEST(SphereBlobs, ADecksOwnSphereWearsItsColourAndLetter)
{
    EditorStyle style = editorStyleFromPalette();
    SphereView sphere{style};
    SphereBlobs blobs{sphere, 1};
    juce::Component parent;
    sphere.setTabsShown(false);
    parent.setSize(400, 400);
    parent.addAndMakeVisible(sphere);
    parent.addAndMakeVisible(blobs);
    sphere.setBounds(parent.getLocalBounds());
    blobs.setBounds(parent.getLocalBounds());
    EXPECT_EQ(blobs.deck(), 1);
    EXPECT_TRUE(blobs.legendArea(0).isEmpty()) << "no A on B's sphere";
    EXPECT_FALSE(blobs.legendArea(1).isEmpty());
    const auto image = parent.createComponentSnapshot(parent.getLocalBounds(), false, 1.0f);
    const auto area = sphere.sphereArea();
    const auto rim = juce::Rectangle<int>(7, 7).withCentre({(int)area.getRight() - 1, (int)area.getCentreY()});
    EXPECT_GT(Stage::near(image, rim, SphereBlobs::deckColour(1)), 0) << "B's colour round the sphere";
    EXPECT_EQ(Stage::near(image, rim, SphereBlobs::deckColour(0)), 0);
}

// The dome draws its stems itself (their arcs, the ring round the selected one), and the frame and the letter name
// the deck: the overlay adds the letter and nothing else.
TEST(SphereBlobs, OnTheDomeOnlyTheLetterIsLaidOver)
{
    const auto style = domeStyleFromPalette();
    SphereView sphere{style};
    SphereBlobs blobs{sphere, 1};
    sphere.setTabsShown(false);
    sphere.setBounds(0, 0, 400, 400);
    blobs.setBounds(0, 0, 400, 400);
    blobs.setBlobs({{1, 2, {-90.0f, 50.0f, 60.0f}}, {1, 1, {90.0f, 0.0f, 60.0f}}});
    blobs.setSelected(1, 1);
    EXPECT_EQ(blobs.blobCount(), 2) << "it still knows them";
    EXPECT_EQ(blobs.selectedBlob(), 1);
    const auto image = blobs.createComponentSnapshot(blobs.getLocalBounds(), false, 1.0f);
    const juce::Image::BitmapData pixels(image, juce::Image::BitmapData::readOnly);
    int inside = 0, outside = 0;
    for (int y = 0; y < image.getHeight(); ++y)
        for (int x = 0; x < image.getWidth(); ++x)
            if (pixels.getPixelColour(x, y).getAlpha() > 0)
                (blobs.legendArea(1).contains(x, y) ? inside : outside) += 1;
    EXPECT_GT(inside, 20) << "the letter B";
    EXPECT_EQ(outside, 0) << "no rim, no dots, no ring";
}

// On a deck's own sphere the rim says whose blobs they are: the blobs carry no deck ring, so the
// selection's orange ring is the only one (deck A is orange too).
TEST(SphereBlobs, OnADecksOwnSphereOnlyTheSelectedBlobIsRinged)
{
    EditorStyle style = editorStyleFromPalette();
    SphereView sphere{style};
    SphereBlobs blobs{sphere, 0};
    juce::Component parent;
    sphere.setTabsShown(false);
    parent.setSize(400, 400);
    parent.addAndMakeVisible(sphere);
    parent.addAndMakeVisible(blobs);
    sphere.setBounds(parent.getLocalBounds());
    blobs.setBounds(parent.getLocalBounds());
    blobs.setBlobs({{0, 2, {-90.0f, 50.0f, 0.0f}}, {0, 1, {90.0f, 50.0f, 0.0f}}}); // inside, away from the orange rim
    blobs.setSelected(0, 1);
    const auto image = parent.createComponentSnapshot(parent.getLocalBounds(), false, 1.0f);
    const auto side = (int)(blobs.ringRadius() * 3.0f);
    const auto at = blobs.blobPoint(1), other = blobs.blobPoint(0);
    EXPECT_GT(Stage::near(image, juce::Rectangle<int>(side, side).withCentre({(int)at.x, (int)at.y}), palette::selected), 0);
    EXPECT_EQ(Stage::near(image, juce::Rectangle<int>(side, side).withCentre({(int)other.x, (int)other.y}), palette::selected), 0)
        << "no orange ring round a blob that is not selected";
}
