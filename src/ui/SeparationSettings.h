// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// What the Settings window's SEPARATION section says and decides, without a component: the
// provider presets, the cost and licence lines, the result of "Check connection" in plain words,
// and the disclaimer texts of Plan 13.6 F. Pure functions over Settings and the client's types.
#pragma once

#include "Settings.h"

#include <SeparationService.h>

// "Own server", "Modal (your own account)", "Other GPU host".
juce::String providerName(SeparationProvider);
// The address field's placeholder: what an address of that provider looks like.
juce::String endpointHint(SeparationProvider);

// Plan F, privacy (under the address); the Modal preset adds Modal's storage sentence.
juce::String privacyText(SeparationProvider);
// Plan F, models: the general sentence; the per-set licences come from the server (licenceLine).
extern const char* const modelsDisclaimer;
// Plan F, cost.
extern const char* const costDisclaimer;
// The one-time notice: models, privacy and cost together.
juce::String separationNoticeText(SeparationProvider);
// The notice is shown until it is acknowledged once (the flag is saved).
bool separationNoticeDue(const Settings&);

// The provider and its cost preset: Modal bills per GPU second (its dated A10 price filled in when
// no price is set yet); an own server and any other host cost nothing per track here.
void applyProvider(Settings&, SeparationProvider);
CostModel costModelOf(const Settings&);

// Keeps what a successful check read, tagged with the address it asked.
void rememberCheck(Settings&, const juce::String& endpoint, const ServiceInfo&);
// The sets to offer: the last check's while `endpoint` is still the address it asked, else the
// built-in table (the default first).
juce::StringArray offeredModelSets(const Settings&, const juce::String& endpoint);

// "Per minute: 1.0 min of audio, set space4, about 54 GPU s (factor not measured), no price set,
// estimate. Estimate only. ..." for the chosen set; Modal adds that upload and idle time are billed.
juce::String costLine(const Settings&, const juce::String& endpoint);
// The bar's cost line for one track of `audioSeconds`: "Cost estimate: about 54 GPU s, no price
// set" (or "about $0.07"), from the same model as costLine. Shown, never confirmed.
juce::String trackCostHint(const Settings&, const juce::String& endpoint, double audioSeconds);
// "Licences of space4: model: licence; ..." from the last check, or where to get them.
juce::String licenceLine(const Settings&, const juce::String& endpoint);

// "Connected: image 03.4 (...), cuda NVIDIA A10 (24 GB), 8 model sets; space4 weights ready."
juce::String describeCheckSuccess(const ServiceInfo&, const juce::String& chosenSet);
// The error in plain words, with `token` removed should the server have echoed it.
juce::String describeCheckFailure(const ServiceError&, const juce::String& token);
