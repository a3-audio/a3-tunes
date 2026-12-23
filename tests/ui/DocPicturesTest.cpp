// Writes the pictures of the A3 Tunes user documentation (a3-doc) from a sandbox: the editor's STEM, GRID, CUE, 3D and
// TAGS pages, the tag editor and the library with a tag filter.
// Every set is made here: invented artists and titles, synthetic music (kick, hats, snare, bass,
// chords, a voice) with a structure (intro, groove, breakdown, build-up, drop) so the waveforms,
// the analysis and the rules' 3D events look like a real track's. Nothing outside a temp folder.
#include "ui/DeckEngine.h"
#include "ui/DeckHeader.h"
#include "ui/EditorSession.h"
#include "ui/EventTile.h"
#include "ui/HotCuePads.h"
#include "ui/TrackPages.h"
#include "ui/LibraryColumns.h"
#include "ui/LibraryDivider.h"
#include "ui/LibraryList.h"
#include "ui/MainWindow.h"
#include "ui/OriginalOnlyBar.h"
#include "ui/SeparationQueue.h"
#include "ui/Settings.h"
#include "ui/TabBar.h"
#include "ui/WaveformStrip.h"
#include "DeckPlay.h"
#include "MessagePump.h"
#include "SeparationTestKit.h"
#include "SpeakerFixtures.h"
#include "TinyA3mkv.h"
#include "ui/SettingsWindow.h"

#include <AddWaveform.h>
#include <AnalyzeFinish.h>
#include <AnalyzeResult.h>
#include <AnalyzeStore.h>
#include <EventDocument.h>
#include <FoldSidecar.h>
#include <SeparationServer.h>
#include <SeparationToken.h>

#include <a3t/Writer.h>

#include <gtest/gtest.h>

#include <atomic>
#include <cmath>
#include <cstdio>

namespace
{
constexpr int blockSize = 256;
constexpr double rate = 44100.0;
const juce::String serverToken = "sep-DocPictures-0000";

enum Part : unsigned
{
    kick = 1u,
    hats = 2u,
    snare = 4u,
    roll = 8u,
    bass = 16u,
    stabs = 32u,
    pad = 64u,
    riser = 128u,
    vox = 256u,
    chops = 512u
};

struct Section
{
    int bars;
    unsigned parts;
};

struct Song
{
    juce::String file, title, artist, genre, camelot, musical;
    double bpm = 126.0, firstBeat = 0.25, rootHz = 55.0;
    unsigned seed = 1;
    std::vector<Section> sections;
    juce::StringArray myTags;

    int bars() const
    {
        int n = 0;
        for (const auto& s : sections)
            n += s.bars;
        return n;
    }
    double spb() const { return 60.0 / bpm; }
    double seconds() const { return firstBeat + bars() * 4 * spb() + 1.0; }
    // The section bar `bar` is in: its index, its first bar.
    std::pair<int, int> sectionOf(int bar) const
    {
        int start = 0;
        for (int i = 0; i < (int)sections.size(); ++i)
        {
            if (bar < start + sections[(size_t)i].bars)
                return {i, start};
            start += sections[(size_t)i].bars;
        }
        return {-1, start};
    }
};

float noise(juce::int64 i, unsigned seed)
{
    auto x = (std::uint32_t)(i * 2654435761u) ^ (seed * 0x9E3779B9u);
    x ^= x >> 13;
    x *= 0x5bd1e995u;
    x ^= x >> 15;
    return (float)((x & 0xffffffu) / 8388608.0 - 1.0);
}

std::uint32_t hash(int n, unsigned seed)
{
    auto x = (std::uint32_t)n * 0x27d4eb2du + seed * 0x165667b1u;
    x ^= x >> 15;
    x *= 0x85ebca6bu;
    x ^= x >> 13;
    return x;
}

constexpr double twoPi = 2.0 * 3.14159265358979323846;

// Stem 1 drums, 2 bass, 3 other, 4 vocals; 0 the original (their sum).
float stemSample(const Song& song, int stem, int channel, juce::int64 i)
{
    const double t = (double)i / rate;
    const double spb = song.spb();
    const double bp = (t - song.firstBeat) / spb;
    if (bp < 0.0)
        return 0.0f;
    const int bar = (int)std::floor(bp / 4.0);
    const auto [section, sectionStart] = song.sectionOf(bar);
    if (section < 0)
        return 0.0f;
    const auto& sec = song.sections[(size_t)section];
    const unsigned parts = sec.parts;
    const double progress = (bp / 4.0 - sectionStart) / sec.bars; // 0..1 through the section
    const int beat = (int)std::floor(bp);
    const double tb = (bp - beat) * spb; // since the beat
    const int beatInBar = beat % 4;
    const double t8 = std::fmod(bp + 0.5, 1.0) * spb; // since the offbeat 8th
    const int chordStep = (bar / 2) % 4;
    const double chordSemis[] = {0.0, -4.0, 3.0, -2.0};
    const double root = song.rootHz * std::pow(2.0, chordSemis[chordStep] / 12.0);
    double v = 0.0;

    if (stem == 1)
    {
        if (parts & kick)
        {
            const double ph = twoPi * (45.0 * tb + (110.0 / 35.0) * (1.0 - std::exp(-35.0 * tb)));
            v += 0.85 * std::sin(ph) * std::exp(-tb * 6.0);
        }
        if ((parts & snare) && (beatInBar % 2 == 1))
            v += 0.4 * noise(i, song.seed + 7) * std::exp(-tb * 16.0) + 0.3 * std::sin(twoPi * 190.0 * tb) * std::exp(-tb * 22.0);
        if (parts & roll)
        {
            const int div = progress < 0.5 ? 1 : progress < 0.75 ? 2 : 4;
            const double ts = std::fmod(bp * div, 1.0) * spb / div;
            v += (0.2 + 0.5 * progress) * noise(i, song.seed + 11) * std::exp(-ts * 35.0);
        }
        if (parts & hats)
        {
            const double h = 0.5 * (noise(i, song.seed) - noise(i - 1, song.seed));
            const bool sparse = !(parts & kick) && (beat % 2 == 1);
            if (!sparse)
                v += 0.25 * h * std::exp(-t8 * 45.0) * (channel == 0 ? 1.0 : 0.8);
            if (parts & chops)
            {
                const double t16 = std::fmod(bp * 4.0, 1.0) * spb / 4.0;
                v += 0.1 * h * std::exp(-t16 * 80.0) * (channel == 0 ? 0.8 : 1.0);
            }
        }
    }
    else if (stem == 2)
    {
        if (parts & bass)
        {
            const double pattern[] = {0, 0, 7, 5, 0, 3, 0, 10};
            const double f = root * std::pow(2.0, pattern[beat % 8] / 12.0);
            double wave = 0.0;
            for (int k = 1; k <= 4; ++k)
                wave += std::sin(twoPi * k * f * t) / k;
            double env;
            if (parts & pad) // held under the breakdown
                env = 0.55 * (0.7 + 0.3 * std::sin(twoPi * bp / 8.0));
            else
            {
                const double t8b = std::fmod(bp * 2.0, 1.0) * spb / 2.0;
                env = (1.0 - std::exp(-t8b * 200.0)) * std::exp(-t8b * 5.0);
            }
            v += 0.5 * env * wave;
        }
    }
    else if (stem == 3)
    {
        const double chord[] = {1.0, std::pow(2.0, 3.0 / 12.0), std::pow(2.0, 7.0 / 12.0), 2.0};
        if (parts & stabs)
        {
            double s = 0.0;
            for (const auto m : chord)
                s += std::sin(twoPi * root * 4.0 * m * t);
            v += 0.16 * s * std::exp(-t8 * 9.0) * (0.85 + 0.15 * (channel == 0 ? 1 : -1) * std::sin(twoPi * t / 7.0));
        }
        if (parts & pad)
        {
            double s = 0.0;
            for (const auto m : chord)
                s += std::sin(twoPi * root * 2.0 * m * t * (1.0 + (channel == 0 ? 0.002 : -0.002)));
            const double swell = 0.5 + 0.5 * std::sin(twoPi * (bp / 16.0) - 1.5);
            v += 0.12 * s * (0.35 + 0.65 * swell);
        }
        if (parts & riser)
        {
            const double len = sec.bars * 4 * spb;
            const double ph = twoPi * 260.0 * len * (std::pow(2.0, 3.0 * progress) - 1.0) / (3.0 * std::log(2.0));
            v += (0.04 + 0.35 * progress) * std::sin(ph) + 0.12 * progress * noise(i, song.seed + 3);
        }
    }
    else if (stem == 4)
    {
        const double melody[] = {12, 15, 17, 15, 12, 10, 12, 7};
        const int eighth = (int)std::floor(bp * 2.0);
        const double f = song.rootHz * 8.0 * std::pow(2.0, melody[eighth % 8] / 12.0) * (1.0 + 0.006 * std::sin(twoPi * 5.5 * t));
        const double ph = twoPi * f * t;
        const double voice = std::sin(ph) + 0.5 * std::sin(2.0 * ph) + 0.3 * std::sin(3.0 * ph);
        if ((parts & vox) && (bar % 4) < 2 && hash(eighth, song.seed) % 5 != 0)
        {
            const double e8 = std::fmod(bp * 2.0, 1.0);
            const double env = std::pow(std::sin(3.14159265 * e8), 2.0);
            v += 0.22 * env * voice;
        }
        if ((parts & chops) && hash((int)std::floor(bp * 4.0), song.seed + 5) % 3 == 0)
        {
            const double e16 = std::fmod(bp * 4.0, 1.0);
            if (e16 < 0.6)
                v += 0.22 * std::sin(3.14159265 * e16 / 0.6) * voice;
        }
    }
    return (float)v;
}

float originalSample(const Song& song, int channel, juce::int64 i)
{
    double sum = 0.0;
    for (int s = 1; s <= 4; ++s)
        sum += stemSample(song, s, channel, i);
    return (float)std::tanh(0.6 * sum);
}

analyze::Result analysisOf(const Song& song)
{
    analyze::Result r;
    r.analyzer.name = "a3-analyze";
    r.analyzer.version = "1";
    r.bpm = song.bpm;
    r.tempoConfidence = 0.93;
    const double spb = song.spb();
    const auto ms = [](double seconds) { return std::round(seconds * 1000.0) / 1000.0; };
    for (int b = 0; b < song.bars() * 4; ++b)
    {
        r.beats.push_back(ms(song.firstBeat + b * spb));
        if (b % 4 == 0)
            r.downbeats.push_back(ms(song.firstBeat + b * spb));
    }
    const auto at = [&](int bar) { return ms(song.firstBeat + bar * 4 * spb); };
    int start = 0;
    for (const auto& s : song.sections)
    {
        const auto add = [&](analyze::EventKind kind, int from, int to) {
            analyze::Event e;
            e.kind = kind;
            e.start = at(from);
            e.end = at(to);
            e.startBar = from;
            e.endBar = to;
            e.confidence = 0.9;
            r.events.push_back(e);
        };
        if (s.parts & riser)
        {
            add(analyze::EventKind::buildUp, start, start + s.bars);
            add(analyze::EventKind::roll, start + s.bars - 2, start + s.bars);
        }
        else if ((s.parts & pad) && !(s.parts & kick))
            add(analyze::EventKind::breakdown, start, start + s.bars);
        else if (s.parts & chops)
            add(analyze::EventKind::drop, start, start + s.bars);
        if (s.parts & (vox | chops | pad))
        {
            analyze::Cue c;
            c.time = at(start);
            c.bar = start;
            c.confidence = 0.8;
            r.cues.push_back(c);
        }
        start += s.bars;
    }
    std::sort(r.events.begin(), r.events.end(), [](const auto& a, const auto& b) { return a.start < b.start; });
    return r;
}

// Writes the set with its waveform and analysis, and lets rules v5 make its 3D events (into its sidecar).
juce::File writeSet(const juce::File& dir, const Song& song)
{
    const auto sources = dir.getParentDirectory().getChildFile("sources-" + juce::Uuid().toString());
    sources.createDirectory();
    a3t::WriteRequest request;
    testaudio::Format format;
    for (int track = 0; track <= 4; ++track)
    {
        const auto file = sources.getChildFile("track" + juce::String(track) + ".flac");
        const bool written = testaudio::write(file, song.seconds(), format, [&song, track](int c, juce::int64 i) {
            return track == 0 ? originalSample(song, c, i) : stemSample(song, track, c, i);
        });
        EXPECT_TRUE(written) << file.getFullPathName();
        if (track == 0)
            request.original = file;
        else
            request.stems.push_back(file);
    }
    request.data.uuid = a3t::newUuid();
    request.data.track.title = song.title;
    request.data.track.artist = song.artist;
    request.data.track.genre = song.genre;
    request.data.track.year = 2026;
    request.data.track.myTags = song.myTags;
    const juce::StringArray labels{"Drums", "Bass", "Other", "Vocals"};
    for (int s = 0; s < 4; ++s)
        request.data.stems[(size_t)s].label = labels[s];
    a3t::StemSource source;
    source.method = a3t::separatorMethod;
    request.data.stemSource = source;
    a3t::Grid grid;
    grid.bpm = song.bpm;
    grid.firstBeat = song.firstBeat;
    request.data.analysis.grid = grid;
    request.data.analysis.bpm = song.bpm;
    a3t::Key key;
    key.camelot = song.camelot;
    key.musical = song.musical;
    key.confidence = 0.8;
    request.data.analysis.key = key;
    request.output = dir.getChildFile(song.file + ".a3mkv");
    const auto result = a3t::writeTrack(request);
    sources.deleteRecursively();
    EXPECT_TRUE(result.ok) << result.error;
    if (!result.ok)
        return {};
    const auto waveform = addWaveformToFile(request.output, 150, false, [] { return false; });
    EXPECT_EQ((int)waveform.outcome, (int)WaveformOutcome::added) << waveform.detail;
    EXPECT_EQ(analyzestore::store(request.output, analysisOf(song)), juce::String());
    const auto check = analyzefinish::checkEvents(request.output, [] { return false; });
    std::printf("[ pictures ] %s: %s\n", song.file.toRawUTF8(), check.status(false).toRawUTF8());
    const auto folded = fold::foldSet(request.output);
    std::printf("[ pictures ] %s: fold %s\n", song.file.toRawUTF8(), folded.text.toRawUTF8());
    // The fold renames the sidecar aside: nothing of it may stay beside the set.
    for (const auto& aside : dir.findChildFiles(juce::File::findFiles, false, song.file + ".a3events.json.folded-*"))
        aside.deleteFile();
    return request.output;
}

juce::File writeWav(const juce::File& file, const Song& song)
{
    testaudio::Format format;
    format.flac = false;
    format.bits = 16;
    EXPECT_TRUE(testaudio::write(file, song.seconds(), format, [&song](int c, juce::int64 i) { return originalSample(song, c, i); }));
    return file;
}

const std::vector<Section> layoutA{{8, kick | hats},
                                   {8, kick | hats | bass},
                                   {16, kick | hats | snare | bass | stabs | vox},
                                   {8, hats | pad | vox | bass},
                                   {8, kick | hats | roll | riser},
                                   {16, kick | hats | snare | bass | stabs | vox | chops},
                                   {8, hats | bass | pad},
                                   {16, kick | hats | snare | bass | stabs | vox},
                                   {8, kick | hats}};
const std::vector<Section> layoutB{{16, kick | hats | bass},
                                   {16, kick | hats | snare | bass | stabs},
                                   {8, pad | vox},
                                   {8, hats | roll | riser},
                                   {16, kick | hats | snare | bass | stabs | vox | chops},
                                   {8, hats | pad | bass},
                                   {16, kick | hats | snare | bass | stabs | vox},
                                   {8, kick | hats}};

Song song(const char* file, const char* artist, const char* title, const char* genre, double bpm, double root,
          const char* camelot, const char* musical, unsigned seed, const std::vector<Section>& layout)
{
    Song s;
    s.file = file;
    s.artist = artist;
    s.title = title;
    s.genre = genre;
    s.bpm = bpm;
    s.rootHz = root;
    s.camelot = camelot;
    s.musical = musical;
    s.seed = seed;
    s.sections = layout;
    return s;
}

juce::FileDragAndDropTarget* dropTargetAbove(juce::Component& component)
{
    for (auto* c = &component; c != nullptr; c = c->getParentComponent())
        if (auto* target = dynamic_cast<juce::FileDragAndDropTarget*>(c))
            return target;
    return nullptr;
}

struct Sandbox
{
    tiny::TempDir temp;
    juce::File home = temp.dir.getChildFile("home");
    juce::File music = temp.dir.getChildFile("Music");
    juce::File drops = temp.dir.getChildFile("Downloads");
    juce::File work = temp.dir.getChildFile("work");
    juce::File index = home.getChildFile(".local/share/a3-tunes/library.json");
    std::unique_ptr<SimSeparationService> sim =
        std::make_unique<SimSeparationService>(serverToken.toStdString(), separationkit::stems(), 1 << 20);
    separationkit::FakeClock clock;
    std::atomic<bool> polling{false}, release{false};
    std::unique_ptr<MainWindow> window;
    juce::String folder;

    Sandbox()
    {
        home.createDirectory();
        music.createDirectory();
        drops.createDirectory();
        work.createDirectory();
        juce::String stored, problem;
        EXPECT_TRUE(saveSeparationEndpoint(home, "https://sep.example.org", stored, problem)) << problem;
        EXPECT_TRUE(saveSeparationToken(home, {serverToken}, problem)) << problem;
        sim->pollsRunning = 1000000;
        sim->before = [this](const SimRequest& request, int) -> std::optional<SimResponse> {
            if (request.method == "GET" && request.path.rfind("/v1/jobs/", 0) == 0
                && request.path.find("/stems/") == std::string::npos)
            {
                polling = true;
                for (int waited = 0; !release.load() && waited < 900000; waited += 2)
                    juce::Thread::sleep(2);
            }
            return std::nullopt;
        };
    }

    ~Sandbox()
    {
        release = true;
        close();
    }

    void close()
    {
        if (window == nullptr)
            return;
        for (int d = 0; d < DeckEngine::decks; ++d)
            player(d).pause();
        release = true;
        window.reset();
        uitest::pumpFor(50);
    }

    MainWindow& open()
    {
        SettingsPlace place;
        place.folder = settingsFolderIn(home);
        place.token.home = home;
        place.token.makeClient = [this](const ServiceEndpoint& endpoint) -> std::unique_ptr<SeparationClient> {
            return std::make_unique<separationkit::SimClient>(*sim, endpoint, clock.timing(0));
        };
        place.workRoot = work;
        window = std::make_unique<MainWindow>(music, index, place);
        window->askNotice = [](const juce::String&, std::function<void(bool)> reply) { reply(true); };
        window->askToQueue = [](const juce::String&, std::function<void(bool)> reply) { reply(true); };
        window->askAboutUnsaved = [](std::function<void(MainWindow::UnsavedChoice)> reply) {
            reply(MainWindow::UnsavedChoice::discard);
        };
        deckplay::prepare(session(), blockSize);
        EXPECT_TRUE(uitest::pumpUntil([&] { return !window->scanning() && window->library().rowCount() > 0; }, 60000));
        return *window;
    }

    EditorSession& session() { return window->session(); }
    StemDeckPlayer& player(int deck) { return session().decks().deck(deck).player(); }

    bool loads(int deck, const juce::File& file)
    {
        window->openFileInto(deck, file);
        return uitest::pumpUntil(
            [&] {
                const auto track = session().trackOf(deck);
                return track != nullptr && track->file == file && !session().loading() && player(deck).isReady();
            },
            120000);
    }

    void play(double seconds)
    {
        juce::AudioBuffer<float> buffer(2, blockSize);
        const auto count = (int)(seconds * rate / blockSize);
        for (int b = 0; b < count; ++b)
        {
            session().decks().getNextAudioBlock(juce::AudioSourceChannelInfo(buffer));
            if (b % 16 == 0)
                uitest::pumpFor(1);
        }
        window->refreshTransport();
        uitest::pumpFor(60);
    }

    void picture(const juce::String& name)
    {
        auto* content = window->getContentComponent();
        const auto image = content->createComponentSnapshot(content->getLocalBounds());
        const auto out = juce::File(folder).getChildFile(name);
        out.deleteFile();
        juce::FileOutputStream stream(out);
        ASSERT_TRUE(stream.openedOk());
        EXPECT_TRUE(juce::PNGImageFormat().writeImageToStream(image, stream));
    }

    // Each picture at a laptop, a large and a portrait size.
    void pictures(const juce::String& name, const std::vector<juce::Point<int>>& sizes, const std::function<void()>& settle = {})
    {
        for (const auto size : sizes)
        {
            window->setSize(size.x, size.y);
            if (settle)
                settle();
            uitest::pumpFor(150);
            window->refreshTransport();
            uitest::pumpFor(50);
            picture(name + "-" + juce::String(size.x) + "x" + juce::String(size.y) + ".png");
        }
    }
};
} // namespace


namespace
{
Song tagged(Song s, std::initializer_list<const char*> words)
{
    for (const auto* w : words)
        s.myTags.add(w);
    return s;
}
} // namespace

TEST(DocPictures, EditorAndTagPages)
{
    // Not a check: only with A3TUNES_TEST_PICTURES naming a folder, so the normal suite writes no files.
    const auto folder = juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_PICTURES", {});
    if (folder.isEmpty())
        GTEST_SKIP() << "A3TUNES_TEST_PICTURES is not set";
    Sandbox box;
    box.folder = folder;
    ASSERT_TRUE(juce::File(box.folder).createDirectory());

    const auto a = tagged(song("glasshouse-echo", "Ilka Morrow", "Glasshouse Echo", "Tech House", 126.0, 55.0, "8A", "Am", 11, layoutA),
                          {"Tech House", "Bassline", "Vocal", "Peak"});
    const auto b = tagged(song("tidal-lanterns", "Selvane Drift", "Tidal Lanterns", "Melodic Techno", 124.0, 49.0, "6A", "Gm", 23, layoutB),
                          {"Techno", "Melodic", "Pads", "Build"});
    const Song more[] = {
        tagged(song("low-orbit", "Okto Fennick", "Low Orbit", "Techno", 130.0, 46.25, "5A", "Cm", 31, layoutB), {"Techno", "Percussion", "Peak"}),
        tagged(song("copper-sky", "Marlo Veyra", "Copper Sky", "Deep House", 122.0, 61.74, "10A", "Bm", 41, layoutA), {"Deep House", "Vocal", "Warm-up"}),
        tagged(song("nightline-dub", "Juna Kestrel", "Nightline (Dub)", "Dub Techno", 125.0, 51.91, "1A", "Abm", 53, layoutB), {"Dub", "Techno", "Chill"}),
        tagged(song("paper-satellites", "Brasko & Lume", "Paper Satellites", "Progressive House", 123.0, 58.27, "11A", "F#m", 67, layoutA), {"House", "Arp", "Build"}),
        tagged(song("salt-and-static", "Teodor Quill", "Salt and Static", "Minimal", 127.0, 55.0, "8A", "Am", 71, layoutB), {"Minimal", "Bassline", "Peak"}),
        tagged(song("mirror-ferry", "Anouk Sorrel", "Mirror Ferry", "Melodic House", 121.0, 49.0, "6A", "Gm", 73, layoutA), {"Melodic", "House", "Sunset"}),
        tagged(song("hollow-signal", "Kairo Benn", "Hollow Signal", "Techno", 132.0, 51.91, "1A", "Abm", 83, layoutB), {"Techno", "Acid line", "Peak"}),
        tagged(song("velvet-index", "Lissy Arkwright", "Velvet Index", "Deep House", 120.0, 58.27, "11A", "F#m", 89, layoutA), {"Deep House", "Strings", "Lounge"}),
    };
    const auto fileA = writeSet(box.music, a);
    const auto fileB = writeSet(box.music, b);
    for (const auto& s : more)
        writeSet(box.music, s);

    auto& window = box.open();
    window.library().sortBy(LibraryList::artist, true);
    window.library().setShownColumns({librarycolumns::title, librarycolumns::artist, librarycolumns::bpm, librarycolumns::key,
                                      librarycolumns::length, librarycolumns::genre, librarycolumns::status});
    ASSERT_TRUE(box.loads(0, fileA));
    ASSERT_TRUE(box.loads(1, fileB));
    const auto barAt = [](const Song& s, double bar) { return s.firstBeat + bar * 4.0 * s.spb(); };
    const juce::Point<int> size{1440, 900};
    const auto shot = [&](const juce::String& page, const std::function<void()>& settle = {}) {
        box.pictures("a3tunes-" + page, {size}, settle);
    };
    window.selectDeck(1);
    box.player(1).setPosition(barAt(b, 66.0));
    window.selectDeck(0);

    // Hot cues on deck A: three earlier ones and three inside the bars 45-53 the CUE page shows around the playhead (bar 47).
    window.tabBar().select(tabs::Tab::play);
    int pad = 0;
    for (const double bar : {8.0, 24.0, 40.0, 46.0, 49.0, 52.0})
    {
        box.player(0).setPosition(barAt(a, bar));
        box.play(0.02);
        window.hotCuePads(0).pressPad(pad++);
        uitest::pumpFor(30);
    }
    int cuesSet = 0;
    for (int p = 0; p < HotCues::pads; ++p)
        cuesSet += window.hotCues(0).isSet(p);
    std::printf("[ pictures ] hot cues set on deck A: %d\n", cuesSet);
    ASSERT_GT(cuesSet, 3);
    box.player(0).setPosition(barAt(a, 47.0));
    box.play(0.05);

    // STEM, with the second stem selected.
    window.tabBar().select(tabs::Sub::stem);
    window.trackPages().stemPage().selectStem(1);
    shot("stem");

    // GRID.
    window.tabBar().select(tabs::Sub::grid);
    shot("grid", [&] { box.play(0.02); });

    // CUE, the second pad selected.
    window.tabBar().select(tabs::Sub::cue);
    window.trackPages().cuePage().select(4);
    shot("cue");

    // 3D, as the homepage's step 3.
    window.tabBar().select(tabs::Sub::threeD);
    box.player(0).setPosition(barAt(a, 50.0));
    box.play(0.05);
    auto& strip = window.strip();
    strip.setSpanSeconds(24.0 * 4.0 * a.spb());
    box.play(0.05);
    auto* document = window.document();
    ASSERT_NE(document, nullptr);
    const double centreBeat = 50.0 * 4.0;
    std::vector<int> near;
    for (int i = 0; i < (int)document->events().size(); ++i)
    {
        const auto& e = document->events()[(size_t)i];
        if (e.type == a3t::EventType::shot && std::abs(e.beat - centreBeat) < 36.0)
            near.push_back(i);
    }
    std::vector<int> chosen;
    if (!near.empty())
        for (const auto k : {near.size() / 6, near.size() / 2, near.size() * 5 / 6})
            if (std::find(chosen.begin(), chosen.end(), near[k]) == chosen.end())
                chosen.push_back(near[k]);
    for (const auto index : chosen)
    {
        const auto e = document->events()[(size_t)index];
        const auto seconds = a.firstBeat + (e.beat + 0.5) * a.spb();
        for (const auto row : {e.stem, e.stem - 1})
        {
            if (row < 0 || row >= strip.rowCount())
                continue;
            strip.clickAt({strip.xForSeconds(seconds), strip.rowArea(row).toFloat().getCentreY()});
            uitest::pumpFor(50);
            if (document->selected() == index)
            {
                window.eventTile().goodKey().triggerClick();
                uitest::pumpFor(80);
                break;
            }
        }
    }
    box.player(0).setPosition(barAt(a, 50.0));
    box.play(0.05);
    shot("3d", [&] {
        strip.setSpanSeconds(24.0 * 4.0 * a.spb());
        box.play(0.02);
    });

    // TAGS: deck A's track with its tags set.
    window.tabBar().select(tabs::Sub::tags);
    shot("tags");

    // The tag editor, opened by its key on the TAGS page.
    window.trackPages().tagsPage().editTagsKey().triggerClick();
    uitest::pumpFor(100);
    ASSERT_TRUE(window.trackPages().tagEditor().isOpen());
    shot("tag-editor");
    window.trackPages().closeTagEditor();

    // The library with a tag filter: Techno or House, and Peak.
    window.tabBar().select(tabs::Tab::play);
    window.showStatus({}); // the tag editor's hint stays on the status line otherwise
    window.library().setView(LibraryList::View::tags);
    for (const auto* tag : {"Techno", "House", "Peak"})
        window.library().toggleTag(tag);
    shot("library-tags", [&] { window.libraryDivider().onDrag(window.getHeight() * 38 / 100); });
    window.library().clearTags();
    box.close();
}

// The library's strip with AUTO-DJ off and on, the next row's badge, a mix and a wait (not in the docs yet: to look at).
TEST(DocPictures, AutoDj)
{
    const auto folder = juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_PICTURES", {});
    if (folder.isEmpty())
        GTEST_SKIP() << "A3TUNES_TEST_PICTURES is not set";
    Sandbox box;
    box.folder = folder;
    juce::File(folder).createDirectory();
    const std::vector<Section> parts{{4, kick | hats}, {8, kick | hats | snare | bass | stabs}, {4, kick | hats}};
    const std::vector<Song> songs{
        song("copper-sky", "Marlo Veyra", "Copper Sky", "Deep House", 122.0, 61.74, "10A", "Bm", 41, parts),
        song("glasshouse-echo", "Ilka Morrow", "Glasshouse Echo", "Tech House", 126.0, 55.0, "8A", "Am", 11, parts),
        song("low-orbit", "Okto Fennick", "Low Orbit", "Techno", 130.0, 46.25, "5A", "Cm", 31, parts),
        song("tidal-lanterns", "Selvane Drift", "Tidal Lanterns", "Melodic Techno", 124.0, 49.0, "6A", "Gm", 23, parts)};
    std::vector<juce::File> files;
    for (const auto& s : songs)
        files.push_back(writeSet(box.music, s));
    auto& window = box.open();
    auto& library = window.library();
    library.sortBy(LibraryList::title, true);
    window.tabBar().select(tabs::Tab::play);
    auto& deckA = box.player(0);
    auto& deckB = box.player(1);
    ASSERT_TRUE(box.loads(0, files[0]));
    const std::vector<juce::Point<int>> sizes{{1366, 768}, {1920, 1080}};
    box.pictures("autodj-off", sizes);

    juce::AudioBuffer<float> buffer(2, blockSize);
    const auto playUntil = [&](const std::function<bool()>& done) {
        return uitest::pumpUntil(
            [&] {
                for (int b = 0; b < 4; ++b)
                    window.session().decks().getNextAudioBlock(juce::AudioSourceChannelInfo(buffer));
                return done();
            },
            60000);
    };
    deckA.play();
    library.autoDjKey().onClick();
    ASSERT_TRUE(playUntil([&] { return deckA.getPosition() > 2.0; }));
    box.pictures("autodj-on", sizes);
    ASSERT_TRUE(playUntil([&] { return library.autoDjKey().getButtonText() == "MIX 40 %"; }));
    box.pictures("autodj-mix", sizes);
    ASSERT_TRUE(playUntil([&] { return deckB.isPlaying() && !deckA.isPlaying(); }));
    window.deckHeader(1).onPlay();
    uitest::pumpFor(200);
    box.pictures("autodj-holds", sizes);
    library.autoDjKey().onClick();
}
