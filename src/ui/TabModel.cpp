// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "TabModel.h"

#include <array>
#include <cstddef>

namespace tabs
{
namespace
{
constexpr std::array<const char*, tabCount> tabNames{"PLAY", "EDIT"};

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
    return tabNames[(std::size_t)tab];
}

const char* TabModel::name(Sub s)
{
    return allSubs[(std::size_t)s].name;
}

bool TabModel::enabled(Sub s)
{
    return allSubs[(std::size_t)s].enabled;
}

bool TabModel::lit(Tab tab) const
{
    return tab == activeTab;
}

bool TabModel::lit(Sub s) const
{
    return activeTab == Tab::edit && s == sub;
}

bool TabModel::subTabsShown() const
{
    return activeTab == Tab::edit;
}

Effect TabModel::select(Tab tab)
{
    if (tab == activeTab)
        return Effect::nothing;
    activeTab = tab;
    return Effect::showPage;
}

Effect TabModel::select(Sub s)
{
    if (!enabled(s) || (activeTab == Tab::edit && s == sub))
        return Effect::nothing;
    sub = s;
    if (activeTab == Tab::edit)
        return Effect::mark;
    activeTab = Tab::edit;
    return Effect::showPage;
}
} // namespace tabs
