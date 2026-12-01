// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "SeparationServer.h"
#include "SeparationTestKit.h"
#include "SeparationToken.h"
#include "ServerCommand.h"

#include <gtest/gtest.h>

#include <sstream>
#include <sys/stat.h>

namespace
{
juce::String normalised(const juce::String& raw)
{
    juce::String problem;
    return normaliseSeparationEndpoint(raw, problem).value_or("refused: " + problem);
}

bool refused(const juce::String& raw, juce::String& problem)
{
    return !normaliseSeparationEndpoint(raw, problem).has_value();
}
} // namespace

TEST(SeparationEndpoint, HttpsIsTheDefaultAndTheFormIsNormalised)
{
    EXPECT_EQ(normalised("sep.example.org"), "https://sep.example.org");
    EXPECT_EQ(normalised("  https://sep.example.org/  "), "https://sep.example.org");
    EXPECT_EQ(normalised("https://sep.example.org:8443/a3/"), "https://sep.example.org:8443/a3");
    EXPECT_EQ(normalised("HTTPS://Sep.Example.org"), "https://Sep.Example.org");
    EXPECT_EQ(normalised("https://ws--a3-stem-separator-serve.modal.run"), "https://ws--a3-stem-separator-serve.modal.run");
}

// Plain http only where the token cannot leave this machine or the private network: loopback,
// RFC 1918, link-local, IPv6 unique-local, written as literals (or the one name "localhost"). A name
// is known only by what it resolves to, so no other name qualifies, ".local" included.
TEST(SeparationEndpoint, PlainHttpIsAllowedToLoopbackAndPrivateAddressesOnly)
{
    for (const auto* raw : {"http://localhost:8000", "http://LocalHost", "http://127.0.0.1:8000", "http://127.255.255.254",
                            "http://10.0.0.5", "http://10.255.255.255:8000/a3", "http://172.16.0.1", "http://172.31.255.255",
                            "http://192.168.1.20:8000", "http://169.254.10.1", "http://[::1]:8000", "http://[fe80::1]",
                            "http://[FE80::1:2]:8000", "http://[fe80::1%25eth0]:8000", "http://[fd12:3456::1]",
                            "http://[fc00::1]"})
    {
        juce::String problem;
        const auto endpoint = normaliseSeparationEndpoint(raw, problem);
        ASSERT_TRUE(endpoint.has_value()) << raw << ": " << problem;
        EXPECT_TRUE(endpoint->startsWith("http://")) << "kept plain, not turned into https: " << *endpoint;
        EXPECT_TRUE(isPlainHttpEndpoint(*endpoint)) << *endpoint;
    }
    EXPECT_EQ(normalised("http://192.168.1.20:8000/a3/"), "http://192.168.1.20:8000/a3");
    EXPECT_FALSE(isPlainHttpEndpoint("https://192.168.1.20"));
}

TEST(SeparationEndpoint, PlainHttpIsRefusedToPublicAddressesAndToNames)
{
    for (const auto* raw : {"http://sep.example.org", "http://8.8.8.8", "http://203.0.113.7:8000", "http://11.0.0.1",
                            "http://172.15.255.255", "http://172.32.0.1", "http://192.169.0.1", "http://169.255.0.1",
                            "http://0.0.0.0", "http://255.255.255.255",
                            // names that merely look local
                            "http://localhost.evil.com", "http://evil.localhost", "http://127.0.0.1.nip.io",
                            "http://10.0.0.1.evil.com", "http://gpu.local", "http://localhost.",
                            // spellings of an address a resolver may read differently
                            "http://010.0.0.1", "http://127.1", "http://2130706433", "http://0x7f.0.0.1",
                            "http://10.0.0.256", "http://10.0.0", "http://10..0.1",
                            // IPv6 outside loopback, link-local and unique-local
                            "http://[2001:db8::1]", "http://[::]", "http://[::ffff:10.0.0.1]", "http://[fe80::1",
                            "http://[fec0::1]", "http://[::1]x",
                            // a broken port
                            "http://127.0.0.1:", "http://127.0.0.1:http", "http://127.0.0.1:99999"})
    {
        juce::String problem;
        EXPECT_TRUE(refused(raw, problem)) << raw;
        EXPECT_TRUE(problem.contains("unencrypted")) << raw << ": named as plain http, not as a strange scheme: " << problem;
        EXPECT_TRUE(problem.contains("https")) << problem;
    }
}

TEST(SeparationEndpoint, HttpsReachesAnyHostAsBefore)
{
    EXPECT_EQ(normalised("https://8.8.8.8"), "https://8.8.8.8");
    EXPECT_EQ(normalised("https://localhost.evil.com"), "https://localhost.evil.com");
    EXPECT_EQ(normalised("127.0.0.1:8000"), "https://127.0.0.1:8000") << "a bare host stays https";
}

TEST(SeparationEndpoint, OtherSchemesUserinfoQueryAndFragmentAreRefused)
{
    for (const auto* raw : {"ftp://sep.example.org", "file:///etc/passwd", "https://", "https:///path",
                            "https://user:secret-pass@sep.example.org", "https://sep.example.org/?x=1",
                            "https://sep.example.org/#a", "https://sep example.org", "", "   "})
    {
        juce::String problem;
        EXPECT_TRUE(refused(raw, problem)) << raw;
        EXPECT_FALSE(problem.isEmpty()) << raw;
        EXPECT_FALSE(problem.contains("secret-pass")) << "the password is never echoed: " << problem;
    }
}

namespace
{
struct ServerHome : ::testing::Test
{
    juce::TemporaryFile temp;
    juce::File home;
    std::ostringstream out, err;
    SimSeparationService sim{separationkit::token.toStdString(), separationkit::stems(), 16 * 1024};
    separationkit::FakeClock clock;
    std::vector<ServiceEndpoint> endpointsGiven;

    void SetUp() override
    {
        home = temp.getFile();
        ASSERT_TRUE(home.createDirectory().wasOk());
    }
    void TearDown() override { home.deleteRecursively(); }

    SeparationClientFactory factory()
    {
        return [this](const ServiceEndpoint& endpoint) {
            endpointsGiven.push_back(endpoint);
            return std::make_unique<separationkit::SimClient>(sim, endpoint, clock.timing(0));
        };
    }

    juce::StringPairArray withToken(const juce::String& value = separationkit::token) const
    {
        juce::StringPairArray environment;
        environment.set(separationTokenEnvironmentKey, value);
        return environment;
    }

    std::string said() const { return out.str() + err.str(); }
};
} // namespace

TEST_F(ServerHome, SetStoresTheNormalisedAddressOwnerOnly)
{
    EXPECT_EQ(runServerSet({"sep.example.org/"}, home, out, err), 0) << err.str();
    juce::String problem;
    EXPECT_EQ(readSeparationEndpoint(home, problem).value_or("none: " + problem), "https://sep.example.org");
    EXPECT_NE(out.str().find("https://sep.example.org"), std::string::npos) << out.str();
    EXPECT_EQ(separationEndpointFile(home).loadFileAsString(), "https://sep.example.org\n") << "stored as normalised";
    struct stat info {};
    ASSERT_EQ(::stat(separationEndpointFile(home).getFullPathName().toRawUTF8(), &info), 0);
    EXPECT_EQ(info.st_mode & 0777, 0600u);
}

TEST_F(ServerHome, SetRefusesPlainHttpToAPublicHostAndKeepsTheOldAddress)
{
    ASSERT_EQ(runServerSet({"https://old.example.org"}, home, out, err), 0);
    EXPECT_EQ(runServerSet({"http://new.example.org"}, home, out, err), 2);
    EXPECT_NE(err.str().find("https"), std::string::npos) << err.str();
    juce::String problem;
    EXPECT_EQ(readSeparationEndpoint(home, problem).value_or(""), "https://old.example.org");
}

TEST_F(ServerHome, SetStoresPlainHttpOnTheLanWithAWarning)
{
    EXPECT_EQ(runServerSet({"http://192.168.1.20:8000"}, home, out, err), 0) << err.str();
    juce::String problem;
    EXPECT_EQ(readSeparationEndpoint(home, problem).value_or("none: " + problem), "http://192.168.1.20:8000");
    EXPECT_NE(said().find("unencrypted"), std::string::npos) << said();
}

TEST_F(ServerHome, SetWantsExactlyOneAddress)
{
    EXPECT_EQ(runServerSet({}, home, out, err), 2);
    EXPECT_EQ(runServerSet({"a.example.org", "b.example.org"}, home, out, err), 2);
    EXPECT_FALSE(separationEndpointFile(home).exists());
}

TEST_F(ServerHome, AHandEditedFileIsCheckedByTheSameHttpRuleOnRead)
{
    ASSERT_TRUE(separationEndpointFile(home).getParentDirectory().createDirectory().wasOk());
    ASSERT_TRUE(separationEndpointFile(home).replaceWithText("http://sep.example.org\n"));
    ::chmod(separationEndpointFile(home).getFullPathName().toRawUTF8(), 0600);
    juce::String problem;
    EXPECT_FALSE(readSeparationEndpoint(home, problem).has_value());
    EXPECT_TRUE(problem.contains(separationEndpointFile(home).getFullPathName())) << problem;

    ASSERT_TRUE(separationEndpointFile(home).replaceWithText("http://10.1.2.3:8000\n"));
    ::chmod(separationEndpointFile(home).getFullPathName().toRawUTF8(), 0600);
    EXPECT_EQ(readSeparationEndpoint(home, problem).value_or("none: " + problem), "http://10.1.2.3:8000");
}

TEST_F(ServerHome, NoStoredAddressSaysHowToSetOne)
{
    juce::String problem;
    EXPECT_FALSE(readSeparationEndpoint(home, problem).has_value());
    EXPECT_TRUE(problem.contains("a3tunes server set")) << problem;
}

TEST_F(ServerHome, TheOverrideWinsOverTheStoredAddressAndTheTokenComesAlong)
{
    ASSERT_EQ(runServerSet({"https://stored.example.org"}, home, out, err), 0);
    juce::String problem;
    auto stored = resolveSeparationEndpoint({}, withToken(), home, problem);
    ASSERT_TRUE(stored.has_value()) << problem;
    EXPECT_EQ(stored->baseUrl, "https://stored.example.org");
    EXPECT_EQ(stored->token, separationkit::token);

    auto overridden = resolveSeparationEndpoint("other.example.org", withToken(), home, problem);
    ASSERT_TRUE(overridden.has_value()) << problem;
    EXPECT_EQ(overridden->baseUrl, "https://other.example.org");

    EXPECT_FALSE(resolveSeparationEndpoint("http://other.example.org", withToken(), home, problem).has_value());
    EXPECT_TRUE(problem.contains("--endpoint")) << problem;
}

TEST_F(ServerHome, ResolvingWithoutATokenNamesTheTokenCommand)
{
    ASSERT_EQ(runServerSet({"https://stored.example.org"}, home, out, err), 0);
    juce::String problem;
    EXPECT_FALSE(resolveSeparationEndpoint({}, {}, home, problem).has_value());
    EXPECT_TRUE(problem.contains("a3tunes token set")) << problem;
}

TEST_F(ServerHome, CheckPrintsWhatTheServerServesAndNeverTheToken)
{
    ASSERT_EQ(runServerSet({"https://sep.example.org"}, home, out, err), 0);
    out.str({});
    EXPECT_EQ(runServerCheck(withToken(), home, factory(), out, err), 0) << err.str();
    ASSERT_EQ(endpointsGiven.size(), 1u);
    EXPECT_EQ(endpointsGiven[0].baseUrl, "https://sep.example.org");
    const auto printed = out.str();
    for (const auto* expected : {"https://sep.example.org", "api 1.0", "image 03.4 (v03.4-0-g0000000)", "NVIDIA A10",
                                 "space4 (default, weights ready)", "sw4"})
        EXPECT_NE(printed.find(expected), std::string::npos) << expected << " in:\n" << printed;
    EXPECT_EQ(said().find(separationkit::token.toStdString()), std::string::npos) << said();
}

TEST_F(ServerHome, CheckReportsARejectedTokenWithoutQuotingIt)
{
    ASSERT_EQ(runServerSet({"https://sep.example.org"}, home, out, err), 0);
    const juce::String wrong = "sep-WrongTokenValue-0000";
    EXPECT_EQ(runServerCheck(withToken(wrong), home, factory(), out, err), 2);
    EXPECT_NE(err.str().find("unauthorized"), std::string::npos) << err.str();
    EXPECT_EQ(said().find(wrong.toStdString()), std::string::npos) << said();
}

TEST_F(ServerHome, CheckRefusesAnIncompatibleServer)
{
    ASSERT_EQ(runServerSet({"https://sep.example.org"}, home, out, err), 0);
    sim.apiMajor = 2;
    EXPECT_EQ(runServerCheck(withToken(), home, factory(), out, err), 2);
    EXPECT_FALSE(err.str().empty());
}

TEST_F(ServerHome, CheckWithoutAnAddressOrTokenSendsNothing)
{
    EXPECT_EQ(runServerCheck(withToken(), home, factory(), out, err), 2);
    EXPECT_NE(err.str().find("a3tunes server set"), std::string::npos) << err.str();
    ASSERT_EQ(runServerSet({"https://sep.example.org"}, home, out, err), 0);
    EXPECT_EQ(runServerCheck({}, home, factory(), out, err), 2);
    EXPECT_NE(err.str().find("a3tunes token set"), std::string::npos) << err.str();
    EXPECT_TRUE(endpointsGiven.empty());
    EXPECT_TRUE(sim.requests().empty());
}

TEST(SeparationLicence, NamesEveryModelOfTheSet)
{
    ModelSetInfo set;
    set.name = "space4";
    set.models = {{"scnet_xl_ihf", "no licence stated"}, {"mdx23c_drumsep_6stem", "cc-by-nc-sa-4.0"}};
    const auto line = describeModelSetLicences(set);
    EXPECT_TRUE(line.contains("space4")) << line;
    EXPECT_TRUE(line.contains("scnet_xl_ihf: no licence stated")) << line;
    EXPECT_TRUE(line.contains("mdx23c_drumsep_6stem: cc-by-nc-sa-4.0")) << line;
}
