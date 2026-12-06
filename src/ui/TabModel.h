// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The window's tabs (CDJ page plan, Phase 1), the same keys as the deck's display:
//   SOURCE · BROWSE · TAGS · PLAYLIST · SEARCH · MENU | PLAY · EDIT, under EDIT: STEM · 3D · GRID.
// Pure (no JUCE), so it can move to a3-library as the shared tab model later.
//
// A tab shows a page. Two pages exist today: the library (SOURCE and BROWSE are its columns) and
// PLAY with EDIT > 3D (one page on a big screen). MENU opens the Settings window and leaves the page
// as it is. TAGS, PLAYLIST, SEARCH, STEM and GRID have no page yet: their keys are shown dimmed and
// do nothing. Selecting the lit key again does nothing, so a key pressed twice is one change.
#pragma once

namespace tabs
{
enum class Tab
{
    source,
    browse,
    tags,
    playlist,
    search,
    menu,
    play,
    edit
};
enum class Sub
{
    stem,
    threeD,
    grid
};
enum class Page
{
    library,
    playEdit
};

// What a key asks of the window: nothing; only the lit key moves (the page stays); show page();
// open the settings.
enum class Effect
{
    nothing,
    mark,
    showPage,
    openMenu
};

constexpr int tabCount = 8, subCount = 3;
// The keys left to right; tabAt(i) for 0 <= i < tabCount, subAt(i) for 0 <= i < subCount.
Tab tabAt(int index);
Sub subAt(int index);

class TabModel
{
public:
    static const char* name(Tab);
    static const char* name(Sub);
    static bool enabled(Tab);
    static bool enabled(Sub);

    Tab active() const { return activeTab; }
    Sub activeSub() const { return sub; }
    Page page() const;

    // The lit key; another key of the shown page is "in view" (enabled ones only).
    bool lit(Tab) const;
    bool lit(Sub) const;
    bool inView(Tab) const;
    // The sub-tabs show with the PLAY / EDIT page.
    bool subTabsShown() const;

    Effect select(Tab);
    // A sub-tab selects EDIT with it.
    Effect select(Sub);

private:
    Effect moveTo(Tab);

    Tab activeTab = Tab::browse;
    Sub sub = Sub::threeD;
};
} // namespace tabs
