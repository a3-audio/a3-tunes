// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The SEPARATION section's decisions and texts, without a window.
#include "ui/SeparationSettings.h"

#include <Separator.h>

#include <gtest/gtest.h>

namespace
{
const juce::String server = "https://sep.example.org";
const juce::String token = "sep-SettingsTokenValue-9c41";

ServiceInfo infoWith(const juce::String& deviceKind = "cuda")
{
    ServiceInfo info;
    info.apiMajor = 1;
    info.imageVersion = "03.4";
    info.imageRevision = "v03.4-0-g0000000";
    info.deviceKind = deviceKind;
    info.deviceName = deviceKind == "cuda" ? "NVIDIA A10" : "";
    info.deviceMemoryGb = deviceKind == "cuda" ? std::optional<double>(24) : std::nullopt;
    ModelSetInfo space4;
    space4.name = "space4";
    space4.isDefault = true;
    space4.checkpointRuns = 3;
    space4.weightsReady = true;
    space4.models = {{"scnet_xl_ihf", "no licence stated"}, {"mdx23c_drumsep_6stem", "cc-by-nc-sa-4.0"}};
    ModelSetInfo sw4;
    sw4.name = "sw4";
    sw4.checkpointRuns = 1;
    sw4.models = {{"bs_roformer_sw", "unclear"}};
    ModelSetInfo own;
    own.name = "mine";
    own.checkpointRuns = 2;
    info.modelSets = {sw4, space4, own};
    info.costHint = {0.25, true};
    return info;
}
} // namespace

TEST(SeparationSettings, TheProviderSetsItsCostPreset)
{
    Settings s;
    applyProvider(s, SeparationProvider::modal);
    EXPECT_EQ(s.provider, SeparationProvider::modal);
    EXPECT_EQ(s.costMode, CostModel::Mode::perGpuSecond);
    EXPECT_DOUBLE_EQ(s.usdPerGpuSecond, CostModel::modalA10().usdPerGpuSecond) << "the dated A10 price filled in";

    applyProvider(s, SeparationProvider::ownServer);
    EXPECT_EQ(s.costMode, CostModel::Mode::none);
    s.usdPerGpuSecond = 0.001;
    applyProvider(s, SeparationProvider::modal);
    EXPECT_DOUBLE_EQ(s.usdPerGpuSecond, 0.001) << "a price the user set is kept";
    applyProvider(s, SeparationProvider::gpuHost);
    EXPECT_EQ(s.costMode, CostModel::Mode::none);
    EXPECT_EQ(costModelOf(s).mode, CostModel::Mode::none);
}

TEST(SeparationSettings, TheCostLineComesFromTheCostModel)
{
    Settings s;
    auto line = costLine(s, server);
    EXPECT_TRUE(line.contains("set space4, about 54 GPU s (factor not measured), no price set")) << line;
    EXPECT_TRUE(line.contains(costDisclaimer)) << line;
    EXPECT_FALSE(line.contains("upload")) << line;

    applyProvider(s, SeparationProvider::modal);
    line = costLine(s, server);
    EXPECT_TRUE(line.contains("about $0.02")) << line;
    EXPECT_TRUE(line.contains("upload")) << "Modal bills the upload and idle time too: " << line;

    rememberCheck(s, server, infoWith());
    s.models = "sw4";
    line = costLine(s, server);
    EXPECT_TRUE(line.contains("set sw4, about 15 GPU s,")) << "the server's measured hint: " << line;
    EXPECT_FALSE(line.contains("not measured")) << line;
    line = costLine(s, "https://other.example.org");
    EXPECT_TRUE(line.contains("about 18 GPU s (factor not measured)")) << "another server: the table again: " << line;
}

TEST(SeparationSettings, TheCheckedSetsAreOfferedForTheServerThatWasAsked)
{
    Settings s;
    EXPECT_EQ(offeredModelSets(s, server), modelSetNames());
    rememberCheck(s, server, infoWith());
    EXPECT_EQ(s.checkedEndpoint, server);
    const auto offered = offeredModelSets(s, server);
    EXPECT_EQ(offered, juce::StringArray({"space4", "sw4", "mine"})) << "the server's default first";
    EXPECT_EQ(offeredModelSets(s, "https://other.example.org"), modelSetNames());
    EXPECT_FALSE(s.knownSets.empty());
    EXPECT_EQ(s.checkedCostHint.gpuSecondsPerAudioSecondPerRun, 0.25);
}

TEST(SeparationSettings, TheLicenceLineNamesEveryModelOfTheChosenSet)
{
    Settings s;
    EXPECT_TRUE(licenceLine(s, server).contains("Check connection")) << licenceLine(s, server);
    rememberCheck(s, server, infoWith());
    const auto line = licenceLine(s, server);
    EXPECT_TRUE(line.contains("space4")) << line;
    EXPECT_TRUE(line.contains("mdx23c_drumsep_6stem: cc-by-nc-sa-4.0")) << line;
    EXPECT_TRUE(line.contains("scnet_xl_ihf: no licence stated")) << line;
    EXPECT_TRUE(line.contains(modelsDisclaimer)) << line;
}

TEST(SeparationSettings, TheCheckIsDescribedInPlainWords)
{
    auto ok = describeCheckSuccess(infoWith(), "space4");
    for (const auto* part : {"Connected", "03.4", "NVIDIA A10", "3 model sets", "space4 weights ready"})
        EXPECT_TRUE(ok.contains(part)) << part << " in " << ok;
    EXPECT_TRUE(describeCheckSuccess(infoWith(), "nonesuch").contains("has no set nonesuch"));
    EXPECT_TRUE(describeCheckSuccess(infoWith("cpu"), "space4").contains("slow")) << "a CPU server is named slow";

    EXPECT_TRUE(describeCheckFailure({"unauthorized", "token missing or wrong", false, 401}, token).contains("rejected the token"));
    EXPECT_TRUE(describeCheckFailure({serviceerror::unreachable, "connect failed", true, 0}, token).contains("No answer"));
    EXPECT_TRUE(describeCheckFailure({serviceerror::tls, "certificate", false, 0}, token).contains("certificate"));
    EXPECT_TRUE(describeCheckFailure({"warming_up", "loading", true, 503}, token).contains("try again"));
    const auto odd = describeCheckFailure({"odd_code", "odd message", false, 500}, token);
    EXPECT_TRUE(odd.contains("odd message") && odd.contains("odd_code")) << odd;
}

TEST(SeparationSettings, AnEchoedTokenIsNeverRepeated)
{
    for (const auto& code : juce::StringArray{"unauthorized", serviceerror::unreachable, serviceerror::tls, "warming_up", "x"})
    {
        const auto text = describeCheckFailure({code, "the server said Bearer " + token + " is odd", false, 401}, token);
        EXPECT_FALSE(text.contains(token)) << code << ": " << text;
    }
}

TEST(SeparationSettings, TheNoticeSaysWhatPlanFSays)
{
    const auto own = separationNoticeText(SeparationProvider::ownServer);
    for (const auto* part : {"non-commercial", "CC BY-NC-SA 4.0", "A³ does not receive it", "one hour", costDisclaimer})
        EXPECT_TRUE(own.contains(juce::CharPointer_UTF8(part))) << part << " in " << own;
    EXPECT_FALSE(own.contains("Modal stores"));
    EXPECT_TRUE(separationNoticeText(SeparationProvider::modal).contains("Modal stores uploads above 2 MiB"));
    EXPECT_TRUE(privacyText(SeparationProvider::modal).contains("Modal stores"));

    Settings s;
    EXPECT_TRUE(separationNoticeDue(s));
    s.separationNoticeSeen = true;
    EXPECT_FALSE(separationNoticeDue(s));
}
