// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// Tunes and the rig's sidecar (plan 11, Task 6.5): one format of truth, two write targets. Tunes
// shows the effective events (the file with the rig's sidecar over it), saves into the file only
// when there is no sidecar, and folds a sidecar into the file only on an explicit, confirmed action,
// setting the sidecar aside by a rename after a verified read-back.
#include "EventDocument.h"
#include "EventPanel.h"
#include "StemEventsFile.h"
#include "TrackEvents.h"
#include "ui/EditorSession.h"
#include "ui/MainWindow.h"
#include "ui/SaveEvents.h"
#include "ui/TransportBar.h"
#include "MessagePump.h"
#include "TinyA3mkv.h"
#include "FoldedInCache.h"

#include <a3t/Reader.h>
#include <a3t/Sidecar.h>
#include <a3t/Writer.h>

#include <gtest/gtest.h>

namespace
{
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

a3t::Event setwidth(int stem, double beat, double width, std::vector<a3t::WidthPoint> path = {})
{
    a3t::Event e;
    e.type = a3t::EventType::setwidth;
    e.stem = stem;
    e.beat = beat;
    e.width = width;
    e.widthPath = std::move(path);
    return e;
}

std::vector<a3t::Event> sorted(std::vector<a3t::Event> events)
{
    a3t::sortEvents(events);
    return events;
}

// Each event as the file holds it: pressAdd gives a Pos set a seed the format does not store.
std::vector<a3t::Event> asStored(const std::vector<a3t::Event>& events)
{
    std::vector<a3t::Event> stored;
    for (const auto& event : events)
        stored.push_back(a3t::eventFromVar(a3t::toVar(event)).value_or(event));
    return stored;
}

juce::MemoryBlock bytesOf(const juce::File& file)
{
    juce::MemoryBlock block;
    file.loadFileAsData(block);
    return block;
}

// Every name in `dir`: a lock, a temporary or a set-aside sidecar would show here (the writers keep them in the cache).
juce::StringArray namesIn(const juce::File& dir)
{
    juce::StringArray names;
    for (const auto& f : dir.findChildFiles(juce::File::findFilesAndDirectories, false))
        names.add(f.getFileName());
    names.sort(false);
    return names;
}

// The sidecar of the set in `dir` a fold moved into the cache.
juce::File setAsideIn(const juce::File& dir)
{
    const auto found = foldedincache::sidecarsFoldedFrom(dir);
    return found.size() == 1 ? found[0] : juce::File();
}

// The rig's edits: its own event list (positions with paths, a width), a corrected grid and a
// memory cue, as a3t::saveSidecar writes them for StemDeck.
const std::vector<a3t::Event> rigEvents = sorted({tiny::shot(1, 2.0), tiny::shot(0, 6.0),
                                                  setpos(2, 8.0, 30.0, {{1.0, 60.0, 10.0}, {2.0, 90.0, 20.0}}),
                                                  setwidth(3, 4.0, 90.0, {{2.0, 180.0}})});
constexpr double rigBpm = 121.0;

struct Fixture
{
    tiny::TempDir temp;
    juce::File file;
    juce::File sidecarFile;

    Fixture()
    {
        tiny::Spec spec;
        spec.events = {tiny::shot(1, 2.0)};
        file = tiny::write(temp.dir, "set", spec);
        sidecarFile = a3t::sidecarFileFor(file);
    }

    a3t::Sidecar rigSidecar() const
    {
        const auto data = a3t::openTrack(file).data;
        a3t::Sidecar sidecar;
        sidecar.basedOnUuid = data.uuid;
        sidecar.basedOnRevision = data.revision;
        sidecar.events = rigEvents;
        a3t::Analysis analysis;
        auto grid = *data.analysis.grid;
        grid.bpm = rigBpm;
        grid.corrected = true;
        analysis.grid = grid;
        sidecar.analysis = analysis;
        a3t::Cue cue;
        cue.kind = a3t::Cue::Kind::memory;
        cue.time = 1.25;
        sidecar.cues = std::vector<a3t::Cue>{cue};
        return sidecar;
    }

    void writeRigSidecar() const { ASSERT_TRUE(a3t::saveSidecar(sidecarFile, rigSidecar())); }

    std::shared_ptr<const LoadedTrack> load() const { return loadTrack(file).track; }
};

// What must not have changed: the file's and the sidecar's bytes, and the names in the folder.
struct Untouched
{
    const Fixture& f;
    juce::MemoryBlock file, sidecar;
    juce::StringArray names;

    explicit Untouched(const Fixture& fixture)
        : f(fixture), file(bytesOf(fixture.file)), sidecar(bytesOf(fixture.sidecarFile)),
          names(namesIn(fixture.temp.dir))
    {
    }

    void check(const char* when) const
    {
        EXPECT_EQ(bytesOf(f.file), file) << when << ": the file is as it was";
        EXPECT_EQ(bytesOf(f.sidecarFile), sidecar) << when << ": the sidecar is as it was";
        EXPECT_EQ(namesIn(f.temp.dir), names) << when << ": nothing added, renamed or removed";
    }
};
} // namespace

TEST(SidecarFold, LoadsFilePlusSidecarEffectiveEvents)
{
    Fixture f;
    f.writeRigSidecar();
    const auto track = f.load();
    ASSERT_NE(track, nullptr);
    EXPECT_EQ(track->events, rigEvents) << "the rig's edits are what Tunes shows";
    EXPECT_EQ(track->sidecar.state, RigSidecar::State::applied);
    EXPECT_EQ(track->sidecar.file, f.sidecarFile);
    EXPECT_TRUE(track->sidecar.note.contains("rig edits (sidecar) included")) << track->sidecar.note;
    ASSERT_TRUE(track->open.data.analysis.grid.has_value());
    EXPECT_EQ(track->open.data.analysis.grid->bpm, rigBpm) << "the grid correction too";
}

TEST(SidecarFold, TheWindowSaysTheRigEditsAreIncluded)
{
    Fixture f;
    f.writeRigSidecar();
    MainWindow window(juce::File(), f.temp.dir.getChildFile("state/library.json"));
    window.openFile(f.file);
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.session().track() != nullptr && !window.session().loading(); }));
    uitest::pumpFor(20);
    EXPECT_TRUE(window.status().contains("rig edits (sidecar) included")) << window.status();
    EXPECT_TRUE(window.transport().foldShown()) << "the fold is offered";
    ASSERT_NE(window.document(), nullptr);
    EXPECT_EQ(window.document()->events(), rigEvents);
}

TEST(SidecarFold, SavingIsRefusedWithASidecarAndSaysWhy)
{
    Fixture f;
    f.writeRigSidecar();
    const auto track = f.load();
    ASSERT_NE(track, nullptr);
    const Untouched before(f);

    auto events = track->events;
    events.push_back(setpos(0, 12.0, 45.0));
    const auto saved = saveEvents(saveBaseOf(*track), sorted(events));
    EXPECT_FALSE(saved.ok());
    EXPECT_TRUE(saved.error.contains("sidecar")) << saved.error;
    EXPECT_TRUE(saved.error.contains("Fold sidecar into file")) << "names the way out: " << saved.error;
    before.check("after a refused save");
}

TEST(SidecarFold, ARefusedSaveInTheWindowKeepsTheEditsUnsaved)
{
    Fixture f;
    f.writeRigSidecar();
    MainWindow window(juce::File(), f.temp.dir.getChildFile("state/library.json"));
    window.openFile(f.file);
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.session().track() != nullptr && !window.session().loading(); }));
    const Untouched before(f);
    window.eventPanel().pressAdd(a3t::EventType::setpos);
    ASSERT_TRUE(window.document()->dirty());
    EXPECT_FALSE(window.saveEdits());
    EXPECT_TRUE(window.document()->dirty()) << "the edits stay, not saved";
    EXPECT_TRUE(window.status().contains("sidecar")) << window.status();
    before.check("after Ctrl+S");
}

TEST(SidecarFold, SaveWithoutSidecarUnchanged)
{
    Fixture f;
    const auto track = f.load();
    ASSERT_NE(track, nullptr);
    EXPECT_EQ(track->sidecar.state, RigSidecar::State::none);
    EXPECT_TRUE(track->sidecar.note.isEmpty());
    EXPECT_EQ(track->events, std::vector<a3t::Event>{tiny::shot(1, 2.0)});

    auto events = track->events;
    events.push_back(setpos(0, 12.0, 45.0));
    const auto saved = saveEvents(saveBaseOf(*track), sorted(events));
    ASSERT_TRUE(saved.ok()) << saved.error;
    EXPECT_EQ(a3t::openTrack(f.file).data.events, sorted(events));
    EXPECT_FALSE(f.sidecarFile.exists()) << "Tunes never writes a sidecar";
}

TEST(SidecarFold, ASidecarThatAppearedSinceLoadingStopsTheSave)
{
    Fixture f;
    const auto track = f.load();
    ASSERT_NE(track, nullptr);
    f.writeRigSidecar(); // the deck wrote one meanwhile (a mirrored library)
    const Untouched before(f);
    const auto saved = saveEvents(saveBaseOf(*track), {setpos(0, 12.0, 45.0)});
    EXPECT_FALSE(saved.ok());
    EXPECT_TRUE(saved.error.contains("sidecar")) << saved.error;
    before.check("after the refused save");
}

TEST(SidecarFold, FoldWritesMergedFileAndSetsSidecarAside)
{
    Fixture f;
    f.writeRigSidecar();
    const auto track = f.load();
    ASSERT_NE(track, nullptr);
    const auto sidecarBytes = bytesOf(f.sidecarFile);
    const auto revision = a3t::openTrack(f.file).data.revision;

    auto events = track->events;
    events.push_back(setpos(0, 12.0, 45.0)); // Tunes' own edit on top of the rig's
    events = sorted(events);
    const auto folded = foldSidecar(saveBaseOf(*track), events);
    ASSERT_TRUE(folded.ok()) << folded.error;

    const auto after = a3t::openTrack(f.file);
    ASSERT_EQ(after.status, a3t::Status::ok);
    EXPECT_EQ(after.data.events, events);
    ASSERT_TRUE(after.data.analysis.grid.has_value());
    EXPECT_EQ(after.data.analysis.grid->bpm, rigBpm) << "the grid correction went into the file";
    ASSERT_EQ(after.data.cues.size(), 1u);
    EXPECT_EQ(after.data.cues[0].time, 1.25) << "the cue went into the file";
    EXPECT_EQ(after.data.revision, revision + 1);
    EXPECT_TRUE(a3t::verifyTrack(f.file).ok);
    EXPECT_EQ(folded.stamp, stampOf(f.file));

    EXPECT_FALSE(f.sidecarFile.exists()) << "the sidecar is set aside";
    const auto aside = setAsideIn(f.temp.dir);
    ASSERT_TRUE(aside.existsAsFile()) << namesIn(f.temp.dir).joinIntoString(", ");
    EXPECT_EQ(folded.setAside, aside);
    EXPECT_EQ(bytesOf(aside), sidecarBytes) << "moved, not rewritten: nothing is deleted";
    EXPECT_EQ(aside.getParentDirectory(), a3t::cacheDir().getChildFile("folded"));
    EXPECT_EQ(namesIn(f.temp.dir), juce::StringArray("set.a3mkv"))
        << "the library holds the set alone: no sidecar, no .folded-, no backup, no lock";

    const auto reopened = f.load();
    ASSERT_NE(reopened, nullptr);
    EXPECT_EQ(reopened->sidecar.state, RigSidecar::State::none) << "a set-aside sidecar is not read again";
    EXPECT_EQ(reopened->events, events);
}

TEST(SidecarFold, FoldVerifiesReadBackBeforeTouchingTheSidecar)
{
    Fixture f;
    f.writeRigSidecar();
    const auto track = f.load();
    ASSERT_NE(track, nullptr);
    std::vector<juce::String> order;
    bool sidecarInPlaceAtReadBack = false;
    FoldSteps steps;
    steps.rewrite = [&](const juce::File& file, const a3t::A3tData& data) {
        order.push_back("rewrite");
        return a3t::rewriteMetadata(file, data);
    };
    steps.readBack = [&](const juce::File& file) {
        order.push_back("readBack");
        sidecarInPlaceAtReadBack = f.sidecarFile.existsAsFile();
        return a3t::openTrack(file);
    };
    steps.setAside = [&](const juce::File& from, const juce::File& to) {
        order.push_back("setAside");
        return FoldSteps::moveIntoCache(from, to);
    };
    const auto folded = foldSidecar(saveBaseOf(*track), track->events, steps);
    ASSERT_TRUE(folded.ok()) << folded.error;
    EXPECT_EQ(order, (std::vector<juce::String>{"rewrite", "readBack", "setAside"}));
    EXPECT_TRUE(sidecarInPlaceAtReadBack);
}

TEST(SidecarFold, FoldFailureLeavesFileAndSidecarAsTheyWere)
{
    struct Case
    {
        const char* name;
        std::function<void(FoldSteps&)> inject;
    };
    const std::vector<Case> cases{
        {"the rewrite fails",
         [](FoldSteps& s) {
             s.rewrite = [](const juce::File&, const a3t::A3tData&) { return a3t::WriteResult{false, "injected"}; };
         }},
        {"the read-back gives other events",
         [](FoldSteps& s) {
             s.readBack = [](const juce::File& file) {
                 auto opened = a3t::openTrack(file);
                 opened.data.events.pop_back();
                 return opened;
             };
         }},
        {"the read-back cannot read the file",
         [](FoldSteps& s) { s.readBack = [](const juce::File&) { return a3t::OpenResult{}; }; }},
        {"the rename fails", [](FoldSteps& s) { s.setAside = [](const juce::File&, const juce::File&) { return false; }; }},
    };
    for (const auto& c : cases)
    {
        Fixture f;
        f.writeRigSidecar();
        const auto track = f.load();
        ASSERT_NE(track, nullptr);
        const Untouched before(f);
        FoldSteps steps;
        c.inject(steps);
        const auto folded = foldSidecar(saveBaseOf(*track), track->events, steps);
        EXPECT_FALSE(folded.ok()) << c.name;
        EXPECT_TRUE(folded.error.contains("as they were")) << c.name << ": " << folded.error;
        before.check(c.name);
        EXPECT_EQ(stampOf(f.file), saveBaseOf(*track).stamp) << c.name << ": a later save still matches";
    }
}

TEST(SidecarFold, FoldRefusesASidecarTheRigRewroteSinceLoading)
{
    Fixture f;
    f.writeRigSidecar();
    const auto track = f.load();
    ASSERT_NE(track, nullptr);
    auto newer = f.rigSidecar();
    newer.events->push_back(tiny::shot(2, 20.0));
    ASSERT_TRUE(a3t::saveSidecar(f.sidecarFile, newer));
    const Untouched before(f);
    const auto folded = foldSidecar(saveBaseOf(*track), track->events);
    EXPECT_FALSE(folded.ok());
    EXPECT_TRUE(folded.error.contains("changed")) << folded.error;
    before.check("after the refused fold");
}

namespace
{
void expectNeverTouched(Fixture& f, const juce::String& noteWords)
{
    const auto track = f.load();
    ASSERT_NE(track, nullptr);
    EXPECT_EQ(track->sidecar.state, RigSidecar::State::untouched);
    EXPECT_TRUE(track->sidecar.note.contains(noteWords)) << track->sidecar.note;
    EXPECT_TRUE(track->sidecar.note.contains("not saved")) << track->sidecar.note;
    EXPECT_EQ(track->events, std::vector<a3t::Event>{tiny::shot(1, 2.0)}) << "the file's own events";
    const Untouched before(f);

    const auto saved = saveEvents(saveBaseOf(*track), {setpos(0, 12.0, 45.0)});
    EXPECT_FALSE(saved.ok());
    EXPECT_TRUE(saved.error.contains(noteWords)) << saved.error;
    const auto folded = foldSidecar(saveBaseOf(*track), {setpos(0, 12.0, 45.0)});
    EXPECT_FALSE(folded.ok());
    EXPECT_TRUE(folded.error.contains(noteWords)) << folded.error;
    before.check("after save and fold");
}
} // namespace

TEST(SidecarFold, DamagedSidecarIsNeverTouched)
{
    Fixture f;
    ASSERT_TRUE(f.sidecarFile.replaceWithText("{ \"version\": 2, \"events\": [ broken"));
    expectNeverTouched(f, "damaged");
}

TEST(SidecarFold, NewerSidecarIsNeverTouched)
{
    Fixture f;
    ASSERT_TRUE(f.sidecarFile.replaceWithText("{ \"version\": 99 }"));
    expectNeverTouched(f, "newer");
}

TEST(SidecarFold, ForeignSidecarIsNeverTouched)
{
    Fixture f;
    auto sidecar = f.rigSidecar();
    sidecar.basedOnUuid = a3t::newUuid();
    ASSERT_TRUE(a3t::saveSidecar(f.sidecarFile, sidecar));
    expectNeverTouched(f, "another track");
}

TEST(SidecarFold, AnOldShotsOnlySidecarIsNeverTouched)
{
    Fixture f;
    // StemDeck's v1 events file under the sidecar's name: shots only, no uuid.
    stemevents::Event press;
    press.stem = 0;
    press.beat = 4.0;
    stemevents::EventList list;
    list.add(press);
    ASSERT_TRUE(stemevents::save(f.sidecarFile, list));
    expectNeverTouched(f, "v1");
}

TEST(SidecarFold, FoldNeedsConfirmation)
{
    Fixture f;
    f.writeRigSidecar();
    MainWindow window(juce::File(), f.temp.dir.getChildFile("state/library.json"));
    juce::String question;
    bool answer = false;
    int asked = 0;
    window.askToFold = [&](const juce::String& text, std::function<void(bool)> reply) {
        ++asked;
        question = text;
        reply(answer);
    };
    window.openFile(f.file);
    ASSERT_TRUE(uitest::pumpUntil([&] { return window.session().track() != nullptr && !window.session().loading(); }));
    window.eventPanel().pressAdd(a3t::EventType::setpos);
    const auto shown = asStored(window.document()->events());
    const Untouched before(f);

    window.transport().pressFold();
    EXPECT_EQ(asked, 1);
    for (const auto* words : {"events", "grid", "cue", "set aside", "nothing is deleted", ".folded-"})
        EXPECT_TRUE(question.contains(words)) << words << " in: " << question;
    before.check("after a cancelled fold");
    EXPECT_TRUE(window.document()->dirty());

    answer = true;
    window.transport().pressFold();
    EXPECT_EQ(asked, 2);
    EXPECT_EQ(a3t::openTrack(f.file).data.events, shown) << "what the window shows went into the file";
    EXPECT_FALSE(f.sidecarFile.exists());
    EXPECT_TRUE(setAsideIn(f.temp.dir).existsAsFile());
    EXPECT_FALSE(window.document()->dirty());
    EXPECT_FALSE(window.transport().foldShown()) << "nothing left to fold";
    EXPECT_FALSE(window.status().contains("rig edits (sidecar) included")) << window.status();
    EXPECT_TRUE(window.status().contains("set aside")) << window.status();

    // Now the file is the truth: an undo and a plain save go into it.
    ASSERT_TRUE(window.keyPressedInContent(juce::KeyPress('z', juce::ModifierKeys::commandModifier, 0)));
    EXPECT_TRUE(window.saveEdits()) << window.status();
    EXPECT_EQ(a3t::openTrack(f.file).data.events, rigEvents);
}

TEST(SidecarFold, TunesSeesWhatTheDeckWroteRoundTrip)
{
    Fixture f;
    TrackEvents::Motion motion{[] {}, [](const std::vector<stemevents::Event>&) {},
                               [](const a3tadapter::PositionTable&) {}, [](const a3tadapter::WidthTable&) {}};
    TrackEvents deck(motion);
    deck.load(f.file);
    const auto edit = [&deck](a3t::Event event, double now) {
        return deck.changeDocument([&event](EventDocument& doc) { return doc.insertEvent(event).ok(); }, now);
    };
    ASSERT_TRUE(edit(setpos(2, 8.0, -30.0, {{1.0, 60.0, 10.0}, {2.5, 170.0, -20.0}}), 1.0));
    ASSERT_TRUE(edit(setwidth(3, 4.0, 300.0, {{2.0, 45.0}, {3.0, 360.0}}), 2.0));
    ASSERT_TRUE(edit(setpos(0, 16.0, 10.0), 3.0));
    deck.flush();
    ASSERT_TRUE(f.sidecarFile.existsAsFile()) << "the deck wrote its sidecar";

    const auto track = f.load();
    ASSERT_NE(track, nullptr);
    EXPECT_EQ(track->sidecar.state, RigSidecar::State::applied);
    EXPECT_EQ(track->events, deck.document().events()) << "Tunes sees exactly what the deck holds";
}
