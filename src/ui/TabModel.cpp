// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "TabModel.h"

#include <array>
#include <cstddef>

namespace tabs
{
namespace
{
struct TabInfo
{
    const char* name;
    bool enabled;
    Page page; // meaningless for MENU, which opens a window
};

constexpr std::array<TabInfo, tabCount> allTabs{{
    {"SOURCE", true, Page::library},
    {"BROWSE", true, Page::library},
    {"TAGS", false, Page::library},
    {"PLAYLIST", false, Page::library},
    {"SEARCH", false, Page::library},
    {"MENU", true, Page::library},
    {"PLAY", true, Page::playEdit},
    {"EDIT", true, Page::playEdit},
}};

struct SubInfo
{
    const char* name;
    bool enabled;
};

constexpr std::array<SubInfo, subCount> allSubs{{
    {"STEM", false},
    {"3D", true},
    {"GRID", false},
}};

const TabInfo& info(Tab tab)
{
    return allTabs[(std::size_t)tab];
}

const SubInfo& info(Sub sub)
{
    return allSubs[(std::size_t)sub];
}
} // namespace

Tab tabAt(int index)
{
    return static_cast<Tab>(index);
}

Sub subAt(int index)
{
    return static_cast<Sub>(index);
}

const char* TabModel::name(Tab tab)
{
    return info(tab).name;
}

const char* TabModel::name(Sub sub)
{
    return info(sub).name;
}

bool TabModel::enabled(Tab tab)
{
    return info(tab).enabled;
}

bool TabModel::enabled(Sub sub)
{
    return info(sub).enabled;
}

Page TabModel::page() const
{
    return info(activeTab).page;
}

bool TabModel::lit(Tab tab) const
{
    return tab == activeTab;
}

bool TabModel::lit(Sub s) const
{
    return activeTab == Tab::edit && s == sub;
}

bool TabModel::inView(Tab tab) const
{
    return tab != activeTab && tab != Tab::menu && enabled(tab) && info(tab).page == page();
}

bool TabModel::subTabsShown() const
{
    return page() == Page::playEdit;
}

Effect TabModel::select(Tab tab)
{
    if (!enabled(tab) || tab == activeTab)
        return Effect::nothing;
    if (tab == Tab::menu)
        return Effect::openMenu;
    return moveTo(tab);
}

Effect TabModel::select(Sub s)
{
    if (!enabled(s) || (activeTab == Tab::edit && s == sub))
        return Effect::nothing;
    sub = s;
    if (activeTab == Tab::edit)
        return Effect::mark;
    return moveTo(Tab::edit);
}

Effect TabModel::moveTo(Tab tab)
{
    const auto before = page();
    activeTab = tab;
    return page() == before ? Effect::mark : Effect::showPage;
}
} // namespace tabs
