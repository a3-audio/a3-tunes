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
#include "ui/DeckEngine.h"
#include "ui/DeckHeader.h"
#include "ui/EditorSession.h"
#include "ui/HeadphoneEq.h"
#include "ui/ZoneOutputs.h"
#include "MessagePump.h"
#include "UiTestImages.h"
#include "ui/Palette.h"
#include "SpeakerFixtures.h"
#include "TinyA3mkv.h"

#include <ModalToken.h>
#include <SeparationToken.h>
#include <DiscogsToken.h>
#include <HttpTransport.h>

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
    PrepareOutcome prepareTrack(const PrepareJob&, const GridFn&, const ProgressFn&, const StopFn&) override { return {}; }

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
        // The keys' height, on the page with the most of them; then the fields of every page, one page at a time.
        panel.showPage(SettingsPanel::Page::folders);
        int buttonHeight = 0;
        for (auto* child : panel.getChildren())
            if (dynamic_cast<juce::TextButton*>(child) != nullptr && child->isVisible())
                buttonHeight = buttonHeight == 0 ? child->getHeight() : std::min(buttonHeight, child->getHeight());
        ASSERT_GT(buttonHeight, 0);
        for (const auto& info : SettingsPanel::pages())
        {
            panel.showPage(info.page);
            for (auto* child : panel.getChildren())
                if ((dynamic_cast<juce::TextEditor*>(child) != nullptr || dynamic_cast<juce::ComboBox*>(child) != nullptr)
                    && child->isVisible())
                {
                    ++fields;
                    EXPECT_GE(child->getHeight(), buttonHeight - 2)
                        << "a field is " << child->getHeight() << " px high, the buttons " << buttonHeight << ", at "
                        << size.x << "x" << size.y << " on " << info.word;
                }
        }
        // Discogs token; provider, address, server token, model set, cost mode, price; Modal token id and
        // secret; block, speaker layouts, headphone curve (the boxes of Ambisonic, MAIN and BOOTH are their
        // chapters')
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
    // The width it was designed for (the opening window may be narrower on a small screen).
    const auto openingWidth = SettingsPanel::designedWidth();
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
    // The width it was designed for (the opening window may be narrower on a small screen).
    const auto openingWidth = SettingsPanel::designedWidth();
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

// ---- OUTPUT (plan 2026-12-09): five chapters, three JACK clients -------------------------------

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

int zoneChoice(ZoneChapter& chapter, const juce::String& text)
{
    return chapter.layoutChoices().indexOf(text);
}
} // namespace

// Without layouts MAIN and BOOTH are silent and say so; the phones play on their own client.
TEST(SettingsWindow, WithoutLayoutsOnlyThePhonesPlayAndTheOutputSaysWhy)
{
    Home h;
    MainWindow window({}, h.index, h.place());
    speakerfix::FakeZonePorts ports;
    window.attachOutputs(ports.hooks());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    EXPECT_TRUE(panel.layoutChoices().isEmpty());
    EXPECT_TRUE(panel.outputStatus().contains("No speaker layouts on this machine")) << panel.outputStatus();
    EXPECT_EQ(ports.open.count(OutputZone::main), 0u);
    EXPECT_EQ(ports.open[OutputZone::phones], juce::StringArray({"phones_L", "phones_R"}));
    EXPECT_EQ(panel.zoneChapter(OutputZone::main).layoutChoices(), juce::StringArray{"Default (none)"});
    EXPECT_FALSE(panel.zoneChapter(OutputZone::main).subSelectable());
    EXPECT_FALSE(window.outputLevels().pot(Mixer::Output::main).isEnabled());
    EXPECT_FALSE(window.outputLevels().pot(Mixer::Output::booth).isEnabled());
    EXPECT_TRUE(window.outputLevels().pot(Mixer::Output::phones).isEnabled());
}

// MAIN and BOOTH play the default at once (the shipped layout, the Booth MAIN's), each on its own client;
// a layout chosen for one zone plays there at once, is saved, and leaves the other alone.
TEST(SettingsWindow, EachZoneChoosesItsLayoutPlaysItAndSavesIt)
{
    Home h;
    h.installLayouts();
    MainWindow window({}, h.index, h.place());
    speakerfix::FakeZonePorts ports;
    window.attachOutputs(ports.hooks());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    auto& main = panel.zoneChapter(OutputZone::main);
    auto& booth = panel.zoneChapter(OutputZone::booth);
    EXPECT_EQ(main.layoutChoices(), juce::StringArray({"Default (Default 4.1)", "Default 4.1 (5 outputs, A3 Core)",
                                                       "Booth 6.1 (7 outputs, A3 Tunes)"}));
    EXPECT_EQ(main.shownLayout(), 0);
    EXPECT_EQ(ports.open[OutputZone::main].size(), 5);
    EXPECT_EQ(ports.open[OutputZone::booth][0], "booth_sub");
    EXPECT_EQ(window.transport().outputText(), "JACK");
    EXPECT_TRUE(window.outputLevels().pot(Mixer::Output::booth).isEnabled());

    booth.chooseLayout(zoneChoice(booth, "Booth 6.1 (7 outputs, A3 Tunes)"));
    EXPECT_EQ(ports.open[OutputZone::booth].size(), 7);
    EXPECT_EQ(ports.open[OutputZone::main].size(), 5) << "MAIN is not touched";
    EXPECT_EQ(h.saved().output.booth.layout, h.layouts.tunes.getChildFile("booth"));
    EXPECT_EQ(h.saved().output.main.layout, juce::File()) << "MAIN keeps the default";
    EXPECT_EQ(booth.shownLayout(), 2);
    EXPECT_TRUE(panel.note().startsWith("BOOTH layout")) << panel.note();

    booth.chooseLayout(0);
    EXPECT_EQ(h.saved().output.booth.layout, juce::File());
    EXPECT_EQ(ports.open[OutputZone::booth].size(), 5) << "back on MAIN's layout";
}

// Subwoofer off: the zone's client has no sub port and the choice is saved; Crossover is greyed while no sub
// plays, and a crossover of its own is saved in Hz.
TEST(SettingsWindow, SubAndCrossoverAreAppliedAndSaved)
{
    Home h;
    h.installLayouts();
    MainWindow window({}, h.index, h.place());
    speakerfix::FakeZonePorts ports;
    window.attachOutputs(ports.hooks());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    auto& main = panel.zoneChapter(OutputZone::main);
    EXPECT_TRUE(main.subShown());
    EXPECT_FLOAT_EQ(main.crossoverShown(), 150.0f) << "the layout's own";
    EXPECT_TRUE(main.crossoverIsTheLayouts());

    main.chooseSub(false);
    EXPECT_FALSE(h.saved().output.main.sub);
    EXPECT_EQ(ports.open[OutputZone::main][0], "main_top_1") << "no sub port";
    EXPECT_FALSE(main.subShown());
    EXPECT_FALSE(main.crossoverSelectable());
    EXPECT_EQ(ports.open[OutputZone::booth][0], "booth_sub") << "BOOTH keeps its sub";
    main.chooseSub(true);
    EXPECT_EQ(ports.open[OutputZone::main][0], "main_sub");

    main.chooseCrossover(90.0f);
    EXPECT_FLOAT_EQ(h.saved().output.main.crossoverHz, 90.0f);
    EXPECT_FLOAT_EQ(main.crossoverShown(), 90.0f);
    EXPECT_FALSE(main.crossoverIsTheLayouts());
    main.chooseCrossover(150.0f);
    EXPECT_FLOAT_EQ(h.saved().output.main.crossoverHz, 0.0f) << "the layout's own again: it follows the layout";
}

// Ambisonic: an order for each output and a weight for each zone, applied and saved; the bus follows the highest
// order of the outputs that are on.
TEST(SettingsWindow, OrdersAndWeightsAreAppliedAndSavedPerOutput)
{
    Home h;
    h.installLayouts();
    MainWindow window({}, h.index, h.place());
    speakerfix::FakeZonePorts ports;
    window.attachOutputs(ports.hooks());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    panel.showPage(SettingsPanel::Page::ambisonic);
    auto& page = panel.ambisonicPage();
    EXPECT_TRUE(page.selectable());
    for (const auto zone : {OutputZone::main, OutputZone::booth, OutputZone::phones})
    {
        EXPECT_EQ(page.orderChoices(zone),
                  juce::StringArray({"1st order (4 channels)", "2nd order (9 channels)", "3rd order (16 channels)"}));
        EXPECT_EQ(page.shownOrder(zone), 3);
    }
    for (const auto zone : {OutputZone::main, OutputZone::booth})
    {
        EXPECT_EQ(page.weightChoices(zone), juce::StringArray({"basic", "max-rE", "in-phase"}));
        EXPECT_EQ(page.shownWeight(zone), DecoderWeight::inPhase);
    }
    EXPECT_TRUE(page.weightChoices(OutputZone::phones).isEmpty()) << "IEM's binaural decoder has no weights";
    EXPECT_TRUE(page.busText().startsWith("3rd order (16 channels)")) << page.busText();
    EXPECT_TRUE(page.text().contains("in-phase:"));
    EXPECT_FALSE(page.text().contains("max-rE:"));

    page.chooseWeight(OutputZone::main, DecoderWeight::maxRe);
    EXPECT_EQ(h.saved().output.main.weight, DecoderWeight::maxRe);
    EXPECT_EQ(h.saved().output.booth.weight, DecoderWeight::inPhase) << "BOOTH keeps its own";
    EXPECT_EQ(page.shownWeight(OutputZone::main), DecoderWeight::maxRe);
    EXPECT_EQ(page.shownWeight(OutputZone::booth), DecoderWeight::inPhase);
    EXPECT_TRUE(page.text().contains("max-rE:") && page.text().contains("in-phase:")) << page.text();
    EXPECT_EQ(panel.note(), "MAIN decoder weight: max-rE");

    page.chooseOrder(OutputZone::booth, 2);
    page.chooseOrder(OutputZone::phones, 1);
    EXPECT_TRUE(page.busText().startsWith("3rd order")) << "MAIN is still at 3: " << page.busText();
    page.chooseOrder(OutputZone::main, 1);
    EXPECT_EQ(h.saved().output.main.order, 1);
    EXPECT_EQ(h.saved().output.booth.order, 2);
    EXPECT_EQ(h.saved().output.phonesOrder, 1);
    EXPECT_EQ(page.shownOrder(OutputZone::phones), 1);
    EXPECT_TRUE(page.busText().startsWith("2nd order (9 channels)")) << page.busText();
    for (int deck = 0; deck < 2; ++deck)
    {
        const auto* spatial = window.session().decks().deck(deck).spatialPorts().deckSpatial();
        ASSERT_NE(spatial, nullptr);
        EXPECT_EQ(spatial->order(), 2) << "the decks are encoded at the bus's order";
        EXPECT_EQ(spatial->phonesOrder(), 1);
    }
    panel.zoneChapter(OutputZone::booth).chooseOn(false);
    EXPECT_TRUE(page.busText().startsWith("1st order (4 channels)")) << "BOOTH is off: " << page.busText();

    EXPECT_EQ(page.shownStaticPan(), StaticPan::sides) << "the default";
    for (const auto pan : {StaticPan::mono, StaticPan::front, StaticPan::sides})
    {
        page.chooseStaticPan(pan);
        EXPECT_EQ(h.saved().output.staticPan, pan);
        EXPECT_EQ(page.shownStaticPan(), pan);
        EXPECT_TRUE(page.staticPanText().contains(pan == StaticPan::mono    ? "all speakers"
                                                  : pan == StaticPan::front ? "front"
                                                                            : "left on"))
            << page.staticPanText();
        EXPECT_EQ(panel.note(), "Static Pan: " + AmbisonicChapter::panName(pan));
    }

    page.chooseOrder(OutputZone::main, 4);
    EXPECT_EQ(h.saved().output.main.order, 1) << "not offered";
}

// The boxes themselves, as a user turns them.
TEST(SettingsWindow, TheAmbisonicBoxesChoose)
{
    Home h;
    h.installLayouts();
    MainWindow window({}, h.index, h.place());
    speakerfix::FakeZonePorts ports;
    window.attachOutputs(ports.hooks());
    window.openSettings();
    auto& page = window.settingsPanel()->ambisonicPage();
    std::vector<juce::ComboBox*> boxes;
    for (auto* child : page.getChildren())
        if (auto* box = dynamic_cast<juce::ComboBox*>(child))
            boxes.push_back(box);
    ASSERT_EQ(boxes.size(), 5u) << "MAIN's, BOOTH's and PHONES' order, MAIN's and BOOTH's weight";
    boxes[0]->setSelectedId(2, juce::sendNotificationSync);
    EXPECT_EQ(h.saved().output.main.order, 2);
    boxes[1]->setSelectedId(1, juce::sendNotificationSync);
    EXPECT_EQ(h.saved().output.booth.order, 1);
    boxes[2]->setSelectedId(2, juce::sendNotificationSync);
    EXPECT_EQ(h.saved().output.phonesOrder, 2);
    boxes[3]->setSelectedId(1, juce::sendNotificationSync);
    EXPECT_EQ(h.saved().output.main.weight, DecoderWeight::basic);
    boxes[4]->setSelectedId(2, juce::sendNotificationSync);
    EXPECT_EQ(h.saved().output.booth.weight, DecoderWeight::maxRe);
    for (auto* child : page.getChildren())
        if (auto* button = dynamic_cast<juce::TextButton*>(child); button != nullptr && button->getButtonText() == "MONO")
            button->onClick();
    EXPECT_EQ(h.saved().output.staticPan, StaticPan::mono);
}

// PHONES: None and IEM's 23 curves; a curve is saved by IEM's name and reaches the engine.
TEST(SettingsWindow, ThePhonesCurveIsChosenSavedAndPlayed)
{
    Home h;
    MainWindow window({}, h.index, h.place());
    speakerfix::FakeZonePorts ports;
    window.attachOutputs(ports.hooks());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    const auto choices = panel.phonesEqChoices();
    ASSERT_EQ(choices.size(), 24);
    EXPECT_EQ(choices[0], "None");
    EXPECT_EQ(panel.shownPhonesEq(), juce::String());
    const auto& model = headphoneeq::models()[3];
    panel.choosePhonesEq(model.iemName);
    EXPECT_EQ(h.saved().output.phonesEq, model.iemName);
    EXPECT_EQ(panel.shownPhonesEq(), model.iemName);
    EXPECT_EQ(window.session().decks().phonesCurve(), model.iemName);
    panel.choosePhonesEq("no-such-headphone");
    EXPECT_EQ(h.saved().output.phonesEq, model.iemName) << "an unknown curve is refused";
    panel.choosePhonesEq({});
    EXPECT_EQ(h.saved().output.phonesEq, juce::String());
    EXPECT_EQ(window.session().decks().phonesCurve(), juce::String());
}

// At start (moved from PLAYBACK): 3D on and FULL | DECK are defaults, saved, shown on OUTPUT.
TEST(SettingsWindow, TheStartDefaultsAreOnTheOutputPage)
{
    Home h;
    MainWindow window({}, h.index, h.place());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    panel.showCategory(SettingsPanel::Category::output);
    EXPECT_TRUE(panel.previewOnShown());
    panel.setPreviewOnAtStart(false);
    panel.choosePreviewMode(PreviewMode::deck);
    EXPECT_FALSE(panel.previewOnShown());
    EXPECT_EQ(panel.shownPreviewMode(), PreviewMode::deck);
    EXPECT_FALSE(h.saved().previewOn);
    EXPECT_EQ(h.saved().previewMode, PreviewMode::deck);
}

// No JACK server: every zone says it has no client; the choice is saved for the next start.
TEST(SettingsWindow, WithoutJackTheZonesSayItAndTheChoiceIsKept)
{
    Home h;
    h.installLayouts();
    MainWindow window({}, h.index, h.place());
    speakerfix::FakeZonePorts ports;
    ports.refusal = "no JACK server";
    window.attachOutputs(ports.hooks());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    EXPECT_TRUE(panel.outputStatus().contains("MAIN has no JACK client: no JACK server")) << panel.outputStatus();
    EXPECT_EQ(window.transport().outputText(), "NO JACK");
    panel.zoneChapter(OutputZone::main).chooseSub(false);
    EXPECT_FALSE(h.saved().output.main.sub) << "saved for a machine where it plays";
}

// The saved output plays once the clients are there (the next start).
TEST(SettingsWindow, TheSavedOutputIsPlayedWhenTheClientsOpen)
{
    Home h;
    h.installLayouts();
    {
        SettingsStore store(h.settingsFile);
        ASSERT_TRUE(store.update([&](Settings& s) {
            s.output.main.layout = h.layouts.tunes.getChildFile("booth");
            s.output.booth.sub = false;
            s.output.phonesEq = headphoneeq::models()[0].iemName;
        }));
    }
    MainWindow window({}, h.index, h.place());
    speakerfix::FakeZonePorts ports;
    window.attachOutputs(ports.hooks());
    EXPECT_EQ(ports.open[OutputZone::main].size(), 7);
    EXPECT_EQ(ports.open[OutputZone::booth][0], "booth_top_1");
    EXPECT_EQ(window.session().decks().phonesCurve(), headphoneeq::models()[0].iemName);
    window.openSettings();
    EXPECT_EQ(window.settingsPanel()->zoneChapter(OutputZone::main).shownLayout(), 2);
}

// New... opens IEM's editor in a window; what it saves is listed at once and can be chosen for a zone.
TEST(SettingsWindow, ANewLayoutIsSavedListedAndCanBeChosen)
{
    Home h;
    h.installLayouts();
    MainWindow window({}, h.index, h.place());
    speakerfix::FakeZonePorts ports;
    window.attachOutputs(ports.hooks());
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
    ASSERT_GE(choiceIndex(panel, "Club (5 outputs, A3 Tunes)"), 0) << panel.layoutChoices().joinIntoString(" | ");

    auto& main = panel.zoneChapter(OutputZone::main);
    const auto index = zoneChoice(main, "Club (5 outputs, A3 Tunes)");
    ASSERT_GE(index, 0) << main.layoutChoices().joinIntoString(" | ");
    main.chooseLayout(index);
    EXPECT_EQ(window.output().playing(OutputZone::main).name, "Club");
    EXPECT_EQ(h.saved().output.main.layout, h.layouts.tunes.getChildFile("Club"));

    panel.pressNewLayout();
    EXPECT_EQ(&panel.layoutEditor()->editor(), &editor) << "one editor at a time: the open one comes to the front";
    panel.layoutEditor()->closeButtonPressed();
    ASSERT_TRUE(uitest::pumpUntil([&] { return panel.layoutEditor() == nullptr; }));
}

// Edit... on A3 Core's layout starts from it and saves a copy among Tunes' own; Core's folders are never
// written.
TEST(SettingsWindow, EditingACoreLayoutSavesACopyAndNeverWritesTheCores)
{
    Home h;
    h.installLayouts();
    const auto coreBefore = speakerfix::filesIn(h.layouts.coreInstalled);
    MainWindow window({}, h.index, h.place());
    speakerfix::FakeZonePorts ports;
    window.attachOutputs(ports.hooks());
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

// Delete... always asks, naming the folder; only Tunes' own, never A3 Core's, never one a zone plays.
TEST(SettingsWindow, DeletingAsksNamesTheFolderAndTakesOnlyTunesOwn)
{
    Home h;
    h.installLayouts();
    const auto booth = h.layouts.tunes.getChildFile("booth");
    MainWindow window({}, h.index, h.place());
    speakerfix::FakeZonePorts ports;
    window.attachOutputs(ports.hooks());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    Asked asked;
    asked.attach(panel);

    panel.chooseLayout(0);
    panel.pressDeleteLayout();
    EXPECT_TRUE(asked.questions.isEmpty()) << "A3 Core's layout is never offered";
    EXPECT_TRUE(h.layouts.coreInstalled.getChildFile("main.decoder.json").existsAsFile());
    EXPECT_TRUE(panel.note().contains("never touched")) << panel.note();

    auto& boothChapter = panel.zoneChapter(OutputZone::booth);
    boothChapter.chooseLayout(zoneChoice(boothChapter, "Booth 6.1 (7 outputs, A3 Tunes)"));
    ASSERT_EQ(window.output().playing(OutputZone::booth).directory, booth);
    panel.chooseLayout(1);
    panel.pressDeleteLayout();
    EXPECT_TRUE(asked.questions.isEmpty()) << "a layout a zone plays is not deleted";
    EXPECT_TRUE(panel.note().contains("plays now")) << panel.note();
    boothChapter.chooseLayout(0);

    panel.chooseLayout(1);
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
    EXPECT_TRUE(h.layouts.coreInstalled.getChildFile("main.decoder.json").existsAsFile());
}

// Saving over a layout a zone plays: that zone plays the new files at once, on new ports.
TEST(SettingsWindow, ReplacingTheLayoutThatPlaysPlaysTheNewOne)
{
    Home h;
    h.installLayouts();
    MainWindow window({}, h.index, h.place());
    speakerfix::FakeZonePorts ports;
    window.attachOutputs(ports.hooks());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    auto& main = panel.zoneChapter(OutputZone::main);
    main.chooseLayout(zoneChoice(main, "Booth 6.1 (7 outputs, A3 Tunes)"));
    ASSERT_EQ(ports.open[OutputZone::main].size(), 7);
    panel.chooseLayout(1);
    panel.pressEditLayout();
    ASSERT_NE(panel.layoutEditor(), nullptr);
    auto& editor = panel.layoutEditor()->editor();
    EXPECT_TRUE(editor.target().sourceIsOwn);
    editor.setLoudspeakers(speakerfix::loudspeakersOf("default-4.1"));
    ASSERT_TRUE(editor.pressSave()) << editor.message();
    EXPECT_EQ(window.output().playing(OutputZone::main).outputs, 5) << "the new files play";
    EXPECT_EQ(ports.open[OutputZone::main].size(), 5);
    EXPECT_EQ(panel.layoutChoices()[1], "Booth 6.1 (5 outputs, A3 Tunes)") << "variant.json keeps the folder's name";
}

TEST(SettingsWindow, TheLayoutKeysKeepTheRowsAtAnyWindowSize)
{
    Home h;
    h.installLayouts();
    MainWindow window({}, h.index, h.place());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    panel.showPage(SettingsPanel::Page::layouts);
    // The width it was designed for (the opening window may be narrower on a small screen).
    const auto openingWidth = SettingsPanel::designedWidth();
    auto* scroller = panel.findParentComponentOfClass<juce::Viewport>();
    ASSERT_NE(scroller, nullptr);
    std::vector<juce::TextButton*> keys;
    for (auto* child : panel.getChildren())
        if (auto* button = dynamic_cast<juce::TextButton*>(child);
            button != nullptr && juce::StringArray({"New...", "Edit...", "Delete..."}).contains(button->getButtonText()))
            keys.push_back(button);
    ASSERT_EQ(keys.size(), 3u);
    for (const auto size : {juce::Point<int>(648, 594), juce::Point<int>(1280, 800), juce::Point<int>(1920, 1080),
                            juce::Point<int>(480, 700)})
    {
        scroller->setSize(size.x, size.y);
        panel.showPage(SettingsPanel::Page::layouts);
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
            const auto font = juce::LookAndFeel::getDefaultLookAndFeel().getTextButtonFont(*key, key->getHeight());
            EXPECT_LE(juce::GlyphArrangement::getStringWidthInt(font, key->getButtonText()), key->getWidth())
                << key->getButtonText() << " fits at " << size.x << "x" << size.y;
        }
        EXPECT_EQ(keys[0]->getY(), keys[2]->getY()) << "one line";
        EXPECT_LE(panel.getWidth(), size.x) << "no sideways scrolling";
        for (auto zone : {OutputZone::main, OutputZone::booth})
        {
            panel.showPage(zone == OutputZone::main ? SettingsPanel::Page::main : SettingsPanel::Page::booth);
            auto& chapter = panel.zoneChapter(zone);
            EXPECT_TRUE(chapter.isVisible());
            EXPECT_LE(chapter.getRight(), openingWidth) << size.x << "x" << size.y;
            EXPECT_EQ(chapter.getHeight() % ZoneChapter::rows, 0) << "whole rows";
        }
    }
}

namespace
{
void writeOutputPicture(SettingsPanel& panel, const juce::File& out)
{
    panel.showCategory(SettingsPanel::Category::output);
    panel.setSize(panel.getWidth(), panel.naturalHeight());
    const auto image = panel.createComponentSnapshot(panel.outputArea(), true, 1.0f);
    out.deleteFile();
    juce::FileOutputStream stream(out);
    ASSERT_TRUE(stream.openedOk());
    EXPECT_TRUE(juce::PNGImageFormat().writeImageToStream(image, stream));
}
} // namespace

// Not a check: with A3TUNES_TEST_PICTURES naming a folder, the OUTPUT pages as a user meets them, the window full
// screen on 1366x768 and 1920x1080: the defaults; BOOTH on a layout of its own without sub, a crossover of its own and
// a curve; and a machine without JACK.
TEST(SettingsWindow, OutputPicturesWhenAsked)
{
    const auto folder = juce::File(juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_PICTURES", {}));
    if (folder == juce::File())
        GTEST_SKIP() << "A3TUNES_TEST_PICTURES is not set";
    const auto shoot = [&folder](const char* word, const std::function<void(SettingsPanel&)>& set, juce::String refusal) {
        Home h;
        h.installLayouts();
        MainWindow window({}, h.index, h.place());
        speakerfix::FakeZonePorts ports;
        ports.refusal = refusal;
        window.attachOutputs(ports.hooks());
        window.openSettings();
        auto& panel = *window.settingsPanel();
        set(panel);
        writeOutputPicture(panel, folder.getChildFile(juce::String("output-") + word + "-full.png"));
        auto* content = panel.pageTree().getParentComponent();
        ASSERT_NE(content, nullptr);
        for (const auto size : {juce::Point<int>{1366, 768}, juce::Point<int>{1920, 1080}})
        {
            content->setSize(size.x, size.y);
            for (const auto page : {SettingsPanel::Page::processing, SettingsPanel::Page::ambisonic, SettingsPanel::Page::layouts, SettingsPanel::Page::main,
                                    SettingsPanel::Page::booth, SettingsPanel::Page::phones})
            {
                panel.showPage(page);
                uitest::pumpFor(30);
                writePicture(*content, folder.getChildFile(juce::String("output-") + word + "-"
                                                           + SettingsPanel::pages()[(size_t)page].word + "-"
                                                           + juce::String(size.x) + "x" + juce::String(size.y) + ".png"));
            }
        }
    };
    shoot("defaults", [](SettingsPanel&) {}, {});
    shoot("chosen", [](SettingsPanel& panel) {
        auto& booth = panel.zoneChapter(OutputZone::booth);
        booth.chooseLayout(2);
        booth.chooseSub(false);
        panel.zoneChapter(OutputZone::main).chooseCrossover(90.0f);
        panel.chooseWeight(OutputZone::booth, DecoderWeight::maxRe);
        panel.chooseOrder(OutputZone::booth, 2);
        panel.chooseOrder(OutputZone::phones, 1);
        panel.choosePhonesEq(headphoneeq::models()[5].iemName);
    }, {});
    shoot("no-jack", [](SettingsPanel&) {}, "Cannot connect to server socket");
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

// Pictures of the block row: in effect, applying, and a device that keeps another block.
TEST(SettingsWindow, BlockPicturesWhenAsked)
{
    const auto folder = juce::File(juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_PICTURES", {}));
    if (folder == juce::File())
        GTEST_SKIP() << "A3TUNES_TEST_PICTURES is not set";
    Home h;
    MainWindow window({}, h.index, h.place());
    speakerfix::FakeZonePorts ports;
    window.attachOutputs(ports.hooks());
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

// ---- Pages: a tree on the left, one page on the right (VLC's way, 2026-12-20) --------------------

namespace
{
using Category = SettingsPanel::Category;
using Page = SettingsPanel::Page;
constexpr Category categories[] = {Category::library, Category::play, Category::output, Category::separation};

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

// A finger on a node of the tree, as it reaches JUCE 9.0.3 under X: once as the touch, once more as the
// pointer X emulates for it (feedback: every touch arrives twice), each a press and a release.
void tap(juce::TreeView& tree, juce::TreeViewItem& item)
{
    uitest::pumpFor(20); // the tree makes its rows' components on the message loop
    auto* rows = tree.getViewport()->getViewedComponent();
    ASSERT_NE(rows, nullptr);
    // A header's position holds its pages too: its own row is the first item height of it.
    const auto position = item.getItemPosition(false);
    const juce::Point<float> at((float)position.getCentreX(), (float)(position.getY() + item.getItemHeight() / 2));
    auto mouse = juce::Desktop::getInstance().getMainMouseSource();
    for (int twice = 0; twice < 2; ++twice)
    {
        const auto now = juce::Time::getCurrentTime();
        const juce::MouseEvent press(mouse, at, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),
                                     juce::MouseInputSource::defaultPressure, 0.0f, 0.0f, 0.0f, 0.0f, rows, rows, now, at, now, 1,
                                     false);
        rows->mouseDown(press);
        rows->mouseUp(press.withNewPosition(at));
    }
}

juce::String nameOf(juce::TreeViewItem& item)
{
    return item.getUniqueName();
}
} // namespace

// The pages are a tree on the left, grouped under LIBRARY, PLAY, OUTPUT and SEPARATION, a node per section of the
// former single page so nothing is lost; the page chosen is shown alone on the right, and is as tall as itself.
TEST(SettingsWindow, TheSettingsAreATreeOfPagesLeftAndOnePageRight)
{
    Home h;
    h.installLayouts();
    MainWindow window({}, h.index, h.place());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    auto& tree = panel.pageTree();
    EXPECT_EQ(panel.shownPage(), Page::folders) << "it opens on LIBRARY's first page";
    EXPECT_EQ(panel.shownCategory(), Category::library);
    EXPECT_FALSE(tree.isRootItemVisible());

    auto* root = tree.getRootItem();
    ASSERT_NE(root, nullptr);
    ASSERT_EQ(root->getNumSubItems(), 4);
    const struct
    {
        Category category;
        const char* heading;
        std::vector<Page> pages;
    } groups[] = {{Category::library, "LIBRARY", {Page::folders, Page::discogs}},
                  {Category::play, "PLAY", {Page::decks}},
                  {Category::output, "OUTPUT", {Page::processing, Page::ambisonic, Page::layouts, Page::main, Page::booth, Page::phones}},
                  {Category::separation, "SEPARATION", {Page::server, Page::serverToken, Page::models, Page::oldPath}}};
    int group = 0;
    for (const auto& g : groups)
    {
        auto& header = panel.categoryItem(g.category);
        EXPECT_EQ(root->getSubItem(group++), &header);
        EXPECT_EQ(panel.categoryName(g.category), g.heading);
        EXPECT_FALSE(header.canBeSelected()) << "a header names its group; its pages are chosen";
        EXPECT_TRUE(header.isOpen()) << "every page in sight";
        ASSERT_EQ(header.getNumSubItems(), (int)g.pages.size()) << g.heading;
        for (size_t p = 0; p < g.pages.size(); ++p)
        {
            EXPECT_EQ(header.getSubItem((int)p), &panel.pageItem(g.pages[p])) << g.heading << " " << p;
            EXPECT_TRUE(panel.pageItem(g.pages[p]).canBeSelected());
        }
    }
    EXPECT_EQ(SettingsPanel::pages().size(), (size_t)SettingsPanel::pageCount);
    for (size_t i = 0; i < SettingsPanel::pages().size(); ++i)
        EXPECT_EQ(SettingsPanel::pages()[i].page, (Page)i) << "the table in the pages' order";

    const struct
    {
        Page page;
        const char* shown;
        const char* notShown;
    } expected[] = {{Page::folders, "Add folder...", "Test token"},
                    {Page::discogs, "Test token", "Add folder..."},
                    {Page::decks, "Load Lock", "At start"},
                    {Page::processing, "At start", "Decoder weight"},
                    {Page::ambisonic, "Decoder weight", "Headphone curve"},
                    {Page::layouts, "Edit...", "Decoder weight"},
                    {Page::main, "Crossover", "Edit..."},
                    {Page::booth, "Crossover", "Decoder weight"},
                    {Page::phones, "Headphone curve", "Edit..."},
                    {Page::server, "Server address", "Check connection"},
                    {Page::serverToken, "Check connection", "Server address"},
                    {Page::models, "Cost estimate", "Server address"},
                    {Page::oldPath, "Token secret", "Cost estimate"}};
    std::map<Page, int> heights;
    for (const auto& e : expected)
    {
        tap(tree, panel.pageItem(e.page));
        uitest::pumpFor(20);
        EXPECT_EQ(panel.shownPage(), e.page) << nameOf(panel.pageItem(e.page));
        for (const auto& info : SettingsPanel::pages())
            EXPECT_EQ(panel.pageItem(info.page).isSelected(), info.page == e.page) << "the shown one is lit: " << info.word;
        const auto text = shownText(panel);
        EXPECT_TRUE(text.contains(e.shown)) << e.shown << " on " << nameOf(panel.pageItem(e.page));
        EXPECT_FALSE(text.contains(e.notShown)) << e.notShown << " on " << nameOf(panel.pageItem(e.page));
        EXPECT_EQ(panel.zoneChapter(OutputZone::main).isVisible(), e.page == Page::main);
        EXPECT_EQ(panel.zoneChapter(OutputZone::booth).isVisible(), e.page == Page::booth);
        heights[e.page] = panel.naturalHeight();
        std::vector<juce::Component*> shown;
        for (auto* child : panel.getChildren())
            if (child->isVisible() && !child->getBounds().isEmpty())
                shown.push_back(child);
        for (auto* a : shown)
            for (auto* b : shown)
                if (a != b)
                    EXPECT_FALSE(a->getBounds().intersects(b->getBounds())) << a->getName() << "/" << b->getName();
    }
    EXPECT_LT(heights[Page::discogs], heights[Page::server]) << "a page is as tall as itself";
    EXPECT_FALSE(allText(panel).contains("PLAYBACK")) << "no PLAYBACK page any more";
    for (const auto page : {Page::processing, Page::ambisonic, Page::layouts, Page::main, Page::booth, Page::phones})
    {
        panel.showPage(page);
        EXPECT_TRUE(shownText(panel).contains("Playing:")) << "what plays is said under every OUTPUT page";
    }
}

// A header taken by a finger (twice, as X delivers it) shows its group's first page and leaves the group open.
TEST(SettingsWindow, AHeaderShowsItsFirstPageAndStaysOpen)
{
    Home h;
    MainWindow window({}, h.index, h.place());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    for (const auto category : {Category::separation, Category::output, Category::play, Category::library})
    {
        tap(panel.pageTree(), panel.categoryItem(category));
        uitest::pumpFor(20);
        EXPECT_EQ(panel.shownCategory(), category);
        EXPECT_EQ(panel.shownPage(), SettingsPanel::firstPageOf(category));
        for (const auto c : categories)
            EXPECT_TRUE(panel.categoryItem(c).isOpen()) << "a double-delivered tap does not close a group";
    }
    panel.showCategory(Category::output);
    EXPECT_EQ(panel.shownPage(), Page::processing);
    EXPECT_TRUE(panel.pageItem(Page::processing).isSelected());
}

// The arrow keys walk the pages and step over the headers.
TEST(SettingsWindow, TheArrowKeysWalkThePages)
{
    Home h;
    MainWindow window({}, h.index, h.place());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    panel.showPage(Page::discogs);
    EXPECT_TRUE(panel.pageTree().keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    EXPECT_EQ(panel.shownPage(), Page::decks) << "over the PLAY header";
    EXPECT_TRUE(panel.pageTree().keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    EXPECT_EQ(panel.shownPage(), Page::processing) << "over the OUTPUT header";
    EXPECT_TRUE(panel.pageTree().keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    EXPECT_TRUE(panel.pageTree().keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    EXPECT_EQ(panel.shownPage(), Page::discogs);
}

// The tree is the left fifth of the window and the page the rest, at the opening size and full screen on either
// screen; a node is a fingertip's row, never lower than the page's keys.
TEST(SettingsWindow, TheTreeIsTheLeftFifthAndItsRowsAreFingertipHigh)
{
    Home h;
    MainWindow window({}, h.index, h.place());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    auto& tree = panel.pageTree();
    auto* content = tree.getParentComponent();
    ASSERT_NE(content, nullptr);
    auto* scroller = panel.findParentComponentOfClass<juce::Viewport>();
    ASSERT_NE(scroller, nullptr);
    EXPECT_EQ(scroller->getParentComponent(), content);
    for (const auto size : {juce::Point<int>(content->getWidth(), content->getHeight()), juce::Point<int>(1366, 768),
                            juce::Point<int>(1920, 1080)})
    {
        content->setSize(size.x, size.y);
        EXPECT_NEAR(tree.getWidth(), size.x / 5, 2) << size.x << "x" << size.y;
        EXPECT_EQ(tree.getX(), 0);
        EXPECT_EQ(tree.getHeight(), size.y);
        EXPECT_GE(scroller->getX(), tree.getRight()) << "the page never under the tree";
        EXPECT_EQ(scroller->getRight(), size.x);
    }
    content->setSize(content->getWidth(), content->getHeight());
    int keyHeight = 0;
    for (auto* child : panel.getChildren())
        if (dynamic_cast<juce::TextButton*>(child) != nullptr && child->isVisible())
            keyHeight = std::max(keyHeight, child->getHeight());
    ASSERT_GT(keyHeight, 0);
    for (const auto& info : SettingsPanel::pages())
    {
        const auto row = panel.pageItem(info.page).getItemPosition(false);
        EXPECT_GT(row.getHeight(), keyHeight) << info.word;
        const auto font = juce::Font(juce::FontOptions());
        EXPECT_LE(juce::GlyphArrangement::getStringWidthInt(font, info.name), tree.getWidth() - row.getX())
            << info.name << " fits the column at the opening size";
    }
    // Painted (a page test must paint): every node's row carries its text, the shown one its lit ground.
    uitest::pumpFor(30);
    const auto image = tree.createComponentSnapshot(tree.getLocalBounds(), true, 1.0f);
    for (const auto& info : SettingsPanel::pages())
    {
        const auto row = panel.pageItem(info.page).getItemPosition(true).getIntersection(tree.getLocalBounds());
        ASSERT_FALSE(row.isEmpty()) << info.word << " in sight at the opening size";
        EXPECT_GT(uitest::pixelsUnlike(image, row, palette::well), 0) << info.word << " painted";
    }
    const auto lit = panel.pageItem(panel.shownPage()).getItemPosition(true);
    EXPECT_EQ(image.getPixelAt(tree.getWidth() - 2, lit.getCentreY()), palette::rowSelected) << "lit across the column";
}

// Every control of the panel is on one page and only one, so nothing is out of reach.
TEST(SettingsWindow, EveryControlIsOnExactlyOnePage)
{
    Home h;
    h.installLayouts();
    MainWindow window({}, h.index, h.place());
    speakerfix::FakeZonePorts ports;
    window.attachOutputs(ports.hooks());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    ASSERT_TRUE(panel.noticeShown()) << "a first opening: the notice's key is there too";
    std::map<juce::Component*, int> seen;
    for (const auto& info : SettingsPanel::pages())
    {
        panel.showPage(info.page);
        for (auto* child : panel.getChildren())
            if (isControl(child) && child->isVisible() && !child->getBounds().isEmpty())
                ++seen[child];
    }
    int controls = 0;
    for (auto* child : panel.getChildren())
    {
        if (!isControl(child))
            continue;
        ++controls;
        EXPECT_EQ(seen[child], 1) << allText(*child);
    }
    EXPECT_GT(controls, 30);
}

// The page last shown is the one the window opens on again: after closing it, and at the next start (settings.json
// keeps the page's word, which names no secret).
TEST(SettingsWindow, TheLastPageIsShownAgainAlsoAfterARestart)
{
    Home h;
    {
        MainWindow window({}, h.index, h.place());
        window.openSettings();
        tap(window.settingsPanel()->pageTree(), window.settingsPanel()->pageItem(Page::booth));
        uitest::pumpFor(20);
        auto* settings = dynamic_cast<SettingsWindow*>(window.settingsPanel()->getTopLevelComponent());
        ASSERT_NE(settings, nullptr);
        settings->closeButtonPressed();
        window.openSettings();
        EXPECT_EQ(window.settingsPanel()->shownPage(), Page::booth);
        EXPECT_EQ(window.settingsPanel()->shownCategory(), Category::output);
        window.settingsPanel()->showPage(Page::serverToken);
    }
    EXPECT_EQ(h.saved().settingsPage, "separation.access");
    EXPECT_FALSE(h.settingsFile.loadFileAsString().containsIgnoreCase("token"));
    MainWindow again({}, h.index, h.place());
    again.openSettings();
    EXPECT_EQ(again.settingsPanel()->shownPage(), Page::serverToken);
    EXPECT_TRUE(again.settingsPanel()->pageItem(Page::serverToken).isSelected());
}

// A page word this version does not know (a hand edit, a newer Tunes') opens the first page.
TEST(SettingsWindow, AnUnknownPageOpensTheFirst)
{
    Home h;
    {
        SettingsStore store(h.settingsFile);
        ASSERT_TRUE(store.update([](Settings& s) { s.settingsPage = "output.nowhere"; })) << store.problem();
    }
    MainWindow window({}, h.index, h.place());
    window.openSettings();
    EXPECT_EQ(window.settingsPanel()->shownPage(), Page::folders);
}

// Not a check: with A3TUNES_TEST_PICTURES naming a folder, every page in the whole window (tree and page) as a
// full-screen window on 1920x1080 and on 1366x768, and at the opening size: settings-page-<word>-<w>x<h>.png.
TEST(SettingsWindow, PagePicturesWhenAsked)
{
    const auto folder = juce::File(juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_PICTURES", {}));
    if (folder == juce::File())
        GTEST_SKIP() << "A3TUNES_TEST_PICTURES is not set";
    Home h;
    h.installLayouts();
    MainWindow window({}, h.index, h.place());
    speakerfix::FakeZonePorts ports;
    window.attachOutputs(ports.hooks());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    panel.addRoot(h.music);
    auto* content = panel.pageTree().getParentComponent();
    ASSERT_NE(content, nullptr);
    const auto opening = juce::Point<int>(content->getWidth(), content->getHeight());
    for (const auto size : {juce::Point<int>{1920, 1080}, juce::Point<int>{1366, 768}, opening})
    {
        content->setSize(size.x, size.y);
        for (const auto& info : SettingsPanel::pages())
        {
            panel.showPage(info.page);
            uitest::pumpFor(30); // the tree makes its rows' components on the message loop
            writePicture(*content, folder.getChildFile(juce::String("settings-page-") + info.word + "-" + juce::String(size.x)
                                                       + "x" + juce::String(size.y) + ".png"));
        }
    }
}

// Each of MAIN, BOOTH and PHONES has an On switch: off closes its JACK client and is saved, on opens it again.
TEST(SettingsWindow, EachOutputHasAnOnSwitch)
{
    Home h;
    h.installLayouts();
    MainWindow window({}, h.index, h.place());
    speakerfix::FakeZonePorts ports;
    window.attachOutputs(ports.hooks());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    auto& booth = panel.zoneChapter(OutputZone::booth);
    EXPECT_TRUE(booth.onShown());

    booth.chooseOn(false);
    EXPECT_FALSE(h.saved().output.booth.on);
    EXPECT_EQ(ports.open.count(OutputZone::booth), 0u);
    EXPECT_FALSE(booth.onShown());
    EXPECT_EQ(ports.open.count(OutputZone::main), 1u) << "MAIN plays on";
    booth.chooseOn(true);
    EXPECT_TRUE(h.saved().output.booth.on);
    EXPECT_EQ(ports.open.count(OutputZone::booth), 1u);

    panel.choosePhonesOn(false);
    EXPECT_FALSE(h.saved().output.phonesOn);
    EXPECT_EQ(ports.open.count(OutputZone::phones), 0u);
    EXPECT_FALSE(panel.phonesOnShown());
    panel.choosePhonesOn(true);
    EXPECT_EQ(ports.open.count(OutputZone::phones), 1u);
    EXPECT_TRUE(panel.phonesOnShown());
}

// ---- Discogs ------------------------------------------------------------------------------------

namespace
{
const juce::String discogsValue = "dgSettingsWindowDiscogsValue5e3a";

// Discogs as the Test key meets it: one answer for every request, noting each one and its thread.
struct DiscogsAnswers
{
    HttpResponse answer;
    std::atomic<int> calls{0};
    std::atomic<bool> askedOnMessageThread{false};
    std::atomic<bool> tokenSent{false};
};

class DiscogsWeb : public HttpTransport
{
public:
    explicit DiscogsWeb(std::shared_ptr<DiscogsAnswers> state) : state(std::move(state)) {}
    HttpResponse send(const HttpRequest& request) override
    {
        state->askedOnMessageThread = juce::MessageManager::existsAndIsCurrentThread();
        for (const auto& [name, value] : request.headers)
            if (name == "Authorization" && value == "Discogs token=" + discogsValue.toStdString())
                state->tokenSent = true;
        ++state->calls;
        return state->answer;
    }

private:
    std::shared_ptr<DiscogsAnswers> state;
};

std::shared_ptr<DiscogsAnswers> discogsAnswering(int status)
{
    auto state = std::make_shared<DiscogsAnswers>();
    state->answer.status = status;
    state->answer.body = status == 200 ? R"({"username":"someone"})" : R"({"message":"Invalid consumer token."})";
    return state;
}

SettingsPlace discogsPlace(const Home& h, const std::shared_ptr<DiscogsAnswers>& state)
{
    auto place = h.place();
    place.token.makeDiscogsWeb = [state] { return std::make_unique<DiscogsWeb>(state); };
    return place;
}
} // namespace

// LIBRARY holds a Discogs page: the token is saved where `a3tunes enrich` reads it, owner only, and
// it is never shown, neither in a text nor in the field after the save; Remove takes the file away.
TEST(SettingsWindow, TheDiscogsTokenIsSavedWhereTheCliReadsItAndNeverShown)
{
    Home h;
    juce::StringArray statusLog;
    MainWindow window({}, h.index, h.place());
    window.onStatus = [&statusLog](const juce::String& text) { statusLog.add(text); };
    window.openSettings();
    auto& panel = *window.settingsPanel();
    panel.showPage(SettingsPanel::Page::discogs);
    EXPECT_TRUE(shownText(panel).contains("DISCOGS")) << "LIBRARY's second page";
    EXPECT_EQ(panel.discogsStatus(), "No token");
    EXPECT_TRUE(panel.discogsFieldHides()) << "masked as it is pasted";

    panel.enterDiscogsToken(discogsValue);
    panel.showDiscogsToken(true);
    EXPECT_FALSE(panel.discogsFieldHides()) << "Show reveals what was pasted";
    panel.showDiscogsToken(false);
    EXPECT_TRUE(panel.discogsFieldHides());

    panel.pressSaveDiscogsToken();
    const auto file = discogs::tokenFile(h.home);
    ASSERT_TRUE(file.existsAsFile()) << panel.note();
    EXPECT_EQ(modeOf(file), 0600);
    EXPECT_EQ(modeOf(file.getParentDirectory()), 0700);
    juce::String problem;
    const auto stored = discogs::readToken({}, h.home, problem);
    ASSERT_TRUE(stored.has_value()) << problem;
    EXPECT_TRUE(juce::String(*stored) == discogsValue) << "the CLI reads what the window saved";
    EXPECT_TRUE(panel.discogsFieldText().isEmpty()) << "the field is cleared by the save";
    EXPECT_EQ(panel.discogsStatus(), "Token saved");

    const auto everything = allText(panel) + statusLog.joinIntoString("\n") + window.status()
                            + h.settingsFile.loadFileAsString();
    EXPECT_FALSE(everything.contains(discogsValue)) << "the token is shown or stored outside discogs.token";

    panel.pressRemoveDiscogsToken();
    EXPECT_FALSE(file.exists());
    EXPECT_EQ(panel.discogsStatus(), "No token");
}

TEST(SettingsWindow, AnUnusableDiscogsTokenIsRefusedAndNotKept)
{
    Home h;
    MainWindow window({}, h.index, h.place());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    panel.enterDiscogsToken("two words");
    panel.pressSaveDiscogsToken();
    EXPECT_FALSE(discogs::tokenFile(h.home).exists());
    EXPECT_TRUE(panel.discogsFieldText().isEmpty()) << "the value never stays in the window";
    EXPECT_FALSE(allText(panel).contains("two words"));
    EXPECT_EQ(panel.discogsStatus(), "No token");
}

// Test asks Discogs once, off the message thread, with the saved token; the answer is one status line.
TEST(SettingsWindow, TestAsksDiscogsOnceOffTheMessageThread)
{
    Home h;
    auto state = discogsAnswering(200);
    MainWindow window({}, h.index, discogsPlace(h, state));
    window.openSettings();
    auto& panel = *window.settingsPanel();
    panel.enterDiscogsToken(discogsValue);
    panel.pressSaveDiscogsToken();
    panel.pressTestDiscogsToken();
    ASSERT_TRUE(uitest::pumpUntil([&] { return !panel.testingDiscogs(); }));
    EXPECT_EQ(state->calls.load(), 1);
    EXPECT_FALSE(state->askedOnMessageThread);
    EXPECT_TRUE(state->tokenSent) << "the saved token, as a header";
    EXPECT_EQ(panel.discogsStatus(), "Token works");
}

TEST(SettingsWindow, ARefusedDiscogsTokenIsSaidWithTheReasonAndNeverEchoed)
{
    Home h;
    auto state = discogsAnswering(401);
    MainWindow window({}, h.index, discogsPlace(h, state));
    window.openSettings();
    auto& panel = *window.settingsPanel();
    panel.enterDiscogsToken(discogsValue);
    panel.pressSaveDiscogsToken();
    panel.pressTestDiscogsToken();
    ASSERT_TRUE(uitest::pumpUntil([&] { return !panel.testingDiscogs(); }));
    EXPECT_TRUE(panel.discogsStatus().startsWith("Token invalid or refused: ")) << panel.discogsStatus();
    EXPECT_TRUE(panel.discogsStatus().contains("401")) << panel.discogsStatus();
    EXPECT_FALSE(allText(panel).contains(discogsValue));
}

TEST(SettingsWindow, TestWithoutATokenAsksNothing)
{
    Home h;
    auto state = discogsAnswering(200);
    MainWindow window({}, h.index, discogsPlace(h, state));
    window.openSettings();
    auto& panel = *window.settingsPanel();
    panel.pressTestDiscogsToken();
    uitest::pumpFor(50);
    EXPECT_FALSE(panel.testingDiscogs());
    EXPECT_EQ(state->calls.load(), 0);
    EXPECT_EQ(panel.discogsStatus(), "No token");
}

TEST(SettingsWindow, ClosingTheWindowWhileATokenTestRunsIsSafe)
{
    Home h;
    auto state = discogsAnswering(200);
    {
        MainWindow window({}, h.index, discogsPlace(h, state));
        window.openSettings();
        auto& panel = *window.settingsPanel();
        panel.enterDiscogsToken(discogsValue);
        panel.pressSaveDiscogsToken();
        panel.pressTestDiscogsToken();
    }
    ASSERT_TRUE(uitest::pumpUntil([&] { return state->calls.load() == 1; }));
    uitest::pumpFor(50); // the answer arrives for a panel that is gone
}

// Hover tips: a toggle on the OUTPUT > Processing page, saved at once and live in the one TooltipWindow.
TEST(SettingsWindow, TheTooltipsSwitchOffAndOnLive)
{
    Home h;
    MainWindow window({}, h.index, h.place());
    ASSERT_NE(window.tooltipWindow(), nullptr) << "on by default";
    window.openSettings();
    auto& panel = *window.settingsPanel();
    panel.showCategory(SettingsPanel::Category::output);
    EXPECT_TRUE(panel.tooltipsShown());
    panel.setShowTooltips(false);
    EXPECT_FALSE(panel.tooltipsShown());
    EXPECT_FALSE(h.saved().showTooltips);
    EXPECT_EQ(window.tooltipWindow(), nullptr) << "no tip can appear, also in the Settings window";
    panel.setShowTooltips(true);
    EXPECT_TRUE(h.saved().showTooltips);
    EXPECT_NE(window.tooltipWindow(), nullptr);
}

TEST(SettingsWindow, TheTooltipsSettingAppliesAtStart)
{
    Home h;
    Settings settings;
    settings.showTooltips = false;
    juce::String problem;
    ASSERT_TRUE(saveSettings(h.settingsFile, settings, problem)) << problem;
    MainWindow window({}, h.index, h.place());
    EXPECT_EQ(window.tooltipWindow(), nullptr);
    window.openSettings();
    EXPECT_FALSE(window.settingsPanel()->tooltipsShown());
}

// PLAY's page Decks: Load Lock, which time is large, the end warning's two times. Each saved at once.
TEST(SettingsWindow, DecksPagePaintsAndSaves)
{
    Home h;
    MainWindow window({}, h.index, h.place());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    panel.showPage(Page::decks);
    auto& decks = panel.decksPage();
    ASSERT_TRUE(decks.isVisible());
    EXPECT_TRUE(decks.loadLockShown());
    EXPECT_EQ(decks.timeModeShown(), decktime::Mode::remain);
    EXPECT_EQ(decks.warningField().getText(), "30");
    EXPECT_EQ(decks.blinkField().getText(), "10");
    EXPECT_TRUE(decks.bendKey(1).getToggleState()) << "4 %";
    EXPECT_TRUE(decks.jumpKey(4).getToggleState()) << "16 beats";

    const auto image = decks.createComponentSnapshot(decks.getLocalBounds(), false, 1.0f);
    std::vector<juce::Component*> parts;
    for (auto* child : decks.getChildren())
    {
        ASSERT_FALSE(child->getBounds().isEmpty()) << child->getName();
        EXPECT_TRUE(decks.getLocalBounds().contains(child->getBounds())) << child->getName();
        EXPECT_GT(uitest::distinctColours(image, child->getBounds()), 1) << child->getName() << " painted";
        for (auto* other : parts)
            EXPECT_FALSE(other->getBounds().intersects(child->getBounds())) << other->getName() << "/" << child->getName();
        parts.push_back(child);
        if (const auto* label = dynamic_cast<juce::Label*>(child))
            EXPECT_LE(juce::GlyphArrangement::getStringWidth(label->getFont(), label->getText()), (float)label->getWidth())
                << label->getText();
    }

    decks.enterSeconds(decks.warningField(), "45");
    decks.enterSeconds(decks.blinkField(), "0");
    decks.elapsedKey().onClick();
    decks.onLoadLock(false);
    EXPECT_EQ(h.saved().endLimits, (decktime::Limits{45, 0}));
    EXPECT_EQ(h.saved().timeMode, decktime::Mode::elapsed);
    EXPECT_FALSE(h.saved().loadLock);
    EXPECT_FALSE(decks.loadLockShown());
    EXPECT_TRUE(decks.elapsedKey().getToggleState());
    ASSERT_TRUE(decks.bendKey(2).onClick != nullptr);
    decks.bendKey(2).onClick();
    EXPECT_EQ(h.saved().bendPercent, 8);
    EXPECT_TRUE(decks.bendKey(2).getToggleState());
    EXPECT_FALSE(decks.bendKey(1).getToggleState()) << "one size at a time";
    ASSERT_TRUE(decks.jumpKey(2).onClick != nullptr);
    decks.jumpKey(2).onClick();
    EXPECT_EQ(h.saved().jumpBeats, 4);
    EXPECT_TRUE(decks.jumpKey(2).getToggleState());
    EXPECT_FALSE(decks.jumpKey(4).getToggleState());
    EXPECT_TRUE(decks.bendKey(2).getToggleState()) << "each row its own group";
    EXPECT_TRUE(decks.elapsedKey().getToggleState()) << "each row its own group";

    decks.enterSeconds(decks.warningField(), "");
    EXPECT_EQ(decks.warningField().getText(), "45") << "nothing typed: as it was";
    decks.enterSeconds(decks.warningField(), "999");
    EXPECT_EQ(h.saved().endLimits.warningSeconds, decktime::mostWarningSeconds);
    EXPECT_EQ(decks.warningField().getText(), "600");
}

// The time tapped on a deck while the page is open: the page follows.
TEST(SettingsWindow, DecksPageFollowsATapOnTheDecksTime)
{
    Home h;
    MainWindow window({}, h.index, h.place());
    window.openSettings();
    auto& panel = *window.settingsPanel();
    panel.showPage(Page::decks);
    window.deckHeader(0).onTimeTap();
    EXPECT_TRUE(uitest::pumpUntil([&] { return panel.decksPage().timeModeShown() == decktime::Mode::elapsed; }));
}
