// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// An AllRAD layout designed for order 3, decoded at order 2 and 1 by IEM's SimpleDecoder: what a zone with
// an order of its own (Settings, Ambisonic) relies on. The decode is memoryless without a sub, so each
// decoder is measured as its matrix (ports x ACN channels), then played plane waves by it.
#include "SpeakerFixtures.h"

#include <IemNode.h>
#include <ZoneDecoder.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <vector>

namespace
{
constexpr double rate = 44100.0;
constexpr int block = 128;
constexpr int busChannels = a3::ZoneDecoder::busChannels;
constexpr const char* weightNames[] = {"basic", "maxrE", "inPhase"};

using Bus = std::array<float, busChannels>;

int channelsOf(int order) { return (order + 1) * (order + 1); }

struct Speakers
{
    juce::String name;
    juce::String decoderJson;
    juce::var parameters;
    std::vector<a3::Loudspeaker> tops; // the real ones, in port order
};

juce::var withoutSub(const juce::var& parameters)
{
    auto edited = parameters.clone();
    edited.getDynamicObject()->setProperty("swMode", 0);
    return edited;
}

std::vector<a3::Loudspeaker> realOnes(std::vector<a3::Loudspeaker> speakers)
{
    speakers.erase(std::remove_if(speakers.begin(), speakers.end(), [](const auto& s) { return s.imaginary; }), speakers.end());
    return speakers;
}

Speakers shipped()
{
    const auto folder = speakerfix::layoutFixture("default-4.1");
    return {"default-4.1", folder.getChildFile("main.decoder.json").loadFileAsString(),
            withoutSub(juce::JSON::parse(folder.getChildFile("main.parameters.json"))),
            realOnes(speakerfix::loudspeakersOf("default-4.1"))};
}

// A layout as Tunes' editor makes one: the table through IEM's AllRADecoder.
Speakers designed(const juce::String& name, const std::vector<a3::Loudspeaker>& table)
{
    juce::String error;
    const auto json = a3::designDecoder(table, a3::AmbisonicWeights::inPhase, error);
    EXPECT_TRUE(json.has_value()) << error;
    return {name, json.value_or(juce::String()), withoutSub(a3::defaultZoneParameters()), realOnes(table)};
}

Speakers hexagon()
{
    std::vector<a3::Loudspeaker> table;
    for (int i = 0; i < 6; ++i)
        table.push_back({30.0f - 60.0f * (float)i + (i > 3 ? 360.0f : 0.0f), 0.0f, 1.0f, false, i + 1, 1.0f});
    table.push_back({0.0f, 90.0f, 1.0f, true, 7, 1.0f});
    table.push_back({0.0f, -90.0f, 1.0f, true, 8, 1.0f});
    return designed("hexagon", table);
}

Speakers dome()
{
    std::vector<a3::Loudspeaker> table;
    for (int i = 0; i < 4; ++i)
        table.push_back({45.0f - 90.0f * (float)i + (i > 2 ? 360.0f : 0.0f), 0.0f, 1.0f, false, i + 1, 1.0f});
    for (int i = 0; i < 4; ++i)
        table.push_back({45.0f - 90.0f * (float)i + (i > 2 ? 360.0f : 0.0f), 45.0f, 1.0f, false, i + 5, 1.0f});
    table.push_back({0.0f, -90.0f, 1.0f, true, 9, 1.0f});
    return designed("dome 4+4", table);
}

// Rows by port, columns by ACN channel (SN3D in).
using Matrix = std::vector<Bus>;

Matrix matrixOf(const Speakers& speakers, int order, int weights)
{
    auto parameters = a3::withOrder(speakers.parameters, "inputOrderSetting", a3::iemOrderSetting(order));
    parameters.getDynamicObject()->setProperty("weights", weights);
    auto json = juce::JSON::parse(speakers.decoderJson);
    const char* const names[] = {"none", "maxrE", "inPhase"};
    json["Decoder"].getDynamicObject()->setProperty("Weights", names[weights]);
    juce::String error;
    auto layout = a3::parseLayout(juce::JSON::toString(json), parameters, error);
    EXPECT_TRUE(layout.has_value()) << error;
    if (!layout)
        return {};
    a3::ZoneDecoder zone(a3::ZoneDesign{*layout, parameters}, "main");
    zone.prepare(rate, block);
    // Frame c: a unit on channel c.
    juce::AudioBuffer<float> bus(busChannels, block);
    for (int b = 0; b < (int)(0.2 * rate) / block; ++b) // IEM's overall gain glides for 0.1 s after prepare
    {
        bus.clear();
        zone.process(bus, block);
    }
    bus.clear();
    for (int c = 0; c < busChannels; ++c)
        bus.setSample(c, c, 1.0f);
    zone.process(bus, block);
    Matrix matrix((size_t)zone.ports());
    for (int p = 0; p < zone.ports(); ++p)
        for (int c = 0; c < busChannels; ++c)
            matrix[(size_t)p][(size_t)c] = zone.port(p)[c];
    return matrix;
}

// IEM's StereoEncoder at width 0: a plane wave, order 3, SN3D.
Bus planeWave(float azimuth, float elevation)
{
    auto encoder = a3::IemNode::create(a3::IemKind::stereoEncoder, 2, busChannels);
    encoder->setStereoPose({azimuth, elevation, 0.0f, 0.0f});
    encoder->prepare(rate, block);
    juce::AudioBuffer<float> io(busChannels, block);
    io.clear();
    for (int side = 0; side < 2; ++side)
        juce::FloatVectorOperations::fill(io.getWritePointer(side), 0.5f, block);
    encoder->process(io);
    Bus bus{};
    for (int c = 0; c < busChannels; ++c)
        bus[(size_t)c] = io.getSample(c, block - 1);
    return bus;
}

struct Direction
{
    float azimuth, elevation;
    Bus bus;
};

const std::vector<Direction>& ring(float elevation)
{
    static std::vector<Direction> level, raised;
    auto& waves = elevation > 0.0f ? raised : level;
    if (waves.empty())
        for (int azimuth = -180; azimuth < 180; azimuth += 5)
            waves.push_back({(float)azimuth, elevation, planeWave((float)azimuth, elevation)});
    return waves;
}

using Vector = std::array<double, 3>;

Vector unit(double azimuth, double elevation)
{
    const auto a = juce::degreesToRadians(azimuth), e = juce::degreesToRadians(elevation);
    return {std::cos(a) * std::cos(e), std::sin(a) * std::cos(e), std::sin(e)};
}

// How a decoder plays the waves of a ring: the energy vector (where the ear hears it) against the source.
struct Image
{
    double levelDb = 0.0;    // mean energy over the ring
    double rippleDb = 0.0;   // loudest minus quietest direction
    double worstError = 0.0; // degrees between the energy vector's azimuth and the source's
    double meanError = 0.0;
    double focus = 0.0;      // the mean length of the energy vector, 1: one loudspeaker alone
};

Image imageOf(const Matrix& matrix, const std::vector<a3::Loudspeaker>& tops, const std::vector<Direction>& waves)
{
    Image image;
    double sum = 0.0, loudest = 0.0, quietest = 1e9;
    for (const auto& wave : waves)
    {
        double energy = 0.0;
        Vector vector{};
        for (size_t p = 0; p < matrix.size(); ++p)
        {
            double gain = 0.0;
            for (size_t c = 0; c < wave.bus.size(); ++c)
                gain += (double)matrix[p][c] * wave.bus[c];
            energy += gain * gain;
            const auto towards = unit(tops[p].azimuth, tops[p].elevation);
            for (size_t i = 0; i < vector.size(); ++i)
                vector[i] += towards[i] * gain * gain;
        }
        sum += energy;
        loudest = std::max(loudest, energy);
        quietest = std::min(quietest, energy);
        auto error = juce::radiansToDegrees(std::atan2(vector[1], vector[0])) - wave.azimuth;
        error = std::abs(std::remainder(error, 360.0));
        image.worstError = std::max(image.worstError, error);
        image.meanError += error / (double)waves.size();
        image.focus += std::hypot(vector[0], vector[1], vector[2]) / energy / (double)waves.size();
    }
    image.levelDb = 10.0 * std::log10(sum / (double)waves.size());
    image.rippleDb = 10.0 * std::log10(loudest / quietest);
    return image;
}
} // namespace

// IEM's lower order is the order-3 matrix cut to its first (order+1)^2 channels, each degree at one gain
// (the weight of that order and IEM's level correction), the same for every loudspeaker: no other matrix.
TEST(AmbisonicOrder, ALowerOrderIsTheOrderThreeMatrixCutToItsFirstChannels)
{
    for (const auto& speakers : {shipped(), hexagon(), dome()})
        for (int weights = 0; weights < 3; ++weights)
        {
            const auto three = matrixOf(speakers, 3, weights);
            for (int order : {2, 1})
            {
                const auto lower = matrixOf(speakers, order, weights);
                ASSERT_EQ(lower.size(), three.size());
                std::cout << speakers.name << " " << weightNames[weights] << " order " << order << ": gain per degree";
                double worst = 0.0;
                for (int degree = 0; degree <= order; ++degree)
                {
                    double cross = 0.0, own = 0.0;
                    for (size_t p = 0; p < three.size(); ++p)
                        for (int c = degree * degree; c < channelsOf(degree); ++c)
                        {
                            cross += (double)lower[p][(size_t)c] * three[p][(size_t)c];
                            own += (double)three[p][(size_t)c] * three[p][(size_t)c];
                        }
                    const auto gain = cross / own;
                    std::cout << " " << gain;
                    for (size_t p = 0; p < three.size(); ++p)
                        for (int c = degree * degree; c < channelsOf(degree); ++c)
                            worst = std::max(worst, std::abs(lower[p][(size_t)c] - gain * three[p][(size_t)c]));
                }
                std::cout << "; worst residual " << worst << std::endl;
                EXPECT_LT(worst, 1e-6);
                for (size_t p = 0; p < three.size(); ++p)
                    for (int c = channelsOf(order); c < busChannels; ++c)
                        EXPECT_EQ(lower[p][(size_t)c], 0.0f) << "port " << p + 1 << " hears channel " << c;
            }
        }
}

// Usable: a lower order points where order 3 does (measured: at most 3 degrees worse), as evenly around the ring and
// at nearly its level (within 0.5 dB in-phase, 1.8 dB basic); what it gives up is focus, the spread of the image.
TEST(AmbisonicOrder, ALowerOrderKeepsTheDirectionsAndTheLevel)
{
    for (const auto& speakers : {shipped(), hexagon(), dome()})
        for (float elevation : {0.0f, 30.0f})
        {
            if (elevation > 0.0f && speakers.name != "dome 4+4")
                continue;
            for (int weights = 0; weights < 3; ++weights)
            {
                const auto three = imageOf(matrixOf(speakers, 3, weights), speakers.tops, ring(elevation));
                for (int order : {3, 2, 1})
                {
                    const auto image = imageOf(matrixOf(speakers, order, weights), speakers.tops, ring(elevation));
                    std::cout << speakers.name << " el " << elevation << " " << weightNames[weights] << " order " << order
                              << ": level " << image.levelDb << " dB, ripple " << image.rippleDb << " dB, azimuth error mean "
                              << image.meanError << " worst " << image.worstError << " deg, focus " << image.focus << std::endl;
                    EXPECT_LT(image.worstError, three.worstError + 4.0);
                    EXPECT_LT(image.rippleDb, three.rippleDb + 0.3);
                    EXPECT_NEAR(image.levelDb, three.levelDb, weights == 2 ? 0.5 : 2.0);
                    EXPECT_LT(image.focus, three.focus + 1e-6);
                }
            }
        }
}
