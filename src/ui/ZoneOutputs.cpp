// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ZoneOutputs.h"

#include "HeadphoneEq.h"

#include <Layout.h>

#include <algorithm>

namespace
{
juce::String nameOf(OutputZone zone)
{
    return zone == OutputZone::main ? "MAIN" : zone == OutputZone::booth ? "BOOTH" : "PHONES";
}

// phones_L, phones_R: A3 Core's names for its phones pair (zone, then a3::pairChannels' suffix).
juce::StringArray phonesPortNames()
{
    juce::StringArray names;
    for (const auto& side : a3::pairChannels())
        names.add("phones_" + juce::String(side.portSuffix));
    return names;
}

int iemWeights(DecoderWeight weight)
{
    return weight == DecoderWeight::basic ? 0 : weight == DecoderWeight::maxRe ? 1 : 2;
}

bool sameTuning(const ZoneTuning& a, const ZoneTuning& b)
{
    return a.weights == b.weights && a.sub == b.sub && a.crossoverHz == b.crossoverHz && a.order == b.order
           && a.staticPan == b.staticPan;
}

// The layout as listed (its name), or one made of the folder when the walk did not find it (a saved
// layout outside the places).
SpeakerLayout listed(const juce::File& directory, const std::vector<SpeakerLayout>& found)
{
    for (const auto& layout : found)
        if (layout.directory == directory)
            return layout;
    SpeakerLayout layout;
    layout.directory = directory;
    layout.name = directory.getFileName();
    return layout;
}
} // namespace

ZoneTuning tuningOf(const OutputSettings& settings, OutputZone zone)
{
    const auto& own = zone == OutputZone::booth ? settings.booth : settings.main;
    return ZoneTuning{iemWeights(own.weight), own.sub, own.crossoverHz, own.order, settings.staticPan};
}

ZoneOutputs::ZoneOutputs(ZoneSink* engine, LayoutPlaces where) : sink(engine), places(std::move(where)) {}

ZoneOutputs::~ZoneOutputs() = default;

void ZoneOutputs::attachPorts(ZonePorts hooks)
{
    ports = std::move(hooks);
}

bool ZoneOutputs::hasPorts() const
{
    return ports.open != nullptr;
}

std::vector<SpeakerLayout> ZoneOutputs::layouts() const
{
    return findSpeakerLayouts(places);
}

juce::File ZoneOutputs::defaultLayout(const std::vector<SpeakerLayout>& found) const
{
    const auto readable = std::find_if(found.begin(), found.end(), [](const auto& l) { return l.problem.isEmpty(); });
    return readable != found.end() ? readable->directory : juce::File();
}

juce::File ZoneOutputs::layoutFor(OutputZone which, const OutputSettings& settings) const
{
    if (which == OutputZone::phones)
        return {};
    const auto& own = which == OutputZone::booth ? settings.booth.layout : settings.main.layout;
    if (own != juce::File())
        return own;
    if (which == OutputZone::booth)
        return layoutFor(OutputZone::main, settings);
    return defaultLayout(layouts());
}

bool ZoneOutputs::openClient(OutputZone which, const juce::StringArray& wanted, juce::StringArray& why)
{
    auto& z = zone(which);
    if (!hasPorts())
        return true;
    if (z.open && z.openPorts == wanted)
        return true;
    if (const auto error = ports.open(which, wanted); error.isNotEmpty())
    {
        z.open = false;
        z.openPorts.clear();
        why.add(nameOf(which) + " has no JACK client: " + error + ".");
        return false;
    }
    z.open = true;
    z.openPorts = wanted;
    return true;
}

bool ZoneOutputs::applyZone(OutputZone which, const OutputSettings& settings, const std::vector<SpeakerLayout>& found,
                            bool rebuild, juce::StringArray& why)
{
    auto& z = zone(which);
    speakersOn[(size_t)which] = which == OutputZone::booth ? settings.booth.on : settings.main.on;
    if (!speakersOn[(size_t)which])
    {
        if (z.decoder != nullptr)
            sink->setZone(which, nullptr);
        z = {};
        if (hasPorts())
            ports.close(which);
        return true;
    }
    // The zone's own; else the Booth takes MAIN's choice, and MAIN the default.
    auto directory = which == OutputZone::booth ? settings.booth.layout : settings.main.layout;
    if (directory == juce::File() && which == OutputZone::booth)
        directory = settings.main.layout;
    if (directory == juce::File())
        directory = defaultLayout(found);
    if (directory == juce::File())
    {
        if (z.decoder != nullptr)
            sink->setZone(which, nullptr);
        z = {};
        if (hasPorts())
            ports.close(which);
        why.add("No speaker layout: " + nameOf(which) + " is silent; design one under Speaker layouts.");
        return false;
    }
    const auto tuning = tuningOf(settings, which);
    if (!rebuild && z.decoder != nullptr && z.decoder->directory() == directory && sameTuning(z.tuning, tuning))
        return openClient(which, z.decoder->portNames(), why);

    juce::String error;
    std::shared_ptr<SpeakerDecoder> decoder = which == OutputZone::booth ? SpeakerDecoder::loadBooth(directory, error, tuning)
                                                                          : SpeakerDecoder::load(directory, error, tuning);
    if (decoder == nullptr)
    {
        why.add(nameOf(which) + ": " + directory.getFileName() + " cannot be read (" + error + ")"
                + (z.decoder != nullptr ? "; still playing " + z.layout.name : juce::String()) + ".");
        if (z.decoder == nullptr && hasPorts())
            ports.close(which);
        return false;
    }
    sink->setZone(which, decoder);
    z.decoder = decoder;
    z.layout = listed(directory, found);
    z.tuning = tuning;
    return openClient(which, decoder->portNames(), why);
}

// From the decoders that play, not the settings: a zone whose new layout could not be read plays on at the
// order it had.
void ZoneOutputs::applyOrders(int phonesOrder)
{
    int highest = phonesOn ? phonesOrder : ambisonic::lowestOrder;
    for (auto which : {OutputZone::main, OutputZone::booth})
        if (const auto& decoder = zone(which).decoder)
            highest = std::max({highest, decoder->order(), orderNeeded(decoder->staticPan())});
    encodedOrder = highest;
    sink->setOrders(encodedOrder, std::min(phonesOrder, encodedOrder));
}

bool ZoneOutputs::apply(const OutputSettings& settings)
{
    const auto found = layouts();
    juce::StringArray why;
    bool ok = applyZone(OutputZone::main, settings, found, false, why);
    ok = applyZone(OutputZone::booth, settings, found, false, why) && ok;
    if (sink->setPhonesEq(settings.phonesEq))
        phonesCurve = settings.phonesEq;
    else
    {
        why.add("PHONES: A3 Tunes has no headphone curve " + settings.phonesEq + "; still " + headphoneeq::shownName(phonesCurve) + ".");
        ok = false;
    }
    phonesOn = settings.phonesOn;
    if (!phonesOn)
    {
        zone(OutputZone::phones) = {};
        if (hasPorts())
            ports.close(OutputZone::phones);
    }
    else
        ok = openClient(OutputZone::phones, phonesPortNames(), why) && ok;
    applyOrders(settings.phonesOrder);
    lastProblem = why.joinIntoString(" ");
    if (onChange)
        onChange();
    return ok;
}

bool ZoneOutputs::reload(const juce::File& layout, const OutputSettings& settings)
{
    const auto found = layouts();
    juce::StringArray why;
    bool ok = true;
    for (auto which : {OutputZone::main, OutputZone::booth})
        if (zone(which).decoder != nullptr && zone(which).decoder->directory() == layout)
            ok = applyZone(which, settings, found, true, why) && ok;
    lastProblem = why.joinIntoString(" ");
    if (onChange)
        onChange();
    return ok;
}

const SpeakerLayout& ZoneOutputs::playing(OutputZone which) const
{
    return zone(which).layout;
}

juce::StringArray ZoneOutputs::portsOf(OutputZone which) const
{
    if (which == OutputZone::phones)
        return phonesPortNames();
    const auto& decoder = zone(which).decoder;
    return decoder != nullptr ? decoder->portNames() : juce::StringArray();
}

bool ZoneOutputs::clientOpen(OutputZone which) const
{
    return zone(which).open;
}

juce::String ZoneOutputs::summary() const
{
    juce::StringArray parts;
    for (auto which : {OutputZone::main, OutputZone::booth})
    {
        const auto& z = zone(which);
        parts.add(nameOf(which) + ": "
                  + (z.decoder != nullptr ? z.layout.name + ", " + juce::String(z.decoder->outputs()) + " ports"
                                          : juce::String(isOn(which) ? "silent" : "off")));
    }
    parts.add(phonesOn ? "PHONES: 2 ports, " + headphoneeq::shownName(phonesCurve) : juce::String("PHONES: off"));
    return parts.joinIntoString("; ");
}

juce::String ZoneOutputs::indicator() const
{
    if (phonesOn && !zone(OutputZone::phones).open)
        return "NO JACK";
    for (auto which : {OutputZone::main, OutputZone::booth})
        if (zone(which).decoder != nullptr && !zone(which).open)
            return "NO JACK";
    return "JACK";
}
