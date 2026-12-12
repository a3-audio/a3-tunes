// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "EditPage.h"

#include <SphereView.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>

// The polar view's bar under it on the EDIT page (mockup tunes-edit-3d, 2026-12-12): Top | Side | 3D tilt, the
// shown view lit. The sphere's own tabs are hidden; these keys set its view.
class ViewKeys : public juce::Component
{
public:
    // The sphere outlives the keys (the window holds both).
    explicit ViewKeys(SphereView&);
    ~ViewKeys() override;

    void setKeys(const editpage::Keys&);
    // The sphere's view, after it changed elsewhere.
    void refresh();
    juce::TextButton& key(SphereView::View view) { return buttons[(size_t)view]; }

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    SphereView& sphere;
    editpage::Keys keys;
    editpage::KeyLook keyLook; // before the keys that use it: it goes last
    std::array<juce::TextButton, 3> buttons;

    JUCE_DECLARE_NON_COPYABLE(ViewKeys)
};
