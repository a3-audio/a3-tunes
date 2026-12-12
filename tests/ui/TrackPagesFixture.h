// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The STEM and GRID pages' tests: a small .a3mkv with the original's tags, stem labels and how its stems were made,
// and the pixel checks they share.
#pragma once

#include "TinyA3mkv.h"
#include "UiTestImages.h"
#include "ui/LoadedTrack.h"

#include <a3t/Reader.h>
#include <a3t/Writer.h>
#include <juce_gui_basics/juce_gui_basics.h>

namespace pagetest
{
constexpr int width = 1920, height = 980, line = 26;

struct Track
{
    tiny::TempDir temp;
    juce::File file;
    std::shared_ptr<const LoadedTrack> loaded;

    Track()
    {
        tiny::Spec spec;
        spec.seconds = 8.0;
        file = tiny::write(temp.dir, "pages", spec);
        a3t::TrackAdditions additions;
        additions.tags = std::vector<a3t::SourceTag>{{"title", "Humanoid", {}}, {"artist", "Bec", {}}, {"URL", "x", {}}};
        a3t::StemSource source;
        source.method = "a3-stem-separator";
        source.modelSet = juce::String("space4");
        additions.stemSource = source;
        EXPECT_TRUE(a3t::addToTrack(file, additions).ok);
        auto data = a3t::openTrack(file).data;
        data.stems[0].label = "low";
        data.stems[1].label = {};
        data.stems[2] = {"music", "#d8607c", {}};
        EXPECT_TRUE(a3t::rewriteMetadata(file, data).ok);
        loaded = loadTrack(file).track;
    }
};

// Some pixel of `area` leans to the selection's orange (red well above blue).
inline bool orangeIn(const juce::Image& image, juce::Rectangle<int> area)
{
    for (int y = area.getY(); y < area.getBottom(); ++y)
        for (int x = area.getX(); x < area.getRight(); ++x)
            if (const auto c = image.getPixelAt(x, y); c.getRed() > c.getBlue() + 40)
                return true;
    return false;
}

inline juce::Image paint(juce::Component& component)
{
    return component.createComponentSnapshot(component.getLocalBounds(), false, 1.0f);
}

// Pixels of `area` close to `colour`.
inline int pixelsLike(const juce::Image& image, juce::Rectangle<int> area, juce::Colour colour)
{
    return area.getWidth() * area.getHeight() - uitest::pixelsUnlike(image, area, colour);
}
} // namespace pagetest
