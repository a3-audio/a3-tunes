// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "EventsStats.h"

#include "AddWaveform.h"
#include "Options.h"

#include <a3t/Reader.h>

#include <algorithm>
#include <iomanip>
#include <map>
#include <ostream>
#include <sstream>
#include <tuple>

namespace eventsstats
{
namespace
{
constexpr int exitOk = 0, exitFailure = 2;
constexpr int stemCount = 4;
const char* const shapeWords[] = {"orbit", "cross", "rise", "scat"};
const char* const originWords[] = {"hand", "prepared"};

struct Key
{
    int origin = 0, shape = 0, stem = 0; // origin: 0 hand, 1 prepared
    bool operator<(const Key& other) const
    {
        return std::tie(origin, shape, stem) < std::tie(other.origin, other.shape, other.stem);
    }
};

std::string kindOf(const Key& key)
{
    return std::string(originWords[key.origin]) + " " + shapeWords[key.shape] + " stem " + std::to_string(key.stem + 1);
}

std::string totalKind(int origin)
{
    return std::string(originWords[origin]) + " (all)";
}
} // namespace

std::vector<Row> count(const std::vector<a3t::Event>& events)
{
    std::map<Key, Row> byKey;
    Row totals[2];
    for (const auto& event : events)
    {
        if (event.type != a3t::EventType::shot || event.stem < 0 || event.stem >= stemCount)
            continue;
        const Key key{event.origin == a3t::Origin::prepared ? 1 : 0, (int)event.shape, event.stem};
        auto& row = byKey[key];
        row.kind = kindOf(key);
        ++row.events;
        ++totals[key.origin].events;
        if (event.good)
        {
            ++row.good;
            ++totals[key.origin].good;
        }
    }
    // The prepared kinds first: they are what the rules are measured by.
    std::vector<Row> rows;
    for (const int origin : {1, 0})
    {
        for (const auto& [key, row] : byKey)
            if (key.origin == origin)
                rows.push_back(row);
        if (totals[origin].events > 0)
        {
            totals[origin].kind = totalKind(origin);
            rows.push_back(totals[origin]);
        }
    }
    return rows;
}

void add(std::vector<Row>& into, const std::vector<Row>& more)
{
    for (const auto& row : more)
    {
        const auto same = std::find_if(into.begin(), into.end(), [&](const Row& r) { return r.kind == row.kind; });
        if (same == into.end())
            into.push_back(row);
        else
        {
            same->events += row.events;
            same->good += row.good;
        }
    }
    // The kinds in the order count() gives them: prepared first, a total after its origin's kinds.
    const auto rank = [](const Row& r) {
        const auto prepared = r.kind.rfind("prepared", 0) == 0;
        const auto total = r.kind.find("(all)") != std::string::npos;
        return std::make_tuple(prepared ? 0 : 1, total ? 1 : 0, r.kind);
    };
    std::stable_sort(into.begin(), into.end(), [&](const Row& a, const Row& b) { return rank(a) < rank(b); });
}

std::string table(const std::vector<Row>& rows)
{
    std::ostringstream out;
    size_t wide = 0;
    for (const auto& row : rows)
        wide = std::max(wide, row.kind.size());
    for (const auto& row : rows)
        out << std::left << std::setw((int)wide) << row.kind << std::right << "  " << std::setw(6) << row.events << "  "
            << std::setw(5) << row.good << "  " << std::fixed << std::setprecision(1) << std::setw(5) << row.share() * 100.0
            << "%\n";
    return out.str();
}

int run(const juce::StringArray& paths, std::ostream& out, std::ostream& err)
{
    if (paths.isEmpty())
    {
        err << "a3tunes events-stats: give .a3mkv files or folders\n";
        return exitFailure;
    }
    std::vector<juce::File> files;
    for (const auto& path : paths)
    {
        const juce::File target(path);
        if (target.isDirectory())
            for (const auto& file : findA3mkvFiles(target))
                files.push_back(file);
        else if (target.existsAsFile() && target.hasFileExtension("a3mkv"))
            files.push_back(target);
        else
        {
            err << "a3tunes events-stats: neither an .a3mkv nor a folder: " << path << "\n";
            return exitFailure;
        }
    }

    std::vector<Row> rows;
    int failed = 0;
    for (const auto& file : files)
    {
        const auto opened = a3t::openTrackWithSidecar(file);
        if (opened.status != a3t::Status::ok)
        {
            err << "a3tunes events-stats: cannot read " << file.getFullPathName() << "\n";
            ++failed;
            continue;
        }
        add(rows, count(opened.data.events));
    }
    out << "sets: " << files.size() - (size_t)failed << "\n" << table(rows);
    return failed > 0 ? exitFailure : exitOk;
}
} // namespace eventsstats
