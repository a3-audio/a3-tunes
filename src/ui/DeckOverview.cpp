// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "DeckOverview.h"

#include "HotCues.h"
#include "Palette.h"
#include "StripModel.h"

#include <algorithm>
#include <cmath>

namespace
{
constexpr float peakHeightShare = 0.9f;  // of the height the biggest peak reaches
constexpr float playedAlpha = 0.45f;     // the part already played
constexpr float tickHeightShare = 0.35f; // of the height
constexpr float tickWidthShare = 0.005f; // of the width, at least one pixel either side
constexpr float lineWidthShare = 0.003f;
constexpr float textHeightShare = 0.4f;

double lengthOf(const LoadedTrack* track)
{
    if (track == nullptr || track->open.layout.sampleRate <= 0)
        return 0.0;
    return (double)track->open.layout.lengthFrames / (double)track->open.layout.sampleRate;
}
} // namespace

void DeckOverview::setTrack(std::shared_ptr<const LoadedTrack> newTrack)
{
    track = std::move(newTrack);
    length = lengthOf(track.get());
    cues = track != nullptr ? track->open.data.cues : std::vector<a3t::Cue>{};
    loops = track != nullptr ? cueloops::shown(track->open.data.loops) : std::vector<ShownLoop>{};
    repaint();
}

void DeckOverview::setPlayheadSeconds(double seconds)
{
    if (!std::isfinite(seconds) || seconds == playhead)
        return;
    playhead = seconds;
    repaint();
}

void DeckOverview::setCues(std::vector<a3t::Cue> newCues)
{
    cues = std::move(newCues);
    repaint();
}

float DeckOverview::xForSeconds(double seconds) const
{
    if (length <= 0.0)
        return 0.0f;
    return (float)(std::clamp(seconds / length, 0.0, 1.0) * (double)getWidth());
}

double DeckOverview::secondsAtX(float x) const
{
    if (length <= 0.0 || getWidth() <= 0)
        return 0.0;
    return std::clamp((double)x / (double)getWidth(), 0.0, 1.0) * length;
}

std::vector<float> DeckOverview::cueTicks() const
{
    std::vector<float> ticks;
    for (const auto& cue : cues)
        if (cue.time >= 0.0 && cue.time <= length)
            ticks.push_back(xForSeconds(cue.time));
    return ticks;
}

juce::String DeckOverview::notice() const
{
    return track != nullptr && !track->waveform ? "no waveform" : juce::String();
}

void DeckOverview::clickAt(juce::Point<float> point)
{
    if (length <= 0.0 || !onSeek)
        return;
    onSeek(secondsAtX(point.x));
}

void DeckOverview::mouseDown(const juce::MouseEvent& e)
{
    clickAt(e.position);
}

void DeckOverview::paint(juce::Graphics& g)
{
    g.fillAll(palette::panel);
    if (track == nullptr)
        return;
    paintPeaks(g);
    paintLoops(g);
    paintCues(g);
    const auto x = xForSeconds(playhead);
    const auto width = std::max(2.0f, (float)getWidth() * lineWidthShare);
    g.setColour(palette::playhead);
    g.fillRect(x - width / 2.0f, 0.0f, width, (float)getHeight());
}

void DeckOverview::paintPeaks(juce::Graphics& g) const
{
    if (!track->waveform)
    {
        g.setColour(palette::textDim);
        g.setFont(juce::FontOptions((float)getHeight() * textHeightShare));
        g.drawText(notice(), getLocalBounds(), juce::Justification::centred, false);
        return;
    }
    const auto& waveform = *track->waveform;
    const auto columnsPerSecond = (double)waveform.columnsPerSecond;
    const auto width = getWidth();
    const auto centre = (float)getHeight() * 0.5f;
    const auto scale = (float)getHeight() * 0.5f * peakHeightShare / 127.0f;
    const auto playedX = (int)xForSeconds(playhead);
    for (int x = 0; x < width; ++x)
    {
        const auto first = (long long)std::floor(secondsAtX((float)x) * columnsPerSecond);
        const auto end = std::max(first + 1, (long long)std::ceil(secondsAtX((float)(x + 1)) * columnsPerSecond));
        const auto [low, high] = mixedPeakRange(waveform, first, end);
        g.setColour(x < playedX ? palette::original.withMultipliedAlpha(playedAlpha) : palette::original);
        // Silence is the zero line (one whole pixel row), not a gap.
        g.fillRect((float)x, low == high ? std::floor(centre) : centre - (float)high * scale, 1.0f,
                   std::max(1.0f, (float)(high - low) * scale));
    }
}

void DeckOverview::setLoops(std::vector<ShownLoop> newLoops)
{
    loops = std::move(newLoops);
    repaint();
}

std::vector<juce::Rectangle<float>> DeckOverview::loopAreas() const
{
    std::vector<juce::Rectangle<float>> areas;
    if (length <= 0.0)
        return areas;
    for (const auto& loop : loops)
    {
        const auto left = xForSeconds(loop.in), right = xForSeconds(loop.out);
        if (right > left)
            areas.push_back({left, 0.0f, right - left, (float)getHeight()});
    }
    return areas;
}

// Each loop's band along the top and its edges (LoopBand's look), without the running veil: over the whole
// track's waveform the band and its edges say enough.
void DeckOverview::paintLoops(juce::Graphics& g) const
{
    if (length <= 0.0)
        return;
    for (const auto& loop : loops)
    {
        const auto left = xForSeconds(loop.in), right = xForSeconds(loop.out);
        if (right <= left)
            continue;
        const auto colour = loop.running ? loop.colour : loop.colour.withMultipliedAlpha(loopband::idleAlpha);
        const auto span = juce::Rectangle<float>(left, 0.0f, right - left, (float)getHeight());
        g.setColour(colour);
        g.fillRect(loopband::bandOf(span));
        const auto edge = std::max(1.0f, (float)getWidth() * tickWidthShare);
        g.fillRect(span.withWidth(edge));
        g.fillRect(span.withLeft(span.getRight() - edge));
    }
}

void DeckOverview::paintCues(juce::Graphics& g) const
{
    const auto half = std::max(1.0f, (float)getWidth() * tickWidthShare);
    for (const auto& cue : cues)
    {
        if (cue.time < 0.0 || cue.time > length)
            continue;
        const auto colour = cue.kind == a3t::Cue::Kind::hot ? HotCues::parseColour(cue.colour).value_or(HotCues::defaultColour())
                                                            : palette::selected;
        g.setColour(colour);
        g.fillRect(xForSeconds(cue.time) - half, 0.0f, 2.0f * half, (float)getHeight() * tickHeightShare);
    }
}
