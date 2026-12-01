// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "SeparationSettings.h"

#include <Separator.h>

const char* const modelsDisclaimer = "Check each model's terms before you use its stems commercially.";
const char* const costDisclaimer = "Estimate only. The provider's bill is what counts.";

namespace
{
const juce::String redacted = "[token]";

// Plan F, models, for the default set.
const juce::String space4Notice =
    "space4 uses model weights published for non-commercial use (DrumSep: CC BY-NC-SA 4.0; SCNet: trained on "
    "MUSDB18-HQ, research use). Check each model's terms before you use its stems commercially. You can choose "
    "another model set or attach your own models on your server.";

const juce::String privacyGeneral = juce::String::fromUTF8(
    "To separate a track, Tunes uploads it to the server you entered. A³ does not receive it. On Modal or any other "
    "provider, that provider's privacy and data terms apply. The server deletes the track and its stems after you "
    "have downloaded them, or one hour after separation at the latest.");

const juce::String privacyModal =
    "Modal stores uploads above 2 MiB in its own storage in the US; see Modal's terms for retention.";

bool checkedHere(const Settings& settings, const juce::String& endpoint)
{
    return endpoint.isNotEmpty() && settings.checkedEndpoint == endpoint && !settings.knownSets.empty();
}

const KnownModelSet* knownSet(const Settings& settings, const juce::String& endpoint, const juce::String& name)
{
    if (!checkedHere(settings, endpoint))
        return nullptr;
    for (const auto& set : settings.knownSets)
        if (set.name == name)
            return &set;
    return nullptr;
}

juce::String withoutToken(const juce::String& text, const juce::String& token)
{
    return token.isEmpty() ? text : text.replace(token, redacted);
}
} // namespace

juce::String providerName(SeparationProvider provider)
{
    switch (provider)
    {
        case SeparationProvider::modal: return "Modal (your own account)";
        case SeparationProvider::gpuHost: return "Other GPU host";
        case SeparationProvider::ownServer: break;
    }
    return "Own server";
}

juce::String endpointHint(SeparationProvider provider)
{
    switch (provider)
    {
        case SeparationProvider::modal: return "https://<workspace>--a3-stem-separator-serve.modal.run";
        case SeparationProvider::gpuHost: return "https://the address your GPU host gives";
        case SeparationProvider::ownServer: break;
    }
    return "https://sep.example.org, or http://127.0.0.1:8000 on this machine";
}

juce::String privacyText(SeparationProvider provider)
{
    return provider == SeparationProvider::modal ? privacyGeneral + " " + privacyModal : privacyGeneral;
}

juce::String separationNoticeText(SeparationProvider provider)
{
    return space4Notice + "\n" + privacyText(provider) + "\n" + costDisclaimer;
}

bool separationNoticeDue(const Settings& settings)
{
    return !settings.separationNoticeSeen;
}

void applyProvider(Settings& settings, SeparationProvider provider)
{
    settings.provider = provider;
    if (provider != SeparationProvider::modal)
    {
        settings.costMode = CostModel::Mode::none;
        return;
    }
    settings.costMode = CostModel::Mode::perGpuSecond;
    if (settings.usdPerGpuSecond <= 0)
        settings.usdPerGpuSecond = CostModel::modalA10().usdPerGpuSecond;
}

CostModel costModelOf(const Settings& settings)
{
    CostModel model;
    model.mode = settings.costMode;
    model.usdPerGpuSecond = settings.usdPerGpuSecond;
    return model;
}

void rememberCheck(Settings& settings, const juce::String& endpoint, const ServiceInfo& info)
{
    settings.checkedEndpoint = endpoint;
    settings.checkedCostHint = info.costHint;
    settings.knownSets.clear();
    for (const auto& set : info.modelSets)
    {
        if ((int)settings.knownSets.size() >= maxKnownModelSets)
            break;
        juce::StringArray licences;
        for (const auto& model : set.models)
            licences.add(model.name + ": " + model.licence);
        settings.knownSets.push_back({set.name, set.checkpointRuns, set.isDefault, licences.joinIntoString("; ")});
    }
}

juce::StringArray offeredModelSets(const Settings& settings, const juce::String& endpoint)
{
    if (!checkedHere(settings, endpoint))
        return modelSetNames();
    juce::StringArray names;
    for (const auto& set : settings.knownSets)
        if (set.isDefault)
            names.add(set.name);
    for (const auto& set : settings.knownSets)
        if (!set.isDefault)
            names.add(set.name);
    return names;
}

namespace
{
// The chosen set's estimate for `audioSeconds`, from the last check where it asked this address.
std::optional<ServiceCostEstimate> estimateFor(const Settings& settings, const juce::String& endpoint, double audioSeconds)
{
    ModelSetInfo set;
    set.name = settings.models;
    CostHint hint{unmeasuredGpuSecondsPerAudioSecondPerRun, false};
    if (const auto* known = knownSet(settings, endpoint, settings.models))
    {
        set.checkpointRuns = known->checkpointRuns;
        if (settings.checkedCostHint.gpuSecondsPerAudioSecondPerRun > 0)
            hint = settings.checkedCostHint;
    }
    else
    {
        set.checkpointRuns = checkpointRunsFor(settings.models).value_or(0);
    }
    return estimateServiceCost(audioSeconds, set, hint, costModelOf(settings));
}
} // namespace

juce::String costLine(const Settings& settings, const juce::String& endpoint)
{
    const auto estimate = estimateFor(settings, endpoint, 60.0);
    if (!estimate)
        return "No cost estimate for set " + settings.models + ". " + costDisclaimer;
    auto line = "Per minute: " + describeCost(*estimate) + ". " + costDisclaimer;
    if (settings.provider == SeparationProvider::modal)
        line << " Modal also bills the upload time and the idle time, not included.";
    return line;
}

juce::String trackCostHint(const Settings& settings, const juce::String& endpoint, double audioSeconds)
{
    const auto estimate = estimateFor(settings, endpoint, audioSeconds);
    if (!estimate)
        return "No cost estimate for set " + settings.models;
    return "Cost estimate: about " + juce::String(juce::roundToInt(estimate->gpuSeconds)) + " GPU s, "
           + (estimate->usd ? "about $" + juce::String(*estimate->usd, 2) : juce::String("no price set"));
}

juce::String licenceLine(const Settings& settings, const juce::String& endpoint)
{
    const auto* known = knownSet(settings, endpoint, settings.models);
    if (known == nullptr)
        return "Licences of " + settings.models + ": press Check connection to read them from the server. "
               + modelsDisclaimer;
    return "Licences of " + known->name + ": " + known->licences + ". " + modelsDisclaimer;
}

juce::String describeCheckSuccess(const ServiceInfo& info, const juce::String& chosenSet)
{
    juce::String text = "Connected: image " + info.separatorVersion() + ", ";
    if (info.deviceKind == "cpu")
        text << "CPU server: slow";
    else
    {
        text << info.deviceKind;
        if (info.deviceName.isNotEmpty())
            text << " " << info.deviceName;
        if (info.deviceMemoryGb)
            text << " (" << juce::String(*info.deviceMemoryGb, 0) << " GB)";
    }
    text << ", " << (int)info.modelSets.size() << " model sets; ";
    if (const auto* set = info.findModelSet(chosenSet))
        text << chosenSet << (set->weightsReady ? " weights ready." : " weights not downloaded yet (the first run fetches them).");
    else
        text << "the server has no set " << chosenSet << ": choose one it offers.";
    return text;
}

juce::String describeCheckFailure(const ServiceError& error, const juce::String& token)
{
    juce::String text;
    if (error.code == "unauthorized")
        text = "The server rejected the token: save the token the server was started with (its A3SEP_TOKEN).";
    else if (error.code == serviceerror::unreachable)
        text = "No answer from the server: is it running, and is the address right? (" + error.message + ")";
    else if (error.code == serviceerror::tls)
        text = "The server's certificate was not accepted: " + error.message;
    else if (error.code == "warming_up" || error.code == "busy")
        text = "The server is busy or still starting (weights loading, GPU not up): try again in a minute.";
    else if (error.code == serviceerror::incompatible)
        text = error.message;
    else
        text = error.message + " (" + error.code + ")";
    return withoutToken(text, token);
}
