// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The three outputs' JACK clients against a private jackd (dummy backend, 44.1 kHz; a3-library's
// PrivateJackServer.h): each zone a client of its own with its ports, one engine render shared, nothing
// linked by Tunes, and each client back after its server went. Skipped where jackd is not installed.
#include "ui/ZoneClients.h"
#include "MessagePump.h"

#include <PrivateJackServer.h>

#include <gtest/gtest.h>

#include <atomic>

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
    bool has(const char* port) const { return client != nullptr && jack_port_by_name(client, port) != nullptr; }
    bool linkedAtAll(const char* port) const
    {
        auto* p = jack_port_by_name(client, port);
        return p != nullptr && jack_port_connected(p) > 0;
    }

private:
    jack_client_t* client = nullptr;
};

const juce::StringArray mainPorts{"main_sub", "main_top_1"};
const juce::StringArray boothPorts{"booth_top_1", "booth_top_2", "booth_top_3"};
const juce::StringArray phonesPorts{"phones_L", "phones_R"};
} // namespace

#define NEED_SERVER(server)                                                                                          \
    if (!(server).running())                                                                                         \
    GTEST_SKIP() << "no jackd on this machine: the zones' clients are not tested against a server"

TEST(ZoneClients, EachZoneIsAClientOfItsOwnWithItsPortsAndNoLinks)
{
    PrivateJackServer server;
    NEED_SERVER(server);
    CountingSource engine;
    ZoneClients clients(engine, "a3-test-tunes");
    auto hooks = clients.hooks();
    EXPECT_EQ(hooks.open(OutputZone::main, mainPorts), "");
    EXPECT_EQ(hooks.open(OutputZone::booth, boothPorts), "");
    EXPECT_EQ(hooks.open(OutputZone::phones, phonesPorts), "");
    EXPECT_TRUE(clients.running(OutputZone::main) && clients.running(OutputZone::booth) && clients.running(OutputZone::phones));
    EXPECT_EQ(engine.prepares.load(), 1) << "one engine, prepared once for the three";
    EXPECT_EQ(engine.preparedBlock.load(), PrivateJackServer::period);
    EXPECT_EQ(clients.blockSize(), PrivateJackServer::period);

    Graph graph;
    EXPECT_TRUE(graph.has("a3-test-tunes Main:main_sub"));
    EXPECT_TRUE(graph.has("a3-test-tunes Main:main_top_1"));
    EXPECT_TRUE(graph.has("a3-test-tunes Booth:booth_top_3"));
    EXPECT_TRUE(graph.has("a3-test-tunes Phones:phones_L"));
    EXPECT_TRUE(graph.has("a3-test-tunes Phones:phones_R"));
    EXPECT_TRUE(uitest::pumpUntil([&] { return engine.blocks.load() > 8; })) << "the clients play the engine";
    uitest::pumpUntil([] { return false; }, 300);
    EXPECT_FALSE(graph.linkedAtAll("a3-test-tunes Main:main_sub")) << "routing is PipeWire's, Tunes links nothing";
    EXPECT_FALSE(graph.linkedAtAll("a3-test-tunes Phones:phones_L"));

    hooks.close(OutputZone::booth);
    EXPECT_FALSE(clients.running(OutputZone::booth));
    EXPECT_FALSE(graph.has("a3-test-tunes Booth:booth_top_1"));
    EXPECT_TRUE(clients.running(OutputZone::main)) << "the others play on";
}

// One render per cycle for all three: the engine is pulled about as often as one client alone would.
TEST(ZoneClients, ThreeClientsShareOneRenderPerCycle)
{
    PrivateJackServer server;
    NEED_SERVER(server);
    CountingSource alone, shared;
    {
        ZoneClients one(alone, "a3-test-one");
        ASSERT_EQ(one.hooks().open(OutputZone::phones, phonesPorts), "");
        uitest::pumpUntil([] { return false; }, 1000);
    }
    ZoneClients three(shared, "a3-test-three");
    auto hooks = three.hooks();
    ASSERT_EQ(hooks.open(OutputZone::main, mainPorts), "");
    ASSERT_EQ(hooks.open(OutputZone::booth, boothPorts), "");
    ASSERT_EQ(hooks.open(OutputZone::phones, phonesPorts), "");
    uitest::pumpUntil([] { return false; }, 1000);
    EXPECT_GT(shared.blocks.load(), 0);
    EXPECT_LT(shared.blocks.load(), alone.blocks.load() * 3 / 2) << "not once per client: " << shared.blocks.load()
                                                                   << " against " << alone.blocks.load();
}

TEST(ZoneClients, AnotherLayoutReopensThatZoneWithItsNewPorts)
{
    PrivateJackServer server;
    NEED_SERVER(server);
    CountingSource engine;
    ZoneClients clients(engine, "a3-test-tunes");
    auto hooks = clients.hooks();
    ASSERT_EQ(hooks.open(OutputZone::main, mainPorts), "");
    ASSERT_EQ(hooks.open(OutputZone::main, {"main_top_1", "main_top_2", "main_top_3"}), "");
    Graph graph;
    EXPECT_TRUE(graph.has("a3-test-tunes Main:main_top_3"));
    EXPECT_FALSE(graph.has("a3-test-tunes Main:main_sub"));
}

TEST(ZoneClients, WithoutAServerEveryZoneSaysSo)
{
    const char* before = std::getenv("JACK_DEFAULT_SERVER");
    const std::string saved = before != nullptr ? before : "";
    ::setenv("JACK_NO_START_SERVER", "1", 1);
    ::setenv("JACK_DEFAULT_SERVER", ("a3-test-none-" + std::to_string((long)::getpid())).c_str(), 1);
    CountingSource engine;
    {
        ZoneClients clients(engine, "a3-test-tunes");
        EXPECT_EQ(clients.hooks().open(OutputZone::phones, phonesPorts), "No JACK server reachable");
        EXPECT_FALSE(clients.running(OutputZone::phones));
        EXPECT_EQ(clients.blockSize(), 0);
    }
    if (before != nullptr)
        ::setenv("JACK_DEFAULT_SERVER", saved.c_str(), 1);
    else
        ::unsetenv("JACK_DEFAULT_SERVER");
}

// PipeWire restarted: the server goes, every client with it. When a server is back, each opens again
// with its own ports.
TEST(ZoneClients, EachClientOpensAgainWhenTheServerComesBack)
{
    PrivateJackServer server;
    NEED_SERVER(server);
    CountingSource engine;
    ZoneClients clients(engine, "a3-test-tunes");
    auto hooks = clients.hooks();
    ASSERT_EQ(hooks.open(OutputZone::main, mainPorts), "");
    ASSERT_EQ(hooks.open(OutputZone::phones, phonesPorts), "");

    server.stop();
    EXPECT_TRUE(uitest::pumpUntil([&] { return !clients.running(OutputZone::main) && !clients.running(OutputZone::phones); }));
    // One reopen tick: the dead clients are closed before anything in this process opens a client again
    // (jack2's libjack frees a dead client at the next open, and closing it after that crashes).
    uitest::pumpUntil([] { return false; }, ZoneClients::reopenEveryMs + 500);
    ASSERT_TRUE(server.start());
    EXPECT_TRUE(uitest::pumpUntil([&] { return clients.running(OutputZone::main) && clients.running(OutputZone::phones); },
                                  10000));
    EXPECT_FALSE(clients.running(OutputZone::booth)) << "a zone that never opened stays closed";
    Graph graph;
    EXPECT_TRUE(graph.has("a3-test-tunes Main:main_top_1"));
    EXPECT_TRUE(graph.has("a3-test-tunes Phones:phones_R"));
}

// A new block: every open client is opened again (a new client takes PIPEWIRE_LATENCY), with its ports.
TEST(ZoneClients, ReopenAllOpensEveryOpenClientAgain)
{
    PrivateJackServer server;
    NEED_SERVER(server);
    CountingSource engine;
    ZoneClients clients(engine, "a3-test-tunes");
    auto hooks = clients.hooks();
    ASSERT_EQ(hooks.open(OutputZone::main, mainPorts), "");
    ASSERT_EQ(hooks.open(OutputZone::phones, phonesPorts), "");
    EXPECT_EQ(clients.reopenAll(), "");
    EXPECT_TRUE(clients.running(OutputZone::main) && clients.running(OutputZone::phones));
    EXPECT_FALSE(clients.running(OutputZone::booth));
    Graph graph;
    EXPECT_TRUE(graph.has("a3-test-tunes Main:main_sub"));
}
