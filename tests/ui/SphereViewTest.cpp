// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/Palette.h"
#include "ui/SphereView.h"
#include "UiTestImages.h"

#include <gtest/gtest.h>

namespace
{
juce::Image paint(SphereView& view)
{
    view.setBounds(0, 0, 400, 440);
    return view.createComponentSnapshot(view.getLocalBounds(), false, 1.0f);
}

bool near(juce::Colour a, juce::Colour b, int tolerance = 12)
{
    return std::abs(a.getRed() - b.getRed()) + std::abs(a.getGreen() - b.getGreen())
               + std::abs(a.getBlue() - b.getBlue())
           < tolerance;
}

juce::Colour pixelAt(const juce::Image& image, juce::Point<float> p)
{
    return image.getPixelAt(juce::roundToInt(p.x), juce::roundToInt(p.y));
}

int pixelsNear(const juce::Image& image, juce::Rectangle<int> area, juce::Colour colour)
{
    int count = 0;
    area = area.getIntersection(image.getBounds());
    for (int y = area.getY(); y < area.getBottom(); ++y)
        for (int x = area.getX(); x < area.getRight(); ++x)
            count += near(image.getPixelAt(x, y), colour, 30) ? 1 : 0;
    return count;
}

a3t::StemPose pose(double azimuth, double elevation, double width = 60.0)
{
    return {azimuth, elevation, width};
}

const std::vector<a3t::StemPose> fourApart{pose(0.0, 0.0), pose(90.0, 0.0), pose(-90.0, 30.0), pose(180.0, 60.0)};
} // namespace

TEST(SphereView, PaintsFourStemsAtTheirPoses)
{
    SphereView view;
    view.setPoses(fourApart);
    const auto image = paint(view);
    for (int s = 0; s < 4; ++s)
    {
        const auto& p = fourApart[(size_t)s];
        const auto at = view.pointOf(p.azimuth, p.elevation);
        EXPECT_TRUE(view.sphereArea().contains(at)) << "stem " << s;
        EXPECT_TRUE(near(pixelAt(image, at), palette::stem(s))) << "stem " << s << " at " << at.toString();
    }
    // Front is up, left is left, as StemDeck's sphere (StemViewer) shows it.
    const auto centre = view.sphereArea().getCentre();
    EXPECT_LT(view.pointOf(0.0, 0.0).y, centre.y);
    EXPECT_LT(view.pointOf(90.0, 0.0).x, centre.x);
    EXPECT_NEAR(view.pointOf(0.0, 90.0).getDistanceFrom(centre), 0.0f, 1.0f) << "straight up is the middle";
}

TEST(SphereView, SelectedStemHighlighted)
{
    SphereView view;
    view.setPoses(fourApart);
    view.setSelectedStem(1);
    const auto image = paint(view);
    const auto around = [&view](int s) {
        const auto& p = fourApart[(size_t)s];
        return juce::Rectangle<float>(60.0f, 60.0f).withCentre(view.pointOf(p.azimuth, p.elevation)).toNearestInt();
    };
    EXPECT_GT(pixelsNear(image, around(1), palette::selected), 20);
    EXPECT_EQ(pixelsNear(image, around(2), palette::selected), 0);
    EXPECT_EQ(pixelsNear(image, around(3), palette::selected), 0);
}

TEST(SphereView, SideViewUsesElevation)
{
    SphereView view;
    view.setPoses({pose(0.0, 0.0), pose(0.0, 60.0), pose(180.0, -30.0)});
    view.setView(SphereView::View::side);
    EXPECT_EQ(view.view(), SphereView::View::side);
    const auto image = paint(view);

    const auto level = view.pointOf(0.0, 0.0), up = view.pointOf(0.0, 60.0), behindBelow = view.pointOf(180.0, -30.0);
    EXPECT_LT(up.y, level.y) << "higher is higher";
    EXPECT_GT(behindBelow.y, level.y);
    EXPECT_GT(level.x, behindBelow.x) << "front to the right, behind to the left";
    EXPECT_TRUE(near(pixelAt(image, level), palette::stem(0)));
    EXPECT_TRUE(near(pixelAt(image, up), palette::stem(1)));
}

TEST(SphereView, TiltViewShowsBothDirectionAndHeight)
{
    SphereView view;
    // Not fourApart: from behind and above, (180, 60) lands where (0, 0) does.
    view.setPoses({pose(0.0, 0.0), pose(90.0, 0.0), pose(-90.0, 0.0), pose(0.0, 60.0)});
    view.setView(SphereView::View::tilt);
    const auto image = paint(view);
    EXPECT_LT(view.pointOf(0.0, 60.0).y, view.pointOf(0.0, 0.0).y);
    EXPECT_LT(view.pointOf(90.0, 0.0).x, view.pointOf(-90.0, 0.0).x);
    EXPECT_TRUE(near(pixelAt(image, view.pointOf(0.0, 0.0)), palette::stem(0)));
}

TEST(SphereView, TheTabsSwitchTheView)
{
    SphereView view;
    view.pressView(SphereView::View::tilt);
    EXPECT_EQ(view.view(), SphereView::View::tilt);
    view.pressView(SphereView::View::top);
    EXPECT_EQ(view.view(), SphereView::View::top);
}

TEST(SphereView, PosesComeFromTheEventsAtTheBeat)
{
    a3t::Event pos;
    pos.type = a3t::EventType::setpos;
    pos.stem = 2;
    pos.beat = 4.0;
    pos.azimuth = 45.0;
    pos.elevation = 20.0;
    pos.path = {{4.0, 85.0, 20.0}};
    const std::vector<a3t::Event> events{pos};

    const auto before = stemPosesAt(events, 4, 2.0);
    ASSERT_EQ(before.size(), 4u);
    EXPECT_EQ(before[2].azimuth, 0.0) << "the stem's default before its first event";
    const auto halfway = stemPosesAt(events, 4, 6.0);
    EXPECT_DOUBLE_EQ(halfway[2].azimuth, 65.0) << "moved along its path";
    EXPECT_DOUBLE_EQ(halfway[2].elevation, 20.0);
    EXPECT_EQ(stemPosesAt(events, 2, 6.0).size(), 2u) << "one pose per stem the file has";
}

TEST(SphereView, ATrailIsDrawnForThePath)
{
    SphereView view;
    view.setPoses(fourApart);
    const auto bare = paint(view);
    view.setTrail({{30.0, 10.0}, {60.0, 10.0}, {90.0, 40.0}});
    const auto withTrail = paint(view);
    const auto area = juce::Rectangle<float>(view.pointOf(30.0, 10.0), view.pointOf(90.0, 40.0)).expanded(4.0f);
    int changed = 0;
    const auto box = area.toNearestInt().getIntersection(bare.getBounds());
    for (int y = box.getY(); y < box.getBottom(); ++y)
        for (int x = box.getX(); x < box.getRight(); ++x)
            changed += near(withTrail.getPixelAt(x, y), bare.getPixelAt(x, y)) ? 0 : 1;
    EXPECT_GT(changed, 30);
}
