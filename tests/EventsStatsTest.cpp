// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "EventsStats.h"
#include "ui/TinyA3mkv.h"

#include <a3t/Reader.h>
#include <a3t/Sidecar.h>

#include <gtest/gtest.h>

#include <sstream>

namespace
{
a3t::Event shotOf(int stem, double beat, a3t::Shape shape, a3t::Origin origin, bool good)
{
    auto e = tiny::shot(stem, beat);
    e.shape = shape;
    e.origin = origin;
    e.good = good;
    return e;
}

const eventsstats::Row* find(const std::vector<eventsstats::Row>& rows, const std::string& kind)
{
    for (const auto& row : rows)
        if (row.kind == kind)
            return &row;
    return nullptr;
}
} // namespace

TEST(EventsStats, CountsShotsByOriginShapeAndStemWithTheirThumbsUps)
{
    const auto rows = eventsstats::count({shotOf(1, 4.0, a3t::Shape::orbit, a3t::Origin::prepared, true),
                                          shotOf(1, 12.0, a3t::Shape::orbit, a3t::Origin::prepared, false),
                                          shotOf(1, 20.0, a3t::Shape::orbit, a3t::Origin::prepared, false),
                                          shotOf(2, 4.0, a3t::Shape::ping, a3t::Origin::prepared, true),
                                          shotOf(0, 8.0, a3t::Shape::rise, a3t::Origin::hand, true)});
    const auto* orbit = find(rows, "prepared orbit stem 2");
    ASSERT_NE(orbit, nullptr);
    EXPECT_EQ(orbit->events, 3);
    EXPECT_EQ(orbit->good, 1);
    EXPECT_NEAR(orbit->share(), 1.0 / 3.0, 1e-9);
    const auto* cross = find(rows, "prepared cross stem 3");
    ASSERT_NE(cross, nullptr);
    EXPECT_EQ(cross->events, 1);
    EXPECT_EQ(cross->good, 1);
    const auto* prepared = find(rows, "prepared (all)");
    ASSERT_NE(prepared, nullptr);
    EXPECT_EQ(prepared->events, 4);
    EXPECT_EQ(prepared->good, 2);
    const auto* hand = find(rows, "hand (all)");
    ASSERT_NE(hand, nullptr);
    EXPECT_EQ(hand->events, 1);
    EXPECT_EQ(hand->good, 1);
    EXPECT_EQ(rows.front().kind.rfind("prepared", 0), 0u) << "the rules' events first";
}

TEST(EventsStats, APositionIsNotRatedAndNoEventsGiveNoRows)
{
    auto position = tiny::shot(1, 4.0);
    position.type = a3t::EventType::setpos;
    position.good = true;
    EXPECT_TRUE(eventsstats::count({position}).empty());
    EXPECT_TRUE(eventsstats::count({}).empty());
}

TEST(EventsStats, SetsAddUpKindByKind)
{
    auto both = eventsstats::count({shotOf(0, 4.0, a3t::Shape::orbit, a3t::Origin::prepared, true)});
    eventsstats::add(both, eventsstats::count({shotOf(0, 8.0, a3t::Shape::orbit, a3t::Origin::prepared, false),
                                               shotOf(3, 8.0, a3t::Shape::scat, a3t::Origin::prepared, false)}));
    const auto* orbit = find(both, "prepared orbit stem 1");
    ASSERT_NE(orbit, nullptr);
    EXPECT_EQ(orbit->events, 2);
    EXPECT_EQ(orbit->good, 1);
    ASSERT_NE(find(both, "prepared scat stem 4"), nullptr);
    EXPECT_EQ(find(both, "prepared (all)")->events, 3);
    EXPECT_EQ(both.back().kind, "prepared (all)") << "a total after its kinds";
}

TEST(EventsStats, TheTablePrintsEventsGoodAndShare)
{
    const auto text = eventsstats::table(eventsstats::count({shotOf(0, 4.0, a3t::Shape::orbit, a3t::Origin::prepared, true),
                                                             shotOf(0, 8.0, a3t::Shape::orbit, a3t::Origin::prepared, false)}));
    EXPECT_NE(text.find("prepared orbit stem 1"), std::string::npos) << text;
    EXPECT_NE(text.find("50.0%"), std::string::npos) << text;
}

TEST(EventsStats, TheCommandReadsTheSetsAFolderHoldsWithTheirSidecars)
{
    tiny::TempDir temp;
    tiny::Spec liked;
    liked.events = {shotOf(1, 4.0, a3t::Shape::orbit, a3t::Origin::prepared, true)};
    tiny::Spec plain;
    plain.events = {shotOf(1, 4.0, a3t::Shape::orbit, a3t::Origin::prepared, false)};
    tiny::write(temp.dir, "Liked", liked);
    tiny::write(temp.dir, "Plain", plain);

    std::ostringstream out, err;
    EXPECT_EQ(eventsstats::run(juce::StringArray(temp.dir.getFullPathName()), out, err), 0) << err.str();
    EXPECT_NE(out.str().find("sets: 2"), std::string::npos) << out.str();
    EXPECT_NE(out.str().find("prepared orbit stem 2       2      1   50.0%"), std::string::npos) << out.str();
}

TEST(EventsStats, ASidecarsThumbsUpCountsInPlaceOfTheFiles)
{
    tiny::TempDir temp;
    tiny::Spec spec;
    spec.events = {shotOf(1, 4.0, a3t::Shape::orbit, a3t::Origin::prepared, false)};
    const auto file = tiny::write(temp.dir, "Set", spec);
    const auto track = a3t::openTrack(file);
    ASSERT_EQ(track.status, a3t::Status::ok);
    a3t::Sidecar sidecar;
    sidecar.basedOnUuid = track.data.uuid;
    sidecar.basedOnRevision = track.data.revision;
    auto liked = spec.events;
    liked[0].good = true;
    sidecar.events = liked;
    ASSERT_TRUE(a3t::saveSidecar(a3t::sidecarFileFor(file), sidecar));

    std::ostringstream out, err;
    EXPECT_EQ(eventsstats::run(juce::StringArray(file.getFullPathName()), out, err), 0) << err.str();
    EXPECT_NE(out.str().find("prepared (all)"), std::string::npos) << out.str();
    EXPECT_NE(out.str().find("     1      1  100.0%"), std::string::npos) << out.str();
}

TEST(EventsStats, ANonSetPathIsAnError)
{
    std::ostringstream out, err;
    EXPECT_EQ(eventsstats::run(juce::StringArray("/no/such/place"), out, err), 2);
    EXPECT_EQ(eventsstats::run({}, out, err), 2);
}
