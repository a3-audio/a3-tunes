// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ColourDifference.h"

#include <cmath>

namespace colourdiff
{
namespace
{
constexpr double pi = 3.14159265358979323846;

double radians(double degrees)
{
    return degrees * pi / 180.0;
}

double degrees(double radians)
{
    return radians * 180.0 / pi;
}

int red(juce::uint32 argb)
{
    return (int)((argb >> 16) & 0xff);
}

int green(juce::uint32 argb)
{
    return (int)((argb >> 8) & 0xff);
}

int blue(juce::uint32 argb)
{
    return (int)(argb & 0xff);
}

double labF(double t)
{
    return t > 0.008856 ? std::cbrt(t) : 7.787 * t + 16.0 / 116.0;
}

double hueOf(double b, double a)
{
    if (a == 0.0 && b == 0.0)
        return 0.0;
    const auto h = degrees(std::atan2(b, a));
    return h < 0.0 ? h + 360.0 : h;
}
} // namespace

double linear(int channel)
{
    const auto c = channel / 255.0;
    return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
}

double luminance(juce::uint32 argb)
{
    return 0.2126 * linear(red(argb)) + 0.7152 * linear(green(argb)) + 0.0722 * linear(blue(argb));
}

double contrastRatio(juce::uint32 a, juce::uint32 b)
{
    const auto la = luminance(a), lb = luminance(b);
    return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

Lab lab(juce::uint32 argb)
{
    const auto r = linear(red(argb)), g = linear(green(argb)), b = linear(blue(argb));
    const auto x = (0.4124 * r + 0.3576 * g + 0.1805 * b) / 0.95047;
    const auto y = 0.2126 * r + 0.7152 * g + 0.0722 * b;
    const auto z = (0.0193 * r + 0.1192 * g + 0.9505 * b) / 1.08883;
    const auto fx = labF(x), fy = labF(y), fz = labF(z);
    return {116.0 * fy - 16.0, 500.0 * (fx - fy), 200.0 * (fy - fz)};
}

// Sharma, Wu and Dalal's formulation, kL = kC = kH = 1.
double ciede2000(juce::uint32 first, juce::uint32 second)
{
    const auto p = lab(first), q = lab(second);
    const auto c1 = std::hypot(p.a, p.b), c2 = std::hypot(q.a, q.b);
    const auto cMean7 = std::pow((c1 + c2) / 2.0, 7.0);
    const auto g = 0.5 * (1.0 - std::sqrt(cMean7 / (cMean7 + std::pow(25.0, 7.0))));
    const auto a1 = (1.0 + g) * p.a, a2 = (1.0 + g) * q.a;
    const auto c1p = std::hypot(a1, p.b), c2p = std::hypot(a2, q.b);
    const auto h1p = hueOf(p.b, a1), h2p = hueOf(q.b, a2);

    const auto dL = q.l - p.l;
    const auto dC = c2p - c1p;
    auto dh = h2p - h1p;
    if (c1p * c2p == 0.0)
        dh = 0.0;
    else if (dh > 180.0)
        dh -= 360.0;
    else if (dh < -180.0)
        dh += 360.0;
    const auto dH = 2.0 * std::sqrt(c1p * c2p) * std::sin(radians(dh / 2.0));

    const auto lMean = (p.l + q.l) / 2.0;
    const auto cpMean = (c1p + c2p) / 2.0;
    auto hMean = h1p + h2p;
    if (c1p * c2p != 0.0)
    {
        if (std::abs(h1p - h2p) <= 180.0)
            hMean = (h1p + h2p) / 2.0;
        else if (h1p + h2p < 360.0)
            hMean = (h1p + h2p + 360.0) / 2.0;
        else
            hMean = (h1p + h2p - 360.0) / 2.0;
    }
    const auto t = 1.0 - 0.17 * std::cos(radians(hMean - 30.0)) + 0.24 * std::cos(radians(2.0 * hMean))
                   + 0.32 * std::cos(radians(3.0 * hMean + 6.0)) - 0.20 * std::cos(radians(4.0 * hMean - 63.0));
    const auto dTheta = 30.0 * std::exp(-std::pow((hMean - 275.0) / 25.0, 2.0));
    const auto cpMean7 = std::pow(cpMean, 7.0);
    const auto rC = 2.0 * std::sqrt(cpMean7 / (cpMean7 + std::pow(25.0, 7.0)));
    const auto sL = 1.0 + 0.015 * std::pow(lMean - 50.0, 2.0) / std::sqrt(20.0 + std::pow(lMean - 50.0, 2.0));
    const auto sC = 1.0 + 0.045 * cpMean;
    const auto sH = 1.0 + 0.015 * cpMean * t;
    const auto rT = -std::sin(radians(2.0 * dTheta)) * rC;
    return std::sqrt(std::pow(dL / sL, 2.0) + std::pow(dC / sC, 2.0) + std::pow(dH / sH, 2.0)
                     + rT * (dC / sC) * (dH / sH));
}
} // namespace colourdiff
