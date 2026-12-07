// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/EditorSession.h"
#include "EventDocument.h"
#include "EventPanel.h"
#include "ui/MainWindow.h"
#include "ui/HotCues.h"
#include "ui/SaveEvents.h"
#include "MessagePump.h"
#include "TinyA3mkv.h"

#include <a3t/Reader.h>
#include <a3t/Writer.h>

#include <gtest/gtest.h>

#include <algorithm>

#include <sys/stat.h>

extern "C"
{
#include <libavformat/avformat.h>
}

namespace
{
a3t::Event setpos(int stem, double beat, std::vector<a3t::PathPoint> path = {})
{
    a3t::Event e;
    e.type = a3t::EventType::setpos;
    e.stem = stem;
    e.beat = beat;
    e.azimuth = 45.0;
    e.path = std::move(path);
    return e;
}

// Every packet of every audio stream, as bytes, in file order: equal means the audio was copied
// bit for bit.
std::vector<std::vector<std::string>> audioPackets(const juce::File& file)
{
    std::vector<std::vector<std::string>> streams;
    AVFormatContext* format = nullptr;
    if (avformat_open_input(&format, file.getFullPathName().toRawUTF8(), nullptr, nullptr) < 0)
        return streams;
    avformat_find_stream_info(format, nullptr);
    std::vector<int> slot(format->nb_streams, -1);
    for (unsigned i = 0; i < format->nb_streams; ++i)
        if (format->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_AUDIO)
        {
            slot[i] = (int)streams.size();
            streams.emplace_back();
        }
    AVPacket* packet = av_packet_alloc();
    while (av_read_frame(format, packet) >= 0)
    {
        if (slot[(size_t)packet->stream_index] >= 0)
            streams[(size_t)slot[(size_t)packet->stream_index]].emplace_back((const char*)packet->data,
                                                                               (size_t)packet->size);
        av_packet_unref(packet);
    }
    av_packet_free(&packet);
    avformat_close_input(&format);
    return streams;
}

juce::StringArray namesIn(const juce::File& dir)
{
    juce::StringArray names;
    for (const auto& f : dir.findChildFiles(juce::File::findFilesAndDirectories, false))
        names.add(f.getFileName());
    names.sort(false);
    return names;
}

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

    explicit Fixture(std::vector<a3t::Event> events = {tiny::shot(1, 2.0)})
    {
        tiny::Spec spec;
        spec.events = std::move(events);
        file = tiny::write(temp.dir, "save", spec);
        track = loadTrack(file).track;
    }
};
} // namespace

TEST(SaveEvents, SavedFileRoundTripsEvents)
{
    Fixture f;
    ASSERT_NE(f.track, nullptr);
    const auto before = a3t::openTrack(f.file);
    const auto packetsBefore = audioPackets(f.file);
    ASSERT_EQ(packetsBefore.size(), 5u);
    const auto waveformBefore = a3t::readWaveform(f.file);
    ASSERT_TRUE(waveformBefore.has_value());

    auto events = f.track->events;
    events.push_back(setpos(2, 8.0, {{0.5, 50.0, 10.0}, {1.0, 60.0, 10.0}}));
    a3t::sortEvents(events);
    const auto saved = saveEvents(saveBaseOf(*f.track), events);
    ASSERT_TRUE(saved.ok()) << saved.error;

    const auto after = a3t::openTrack(f.file);
    ASSERT_EQ(after.status, a3t::Status::ok);
    EXPECT_EQ(after.data.events, events);
    EXPECT_EQ(after.data.revision, before.data.revision + 1);
    EXPECT_EQ(after.data.uuid, before.data.uuid);
    EXPECT_EQ(after.data.track.title, before.data.track.title);
    EXPECT_EQ(after.data.analysis.grid->bpm, before.data.analysis.grid->bpm);
    EXPECT_TRUE(a3t::verifyTrack(f.file).ok) << a3t::verifyTrack(f.file).error;
    EXPECT_EQ(audioPackets(f.file), packetsBefore) << "the audio is copied packet for packet";
    EXPECT_EQ(a3t::readWaveform(f.file), waveformBefore) << "the attachments stay";
    EXPECT_EQ(saved.stamp, stampOf(f.file));
    EXPECT_EQ(namesIn(f.temp.dir), juce::StringArray("save.a3mkv")) << "no temporary is left";
}

TEST(SaveEvents, SaveRefusesWhenFileChangedOnDisk)
{
    Fixture f;
    ASSERT_NE(f.track, nullptr);
    // Someone else rewrites it after it was opened.
    auto other = a3t::openTrack(f.file).data;
    other.track.title = "Changed elsewhere";
    ASSERT_TRUE(a3t::rewriteMetadata(f.file, other).ok);
    const auto bytes = bytesOf(f.file);

    const auto saved = saveEvents(saveBaseOf(*f.track), {});
    EXPECT_FALSE(saved.ok());
    EXPECT_TRUE(saved.error.contains("changed")) << saved.error;
    EXPECT_EQ(bytesOf(f.file), bytes);
}

TEST(SaveEvents, SaveNeverLeavesAHalfFile)
{
    Fixture f;
    ASSERT_NE(f.track, nullptr);
    const auto bytes = bytesOf(f.file);
    const auto names = namesIn(f.temp.dir);
    // No temporary can be made beside it: the write fails before the rename.
    ASSERT_EQ(chmod(f.temp.dir.getFullPathName().toRawUTF8(), 0555), 0);
    const auto saved = saveEvents(saveBaseOf(*f.track), {setpos(0, 1.0)});
    chmod(f.temp.dir.getFullPathName().toRawUTF8(), 0755);

    EXPECT_FALSE(saved.ok());
    EXPECT_FALSE(saved.error.isEmpty());
    EXPECT_EQ(bytesOf(f.file), bytes);
    EXPECT_EQ(namesIn(f.temp.dir), names);
}

TEST(SaveEvents, RefusesEventsTheFormatRefusesBeforeWriting)
{
    Fixture f;
    ASSERT_NE(f.track, nullptr);
    const auto bytes = bytesOf(f.file);
    auto bad = setpos(0, 1.0, {{2.0, 0.0, 0.0}, {1.0, 0.0, 0.0}}); // offsets not increasing
    const auto saved = saveEvents(saveBaseOf(*f.track), {bad});
    EXPECT_FALSE(saved.ok());
    EXPECT_EQ(bytesOf(f.file), bytes);
}

TEST(SaveEvents, RefusesWhileARigSidecarIsApplied)
{
    Fixture f;
    ASSERT_NE(f.track, nullptr);
    auto base = saveBaseOf(*f.track);
    base.sidecar.state = RigSidecar::State::applied;
    const auto saved = saveEvents(base, {});
    EXPECT_FALSE(saved.ok());
    EXPECT_TRUE(saved.error.contains("sidecar")) << saved.error;
}

TEST(SaveEvents, ASecondSaveUsesTheNewStamp)
{
    Fixture f;
    ASSERT_NE(f.track, nullptr);
    auto base = saveBaseOf(*f.track);
    const auto first = saveEvents(base, {setpos(0, 1.0)});
    ASSERT_TRUE(first.ok()) << first.error;
    base.stamp = first.stamp;
    const auto second = saveEvents(base, {setpos(0, 2.0)});
    ASSERT_TRUE(second.ok()) << second.error;
    EXPECT_EQ(a3t::openTrack(f.file).data.events[0].beat, 2.0);
}

namespace
{
a3t::Cue cueAt(a3t::Cue::Kind kind, int slot, double time, const juce::String& name = {})
{
    a3t::Cue c;
    c.kind = kind;
    c.slot = slot;
    c.time = time;
    c.name = name;
    return c;
}
} // namespace

TEST(SaveEvents, HotCuesGoIntoTheFileAndTheOtherCuesStay)
{
    tiny::TempDir temp;
    tiny::Spec spec;
    spec.cues = {cueAt(a3t::Cue::Kind::memory, 0, 0.5, "mem"), cueAt(a3t::Cue::Kind::hot, 1, 1.0),
                 cueAt(a3t::Cue::Kind::hot, 9, 1.5, "slot nine"), cueAt(a3t::Cue::Kind::load, 0, 0.1)};
    const auto file = tiny::write(temp.dir, "hot", spec);
    const auto track = loadTrack(file).track;
    ASSERT_NE(track, nullptr);

    // The file keeps cues in its own order (sorted by the writer): compare with what it holds, by kind and slot.
    const auto before = a3t::openTrack(file).data.cues;
    const auto find = [&before](a3t::Cue::Kind kind, int slot) {
        for (const auto& c : before)
            if (c.kind == kind && (slot < 0 /* any slot */ || c.slot == slot))
                return c;
        ADD_FAILURE() << "no such cue in the file";
        return a3t::Cue{};
    };
    HotCues hot(track->open.data.cues);
    hot.press(0, 0.75, 2.0);
    hot.setDeleteArmed(true);
    hot.press(1, 0.0, 2.0);
    const auto packets = audioPackets(file);

    const auto saved = saveEvents(saveBaseOf(*track), track->events, &hot);
    ASSERT_TRUE(saved.ok()) << saved.error;

    const auto after = a3t::openTrack(file).data.cues;
    ASSERT_EQ(after.size(), 4u);
    const auto has = [&after](const a3t::Cue& wanted) {
        return std::any_of(after.begin(), after.end(), [&wanted](const a3t::Cue& c) { return hotcues::same(c, wanted); });
    };
    EXPECT_TRUE(has(find(a3t::Cue::Kind::memory, -1))) << "memory cue as it was";
    EXPECT_TRUE(has(find(a3t::Cue::Kind::hot, 9))) << "slot 9 as it was";
    EXPECT_TRUE(has(find(a3t::Cue::Kind::load, -1))) << "load cue as it was";
    const auto gone = std::none_of(after.begin(), after.end(),
                                   [](const a3t::Cue& c) { return c.kind == a3t::Cue::Kind::hot && c.slot == 1; });
    EXPECT_TRUE(gone) << "the deleted pad";
    const auto fresh = std::find_if(after.begin(), after.end(),
                                    [](const a3t::Cue& c) { return c.kind == a3t::Cue::Kind::hot && c.slot == 0; });
    ASSERT_NE(fresh, after.end());
    EXPECT_DOUBLE_EQ(fresh->time, 0.75);
    EXPECT_EQ(audioPackets(file), packets);
    EXPECT_TRUE(a3t::verifyTrack(file).ok);
    EXPECT_EQ(namesIn(temp.dir), juce::StringArray("hot.a3mkv")) << "no temporary left";
}

TEST(SaveEvents, WithoutHotCuesTheFilesCuesAreNotTouched)
{
    tiny::TempDir temp;
    tiny::Spec spec;
    spec.cues = {cueAt(a3t::Cue::Kind::hot, 2, 1.0)};
    const auto file = tiny::write(temp.dir, "plain", spec);
    const auto track = loadTrack(file).track;
    ASSERT_NE(track, nullptr);
    ASSERT_TRUE(saveEvents(saveBaseOf(*track), {tiny::shot(1, 2.0)}).ok());
    EXPECT_TRUE(hotcues::same(a3t::openTrack(file).data.cues, spec.cues));
}

TEST(SaveEvents, HotCuesOfAFileTheOtherPartsChangedUnderUsAreRefusedLikeEvents)
{
    tiny::TempDir temp;
    const auto file = tiny::write(temp.dir, "stale");
    const auto track = loadTrack(file).track;
    ASSERT_NE(track, nullptr);
    auto other = a3t::openTrack(file).data;
    other.track.title = "elsewhere";
    ASSERT_TRUE(a3t::rewriteMetadata(file, other).ok);
    HotCues hot;
    hot.press(0, 1.0, 2.0);
    const auto bytes = bytesOf(file);
    EXPECT_FALSE(saveEvents(saveBaseOf(*track), {}, &hot).ok());
    EXPECT_EQ(bytesOf(file), bytes);
}

namespace
{
struct WindowFixture
{
    tiny::TempDir temp;
    juce::File first, second;
    std::unique_ptr<MainWindow> window;
    int asked = 0;
    MainWindow::UnsavedChoice answer = MainWindow::UnsavedChoice::cancel;

    WindowFixture()
    {
        first = tiny::write(temp.dir, "first");
        second = tiny::write(temp.dir, "second");
        window = std::make_unique<MainWindow>(juce::File(), temp.dir.getChildFile("state/library.json"));
        window->askAboutUnsaved = [this](std::function<void(MainWindow::UnsavedChoice)> reply) {
            ++asked;
            reply(answer);
        };
    }

    bool open(const juce::File& file)
    {
        window->openFile(file);
        return uitest::pumpUntil([&] {
            return window->session().track() != nullptr && window->session().track()->file == file
                   && !window->session().loading();
        });
    }

    void edit()
    {
        window->eventPanel().pressAdd(a3t::EventType::setpos);
        ASSERT_TRUE(window->document()->dirty());
    }
};
} // namespace

TEST(SaveEvents, DirtyAsksBeforeOpeningAnother)
{
    WindowFixture w;
    ASSERT_TRUE(w.open(w.first));
    w.window->openFile(w.second);
    uitest::pumpFor(50);
    EXPECT_EQ(w.asked, 0) << "nothing to lose, nothing asked";
    ASSERT_TRUE(uitest::pumpUntil([&] { return w.window->session().track()->file == w.second; }));

    ASSERT_TRUE(w.open(w.first));
    w.edit();
    w.answer = MainWindow::UnsavedChoice::cancel;
    w.window->openFile(w.second);
    uitest::pumpFor(100);
    EXPECT_EQ(w.asked, 1);
    EXPECT_EQ(w.window->session().track()->file, w.first) << "cancel keeps the track and its edits";
    EXPECT_TRUE(w.window->document()->dirty());

    w.answer = MainWindow::UnsavedChoice::discard;
    ASSERT_TRUE(w.open(w.second));
    EXPECT_EQ(w.asked, 2);
    EXPECT_TRUE(a3t::openTrack(w.first).data.events.empty()) << "discarded, not written";
}

TEST(SaveEvents, SaveAnswerWritesBeforeOpeningAnother)
{
    WindowFixture w;
    ASSERT_TRUE(w.open(w.first));
    w.edit();
    w.answer = MainWindow::UnsavedChoice::save;
    ASSERT_TRUE(w.open(w.second));
    EXPECT_EQ(w.asked, 1);
    EXPECT_EQ(a3t::openTrack(w.first).data.events.size(), 1u);
}

TEST(SaveEvents, DirtyAsksBeforeClosing)
{
    WindowFixture w;
    bool closed = false;
    w.window->onCloseRequested = [&closed] { closed = true; };
    ASSERT_TRUE(w.open(w.first));
    w.edit();
    w.answer = MainWindow::UnsavedChoice::cancel;
    w.window->closeButtonPressed();
    EXPECT_EQ(w.asked, 1);
    EXPECT_FALSE(closed);
    w.answer = MainWindow::UnsavedChoice::discard;
    w.window->closeButtonPressed();
    EXPECT_TRUE(closed);
}

TEST(SaveEvents, ShortcutsUndoRedoAndSave)
{
    WindowFixture w;
    ASSERT_TRUE(w.open(w.first));
    w.edit();
    const auto ctrl = juce::ModifierKeys::commandModifier;
    EXPECT_TRUE(w.window->keyPressedInContent(juce::KeyPress('z', ctrl, 0)));
    EXPECT_TRUE(w.window->document()->events().empty());
    EXPECT_TRUE(w.window->keyPressedInContent(juce::KeyPress('z', ctrl | juce::ModifierKeys::shiftModifier, 0)));
    EXPECT_EQ(w.window->document()->events().size(), 1u);
    EXPECT_TRUE(w.window->keyPressedInContent(juce::KeyPress('s', ctrl, 0)));
    EXPECT_FALSE(w.window->document()->dirty());
    EXPECT_EQ(a3t::openTrack(w.first).data.events.size(), 1u);
    EXPECT_TRUE(w.window->status().contains("Saved")) << w.window->status();

    // Undo after a save makes it dirty again; a second save writes the undone state.
    EXPECT_TRUE(w.window->keyPressedInContent(juce::KeyPress('z', ctrl, 0)));
    EXPECT_TRUE(w.window->document()->dirty());
    EXPECT_TRUE(w.window->keyPressedInContent(juce::KeyPress('s', ctrl, 0)));
    EXPECT_TRUE(a3t::openTrack(w.first).data.events.empty());
}

TEST(SaveEvents, ARefusedSaveStaysDirtyAndSaysWhy)
{
    WindowFixture w;
    ASSERT_TRUE(w.open(w.first));
    w.edit();
    juce::Thread::sleep(20);
    w.first.setLastModificationTime(juce::Time::getCurrentTime() + juce::RelativeTime::seconds(5.0));
    EXPECT_FALSE(w.window->saveEdits());
    EXPECT_TRUE(w.window->document()->dirty());
    EXPECT_TRUE(w.window->status().contains("changed")) << w.window->status();
}
