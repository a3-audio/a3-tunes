// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The Settings window as the main window opens it, in a temp home: folders, token, defaults.
#include "ui/LibraryIndex.h"
#include "ui/LibraryList.h"
#include "ui/MainWindow.h"
#include "ui/SettingsWindow.h"
#include "ui/TransportBar.h"
#include "MessagePump.h"
#include "TinyA3mkv.h"

#include <ModalToken.h>

#include <gtest/gtest.h>

#include <sys/stat.h>

namespace
{
const juce::String testId = "ak-settingsTestIdentifier42";
const juce::String testSecret = "as-settingsTestSecret77";

int modeOf(const juce::File& file)
{
    struct stat st {};
    return ::stat(file.getFullPathName().toRawUTF8(), &st) == 0 ? (int)(st.st_mode & 0777) : -1;
}

// Every text a component and its children show: labels, fields, buttons, boxes.
juce::String allText(juce::Component& root)
{
    juce::String text;
    if (auto* label = dynamic_cast<juce::Label*>(&root))
        text << label->getText() << "\n";
    if (auto* editor = dynamic_cast<juce::TextEditor*>(&root))
        text << editor->getText() << "\n";
    if (auto* button = dynamic_cast<juce::Button*>(&root))
        text << button->getButtonText() << "\n";
    if (auto* box = dynamic_cast<juce::ComboBox*>(&root))
        text << box->getText() << "\n";
    for (auto* child : root.getChildren())
        text << allText(*child);
    return text;
}

struct Home
{
    tiny::TempDir temp;
    juce::File home = temp.dir.getChildFile("home");
    juce::File music = temp.dir.getChildFile("music");
    juce::File index = home.getChildFile(".local/share/a3-tunes/library.json");
    juce::File settingsFile = home.getChildFile(".config/a3-tunes/settings.json");

    Home()
    {
        home.createDirectory();
        music.createDirectory();
        tiny::write(music, "one");
    }

    SettingsPlace place() const { return {settingsFolderIn(home), {home, {}}}; }

    Settings saved() const
    {
        const auto loaded = loadSettings(settingsFile);
        EXPECT_TRUE(loaded.problem.isEmpty()) << loaded.problem;
        return loaded.settings;
    }
};

bool settled(MainWindow& window, int rows)
{
    return uitest::pumpUntil([&] { return !window.scanning() && window.library().rowCount() == rows; }, 10000);
}
} // namespace

TEST(SettingsWindow, OpensFromTheTransportAndCtrlComma)
{
    Home h;
    MainWindow window({}, h.index, h.place());
    EXPECT_EQ(window.settingsPanel(), nullptr) << "made when first asked for";
    EXPECT_TRUE(window.keyPressedInContent(juce::KeyPress(',', juce::ModifierKeys::commandModifier, 0)));
    auto* panel = window.settingsPanel();
    ASSERT_NE(panel, nullptr);
    EXPECT_FALSE(panel->getLocalBounds().isEmpty());
    window.transport().pressSettings();
    EXPECT_EQ(window.settingsPanel(), panel) << "one window, opened again";
    const auto frame = panel->createComponentSnapshot(panel->getLocalBounds());
    EXPECT_TRUE(frame.isValid());
}

TEST(SettingsWindow, AddingAndRemovingAFolderChangesSettingsAndLibrary)
{
    Home h;
    MainWindow window({}, h.index, h.place());
    ASSERT_TRUE(settled(window, 0));
    window.openSettings();
    auto& panel = *window.settingsPanel();

    panel.addRoot(h.music);
    EXPECT_EQ(panel.rootCount(), 1);
    EXPECT_EQ(panel.rootText(0), h.music.getFullPathName());
    EXPECT_EQ(h.saved().libraryRoots, juce::Array<juce::File>{h.music}) << "saved at once";
    ASSERT_TRUE(settled(window, 1)) << window.status();

    panel.selectRoot(0);
    panel.pressRemove();
    EXPECT_EQ(panel.rootCount(), 0);
    EXPECT_TRUE(h.saved().libraryRoots.isEmpty());
    ASSERT_TRUE(settled(window, 0)) << window.status();
    EXPECT_TRUE(h.music.getChildFile("one.a3mkv").existsAsFile()) << "nothing deleted";

    panel.addRoot(h.music);
    panel.pressRescan();
    EXPECT_TRUE(settled(window, 1)) << window.status();
}

TEST(SettingsWindow, TheTokenIsSavedOwnerOnlyAndNeverShown)
{
    Home h;
    juce::StringArray statusLog;
    MainWindow window({}, h.index, h.place());
    window.onStatus = [&statusLog](const juce::String& text) { statusLog.add(text); };
    window.openSettings();
    auto& panel = *window.settingsPanel();
    EXPECT_TRUE(panel.tokenStatus().contains("missing")) << panel.tokenStatus();
    EXPECT_TRUE(panel.secretFieldHides());

    panel.enterToken(testId, testSecret);
    panel.pressSaveToken();
    const auto file = tokenFile(h.home);
    ASSERT_TRUE(file.existsAsFile()) << panel.note();
    EXPECT_EQ(modeOf(file), 0600);
    EXPECT_EQ(modeOf(file.getParentDirectory()), 0700);
    juce::String problem;
    const auto token = readToken({}, h.home, problem);
    ASSERT_TRUE(token.has_value()) << problem;
    EXPECT_EQ(token->id, testId);
    EXPECT_EQ(token->secret, testSecret);

    EXPECT_TRUE(panel.idFieldText().isEmpty());
    EXPECT_TRUE(panel.secretFieldText().isEmpty());
    EXPECT_TRUE(panel.tokenStatus().contains("found via token file")) << panel.tokenStatus();

    // Right after the save, and again after a save of settings.json that follows it.
    const auto shownAndStored = [&] {
        return allText(panel) + allText(*window.getContentComponent()) + statusLog.joinIntoString("\n")
               + window.status() + h.settingsFile.loadFileAsString();
    };
    auto everything = shownAndStored();
    panel.chooseModels("sw4");
    everything << shownAndStored();
    for (const auto& value : {testId, testSecret})
        EXPECT_FALSE(everything.contains(value)) << "a token value is shown or stored outside modal.token";
    EXPECT_FALSE(h.settingsFile.loadFileAsString().containsIgnoreCase("secret"));
    EXPECT_FALSE(h.settingsFile.loadFileAsString().containsIgnoreCase("token"));
}

TEST(SettingsWindow, AHalfTokenIsRefusedAndTheSecretIsCleared)
{
    Home h;
    MainWindow window({}, h.index, h.place());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    panel.enterToken({}, testSecret);
    panel.pressSaveToken();
    EXPECT_FALSE(tokenFile(h.home).exists());
    EXPECT_TRUE(panel.secretFieldText().isEmpty());
    EXPECT_FALSE(allText(panel).contains(testSecret));
}

TEST(SettingsWindow, ACorruptSettingsFileIsLeftUntouched)
{
    Home h;
    h.settingsFile.getParentDirectory().createDirectory();
    h.settingsFile.replaceWithText("{\"version\": 1, \"library\": ");
    MainWindow window({}, h.index, h.place());
    EXPECT_TRUE(window.status().contains("default")) << window.status();
    window.openSettings();
    auto& panel = *window.settingsPanel();
    panel.addRoot(h.music);
    panel.chooseModels("sw4");
    panel.setPreviewOnAtStart(false);
    EXPECT_EQ(h.settingsFile.loadFileAsString(), "{\"version\": 1, \"library\": ") << "never written over";
    EXPECT_TRUE(allText(panel).contains("not saved over")) << allText(panel);
    EXPECT_TRUE(settled(window, 1)) << "the run goes on with the folder";
}

TEST(SettingsWindow, TheFirstStartTakesTheIndexRootsOnce)
{
    Home h;
    {
        LibraryIndex old;
        old.addRoot(h.music);
        juce::String error;
        ASSERT_TRUE(old.save(h.index, error)) << error;
    }
    {
        MainWindow window({}, h.index, h.place());
        ASSERT_TRUE(settled(window, 1)) << window.status();
        EXPECT_EQ(h.saved().libraryRoots, juce::Array<juce::File>{h.music});
        EXPECT_TRUE(h.saved().rootsImported);
        window.openSettings();
        window.settingsPanel()->selectRoot(0);
        window.settingsPanel()->pressRemove();
        ASSERT_TRUE(settled(window, 0));
    }
    MainWindow again({}, h.index, h.place());
    ASSERT_TRUE(settled(again, 0)) << "a removed folder does not come back from library.json";
    EXPECT_TRUE(h.saved().libraryRoots.isEmpty());
}

TEST(SettingsWindow, TheLibraryOptionAddsAFolderToTheSettings)
{
    Home h;
    MainWindow window(h.music, h.index, h.place());
    ASSERT_TRUE(settled(window, 1));
    EXPECT_EQ(h.saved().libraryRoots, juce::Array<juce::File>{h.music});
}

TEST(SettingsWindow, ThePreviewDefaultsApplyAtStart)
{
    Home h;
    Settings settings;
    settings.previewOn = false;
    settings.previewMode = PreviewMode::deck;
    juce::String problem;
    ASSERT_TRUE(saveSettings(h.settingsFile, settings, problem)) << problem;
    MainWindow window({}, h.index, h.place());
    EXPECT_FALSE(window.transport().showsPreviewOn());
    EXPECT_EQ(window.transport().shownPreviewMode(), PreviewMode::deck);

    window.openSettings();
    auto& panel = *window.settingsPanel();
    panel.setPreviewOnAtStart(true);
    panel.choosePreviewMode(PreviewMode::full);
    EXPECT_TRUE(h.saved().previewOn);
    EXPECT_EQ(h.saved().previewMode, PreviewMode::full);
    EXPECT_FALSE(window.transport().showsPreviewOn()) << "a default, not the key now";
}

TEST(SettingsWindow, TheModelSetIsSavedWithItsCostLine)
{
    Home h;
    MainWindow window({}, h.index, h.place());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    EXPECT_TRUE(panel.costText().startsWith("space4: about")) << panel.costText();
    panel.chooseModels("sw4");
    EXPECT_EQ(h.saved().models, "sw4");
    EXPECT_TRUE(panel.costText().startsWith("sw4: about 18 GPU s")) << panel.costText();
    panel.chooseModels("nonsense");
    EXPECT_EQ(h.saved().models, "sw4");
}

// The token and model fields were as tall as the row minus a quarter of the WIDTH on each side: thin
// at the opening size, gone in a full-screen window. They must be as tall as the buttons at any size.
TEST(SettingsWindow, TheFieldsKeepTheHeightOfTheButtonsAtAnyWindowSize)
{
    Home h;
    MainWindow window({}, h.index, h.place());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    const auto openingSize = juce::Point<int>(panel.getWidth(), panel.getHeight());
    for (const auto size : {openingSize, juce::Point<int>(1280, 800), juce::Point<int>(1920, 1080), juce::Point<int>(480, 700)})
    {
        panel.setSize(size.x, size.y);
        int buttonHeight = 0, fields = 0;
        for (auto* child : panel.getChildren())
            if (dynamic_cast<juce::TextButton*>(child) != nullptr && child->isVisible())
                buttonHeight = buttonHeight == 0 ? child->getHeight() : std::min(buttonHeight, child->getHeight());
        ASSERT_GT(buttonHeight, 0);
        for (auto* child : panel.getChildren())
            if (dynamic_cast<juce::TextEditor*>(child) != nullptr || dynamic_cast<juce::ComboBox*>(child) != nullptr)
            {
                ++fields;
                EXPECT_GE(child->getHeight(), buttonHeight - 2)
                    << "a field is " << child->getHeight() << " px high, the buttons " << buttonHeight << ", at "
                    << size.x << "x" << size.y;
            }
        EXPECT_EQ(fields, 3); // token id, token secret, model set
    }
}

// A token field 1350 px wide in a full-screen window is silly: the content keeps the width it was
// designed for and sits at the left.
TEST(SettingsWindow, TheContentKeepsItsOpeningWidthInALargeWindow)
{
    Home h;
    MainWindow window({}, h.index, h.place());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    const auto openingWidth = panel.getWidth();
    panel.setSize(1920, 1080);
    for (auto* child : panel.getChildren())
        if (child->isVisible() && !child->getBounds().isEmpty())
            EXPECT_LE(child->getRight(), openingWidth) << "a control reaches x=" << child->getRight();
}

// Not a check: with A3TUNES_TEST_PICTURES naming a folder, writes the window as a user meets it
// (one folder, a token found) as settings-window.png there.
TEST(SettingsWindow, PictureWhenAsked)
{
    const auto folder = juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_PICTURES", {});
    if (folder.isEmpty())
        GTEST_SKIP() << "A3TUNES_TEST_PICTURES is not set";
    Home h;
    MainWindow window({}, h.index, h.place());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    panel.addRoot(h.music);
    panel.enterToken(testId, testSecret);
    panel.pressSaveToken();
    panel.setSize(panel.getWidth(), panel.getHeight());
    const auto image = panel.createComponentSnapshot(panel.getLocalBounds(), true, 1.0f);
    const auto out = juce::File(folder).getChildFile("settings-window.png");
    out.deleteFile();
    juce::FileOutputStream stream(out);
    ASSERT_TRUE(stream.openedOk());
    EXPECT_TRUE(juce::PNGImageFormat().writeImageToStream(image, stream));
}
