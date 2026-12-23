// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "JumpTile.h"

#include "Palette.h"
#include "Surface.h"
#include "TunesLook.h"

#include <algorithm>

namespace
{
constexpr int keys = 3;
constexpr float arrowOfHeight = 0.36f, arrowOfWidth = 0.6f; // the triangle's height: of the key's height, at most of its width
constexpr float arrowWidthShare = 0.85f;                    // its width, of its height

juce::String beatsWord(int beats)
{
    return juce::String(beats) + (beats == 1 ? " beat" : " beats");
}
} // namespace

JumpTile::ArrowKey::ArrowKey(const juce::String& name, beatjump::Direction way) : juce::Button(name), direction(way)
{
    setWantsKeyboardFocus(false);
}

void JumpTile::ArrowKey::paintButton(juce::Graphics& g, bool highlighted, bool down)
{
    keyface::Condition condition;
    condition.enabled = isEnabled();
    condition.over = highlighted;
    condition.down = down;
    const auto face = keyface::faceOf(keyface::stateOf(condition), palette::lit);
    const auto bounds = getLocalBounds().toFloat();
    surface::paintKey(g, bounds, face);

    const auto height = std::min(bounds.getHeight() * arrowOfHeight, bounds.getWidth() * arrowOfWidth);
    const auto area = bounds.withSizeKeepingCentre(height * arrowWidthShare, height);
    const auto ahead = direction == beatjump::Direction::forward;
    const auto base = ahead ? area.getX() : area.getRight(), tip = ahead ? area.getRight() : area.getX();
    juce::Path triangle;
    triangle.addTriangle(base, area.getY(), tip, area.getCentreY(), base, area.getBottom());
    g.setColour(face.inkSeen());
    g.fillPath(triangle);
}

JumpTile::JumpTile(const juce::String& deckLetter)
    : back(deckLetter + " beat jump back", beatjump::Direction::back),
      forward(deckLetter + " beat jump forward", beatjump::Direction::forward)
{
    size.setName(deckLetter + " beat jump size");
    size.setWantsKeyboardFocus(false);
    size.getProperties().set(TunesLook::sign, true); // two digits on a narrow key
    for (juce::Component* key : std::initializer_list<juce::Component*>{&back, &size, &forward})
        addAndMakeVisible(key);
    backEdges.onEdge = [this](bool down) {
        if (down && onJump)
            onJump(beatjump::Direction::back);
    };
    forwardEdges.onEdge = [this](bool down) {
        if (down && onJump)
            onJump(beatjump::Direction::forward);
    };
    size.onClick = [this] {
        if (onSize)
            onSize(beatjump::nextSize(shown.beats));
    };
    show({});
}

void JumpTile::show(const Shown& now)
{
    shown = now;
    for (juce::Component* key : std::initializer_list<juce::Component*>{&back, &size, &forward})
        key->setEnabled(now.usable);
    size.setButtonText(juce::String(now.beats));
    const auto whyNot = juce::String("BEAT JUMP needs a track with a beat grid");
    const auto way = [&now](const juce::String& word, const juce::String& key) {
        return "BEAT JUMP: " + beatsWord(now.beats) + " " + word + ", a running loop goes along (" + key + " on the selected deck)";
    };
    back.setTooltip(now.usable ? way("back", "Alt+Left") : whyNot);
    forward.setTooltip(now.usable ? way("forward", "Alt+Right") : whyNot);
    size.setTooltip(now.usable ? juce::String("BEAT JUMP's size in beats, for both decks: a tap steps through 1, 2, 4, 8, 16, 32") : whyNot);
}

void JumpTile::setGap(int newGap)
{
    gap = newGap;
    resized();
}

void JumpTile::resized()
{
    auto area = getLocalBounds().reduced(gap);
    const auto width = (area.getWidth() - (keys - 1) * gap) / keys;
    back.setBounds(area.removeFromLeft(width));
    forward.setBounds(area.removeFromRight(width));
    size.setBounds(area.reduced(gap, 0));
}

void JumpTile::visibilityChanged()
{
    backEdges.check();
    forwardEdges.check();
}
