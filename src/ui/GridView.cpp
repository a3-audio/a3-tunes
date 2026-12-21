// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "GridView.h"

#include "Palette.h"
#include "StripModel.h"

#include <algorithm>
#include <cmath>

namespace
{
constexpr float rulerShare = 0.035f;      // the bar numbers' strip along the top, of the height
constexpr float peakHeightShare = 0.9f;  // of half the waves' height
constexpr float peakAlpha = 0.8f;
constexpr float beatAlpha = 0.13f, barAlpha = 0.6f;
constexpr float lineWidthShare = 0.001f; // of the width, at least a pixel; a bar line twice that
constexpr float playheadWidthShare = 0.0012f;
constexpr float rulerFontShare = 0.8f;   // of the ruler's height
} // namespace

void GridView::setTrack(std::shared_ptr<const LoadedTrack> newTrack)
{
    if (newTrack != track)
        view.recentre();
    track = std::move(newTrack);
    repaint();
}

void GridView::setGrid(const BeatGridEdit* newGrid)
{
    grid = newGrid;
    repaint();
}

void GridView::setPlayheadSeconds(double seconds)
{
    if (!std::isfinite(seconds) || seconds == playhead)
        return;
    playhead = seconds;
    repaint();
}

void GridView::setSpanSeconds(double seconds)
{
    span = std::clamp(seconds, minStripSpanSeconds, maxStripSpanSeconds);
    repaint();
}

double GridView::trackSeconds() const
{
    if (track == nullptr || track->open.layout.sampleRate <= 0)
        return 0.0;
    return (double)track->open.layout.lengthFrames / track->open.layout.sampleRate;
}

double GridView::viewAnchorSeconds() const
{
    return view.anchor(playhead, trackSeconds());
}

float GridView::xForSeconds(double seconds) const
{
    return (float)((seconds - startSeconds()) / span * (double)getWidth());
}

double GridView::secondsAtX(float x) const
{
    return startSeconds() + (double)x / std::max(1, getWidth()) * span;
}

void GridView::collectLines() const
{
    if (grid == nullptr)
    {
        lines.clear();
        return;
    }
    grid->linesBetween(startSeconds(), startSeconds() + span, lines);
}

std::vector<float> GridView::barLinesShown() const
{
    collectLines();
    std::vector<float> xs;
    for (const auto& line : lines)
        if (line.bar)
            xs.push_back(xForSeconds(line.seconds));
    return xs;
}

std::vector<float> GridView::beatLinesShown() const
{
    collectLines();
    std::vector<float> xs;
    for (const auto& line : lines)
        if (!line.bar)
            xs.push_back(xForSeconds(line.seconds));
    return xs;
}

void GridView::recentre()
{
    view.recentre();
    repaint();
}

void GridView::clickAt(juce::Point<float> point)
{
    if (track == nullptr || !onSeek)
        return;
    const auto seconds = std::max(0.0, secondsAtX(point.x));
    view.recentre();
    onSeek(seconds);
}

void GridView::mouseDown(const juce::MouseEvent& e)
{
    clickAt(e.position);
}

void GridView::mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
{
    if (const auto seconds = wheelScrollSeconds(wheel, event.mods, span))
    {
        view.scrollBy(*seconds, playhead, trackSeconds());
        repaint();
    }
    else if (event.mods.isCtrlDown())
        setSpanSeconds(zoomedSpan(span, wheel.deltaY));
}

void GridView::paintPeaks(juce::Graphics& g, juce::Rectangle<int> area) const
{
    if (!track->waveform || track->waveform->columnsPerSecond <= 0)
    {
        g.setColour(palette::textDim);
        g.drawText("no waveform", area, juce::Justification::centred, false);
        return;
    }
    const auto& waveform = *track->waveform;
    const auto perSecond = (double)waveform.columnsPerSecond;
    const auto centre = (float)area.getCentreY();
    const auto scale = (float)area.getHeight() * 0.5f * peakHeightShare / 127.0f;
    g.setColour(palette::original.withAlpha(peakAlpha));
    for (int x = 0; x < area.getWidth(); ++x)
    {
        const auto first = (long long)std::floor(secondsAtX((float)x) * perSecond);
        const auto end = std::max(first + 1, (long long)std::floor(secondsAtX((float)(x + 1)) * perSecond));
        const auto [low, high] = mixedPeakRange(waveform, first, end);
        g.fillRect(peakColumnRect((float)(area.getX() + x), centre, scale, low, high));
    }
}

void GridView::paint(juce::Graphics& g)
{
    g.fillAll(palette::background);
    if (track == nullptr)
        return;
    const auto bounds = getLocalBounds();
    const auto ruler = bounds.withHeight(juce::roundToInt((float)getHeight() * rulerShare));
    paintPeaks(g, bounds.withTrimmedTop(ruler.getHeight()));

    collectLines();
    const auto width = std::max(1.0f, (float)getWidth() * lineWidthShare);
    g.setFont(juce::FontOptions((float)ruler.getHeight() * rulerFontShare));
    for (const auto& line : lines)
    {
        const auto x = xForSeconds(line.seconds);
        const auto w = line.bar ? width * 2.0f : width;
        g.setColour(line.bar ? palette::selected.withAlpha(barAlpha) : palette::text.withAlpha(beatAlpha));
        g.fillRect(x - w * 0.5f, 0.0f, w, (float)getHeight());
        if (line.bar)
        {
            g.setColour(palette::textDim);
            g.drawText(juce::String(line.barNumber), juce::Rectangle<float>(x + w * 2.0f, 0.0f, (float)ruler.getHeight() * 3.0f,
                                                                           (float)ruler.getHeight()),
                       juce::Justification::centredLeft, false);
        }
    }
    const auto x = xForSeconds(playhead);
    const auto playheadWidth = std::max(2.0f, (float)getWidth() * playheadWidthShare);
    g.setColour(palette::playhead);
    g.fillRect(x - playheadWidth * 0.5f, 0.0f, playheadWidth, (float)getHeight());
}
