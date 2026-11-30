// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The 3D preview (plan 6c): the stems through a3-library's DeckSpatial, heard binaurally, each stem
// where the edited events put it. Offline: the test calls the engine's block itself, as the JACK
// callback would; no device.
#include "ui/EditorSession.h"
#include "ui/MainWindow.h"
#include "ui/PlaybackEngine.h"
#include "ui/SpatialPreview.h"
#include "ui/TransportBar.h"
#include "AllocationCounter.h"
#include "MessagePump.h"
#include "TinyA3mkv.h"

#include <EventDocument.h>
#include <EventPublisher.h>

#include <gtest/gtest.h>

#include <chrono>
#include <cmath>
#include <cstdio>

namespace
{
constexpr int rate = 44100;
constexpr int blockSize = 256;
constexpr double bpm = 120.0; // two beats a second, from frame 0
constexpr int framesPerBeat = rate / 2;

// Uniform noise peaking at -12 dBFS; `seed` picks it.
std::vector<float> noise(juce::int64 frames, int seed)
{
    juce::Random random(seed);
    std::vector<float> samples((size_t)frames);
    for (auto& s : samples)
        s = 0.25f * (2.0f * random.nextFloat() - 1.0f);
    return samples;
}

// A stem of noise: the same on both sides (a point), or two unrelated noises (a wide stereo stem).
std::shared_ptr<const TrackAudio> noiseStem(juce::int64 frames, int seed, bool decorrelated = false)
{
    auto audio = std::make_shared<TrackAudio>();
    audio->frames = frames;
    audio->channels.push_back(noise(frames, seed));
    audio->channels.push_back(decorrelated ? noise(frames, seed + 1000) : audio->channels[0]);
    return audio;
}

std::shared_ptr<const TrackAudio> silentStem(juce::int64 frames)
{
    auto audio = std::make_shared<TrackAudio>();
    audio->frames = frames;
    audio->channels.assign(2, std::vector<float>((size_t)frames, 0.0f));
    return audio;
}

a3t::Event setpos(int stem, double beat, double azimuth, std::vector<a3t::PathPoint> path = {})
{
    a3t::Event e;
    e.type = a3t::EventType::setpos;
    e.stem = stem;
    e.beat = beat;
    e.azimuth = azimuth;
    e.path = std::move(path);
    return e;
}

a3t::Event setwidth(int stem, double beat, double width)
{
    a3t::Event e;
    e.type = a3t::EventType::setwidth;
    e.stem = stem;
    e.beat = beat;
    e.width = width;
    return e;
}

struct Rendered
{
    std::vector<float> left, right;
};

double energy(const std::vector<float>& s, size_t from, size_t to)
{
    double sum = 0.0;
    for (auto i = from; i < to; ++i)
        sum += (double)s[i] * s[i];
    return sum;
}

// Left over right in dB between the frames.
double interauralDb(const Rendered& r, size_t from, size_t to)
{
    return 10.0 * std::log10((energy(r.left, from, to) + 1e-20) / (energy(r.right, from, to) + 1e-20));
}

// The normalised correlation of left and right: 1 when they are one signal.
double correlation(const Rendered& r, size_t from, size_t to)
{
    double lr = 0.0;
    for (auto i = from; i < to; ++i)
        lr += (double)r.left[i] * r.right[i];
    return lr / std::sqrt(energy(r.left, from, to) * energy(r.right, from, to) + 1e-30);
}

// One engine with the preview attached, as EditorSession has it, and the document the editor edits
// published to it, as the window does.
struct Preview : ::testing::Test
{
    std::unique_ptr<SpatialPreview> preview;
    PlaybackEngine engine;
    juce::AudioBuffer<float> buffer{2, blockSize};

    void SetUp() override
    {
        juce::String error;
        preview = SpatialPreview::create(error);
        ASSERT_NE(preview, nullptr) << error;
        engine.attachPreview(preview.get());
        engine.prepareToPlay(blockSize, rate);
        CachedGrid::Entry grid;
        grid.bpm = bpm;
        grid.firstBeat = 0.0;
        preview->setGrid(grid);
    }

    void playStems(std::vector<std::shared_ptr<const TrackAudio>> stems)
    {
        engine.setSources(std::move(stems), SourceKind::stems);
        engine.play();
    }

    Rendered render(int blocks)
    {
        Rendered out;
        for (int b = 0; b < blocks; ++b)
        {
            buffer.clear();
            engine.getNextAudioBlock(juce::AudioSourceChannelInfo(&buffer, 0, blockSize));
            out.left.insert(out.left.end(), buffer.getReadPointer(0), buffer.getReadPointer(0) + blockSize);
            out.right.insert(out.right.end(), buffer.getReadPointer(1), buffer.getReadPointer(1) + blockSize);
        }
        return out;
    }

    // The plain sum of the same sources, from the same position, by an engine without a preview.
    Rendered plainSum(std::vector<std::shared_ptr<const TrackAudio>> sources, SourceKind kind, juce::int64 from,
                      int blocks)
    {
        PlaybackEngine plain;
        plain.prepareToPlay(blockSize, rate);
        plain.setSources(std::move(sources), kind);
        plain.seekFrames(from);
        plain.play();
        Rendered out;
        juce::AudioBuffer<float> b(2, blockSize);
        for (int i = 0; i < blocks; ++i)
        {
            b.clear();
            plain.getNextAudioBlock(juce::AudioSourceChannelInfo(&b, 0, blockSize));
            out.left.insert(out.left.end(), b.getReadPointer(0), b.getReadPointer(0) + blockSize);
            out.right.insert(out.right.end(), b.getReadPointer(1), b.getReadPointer(1) + blockSize);
        }
        return out;
    }
};

constexpr int blocksPerSecond = rate / blockSize; // 172
} // namespace

TEST_F(Preview, PreviewMovesAStemWithItsPath)
{
    // Stem 0 from 80 degrees left to 80 degrees right over 8 beats (4 s); the others silent.
    const juce::int64 frames = 5 * rate;
    playStems({noiseStem(frames, 1), silentStem(frames), silentStem(frames), silentStem(frames)});
    EventDocument document({setpos(0, 0.0, 80.0, {{8.0, -80.0, 0.0}})});
    EventPublisher publisher(document, preview->sinks());
    ASSERT_TRUE(engine.previewHeard());

    const auto heard = render(4 * blocksPerSecond + blocksPerSecond / 2);
    const auto quarter = (size_t)rate / 4;
    const auto start = interauralDb(heard, (size_t)rate / 20, quarter);       // about +78 degrees
    const auto middle = interauralDb(heard, 2 * rate - quarter / 2, 2 * rate + quarter / 2); // about 0
    const auto end = interauralDb(heard, 4 * rate - quarter, 4 * rate);       // about -78 degrees
    std::printf("[ ILD ] start %+.1f dB, middle %+.1f dB, end %+.1f dB\n", start, middle, end);
    EXPECT_GT(start, 6.0) << "positive azimuth is left (IEM's sense, as the deck plays it)";
    EXPECT_LT(end, -6.0) << "the path takes it to the right";
    EXPECT_LT(std::abs(middle), 3.0) << "half way it passes the front";
    EXPECT_NEAR(preview->poseHeard(0).azimuth, -80.0f, 1.0f) << "the path's end holds after it";
}

TEST_F(Preview, EditsReachTheAudioThreadWithoutAllocation)
{
    const juce::int64 frames = 10 * rate;
    playStems({noiseStem(frames, 2), silentStem(frames), silentStem(frames), silentStem(frames)});
    EventDocument document({setpos(0, 0.0, 0.0)});
    EventPublisher publisher(document, preview->sinks());
    const auto front = render(blocksPerSecond / 2);
    EXPECT_LT(std::abs(interauralDb(front, rate / 10, front.left.size())), 2.0);

    // The edit is built and handed over here, on the "message thread"; the block takes it as it is.
    ASSERT_TRUE(document.replaceEvent(0, setpos(0, 0.0, 90.0)).ok());
    Rendered left;
    {
        const alloccount::Scope counting;
        for (int b = 0; b < blocksPerSecond / 2; ++b)
        {
            buffer.clear();
            engine.getNextAudioBlock(juce::AudioSourceChannelInfo(&buffer, 0, blockSize));
        }
    }
    EXPECT_EQ(alloccount::allocations.load(), 0);
    EXPECT_EQ(alloccount::deallocations.load(), 0);
    EXPECT_NEAR(preview->poseHeard(0).azimuth, 90.0f, 1e-3f);
    left = render(blocksPerSecond / 2);
    EXPECT_GT(interauralDb(left, 0, left.left.size()), 6.0) << "the edit is heard";

    // A REC gesture: a group publishes on the caller's timer (drain), still none in the block.
    document.beginGroup();
    ASSERT_TRUE(document.replaceEvent(0, setpos(0, 0.0, -90.0)).ok());
    EXPECT_TRUE(publisher.drain());
    {
        const alloccount::Scope counting;
        for (int b = 0; b < 20; ++b)
            engine.getNextAudioBlock(juce::AudioSourceChannelInfo(&buffer, 0, blockSize));
    }
    document.endGroup();
    EXPECT_EQ(alloccount::allocations.load(), 0);
    EXPECT_NEAR(preview->poseHeard(0).azimuth, -90.0f, 1e-3f);
}

TEST_F(Preview, OriginalModeStaysStereo)
{
    const juce::int64 frames = 2 * rate;
    const auto original = noiseStem(frames, 3, true);
    EventDocument document({setpos(0, 0.0, 90.0)});
    EventPublisher publisher(document, preview->sinks());
    engine.setSources({original}, SourceKind::original);
    engine.play();
    ASSERT_TRUE(engine.previewOn());
    EXPECT_FALSE(engine.previewHeard());

    const auto heard = render(blocksPerSecond);
    const auto plain = plainSum({original}, SourceKind::original, 0, blocksPerSecond);
    EXPECT_EQ(heard.left, plain.left);
    EXPECT_EQ(heard.right, plain.right);
}

TEST_F(Preview, PreviewOffGivesThePlainSum)
{
    const juce::int64 frames = 4 * rate;
    std::vector<std::shared_ptr<const TrackAudio>> stems{noiseStem(frames, 4), noiseStem(frames, 5, true),
                                                         noiseStem(frames, 6), noiseStem(frames, 7, true)};
    EventDocument document({setpos(0, 0.0, 90.0), setpos(1, 0.0, -45.0)});
    EventPublisher publisher(document, preview->sinks());
    engine.setPreviewOn(false);
    playStems(stems);
    EXPECT_FALSE(engine.previewHeard());

    const auto heard = render(blocksPerSecond);
    const auto plain = plainSum(stems, SourceKind::stems, 0, blocksPerSecond);
    EXPECT_EQ(heard.left, plain.left) << "off from the start: the sum, sample for sample";
    EXPECT_EQ(heard.right, plain.right);

    // On, then off again: after the 10 ms fade the sum is back, exactly.
    engine.setPreviewOn(true);
    const auto on = render(blocksPerSecond / 4);
    const auto plainThen = plainSum(stems, SourceKind::stems, blocksPerSecond * blockSize, blocksPerSecond / 4);
    EXPECT_NE(on.left, plainThen.left) << "on, it is the binaural render";
    engine.setPreviewOn(false);
    const auto from = engine.positionFrames();
    const auto off = render(blocksPerSecond / 4);
    const auto plainAfter = plainSum(stems, SourceKind::stems, from, blocksPerSecond / 4);
    const auto fade = (size_t)rate / 100 + (size_t)blockSize;
    EXPECT_TRUE(std::equal(off.left.begin() + (long)fade, off.left.end(), plainAfter.left.begin() + (long)fade));
    EXPECT_TRUE(std::equal(off.right.begin() + (long)fade, off.right.end(), plainAfter.right.begin() + (long)fade));
}

TEST_F(Preview, NoAllocationInProcess)
{
    // Four stems, each on a path, widths moving, the preview switched off and on while it plays.
    const juce::int64 frames = 10 * rate;
    playStems({noiseStem(frames, 8), noiseStem(frames, 9, true), noiseStem(frames, 10), noiseStem(frames, 11, true)});
    auto wide = setwidth(1, 0.0, 10.0);
    wide.widthPath = {{4.0, 300.0}};
    EventDocument document({setpos(0, 0.0, 0.0, {{4.0, 170.0, 30.0}}), setpos(1, 0.0, 90.0, {{2.0, -90.0, -20.0}}),
                            wide, setpos(2, 0.0, -120.0), setpos(3, 1.0, 45.0, {{1.0, 60.0, 60.0}})});
    EventPublisher publisher(document, preview->sinks());
    buffer.setSize(2, blockSize);
    const juce::AudioSourceChannelInfo info(&buffer, 0, blockSize);
    for (int b = 0; b < 4; ++b) // the decoder's first blocks after prepare, outside the count
        engine.getNextAudioBlock(info);

    {
        const alloccount::Scope counting;
        for (int b = 0; b < 3 * blocksPerSecond; ++b)
        {
            if (b == blocksPerSecond)
                engine.setPreviewOn(false);
            if (b == blocksPerSecond + 20)
                engine.setPreviewOn(true);
            engine.getNextAudioBlock(info);
        }
    }
    EXPECT_EQ(alloccount::allocations.load(), 0);
    EXPECT_EQ(alloccount::deallocations.load(), 0);
    EXPECT_TRUE(engine.previewHeard());
}

TEST_F(Preview, UndoChangesWhatIsHeard)
{
    const juce::int64 frames = 10 * rate;
    playStems({noiseStem(frames, 12), silentStem(frames), silentStem(frames), silentStem(frames)});
    EventDocument document({setpos(0, 0.0, -90.0)});
    EventPublisher publisher(document, preview->sinks());
    const auto right = render(blocksPerSecond / 2);
    EXPECT_LT(interauralDb(right, rate / 10, right.left.size()), -6.0);

    ASSERT_TRUE(document.replaceEvent(0, setpos(0, 0.0, 90.0)).ok());
    const auto left = render(blocksPerSecond / 2);
    EXPECT_GT(interauralDb(left, rate / 10, left.left.size()), 6.0);

    ASSERT_TRUE(document.undo());
    const auto back = render(blocksPerSecond / 2);
    EXPECT_LT(interauralDb(back, rate / 10, back.left.size()), -6.0) << "undo puts it back where it was";
    ASSERT_TRUE(document.redo());
    const auto again = render(blocksPerSecond / 2);
    EXPECT_GT(interauralDb(again, rate / 10, again.left.size()), 6.0) << "and redo where it went";
}

TEST_F(Preview, WidthChangesTheSpread)
{
    // A wide stereo stem in front: at width 0 both its sides sit in one point (left and right ear
    // hear nearly one signal), at 180 they sit 90 degrees to either side.
    const juce::int64 frames = 10 * rate;
    playStems({noiseStem(frames, 13, true), silentStem(frames), silentStem(frames), silentStem(frames)});
    EventDocument document({setwidth(0, 0.0, 0.0)});
    EventPublisher publisher(document, preview->sinks());
    const auto narrow = render(blocksPerSecond / 2);
    ASSERT_TRUE(document.replaceEvent(0, setwidth(0, 0.0, 180.0)).ok());
    const auto wide = render(blocksPerSecond / 2);

    const auto narrowCorrelation = correlation(narrow, rate / 10, narrow.left.size());
    const auto wideCorrelation = correlation(wide, rate / 10, wide.left.size());
    std::printf("[ width ] left/right correlation: width 0 %.3f, width 180 %.3f\n", narrowCorrelation, wideCorrelation);
    EXPECT_GT(narrowCorrelation, 0.9);
    EXPECT_LT(wideCorrelation, narrowCorrelation - 0.3);
    EXPECT_NEAR(preview->poseHeard(0).width, 180.0f, 1e-3f);
}

TEST_F(Preview, PreviewCpuPerBlockIsReported)
{
    // Four stems on paths, as a busy edit: what the preview adds per block over the plain sum. It
    // records; the only bound is the block's own length (more would not play in real time).
    const juce::int64 frames = 30 * rate;
    std::vector<std::shared_ptr<const TrackAudio>> stems{noiseStem(frames, 14), noiseStem(frames, 15, true),
                                                         noiseStem(frames, 16), noiseStem(frames, 17, true)};
    EventDocument document({setpos(0, 0.0, 0.0, {{40.0, 170.0, 30.0}}), setpos(1, 0.0, 90.0, {{40.0, -90.0, -20.0}}),
                            setpos(2, 0.0, -120.0, {{40.0, 100.0, 10.0}}), setpos(3, 0.0, 45.0, {{40.0, -60.0, 60.0}})});
    EventPublisher publisher(document, preview->sinks());
    const juce::AudioSourceChannelInfo info(&buffer, 0, blockSize);
    const int blocks = 20 * blocksPerSecond;

    const auto timeBlocks = [&](bool on) {
        engine.setPreviewOn(on);
        engine.seekFrames(0);
        for (int b = 0; b < 8; ++b)
            engine.getNextAudioBlock(info);
        preview->resetTiming();
        const auto begin = std::chrono::steady_clock::now();
        for (int b = 0; b < blocks; ++b)
            engine.getNextAudioBlock(info);
        const auto end = std::chrono::steady_clock::now();
        return std::chrono::duration<double, std::micro>(end - begin).count() / blocks;
    };
    playStems(stems);
    const auto plainUs = timeBlocks(false);
    const auto previewUs = timeBlocks(true);
    const auto parts = preview->timing();
    const auto blockUs = 1.0e6 * blockSize / rate;
    std::printf("[ CPU ] %d-sample block (%.0f us): plain sum %.1f us, 3D preview %.1f us (+%.1f us, %.1f%% of the "
                "block); per engine call: encoders %.1f, bed %.1f, phones decoder %.1f us\n",
                blockSize, blockUs, plainUs, previewUs, previewUs - plainUs, 100.0 * (previewUs - plainUs) / blockUs,
                parts.encoders, parts.bed, parts.phonesDecoder);
    RecordProperty("plain_us_per_block", juce::String(plainUs, 1).toStdString());
    RecordProperty("preview_us_per_block", juce::String(previewUs, 1).toStdString());
    EXPECT_GT(parts.encoders + parts.bed + parts.phonesDecoder, 0.0) << "the engine ran";
    EXPECT_LT(previewUs, blockUs) << "slower than real time";
}

// The window: EditorSession attaches the preview, the window publishes the shown document to it, the
// transport's 3D button switches it, original mode plays plain.
namespace
{
bool openFixture(MainWindow& window, const juce::File& file)
{
    window.openFile(file);
    return uitest::pumpUntil([&] { return window.session().track() != nullptr && !window.session().loading(); });
}
} // namespace

TEST(PreviewWindow, TheWindowPlaysTheEditedStemsThroughThePreview)
{
    tiny::TempDir temp;
    tiny::Spec spec;
    spec.seconds = 4.0;
    spec.events = {setpos(0, 0.0, 90.0)}; // grid: first beat at 0.5 s
    const auto file = tiny::write(temp.dir, "moved", spec);
    MainWindow window({}, temp.dir.getChildFile("index.json"));
    ASSERT_TRUE(openFixture(window, file)) << window.status();

    auto& engine = window.session().engine();
    ASSERT_NE(engine.preview(), nullptr) << window.status();
    engine.prepareToPlay(blockSize, rate);
    EXPECT_TRUE(window.transport().showsPreviewOn()) << "on by default";
    window.transport().pressPlayPause();
    EXPECT_TRUE(engine.previewHeard());
    juce::AudioBuffer<float> buffer(2, blockSize);
    for (int b = 0; b < blocksPerSecond; ++b) // past the first beat
        engine.getNextAudioBlock(juce::AudioSourceChannelInfo(buffer));
    EXPECT_NEAR(engine.preview()->poseHeard(0).azimuth, 90.0f, 1e-3f) << "the file's setpos";

    auto* document = window.document();
    ASSERT_NE(document, nullptr);
    ASSERT_TRUE(document->replaceEvent(0, setpos(0, 0.0, -30.0)).ok());
    engine.getNextAudioBlock(juce::AudioSourceChannelInfo(buffer));
    EXPECT_NEAR(engine.preview()->poseHeard(0).azimuth, -30.0f, 1e-3f) << "an edit is heard";
    EXPECT_TRUE(window.keyPressedInContent(juce::KeyPress('z', juce::ModifierKeys::commandModifier, 0)));
    engine.getNextAudioBlock(juce::AudioSourceChannelInfo(buffer));
    EXPECT_NEAR(engine.preview()->poseHeard(0).azimuth, 90.0f, 1e-3f) << "and its undo";

    window.transport().pressPreview();
    EXPECT_FALSE(engine.previewOn());
    EXPECT_FALSE(engine.previewHeard());
    window.transport().pressPreview();
    EXPECT_TRUE(engine.previewHeard());

    window.transport().pressMode(StripMode::original);
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.session().playingMode() == StripMode::original; }));
    EXPECT_FALSE(engine.previewHeard()) << "the original plays plain";
    EXPECT_FALSE(window.transport().previewEnabled()) << "the button says it does not apply";
    engine.pause();
}
