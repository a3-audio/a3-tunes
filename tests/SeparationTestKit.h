// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// What the separation client tests share: real 24-bit FLAC stems and track, a clock that waits no
// real time, and a run of the client against a SimSeparationService with everything it said recorded.
#pragma once

#include "SeparationService.h"
#include "SimSeparationService.h"
#include "TestAudio.h"

#include <gtest/gtest.h>

#include <memory>

namespace separationkit
{
inline const juce::String token = "sep-KitTokenValue-5e7d1f0a";
inline const std::string base = "http://sep.test";

// Four 24-bit stereo FLAC stems of the test groove, made once per test binary.
inline const std::array<SimStem, 4>& stems()
{
    static const auto made = [] {
        std::array<SimStem, 4> result;
        const juce::StringArray names{"low", "tops", "music", "vocals"};
        juce::TemporaryFile temp(".flac");
        for (int i = 0; i < 4; ++i)
        {
            testaudio::writeGrooveStem(temp.getFile(), i, 2.0);
            juce::MemoryBlock data;
            temp.getFile().loadFileAsData(data);
            result[(size_t) i].name = names[i].toStdString();
            result[(size_t) i].content = std::string((const char*) data.getData(), data.getSize());
            result[(size_t) i].sha256 = sha256Hex(result[(size_t) i].content);
        }
        return result;
    }();
    return made;
}

struct FakeClock
{
    juce::int64 now = 1000000;
    std::vector<int> waits;

    ClientTiming timing(juce::int64 chunkBytesCap)
    {
        ClientTiming t;
        t.wait = [this](int ms, const StopFn& stop) {
            waits.push_back(ms);
            now += ms;
            return !(stop && stop());
        };
        t.nowMs = [this] { return now; };
        t.chunkBytesCap = chunkBytesCap;
        return t;
    }
};

// An HttpSeparationClient over its own SimTransport, as a SeparationClientFactory hands it out:
// prepare and `server check` own the client they are given.
class SimClient : public SeparationClient
{
public:
    SimClient(SimSeparationService& service, const ServiceEndpoint& endpoint, ClientTiming timing)
        : transport(service, endpoint.baseUrl.toStdString()), client(transport, endpoint, std::move(timing))
    {
    }

    std::variant<ServiceInfo, ServiceError> info() override { return client.info(); }
    PrepareOutcome prepareTrack(const PrepareJob& job, const GridFn& onGrid, const ProgressFn& progress,
                                const StopFn& stop) override
    {
        return client.prepareTrack(job, onGrid, progress, stop);
    }
    AnalyzeOutcome analyze(const juce::File& input, const juce::StringArray& stems, const ProgressFn& progress,
                           const StopFn& stop) override
    {
        return client.analyze(input, stems, progress, stop);
    }

private:
    SimTransport transport;
    HttpSeparationClient client;
};

// Every file and folder below `dir`, as relative paths.
inline juce::StringArray filesBelow(const juce::File& dir)
{
    juce::StringArray names;
    for (const auto& f : dir.findChildFiles(juce::File::findFilesAndDirectories, true, "*"))
        names.add(f.getRelativePathFrom(dir));
    names.sort(false);
    return names;
}

class ClientRun : public ::testing::Test
{
protected:
    juce::TemporaryFile tempDir;
    juce::File dir, input, work;
    SimSeparationService sim{token.toStdString(), stems(), 16 * 1024};
    std::unique_ptr<HttpTransport> transport = std::make_unique<SimTransport>(sim, base);
    FakeClock clock;
    juce::int64 chunkCap = 0;
    std::vector<juce::String> logLines;
    std::vector<SeparationProgress> progress;
    juce::String modelSet = "space4";

    void SetUp() override
    {
        dir = tempDir.getFile();
        ASSERT_TRUE(dir.createDirectory().wasOk());
        input = dir.getChildFile("track.flac");
        ASSERT_TRUE(testaudio::writeGrooveMix(input, 3.0, testaudio::Format{}));
        work = dir.getChildFile("work/stems");
    }

    void TearDown() override { dir.deleteRecursively(); }

    // The grids the client handed over, and what onGrid answers (empty: taken).
    std::vector<analyze::Result> grids;
    juce::String gridAnswer;

    PrepareOutcome run(const StopFn& stop = {}, const juce::String& withToken = token)
    {
        HttpSeparationClient client(*transport, ServiceEndpoint{juce::String(base), withToken}, clock.timing(chunkCap),
                                    [this](const juce::String& line) { logLines.push_back(line); });
        PrepareJob job;
        job.input = input;
        job.workDir = work;
        job.models = modelSet;
        return client.prepareTrack(
            job,
            [this](const analyze::Result& grid) {
                grids.push_back(grid);
                return gridAnswer;
            },
            [this](const SeparationProgress& p) { progress.push_back(p); }, stop);
    }

    std::vector<SimRequest> requestsTo(const std::string& method, const std::string& pathPart) const
    {
        std::vector<SimRequest> found;
        for (const auto& r : sim.requests())
            if (r.method == method && r.path.find(pathPart) != std::string::npos)
                found.push_back(r);
        return found;
    }

    // Everything the client said: log, progress, the error. The token must be in none of it.
    juce::String everythingSaid(const PrepareOutcome& result) const
    {
        juce::String all = result.error + "\n" + result.errorCode + "\n";
        for (const auto& line : logLines)
            all << line << "\n";
        for (const auto& p : progress)
            all << p.stage << " " << p.detail << "\n";
        return all;
    }

    void expectStemsAsTheServerHasThem(const PrepareOutcome& result) const
    {
        ASSERT_TRUE(result.ok) << result.error;
        const juce::StringArray names{"1 - low.flac", "2 - tops.flac", "3 - music.flac", "4 - vocals.flac"};
        EXPECT_EQ(filesBelow(work), names);
        for (int i = 0; i < 4; ++i)
        {
            EXPECT_EQ(result.stems[(size_t) i], work.getChildFile(names[i]));
            EXPECT_EQ(sha256Hex(result.stems[(size_t) i]), stems()[(size_t) i].sha256);
        }
    }
};
} // namespace separationkit
