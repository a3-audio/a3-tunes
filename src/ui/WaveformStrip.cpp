// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "WaveformStrip.h"

#include "Palette.h"

#include <cmath>
#include <limits>

namespace
{
// Shares of the strip's own size.
constexpr float labelShare = 0.11f;     // of the width: the name column
constexpr float playheadShare = 0.5f;   // of the wave area's width
constexpr float markerHeightShare = 0.9f;
constexpr float markerWidthShare = 0.004f;
constexpr float hitReachShare = 0.012f; // of the wave area's width: a marker's click reach
constexpr float peakHeightShare = 0.92f;
constexpr float textHeightShare = 0.28f; // of a row

juce::String stemName(const LoadedTrack& track, int audioTrack)
{
    const auto slot = audioTrack - 1;
    if (slot >= 0 && slot < a3t::numStems)
    {
        const auto& label = track.open.data.stems[(size_t)slot].label;
        if (label.isNotEmpty())
            return label;
    }
    return juce::String(audioTrack);
}
} // namespace

WaveformStrip::WaveformStrip()
{
    setOpaque(true);
}

void WaveformStrip::setTrack(std::shared_ptr<const LoadedTrack> newTrack)
{
    track = std::move(newTrack);
    selected = -1;
    eventSeconds.clear();
    if (track != nullptr)
        for (const auto& event : track->events)
            eventSeconds.push_back(beatToSeconds(track->open.data, event.beat)
                                       .value_or(std::numeric_limits<double>::quiet_NaN()));
    rebuildRows();
}

void WaveformStrip::setMode(StripMode mode)
{
    if (mode == stripMode)
        return;
    stripMode = mode;
    rebuildRows();
}

void WaveformStrip::rebuildRows()
{
    rows = track != nullptr ? rowsFor(stripMode, track->audioTracks()) : std::vector<int>{};
    rowNames.clear();
    for (auto audioTrack : rows)
        rowNames.push_back(audioTrack == 0 ? juce::String("ORIGINAL") : stemName(*track, audioTrack).toUpperCase());
    repaint();
}

void WaveformStrip::setPlayheadSeconds(double seconds)
{
    if (!std::isfinite(seconds) || seconds == playhead)
        return;
    playhead = seconds;
    repaint();
}

void WaveformStrip::setSpanSeconds(double seconds)
{
    span = juce::jlimit(minStripSpanSeconds, maxStripSpanSeconds, seconds);
    repaint();
}

void WaveformStrip::zoomBy(float wheelDelta)
{
    setSpanSeconds(zoomedSpan(span, wheelDelta));
}

void WaveformStrip::setSelectedEvent(int index)
{
    const auto count = track != nullptr ? (int)track->events.size() : 0;
    selected = index >= 0 && index < count ? index : -1;
    repaint();
}

juce::Rectangle<int> WaveformStrip::waveArea() const
{
    auto area = getLocalBounds();
    area.removeFromLeft(juce::roundToInt((float)getWidth() * labelShare));
    return area;
}

juce::Rectangle<int> WaveformStrip::rowArea(int row) const
{
    const auto count = rowCount();
    if (row < 0 || row >= count)
        return {};
    const auto top = getHeight() * row / count;
    const auto bottom = getHeight() * (row + 1) / count;
    return {0, top, getWidth(), bottom - top};
}

waveformColumns::Grid WaveformStrip::grid() const
{
    const auto width = waveArea().getWidth();
    return waveformColumns::gridFor(playhead, span, width, (double)width * playheadShare);
}

float WaveformStrip::xForSeconds(double seconds) const
{
    return (float)waveArea().getX() + (float)waveformColumns::timeToX(seconds, grid());
}

double WaveformStrip::secondsAtX(float x) const
{
    const auto g = grid();
    return ((double)(x - (float)waveArea().getX()) + (double)g.originColumn) * g.secondsPerColumn;
}

int WaveformStrip::rowAt(float y) const
{
    for (int row = 0; row < rowCount(); ++row)
        if (y >= (float)rowArea(row).getY() && y < (float)rowArea(row).getBottom())
            return row;
    return -1;
}

juce::Rectangle<int> WaveformStrip::noticeArea(int row) const
{
    const auto area = rowArea(row).getIntersection(waveArea());
    return area.withTrimmedLeft(juce::roundToInt((float)area.getWidth() * (playheadShare + 0.05f)));
}

juce::String WaveformStrip::notice() const
{
    if (track == nullptr)
        return "no track";
    if (!track->waveform)
        return "no waveform";
    return {};
}

juce::Colour WaveformStrip::rowColour(int row) const
{
    return rows[(size_t)row] == 0 ? palette::original : palette::stem(rows[(size_t)row] - 1);
}

void WaveformStrip::paint(juce::Graphics& g)
{
    g.fillAll(palette::background);
    g.setColour(palette::panel);
    g.fillRect(getLocalBounds().withRight(waveArea().getX()));

    for (int row = 0; row < rowCount(); ++row)
    {
        paintPeaks(g, row);
        if (stripMode == StripMode::stems)
            paintMarkers(g, row);
        g.setColour(palette::outline);
        g.drawHorizontalLine(rowArea(row).getBottom() - 1, 0.0f, (float)getWidth());
    }
    paintLabels(g);

    const auto x = (float)waveArea().getX() + (float)waveArea().getWidth() * playheadShare;
    g.setColour(palette::playhead);
    g.drawLine(x, 0.0f, x, (float)getHeight(), std::max(1.0f, (float)getWidth() * 0.0015f));
}

void WaveformStrip::paintLabels(juce::Graphics& g) const
{
    for (int row = 0; row < rowCount(); ++row)
    {
        const auto area = rowArea(row).withRight(waveArea().getX());
        g.setColour(rowColour(row));
        g.setFont(juce::FontOptions(std::min((float)area.getHeight() * textHeightShare, (float)area.getWidth() * 0.16f)));
        g.drawFittedText(rowNames[(size_t)row], area.reduced(area.getWidth() / 12, 0), juce::Justification::centredLeft, 1);
    }
}

void WaveformStrip::paintPeaks(juce::Graphics& g, int row) const
{
    const auto area = rowArea(row).getIntersection(waveArea());
    if (!track->waveform)
    {
        // Beside the playhead, not under it.
        g.setColour(palette::textDim);
        g.setFont(juce::FontOptions((float)area.getHeight() * textHeightShare));
        g.drawText("no waveform", noticeArea(row), juce::Justification::centred, false);
        return;
    }

    const auto& waveform = *track->waveform;
    const auto g0 = grid();
    const auto cps = (double)waveform.columnsPerSecond;
    const auto centre = (float)area.getCentreY();
    const auto scale = (float)area.getHeight() * 0.5f * peakHeightShare / 127.0f;
    g.setColour(rowColour(row));
    for (int x = 0; x < area.getWidth(); ++x)
    {
        const auto k = g0.originColumn + x;
        const auto first = (long long)std::floor(waveformColumns::columnStart(k, g0) * cps);
        const auto end = std::max(first + 1, (long long)std::ceil(waveformColumns::columnEnd(k, g0) * cps));
        const auto [low, high] = peakRange(waveform, rows[(size_t)row], first, end);
        if (low == 0 && high == 0)
            continue;
        const auto px = (float)(area.getX() + x);
        g.fillRect(px, centre - (float)high * scale, 1.0f, std::max(1.0f, (float)(high - low) * scale));
    }
}

void WaveformStrip::paintMarkers(juce::Graphics& g, int row) const
{
    const auto stem = rows[(size_t)row] - 1;
    const auto area = rowArea(row).getIntersection(waveArea());
    const auto width = std::max(2.0f, (float)area.getWidth() * markerWidthShare);
    const auto height = (float)area.getHeight() * markerHeightShare;
    for (size_t i = 0; i < track->events.size(); ++i)
    {
        if (track->events[i].stem != stem || !std::isfinite(eventSeconds[i]))
            continue;
        const auto x = xForSeconds(eventSeconds[i]);
        if (x + width < (float)area.getX() || x - width > (float)area.getRight())
            continue;
        g.setColour((int)i == selected ? palette::selected : palette::marker);
        g.fillRect(juce::Rectangle<float>(x - width * 0.5f, (float)area.getCentreY() - height * 0.5f, width, height)
                       .getIntersection(area.toFloat()));
    }
}

void WaveformStrip::resized()
{
    repaint();
}

void WaveformStrip::clickAt(juce::Point<float> point)
{
    if (track == nullptr || !waveArea().toFloat().contains(point))
        return;
    const auto seconds = secondsAtX(point.x);
    const auto row = rowAt(point.y);
    if (stripMode == StripMode::stems && row >= 0)
    {
        const auto reach = (double)((float)waveArea().getWidth() * hitReachShare) * grid().secondsPerColumn;
        const auto hit = eventAt(track->events, track->open.data, rows[(size_t)row] - 1, seconds, reach);
        if (hit >= 0)
        {
            setSelectedEvent(hit);
            if (onSelectEvent)
                onSelectEvent(hit);
            return;
        }
    }
    const auto length = track->open.layout.sampleRate > 0
                            ? (double)track->open.layout.lengthFrames / track->open.layout.sampleRate
                            : 0.0;
    if (onSeek)
        onSeek(juce::jlimit(0.0, length, seconds));
}

void WaveformStrip::mouseDown(const juce::MouseEvent& event)
{
    clickAt(event.position);
}

void WaveformStrip::mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    zoomBy(wheel.deltaY * 4.0f);
}
