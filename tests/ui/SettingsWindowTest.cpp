// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The Settings window as the main window opens it, in a temp home: folders, token, defaults.
#include "ui/LayoutEditor.h"
#include "ui/LibraryIndex.h"
#include "ui/LibraryList.h"
#include "ui/MainWindow.h"
#include "ui/OutputLevels.h"
#include "ui/SettingsWindow.h"
#include "ui/TransportBar.h"
#include "ui/SpatialPreview.h"
#include "ui/SpeakerOutput.h"
#include "MessagePump.h"
#include "SpeakerFixtures.h"
#include "TinyA3mkv.h"

#include <ModalToken.h>
#include <SeparationToken.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <map>
#include <sys/stat.h>

namespace
{
const juce::String testId = "ak-settingsTestIdentifier42";
const juce::String testSecret = "as-settingsTestSecret77";
const juce::String serverToken = "sep-settingsWindowServerToken-31f7";

// The info a GPU server answers (the contract's own example).
ServiceInfo fixtureInfo()
{
    const auto file = juce::File(A3TUNES_FIXTURES_DIR).getChildFile("separation-api-v1/info.json");
    const auto json = juce::JSON::toString(juce::JSON::parse(file.loadFileAsString())["response"]["json"]);
    auto parsed = parseServiceInfo(json);
    EXPECT_TRUE(std::holds_alternative<ServiceInfo>(parsed)) << file.getFullPathName();
    return std::holds_alternative<ServiceInfo>(parsed) ? std::get<ServiceInfo>(parsed) : ServiceInfo{};
}

// A client with one answer, which notes whether it was asked on the message thread.
struct Answering
{
    std::variant<ServiceInfo, ServiceError> answer;
    std::atomic<int> calls{0};
    std::atomic<bool> askedOnMessageThread{false};
    std::atomic<bool> tokenGiven{false};
    // While false, info() holds its answer (at most two seconds), like a server that is slow to answer.
    std::atomic<bool> released{true};
};

class AnsweringClient : public SeparationClient
{
public:
    explicit AnsweringClient(std::shared_ptr<Answering> state) : state(std::move(state)) {}
    std::variant<ServiceInfo, ServiceError> info() override
    {
        state->askedOnMessageThread = juce::MessageManager::existsAndIsCurrentThread();
        for (int waited = 0; !state->released && waited < 2000; waited += 5)
            juce::Thread::sleep(5);
        ++state->calls;
        return state->answer;
    }
    SeparationResult separate(const SeparationJob&, const ProgressFn&, const StopFn&) override { return {}; }

private:
    std::shared_ptr<Answering> state;
};

SeparationClientFactory answeringFactory(const std::shared_ptr<Answering>& state)
{
    return [state](const ServiceEndpoint& endpoint) {
        state->tokenGiven = endpoint.token == serverToken;
        return std::make_unique<AnsweringClient>(state);
    };
}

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
    // Nothing in them: a machine without a3-core and without layouts of its own.
    LayoutPlaces layouts;

    Home()
    {
        home.createDirectory();
        music.createDirectory();
        tiny::write(music, "one");
        layouts = speakerfix::emptyPlaces(temp.dir.getChildFile("machine"));
    }

    SettingsPlace place(SeparationClientFactory makeClient = {}) const
    {
        return {settingsFolderIn(home), {home, {}, std::move(makeClient)}, {}, layouts};
    }

    // The Core's Default 4.1 installed, and a 6.1 of Tunes' own.
    void installLayouts() const
    {
        speakerfix::copyLayout("default-4.1", layouts.coreInstalled);
        speakerfix::copyLayout("booth-6.1", layouts.tunes.getChildFile("booth"));
    }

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
    EXPECT_TRUE(panel.costText().contains("set space4, about 54 GPU s")) << panel.costText();
    EXPECT_TRUE(panel.costText().contains("Estimate only")) << panel.costText();
    panel.chooseModels("sw4");
    EXPECT_EQ(h.saved().models, "sw4");
    EXPECT_TRUE(panel.costText().contains("set sw4, about 18 GPU s")) << panel.costText();
    panel.chooseModels("nonsense");
    EXPECT_EQ(h.saved().models, "sw4");
}

// The token and model fields were as tall as the row minus a quarter of the WIDTH on each side: thin
// at the opening size, gone in a full-screen window. They must be as tall as the buttons at any size.
// The window's size reaches the panel through the scroller (since 13.6h the content is taller than
// most windows), so the sizes are the scroller's.
TEST(SettingsWindow, TheFieldsKeepTheHeightOfTheButtonsAtAnyWindowSize)
{
    Home h;
    MainWindow window({}, h.index, h.place());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    auto* scroller = panel.findParentComponentOfClass<juce::Viewport>();
    ASSERT_NE(scroller, nullptr);
    const auto openingSize = juce::Point<int>(scroller->getWidth(), scroller->getHeight());
    for (const auto size : {openingSize, juce::Point<int>(648, 594), juce::Point<int>(1280, 800), juce::Point<int>(1920, 1080),
                            juce::Point<int>(480, 700)})
    {
        scroller->setSize(size.x, size.y);
        int fields = 0;
        // The settings' categories: the fields of each, shown one category at a time.
        for (const auto category : {SettingsPanel::Category::library, SettingsPanel::Category::output,
                                    SettingsPanel::Category::separation, SettingsPanel::Category::playback})
        {
            panel.showCategory(category);
            int buttonHeight = 0;
            for (auto* child : panel.getChildren())
                if (dynamic_cast<juce::TextButton*>(child) != nullptr && child->isVisible())
                    buttonHeight = buttonHeight == 0 ? child->getHeight() : std::min(buttonHeight, child->getHeight());
            ASSERT_GT(buttonHeight, 0);
            for (auto* child : panel.getChildren())
                if ((dynamic_cast<juce::TextEditor*>(child) != nullptr || dynamic_cast<juce::ComboBox*>(child) != nullptr)
                    && child->isVisible())
                {
                    ++fields;
                    EXPECT_GE(child->getHeight(), buttonHeight - 2)
                        << "a field is " << child->getHeight() << " px high, the buttons " << buttonHeight << ", at "
                        << size.x << "x" << size.y;
                }
        }
        // provider, address, server token, model set, cost mode, price; Modal token id and secret; speaker
        // layout; booth layout and booth channels; block
        EXPECT_EQ(fields, 12);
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

namespace
{
void writePicture(juce::Component& component, const juce::File& out)
{
    const auto image = component.createComponentSnapshot(component.getLocalBounds(), true, 1.0f);
    out.deleteFile();
    juce::FileOutputStream stream(out);
    ASSERT_TRUE(stream.openedOk());
    EXPECT_TRUE(juce::PNGImageFormat().writeImageToStream(image, stream));
}
} // namespace

// Not a check: with A3TUNES_TEST_PICTURES naming a folder, writes the window as a user meets it
// there: a folder, a server saved, a token saved (and typed again, unsaved, to show it hidden), a
// connection checked. settings-window.png is the opening size, -notice.png the first opening with
// the notice, -full.png the whole content, -1920x1080.png a full-screen window.
TEST(SettingsWindow, PictureWhenAsked)
{
    const auto folder = juce::File(juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_PICTURES", {}));
    if (folder == juce::File())
        GTEST_SKIP() << "A3TUNES_TEST_PICTURES is not set";
    Home h;
    auto state = std::make_shared<Answering>();
    state->answer = fixtureInfo();
    MainWindow window({}, h.index, h.place(answeringFactory(state)));
    window.openSettings();
    auto& panel = *window.settingsPanel();
    auto* scroller = panel.findParentComponentOfClass<juce::Viewport>();
    ASSERT_NE(scroller, nullptr);
    writePicture(*scroller, folder.getChildFile("settings-window-notice.png"));

    panel.pressNoticeOk();
    panel.addRoot(h.music);
    panel.enterToken(testId, testSecret);
    panel.pressSaveToken();
    panel.enterEndpoint("https://sep.example.org");
    panel.pressSaveEndpoint();
    panel.enterSeparationToken(serverToken);
    panel.pressSaveSeparationToken();
    panel.pressCheckConnection();
    ASSERT_TRUE(uitest::pumpUntil([&] { return !panel.checking(); }));
    panel.enterSeparationToken(serverToken);
    writePicture(*scroller, folder.getChildFile("settings-window.png"));

    const auto openingWidth = scroller->getWidth();
    scroller->setSize(openingWidth, panel.naturalHeight());
    writePicture(*scroller, folder.getChildFile("settings-window-full.png"));
    scroller->setSize(1920, 1080);
    writePicture(*scroller, folder.getChildFile("settings-window-1920x1080.png"));
    panel.enterSeparationToken({});
}

TEST(SettingsWindow, TheNoticeIsShownOnceAndRemembered)
{
    Home h;
    {
        MainWindow window({}, h.index, h.place());
        window.openSettings();
        auto& panel = *window.settingsPanel();
        panel.showCategory(SettingsPanel::Category::separation); // the notice is SEPARATION's
        EXPECT_TRUE(panel.noticeShown());
        const auto text = allText(panel);
        for (const auto* part : {"A³ does not receive it", "non-commercial", "Estimate only", "OK, understood"})
            EXPECT_TRUE(text.contains(juce::CharPointer_UTF8(part))) << part;
        const auto heightWithNotice = panel.naturalHeight();
        panel.pressNoticeOk();
        EXPECT_FALSE(panel.noticeShown());
        EXPECT_TRUE(h.saved().separationNoticeSeen) << "saved at once";
        EXPECT_LT(panel.naturalHeight(), heightWithNotice);
        for (auto* child : panel.getChildren())
            if (auto* button = dynamic_cast<juce::Button*>(child); button != nullptr && button->getButtonText().startsWith("OK"))
                EXPECT_FALSE(button->isVisible());
    }
    MainWindow again({}, h.index, h.place());
    again.openSettings();
    EXPECT_FALSE(again.settingsPanel()->noticeShown()) << "never shown again after it was acknowledged";
}

TEST(SettingsWindow, TheServerAddressGoesToTheFileTheCliReads)
{
    Home h;
    MainWindow window({}, h.index, h.place());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    EXPECT_TRUE(panel.endpointStatus().contains("No server set")) << panel.endpointStatus();
    EXPECT_TRUE(panel.privacyShown().contains(juce::CharPointer_UTF8("A³ does not receive it")));

    panel.enterEndpoint("sep.example.org/");
    panel.pressSaveEndpoint();
    juce::String problem;
    EXPECT_EQ(readSeparationEndpoint(h.home, problem).value_or(problem), "https://sep.example.org");
    EXPECT_EQ(panel.endpointFieldText(), "https://sep.example.org");
    EXPECT_FALSE(h.settingsFile.loadFileAsString().contains("sep.example.org")) << "one place for the address";

    panel.enterEndpoint("http://192.168.1.20:8000");
    panel.pressSaveEndpoint();
    EXPECT_EQ(readSeparationEndpoint(h.home, problem).value_or(problem), "http://192.168.1.20:8000");
    EXPECT_TRUE(panel.endpointStatus().contains("unencrypted")) << panel.endpointStatus();

    panel.enterEndpoint("http://203.0.113.7:8000");
    panel.pressSaveEndpoint();
    EXPECT_EQ(readSeparationEndpoint(h.home, problem).value_or(problem), "http://192.168.1.20:8000") << "kept";
    EXPECT_TRUE(panel.endpointStatus().contains("Not saved")) << panel.endpointStatus();

    MainWindow again({}, h.index, h.place());
    again.openSettings();
    EXPECT_EQ(again.settingsPanel()->endpointFieldText(), "http://192.168.1.20:8000");
}

TEST(SettingsWindow, TheServerTokenIsSavedOwnerOnlyAndNeverShown)
{
    Home h;
    juce::StringArray statusLog;
    auto state = std::make_shared<Answering>();
    state->answer = fixtureInfo();
    MainWindow window({}, h.index, h.place(answeringFactory(state)));
    window.onStatus = [&statusLog](const juce::String& text) { statusLog.add(text); };
    window.openSettings();
    auto& panel = *window.settingsPanel();
    EXPECT_TRUE(panel.separationTokenFieldHides());
    EXPECT_TRUE(panel.separationTokenStatus().contains("not set")) << panel.separationTokenStatus();

    panel.enterSeparationToken("  " + serverToken + "  ");
    panel.pressSaveSeparationToken();
    const auto file = separationTokenFile(h.home);
    ASSERT_TRUE(file.existsAsFile()) << panel.note();
    EXPECT_EQ(modeOf(file), 0600);
    EXPECT_EQ(modeOf(file.getParentDirectory()), 0700);
    juce::String problem;
    const auto token = readSeparationToken({}, h.home, problem);
    ASSERT_TRUE(token.has_value()) << problem;
    EXPECT_EQ(token->value, serverToken);
    EXPECT_TRUE(panel.separationTokenFieldText().isEmpty());
    EXPECT_TRUE(panel.separationTokenStatus().contains("found via token file")) << panel.separationTokenStatus();

    panel.enterEndpoint("https://sep.example.org");
    panel.pressSaveEndpoint();
    panel.pressCheckConnection();
    ASSERT_TRUE(uitest::pumpUntil([&] { return !panel.checking(); }));
    EXPECT_TRUE(state->tokenGiven) << "the client gets the saved token";
    const auto everything = allText(panel) + statusLog.joinIntoString("\n") + window.status()
                            + h.settingsFile.loadFileAsString();
    EXPECT_FALSE(everything.contains(serverToken)) << "the server token is shown or stored outside separation.token";

    panel.enterSeparationToken("bad token with spaces");
    panel.pressSaveSeparationToken();
    EXPECT_TRUE(panel.separationTokenFieldText().isEmpty()) << "cleared even when refused";
    EXPECT_FALSE(allText(panel).contains("bad token with spaces"));
    EXPECT_EQ(readSeparationToken({}, h.home, problem)->value, serverToken) << "the refused value is not saved";
}

TEST(SettingsWindow, CheckConnectionAsksOffTheMessageThreadAndShowsTheServer)
{
    Home h;
    auto state = std::make_shared<Answering>();
    state->answer = fixtureInfo();
    MainWindow window({}, h.index, h.place(answeringFactory(state)));
    window.openSettings();
    auto& panel = *window.settingsPanel();
    panel.enterEndpoint("https://sep.example.org");
    panel.pressSaveEndpoint();
    panel.enterSeparationToken(serverToken);
    panel.pressSaveSeparationToken();

    state->released = false;
    panel.pressCheckConnection();
    EXPECT_TRUE(panel.checking()) << "pressing returns while the server has not answered yet";
    EXPECT_EQ(state->calls.load(), 0) << "the press did not wait for the server's answer";
    EXPECT_TRUE(panel.checkText().startsWith("Checking")) << panel.checkText();
    state->released = true;
    ASSERT_TRUE(uitest::pumpUntil([&] { return !panel.checking(); }));
    EXPECT_EQ(state->calls.load(), 1);
    EXPECT_FALSE(state->askedOnMessageThread) << "the server is asked on a thread of its own";
    for (const auto* part : {"Connected", "03.4", "NVIDIA A10", "8 model sets", "space4 weights ready"})
        EXPECT_TRUE(panel.checkText().contains(part)) << part << " in " << panel.checkText();
    EXPECT_TRUE(panel.modelSetChoices().contains("space4polar")) << "the server's sets are offered";
    EXPECT_EQ(panel.modelSetChoices()[0], "space4") << "its default first";
    EXPECT_TRUE(panel.licenceText().contains("mdx23c_drumsep_6stem: cc-by-nc-sa-4.0")) << panel.licenceText();
    EXPECT_EQ(h.saved().checkedEndpoint, "https://sep.example.org");
    EXPECT_EQ(h.saved().knownSets.size(), 8u);

    panel.chooseModels("space4polar");
    EXPECT_EQ(h.saved().models, "space4polar");
    MainWindow again({}, h.index, h.place());
    again.openSettings();
    EXPECT_TRUE(again.settingsPanel()->modelSetChoices().contains("space4polar")) << "offered without asking again";
}

TEST(SettingsWindow, CheckConnectionWithoutServerOrTokenSaysWhyAndAsksNothing)
{
    Home h;
    auto state = std::make_shared<Answering>();
    state->answer = fixtureInfo();
    MainWindow window({}, h.index, h.place(answeringFactory(state)));
    window.openSettings();
    auto& panel = *window.settingsPanel();
    panel.pressCheckConnection();
    EXPECT_FALSE(panel.checking());
    EXPECT_TRUE(panel.checkText().contains("Not checked")) << panel.checkText();
    panel.enterEndpoint("https://sep.example.org");
    panel.pressSaveEndpoint();
    panel.pressCheckConnection();
    EXPECT_TRUE(panel.checkText().contains("token")) << panel.checkText();
    uitest::pumpFor(50);
    EXPECT_EQ(state->calls.load(), 0);
}

TEST(SettingsWindow, ARejectedTokenIsSaidPlainlyAndNeverEchoed)
{
    Home h;
    auto state = std::make_shared<Answering>();
    state->answer = ServiceError{"unauthorized", "token " + serverToken + " is wrong", false, 401};
    MainWindow window({}, h.index, h.place(answeringFactory(state)));
    window.openSettings();
    auto& panel = *window.settingsPanel();
    panel.enterEndpoint("https://sep.example.org");
    panel.pressSaveEndpoint();
    panel.enterSeparationToken(serverToken);
    panel.pressSaveSeparationToken();
    panel.pressCheckConnection();
    ASSERT_TRUE(uitest::pumpUntil([&] { return !panel.checking(); }));
    EXPECT_TRUE(panel.checkText().contains("rejected the token")) << panel.checkText();
    EXPECT_FALSE(allText(panel).contains(serverToken));
    EXPECT_TRUE(h.saved().knownSets.empty()) << "a failed check remembers nothing";
}

TEST(SettingsWindow, ClosingTheWindowWhileACheckRunsIsSafe)
{
    Home h;
    auto state = std::make_shared<Answering>();
    state->answer = fixtureInfo();
    {
        MainWindow window({}, h.index, h.place(answeringFactory(state)));
        window.openSettings();
        auto& panel = *window.settingsPanel();
        panel.enterEndpoint("https://sep.example.org");
        panel.pressSaveEndpoint();
        panel.enterSeparationToken(serverToken);
        panel.pressSaveSeparationToken();
        panel.pressCheckConnection();
    }
    ASSERT_TRUE(uitest::pumpUntil([&] { return state->calls.load() == 1; }));
    uitest::pumpFor(50); // the answer arrives for a panel that is gone
}

TEST(SettingsWindow, TheProviderFillsTheCostPresetAndThePriceIsChecked)
{
    Home h;
    MainWindow window({}, h.index, h.place());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    EXPECT_FALSE(panel.priceFieldEnabled());
    panel.chooseProvider(SeparationProvider::modal);
    EXPECT_EQ(h.saved().provider, SeparationProvider::modal);
    EXPECT_TRUE(panel.priceFieldEnabled());
    EXPECT_EQ(panel.priceFieldText(), "0.000306");
    EXPECT_TRUE(panel.costText().contains("about $0.02")) << panel.costText();
    EXPECT_TRUE(panel.costText().contains("upload")) << panel.costText();
    EXPECT_TRUE(panel.privacyShown().contains("Modal stores"));

    panel.enterPrice("0.0005");
    EXPECT_DOUBLE_EQ(h.saved().usdPerGpuSecond, 0.0005);
    for (const auto* bad : {"abc", "0", "2", "0.1.2", ""})
    {
        panel.enterPrice(bad);
        EXPECT_DOUBLE_EQ(h.saved().usdPerGpuSecond, 0.0005) << bad;
    }
    EXPECT_EQ(panel.priceFieldText(), "0.0005") << "the field shows what is saved";

    panel.chooseCostMode(CostModel::Mode::none);
    EXPECT_EQ(h.saved().costMode, CostModel::Mode::none);
    EXPECT_FALSE(panel.costText().contains("$")) << panel.costText();
    panel.chooseProvider(SeparationProvider::ownServer);
    EXPECT_FALSE(panel.priceFieldEnabled());
}

// The content is taller than many screens: the window scrolls it, and at any window size the whole
// content is reachable and nothing reaches past the content's width.
TEST(SettingsWindow, TheWindowScrollsTheWholeContentAtAnySize)
{
    Home h;
    MainWindow window({}, h.index, h.place());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    auto* scroller = panel.findParentComponentOfClass<juce::Viewport>();
    ASSERT_NE(scroller, nullptr);
    const auto openingWidth = panel.getWidth();
    for (const auto size : {juce::Point<int>(scroller->getWidth(), scroller->getHeight()), juce::Point<int>(648, 594),
                            juce::Point<int>(1280, 800), juce::Point<int>(1920, 1080), juce::Point<int>(480, 700)})
    {
        scroller->setSize(size.x, size.y);
        EXPECT_GE(panel.getHeight(), panel.naturalHeight()) << size.x << "x" << size.y;
        EXPECT_LE(panel.getWidth(), size.x) << "no sideways scrolling";
        for (auto* child : panel.getChildren())
            if (child->isVisible() && !child->getBounds().isEmpty())
            {
                EXPECT_LE(child->getBottom(), panel.getHeight()) << "below the content at " << size.x << "x" << size.y;
                EXPECT_LE(child->getRight(), openingWidth) << "past the content's width";
            }
        if (panel.naturalHeight() > size.y)
            EXPECT_TRUE(scroller->isVerticalScrollBarShown()) << size.x << "x" << size.y;
    }
}

// ---- OUTPUT (Plan 15.4b) ------------------------------------------------------------------------

namespace
{
struct FakeCard
{
    int channels = 8;
    std::vector<int> opened;

    OutputDevice hooks()
    {
        return {[this] { return channels; },
                [this](int count) {
                    opened.push_back(count);
                    return juce::String();
                }};
    }
};
} // namespace

TEST(SettingsWindow, WithoutLayoutsTheOutputSaysSoAndOnlyThePhonesAreThere)
{
    Home h;
    MainWindow window({}, h.index, h.place());
    FakeCard card;
    window.attachOutputDevice(card.hooks());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    EXPECT_EQ(panel.shownOutput(), OutputKind::phones);
    EXPECT_FALSE(panel.speakersSelectable());
    EXPECT_TRUE(panel.layoutChoices().isEmpty());
    EXPECT_TRUE(panel.outputStatus().contains("No speaker layouts on this machine")) << panel.outputStatus();
    EXPECT_TRUE(panel.outputStatus().contains("/usr/share/a3-engine/spatial") || panel.outputStatus().contains("A3 Core"))
        << panel.outputStatus();

    panel.chooseOutput(OutputKind::speakers);
    EXPECT_EQ(panel.shownOutput(), OutputKind::phones) << "nothing to choose";
    EXPECT_FALSE(window.output().speakersOn());
    EXPECT_EQ(h.saved().output, OutputSettings{}) << "nothing saved";
    EXPECT_EQ(window.transport().outputText(), "PHONES");
}

TEST(SettingsWindow, ChoosingSpeakersPlaysThemSavesItAndTheTransportShowsIt)
{
    Home h;
    h.installLayouts();
    MainWindow window({}, h.index, h.place());
    FakeCard card;
    window.attachOutputDevice(card.hooks());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    EXPECT_TRUE(panel.speakersSelectable());
    EXPECT_EQ(panel.layoutChoices(),
              juce::StringArray({"Default 4.1 (5 outputs, A3 Core)", "Booth 6.1 (7 outputs, A3 Tunes)"}));
    EXPECT_EQ(window.transport().outputText(), "PHONES");

    panel.chooseOutput(OutputKind::speakers);
    EXPECT_EQ(panel.shownOutput(), OutputKind::speakers);
    EXPECT_TRUE(window.output().speakersOn());
    EXPECT_EQ(card.opened, std::vector<int>{5});
    EXPECT_EQ(window.transport().outputText(), "SPEAKERS");
    EXPECT_TRUE(panel.outputStatus().contains("Default 4.1, 5 outputs on channels 1-5")) << panel.outputStatus();
    EXPECT_EQ(h.saved().output, (OutputSettings{OutputKind::speakers, h.layouts.coreInstalled}));

    panel.chooseLayout(1);
    EXPECT_EQ(window.output().playingLayout().name, "Booth 6.1");
    EXPECT_EQ(h.saved().output.layout, h.layouts.tunes.getChildFile("booth"));

    panel.chooseOutput(OutputKind::phones);
    EXPECT_FALSE(window.output().speakersOn());
    EXPECT_EQ(window.transport().outputText(), "PHONES");
    EXPECT_EQ(h.saved().output, (OutputSettings{OutputKind::phones, h.layouts.tunes.getChildFile("booth")}))
        << "the layout is kept for the next time speakers are chosen";
}

TEST(SettingsWindow, TheBoothKeyOpensTheNextPairAndIsSaved)
{
    Home h;
    MainWindow window({}, h.index, h.place());
    FakeCard card;
    window.attachOutputDevice(card.hooks());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    EXPECT_FALSE(panel.boothShown());
    panel.chooseBooth(true);
    EXPECT_TRUE(panel.boothShown());
    EXPECT_TRUE(window.output().boothOn());
    EXPECT_EQ(card.opened.back(), 4);
    EXPECT_TRUE(h.saved().output.booth);
    EXPECT_TRUE(panel.outputStatus().contains("Booth on channels 3-4")) << panel.outputStatus();

    card.channels = 2;
    panel.chooseBooth(false);
    EXPECT_FALSE(window.output().boothOn());
    EXPECT_FALSE(h.saved().output.booth);
    panel.chooseBooth(true);
    EXPECT_FALSE(panel.boothShown()) << "a card with two channels has no Booth";
    EXPECT_FALSE(h.saved().output.booth) << "nothing saved that does not play";
    EXPECT_TRUE(panel.outputStatus().contains("Booth not used")) << panel.outputStatus();
}

TEST(SettingsWindow, ACardWithTooFewChannelsIsSaidAndNothingChanges)
{
    Home h;
    h.installLayouts();
    MainWindow window({}, h.index, h.place());
    FakeCard card;
    card.channels = 2;
    window.attachOutputDevice(card.hooks());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    panel.chooseOutput(OutputKind::speakers);
    EXPECT_EQ(panel.shownOutput(), OutputKind::phones);
    EXPECT_FALSE(window.output().speakersOn());
    EXPECT_TRUE(panel.outputStatus().contains("the audio device has 2 output channels, the layout Default 4.1 needs 5"))
        << panel.outputStatus();
    EXPECT_TRUE(card.opened.empty());
    EXPECT_EQ(h.saved().output, OutputSettings{}) << "a choice that does not play is not saved";
    EXPECT_EQ(window.transport().outputText(), "PHONES");
}

// The saved choice is played once the application's device is open; when it cannot be, the phones
// play, the status line says why, and the file keeps the choice for a machine where it works.
TEST(SettingsWindow, TheSavedOutputIsPlayedWhenTheDeviceOpens)
{
    Home h;
    h.installLayouts();
    Settings saved;
    saved.output = {OutputKind::speakers, h.layouts.tunes.getChildFile("booth")};
    juce::String problem;
    ASSERT_TRUE(saveSettings(h.settingsFile, saved, problem)) << problem;
    {
        MainWindow window({}, h.index, h.place());
        EXPECT_FALSE(window.output().speakersOn()) << "no device yet";
        FakeCard card;
        window.attachOutputDevice(card.hooks());
        EXPECT_TRUE(window.output().speakersOn());
        EXPECT_EQ(window.output().playingLayout().name, "Booth 6.1");
        EXPECT_EQ(window.transport().outputText(), "SPEAKERS");
    }
    {
        MainWindow window({}, h.index, h.place());
        FakeCard card;
        card.channels = 4;
        window.attachOutputDevice(card.hooks());
        EXPECT_FALSE(window.output().speakersOn());
        EXPECT_TRUE(window.status().contains("the audio device has 4 output channels")) << window.status();
        EXPECT_EQ(h.saved().output, saved.output) << "kept as chosen";
    }
}

// ---- the speakers' ports (Plan 15.4c) ------------------------------------------------------------

namespace
{
const juce::StringArray fourOnePorts{"main_sub", "main_top_1", "main_top_2", "main_top_3", "main_top_4"};
const juce::String notLinked = "(not linked)";

juce::StringArray withNotLinked(juce::StringArray ports)
{
    ports.insert(0, notLinked);
    return ports;
}
} // namespace

// One row per output, named as the Core names its ports, each with the graph's playback ports to
// choose from; by default output n on playback port n. A choice links at once and is saved.
TEST(SettingsWindow, EachSpeakerOutputHasItsPortToChoose)
{
    Home h;
    h.installLayouts();
    MainWindow window({}, h.index, h.place());
    FakeCard card;
    speakerfix::FakePorts ports;
    window.attachOutputDevice(card.hooks(), ports.hooks());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    EXPECT_TRUE(panel.portRows().isEmpty()) << "no rows on the phones";

    panel.chooseOutput(OutputKind::speakers);
    ASSERT_TRUE(window.output().ownPorts());
    EXPECT_TRUE(card.opened.empty()) << "the device was not asked";
    EXPECT_EQ(panel.portRows(), fourOnePorts);
    EXPECT_TRUE(panel.portsSelectable());
    for (int row = 0; row < 5; ++row)
    {
        EXPECT_EQ(panel.portChoices(row), withNotLinked(speakerfix::playbackPorts(1, 8))) << row;
        EXPECT_EQ(panel.chosenPort(row), "system:playback_" + juce::String(row + 1)) << row;
    }
    EXPECT_TRUE(panel.outputStatus().contains("5 outputs on JACK ports main_sub to main_top_4, 5 linked"))
        << panel.outputStatus();
    EXPECT_TRUE(h.saved().output.ports.isEmpty()) << "the default is not written down: it follows the card";

    panel.choosePort(2, "system:playback_7");
    const juce::StringArray chosen{"system:playback_1", "system:playback_2", "system:playback_7", "system:playback_4",
                                   "system:playback_5"};
    EXPECT_EQ(ports.links.back(), chosen);
    EXPECT_EQ(h.saved().output.ports, chosen);
    EXPECT_EQ(panel.chosenPort(2), "system:playback_7");
    EXPECT_EQ(ports.opened.size(), 1u) << "a port choice links, it does not reopen";

    panel.choosePort(0, {});
    EXPECT_EQ(panel.chosenPort(0), "");
    EXPECT_EQ(h.saved().output.ports[0], "");
    EXPECT_TRUE(panel.outputStatus().contains("4 linked")) << panel.outputStatus();
    EXPECT_TRUE(panel.note().contains("main_sub")) << panel.note();
}

// Another layout has other outputs: its ports start from the default again.
TEST(SettingsWindow, AnotherLayoutStartsFromTheDefaultRouting)
{
    Home h;
    h.installLayouts();
    MainWindow window({}, h.index, h.place());
    FakeCard card;
    speakerfix::FakePorts ports;
    window.attachOutputDevice(card.hooks(), ports.hooks());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    panel.chooseOutput(OutputKind::speakers);
    panel.choosePort(1, "system:playback_8");
    ASSERT_FALSE(h.saved().output.ports.isEmpty());

    panel.chooseLayout(1);
    EXPECT_EQ(window.output().playingLayout().name, "Booth 6.1");
    EXPECT_TRUE(h.saved().output.ports.isEmpty());
    EXPECT_EQ(ports.links.back(), speakerfix::playbackPorts(1, 7));
    EXPECT_EQ(panel.portRows().size(), 7);
}

// A saved port that is not in the graph now (a card not plugged in) stays chosen, shown as missing,
// and is linked when it appears.
TEST(SettingsWindow, ASavedPortThatIsNotThereStaysChosen)
{
    Home h;
    h.installLayouts();
    Settings saved;
    saved.output = {OutputKind::speakers, h.layouts.coreInstalled,
                    {"Scarlett:playback_1", "system:playback_2", "system:playback_3", "system:playback_4", ""}};
    juce::String problem;
    ASSERT_TRUE(saveSettings(h.settingsFile, saved, problem)) << problem;
    MainWindow window({}, h.index, h.place());
    FakeCard card;
    speakerfix::FakePorts ports;
    window.attachOutputDevice(card.hooks(), ports.hooks());
    ASSERT_TRUE(window.output().ownPorts()) << window.output().problem();
    EXPECT_EQ(ports.links.back(), saved.output.ports);
    window.openSettings();
    auto& panel = *window.settingsPanel();
    EXPECT_EQ(panel.chosenPort(0), "Scarlett:playback_1");
    EXPECT_TRUE(panel.portChoices(0).contains("Scarlett:playback_1 (not there now)")) << panel.portChoices(0).joinIntoString("|");
    EXPECT_EQ(panel.chosenPort(4), "");
}

// No JACK ports of their own: the speakers play on the device's first channels, the rows are not
// there and the status line says why.
TEST(SettingsWindow, WithoutOwnPortsThereIsNothingToRoute)
{
    Home h;
    h.installLayouts();
    MainWindow window({}, h.index, h.place());
    FakeCard card;
    speakerfix::FakePorts ports;
    ports.refusal = "No JACK server reachable";
    window.attachOutputDevice(card.hooks(), ports.hooks());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    panel.chooseOutput(OutputKind::speakers);
    EXPECT_TRUE(window.output().speakersOn());
    EXPECT_FALSE(window.output().ownPorts());
    EXPECT_TRUE(panel.portRows().isEmpty());
    EXPECT_FALSE(panel.portsSelectable());
    EXPECT_TRUE(panel.outputStatus().contains("channels 1-5 of the audio device (no JACK ports of their own: No JACK "
                                              "server reachable)"))
        << panel.outputStatus();
}

// The port rows are rows like the others: their boxes as tall as a button, within the content's
// width, all of them reachable by scrolling, at the window sizes the other layout tests use.
TEST(SettingsWindow, ThePortRowsKeepTheRowsAtAnyWindowSize)
{
    Home h;
    h.installLayouts();
    MainWindow window({}, h.index, h.place());
    FakeCard card;
    speakerfix::FakePorts ports;
    window.attachOutputDevice(card.hooks(), ports.hooks());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    const auto openingWidth = panel.getWidth();
    panel.showCategory(SettingsPanel::Category::output);
    panel.chooseOutput(OutputKind::speakers);
    panel.chooseLayout(1); // seven rows
    ASSERT_EQ(panel.portRows().size(), 7);
    auto* scroller = panel.findParentComponentOfClass<juce::Viewport>();
    ASSERT_NE(scroller, nullptr);
    for (const auto size : {juce::Point<int>(648, 594), juce::Point<int>(1280, 800), juce::Point<int>(1920, 1080),
                            juce::Point<int>(480, 700)})
    {
        scroller->setSize(size.x, size.y);
        EXPECT_GE(panel.getHeight(), panel.naturalHeight()) << size.x << "x" << size.y;
        int buttonHeight = 0;
        for (auto* child : panel.getChildren())
            if (dynamic_cast<juce::TextButton*>(child) != nullptr && child->isVisible())
                buttonHeight = buttonHeight == 0 ? child->getHeight() : std::min(buttonHeight, child->getHeight());
        const auto boxes = panel.portBoxes();
        ASSERT_EQ(boxes.size(), 7u);
        for (auto* box : boxes)
        {
            EXPECT_TRUE(box->isVisible());
            EXPECT_GE(box->getHeight(), buttonHeight - 2) << size.x << "x" << size.y;
            EXPECT_LE(box->getHeight(), buttonHeight + 2) << "a row, not more: " << size.x << "x" << size.y;
            EXPECT_LE(box->getRight(), openingWidth) << size.x << "x" << size.y;
            EXPECT_LE(box->getBottom(), panel.getHeight()) << size.x << "x" << size.y;
            EXPECT_GT(box->getWidth(), openingWidth / 3) << "room for a port's name: " << size.x << "x" << size.y;
        }
        EXPECT_LE(panel.getWidth(), size.x) << "no sideways scrolling";
    }
}

// ---- Layout editor (Plan 15.4d) ------------------------------------------------------------------

namespace
{
// The questions the panel asked, answered with `answer`.
struct Asked
{
    bool answer = false;
    juce::StringArray questions;

    void attach(SettingsPanel& panel)
    {
        panel.confirm = [this](const juce::String& question, std::function<void(bool)> reply) {
            questions.add(question);
            reply(answer);
        };
    }
};

int choiceIndex(SettingsPanel& panel, const juce::String& text)
{
    return panel.layoutChoices().indexOf(text);
}
} // namespace

// New layout... opens IEM's editor in a window; what it saves is listed at once and plays when chosen.
TEST(SettingsWindow, ANewLayoutIsSavedListedAndCanBeChosen)
{
    Home h;
    h.installLayouts();
    MainWindow window({}, h.index, h.place());
    FakeCard card;
    window.attachOutputDevice(card.hooks());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    ASSERT_EQ(panel.layoutEditor(), nullptr);
    panel.pressNewLayout();
    ASSERT_NE(panel.layoutEditor(), nullptr);
    EXPECT_TRUE(panel.layoutEditor()->isVisible());
    auto& editor = panel.layoutEditor()->editor();
    EXPECT_EQ(editor.target().root, h.layouts.tunes);
    editor.setLoudspeakers(speakerfix::loudspeakersOf("default-4.1"));
    editor.chooseSub(1);
    editor.enterName("Club");
    ASSERT_TRUE(editor.pressSave()) << editor.message();
    EXPECT_EQ(panel.note(), "Layout saved: Club");
    const auto index = choiceIndex(panel, "Club (5 outputs, A3 Tunes)");
    ASSERT_GE(index, 0) << panel.layoutChoices().joinIntoString(" | ");

    panel.chooseOutput(OutputKind::speakers);
    panel.chooseLayout(index);
    EXPECT_EQ(window.output().playingLayout().name, "Club");
    EXPECT_EQ(h.saved().output.layout, h.layouts.tunes.getChildFile("Club"));

    panel.pressNewLayout();
    EXPECT_EQ(&panel.layoutEditor()->editor(), &editor) << "one editor at a time: the open one comes to the front";
    panel.layoutEditor()->closeButtonPressed();
    ASSERT_TRUE(uitest::pumpUntil([&] { return panel.layoutEditor() == nullptr; }));
}

// Edit layout... on A3 Core's layout starts from it and saves a copy among Tunes' own; Core's folders
// are never written.
TEST(SettingsWindow, EditingACoreLayoutSavesACopyAndNeverWritesTheCores)
{
    Home h;
    h.installLayouts();
    const auto coreBefore = speakerfix::filesIn(h.layouts.coreInstalled);
    MainWindow window({}, h.index, h.place());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    panel.chooseLayout(0);
    EXPECT_TRUE(panel.layoutEditable());
    EXPECT_FALSE(panel.layoutDeletable()) << "A3 Core's layout";
    panel.pressEditLayout();
    ASSERT_NE(panel.layoutEditor(), nullptr);
    auto& editor = panel.layoutEditor()->editor();
    EXPECT_EQ(editor.target().source, h.layouts.coreInstalled);
    EXPECT_FALSE(editor.target().sourceIsOwn);
    editor.enterName("Default copy");
    ASSERT_TRUE(editor.pressSave()) << editor.message();
    EXPECT_EQ(speakerfix::filesIn(h.layouts.coreInstalled), coreBefore);
    EXPECT_TRUE(speakerfix::entriesIn(h.layouts.coreUser).isEmpty());
    EXPECT_GE(choiceIndex(panel, "Default copy (5 outputs, A3 Tunes)"), 0) << panel.layoutChoices().joinIntoString(" | ");
}

// Delete layout... always asks, naming the folder; only Tunes' own, never A3 Core's, never the one
// playing.
TEST(SettingsWindow, DeletingAsksNamesTheFolderAndTakesOnlyTunesOwn)
{
    Home h;
    h.installLayouts();
    const auto booth = h.layouts.tunes.getChildFile("booth");
    MainWindow window({}, h.index, h.place());
    FakeCard card;
    window.attachOutputDevice(card.hooks());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    Asked asked;
    asked.attach(panel);

    panel.chooseLayout(0);
    panel.pressDeleteLayout();
    EXPECT_TRUE(asked.questions.isEmpty()) << "A3 Core's layout is never offered";
    EXPECT_TRUE(h.layouts.coreInstalled.getChildFile("main.decoder.json").existsAsFile());
    EXPECT_TRUE(panel.note().contains("never touched")) << panel.note();

    panel.chooseOutput(OutputKind::speakers);
    panel.chooseLayout(1);
    ASSERT_EQ(window.output().playingLayout().directory, booth);
    panel.pressDeleteLayout();
    EXPECT_TRUE(asked.questions.isEmpty()) << "the layout playing is not deleted";
    EXPECT_TRUE(panel.note().contains("plays now")) << panel.note();
    panel.chooseOutput(OutputKind::phones);

    ASSERT_TRUE(panel.layoutDeletable());
    asked.answer = false;
    panel.pressDeleteLayout();
    ASSERT_EQ(asked.questions.size(), 1);
    EXPECT_TRUE(asked.questions[0].contains(booth.getFullPathName())) << asked.questions[0];
    EXPECT_TRUE(asked.questions[0].contains("Booth 6.1")) << asked.questions[0];
    EXPECT_TRUE(booth.isDirectory()) << "No keeps it";

    asked.answer = true;
    panel.pressDeleteLayout();
    EXPECT_EQ(asked.questions.size(), 2);
    EXPECT_FALSE(booth.exists());
    EXPECT_EQ(panel.layoutChoices(), juce::StringArray{"Default 4.1 (5 outputs, A3 Core)"});
    EXPECT_EQ(h.saved().output.layout, juce::File()) << "the settings do not keep a deleted layout";
    EXPECT_TRUE(h.layouts.coreInstalled.getChildFile("main.decoder.json").existsAsFile());
}

// Saving over the layout that plays: the speakers play the new files at once.
TEST(SettingsWindow, ReplacingTheLayoutThatPlaysPlaysTheNewOne)
{
    Home h;
    h.installLayouts();
    MainWindow window({}, h.index, h.place());
    FakeCard card;
    window.attachOutputDevice(card.hooks());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    panel.chooseOutput(OutputKind::speakers);
    panel.chooseLayout(1);
    ASSERT_EQ(window.output().playingLayout().outputs, 7);
    panel.pressEditLayout();
    ASSERT_NE(panel.layoutEditor(), nullptr);
    auto& editor = panel.layoutEditor()->editor();
    EXPECT_TRUE(editor.target().sourceIsOwn);
    editor.setLoudspeakers(speakerfix::loudspeakersOf("default-4.1"));
    ASSERT_TRUE(editor.pressSave()) << editor.message();
    EXPECT_TRUE(window.output().speakersOn());
    EXPECT_EQ(window.output().playingLayout().outputs, 5) << "the new files play";
    EXPECT_EQ(card.opened.back(), 5);
    EXPECT_EQ(panel.layoutChoices()[1], "Booth 6.1 (5 outputs, A3 Tunes)") << "variant.json keeps the folder's name";
}

TEST(SettingsWindow, TheLayoutKeysKeepTheRowsAtAnyWindowSize)
{
    Home h;
    h.installLayouts();
    MainWindow window({}, h.index, h.place());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    panel.showCategory(SettingsPanel::Category::output);
    const auto openingWidth = panel.getWidth();
    auto* scroller = panel.findParentComponentOfClass<juce::Viewport>();
    ASSERT_NE(scroller, nullptr);
    std::vector<juce::TextButton*> keys;
    for (auto* child : panel.getChildren())
        if (auto* button = dynamic_cast<juce::TextButton*>(child); button != nullptr && button->getButtonText().endsWith("layout..."))
            keys.push_back(button);
    ASSERT_EQ(keys.size(), 3u);
    for (const auto size : {juce::Point<int>(648, 594), juce::Point<int>(1280, 800), juce::Point<int>(1920, 1080),
                            juce::Point<int>(480, 700)})
    {
        scroller->setSize(size.x, size.y);
        int rowHeight = 0;
        for (auto* child : panel.getChildren())
            if (dynamic_cast<juce::ComboBox*>(child) != nullptr && child->isVisible())
                rowHeight = child->getHeight();
        for (auto* key : keys)
        {
            EXPECT_TRUE(key->isVisible());
            EXPECT_GE(key->getHeight(), rowHeight - 2) << size.x << "x" << size.y;
            EXPECT_LE(key->getHeight(), rowHeight + 2 * rowHeight / 10 + 2) << "a row, not more: " << size.x << "x" << size.y;
            EXPECT_LE(key->getRight(), openingWidth) << size.x << "x" << size.y;
            EXPECT_GT(key->getWidth(), openingWidth / 6) << "room for its word: " << size.x << "x" << size.y;
            const auto font = juce::LookAndFeel::getDefaultLookAndFeel().getTextButtonFont(*key, key->getHeight());
            EXPECT_LE(juce::GlyphArrangement::getStringWidthInt(font, key->getButtonText()), key->getWidth())
                << key->getButtonText() << " fits at " << size.x << "x" << size.y;
        }
        EXPECT_EQ(keys[0]->getY(), keys[2]->getY()) << "one line";
        EXPECT_LE(panel.getWidth(), size.x) << "no sideways scrolling";
    }
}

namespace
{
// The block is PLAYBACK's (the settings' categories): its pictures are that category's whole content.
void writeOutputPicture(SettingsPanel& panel, const juce::File& out)
{
    const auto block = out.getFileName().startsWith("block");
    panel.showCategory(block ? SettingsPanel::Category::playback : SettingsPanel::Category::output);
    panel.setSize(panel.getWidth(), panel.naturalHeight());
    const auto image = panel.createComponentSnapshot(block ? panel.getLocalBounds() : panel.outputArea(), true, 1.0f);
    out.deleteFile();
    juce::FileOutputStream stream(out);
    ASSERT_TRUE(stream.openedOk());
    EXPECT_TRUE(juce::PNGImageFormat().writeImageToStream(image, stream));
}
} // namespace

// Not a check: with A3TUNES_TEST_PICTURES naming a folder, writes the OUTPUT section as a user meets
// it: on phones with layouts to choose from, on speakers, on a machine without layouts, and after a
// card with too few channels refused the choice.
TEST(SettingsWindow, OutputPicturesWhenAsked)
{
    const auto folder = juce::File(juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_PICTURES", {}));
    if (folder == juce::File())
        GTEST_SKIP() << "A3TUNES_TEST_PICTURES is not set";
    {
        Home h;
        h.installLayouts();
        MainWindow window({}, h.index, h.place());
        FakeCard card;
        window.attachOutputDevice(card.hooks());
        window.openSettings();
        auto& panel = *window.settingsPanel();
        writeOutputPicture(panel, folder.getChildFile("output-phones.png"));
        panel.chooseOutput(OutputKind::speakers);
        writeOutputPicture(panel, folder.getChildFile("output-speakers.png"));
        writePicture(window.transport(), folder.getChildFile("transport-speakers.png"));
    }
    {
        Home h;
        MainWindow window({}, h.index, h.place());
        FakeCard card;
        window.attachOutputDevice(card.hooks());
        window.openSettings();
        writeOutputPicture(*window.settingsPanel(), folder.getChildFile("output-no-layouts.png"));
    }
    {
        // The whole window at the sizes the layout tests use, scrolled down to OUTPUT, on speakers.
        Home h;
        h.installLayouts();
        MainWindow window({}, h.index, h.place());
        FakeCard card;
        window.attachOutputDevice(card.hooks());
        window.openSettings();
        auto& panel = *window.settingsPanel();
        panel.chooseOutput(OutputKind::speakers);
        auto* scroller = panel.findParentComponentOfClass<juce::Viewport>();
        ASSERT_NE(scroller, nullptr);
        for (const auto size : {juce::Point<int>(648, 594), juce::Point<int>(1280, 800), juce::Point<int>(1920, 1080),
                                juce::Point<int>(480, 700)})
        {
            scroller->setSize(size.x, size.y);
            scroller->setViewPosition(0, panel.getHeight());
            writePicture(*scroller, folder.getChildFile("output-window-" + juce::String(size.x) + "x" + juce::String(size.y) + ".png"));
        }
    }
    {
        // The speakers on their own JACK ports: the rows, one with a port chosen by hand, one unlinked,
        // and the window at the layout tests' sizes scrolled down to them.
        Home h;
        h.installLayouts();
        MainWindow window({}, h.index, h.place());
        FakeCard card;
        speakerfix::FakePorts ports;
        window.attachOutputDevice(card.hooks(), ports.hooks());
        window.openSettings();
        auto& panel = *window.settingsPanel();
        panel.chooseOutput(OutputKind::speakers);
        writeOutputPicture(panel, folder.getChildFile("output-ports-default.png"));
        panel.choosePort(2, "system:playback_7");
        panel.choosePort(4, {});
        writeOutputPicture(panel, folder.getChildFile("output-ports-chosen.png"));
        auto* scroller = panel.findParentComponentOfClass<juce::Viewport>();
        ASSERT_NE(scroller, nullptr);
        for (const auto size : {juce::Point<int>(648, 594), juce::Point<int>(1280, 800), juce::Point<int>(1920, 1080),
                                juce::Point<int>(480, 700)})
        {
            scroller->setSize(size.x, size.y);
            scroller->setViewPosition(0, panel.getHeight());
            writePicture(*scroller, folder.getChildFile("output-ports-" + juce::String(size.x) + "x" + juce::String(size.y) + ".png"));
        }
    }
    {
        Home h;
        h.installLayouts();
        MainWindow window({}, h.index, h.place());
        FakeCard card;
        speakerfix::FakePorts ports;
        ports.refusal = "No JACK server reachable";
        window.attachOutputDevice(card.hooks(), ports.hooks());
        window.openSettings();
        window.settingsPanel()->chooseOutput(OutputKind::speakers);
        writeOutputPicture(*window.settingsPanel(), folder.getChildFile("output-ports-none.png"));
    }
    {
        Home h;
        h.installLayouts();
        MainWindow window({}, h.index, h.place());
        FakeCard card;
        card.channels = 2;
        window.attachOutputDevice(card.hooks());
        window.openSettings();
        auto& panel = *window.settingsPanel();
        panel.chooseOutput(OutputKind::speakers);
        writeOutputPicture(panel, folder.getChildFile("output-too-few-channels.png"));
    }
    {
        // The layout keys (15.4d), on phones with layouts of both kinds, at the layout tests' sizes.
        Home h;
        h.installLayouts();
        MainWindow window({}, h.index, h.place());
        FakeCard card;
        window.attachOutputDevice(card.hooks());
        window.openSettings();
        auto& panel = *window.settingsPanel();
        panel.chooseLayout(1);
        writeOutputPicture(panel, folder.getChildFile("output-layout-keys.png"));
        auto* scroller = panel.findParentComponentOfClass<juce::Viewport>();
        ASSERT_NE(scroller, nullptr);
        for (const auto size : {juce::Point<int>(648, 594), juce::Point<int>(1280, 800), juce::Point<int>(1920, 1080),
                                juce::Point<int>(480, 700)})
        {
            scroller->setSize(size.x, size.y);
            scroller->setViewPosition(0, panel.getHeight());
            writePicture(*scroller, folder.getChildFile("output-layout-keys-" + juce::String(size.x) + "x" + juce::String(size.y) + ".png"));
        }
    }
}

// Not a check: with A3TUNES_TEST_PICTURES naming a folder, the Booth's choices in OUTPUT (beside the phones
// with a booth layout, beside the speakers with the default, a refusal) and the header's BOOTH pot greyed
// and live, each at 1366x768 and 1920x1080.
TEST(SettingsWindow, BoothPicturesWhenAsked)
{
    const auto folder = juce::File(juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_PICTURES", {}));
    if (folder == juce::File())
        GTEST_SKIP() << "A3TUNES_TEST_PICTURES is not set";
    const juce::Point<int> sizes[] = {{1366, 768}, {1920, 1080}};
    const auto name = [](const juce::String& what, juce::Point<int> size) {
        return what + "-" + juce::String(size.x) + "x" + juce::String(size.y) + ".png";
    };
    const auto settingsAt = [&](SettingsPanel& panel, const juce::String& what) {
        writeOutputPicture(panel, folder.getChildFile(what + ".png"));
        auto* scroller = panel.findParentComponentOfClass<juce::Viewport>();
        ASSERT_NE(scroller, nullptr);
        for (const auto size : sizes)
        {
            scroller->setSize(size.x, size.y);
            scroller->setViewPosition(0, panel.getHeight());
            writePicture(*scroller, folder.getChildFile(name("window-" + what, size)));
        }
    };
    const auto headerAt = [&](MainWindow& window, const juce::String& what) {
        for (const auto size : sizes)
        {
            window.setSize(size.x, size.y);
            const auto& levels = window.outputLevels();
            const auto row = juce::Rectangle<int>(0, 0, window.getWidth(), levels.getBottom());
            auto image = window.createComponentSnapshot(row, true, 1.0f);
            auto out = folder.getChildFile(name("header-" + what, size));
            out.deleteFile();
            juce::FileOutputStream stream(out);
            ASSERT_TRUE(stream.openedOk());
            EXPECT_TRUE(juce::PNGImageFormat().writeImageToStream(image, stream));
            const auto zoom = window.createComponentSnapshot(levels.getBounds(), true, 3.0f);
            auto zoomOut = folder.getChildFile(name("header-zoom-" + what, size));
            zoomOut.deleteFile();
            juce::FileOutputStream zoomStream(zoomOut);
            ASSERT_TRUE(zoomStream.openedOk());
            EXPECT_TRUE(juce::PNGImageFormat().writeImageToStream(zoom, zoomStream));
        }
    };
    {
        Home h;
        h.installLayouts();
        MainWindow window({}, h.index, h.place());
        FakeCard card;
        card.channels = 12;
        window.attachOutputDevice(card.hooks());
        headerAt(window, "booth-off");
        window.openSettings();
        auto& panel = *window.settingsPanel();
        settingsAt(panel, "booth-off");
        panel.chooseBoothLayout(1);
        panel.chooseBooth(true);
        settingsAt(panel, "booth-phones-layout");
        headerAt(window, "booth-on");
        panel.chooseOutput(OutputKind::speakers);
        panel.chooseBoothLayout(0);
        settingsAt(panel, "booth-speakers-default");
        headerAt(window, "booth-speakers");
        card.channels = 10; // 5 + 7 outputs do not fit
        panel.chooseBoothLayout(2);
        settingsAt(panel, "booth-speakers-refused");
    }
}

namespace
{
// The application's device as BlockControl drives it (BlockDevice): what ran, what reopened, and the
// frames the device reports, which the test moves as PipeWire would.
struct FakeBlockDevice
{
    std::vector<audioblock::Command> ran;
    std::vector<int> reopened;
    int exitCode = 0;
    int frames = 0;
    double nowMs = 0.0;

    BlockDevice hooks()
    {
        BlockDevice device;
        device.run = [this](const audioblock::Command& command) {
            ran.push_back(command);
            return exitCode;
        };
        device.setClientLatency = [](const juce::String&) {};
        device.reopen = [this](int block) {
            reopened.push_back(block);
            return juce::String();
        };
        device.current = [this] { return frames; };
        device.nowMs = [this] { return nowMs; };
        return device;
    }
};
} // namespace

// Settings, OUTPUT, Block: the four choices, 64 marked; a choice is applied to the device at once (the
// forced quantum, the device reopened) and saved; the line under it shows what the device runs.
TEST(SettingsWindow, TheBlockIsChosenAppliedSavedAndShownAsTheDeviceRunsIt)
{
    Home h;
    MainWindow window({}, h.index, h.place());
    FakeBlockDevice device;
    device.frames = 128;
    window.attachBlockDevice(device.hooks());
    ASSERT_EQ(device.ran.size(), 1u) << "the stored block is forced at start";
    EXPECT_EQ(device.ran[0], audioblock::forceQuantumCommand(128));
    window.openSettings();
    auto& panel = *window.settingsPanel();
    EXPECT_TRUE(panel.blockSelectable());
    EXPECT_EQ(panel.blockChoices(),
              juce::StringArray({"64 frames (1.5 ms), over budget with two decks", "128 frames (2.9 ms)", "256 frames (5.8 ms)",
                                 "512 frames (11.6 ms)"}));
    EXPECT_EQ(panel.shownBlock(), 128);
    EXPECT_EQ(panel.blockStatus(), "In effect: 128 frames (2.9 ms)");

    panel.chooseBlock(256);
    EXPECT_EQ(device.ran.back(), audioblock::forceQuantumCommand(256));
    EXPECT_EQ(device.reopened, std::vector<int>{256});
    EXPECT_EQ(h.saved().audioBlock, 256) << "saved once applied";
    EXPECT_EQ(panel.shownBlock(), 256);
    device.frames = 256;
    panel.refreshOutput();
    EXPECT_EQ(panel.blockStatus(), "In effect: 256 frames (5.8 ms)");
}

// pw-metadata refused (no PipeWire): said in plain words, nothing saved, the box back on what was.
TEST(SettingsWindow, ARefusedBlockIsSaidAndNotSaved)
{
    Home h;
    MainWindow window({}, h.index, h.place());
    FakeBlockDevice device;
    device.frames = 128;
    window.attachBlockDevice(device.hooks());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    device.exitCode = 1;
    panel.chooseBlock(512);
    EXPECT_EQ(h.saved().audioBlock, 128);
    EXPECT_EQ(panel.shownBlock(), 128);
    EXPECT_TRUE(panel.blockStatus().contains("pw-metadata")) << panel.blockStatus();
    EXPECT_TRUE(device.reopened.empty());
}

// A device that keeps another block (another client holds the graph) is said once PipeWire had its
// moment; the choice stays saved, as asked.
TEST(SettingsWindow, ADeviceThatKeepsAnotherBlockIsSaid)
{
    Home h;
    MainWindow window({}, h.index, h.place());
    FakeBlockDevice device;
    device.frames = 128;
    window.attachBlockDevice(device.hooks());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    panel.chooseBlock(64);
    device.nowMs += BlockControl::settleMs + 1.0;
    panel.refreshOutput();
    EXPECT_TRUE(panel.blockStatus().contains("not 64")) << panel.blockStatus();
    EXPECT_EQ(h.saved().audioBlock, 64);
}

// The saved block is the one forced at the next start.
TEST(SettingsWindow, TheSavedBlockIsForcedAtStart)
{
    Home h;
    {
        SettingsStore store(h.settingsFile);
        ASSERT_TRUE(store.update([](Settings& s) { s.audioBlock = 512; })) << store.problem();
    }
    MainWindow window({}, h.index, h.place());
    FakeBlockDevice device;
    window.attachBlockDevice(device.hooks());
    ASSERT_FALSE(device.ran.empty());
    EXPECT_EQ(device.ran[0], audioblock::forceQuantumCommand(512));
}

TEST(SettingsWindow, WithoutADeviceTheBlockSaysSo)
{
    Home h;
    MainWindow window({}, h.index, h.place());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    EXPECT_FALSE(panel.blockSelectable());
    EXPECT_TRUE(panel.blockStatus().contains("No audio device")) << panel.blockStatus();
    panel.chooseBlock(256);
    EXPECT_EQ(h.saved().audioBlock, 128) << "nothing saved";
}

// The header's BOOTH pot follows the Booth: greyed until it plays on channels 3-4; PHONES greyed while
// the speakers play.
TEST(SettingsWindow, TheHeaderPotsFollowWhatPlays)
{
    Home h;
    h.installLayouts();
    MainWindow window({}, h.index, h.place());
    FakeCard card;
    window.attachOutputDevice(card.hooks());
    auto& levels = window.outputLevels();
    EXPECT_FALSE(levels.pot(Mixer::Output::booth).isEnabled());
    EXPECT_TRUE(levels.pot(Mixer::Output::phones).isEnabled());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    panel.chooseBooth(true);
    EXPECT_TRUE(levels.pot(Mixer::Output::booth).isEnabled());
    EXPECT_TRUE(levels.mixPot().isEnabled()) << "MIX with PHONES";
    panel.chooseOutput(OutputKind::speakers);
    EXPECT_FALSE(levels.pot(Mixer::Output::booth).isEnabled());
    EXPECT_FALSE(levels.pot(Mixer::Output::phones).isEnabled());
    EXPECT_FALSE(levels.mixPot().isEnabled());
    EXPECT_TRUE(levels.pot(Mixer::Output::main).isEnabled());
    panel.chooseOutput(OutputKind::phones);
    EXPECT_TRUE(levels.pot(Mixer::Output::phones).isEnabled());
    EXPECT_TRUE(levels.mixPot().isEnabled());
    EXPECT_TRUE(levels.pot(Mixer::Output::booth).isEnabled()) << "the Booth comes back with the phones";
}

// The Booth's own layout and its first channel: chosen in OUTPUT, played at once and saved when they play;
// while the Booth is off a choice is only remembered.
TEST(SettingsWindow, TheBoothsLayoutAndChannelAreChosenPlayedAndSaved)
{
    Home h;
    h.installLayouts();
    MainWindow window({}, h.index, h.place());
    FakeCard card;
    card.channels = 12;
    window.attachOutputDevice(card.hooks());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    const auto layouts = panel.boothLayoutChoices();
    ASSERT_EQ(layouts.size(), 3);
    EXPECT_TRUE(layouts[0].startsWith("Default")) << layouts[0];
    EXPECT_EQ(layouts[1], "Default 4.1 (5 outputs, A3 Core)");
    EXPECT_EQ(layouts[2], "Booth 6.1 (7 outputs, A3 Tunes)");
    const auto channels = panel.boothChannelChoices();
    EXPECT_EQ(channels[0], "Right after Main's outputs");
    EXPECT_EQ(channels[3], "From channel 3");
    EXPECT_GE(channels.size(), 13) << "a first channel for each of the card's 12";

    panel.chooseBoothLayout(1);
    EXPECT_FALSE(window.output().boothOn()) << "the Booth is off: only remembered";
    EXPECT_EQ(h.saved().output.boothLayout, h.layouts.coreInstalled);
    EXPECT_EQ(panel.shownBoothLayout(), 1);

    panel.chooseBooth(true);
    EXPECT_TRUE(window.output().boothDecoded());
    EXPECT_EQ(card.opened.back(), 7);
    EXPECT_TRUE(panel.outputStatus().contains("Booth: Default 4.1, 5 outputs on channels 3-7")) << panel.outputStatus();

    panel.chooseBoothChannel(5);
    EXPECT_EQ(card.opened.back(), 9);
    EXPECT_EQ(h.saved().output.boothChannel, 5);
    EXPECT_EQ(panel.shownBoothChannel(), 5);

    panel.chooseBoothLayout(0);
    EXPECT_TRUE(window.output().boothOn());
    EXPECT_FALSE(window.output().boothDecoded()) << "the default beside the phones: Main's sum as a pair";
    EXPECT_TRUE(panel.outputStatus().contains("Booth on channels 5-6")) << panel.outputStatus();
    EXPECT_EQ(h.saved().output.boothLayout, juce::File());
}

// Beside the speakers the Booth key is live; with no booth layout chosen the Booth plays the speaker
// layout's own booth, as A3 Core. A choice the card cannot hold is said, not saved, and the Booth plays on.
TEST(SettingsWindow, BesideTheSpeakersTheBoothHasItsOwnDecoder)
{
    Home h;
    h.installLayouts();
    MainWindow window({}, h.index, h.place());
    FakeCard card;
    card.channels = 10;
    window.attachOutputDevice(card.hooks());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    panel.chooseOutput(OutputKind::speakers);
    EXPECT_TRUE(panel.boothSelectable());
    panel.chooseBooth(true);
    EXPECT_TRUE(window.output().boothDecoded());
    EXPECT_EQ(card.opened.back(), 10);
    EXPECT_TRUE(panel.outputStatus().contains("Booth: Default 4.1, 5 outputs on channels 6-10")) << panel.outputStatus();
    EXPECT_TRUE(h.saved().output.booth);
    auto& levels = window.outputLevels();
    EXPECT_TRUE(levels.pot(Mixer::Output::booth).isEnabled()) << "the Booth plays beside the speakers";
    EXPECT_FALSE(levels.pot(Mixer::Output::phones).isEnabled());

    panel.chooseBoothLayout(2); // the 6.1: 5 + 7 outputs, the card has 10
    EXPECT_TRUE(panel.outputStatus().contains("Booth not used")) << panel.outputStatus();
    EXPECT_EQ(h.saved().output.boothLayout, juce::File()) << "not saved";
    EXPECT_EQ(panel.shownBoothLayout(), 0) << "the box shows what is chosen and plays";
    EXPECT_TRUE(window.output().boothDecoded()) << "the Booth plays on as it was";
}

// Edit... beside the booth layout opens the layout editor on that layout; the default is no layout to edit.
TEST(SettingsWindow, EditBesideTheBoothLayoutOpensTheEditorOnIt)
{
    Home h;
    h.installLayouts();
    MainWindow window({}, h.index, h.place());
    FakeCard card;
    window.attachOutputDevice(card.hooks());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    EXPECT_FALSE(panel.boothLayoutEditable()) << "the default names no layout";
    panel.chooseBoothLayout(2);
    ASSERT_TRUE(panel.boothLayoutEditable());
    panel.pressEditBoothLayout();
    ASSERT_NE(panel.layoutEditor(), nullptr);
    EXPECT_EQ(panel.layoutEditor()->editor().target().source, h.layouts.tunes.getChildFile("booth"));
    EXPECT_TRUE(panel.layoutEditor()->editor().target().sourceIsOwn);
    panel.closeLayoutEditor();
}

// Pictures of the block row: in effect, applying, and a device that keeps another block.
TEST(SettingsWindow, BlockPicturesWhenAsked)
{
    const auto folder = juce::File(juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_PICTURES", {}));
    if (folder == juce::File())
        GTEST_SKIP() << "A3TUNES_TEST_PICTURES is not set";
    Home h;
    MainWindow window({}, h.index, h.place());
    FakeCard card;
    window.attachOutputDevice(card.hooks());
    FakeBlockDevice device;
    device.frames = 128;
    window.attachBlockDevice(device.hooks());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    panel.refreshOutput();
    writeOutputPicture(panel, folder.getChildFile("block-in-effect.png"));
    panel.chooseBlock(64);
    device.nowMs += BlockControl::settleMs + 1.0;
    panel.refreshOutput();
    writeOutputPicture(panel, folder.getChildFile("block-kept-by-graph.png"));
    device.exitCode = 1;
    panel.chooseBlock(256);
    writeOutputPicture(panel, folder.getChildFile("block-refused.png"));
}

// ---- Categories ---------------------------------------------------------------------------------

namespace
{
using Category = SettingsPanel::Category;
constexpr Category categories[] = {Category::library, Category::output, Category::separation, Category::playback};

// The texts of the controls shown now.
juce::String shownText(juce::Component& panel)
{
    juce::String text;
    for (auto* child : panel.getChildren())
        if (child->isVisible())
            text << allText(*child);
    return text;
}

bool isControl(juce::Component* c)
{
    return dynamic_cast<juce::Button*>(c) != nullptr || dynamic_cast<juce::TextEditor*>(c) != nullptr
           || dynamic_cast<juce::ComboBox*>(c) != nullptr || dynamic_cast<juce::ListBox*>(c) != nullptr;
}
} // namespace

// The settings in four categories, a key each across the top: LIBRARY (where it opens), OUTPUT,
// SEPARATION, PLAYBACK. A key shows its category alone; the content is as tall as it, not as all.
TEST(SettingsWindow, TheSettingsAreInFourCategories)
{
    Home h;
    h.installLayouts();
    MainWindow window({}, h.index, h.place());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    EXPECT_EQ(panel.shownCategory(), Category::library) << "it opens on LIBRARY";
    EXPECT_EQ(panel.categoryKey(Category::library).getButtonText(), "LIBRARY");
    EXPECT_EQ(panel.categoryKey(Category::output).getButtonText(), "OUTPUT");
    EXPECT_EQ(panel.categoryKey(Category::separation).getButtonText(), "SEPARATION");
    EXPECT_EQ(panel.categoryKey(Category::playback).getButtonText(), "PLAYBACK");
    const struct
    {
        Category category;
        const char* shown;
        const char* notShown;
    } expected[] = {{Category::library, "Add folder...", "Check connection"},
                    {Category::output, "Phones (binaural)", "Add folder..."},
                    {Category::separation, "Check connection", "3D preview on at start"},
                    {Category::playback, "3D preview on at start", "Phones (binaural)"}};
    std::vector<int> heights;
    for (const auto& e : expected)
    {
        panel.categoryKey(e.category).triggerClick();
        uitest::pumpFor(20);
        EXPECT_EQ(panel.shownCategory(), e.category);
        for (const auto c : categories)
            EXPECT_EQ(panel.categoryKey(c).getToggleState(), c == e.category) << "the shown one is lit";
        const auto text = shownText(panel);
        EXPECT_TRUE(text.contains(e.shown)) << e.shown;
        EXPECT_FALSE(text.contains(e.notShown)) << e.notShown;
        heights.push_back(panel.naturalHeight());
        std::vector<juce::Component*> shown;
        for (auto* child : panel.getChildren())
            if (child->isVisible() && !child->getBounds().isEmpty())
                shown.push_back(child);
        for (auto* a : shown)
            for (auto* b : shown)
                if (a != b)
                    EXPECT_FALSE(a->getBounds().intersects(b->getBounds())) << a->getName() << "/" << b->getName();
    }
    EXPECT_NE(heights[0], heights[2]) << "LIBRARY is shorter than SEPARATION";
    EXPECT_TRUE(shownText(panel).contains("Block")) << "the block is PLAYBACK's";
}

// Every control of the panel is in one category and only one (the category keys in all), so nothing
// is out of reach.
TEST(SettingsWindow, EveryControlIsInExactlyOneCategory)
{
    Home h;
    h.installLayouts();
    MainWindow window({}, h.index, h.place());
    FakeCard card;
    window.attachOutputDevice(card.hooks());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    ASSERT_TRUE(panel.noticeShown()) << "a first opening: the notice's key is there too";
    std::map<juce::Component*, int> seen;
    for (const auto c : categories)
    {
        panel.showCategory(c);
        for (auto* child : panel.getChildren())
            if (isControl(child) && child->isVisible() && !child->getBounds().isEmpty())
                ++seen[child];
    }
    for (auto* child : panel.getChildren())
    {
        if (!isControl(child))
            continue;
        const auto isKey = std::any_of(std::begin(categories), std::end(categories),
                                       [&](Category c) { return &panel.categoryKey(c) == child; });
        EXPECT_EQ(seen[child], isKey ? 4 : 1) << allText(*child);
    }
}

// The category last shown is the one the window opens on again (in this run).
TEST(SettingsWindow, TheLastCategoryIsShownAgain)
{
    Home h;
    MainWindow window({}, h.index, h.place());
    window.openSettings();
    window.settingsPanel()->categoryKey(Category::separation).triggerClick();
    uitest::pumpFor(20);
    auto* settings = dynamic_cast<SettingsWindow*>(window.settingsPanel()->getTopLevelComponent());
    ASSERT_NE(settings, nullptr);
    settings->closeButtonPressed();
    window.openSettings();
    EXPECT_EQ(window.settingsPanel()->shownCategory(), Category::separation);
}
