// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "SettingsWindow.h"

#include "LayoutEditor.h"
#include "LoadedTrack.h"
#include "Palette.h"
#include "SeparationSettings.h"
#include "SpeakerOutput.h"

#include <ModalToken.h>
#include <SeparationToken.h>
#include <ZoneFiles.h>

#include <algorithm>
#include <iterator>
#include <thread>

namespace
{
constexpr int modeGroup = 1;
constexpr int outputGroup = 2;
constexpr int categoryGroup = 3;
// Shares of the panel's own size.
constexpr float marginPerRow = 0.7f;      // of a row: the margins do not grow with the window
constexpr float fieldInsetPerRow = 0.0625f; // of a row, above and below a field: it stays as tall as a button
constexpr float rowHeightPerFont = 1.9f;  // of the default font's height
constexpr float captionShare = 0.28f;     // of the width: the captions left of the fields
constexpr int listRows = 5;               // the folder list's height in rows
constexpr int openingRows = 26;           // the window's height at opening, in rows; the rest scrolls
constexpr int panelWidthInRows = 24;      // the content's width, in the same rows
// Rows of the texts that wrap; at the opening width each holds its longest text.
constexpr int noticeRows = 6;
constexpr int privacyRows = 3;
constexpr int checkRows = 2;
constexpr int licenceRows = 4;
constexpr int costRows = 2;
constexpr int outputStatusRows = 4;
constexpr int blockStatusRows = 2;
constexpr int blockTicksHz = 2; // the block's line follows the device

const juce::String secretBullet = juce::String::charToString((juce::juce_wchar)0x2022);

int rowHeight()
{
    return juce::roundToInt(juce::FontOptions().getHeight() * rowHeightPerFont);
}

void styleCaption(juce::Label& label)
{
    label.setColour(juce::Label::textColourId, palette::textDim);
}

void styleHeading(juce::Label& label)
{
    label.setColour(juce::Label::textColourId, palette::text);
    label.setFont(juce::FontOptions().withStyle("Bold"));
}

void styleWrapped(juce::Label& label, juce::Colour colour)
{
    label.setColour(juce::Label::textColourId, colour);
    label.setJustificationType(juce::Justification::topLeft);
    label.setMinimumHorizontalScale(1.0f);
}

void styleField(juce::TextEditor& field)
{
    field.setColour(juce::TextEditor::backgroundColourId, palette::background);
    field.setColour(juce::TextEditor::textColourId, palette::text);
    field.setColour(juce::TextEditor::outlineColourId, palette::outline);
}

constexpr std::array<SeparationProvider, 3> providers{SeparationProvider::ownServer, SeparationProvider::modal,
                                                      SeparationProvider::gpuHost};

int providerId(SeparationProvider provider)
{
    return (int)std::distance(providers.begin(), std::find(providers.begin(), providers.end(), provider)) + 1;
}

constexpr int costNoneId = 1, costPerGpuSecondId = 2;

// "0.000306": the price as typed back into its field, without trailing zeros.
juce::String priceText(double usd)
{
    if (usd <= 0)
        return {};
    auto text = juce::String(usd, 9);
    while (text.endsWithChar('0'))
        text = text.dropLastCharacters(1);
    return text.trimCharactersAtEnd(".");
}
} // namespace

// The folder list: settings.json's roots, one a row.
class SettingsPanel::Roots : public juce::ListBoxModel
{
public:
    explicit Roots(SettingsStore& store) : store(store) {}

    int getNumRows() override { return store.get().libraryRoots.size(); }

    void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected) override
    {
        if (selected)
            g.fillAll(palette::outline);
        g.setColour(palette::text);
        g.drawFittedText(text(row), height / 4, 0, width - height / 2, height, juce::Justification::centredLeft, 1);
    }

    juce::String text(int row) const
    {
        const auto& roots = store.get().libraryRoots;
        return juce::isPositiveAndBelow(row, roots.size()) ? roots[row].getFullPathName() : juce::String();
    }

private:
    SettingsStore& store;
};

SettingsPanel::SettingsPanel(SettingsStore& store, TokenPlace place, SpeakerOutput* output, BlockControl* block)
    : store(store), place(std::move(place)), roots(std::make_unique<Roots>(store)), output(output), block(block)
{
    for (auto* heading : {&libraryHeading, &separationHeading, &previewHeading, &oldPathHeading, &outputHeading})
    {
        styleHeading(*heading);
        addAndMakeVisible(heading);
    }
    for (auto* caption : {&idCaption, &secretCaption, &modelsCaption, &modeCaption, &noteLabel, &providerCaption,
                          &endpointCaption, &separationTokenCaption, &costCaption, &outputCaption, &layoutCaption})
    {
        styleCaption(*caption);
        addAndMakeVisible(caption);
    }
    for (auto* wrapped : {&privacyLabel, &licenceLabel, &costLabel})
    {
        styleWrapped(*wrapped, palette::textDim);
        addAndMakeVisible(wrapped);
    }
    for (auto* wrapped : {&noticeLabel, &checkLabel, &outputStatusLabel, &blockStatusLabel})
    {
        styleWrapped(*wrapped, palette::text);
        addAndMakeVisible(wrapped);
    }
    storeProblem.setColour(juce::Label::textColourId, palette::selected);
    addAndMakeVisible(storeProblem);
    for (auto* status : {&tokenLabel, &separationTokenLabel, &endpointStatusLabel})
    {
        status->setColour(juce::Label::textColourId, palette::text);
        addAndMakeVisible(status);
    }

    rootList.setModel(roots.get());
    rootList.setColour(juce::ListBox::backgroundColourId, palette::background);
    rootList.setColour(juce::ListBox::outlineColourId, palette::outline);
    rootList.setOutlineThickness(1);
    addAndMakeVisible(rootList);
    addButton.onClick = [this] { pressAddFolder(); };
    removeButton.onClick = [this] { pressRemove(); };
    rescanButton.onClick = [this] { pressRescan(); };
    noticeOkButton.onClick = [this] { pressNoticeOk(); };
    saveEndpointButton.onClick = [this] { pressSaveEndpoint(); };
    saveSeparationTokenButton.onClick = [this] { pressSaveSeparationToken(); };
    checkButton.onClick = [this] { pressCheckConnection(); };
    for (auto* button : {&addButton, &removeButton, &rescanButton, &saveTokenButton, &noticeOkButton,
                         &saveEndpointButton, &saveSeparationTokenButton, &checkButton})
        addAndMakeVisible(button);

    // Secrets are hidden as they are typed; no field is ever filled from a stored token.
    secretField.setPasswordCharacter(secretBullet[0]);
    separationTokenField.setPasswordCharacter(secretBullet[0]);
    for (auto* field : {&idField, &secretField, &endpointField, &separationTokenField, &priceField})
    {
        styleField(*field);
        addAndMakeVisible(field);
    }
    idField.setTextToShowWhenEmpty("paste the token id (ak-...)", palette::textDim);
    secretField.setTextToShowWhenEmpty("paste the token secret (as-...)", palette::textDim);
    separationTokenField.setTextToShowWhenEmpty("paste the token the server was started with", palette::textDim);
    priceField.setTextToShowWhenEmpty("USD per GPU second", palette::textDim);
    priceField.setInputRestrictions(12, "0123456789.");
    saveTokenButton.onClick = [this] { pressSaveToken(); };
    endpointField.onReturnKey = [this] { pressSaveEndpoint(); };
    separationTokenField.onReturnKey = [this] { pressSaveSeparationToken(); };
    priceField.onReturnKey = [this] { enterPrice(priceField.getText()); };
    priceField.onFocusLost = [this] { enterPrice(priceField.getText()); };

    for (auto provider : providers)
        providerBox.addItem(providerName(provider), providerId(provider));
    providerBox.onChange = [this] {
        const auto index = providerBox.getSelectedId() - 1;
        if (juce::isPositiveAndBelow(index, (int)providers.size()))
            chooseProvider(providers[(size_t)index]);
    };
    costModeBox.addItem("GPU time only", costNoneId);
    costModeBox.addItem("Price per GPU second (USD)", costPerGpuSecondId);
    costModeBox.onChange = [this] {
        chooseCostMode(costModeBox.getSelectedId() == costPerGpuSecondId ? CostModel::Mode::perGpuSecond
                                                                         : CostModel::Mode::none);
    };
    modelsBox.onChange = [this] { chooseModels(modelsBox.getText()); };
    for (auto* box : {&providerBox, &modelsBox, &costModeBox})
        addAndMakeVisible(box);

    previewOnToggle.setColour(juce::ToggleButton::textColourId, palette::text);
    previewOnToggle.onClick = [this] { setPreviewOnAtStart(previewOnToggle.getToggleState()); };
    addAndMakeVisible(previewOnToggle);
    for (auto* button : {&fullButton, &deckButton})
    {
        button->setClickingTogglesState(true);
        button->setRadioGroupId(modeGroup);
        button->setColour(juce::TextButton::buttonOnColourId, palette::selected);
        addAndMakeVisible(button);
    }
    fullButton.onClick = [this] { choosePreviewMode(PreviewMode::full); };
    deckButton.onClick = [this] { choosePreviewMode(PreviewMode::deck); };

    for (auto* button : {&phonesButton, &speakersButton})
    {
        button->setClickingTogglesState(true);
        button->setRadioGroupId(outputGroup);
        button->setColour(juce::TextButton::buttonOnColourId, palette::selected);
        addAndMakeVisible(button);
    }
    phonesButton.onClick = [this] { chooseOutput(OutputKind::phones); };
    boothToggle.setColour(juce::ToggleButton::textColourId, palette::text);
    boothToggle.onClick = [this] { chooseBooth(boothToggle.getToggleState()); };
    addAndMakeVisible(boothToggle);
    speakersButton.onClick = [this] { chooseOutput(OutputKind::speakers); };
    for (auto* caption : {&boothLayoutCaption, &boothChannelCaption})
    {
        styleCaption(*caption);
        addAndMakeVisible(caption);
    }
    boothLayoutBox.setTooltip("The layout the Booth is decoded for, by a decoder of its own, as A3 Core's booth zone. "
                              "Default: beside the speakers their layout's own booth, beside the phones Main's pair");
    boothLayoutBox.onChange = [this] { chooseBoothLayout(boothLayoutBox.getSelectedId() - 1); };
    boothChannelBox.setTooltip("The device channel (or playback port) the Booth's first output plays on");
    boothChannelBox.onChange = [this] { chooseBoothChannel(boothChannelBox.getSelectedId() - 1); };
    editBoothLayoutButton.onClick = [this] { pressEditBoothLayout(); };
    for (auto* component : std::initializer_list<juce::Component*>{&boothLayoutBox, &boothChannelBox, &editBoothLayoutButton})
        addAndMakeVisible(component);
    styleCaption(blockCaption);
    addAndMakeVisible(blockCaption);
    for (size_t i = 0; i < audioblock::choices().size(); ++i)
        blockBox.addItem(audioblock::choiceText(audioblock::choices()[i], editorSampleRate), (int)i + 1);
    blockBox.setTooltip("Frames per audio callback: the forced PipeWire quantum, as A3 Core sets its block");
    blockBox.onChange = [this] {
        if (const auto id = blockBox.getSelectedId(); id > 0)
            chooseBlock(audioblock::choices()[(size_t)id - 1]);
    };
    addAndMakeVisible(blockBox);
    addAndMakeVisible(blockStatusLabel);
    layoutBox.setTextWhenNoChoicesAvailable("no speaker layouts");
    layoutBox.setTextWhenNothingSelected("none on this machine");
    layoutBox.onChange = [this] { chooseLayout(layoutBox.getSelectedId() - 1); };
    addAndMakeVisible(layoutBox);
    newLayoutButton.onClick = [this] { pressNewLayout(); };
    editLayoutButton.onClick = [this] { pressEditLayout(); };
    deleteLayoutButton.onClick = [this] { pressDeleteLayout(); };
    for (auto* button : {&newLayoutButton, &editLayoutButton, &deleteLayoutButton})
        addAndMakeVisible(button);
    confirm = [](const juce::String& question, std::function<void(bool)> answer) {
        juce::AlertWindow::showAsync(juce::MessageBoxOptions::makeOptionsOkCancel(
                                         juce::MessageBoxIconType::QuestionIcon, "Delete speaker layout", question,
                                         "Delete", "Cancel"),
                                     [answer](int button) { answer(button == 1); });
    };

    for (size_t c = 0; c < categoryKeys.size(); ++c)
    {
        auto& key = *categoryKeys[c];
        key.setClickingTogglesState(true);
        key.setRadioGroupId(categoryGroup);
        key.setColour(juce::TextButton::buttonOnColourId, palette::selected);
        key.onClick = [this, c] { showCategory((Category)c); };
        addAndMakeVisible(key);
    }
    libraryKey.setToggleState(true, juce::dontSendNotification);

    // The constructor's `place` was moved into the member; read the member.
    const auto& home = this->place.home;
    juce::String problem;
    storedEndpoint = readSeparationEndpoint(home, problem).value_or(juce::String());
    endpointField.setText(storedEndpoint, juce::dontSendNotification);
    showEndpoint(storedEndpoint.isNotEmpty() || separationEndpointFile(home).exists() || home == juce::File()
                     ? problem
                     : juce::String("No server set: enter its address and press Save"));
    showStore();
    showOutput();
    showBlock();
    blockTicker.startTimerHz(blockTicksHz);
    refreshTokenStatus();
    setSize(rowHeight() * panelWidthInRows, naturalHeight());
}

SettingsPanel::~SettingsPanel()
{
    rootList.setModel(nullptr);
    layoutWindow.reset();
}

void SettingsPanel::showStore()
{
    const auto& settings = store.get();
    storeProblem.setText(store.problem(), juce::dontSendNotification);
    rootList.updateContent();
    rootList.repaint();
    previewOnToggle.setToggleState(settings.previewOn, juce::dontSendNotification);
    (settings.previewMode == PreviewMode::deck ? deckButton : fullButton).setToggleState(true, juce::dontSendNotification);
    showSeparation();
}

void SettingsPanel::showSeparation()
{
    const auto& settings = store.get();
    noticeLabel.setText(separationNoticeText(settings.provider), juce::dontSendNotification);
    providerBox.setSelectedId(providerId(settings.provider), juce::dontSendNotification);
    endpointField.setTextToShowWhenEmpty(endpointHint(settings.provider), palette::textDim);
    privacyLabel.setText(privacyText(settings.provider), juce::dontSendNotification);

    modelsBox.clear(juce::dontSendNotification);
    const auto sets = offeredModelSets(settings, storedEndpoint);
    for (int i = 0; i < sets.size(); ++i)
        modelsBox.addItem(sets[i], i + 1);
    modelsBox.setText(settings.models, juce::dontSendNotification);
    licenceLabel.setText(licenceLine(settings, storedEndpoint), juce::dontSendNotification);

    const bool priced = settings.costMode == CostModel::Mode::perGpuSecond;
    costModeBox.setSelectedId(priced ? costPerGpuSecondId : costNoneId, juce::dontSendNotification);
    priceField.setEnabled(priced);
    if (!priceField.hasKeyboardFocus(false))
        priceField.setText(priceText(settings.usdPerGpuSecond), juce::dontSendNotification);
    costLabel.setText(costLine(settings, storedEndpoint), juce::dontSendNotification);
}

void SettingsPanel::showEndpoint(const juce::String& status)
{
    auto text = status;
    if (text.isEmpty() && storedEndpoint.isNotEmpty())
        text = "Saved: " + storedEndpoint;
    const bool plain = isPlainHttpEndpoint(storedEndpoint);
    if (plain && status.isEmpty())
        text << " (" << plainHttpWarning << ")";
    endpointStatusLabel.setText(text, juce::dontSendNotification);
    endpointStatusLabel.setColour(juce::Label::textColourId, plain || status.isNotEmpty() ? palette::selected : palette::text);
}

void SettingsPanel::say(const juce::String& text)
{
    noteLabel.setText(text, juce::dontSendNotification);
    const bool problemLineChanged = storeProblem.getText().isEmpty() != store.problem().isEmpty();
    storeProblem.setText(store.problem(), juce::dontSendNotification);
    if (problemLineChanged)
        naturalHeightChanged();
}

void SettingsPanel::naturalHeightChanged()
{
    if (onNaturalHeightChanged)
        onNaturalHeightChanged();
    else
        setSize(getWidth(), naturalHeight());
    resized();
}

void SettingsPanel::pressAddFolder()
{
    chooser = std::make_unique<juce::FileChooser>("Add a library folder", place.home);
    juce::Component::SafePointer<SettingsPanel> self(this);
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                         [self](const juce::FileChooser& chosen) {
                             if (auto* panel = self.getComponent(); panel != nullptr && chosen.getResult() != juce::File())
                                 panel->addRoot(chosen.getResult());
                         });
}

void SettingsPanel::addRoot(const juce::File& folder)
{
    if (!folder.isDirectory())
        return say(folder.getFullPathName() + " is not a folder");
    if (store.get().libraryRoots.contains(folder))
        return say(folder.getFullPathName() + " is already in the library");
    store.update([&folder](Settings& s) { addLibraryRoot(s, folder); });
    showStore();
    say("Added " + folder.getFullPathName());
    if (onRootsChanged)
        onRootsChanged();
}

void SettingsPanel::selectRoot(int row)
{
    rootList.selectRow(row);
}

void SettingsPanel::pressRemove()
{
    const auto row = rootList.getSelectedRow();
    const auto& rootsNow = store.get().libraryRoots;
    if (!juce::isPositiveAndBelow(row, rootsNow.size()))
        return say("Select a folder to remove");
    const auto folder = rootsNow[row];
    store.update([&folder](Settings& s) { removeLibraryRoot(s, folder); });
    showStore();
    say("Removed " + folder.getFullPathName() + " from the library (nothing deleted)");
    if (onRootsChanged)
        onRootsChanged();
}

void SettingsPanel::pressRescan()
{
    if (onRescan)
        onRescan();
}

void SettingsPanel::enterToken(const juce::String& id, const juce::String& secret)
{
    idField.setText(id, juce::dontSendNotification);
    secretField.setText(secret, juce::dontSendNotification);
}

void SettingsPanel::pressSaveToken()
{
    const auto id = cleanTokenValue(idField.getText());
    const auto secret = cleanTokenValue(secretField.getText());
    // The secret never stays in the window, saved or not.
    secretField.clear();
    if (id.isEmpty() || secret.isEmpty())
        return say("Give both the token id and the secret; nothing saved");
    if (place.home == juce::File())
        return say("No home folder: the token cannot be saved; nothing saved");
    juce::String problem;
    if (!saveToken(place.home, {id, secret}, problem))
        return say("Token not saved: " + problem); // saveToken's problems name files, never values
    idField.clear();
    refreshTokenStatus();
    say("Token saved to ~/.config/a3-tunes/modal.token (readable by you only)");
}

void SettingsPanel::chooseModels(const juce::String& set)
{
    if (!offeredModelSets(store.get(), storedEndpoint).contains(set))
        return say("Unknown model set " + set);
    store.update([&set](Settings& s) { s.models = set; });
    showStore();
    say("Model set: " + set);
}

void SettingsPanel::setPreviewOnAtStart(bool on)
{
    store.update([on](Settings& s) { s.previewOn = on; });
    showStore();
    say(on ? "The 3D preview is on at the next start" : "The 3D preview is off at the next start");
}

void SettingsPanel::choosePreviewMode(PreviewMode mode)
{
    store.update([mode](Settings& s) { s.previewMode = mode; });
    showStore();
    say(juce::String("The preview starts in ") + (mode == PreviewMode::deck ? "DECK" : "FULL") + " at the next start");
}

void SettingsPanel::chooseProvider(SeparationProvider provider)
{
    store.update([provider](Settings& s) { applyProvider(s, provider); });
    showStore();
    say("The server runs on: " + providerName(provider));
}

void SettingsPanel::enterEndpoint(const juce::String& text)
{
    endpointField.setText(text, juce::dontSendNotification);
}

void SettingsPanel::pressSaveEndpoint()
{
    juce::String stored, problem;
    if (!saveSeparationEndpoint(place.home, endpointField.getText(), stored, problem))
    {
        showEndpoint("Not saved: " + problem);
        return say("Server address not saved: " + problem);
    }
    storedEndpoint = stored;
    endpointField.setText(stored, juce::dontSendNotification);
    showEndpoint({});
    showStore();
    say("Server address saved to ~/.config/a3-tunes/separation.endpoint");
}

void SettingsPanel::enterSeparationToken(const juce::String& value)
{
    separationTokenField.setText(value, juce::dontSendNotification);
}

void SettingsPanel::pressSaveSeparationToken()
{
    const auto value = separationTokenField.getText().trim();
    // The token never stays in the window, saved or not.
    separationTokenField.clear();
    if (value.isEmpty())
        return say("Paste the server token first; nothing saved");
    if (place.home == juce::File())
        return say("No home folder: the token cannot be saved; nothing saved");
    juce::String problem;
    if (!saveSeparationToken(place.home, {value}, problem))
        return say("Server token not saved: " + problem); // names files and rules, never the value
    refreshTokenStatus();
    say("Server token saved to ~/.config/a3-tunes/separation.token (readable by you only)");
}

void SettingsPanel::pressCheckConnection()
{
    if (checkRunning)
        return;
    juce::String problem;
    const auto endpoint = resolveSeparationEndpoint({}, place.environment, place.home, problem);
    if (!endpoint)
    {
        checkLabel.setText("Not checked: " + problem, juce::dontSendNotification);
        return;
    }
    checkRunning = true;
    checkButton.setEnabled(false);
    checkLabel.setText("Checking " + endpoint->toString() + " ...", juce::dontSendNotification);

    // Up to 30 s to connect and 120 s to answer: never on the message thread. The thread owns its
    // copies; the answer comes back through the message queue to a panel that may be gone by then.
    auto makeClient = place.makeClient ? place.makeClient : SeparationClientFactory(makeHttpSeparationClient);
    juce::Component::SafePointer<SettingsPanel> self(this);
    std::thread([makeClient, asked = *endpoint, self] {
        const auto answer = makeClient(asked)->info();
        juce::MessageManager::callAsync([self, asked, answer] {
            if (auto* panel = self.getComponent())
                panel->checkFinished(asked.baseUrl, asked.token, answer);
        });
    }).detach();
}

void SettingsPanel::checkFinished(const juce::String& endpoint, const juce::String& token,
                                  const std::variant<ServiceInfo, ServiceError>& answer)
{
    checkRunning = false;
    checkButton.setEnabled(true);
    if (const auto* error = std::get_if<ServiceError>(&answer))
    {
        checkLabel.setText(describeCheckFailure(*error, token), juce::dontSendNotification);
        return;
    }
    const auto& info = std::get<ServiceInfo>(answer);
    store.update([&](Settings& s) { rememberCheck(s, endpoint, info); });
    showStore();
    checkLabel.setText(describeCheckSuccess(info, store.get().models), juce::dontSendNotification);
}

void SettingsPanel::chooseCostMode(CostModel::Mode mode)
{
    store.update([mode](Settings& s) { s.costMode = mode; });
    showStore();
    say(mode == CostModel::Mode::none ? "Cost: GPU time only" : "Cost: priced per GPU second");
}

void SettingsPanel::enterPrice(const juce::String& text)
{
    priceField.setText(text, juce::dontSendNotification);
    const auto trimmed = text.trim();
    const auto usd = trimmed.getDoubleValue();
    const bool number = trimmed.containsOnly("0123456789.") && trimmed.containsAnyOf("123456789")
                        && trimmed.indexOfChar('.') == trimmed.lastIndexOfChar('.');
    if (!number || usd <= 0 || usd > 1)
    {
        showSeparation();
        return say("A price per GPU second is a number like 0.000306 (USD); not saved");
    }
    store.update([usd](Settings& s) { s.usdPerGpuSecond = usd; });
    showSeparation();
    say("Price saved: $" + priceText(usd) + " per GPU second");
}

void SettingsPanel::pressNoticeOk()
{
    store.update([](Settings& s) { s.separationNoticeSeen = true; });
    showStore();
    naturalHeightChanged();
}

// ---- OUTPUT -----------------------------------------------------------------------------------

namespace
{
const juce::String noLayoutsText =
    "No speaker layouts on this machine. Speakers need a layout of A3 Core's (installed with a3-core, or saved on "
    "its SPEAKERS page) or one of A3 Tunes' own in ~/.config/a3-tunes/layouts/<name>/. The phones play.";
} // namespace

// The buttons show what plays; the list is walked again (a layout saved meanwhile shows up); the
// status line says what plays and, after a refusal, why the choice did not.
void SettingsPanel::showOutput()
{
    shownLayouts = output != nullptr ? output->layouts() : std::vector<SpeakerLayout>{};
    const bool speakers = output != nullptr && output->speakersOn();
    (speakers ? speakersButton : phonesButton).setToggleState(true, juce::dontSendNotification);
    speakersButton.setEnabled(!shownLayouts.empty());
    showBooth();

    layoutBox.clear(juce::dontSendNotification);
    const auto wanted = speakers ? output->playingLayout().directory : store.get().output.layout;
    for (size_t i = 0; i < shownLayouts.size(); ++i)
    {
        layoutBox.addItem(shownLayouts[i].describe(), (int)i + 1);
        if (shownLayouts[i].directory == wanted)
            layoutBox.setSelectedId((int)i + 1, juce::dontSendNotification);
    }
    if (layoutBox.getSelectedId() == 0 && !shownLayouts.empty())
        layoutBox.setSelectedId(1, juce::dontSendNotification);
    layoutBox.setEnabled(!shownLayouts.empty());
    newLayoutButton.setEnabled(output != nullptr);
    editLayoutButton.setEnabled(layoutEditable());
    deleteLayoutButton.setEnabled(layoutDeletable());

    juce::String text;
    if (output == nullptr)
        text = "The output cannot be chosen here: the phones play.";
    else if (shownLayouts.empty())
        text = noLayoutsText + " New layout... designs one." + (output->boothOn() ? " Heard on: " + output->summary() + "." : "");
    else
        text = "Heard on: " + output->summary() + ".";
    const bool refused = output != nullptr && output->problem().isNotEmpty();
    if (refused)
        text << "\n" << output->problem();
    outputStatusLabel.setText(text, juce::dontSendNotification);
    outputStatusLabel.setColour(juce::Label::textColourId, refused ? palette::selected : palette::text);
    showPorts();
}

namespace
{
const juce::String defaultBoothText = "Default, as A3 Core";
const juce::String afterMainText = "Right after Main's outputs";
constexpr int fewestBoothChannelChoices = 8;
} // namespace

// The Booth's key shows what plays; its two boxes what is chosen (saved), so a refused choice goes back.
void SettingsPanel::showBooth()
{
    const bool available = output != nullptr;
    boothToggle.setToggleState(available && output->boothOn(), juce::dontSendNotification);
    boothToggle.setEnabled(available);
    const auto& chosen = store.get().output;

    shownBoothLayouts = available ? output->boothLayouts() : std::vector<SpeakerLayout>{};
    boothLayoutBox.clear(juce::dontSendNotification);
    boothLayoutBox.addItem(defaultBoothText, 1);
    int selected = 1;
    for (size_t i = 0; i < shownBoothLayouts.size(); ++i)
    {
        boothLayoutBox.addItem(shownBoothLayouts[i].describe(), (int)i + 2);
        if (shownBoothLayouts[i].directory == chosen.boothLayout)
            selected = (int)i + 2;
    }
    boothLayoutBox.setSelectedId(selected, juce::dontSendNotification);
    boothLayoutBox.setEnabled(available);
    editBoothLayoutButton.setEnabled(boothLayoutEditable());

    boothChannelBox.clear(juce::dontSendNotification);
    boothChannelBox.addItem(afterMainText, 1);
    const auto count = std::min(maxBoothChannel, std::max({fewestBoothChannelChoices, available ? output->deviceChannels() : 0,
                                                           chosen.boothChannel}));
    for (int channel = 1; channel <= count; ++channel)
        boothChannelBox.addItem("From channel " + juce::String(channel), channel + 1);
    boothChannelBox.setSelectedId(chosen.boothChannel + 1, juce::dontSendNotification);
    boothChannelBox.setEnabled(available);
}

namespace
{
const juce::String notLinkedText = "(not linked)";
constexpr int notLinkedId = 1;
} // namespace

// A row per port while the speakers play on ports of their own; rows come and go with the layout.
void SettingsPanel::showPorts()
{
    const auto names = output != nullptr ? output->portNames() : juce::StringArray();
    const bool rowsChange = names.size() != (int)ports.size();
    if (rowsChange)
    {
        ports.clear(); // their components leave the panel with them
        for (int row = 0; row < names.size(); ++row)
        {
            PortRow port{std::make_unique<juce::Label>(), std::make_unique<juce::ComboBox>(), {}};
            styleCaption(*port.caption);
            addAndMakeVisible(*port.caption);
            addAndMakeVisible(*port.box);
            port.box->onChange = [this, row] {
                const auto& shown = ports[(size_t)row];
                const auto id = shown.box->getSelectedId();
                choosePort(row, id > notLinkedId ? shown.peers[id - notLinkedId - 1] : juce::String());
            };
            ports.push_back(std::move(port));
        }
    }
    const auto playback = output != nullptr ? output->playbackPorts() : juce::StringArray();
    const auto& linked = output != nullptr ? output->linkedPorts() : juce::StringArray();
    for (int row = 0; row < names.size(); ++row)
    {
        auto& port = ports[(size_t)row];
        port.caption->setText(names[row], juce::dontSendNotification);
        port.box->clear(juce::dontSendNotification);
        port.box->addItem(notLinkedText, notLinkedId);
        port.peers = playback;
        const auto current = linked[row];
        if (current.isNotEmpty() && !playback.contains(current))
            port.peers.add(current);
        for (int i = 0; i < port.peers.size(); ++i)
            port.box->addItem(port.peers[i] + (playback.contains(port.peers[i]) ? juce::String() : " (not there now)"),
                              i + notLinkedId + 1);
        const auto at = port.peers.indexOf(current);
        port.box->setSelectedId(current.isEmpty() || at < 0 ? notLinkedId : at + notLinkedId + 1,
                                juce::dontSendNotification);
    }
    if (rowsChange)
        naturalHeightChanged();
}

void SettingsPanel::refreshOutput()
{
    showBlock();
    showOutput();
}

const SpeakerLayout* SettingsPanel::shownLayout() const
{
    const auto index = layoutBox.getSelectedId() - 1;
    return juce::isPositiveAndBelow(index, (int)shownLayouts.size()) ? &shownLayouts[(size_t)index] : nullptr;
}

bool SettingsPanel::layoutEditable() const
{
    return output != nullptr && shownLayout() != nullptr;
}

bool SettingsPanel::layoutDeletable() const
{
    const auto* layout = shownLayout();
    return output != nullptr && layout != nullptr && !layout->fromCore
           && a3::isOwnZoneVariant(layout->directory, output->layoutPlaces().tunes);
}

void SettingsPanel::pressNewLayout()
{
    openLayoutEditor(nullptr);
}

void SettingsPanel::pressEditLayout()
{
    if (const auto* layout = shownLayout(); layout != nullptr)
        openLayoutEditor(layout);
}

// One editor at a time: an open one is brought to the front, not replaced (it may hold unsaved work).
void SettingsPanel::openLayoutEditor(const SpeakerLayout* start)
{
    if (output == nullptr)
        return say("Layouts cannot be edited here");
    if (layoutWindow != nullptr)
    {
        layoutWindow->toFront(true);
        return say("A layout editor is open: save or close it first");
    }
    const auto& root = output->layoutPlaces().tunes;
    LayoutEditTarget target{{}, {}, false, root};
    if (start != nullptr)
        target = {start->directory, start->name, !start->fromCore && a3::isOwnZoneVariant(start->directory, root), root};
    layoutWindow = std::make_unique<LayoutEditorWindow>(target);
    layoutWindow->editor().onSaved = [this](const juce::File& saved, bool replaced) { layoutSaved(saved, replaced); };
    layoutWindow->onClose = [this] {
        juce::MessageManager::callAsync([panel = juce::Component::SafePointer<SettingsPanel>(this)] {
            if (panel != nullptr)
                panel->closeLayoutEditor();
        });
    };
    layoutWindow->setVisible(true);
    say(start == nullptr ? juce::String("Layout editor: a new layout") : "Layout editor: " + start->name);
}

void SettingsPanel::closeLayoutEditor()
{
    layoutWindow.reset();
}

// The list walked again; a replaced layout that plays is built again from its new files.
void SettingsPanel::layoutSaved(const juce::File& saved, bool replaced)
{
    if (replaced && output != nullptr && !output->reload(saved, store.get().output))
    {
        showOutput();
        return say("Layout saved, but it could not be played");
    }
    showOutput();
    say("Layout saved: " + a3::zoneVariantName(saved, {}));
}

void SettingsPanel::pressDeleteLayout()
{
    const auto* layout = shownLayout();
    if (layout == nullptr)
        return;
    if (!layoutDeletable())
        return say("Only A3 Tunes' own layouts can be deleted; A3 Core's are never touched");
    if (output->speakersOn() && output->playingLayout().directory == layout->directory)
        return say(layout->name + " plays now: choose another layout or the phones first");
    if (output->boothDecoded() && output->boothLayout().directory == layout->directory)
        return say(layout->name + " plays now as the Booth's layout: choose another booth layout first");
    const auto chosen = *layout; // a copy: the list is walked anew while the question is open
    confirm("Delete the speaker layout " + chosen.name + "? Its folder " + chosen.directory.getFullPathName()
                + " and everything in it is removed. This cannot be undone.",
            [panel = juce::Component::SafePointer<SettingsPanel>(this), chosen](bool yes) {
                if (panel == nullptr)
                    return;
                if (!yes)
                    return panel->say("Not deleted: " + chosen.name);
                panel->deleteLayout(chosen);
            });
}

void SettingsPanel::deleteLayout(const SpeakerLayout& layout)
{
    if (output->speakersOn() && output->playingLayout().directory == layout.directory)
        return say(layout.name + " plays now: choose another layout or the phones first");
    if (const auto deleted = a3::deleteZoneVariant(layout.directory, output->layoutPlaces().tunes); deleted.failed())
    {
        showOutput();
        return say("Not deleted: " + deleted.getErrorMessage());
    }
    if (store.get().output.layout == layout.directory)
        store.update([](Settings& s) {
            s.output.layout = juce::File();
            s.output.ports.clear();
        });
    if (store.get().output.boothLayout == layout.directory)
        store.update([](Settings& s) { s.output.boothLayout = juce::File(); });
    showOutput();
    say("Deleted the layout " + layout.name);
}

void SettingsPanel::choosePort(int row, const juce::String& peer)
{
    if (output == nullptr || !juce::isPositiveAndBelow(row, (int)ports.size()))
        return;
    auto next = output->linkedPorts();
    next.set(row, peer);
    const auto name = output->portNames()[row];
    if (!output->routePorts(next))
    {
        showOutput();
        return say("Port not changed");
    }
    store.update([&next](Settings& s) { s.output.ports = next; });
    showOutput();
    say(peer.isEmpty() ? name + " not linked" : name + " linked to " + peer);
}

juce::StringArray SettingsPanel::portRows() const
{
    juce::StringArray rows;
    for (const auto& port : ports)
        rows.add(port.caption->getText());
    return rows;
}

juce::StringArray SettingsPanel::portChoices(int row) const
{
    juce::StringArray choices;
    if (!juce::isPositiveAndBelow(row, (int)ports.size()))
        return choices;
    const auto& box = *ports[(size_t)row].box;
    for (int i = 0; i < box.getNumItems(); ++i)
        choices.add(box.getItemText(i));
    return choices;
}

juce::String SettingsPanel::chosenPort(int row) const
{
    if (!juce::isPositiveAndBelow(row, (int)ports.size()))
        return {};
    const auto& port = ports[(size_t)row];
    const auto id = port.box->getSelectedId();
    return id > notLinkedId ? port.peers[id - notLinkedId - 1] : juce::String();
}

bool SettingsPanel::portsSelectable() const
{
    return !ports.empty();
}

std::vector<juce::ComboBox*> SettingsPanel::portBoxes() const
{
    std::vector<juce::ComboBox*> boxes;
    for (const auto& port : ports)
        boxes.push_back(port.box.get());
    return boxes;
}

// Played first; saved only when it plays.
bool SettingsPanel::applyOutput(const OutputSettings& next)
{
    const bool played = output != nullptr && output->apply(next);
    if (played)
        store.update([&next](Settings& s) { s.output = next; });
    showOutput();
    return played;
}

void SettingsPanel::chooseOutput(OutputKind kind)
{
    auto next = store.get().output;
    next.kind = kind;
    if (kind == OutputKind::speakers && next.layout == juce::File() && !shownLayouts.empty())
        next.layout = shownLayouts.front().directory;
    if (!applyOutput(next))
        return say("Output not changed");
    say(kind == OutputKind::speakers ? "Speakers: " + output->playingLayout().name : juce::String("Phones (binaural)"));
}

void SettingsPanel::chooseBooth(bool on)
{
    auto next = store.get().output;
    next.booth = on;
    if (!applyOutput(next))
        return say("Booth not changed");
    say(on ? juce::String("Booth on") : juce::String("Booth off"));
}

bool SettingsPanel::boothShown() const
{
    return boothToggle.getToggleState();
}

bool SettingsPanel::boothSelectable() const
{
    return boothToggle.isEnabled();
}

// While the Booth is off a choice is only remembered; while it is on it is played first, saved when it plays.
bool SettingsPanel::applyBooth(const OutputSettings& next, const juce::String& what)
{
    if (output == nullptr || !next.booth)
    {
        store.update([&next](Settings& s) {
            s.output.boothLayout = next.boothLayout;
            s.output.boothChannel = next.boothChannel;
        });
        showOutput();
        say(what + " (plays when the Booth is on)");
        return true;
    }
    if (!applyOutput(next))
    {
        say(what + ": not changed");
        return false;
    }
    say(what);
    return true;
}

void SettingsPanel::chooseBoothLayout(int index)
{
    if (!juce::isPositiveAndNotGreaterThan(index, (int)shownBoothLayouts.size()))
        return;
    auto next = store.get().output;
    next.boothLayout = index == 0 ? juce::File() : shownBoothLayouts[(size_t)index - 1].directory;
    applyBooth(next, "Booth layout: " + (index == 0 ? juce::String("the default") : shownBoothLayouts[(size_t)index - 1].name));
}

void SettingsPanel::chooseBoothChannel(int channel)
{
    if (!juce::isPositiveAndNotGreaterThan(channel, maxBoothChannel))
        return;
    auto next = store.get().output;
    next.boothChannel = channel;
    applyBooth(next, channel == 0 ? "Booth right after Main's outputs" : "Booth from channel " + juce::String(channel));
}

juce::StringArray SettingsPanel::boothLayoutChoices() const
{
    juce::StringArray choices;
    for (int i = 0; i < boothLayoutBox.getNumItems(); ++i)
        choices.add(boothLayoutBox.getItemText(i));
    return choices;
}

juce::StringArray SettingsPanel::boothChannelChoices() const
{
    juce::StringArray choices;
    for (int i = 0; i < boothChannelBox.getNumItems(); ++i)
        choices.add(boothChannelBox.getItemText(i));
    return choices;
}

int SettingsPanel::shownBoothLayout() const
{
    return boothLayoutBox.getSelectedId() - 1;
}

int SettingsPanel::shownBoothChannel() const
{
    return boothChannelBox.getSelectedId() - 1;
}

const SpeakerLayout* SettingsPanel::shownBoothLayoutEntry() const
{
    const auto index = boothLayoutBox.getSelectedId() - 2;
    return juce::isPositiveAndBelow(index, (int)shownBoothLayouts.size()) ? &shownBoothLayouts[(size_t)index] : nullptr;
}

bool SettingsPanel::boothLayoutEditable() const
{
    return output != nullptr && shownBoothLayoutEntry() != nullptr;
}

void SettingsPanel::pressEditBoothLayout()
{
    if (const auto* layout = shownBoothLayoutEntry(); layout != nullptr)
        openLayoutEditor(layout);
}


void SettingsPanel::chooseLayout(int index)
{
    if (!juce::isPositiveAndBelow(index, (int)shownLayouts.size()))
        return;
    const auto layout = shownLayouts[(size_t)index]; // a copy: showOutput walks the list anew
    auto next = store.get().output;
    next.layout = layout.directory;
    next.ports.clear(); // another layout's outputs: the default routing until a port is chosen
    if (output == nullptr || !output->speakersOn())
    {
        // On the phones the layout is only remembered: it plays when Speakers is chosen.
        store.update([&next](Settings& s) {
            s.output.layout = next.layout;
            s.output.ports.clear();
        });
        showOutput();
        return say("Speaker layout: " + layout.name + " (plays when Speakers is chosen)");
    }
    next.kind = OutputKind::speakers;
    if (!applyOutput(next))
        return say("Speaker layout not changed");
    say("Speakers: " + layout.name);
}

OutputKind SettingsPanel::shownOutput() const
{
    return speakersButton.getToggleState() ? OutputKind::speakers : OutputKind::phones;
}

bool SettingsPanel::speakersSelectable() const
{
    return speakersButton.isEnabled();
}

juce::StringArray SettingsPanel::layoutChoices() const
{
    juce::StringArray choices;
    for (int i = 0; i < layoutBox.getNumItems(); ++i)
        choices.add(layoutBox.getItemText(i));
    return choices;
}

juce::String SettingsPanel::outputStatus() const
{
    return outputStatusLabel.getText();
}

juce::Rectangle<int> SettingsPanel::outputArea() const
{
    const auto margin = juce::roundToInt((float)rowHeight() * marginPerRow);
    return outputHeading.getBounds().getUnion(outputStatusLabel.getBounds()).expanded(margin, margin / 2)
        .getIntersection(getLocalBounds());
}

int SettingsPanel::rootCount() const
{
    return store.get().libraryRoots.size();
}

juce::String SettingsPanel::rootText(int row) const
{
    return roots->text(row);
}

juce::String SettingsPanel::tokenStatus() const
{
    return tokenLabel.getText();
}

juce::String SettingsPanel::note() const
{
    return noteLabel.getText();
}

juce::String SettingsPanel::costText() const
{
    return costLabel.getText();
}

bool SettingsPanel::secretFieldHides() const
{
    return secretField.getPasswordCharacter() != 0;
}

juce::String SettingsPanel::idFieldText() const
{
    return idField.getText();
}

juce::String SettingsPanel::secretFieldText() const
{
    return secretField.getText();
}

bool SettingsPanel::noticeShown() const
{
    return separationNoticeDue(store.get());
}

juce::String SettingsPanel::endpointFieldText() const
{
    return endpointField.getText();
}

juce::String SettingsPanel::endpointStatus() const
{
    return endpointStatusLabel.getText();
}

juce::String SettingsPanel::privacyShown() const
{
    return privacyLabel.getText();
}

juce::String SettingsPanel::separationTokenStatus() const
{
    return separationTokenLabel.getText();
}

juce::String SettingsPanel::separationTokenFieldText() const
{
    return separationTokenField.getText();
}

bool SettingsPanel::separationTokenFieldHides() const
{
    return separationTokenField.getPasswordCharacter() != 0;
}

juce::String SettingsPanel::checkText() const
{
    return checkLabel.getText();
}

juce::String SettingsPanel::licenceText() const
{
    return licenceLabel.getText();
}

juce::StringArray SettingsPanel::modelSetChoices() const
{
    juce::StringArray choices;
    for (int i = 0; i < modelsBox.getNumItems(); ++i)
        choices.add(modelsBox.getItemText(i));
    return choices;
}

juce::String SettingsPanel::priceFieldText() const
{
    return priceField.getText();
}

bool SettingsPanel::priceFieldEnabled() const
{
    return priceField.isEnabled();
}

void SettingsPanel::refreshTokenStatus()
{
    juce::String problem;
    const auto source = tokenSource(place.environment, place.home, problem);
    tokenLabel.setText("Modal token: " + describeTokenSource(source, problem), juce::dontSendNotification);
    juce::String separationProblem;
    const auto separationSource = separationTokenSource(place.environment, place.home, separationProblem);
    // Nothing stored and nothing in the environment: say what to do here, not the CLI's command.
    const bool neverSet = separationSource == SeparationTokenSource::missing && !separationTokenFile(place.home).exists();
    separationTokenLabel.setText(neverSet ? juce::String("Server token: not set; paste it below and press Save token")
                                          : "Server token: " + describeSeparationTokenSource(separationSource, separationProblem),
                                 juce::dontSendNotification);
}

void SettingsPanel::paint(juce::Graphics& g)
{
    g.fillAll(palette::panel);
}

// A category's content top to bottom, one entry per line; resized() places them and naturalHeight()
// adds them up (through lines()), so the two never disagree.
std::vector<SettingsPanel::Line> SettingsPanel::linesOf(Category category)
{
    const auto row = rowHeight();
    const auto margin = juce::roundToInt((float)row * marginPerRow);
    const auto fieldInset = (int)((float)row * fieldInsetPerRow);
    const auto gap = [](int height) { return Line{height, [](juce::Rectangle<int>) {}}; };
    // The lambdas keep pointers to the panel's own members, which outlive every Line.
    const auto one = [row](juce::Component& c) { return Line{row, [p = &c](juce::Rectangle<int> r) { p->setBounds(r); }}; };
    const auto rows = [row](juce::Component& c, int count) {
        return Line{row * count, [p = &c](juce::Rectangle<int> r) { p->setBounds(r); }};
    };
    const auto captioned = [row](juce::Label& caption, std::function<void(juce::Rectangle<int>)> rest) {
        return Line{row, [p = &caption, rest](juce::Rectangle<int> r) {
                        p->setBounds(r.removeFromLeft(juce::roundToInt((float)r.getWidth() * captionShare)));
                        rest(r);
                    }};
    };
    const auto field = [fieldInset](juce::Component& c) {
        return [p = &c, fieldInset](juce::Rectangle<int> r) { p->setBounds(r.reduced(0, fieldInset)); };
    };
    // A field with a button at its right end, a third of the row wide.
    const auto fieldAndButton = [fieldInset, margin](juce::Component& f, juce::Button& b) {
        return [pf = &f, pb = &b, fieldInset, margin](juce::Rectangle<int> r) {
            pb->setBounds(r.removeFromRight(r.getWidth() / 3));
            r.removeFromRight(margin / 2);
            pf->setBounds(r.reduced(0, fieldInset));
        };
    };
    // Copied into a vector: an initializer_list's array would be gone when the line is placed.
    const auto buttonsIn = [margin](std::initializer_list<juce::Button*> list) {
        return [margin, buttons = std::vector<juce::Button*>(list)](juce::Rectangle<int> r) {
            const auto width = (r.getWidth() - margin * ((int)buttons.size() - 1)) / (int)buttons.size();
            for (auto* button : buttons)
            {
                button->setBounds(r.removeFromLeft(width));
                r.removeFromLeft(margin);
            }
        };
    };
    const auto rightThird = [](juce::Button& b) {
        return [p = &b](juce::Rectangle<int> r) { p->setBounds(r.removeFromRight(r.getWidth() / 3)); };
    };
    const auto leftThird = [](juce::Button& b) {
        return [p = &b](juce::Rectangle<int> r) { p->setBounds(r.removeFromLeft(r.getWidth() / 3)); };
    };

    std::vector<Line> all;
    if (category == Category::library)
    {
        all.push_back(one(libraryHeading));
        all.push_back(rows(rootList, listRows));
        all.push_back(gap(margin / 2));
        all.push_back({row, buttonsIn({&addButton, &removeButton, &rescanButton})});
    }

    if (category == Category::separation)
    {
        all.push_back(one(separationHeading));
        if (noticeShown())
        {
            all.push_back(rows(noticeLabel, noticeRows));
            all.push_back({row, rightThird(noticeOkButton)});
            all.push_back(gap(row / 2));
        }
        all.push_back(captioned(providerCaption, field(providerBox)));
        all.push_back(captioned(endpointCaption, fieldAndButton(endpointField, saveEndpointButton)));
        all.push_back(one(endpointStatusLabel));
        all.push_back(rows(privacyLabel, privacyRows));
        all.push_back(one(separationTokenLabel));
        all.push_back(captioned(separationTokenCaption, fieldAndButton(separationTokenField, saveSeparationTokenButton)));
        all.push_back({row, leftThird(checkButton)});
        all.push_back(rows(checkLabel, checkRows));
        all.push_back(captioned(modelsCaption, field(modelsBox)));
        all.push_back(rows(licenceLabel, licenceRows));
        all.push_back(captioned(costCaption, [this, fieldInset, margin](juce::Rectangle<int> r) {
            priceField.setBounds(r.removeFromRight(r.getWidth() / 3).reduced(0, fieldInset));
            r.removeFromRight(margin / 2);
            costModeBox.setBounds(r.reduced(0, fieldInset));
        }));
        all.push_back(rows(costLabel, costRows));

        all.push_back(gap(row / 2));
        all.push_back(one(oldPathHeading));
        all.push_back(one(tokenLabel));
        all.push_back(captioned(idCaption, field(idField)));
        all.push_back(captioned(secretCaption, field(secretField)));
        all.push_back({row, rightThird(saveTokenButton)});
    }

    if (category == Category::playback)
    {
        all.push_back(one(previewHeading));
        all.push_back(one(previewOnToggle));
        const auto modeButtons = buttonsIn({&fullButton, &deckButton});
        all.push_back(captioned(modeCaption, [modeButtons](juce::Rectangle<int> r) { modeButtons(r.removeFromLeft(r.getWidth() / 2)); }));
        all.push_back(gap(row / 2));
        all.push_back(captioned(blockCaption, [this, fieldInset](juce::Rectangle<int> r) {
            blockBox.setBounds(r.removeFromLeft(r.getWidth() * 2 / 3).reduced(0, fieldInset));
        }));
        all.push_back(rows(blockStatusLabel, blockStatusRows));
    }

    if (category == Category::output)
    {
        all.push_back(one(outputHeading));
        const auto outputButtons = buttonsIn({&phonesButton, &speakersButton});
        all.push_back(captioned(outputCaption, outputButtons));
        all.push_back(captioned(layoutCaption, field(layoutBox)));
        all.push_back({row, buttonsIn({&newLayoutButton, &editLayoutButton, &deleteLayoutButton})});
        for (auto& port : ports)
            all.push_back(captioned(*port.caption, field(*port.box)));
        all.push_back(one(boothToggle));
        all.push_back(captioned(boothLayoutCaption, fieldAndButton(boothLayoutBox, editBoothLayoutButton)));
        all.push_back(captioned(boothChannelCaption, [this, fieldInset](juce::Rectangle<int> r) {
            boothChannelBox.setBounds(r.removeFromLeft(r.getWidth() * 2 / 3).reduced(0, fieldInset));
        }));
        all.push_back(rows(outputStatusLabel, outputStatusRows));
    }
    return all;
}

std::vector<SettingsPanel::Line> SettingsPanel::lines()
{
    const auto row = rowHeight();
    const auto margin = juce::roundToInt((float)row * marginPerRow);
    const auto gap = [](int height) { return Line{height, [](juce::Rectangle<int>) {}}; };
    const auto one = [row](juce::Component& c) { return Line{row, [p = &c](juce::Rectangle<int> r) { p->setBounds(r); }}; };
    std::vector<Line> all;
    all.push_back(gap(margin));
    if (store.problem().isNotEmpty())
        all.push_back(one(storeProblem));
    all.push_back({row, [this, margin](juce::Rectangle<int> r) {
                       const auto width = (r.getWidth() - margin * (categoryCount - 1)) / categoryCount;
                       for (auto* key : categoryKeys)
                       {
                           key->setBounds(r.removeFromLeft(width));
                           r.removeFromLeft(margin);
                       }
                   }});
    all.push_back(gap(row / 2));
    for (auto& line : linesOf(shown))
        all.push_back(std::move(line));
    all.push_back(gap(row / 2));
    all.push_back(one(noteLabel));
    all.push_back(gap(margin));
    return all;
}

void SettingsPanel::showCategory(Category category)
{
    shown = category;
    for (size_t c = 0; c < categoryKeys.size(); ++c)
        categoryKeys[c]->setToggleState(c == (size_t)category, juce::dontSendNotification);
    naturalHeightChanged();
}

int SettingsPanel::naturalHeight()
{
    int height = 0;
    for (const auto& line : lines())
        height += line.height;
    return height;
}

void SettingsPanel::resized()
{
    const auto margin = juce::roundToInt((float)rowHeight() * marginPerRow);
    // The content keeps the width it was designed for: a full-screen window adds room, not wider fields.
    auto area = getLocalBounds().withWidth(std::min(getWidth(), rowHeight() * panelWidthInRows)).reduced(margin, 0);
    rootList.setRowHeight(rowHeight());
    if (store.problem().isEmpty())
        storeProblem.setBounds({});
    for (const auto& line : lines())
        line.place(area.removeFromTop(line.height));
    // The other categories' lines are placed in no height: their controls get empty bounds, and a
    // control is shown where it has room. One rule for every control, no list of them to keep apart.
    for (const auto category : {Category::library, Category::output, Category::separation, Category::playback})
        if (category != shown)
            for (const auto& line : linesOf(category))
                line.place(area.withHeight(0));
    for (auto* child : getChildren())
        child->setVisible(!child->getBounds().isEmpty());
    noticeLabel.setVisible(noticeShown() && shown == Category::separation);
    noticeOkButton.setVisible(noticeShown() && shown == Category::separation);
}

// The panel in a vertical scroller: as wide as the window (less the scroll bar when one is
// needed), as tall as its content or the window, whichever is more.
class SettingsWindow::Scroller : public juce::Viewport
{
public:
    explicit Scroller(SettingsPanel* panel) : panel(*panel)
    {
        setScrollBarsShown(true, false, false, false);
        setViewedComponent(panel, true);
        panel->onNaturalHeightChanged = [this] { fit(); };
    }

    void resized() override
    {
        juce::Viewport::resized();
        fit();
    }

    void fit()
    {
        const auto natural = panel.naturalHeight();
        const auto width = getWidth() - (natural > getHeight() ? getScrollBarThickness() : 0);
        panel.setSize(std::max(0, width), std::max(getHeight(), natural));
    }

private:
    SettingsPanel& panel;
};

SettingsWindow::SettingsWindow(SettingsStore& store, TokenPlace place, SpeakerOutput* output, BlockControl* block)
    : juce::DocumentWindow("A3 Tunes Settings", palette::panel, juce::DocumentWindow::closeButton, false)
{
    setUsingNativeTitleBar(true);
    content = new SettingsPanel(store, std::move(place), output, block);
    auto* scroller = new Scroller(content);
    scroller->setSize(rowHeight() * panelWidthInRows + scroller->getScrollBarThickness(),
                      std::min(content->naturalHeight(), rowHeight() * openingRows));
    setContentOwned(scroller, true);
    setResizable(true, false);
}

void SettingsWindow::closeButtonPressed()
{
    setVisible(false);
}

// The box on the block in use (the saved one before a device is attached), the line on what the
// device runs.
void SettingsPanel::showBlock()
{
    const auto chosen = block != nullptr ? block->chosen() : store.get().audioBlock;
    const auto& all = audioblock::choices();
    const auto at = std::find(all.begin(), all.end(), chosen);
    blockBox.setSelectedId(at == all.end() ? 0 : (int)std::distance(all.begin(), at) + 1, juce::dontSendNotification);
    blockBox.setEnabled(blockSelectable());
    blockStatusLabel.setText(blockStatus(), juce::dontSendNotification);
}

// Saved once it is forced (the graph runs at it, or is asked to); a refusal leaves the saved one.
void SettingsPanel::chooseBlock(int frames)
{
    if (block == nullptr)
    {
        showBlock();
        return say("Block not changed: no audio device");
    }
    const auto result = block->apply(frames);
    if (block->chosen() == frames)
        store.update([frames](Settings& s) { s.audioBlock = frames; });
    showBlock();
    say(result.wasOk() ? "Block: " + audioblock::choiceText(frames, editorSampleRate) : juce::String("Block not changed"));
}

bool SettingsPanel::blockSelectable() const
{
    return block != nullptr && block->attached();
}

juce::StringArray SettingsPanel::blockChoices() const
{
    juce::StringArray texts;
    for (int i = 0; i < blockBox.getNumItems(); ++i)
        texts.add(blockBox.getItemText(i));
    return texts;
}

int SettingsPanel::shownBlock() const
{
    const auto id = blockBox.getSelectedId();
    return id > 0 ? audioblock::choices()[(size_t)id - 1] : 0;
}

juce::String SettingsPanel::blockStatus() const
{
    return block != nullptr ? block->status() : BlockControl().status();
}
