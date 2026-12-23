// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// Every page of the window, painted: each TextButton a user sees there is a raised key (TunesLook), whoever owns it and
// whatever look its parent hands down.
#include "MessagePump.h"
#include "TrackPagesFixture.h"
#include "ui/DeckHeader.h"
#include "ui/EditorSession.h"
#include "ui/MainWindow.h"
#include "ui/NewA3mkvDialog.h"
#include "ui/SettingsWindow.h"
#include "ui/StemPage.h"
#include "ui/TabBar.h"
#include "ui/TagEditor.h"
#include "ui/TagsPage.h"
#include "ui/TrackPages.h"

#include <gtest/gtest.h>

namespace
{
constexpr int smallestKey = 12; // px: below it a gradient has no two rows to compare

struct LookPages : ::testing::Test
{
    pagetest::Track track;
    std::unique_ptr<MainWindow> window;

    void SetUp() override
    {
        window = std::make_unique<MainWindow>(juce::File(), track.temp.dir.getChildFile("state/library.json"));
        window->setSize(1440, 900);
        window->askAboutUnsaved = [](std::function<void(MainWindow::UnsavedChoice)> reply) {
            reply(MainWindow::UnsavedChoice::discard);
        };
        window->openFile(track.file);
        ASSERT_TRUE(uitest::pumpUntil([&] {
            const auto shown = window->session().track();
            return shown != nullptr && shown->file == track.file && !window->session().loading();
        }));
    }

    juce::Component& content() { return *window->getContentComponent(); }
};

void collectKeys(juce::Component& parent, std::vector<juce::TextButton*>& out)
{
    for (auto* child : parent.getChildren())
    {
        if (!child->isVisible())
            continue;
        if (auto* key = dynamic_cast<juce::TextButton*>(child))
            out.push_back(key);
        collectKeys(*child, out);
    }
}

// Seen whole: no page over it, no scroller cutting it.
bool seenWhole(juce::Component& root, juce::TextButton& key, juce::Rectangle<int> area)
{
    if (!root.getLocalBounds().contains(area))
        return false;
    const auto inner = area.reduced(3);
    for (const auto point : {inner.getTopLeft(), inner.getTopRight(), inner.getBottomLeft(), inner.getBottomRight()})
        if (root.getComponentAt(point) != &key)
            return false;
    return true;
}

// The keys seen under `root` that are raised; each that is not fails with its text.
int raisedKeys(juce::Component& root, const juce::String& page)
{
    const auto image = root.createComponentSnapshot(root.getLocalBounds(), true, 1.0f);
    std::vector<juce::TextButton*> keys;
    collectKeys(root, keys);
    int raised = 0;
    for (auto* key : keys)
    {
        const auto area = root.getLocalArea(key, key->getLocalBounds());
        if (!key->isEnabled() || std::min(area.getWidth(), area.getHeight()) < smallestKey || !seenWhole(root, *key, area))
            continue;
        const auto x = area.getX() + area.getWidth() / 5;
        const auto top = image.getPixelAt(x, area.getY() + 2).getBrightness();
        const auto bottom = image.getPixelAt(x, area.getBottom() - 3).getBrightness();
        EXPECT_GT(top, bottom) << page << ": " << key->getButtonText() << " " << area.toString();
        raised += top > bottom ? 1 : 0;
    }
    return raised;
}
} // namespace

TEST_F(LookPages, EveryKeyOnEveryPageIsRaised)
{
    auto& bar = window->tabBar();
    bar.select(tabs::Tab::play);
    EXPECT_GT(raisedKeys(content(), "LIVE"), 20);
    for (const auto sub : {tabs::Sub::threeD, tabs::Sub::grid, tabs::Sub::cue, tabs::Sub::stem, tabs::Sub::tags})
    {
        bar.select(sub);
        uitest::pumpFor(30);
        EXPECT_GT(raisedKeys(content(), tabs::TabModel::name(sub)), 5) << tabs::TabModel::name(sub);
    }
    window->trackPages().tagsPage().editTagsKey().triggerClick();
    ASSERT_TRUE(uitest::pumpUntil([&] { return window->trackPages().tagEditor().isOpen(); }));
    EXPECT_GT(raisedKeys(content(), "tag editor"), 5);
    window->trackPages().closeTagEditor();
    bar.select(tabs::Sub::stem);
    window->trackPages().stemPage().newSetKey().triggerClick();
    ASSERT_TRUE(uitest::pumpUntil([&] { return window->trackPages().stemPage().newSetDialog().isOpen(); }));
    EXPECT_GT(raisedKeys(content(), "NEW a3mkv"), 5);
}

TEST_F(LookPages, EveryKeyInTheSettingsIsRaised)
{
    window->openSettings();
    auto& panel = *window->settingsPanel();
    auto* root = panel.pageTree().getParentComponent();
    ASSERT_NE(root, nullptr);
    root->setSize(1366, 768);
    int raised = 0;
    for (const auto& info : SettingsPanel::pages())
    {
        panel.showPage(info.page);
        uitest::pumpFor(30);
        raised += raisedKeys(*root, juce::String("settings ") + info.word);
    }
    EXPECT_GT(raised, 5);
}

// The window paints an EDIT page's deck bar, the header stands in it: no patch of another ground where the header ends.
TEST_F(LookPages, TheDeckBarIsOneSurface)
{
    window->tabBar().select(tabs::Sub::cue);
    const auto image = content().createComponentSnapshot(content().getLocalBounds(), true, 1.0f);
    for (int deck = 0; deck < 2; ++deck)
    {
        const auto header = window->deckHeader(deck).getBounds();
        for (const auto y : {header.getY() + header.getHeight() / 5, header.getCentreY(), header.getBottom() - header.getHeight() / 5})
            EXPECT_EQ(image.getPixelAt(header.getRight() - 1, y), image.getPixelAt(header.getRight() + 1, y)) << deck << " at " << y;
    }
}
