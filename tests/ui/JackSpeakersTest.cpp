// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The speakers' own JACK client against a private jackd (dummy backend, eight playback ports; a3-library's
// PrivateJackServer.h): the ports, the links, the engine's way between the device and the client, and
// the client coming back after its server went. Skipped where jackd is not installed.
#include "ui/JackSpeakers.h"
#include "MessagePump.h"

#include <PrivateJackServer.h>

#include <gtest/gtest.h>

#include <atomic>
#include <thread>

namespace
{
class CountingSource : public juce::AudioSource
{
public:
    void prepareToPlay(int block, double) override
    {
        preparedBlock = block;
        ++prepares;
    }
    void releaseResources() override {}
    void getNextAudioBlock(const juce::AudioSourceChannelInfo& info) override
    {
        info.clearActiveBufferRegion();
        ++blocks;
    }

    std::atomic<int> preparedBlock{0}, prepares{0}, blocks{0};
};

// Where the application's device has the engine: every hand-over, in order.
struct Device
{
    std::vector<bool> handovers;
    bool hasEngine = true;
    std::function<void(bool)> hook()
    {
        return [this](bool on) {
            handovers.push_back(on);
            hasEngine = on;
        };
    }
};

// Looks at the graph from outside, as jack_lsp would.
class Graph
{
public:
    Graph()
    {
        jack_status_t status{};
        client = jack_client_open("a3-test-look", JackNoStartServer, &status);
    }
    ~Graph()
    {
        if (client != nullptr)
            jack_client_close(client);
    }
    bool has(const char* port) const { return jack_port_by_name(client, port) != nullptr; }
    bool linked(const char* from, const char* to) const
    {
        auto* port = jack_port_by_name(client, from);
        return port != nullptr && jack_port_connected_to(port, to) != 0;
    }
    bool linkedAtAll(const char* from) const
    {
        auto* port = jack_port_by_name(client, from);
        return port != nullptr && jack_port_connected(port) > 0;
    }

private:
    jack_client_t* client = nullptr;
};

const juce::StringArray ports{"main_sub", "main_top_1"};
} // namespace

#define NEED_SERVER(server)                                                                                          \
    if (!(server).running())                                                                                         \
    GTEST_SKIP() << "no jackd on this machine: the speakers' client is not tested against a server"

TEST(JackSpeakers, OpenPortsNamedAsTheCoresAndTheEngineLeavesTheDevice)
{
    PrivateJackServer server;
    NEED_SERVER(server);
    CountingSource engine;
    Device device;
    JackSpeakers speakers(engine, device.hook(), "a3-test-tunes");
    auto hooks = speakers.hooks();

    EXPECT_EQ(hooks.open(ports), "");
    EXPECT_TRUE(speakers.running());
    EXPECT_EQ(device.handovers, std::vector<bool>{false}) << "off the device before the client prepares it";
    EXPECT_EQ(engine.preparedBlock.load(), PrivateJackServer::period);
    EXPECT_TRUE(uitest::pumpUntil([&] { return engine.blocks.load() > 2; })) << "the client plays the engine";
    EXPECT_EQ(hooks.playbackPorts().size(), 8);
    EXPECT_EQ(hooks.playbackPorts()[0], "system:playback_1");

    Graph graph;
    EXPECT_TRUE(graph.has("a3-test-tunes:main_sub"));
    EXPECT_TRUE(graph.has("a3-test-tunes:main_top_1"));
    hooks.link({"system:playback_2", ""});
    EXPECT_TRUE(uitest::pumpUntil([&] { return graph.linked("a3-test-tunes:main_sub", "system:playback_2"); }));
    EXPECT_FALSE(graph.linkedAtAll("a3-test-tunes:main_top_1"));

    hooks.link({"", "system:playback_5"});
    EXPECT_TRUE(uitest::pumpUntil([&] {
        return !graph.linkedAtAll("a3-test-tunes:main_sub") && graph.linked("a3-test-tunes:main_top_1", "system:playback_5");
    })) << "a port chosen anew is linked there and nowhere else";

    hooks.link({"", ""});
    EXPECT_TRUE(uitest::pumpUntil([&] {
        return !graph.linkedAtAll("a3-test-tunes:main_sub") && !graph.linkedAtAll("a3-test-tunes:main_top_1");
    })) << "every output unlinked leaves none linked";

    hooks.close();
    EXPECT_FALSE(speakers.running());
    EXPECT_FALSE(graph.has("a3-test-tunes:main_sub"));
    EXPECT_EQ(device.handovers, (std::vector<bool>{false, true})) << "the engine back on the device";
    EXPECT_TRUE(hooks.playbackPorts().isEmpty());
}

TEST(JackSpeakers, AnotherLayoutReopensWithoutTheDeviceInBetween)
{
    PrivateJackServer server;
    NEED_SERVER(server);
    CountingSource engine;
    Device device;
    JackSpeakers speakers(engine, device.hook(), "a3-test-tunes");
    auto hooks = speakers.hooks();
    ASSERT_EQ(hooks.open(ports), "");
    ASSERT_EQ(hooks.open({"main_sub", "main_top_1", "main_top_2"}), "");
    Graph graph;
    EXPECT_TRUE(graph.has("a3-test-tunes:main_top_2"));
    EXPECT_EQ(device.handovers, std::vector<bool>{false});
}

TEST(JackSpeakers, WithoutAServerTheEngineStaysOnTheDevice)
{
    const char* before = std::getenv("JACK_DEFAULT_SERVER");
    const std::string saved = before != nullptr ? before : "";
    ::setenv("JACK_NO_START_SERVER", "1", 1);
    ::setenv("JACK_DEFAULT_SERVER", ("a3-test-none-" + std::to_string((long)::getpid())).c_str(), 1);
    CountingSource engine;
    Device device;
    {
        JackSpeakers speakers(engine, device.hook(), "a3-test-tunes");
        auto hooks = speakers.hooks();
        EXPECT_EQ(hooks.open(ports), "No JACK server reachable");
        EXPECT_FALSE(speakers.running());
        EXPECT_TRUE(device.hasEngine);
        EXPECT_TRUE(hooks.playbackPorts().isEmpty());
    }
    if (before != nullptr)
        ::setenv("JACK_DEFAULT_SERVER", saved.c_str(), 1);
    else
        ::unsetenv("JACK_DEFAULT_SERVER");
}

// PipeWire restarted: the server goes, the client with it. When a server is back, the client opens
// again with the same ports and makes the same links.
TEST(JackSpeakers, OpenAgainWithTheirLinksWhenTheServerComesBack)
{
    PrivateJackServer server;
    NEED_SERVER(server);
    CountingSource engine;
    Device device;
    JackSpeakers speakers(engine, device.hook(), "a3-test-tunes");
    auto hooks = speakers.hooks();
    ASSERT_EQ(hooks.open(ports), "");
    hooks.link({"system:playback_3", "system:playback_4"});
    {
        Graph graph;
        ASSERT_TRUE(uitest::pumpUntil([&] { return graph.linked("a3-test-tunes:main_top_1", "system:playback_4"); }));
    }

    server.stop();
    EXPECT_TRUE(uitest::pumpUntil([&] { return !speakers.running(); }));
    // One reopen tick: the dead client is closed before anything in this process opens a client again
    // (jack2's libjack frees a dead client at the next open, and closing it after that crashes).
    uitest::pumpUntil([] { return false; }, JackSpeakers::reopenEveryMs + 500);
    ASSERT_TRUE(server.start());
    EXPECT_TRUE(uitest::pumpUntil([&] { return speakers.running(); }, 10000));
    Graph graph;
    EXPECT_TRUE(uitest::pumpUntil([&] {
        return graph.linked("a3-test-tunes:main_sub", "system:playback_3")
               && graph.linked("a3-test-tunes:main_top_1", "system:playback_4");
    }));
    EXPECT_EQ(device.handovers, std::vector<bool>{false}) << "the engine stayed with the speakers";
}

TEST(JackSpeakers, TheEngineIsPreparedFromTheMessageThreadOnly)
{
    CountingSource engine;
    PreparedOnMessageThread source(engine);
    source.prepareToPlay(256, 44100.0);
    EXPECT_EQ(engine.prepares.load(), 1);
    std::thread jackThread([&] { source.prepareToPlay(512, 44100.0); });
    jackThread.join();
    EXPECT_EQ(engine.prepares.load(), 1) << "a block-size change from JACK's thread leaves the engine as prepared";
    EXPECT_EQ(engine.preparedBlock.load(), 256);
}
