// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The window's page keys (mockup tunes-edit-3d, 2026-12-12): LIVE (the old PLAY page), then the editor's
// 3D · GRID · CUE · STEM · TAGS; no EDIT key, a sub-tab is the way in. Pure (no JUCE), so it can move to a3-library as the shared tab model later.
//
// PLAY is the decks over the library (the library is always PLAY's lower part); EDIT is the editor, its
// sub-tabs on it. The library's own keys (SOURCE, BROWSE, TAGS, PLAYLIST, SEARCH) moved into the
// library's strip, MENU became the gear key at the key row's right end. Every sub-tab has its page (CUE since the
// loops, 2026-12-12); a disabled one would be shown dimmed and do nothing. Selecting the lit key again does nothing, so a key pressed
// twice is one change.
#pragma once

namespace tabs
{
enum class Tab
{
    play,
    edit
};
enum class Sub
{
    threeD,
    grid,
    cue,
    stem, // right of CUE (2026-12-12)
    tags  // the selected deck's track's tags (mockup tunes-tags, 2026-12-17)
};

// What a key asks of the window: nothing; only the lit sub-tab moves (the page stays); show page().
enum class Effect
{
    nothing,
    mark,
    showPage
};

constexpr int tabCount = 2, subCount = 5;
// The keys left to right; tabAt(i) for 0 <= i < tabCount, subAt(i) for 0 <= i < subCount.
Tab tabAt(int index);
Sub subAt(int index);

class TabModel
{
public:
    static const char* name(Tab);
    static const char* name(Sub);
    static bool enabled(Sub);

    Tab active() const { return activeTab; }
    Sub activeSub() const { return sub; }

    bool lit(Tab) const;
    bool lit(Sub) const;

    Effect select(Tab);
    // A sub-tab selects EDIT with it.
    Effect select(Sub);

private:
    Tab activeTab = Tab::play;
    Sub sub = Sub::threeD;
};
} // namespace tabs
