// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "WaveformStrip.h"

#include "Palette.h"

#include <array>
#include <cmath>
#include <optional>

namespace
{
// Shares of the strip's own size.
constexpr float labelShare = 0.11f;     // of the width: the name column
constexpr float playheadShare = 0.5f;   // of the wave area's width
constexpr float peakHeightShare = 0.92f;
constexpr float textHeightShare = 0.28f; // of a row

// The deck's marker look (StemDeck's EventMarkerView), so a track reads the same in both.
constexpr float runAlpha = 0.3f;         // a run's band: the waveform reads through it; a path's part twice over
constexpr float dimAlpha = 0.3f, dimLetterAlpha = 0.7f; // an inactive event
constexpr float cornerShare = 0.25f;     // of a block's height
constexpr float outlineShare = 0.15f;    // the selection's outline, of a block's height
constexpr float letterShare = 0.85f;     // of a block's height
constexpr float edgeShare = 0.5f;        // a pos or width block against a shot's (eventmarkers)

juce::Rectangle<float> toJuce(const eventmarkers::Rect& r)
{
    return {r.x, r.y, r.w, r.h};
}

const juce::String& glyphString(eventmarkers::Kind kind)
{
    static const std::array<juce::String, eventmarkers::glyphCount> glyphs = [] {
        std::array<juce::String, eventmarkers::glyphCount> texts;
        for (int i = 0; i < eventmarkers::glyphCount; ++i)
            texts[(size_t)i] = juce::String::fromUTF8(eventmarkers::glyphText(i));
        return texts;
    }();
    return glyphs[(size_t)eventmarkers::glyphIndex(kind)];
}

// Where a run lies: a lane's middle (a shot), its top edge (a pos) or its bottom edge (a width).
constexpr size_t placesPerLane = 3, places = (size_t)eventmarkers::laneCount * placesPerLane;

size_t placeOf(const eventmarkers::Marker& m)
{
    const auto lane = (size_t)juce::jlimit(0, eventmarkers::laneCount - 1, m.stem);
    const auto isPos = m.kind == eventmarkers::Kind::posSet || m.kind == eventmarkers::Kind::posReset;
    const auto band = eventmarkers::isShot(m.kind) ? 0 : isPos ? 1 : 2;
    return lane * placesPerLane + (size_t)band;
}

// Bands of one place that overlap or touch are filled as one, as on the deck: a fill per run of
// them, not per event, and an even alpha where they meet. A place's bands come in order of their
// start (the events are sorted by beat).
class MergedRuns
{
public:
    explicit MergedRuns(juce::Graphics& graphics) : g(graphics) {}

    // Fills the bands still open; call it once all are added.
    void finish()
    {
        for (size_t place = 0; place < places; ++place)
            flush(place);
    }

    void add(size_t place, int stem, const eventmarkers::Rect& band)
    {
        auto& run = open[place];
        if (run && band.x <= run->x + run->w)
        {
            run->w = std::max(run->x + run->w, band.x + band.w) - run->x;
            return;
        }
        flush(place);
        run = band;
        stems[place] = stem;
    }

private:
    void flush(size_t place)
    {
        if (open[place])
        {
            g.setColour(palette::stem(stems[place]).withAlpha(runAlpha));
            g.fillRect(toJuce(*open[place]));
        }
        open[place].reset();
    }

    juce::Graphics& g;
    std::array<std::optional<eventmarkers::Rect>, places> open;
    std::array<int, places> stems{};
};

// Each event's run from its marker on, and the part of it its path covers once more, brighter.
void paintRuns(juce::Graphics& g, const std::vector<StripMarker>& markers, const eventmarkers::Window& window)
{
    MergedRuns runs(g), paths(g);
    for (const auto& m : markers)
    {
        if (!m.shown)
            continue;
        if (const auto band = eventmarkers::lengthRect(m.marker, m.seconds, m.runEndSeconds, window))
            runs.add(placeOf(m.marker), m.marker.stem, *band);
        if (m.pathEndSeconds <= m.seconds || m.pathEndSeconds >= m.runEndSeconds)
            continue;
        if (const auto path = eventmarkers::lengthRect(m.marker, m.seconds, m.pathEndSeconds, window))
            paths.add(placeOf(m.marker), m.marker.stem, *path);
    }
    runs.finish();
    paths.finish();
}

size_t markersInView(const std::vector<StripMarker>& markers, const eventmarkers::Window& window)
{
    size_t inView = 0;
    for (const auto& m : markers)
        if (m.shown && eventmarkers::markerRect(m.marker, m.seconds, window))
            ++inView;
    return inView;
}

// A block in its stem's colour, dim when inactive, its letter cut out in the background's colour.
// Unlettered (too many in view) its corners are square: a path per marker is what hundreds of
// them cannot afford. A pos or width block, half of which lies in the neighbouring lane, carries a
// hairline in the background's colour. The selected one keeps its letter and gets a white outline;
// one of the editor's stem (eventmarkers::highlighted) a hairline in the colour the sphere rings it with.
void paintMarker(juce::Graphics& g, const StripMarker& m, const eventmarkers::Window& window, bool lettersFit,
                 bool selected, bool highlighted)
{
    const auto r = eventmarkers::markerRect(m.marker, m.seconds, window);
    if (!r)
        return;
    const auto rect = toJuce(*r);
    const auto colour = palette::stem(m.marker.stem);
    const auto lettered = lettersFit || selected;
    const auto corner = rect.getHeight() * cornerShare;

    g.setColour(m.marker.active ? colour : colour.withAlpha(dimAlpha));
    if (lettered)
        g.fillRoundedRectangle(rect, corner);
    else
        g.fillRect(rect);

    if (lettered)
    {
        if (!eventmarkers::isShot(m.marker.kind))
        {
            g.setColour(palette::background);
            g.drawRoundedRectangle(rect, corner, 1.0f);
        }
        const auto shotHeight = window.height / (float)eventmarkers::laneCount * eventmarkers::heightShare;
        const auto blockHeight = eventmarkers::isShot(m.marker.kind) ? shotHeight : shotHeight * edgeShare;
        g.setFont(juce::FontOptions(blockHeight * letterShare, juce::Font::bold));
        g.setColour(m.marker.active ? palette::background : colour.withAlpha(dimLetterAlpha));
        g.drawText(glyphString(m.marker.kind), rect, juce::Justification::centred, false);
    }

    if (highlighted && !selected)
    {
        g.setColour(palette::selected);
        g.drawRect(rect.expanded(1.0f), eventmarkers::highlightOutline(window));
    }
    if (!selected)
        return;
    g.setColour(juce::Colours::white);
    const auto outline = std::max(1.0f, rect.getHeight() * outlineShare);
    if (lettered)
        g.drawRoundedRectangle(rect.expanded(1.0f), corner, outline);
    else
        g.drawRect(rect.expanded(1.0f), std::max(1.0f, outline * 0.5f));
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
    setEvents(track != nullptr ? track->events : std::vector<a3t::Event>{});
    rebuildRows();
}

double WaveformStrip::trackSeconds() const
{
    if (track == nullptr || track->open.layout.sampleRate <= 0)
        return 0.0;
    return (double)track->open.layout.lengthFrames / track->open.layout.sampleRate;
}

void WaveformStrip::setEvents(std::vector<a3t::Event> newEvents)
{
    events = std::move(newEvents);
    static const a3t::A3tData noTrack;
    markers.build(events, track != nullptr ? track->open.data : noTrack, trackSeconds());
    if (selected >= (int)events.size())
        selected = -1;
    repaint();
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
        rowNames.push_back(rowName(audioTrack));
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

void WaveformStrip::setSelectedStem(int stem)
{
    if (stem == highlightedStem)
        return;
    highlightedStem = stem;
    repaint();
}

void WaveformStrip::setSelectedEvent(int index)
{
    const auto count = (int)events.size();
    selected = index >= 0 && index < count ? index : -1;
    repaint();
}

juce::String WaveformStrip::rowLabel(int row) const
{
    return row >= 0 && row < rowCount() ? rowNames[(size_t)row] : juce::String();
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
    const auto margin = markerMargin();
    const auto inner = getHeight() - 2 * margin;
    const auto top = margin + inner * row / count;
    const auto bottom = margin + inner * (row + 1) / count;
    return {0, top, getWidth(), bottom - top};
}

// How far, in lane heights, the outermost markers reach beyond their lane: half a pos (or width)
// marker, which straddles the lane's edge, and the selection's outline around it. Asked of the
// shared model, so it follows the markers' size.
static float markerOverhangShare()
{
    eventmarkers::Marker pos;
    pos.kind = eventmarkers::Kind::posSet;
    const eventmarkers::Window oneHighLanes{0.0, 1.0, 1.0e6f, (float)eventmarkers::laneCount};
    const auto rect = eventmarkers::markerRect(pos, 0.0, oneHighLanes);
    return rect ? -rect->y + rect->h * outlineShare : 0.0f;
}

int WaveformStrip::markerMargin() const
{
    if (stripMode != StripMode::stems || rowCount() == 0)
        return 0;
    static const auto share = markerOverhangShare();
    const auto lane = (float)getHeight() / ((float)rowCount() + 2.0f * share);
    return juce::roundToInt(lane * share);
}

waveformColumns::Grid WaveformStrip::grid() const
{
    const auto width = waveArea().getWidth();
    return waveformColumns::gridFor(playhead, span, width, (double)width * playheadShare);
}

eventmarkers::Window WaveformStrip::markerWindow() const
{
    const auto g = grid();
    const auto rowsShown = std::max(1, rowCount());
    return {(double)g.originColumn * g.secondsPerColumn, g.secondsPerColumn, (float)waveArea().getWidth(),
            (float)(getHeight() - 2 * markerMargin()) * (float)eventmarkers::laneCount / (float)rowsShown};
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
        g.setColour(palette::outline);
        g.drawHorizontalLine(rowArea(row).getBottom() - 1, 0.0f, (float)getWidth());
    }
    // Over every row at once: a pos or width marker reaches into the neighbouring lane.
    if (stripMode == StripMode::stems)
        paintMarkers(g);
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
        // The editor's stem: its name lit, as the lit tab key (its lane chooses it).
        if (stripMode == StripMode::stems && rows[(size_t)row] - 1 == highlightedStem)
        {
            g.setColour(palette::outline);
            g.fillRect(area.withTrimmedBottom(1));
        }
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

// The runs first, so no band covers a marker; then the pos and width markers, the shots over them
// (a shot on the same beat leaves their outer half visible), and the selected one last.
void WaveformStrip::paintMarkers(juce::Graphics& g) const
{
    const juce::Graphics::ScopedSaveState state(g);
    g.reduceClipRegion(waveArea());
    g.setOrigin(waveArea().getTopLeft().translated(0, markerMargin()));
    const auto window = markerWindow();
    paintRuns(g, markers.markers(), window);

    // The limit counts the markers in view, not the track's whole list.
    const auto lettersFit = markersInView(markers.markers(), window) <= eventmarkers::maxLetteredMarkers;
    const auto& list = markers.markers();
    for (const auto shots : {false, true})
        for (size_t i = 0; i < list.size(); ++i)
            if (list[i].shown && (int)i != selected && eventmarkers::isShot(list[i].marker.kind) == shots)
                paintMarker(g, list[i], window, lettersFit, false,
                            eventmarkers::highlighted(list[i].marker, highlightedStem));
    if (selected >= 0 && (size_t)selected < list.size() && list[(size_t)selected].shown)
        paintMarker(g, list[(size_t)selected], window, lettersFit, true, false);
}

void WaveformStrip::resized()
{
    repaint();
}

void WaveformStrip::clickAt(juce::Point<float> point)
{
    if (track == nullptr || !getLocalBounds().toFloat().contains(point))
        return;
    if (!waveArea().toFloat().contains(point))
    {
        chooseStemAt(point.y); // a lane's name
        return;
    }
    if (stripMode == StripMode::stems)
    {
        const auto hit = markerAt(markers.markers(), point.x - (float)waveArea().getX(), point.y - (float)markerMargin(),
                                  markerWindow());
        if (hit >= 0)
        {
            setSelectedEvent(hit);
            if (onSelectEvent)
                onSelectEvent(hit);
            return;
        }
        chooseStemAt(point.y);
    }
    if (onSeek)
        onSeek(juce::jlimit(0.0, trackSeconds(), secondsAtX(point.x)));
}

void WaveformStrip::chooseStemAt(float y)
{
    if (stripMode != StripMode::stems || !onSelectStem)
        return;
    for (int row = 0; row < rowCount(); ++row)
        if (rows[(size_t)row] > 0 && (float)rowArea(row).getY() <= y && y < (float)rowArea(row).getBottom())
            onSelectStem(rows[(size_t)row] - 1);
}

void WaveformStrip::mouseDown(const juce::MouseEvent& event)
{
    clickAt(event.position);
}

void WaveformStrip::mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    zoomBy(wheel.deltaY * 4.0f);
}
