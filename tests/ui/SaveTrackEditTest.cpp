// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The STEM and GRID pages' save: saveEvents' route, with the track's fields, stems and grid as the change.
#include "TinyA3mkv.h"
#include "ui/LoadedTrack.h"
#include "ui/SaveEvents.h"
#include "ui/TrackEdit.h"

#include <a3t/Reader.h>
#include <a3t/Sidecar.h>
#include <a3t/Writer.h>

#include <gtest/gtest.h>

using trackedit::Field;

namespace
{
juce::MemoryBlock bytesOf(const juce::File& file)
{
    juce::MemoryBlock block;
    file.loadFileAsData(block);
    return block;
}

struct Fixture
{
    tiny::TempDir temp;
    juce::File file;
    std::shared_ptr<const LoadedTrack> track;

    Fixture()
    {
        tiny::Spec spec;
        spec.events = {tiny::shot(1, 2.0)};
        file = tiny::write(temp.dir, "fields", spec);
        // The original's tags, as prepare stores them.
        a3t::TrackAdditions additions;
        additions.tags = std::vector<a3t::SourceTag>{{"title", "Humanoid", {}}, {"artist", "Bec", {}}};
        EXPECT_TRUE(a3t::addToTrack(file, additions).ok);
        track = loadTrack(file).track;
    }
};
} // namespace

TEST(SaveTrackEdit, WritesFieldsStemsAndGridAndKeepsTheRest)
{
    Fixture f;
    ASSERT_NE(f.track, nullptr);
    const auto before = a3t::openTrack(f.file);
    const auto waveformBefore = a3t::readWaveform(f.file);
    ASSERT_TRUE(waveformBefore.has_value());

    TrackEdit edit(f.track->open.data);
    ASSERT_EQ(edit.setText(Field::artist, "Bec"), "");
    ASSERT_EQ(edit.setText(Field::year, "2023"), "");
    ASSERT_EQ(edit.setText(Field::key, "8A Am"), "");
    edit.setStemLabel(0, "low");
    edit.setStemColour(0, "#38c0c8");
    ASSERT_TRUE(edit.grid().shiftBeats(1));
    const auto saved = saveTrackEdit(saveBaseOf(*f.track), edit);
    ASSERT_TRUE(saved.ok()) << saved.error;

    const auto after = a3t::openTrack(f.file);
    ASSERT_EQ(after.status, a3t::Status::ok);
    EXPECT_EQ(after.data.track.artist, "Bec");
    EXPECT_EQ(after.data.track.year, 2023);
    EXPECT_EQ(after.data.analysis.key->camelot, "8A");
    EXPECT_EQ(after.data.stems[0].label, "low");
    EXPECT_EQ(after.data.stems[0].colour, "#38c0c8");
    ASSERT_TRUE(after.data.analysis.grid.has_value());
    EXPECT_TRUE(after.data.analysis.grid->corrected);
    EXPECT_NEAR(after.data.analysis.grid->firstBeat, before.data.analysis.grid->firstBeat + 0.5, 1e-9);
    ASSERT_EQ(after.data.track.tags.size(), 2u) << "the original's tags are never written";
    for (size_t i = 0; i < 2; ++i)
    {
        EXPECT_EQ(after.data.track.tags[i].name, before.data.track.tags[i].name);
        EXPECT_EQ(after.data.track.tags[i].value, before.data.track.tags[i].value);
    }
    EXPECT_EQ(after.data.events, before.data.events);
    EXPECT_EQ(after.data.revision, before.data.revision + 1);
    EXPECT_EQ(after.data.uuid, before.data.uuid);
    EXPECT_EQ(a3t::readWaveform(f.file), waveformBefore) << "the attachments stay";
    EXPECT_TRUE(a3t::verifyTrack(f.file).ok) << a3t::verifyTrack(f.file).error;
    EXPECT_EQ(saved.stamp, stampOf(f.file));
}

TEST(SaveTrackEdit, RefusesWhenTheFileChangedOnDisk)
{
    Fixture f;
    ASSERT_NE(f.track, nullptr);
    auto other = a3t::openTrack(f.file).data;
    other.track.title = "Changed elsewhere";
    ASSERT_TRUE(a3t::rewriteMetadata(f.file, other).ok);
    const auto bytes = bytesOf(f.file);

    TrackEdit edit(f.track->open.data);
    edit.setText(Field::genre, "Techno");
    const auto saved = saveTrackEdit(saveBaseOf(*f.track), edit);
    EXPECT_FALSE(saved.ok());
    EXPECT_TRUE(saved.error.contains("changed")) << saved.error;
    EXPECT_EQ(bytesOf(f.file), bytes);
}

TEST(SaveTrackEdit, RefusesWhileARigSidecarIsApplied)
{
    Fixture f;
    ASSERT_NE(f.track, nullptr);
    auto base = saveBaseOf(*f.track);
    base.sidecar.state = RigSidecar::State::applied;
    const auto saved = saveTrackEdit(base, TrackEdit(f.track->open.data));
    EXPECT_FALSE(saved.ok());
    EXPECT_TRUE(saved.error.contains("sidecar")) << saved.error;
}

TEST(SaveTrackEdit, RefusesWhatTheFormatRefusesBeforeWriting)
{
    Fixture f;
    ASSERT_NE(f.track, nullptr);
    const auto bytes = bytesOf(f.file);
    TrackEdit edit(f.track->open.data);
    juce::StringArray many;
    for (int i = 0; i <= a3t::maxMyTags; ++i)
        many.add("tag" + juce::String(i));
    ASSERT_EQ(edit.setText(Field::myTags, many.joinIntoString(",")), "");
    const auto saved = saveTrackEdit(saveBaseOf(*f.track), edit);
    EXPECT_FALSE(saved.ok());
    EXPECT_TRUE(saved.error.contains("format")) << saved.error;
    EXPECT_EQ(bytesOf(f.file), bytes);
}

// The TAGS page's tap: myTags alone into the file, at once, by the same route.
TEST(SaveMyTags, WritesOnlyMyTagsAndRaisesTheRevision)
{
    Fixture f;
    ASSERT_NE(f.track, nullptr);
    const auto before = a3t::openTrack(f.file);
    const auto saved = saveMyTags(saveBaseOf(*f.track), juce::StringArray{"Deep House", "rolling"});
    ASSERT_TRUE(saved.ok()) << saved.error;
    const auto after = a3t::openTrack(f.file);
    EXPECT_EQ(after.data.track.myTags, (juce::StringArray{"Deep House", "rolling"}));
    EXPECT_EQ(after.data.revision, before.data.revision + 1);
    auto expected = before.data;
    expected.track.myTags = after.data.track.myTags;
    expected.revision = after.data.revision;
    EXPECT_TRUE(after.data == expected) << "nothing else changed";
    EXPECT_EQ(saved.stamp, stampOf(f.file));
}

TEST(SaveMyTags, RefusesWhenTheFileChangedOnDisk)
{
    Fixture f;
    ASSERT_NE(f.track, nullptr);
    auto base = saveBaseOf(*f.track);
    base.stamp = {};
    const auto before = bytesOf(f.file);
    EXPECT_FALSE(saveMyTags(base, juce::StringArray{"Peak"}).ok());
    EXPECT_EQ(bytesOf(f.file), before);
}

// The tag editor's rename, merge and delete: each library file's own myTags through the change, by the same route.
TEST(RewriteMyTags, FollowsTheFilesOwnTags)
{
    tiny::TempDir temp;
    tiny::Spec spec;
    spec.myTags = juce::StringArray{"Peak", "vocal", "rolling"};
    const auto file = tiny::write(temp.dir, "tagged", spec);
    const auto revision = a3t::openTrack(file).data.revision;
    juce::StringArray before;
    const auto saved = rewriteMyTags(file, [](juce::StringArray tags) {
        tags.set(1, "Vocals");
        return tags;
    }, before);
    ASSERT_TRUE(saved.ok()) << saved.error;
    EXPECT_EQ(before, (juce::StringArray{"Peak", "vocal", "rolling"}));
    const auto after = a3t::openTrack(file);
    EXPECT_EQ(after.data.track.myTags, (juce::StringArray{"Peak", "Vocals", "rolling"}));
    EXPECT_EQ(after.data.revision, revision + 1);
}

TEST(RewriteMyTags, WritesNothingWhenNothingChanges)
{
    tiny::TempDir temp;
    tiny::Spec spec;
    spec.myTags = juce::StringArray{"Peak"};
    const auto file = tiny::write(temp.dir, "tagged", spec);
    const auto bytes = bytesOf(file);
    juce::StringArray before;
    EXPECT_TRUE(rewriteMyTags(file, [](juce::StringArray tags) { return tags; }, before).ok());
    EXPECT_EQ(bytesOf(file), bytes);
}

TEST(RewriteMyTags, RefusesAFileWithARigSidecar)
{
    tiny::TempDir temp;
    tiny::Spec spec;
    spec.myTags = juce::StringArray{"Peak"};
    const auto file = tiny::write(temp.dir, "tagged", spec);
    ASSERT_TRUE(a3t::sidecarFileFor(file).replaceWithText("{}"));
    const auto bytes = bytesOf(file);
    juce::StringArray before;
    const auto saved = rewriteMyTags(file, [](juce::StringArray) { return juce::StringArray{"Chill"}; }, before);
    EXPECT_FALSE(saved.ok());
    EXPECT_TRUE(saved.error.contains("sidecar")) << saved.error;
    EXPECT_EQ(bytesOf(file), bytes);
}
