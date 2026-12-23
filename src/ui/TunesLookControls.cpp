// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// TunesLook for what is not a text key: fields, combo boxes, menus, scrollbars, a table's header, tooltips.
#include "ListRow.h"
#include "Palette.h"
#include "Surface.h"
#include "TunesLook.h"

#include <algorithm>

namespace
{
constexpr float hairline = 1.0f;

// A menu is as dark as the list under it, and its rows reach its edges: this line, drawn over them, parts the two.
struct MenuEdge : juce::ImageEffectFilter
{
    void applyEffect(juce::Image& menu, juce::Graphics& g, float scale, float alpha) override
    {
        g.setOpacity(alpha);
        g.drawImageAt(menu, 0, 0);
        g.setColour(palette::outline.withMultipliedAlpha(alpha));
        g.drawRect(menu.getBounds(), std::max(1, juce::roundToInt(scale)));
    }
};

keyface::Face boxFace(const juce::ComboBox& box, bool down)
{
    keyface::Condition condition;
    condition.enabled = box.isEnabled();
    condition.here = box.isPopupActive();
    condition.down = down && !condition.here;
    condition.over = box.isMouseOver(true);
    return keyface::faceOf(keyface::stateOf(condition), {});
}

keyface::Face raisedFace(bool over, bool down)
{
    keyface::Condition condition;
    condition.over = over;
    condition.down = down;
    return keyface::faceOf(keyface::stateOf(condition), {});
}

// A square-cornered raised strip over the full height of `area`; the seat at its left and right is cut off.
void paintStrip(juce::Graphics& g, juce::Rectangle<int> area, const keyface::Face& face)
{
    surface::paintKey(g, area.toFloat().expanded(hairline, 0.0f), face, 0.0f);
}

void paintSortArrow(juce::Graphics& g, juce::Rectangle<float> area, bool upwards)
{
    juce::Path arrow;
    const auto base = upwards ? area.getBottom() : area.getY();
    arrow.addTriangle(area.getX(), base, area.getRight(), base, area.getCentreX(), upwards ? area.getY() : area.getBottom());
    g.fillPath(arrow);
}
} // namespace

void TunesLook::setControlColours()
{
    const auto unpainted = juce::Colours::transparentBlack; // the surface is painted here
    setColour(juce::TextEditor::backgroundColourId, unpainted);
    setColour(juce::TextEditor::outlineColourId, unpainted);
    setColour(juce::TextEditor::textColourId, palette::text);
    setColour(juce::TextEditor::highlightColourId, palette::rowSelected);
    setColour(juce::TextEditor::highlightedTextColourId, palette::inkBright);
    setColour(juce::TextEditor::focusedOutlineColourId, palette::focusLine);
    setColour(juce::CaretComponent::caretColourId, palette::text);
    setColour(juce::ComboBox::textColourId, palette::text);
    setColour(juce::PopupMenu::backgroundColourId, palette::well);
    setColour(juce::PopupMenu::textColourId, palette::text);
    setColour(juce::PopupMenu::headerTextColourId, palette::textDim);
    setColour(juce::TooltipWindow::backgroundColourId, unpainted);
    setColour(juce::TooltipWindow::outlineColourId, unpainted);
    setColour(juce::TooltipWindow::textColourId, palette::text);
}

// ---- text fields -------------------------------------------------------------------------------------------------

void TunesLook::fillTextEditorBackground(juce::Graphics& g, int width, int height, juce::TextEditor&)
{
    const auto field = juce::Rectangle<int>(width, height).toFloat();
    surface::paintWell(g, field, surface::keyCorner(field));
}

void TunesLook::drawTextEditorOutline(juce::Graphics& g, int width, int height, juce::TextEditor& field)
{
    paintFieldState(g, juce::Rectangle<int>(width, height).toFloat(), field.hasKeyboardFocus(true) && !field.isReadOnly(),
                    field.isEnabled(), field.getProperties()[inList]);
}

void TunesLook::paintFieldState(juce::Graphics& g, juce::Rectangle<float> field, bool typing, bool enabled, bool inAList)
{
    const auto corner = surface::keyCorner(field);
    if (!enabled) // JUCE draws a disabled field's text at full strength
    {
        g.setColour(palette::well.withAlpha(1.0f - keyface::disabledAlpha));
        g.fillRoundedRectangle(field, corner);
        return;
    }
    if (!typing && !inAList)
        return;
    g.setColour(typing ? palette::focusLine : palette::outline);
    g.drawRoundedRectangle(field.reduced(hairline * 0.5f), corner, hairline);
}

// ---- combo boxes -------------------------------------------------------------------------------------------------

void TunesLook::drawComboBox(juce::Graphics& g, int width, int height, bool down, int, int, int, int, juce::ComboBox& box)
{
    const auto face = boxFace(box, down);
    surface::paintKey(g, juce::Rectangle<int>(width, height).toFloat(), face);

    constexpr float arrowRight = 12.0f, arrowWidth = 10.0f, arrowHeight = 5.0f, stroke = 2.0f; // inside JUCE's 30 px for it
    const auto left = (float)width - arrowRight - arrowWidth, top = ((float)height - arrowHeight) * 0.5f;
    juce::Path arrow;
    arrow.startNewSubPath(left, top);
    arrow.lineTo(left + arrowWidth * 0.5f, top + arrowHeight);
    arrow.lineTo(left + arrowWidth, top);
    g.setColour(face.inkSeen());
    g.strokePath(arrow, juce::PathStrokeType(stroke));
}

// The box is one key: its text lets the mouse through, or the box would not hear that the mouse is on it.
juce::Label* TunesLook::createComboBoxTextBox(juce::ComboBox& box)
{
    auto* text = LookAndFeel_V4::createComboBoxTextBox(box);
    text->setInterceptsMouseClicks(false, false);
    return text;
}

// ---- menus -------------------------------------------------------------------------------------------------------

void TunesLook::drawPopupMenuBackgroundWithOptions(juce::Graphics& g, int, int, const juce::PopupMenu::Options&)
{
    g.fillAll(palette::well);
}

// The ground is the lists'; JUCE lays out the rest (tick, words, shortcut, arrow), so it is told nothing of the state.
void TunesLook::drawPopupMenuItemWithOptions(juce::Graphics& g, const juce::Rectangle<int>& area, bool highlighted,
                                             const juce::PopupMenu::Item& item, const juce::PopupMenu::Options&)
{
    const auto face = listrow::faceOf(item.isTicked, highlighted, item.isEnabled);
    g.setColour(face.ground);
    g.fillRect(area);
    const auto ownInk = item.colour != juce::Colour();
    const auto ink = ownInk ? item.colour.withMultipliedAlpha(face.ink.getFloatAlpha()) : face.ink;
    const auto opensMenu = item.subMenu != nullptr && (item.itemID == 0 || item.subMenu->getNumItems() > 0);
    drawPopupMenuItem(g, area, item.isSeparator, true, false, item.isTicked, opensMenu, item.text, item.shortcutKeyDescription,
                      item.image.get(), &ink);
}

void TunesLook::preparePopupMenuWindow(juce::Component& window)
{
    static MenuEdge edge; // holds nothing; a menu may outlive the look it was opened with
    window.setComponentEffect(&edge);
}

// ---- scrollbars --------------------------------------------------------------------------------------------------

void TunesLook::drawScrollbar(juce::Graphics& g, juce::ScrollBar&, int x, int y, int width, int height, bool vertical,
                              int thumbStart, int thumbSize, bool over, bool down)
{
    const auto track = juce::Rectangle<int>(x, y, width, height).toFloat();
    const auto corner = std::min(track.getWidth(), track.getHeight()) * 0.5f;
    surface::paintWell(g, track, corner);
    if (thumbSize <= 0)
        return;
    const auto start = (float)thumbStart, size = (float)thumbSize;
    const auto thumb = vertical ? track.withY(start).withHeight(size) : track.withX(start).withWidth(size);
    surface::paintKey(g, thumb, raisedFace(over, down), corner);
}

// ---- a table's header --------------------------------------------------------------------------------------------

void TunesLook::drawTableHeaderBackground(juce::Graphics& g, juce::TableHeaderComponent& header)
{
    paintStrip(g, header.getLocalBounds(), raisedFace(false, false));
}

void TunesLook::drawTableHeaderColumn(juce::Graphics& g, juce::TableHeaderComponent&, const juce::String& name, int, int width,
                                      int height, bool over, bool down, int flags)
{
    using Header = juce::TableHeaderComponent;
    const auto sorted = (flags & (Header::sortedForwards | Header::sortedBackwards)) != 0;
    auto area = juce::Rectangle<int>(width, height);
    g.setColour(palette::seat);
    g.fillRect(area.removeFromRight(1));
    if (over || down)
        paintStrip(g, area, raisedFace(over, down));

    constexpr int side = 4; // JUCE's inset, the cells' too
    area.reduce(side, 0);
    const auto font = juce::Font(juce::FontOptions((float)height * 0.5f, sorted ? juce::Font::bold : juce::Font::plain));
    g.setFont(font);
    g.setColour(sorted || down ? palette::inkBright : palette::original);
    if (!sorted)
        return g.drawFittedText(name, area, juce::Justification::centredLeft, 1);

    const auto arrowWidth = juce::roundToInt((float)height * 0.3f), gap = arrowWidth / 2;
    const auto wanted = juce::GlyphArrangement::getStringWidthInt(font, name) + 1;
    const auto words = area.removeFromLeft(std::max(0, std::min(wanted, area.getWidth() - gap - arrowWidth)));
    g.drawFittedText(name, words, juce::Justification::centredLeft, 1);
    const auto arrow = area.withTrimmedLeft(gap).removeFromLeft(arrowWidth).toFloat();
    paintSortArrow(g, arrow.withSizeKeepingCentre(arrow.getWidth(), arrow.getWidth() * 0.8f),
                   (flags & Header::sortedForwards) != 0);
}

// ---- tooltips ----------------------------------------------------------------------------------------------------

void TunesLook::drawTooltip(juce::Graphics& g, const juce::String& text, int width, int height)
{
    constexpr float corner = 5.0f;
    g.fillAll(palette::seat); // the window is a rectangle
    auto face = keyface::faceOf(keyface::State::idle, {});
    face.top = face.bottom = palette::key; // something to read, not to press: flat
    face.seat = palette::outline;
    surface::paintKey(g, juce::Rectangle<int>(width, height).toFloat(), face, corner);
    LookAndFeel_V4::drawTooltip(g, text, width, height); // the words: its own ground and outline are transparent
}
