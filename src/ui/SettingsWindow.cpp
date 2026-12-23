// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "SettingsWindow.h"

#include "LayoutEditor.h"
#include "LoadedTrack.h"
#include "ListRow.h"
#include "Palette.h"
#include "SeparationSettings.h"
#include "HeadphoneEq.h"
#include "ZoneOutputs.h"

#include <DiscogsToken.h>
#include <Enrichment.h>
#include <ModalToken.h>
#include <SeparationToken.h>
#include <ZoneFiles.h>

#include <algorithm>
#include <iterator>
#include <optional>
#include <thread>

namespace
{
constexpr int modeGroup = 1;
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
constexpr int outputStatusRows = 5;
constexpr int blockStatusRows = 2;
constexpr int blockTicksHz = 2; // the block's line follows the device
// The tree of pages (VLC's settings): a fifth of the window's width; a node a fingertip high, above the page's keys.
constexpr float treeShare = 0.2f;          // of the window's width
constexpr float treeRowPerRow = 1.25f;      // a node's height, of a row
constexpr float treeIndentPerRow = 0.5f;    // a page's indent under its header, of a node
constexpr float treeTextInsetShare = 0.28f; // the text's inset, of a node (about the library tree's cell padding)

const juce::String secretBullet = juce::String::charToString((juce::juce_wchar)0x2022);

int rowHeight()
{
    return juce::roundToInt(juce::FontOptions().getHeight() * rowHeightPerFont);
}

int treeRowHeight()
{
    return juce::roundToInt((float)rowHeight() * treeRowPerRow);
}

// The tree's invisible root: the three headers hang from it.
class TreeRoot : public juce::TreeViewItem
{
public:
    bool mightContainSubItems() override { return true; }
    bool canBeSelected() const override { return false; }
};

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

const juce::String noLayoutsText =
    "No speaker layouts on this machine: MAIN and BOOTH are silent. Speakers need a layout of A3 Core's (installed "
    "with a3-core, or saved on its SPEAKERS page) or one of A3 Tunes' own; New... designs one. The phones play.";

constexpr int noCurveId = 1; // the curve box's first item; model i is i + 2
} // namespace

// The folder list: settings.json's roots, one a row.
class SettingsPanel::Roots : public juce::ListBoxModel
{
public:
    Roots(SettingsStore& store, const RowHover& hover) : store(store), hover(hover) {}

    int getNumRows() override { return store.get().libraryRoots.size(); }

    void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected) override
    {
        const auto face = listrow::faceOf(selected, hover.isOn(row));
        g.fillAll(face.ground);
        g.setColour(face.ink);
        g.drawFittedText(text(row), height / 4, 0, width - height / 2, height, juce::Justification::centredLeft, 1);
    }

    juce::String text(int row) const
    {
        const auto& roots = store.get().libraryRoots;
        return juce::isPositiveAndBelow(row, roots.size()) ? roots[row].getFullPathName() : juce::String();
    }

private:
    SettingsStore& store;
    const RowHover& hover;
};

// The words name the page, never a secret: settings.json keeps them (the Server token page is "access").
const std::array<SettingsPanel::PageInfo, SettingsPanel::pageCount>& SettingsPanel::pages()
{
    static const std::array<PageInfo, pageCount> all{{
        {Page::folders, Category::library, "library.folders", "Folders"},
        {Page::discogs, Category::library, "library.discogs", "Discogs"},
        {Page::decks, Category::play, "play.decks", "Decks"},
        {Page::processing, Category::output, "output.processing", "Processing"},
        {Page::ambisonic, Category::output, "output.ambisonic", "Ambisonic"},
        {Page::layouts, Category::output, "output.layouts", "Speaker layouts"},
        {Page::main, Category::output, "output.main", "MAIN"},
        {Page::booth, Category::output, "output.booth", "BOOTH"},
        {Page::phones, Category::output, "output.phones", "PHONES"},
        {Page::server, Category::separation, "separation.server", "Server"},
        {Page::serverToken, Category::separation, "separation.access", "Server token"},
        {Page::models, Category::separation, "separation.models", "Models and cost"},
        {Page::oldPath, Category::separation, "separation.oldpath", "Old path (Modal)"},
    }};
    return all;
}

SettingsPanel::Page SettingsPanel::firstPageOf(Category category)
{
    for (const auto& info : pages())
        if (info.category == category)
            return info.page;
    return Page::folders;
}

juce::String SettingsPanel::categoryName(Category category)
{
    switch (category)
    {
        case Category::library: return "LIBRARY";
        case Category::play: return "PLAY";
        case Category::output: return "OUTPUT";
        case Category::separation: return "SEPARATION";
    }
    return {};
}

// A node of the tree of pages, drawn as the library's tree draws its own: a header in dim capitals, a page in text,
// each on the ground of its state (ListRow.h). A header is not chosen itself: taken, it shows its first page. Every
// action is a "show", so a touch that X delivers twice (touch, then the emulated pointer) does the same thing twice;
// and no group closes (no open/close buttons, no double click), which a doubled tap would undo.
class SettingsPanel::TreeNode : public juce::TreeViewItem
{
public:
    TreeNode(SettingsPanel& owner, std::optional<Page> page, Category category)
        : owner(owner), page(page), category(category),
          text(page ? juce::String(pages()[(size_t)*page].name) : categoryName(category))
    {
        setDrawsInLeftMargin(true); // a row's ground covers its indent too
    }

    bool mightContainSubItems() override { return !page.has_value(); }
    bool canBeSelected() const override { return page.has_value(); }
    juce::String getUniqueName() const override
    {
        return page ? juce::String(pages()[(size_t)*page].word) : categoryName(category);
    }
    int getItemHeight() const override { return treeRowHeight(); }

    void paintItem(juce::Graphics& g, int width, int height) override
    {
        const auto face = listrow::faceOf(isSelected(), owner.hoveredPage.isOn(getRowNumberInTree()));
        g.fillAll(face.ground);
        g.setColour(page ? face.ink : face.sideInk);
        g.setFont(juce::FontOptions());
        const auto inset = juce::roundToInt((float)height * treeTextInsetShare);
        g.drawFittedText(text, juce::Rectangle<int>(0, 0, width, height).withTrimmedLeft(inset),
                         juce::Justification::centredLeft, 1);
    }

    void itemSelectionChanged(bool isNowSelected) override
    {
        if (isNowSelected && page && owner.shownPage() != *page)
            owner.showPage(*page);
    }

    void itemClicked(const juce::MouseEvent&) override
    {
        if (!page)
            owner.showCategory(category);
    }

    void itemDoubleClicked(const juce::MouseEvent&) override {}

private:
    SettingsPanel& owner;
    std::optional<Page> page;
    Category category;
    juce::String text;
};

SettingsPanel::SettingsPanel(SettingsStore& store, TokenPlace place, ZoneOutputs* output, BlockControl* block)
    : store(store), place(std::move(place)), roots(std::make_unique<Roots>(store, hoveredFolder)), output(output), block(block)
{
    for (auto* heading : {&libraryHeading, &discogsHeading, &separationHeading, &serverTokenHeading, &modelsHeading,
                          &oldPathHeading, &processingHeading, &layoutsHeading, &phonesHeading})
    {
        styleHeading(*heading);
        addAndMakeVisible(heading);
    }
    for (auto* caption : {&discogsCaption, &idCaption, &secretCaption, &modelsCaption, &noteLabel, &providerCaption,
                          &endpointCaption, &separationTokenCaption, &costCaption, &startCaption, &hintsCaption,
                          &phonesEqCaption})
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
    for (auto* status : {&tokenLabel, &separationTokenLabel, &endpointStatusLabel, &discogsStatusLabel})
    {
        status->setColour(juce::Label::textColourId, palette::text);
        addAndMakeVisible(status);
    }

    rootList.setModel(roots.get());
    rootList.setColour(juce::ListBox::backgroundColourId, palette::well);
    addAndMakeVisible(rootList);
    addButton.onClick = [this] { pressAddFolder(); };
    removeButton.onClick = [this] { pressRemove(); };
    rescanButton.onClick = [this] { pressRescan(); };
    noticeOkButton.onClick = [this] { pressNoticeOk(); };
    saveEndpointButton.onClick = [this] { pressSaveEndpoint(); };
    saveSeparationTokenButton.onClick = [this] { pressSaveSeparationToken(); };
    checkButton.onClick = [this] { pressCheckConnection(); };
    saveDiscogsButton.onClick = [this] { pressSaveDiscogsToken(); };
    removeDiscogsButton.onClick = [this] { pressRemoveDiscogsToken(); };
    testDiscogsButton.onClick = [this] { pressTestDiscogsToken(); };
    for (auto* button : {&addButton, &removeButton, &rescanButton, &saveTokenButton, &noticeOkButton,
                         &saveEndpointButton, &saveSeparationTokenButton, &checkButton, &saveDiscogsButton,
                         &removeDiscogsButton, &testDiscogsButton})
        addAndMakeVisible(button);

    // Secrets are hidden as they are typed; no field is ever filled from a stored token.
    secretField.setPasswordCharacter(secretBullet[0]);
    separationTokenField.setPasswordCharacter(secretBullet[0]);
    discogsField.setPasswordCharacter(secretBullet[0]);
    for (auto* field : {&idField, &secretField, &endpointField, &separationTokenField, &priceField, &discogsField})
        addAndMakeVisible(field);
    idField.setTextToShowWhenEmpty("paste the token id (ak-...)", palette::textDim);
    secretField.setTextToShowWhenEmpty("paste the token secret (as-...)", palette::textDim);
    separationTokenField.setTextToShowWhenEmpty("paste the token the server was started with", palette::textDim);
    priceField.setTextToShowWhenEmpty("USD per GPU second", palette::textDim);
    discogsField.setTextToShowWhenEmpty("paste your Discogs personal access token", palette::textDim);
    discogsField.onReturnKey = [this] { pressSaveDiscogsToken(); };
    discogsShowToggle.setColour(juce::ToggleButton::textColourId, palette::text);
    discogsShowToggle.setTooltip("Show what is typed in the field; a saved token is never shown");
    discogsShowToggle.onClick = [this] { showDiscogsToken(discogsShowToggle.getToggleState()); };
    addAndMakeVisible(discogsShowToggle);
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
    tooltipsToggle.setColour(juce::ToggleButton::textColourId, palette::text);
    tooltipsToggle.setTooltip("Hover hints on keys and fields");
    tooltipsToggle.onClick = [this] { setShowTooltips(tooltipsToggle.getToggleState()); };
    addAndMakeVisible(tooltipsToggle);
    for (auto* button : {&fullButton, &deckButton})
    {
        button->setClickingTogglesState(true);
        button->setRadioGroupId(modeGroup);
        button->setColour(juce::TextButton::buttonOnColourId, palette::selected);
        addAndMakeVisible(button);
    }
    fullButton.onClick = [this] { choosePreviewMode(PreviewMode::full); };
    deckButton.onClick = [this] { choosePreviewMode(PreviewMode::deck); };

    decksChapter.onLoadLock = [this](bool on) { chooseLoadLock(on); };
    decksChapter.onTimeMode = [this](decktime::Mode mode) { chooseTimeMode(mode); };
    decksChapter.onLimits = [this](const decktime::Limits& limits) { chooseEndLimits(limits); };
    decksChapter.onBendPercent = [this](int percent) { chooseBendPercent(percent); };
    decksChapter.onJumpBeats = [this](int beats) { chooseJumpBeats(beats); };
    addAndMakeVisible(decksChapter);

    ambisonicChapter.onOrder = [this](OutputZone zone, int order) { chooseOrder(zone, order); };
    ambisonicChapter.onWeight = [this](OutputZone zone, DecoderWeight weight) { chooseWeight(zone, weight); };
    ambisonicChapter.onStaticPan = [this](StaticPan pan) { chooseStaticPan(pan); };
    addAndMakeVisible(ambisonicChapter);

    for (auto zone : {OutputZone::main, OutputZone::booth})
    {
        auto& chapter = zoneChapter(zone);
        chapter.onLayout = [this, zone](const juce::File& layout) {
            editZone(zone, [&layout](ZoneSettings& z) { z.layout = layout; },
                     "layout: " + (layout == juce::File() ? juce::String("the default") : a3::zoneVariantName(layout, {})));
        };
        chapter.onOn = [this, zone](bool on) {
            editZone(zone, [on](ZoneSettings& z) { z.on = on; }, on ? "on" : "off: no ports, silent");
        };
        chapter.onSub = [this, zone](bool on) {
            editZone(zone, [on](ZoneSettings& z) { z.sub = on; }, on ? "sub on" : "sub off: the tops full range");
        };
        chapter.onCrossover = [this, zone](float hz) {
            editZone(zone, [hz](ZoneSettings& z) { z.crossoverHz = hz; },
                     hz > 0.0f ? "crossover " + juce::String(juce::roundToInt(hz)) + " Hz" : "crossover: the layout's own");
        };
        addAndMakeVisible(chapter);
    }

    phonesOnToggle.setTooltip("The phones play on their ports; off: no ports");
    phonesOnToggle.onClick = [this] { choosePhonesOn(phonesOnToggle.getToggleState()); };
    addAndMakeVisible(phonesOnToggle);
    phonesEqBox.addItem(headphoneeq::shownName({}), noCurveId);
    const auto& models = headphoneeq::models();
    for (size_t i = 0; i < models.size(); ++i)
        phonesEqBox.addItem(models[i].shown, (int)i + noCurveId + 1);
    phonesEqBox.setTooltip("IEM BinauralDecoder's headphone equalisation for the phones, as A3 Core offers it");
    phonesEqBox.onChange = [this] {
        const auto index = phonesEqBox.getSelectedId() - noCurveId - 1;
        choosePhonesEq(juce::isPositiveAndBelow(index, (int)headphoneeq::models().size())
                           ? headphoneeq::models()[(size_t)index].iemName
                           : juce::String());
    };
    addAndMakeVisible(phonesEqBox);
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
    layoutBox.setTooltip("The layout New..., Edit... and Delete... act on; MAIN and BOOTH choose what plays");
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

    buildTree();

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
    showDiscogsStatus();
    setSize(designedWidth(), naturalHeight());
}

SettingsPanel::~SettingsPanel()
{
    tree.setRootItem(nullptr);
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
    tooltipsToggle.setToggleState(settings.showTooltips, juce::dontSendNotification);
    (settings.previewMode == PreviewMode::deck ? deckButton : fullButton).setToggleState(true, juce::dontSendNotification);
    showDecks();
    showSeparation();
}

void SettingsPanel::showDecks()
{
    const auto& settings = store.get();
    decksChapter.show({settings.loadLock, settings.timeMode, settings.endLimits, settings.bendPercent, settings.jumpBeats});
}

void SettingsPanel::chooseLoadLock(bool on)
{
    store.update([on](Settings& s) { s.loadLock = on; });
    showDecks();
    say(on ? "Load Lock is on: a playing deck keeps its track" : "Load Lock is off: a load replaces a playing track too");
}

void SettingsPanel::chooseTimeMode(decktime::Mode mode)
{
    store.update([mode](Settings& s) { s.timeMode = mode; });
    showDecks();
    say(mode == decktime::Mode::remain ? "The decks show the remaining time large" : "The decks show the elapsed time large");
}

void SettingsPanel::chooseEndLimits(const decktime::Limits& limits)
{
    store.update([&limits](Settings& s) { s.endLimits = limits; });
    showDecks();
    const auto at = [](int seconds) { return seconds > 0 ? "at " + juce::String(seconds) + " s" : juce::String("never"); };
    say("End warning: orange " + at(limits.warningSeconds) + ", blinking " + at(limits.blinkSeconds));
}

void SettingsPanel::chooseBendPercent(int percent)
{
    store.update([percent](Settings& s) { s.bendPercent = percent; });
    showDecks();
    say("The bend keys bend by " + juce::String(percent) + " %");
}

void SettingsPanel::chooseJumpBeats(int beats)
{
    store.update([beats](Settings& s) { s.jumpBeats = beats; });
    showDecks();
    say("BEAT JUMP goes " + juce::String(beats) + (beats == 1 ? " beat" : " beats"));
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

// ---- DISCOGS ----------------------------------------------------------------------------------

void SettingsPanel::enterDiscogsToken(const juce::String& value)
{
    discogsField.setText(value, juce::dontSendNotification);
}

void SettingsPanel::showDiscogsToken(bool shown)
{
    discogsShowToggle.setToggleState(shown, juce::dontSendNotification);
    discogsField.setPasswordCharacter(shown ? 0 : secretBullet[0]);
}

// Where the token is now, as discogs::readToken finds it; the value is read and dropped, never shown.
void SettingsPanel::showDiscogsStatus()
{
    juce::String text;
    if (cleanTokenValue(place.environment["DISCOGS_TOKEN"]).isNotEmpty())
        text = "Token from DISCOGS_TOKEN (it overrides a saved one)";
    else if (!discogs::tokenFile(place.home).exists())
        text = "No token";
    else if (juce::String problem; discogs::readToken({}, place.home, problem))
        text = "Token saved";
    else
        text = "Token invalid or refused: " + problem; // names the file, never its content
    discogsStatusLabel.setText(text, juce::dontSendNotification);
}

void SettingsPanel::pressSaveDiscogsToken()
{
    const auto value = discogsField.getText();
    // The token never stays in the window, saved or not.
    discogsField.clear();
    showDiscogsToken(false);
    if (cleanTokenValue(value).isEmpty())
        return say("Paste the Discogs token first; nothing saved");
    juce::String problem;
    if (!discogs::saveToken(place.home, value, problem))
    {
        showDiscogsStatus();
        return say("Discogs token not saved: " + problem);
    }
    showDiscogsStatus();
    say("Discogs token saved to ~/.config/a3-tunes/discogs.token (readable by you only)");
}

void SettingsPanel::pressRemoveDiscogsToken()
{
    juce::String problem;
    const bool removed = discogs::removeToken(place.home, problem);
    showDiscogsStatus();
    say(removed ? juce::String("Discogs token removed") : "Discogs token not removed: " + problem);
}

void SettingsPanel::pressTestDiscogsToken()
{
    if (discogsTestRunning)
        return;
    juce::String problem;
    const auto token = discogs::readToken(place.environment, place.home, problem);
    if (!token)
        return showDiscogsStatus();
    discogsTestRunning = true;
    testDiscogsButton.setEnabled(false);
    discogsStatusLabel.setText("Asking Discogs ...", juce::dontSendNotification);

    // Up to 20 s (discogs::transportSettings): never on the message thread. The thread owns its copies; the answer comes back
    // through the message queue to a panel that may be gone by then.
    auto makeWeb = place.makeDiscogsWeb;
    juce::Component::SafePointer<SettingsPanel> self(this);
    std::thread([makeWeb, token = *token, self] {
        std::unique_ptr<HttpTransport> web = makeWeb ? makeWeb()
                                                     : std::make_unique<CurlHttpTransport>(discogs::transportSettings());
        const auto check = enrichment::checkDiscogsToken(token, *web);
        const auto reason = juce::String::fromUTF8(check.reason.c_str());
        const auto status = check.outcome == enrichment::TokenCheck::Outcome::works     ? juce::String("Token works")
                            : check.outcome == enrichment::TokenCheck::Outcome::refused ? "Token invalid or refused: " + reason
                                                                                        : "Token not tested: " + reason;
        juce::MessageManager::callAsync([self, status] {
            if (auto* panel = self.getComponent())
                panel->discogsTestFinished(status);
        });
    }).detach();
}

void SettingsPanel::discogsTestFinished(const juce::String& status)
{
    discogsTestRunning = false;
    testDiscogsButton.setEnabled(true);
    discogsStatusLabel.setText(status, juce::dontSendNotification);
}

juce::String SettingsPanel::discogsStatus() const
{
    return discogsStatusLabel.getText();
}

juce::String SettingsPanel::discogsFieldText() const
{
    return discogsField.getText();
}

bool SettingsPanel::discogsFieldHides() const
{
    return discogsField.getPasswordCharacter() != 0;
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


// The chapters as they play: the layouts walked again, each zone's chapter on its settings and its layout,
// the phones' curve, and under them what plays and what could not.
void SettingsPanel::showOutput()
{
    const bool available = output != nullptr;
    const auto& chosen = store.get().output;
    shownLayouts = available ? output->layouts() : std::vector<SpeakerLayout>{};
    showZones();

    const auto* before = shownLayout();
    const auto keep = before != nullptr ? before->directory : layoutPlays(juce::File()) ? juce::File() : juce::File();
    layoutBox.clear(juce::dontSendNotification);
    for (size_t i = 0; i < shownLayouts.size(); ++i)
    {
        layoutBox.addItem(shownLayouts[i].describe(), (int)i + 1);
        if (shownLayouts[i].directory == keep)
            layoutBox.setSelectedId((int)i + 1, juce::dontSendNotification);
    }
    if (layoutBox.getSelectedId() == 0 && !shownLayouts.empty())
        layoutBox.setSelectedId(1, juce::dontSendNotification);
    layoutBox.setEnabled(!shownLayouts.empty());
    newLayoutButton.setEnabled(available);
    editLayoutButton.setEnabled(layoutEditable());
    deleteLayoutButton.setEnabled(layoutDeletable());

    ambisonicChapter.show(chosen, available ? output->busOrder() : ambisonic::highestOrder, available);

    phonesEqBox.setSelectedId(noCurveId, juce::dontSendNotification);
    const auto& models = headphoneeq::models();
    for (size_t i = 0; i < models.size(); ++i)
        if (models[i].iemName == chosen.phonesEq)
            phonesEqBox.setSelectedId((int)i + noCurveId + 1, juce::dontSendNotification);
    phonesEqBox.setEnabled(available);
    phonesOnToggle.setToggleState(chosen.phonesOn, juce::dontSendNotification);
    phonesOnToggle.setEnabled(available);

    juce::String text;
    if (!available)
        text = "The outputs cannot be chosen here.";
    else
        text = (shownLayouts.empty() ? noLayoutsText + "\n" : juce::String()) + "Playing: " + output->summary() + ".";
    const bool refused = available && output->problem().isNotEmpty();
    if (refused)
        text << "\n" << output->problem();
    outputStatusLabel.setText(text, juce::dontSendNotification);
    outputStatusLabel.setColour(juce::Label::textColourId, refused ? palette::selected : palette::text);
}

void SettingsPanel::showZones()
{
    const bool available = output != nullptr;
    const auto& chosen = store.get().output;
    for (const auto zone : {OutputZone::main, OutputZone::booth})
    {
        const auto& settings = zone == OutputZone::booth ? chosen.booth : chosen.main;
        const auto layout = available ? output->layoutFor(zone, chosen) : juce::File();
        ZoneSettings defaults = settings;
        defaults.layout = juce::File();
        const auto defaultLayout = available ? output->layoutFor(zone, OutputSettings{defaults, defaults})
                                             : juce::File();
        juce::String defaultName;
        for (const auto& found : shownLayouts)
            if (found.directory == defaultLayout)
                defaultName = found.name;
        const auto facts = layout == juce::File() ? std::nullopt
                           : zone == OutputZone::booth ? SpeakerDecoder::readBoothFacts(layout)
                                                       : SpeakerDecoder::readFacts(layout);
        zoneChapter(zone).show({shownLayouts, settings, defaultName, facts, available});
    }
}

void SettingsPanel::refreshOutput()
{
    showBlock();
    showOutput();
}

// Played at once and saved: what can be played of it plays, and a zone that cannot keeps what it played
// (ZoneOutputs); the status line says which. Saved either way, as the choice stands for the next start.
void SettingsPanel::applyOutput(const OutputSettings& next, const juce::String& what)
{
    store.update([&next](Settings& s) { s.output = next; });
    const bool played = output != nullptr && output->apply(next);
    showOutput();
    say(played ? what : what + " (saved; the lines above say why it does not play)");
}

void SettingsPanel::editZone(OutputZone zone, const std::function<void(ZoneSettings&)>& edit, const juce::String& what)
{
    if (output == nullptr)
        return say("The outputs cannot be chosen here");
    auto next = store.get().output;
    edit(zone == OutputZone::booth ? next.booth : next.main);
    applyOutput(next, (zone == OutputZone::booth ? "BOOTH " : "MAIN ") + what);
}

void SettingsPanel::chooseOrder(OutputZone zone, int order)
{
    if (!ambisonic::offered(order))
        return say("There is no ambisonic order " + juce::String(order) + " here");
    if (zone != OutputZone::phones)
        return editZone(zone, [order](ZoneSettings& z) { z.order = order; }, ambisonic::orderName(order));
    if (output == nullptr)
        return say("The outputs cannot be chosen here");
    auto next = store.get().output;
    next.phonesOrder = order;
    applyOutput(next, "PHONES " + ambisonic::orderName(order));
}

void SettingsPanel::chooseWeight(OutputZone zone, DecoderWeight weight)
{
    if (zone == OutputZone::phones)
        return say("The phones' binaural decoder has no weight");
    editZone(zone, [weight](ZoneSettings& z) { z.weight = weight; }, "decoder weight: " + AmbisonicChapter::weightName(weight));
}

void SettingsPanel::chooseStaticPan(StaticPan pan)
{
    if (output == nullptr)
        return say("The outputs cannot be chosen here");
    auto next = store.get().output;
    next.staticPan = pan;
    applyOutput(next, "Static Pan: " + AmbisonicChapter::panName(pan));
}

void SettingsPanel::choosePhonesOn(bool on)
{
    if (output == nullptr)
        return say("The outputs cannot be chosen here");
    auto next = store.get().output;
    next.phonesOn = on;
    applyOutput(next, on ? "PHONES on" : "PHONES off: no ports");
}

void SettingsPanel::choosePhonesEq(const juce::String& iemName)
{
    if (output == nullptr)
        return say("The outputs cannot be chosen here");
    if (iemName.isNotEmpty() && !headphoneeq::known(iemName))
        return say("Unknown headphone curve " + iemName);
    auto next = store.get().output;
    next.phonesEq = iemName;
    applyOutput(next, "Headphone curve: " + headphoneeq::shownName(iemName));
}

juce::StringArray SettingsPanel::phonesEqChoices() const
{
    juce::StringArray choices;
    for (int i = 0; i < phonesEqBox.getNumItems(); ++i)
        choices.add(phonesEqBox.getItemText(i));
    return choices;
}

void SettingsPanel::setShowTooltips(bool on)
{
    store.update([on](Settings& s) { s.showTooltips = on; });
    showStore();
    if (onTooltipsChanged)
        onTooltipsChanged();
    say(on ? "Tooltips are on" : "Tooltips are off");
}

juce::String SettingsPanel::shownPhonesEq() const
{
    const auto index = phonesEqBox.getSelectedId() - noCurveId - 1;
    const auto& models = headphoneeq::models();
    return juce::isPositiveAndBelow(index, (int)models.size()) ? models[(size_t)index].iemName : juce::String();
}

bool SettingsPanel::tooltipsShown() const
{
    return tooltipsToggle.getToggleState();
}

bool SettingsPanel::previewOnShown() const
{
    return previewOnToggle.getToggleState();
}

PreviewMode SettingsPanel::shownPreviewMode() const
{
    return deckButton.getToggleState() ? PreviewMode::deck : PreviewMode::full;
}

const SpeakerLayout* SettingsPanel::shownLayout() const
{
    const auto index = layoutBox.getSelectedId() - 1;
    return juce::isPositiveAndBelow(index, (int)shownLayouts.size()) ? &shownLayouts[(size_t)index] : nullptr;
}

bool SettingsPanel::layoutPlays(const juce::File& layout) const
{
    if (output == nullptr || layout == juce::File())
        return false;
    return output->playing(OutputZone::main).directory == layout || output->playing(OutputZone::booth).directory == layout;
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

void SettingsPanel::chooseLayout(int index)
{
    if (!juce::isPositiveAndBelow(index, (int)shownLayouts.size()))
        return;
    layoutBox.setSelectedId(index + 1, juce::dontSendNotification);
    editLayoutButton.setEnabled(layoutEditable());
    deleteLayoutButton.setEnabled(layoutDeletable());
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
    for (size_t i = 0; i < shownLayouts.size(); ++i)
        if (shownLayouts[i].directory == saved)
            chooseLayout((int)i);
    say("Layout saved: " + a3::zoneVariantName(saved, {}));
}

void SettingsPanel::pressDeleteLayout()
{
    const auto* layout = shownLayout();
    if (layout == nullptr)
        return;
    if (!layoutDeletable())
        return say("Only A3 Tunes' own layouts can be deleted; A3 Core's are never touched");
    if (layoutPlays(layout->directory))
        return say(layout->name + " plays now: give MAIN and BOOTH another layout first");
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

// A zone that had it saved goes back to the default (it did not play it, or deleting was refused above).
void SettingsPanel::deleteLayout(const SpeakerLayout& layout)
{
    if (layoutPlays(layout.directory))
        return say(layout.name + " plays now: give MAIN and BOOTH another layout first");
    if (const auto deleted = a3::deleteZoneVariant(layout.directory, output->layoutPlaces().tunes); deleted.failed())
    {
        showOutput();
        return say("Not deleted: " + deleted.getErrorMessage());
    }
    store.update([&layout](Settings& s) {
        for (auto* zone : {&s.output.main, &s.output.booth})
            if (zone->layout == layout.directory)
                zone->layout = juce::File();
    });
    showOutput();
    say("Deleted the layout " + layout.name);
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
    return processingHeading.getBounds().getUnion(outputStatusLabel.getBounds()).expanded(margin, margin / 2)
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

// A page's content top to bottom, one entry per line; resized() places them and naturalHeight()
// adds them up (through lines()), so the two never disagree.
std::vector<SettingsPanel::Line> SettingsPanel::linesOf(Page page)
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
    switch (page)
    {
        case Page::folders:
            all.push_back(one(libraryHeading));
            all.push_back(rows(rootList, listRows));
            all.push_back(gap(margin / 2));
            all.push_back({row, buttonsIn({&addButton, &removeButton, &rescanButton})});
            break;

        case Page::discogs:
            all.push_back(one(discogsHeading));
            all.push_back(captioned(discogsCaption, fieldAndButton(discogsField, discogsShowToggle)));
            all.push_back(gap(margin / 2));
            all.push_back({row, buttonsIn({&saveDiscogsButton, &removeDiscogsButton, &testDiscogsButton})});
            all.push_back(one(discogsStatusLabel));
            break;

        case Page::server:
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
            break;

        case Page::serverToken:
            all.push_back(one(serverTokenHeading));
            all.push_back(one(separationTokenLabel));
            all.push_back(captioned(separationTokenCaption, fieldAndButton(separationTokenField, saveSeparationTokenButton)));
            all.push_back(gap(row / 2));
            all.push_back({row, leftThird(checkButton)});
            all.push_back(rows(checkLabel, checkRows));
            break;

        case Page::models:
            all.push_back(one(modelsHeading));
            all.push_back(captioned(modelsCaption, field(modelsBox)));
            all.push_back(rows(licenceLabel, licenceRows));
            all.push_back(captioned(costCaption, [this, fieldInset, margin](juce::Rectangle<int> r) {
                priceField.setBounds(r.removeFromRight(r.getWidth() / 3).reduced(0, fieldInset));
                r.removeFromRight(margin / 2);
                costModeBox.setBounds(r.reduced(0, fieldInset));
            }));
            all.push_back(rows(costLabel, costRows));
            break;

        case Page::oldPath:
            all.push_back(one(oldPathHeading));
            all.push_back(one(tokenLabel));
            all.push_back(captioned(idCaption, field(idField)));
            all.push_back(captioned(secretCaption, field(secretField)));
            all.push_back({row, rightThird(saveTokenButton)});
            break;

        case Page::processing:
        {
            all.push_back(one(processingHeading));
            all.push_back(captioned(blockCaption, [this, fieldInset](juce::Rectangle<int> r) {
                blockBox.setBounds(r.removeFromLeft(r.getWidth() * 2 / 3).reduced(0, fieldInset));
            }));
            all.push_back(rows(blockStatusLabel, blockStatusRows));
            const auto modeButtons = buttonsIn({&fullButton, &deckButton});
            all.push_back(captioned(startCaption, [this, modeButtons](juce::Rectangle<int> r) {
                previewOnToggle.setBounds(r.removeFromLeft(r.getWidth() / 3));
                modeButtons(r.removeFromLeft(r.getWidth() * 3 / 4));
            }));
            all.push_back(captioned(hintsCaption, [this](juce::Rectangle<int> r) { tooltipsToggle.setBounds(r.removeFromLeft(r.getWidth() * 2 / 3)); }));
            break;
        }

        case Page::decks:
            all.push_back(rows(decksChapter, DecksChapter::rows));
            break;

        case Page::ambisonic:
            all.push_back(rows(ambisonicChapter, AmbisonicChapter::rows));
            break;

        case Page::layouts:
            all.push_back(one(layoutsHeading));
            all.push_back(one(layoutBox));
            all.push_back({row, buttonsIn({&newLayoutButton, &editLayoutButton, &deleteLayoutButton})});
            break;

        case Page::main:
            all.push_back(rows(mainChapter, ZoneChapter::rows));
            break;

        case Page::booth:
            all.push_back(rows(boothChapter, ZoneChapter::rows));
            break;

        case Page::phones:
            all.push_back({row, [this](juce::Rectangle<int> r) {
                               phonesHeading.setBounds(r.removeFromLeft(juce::roundToInt((float)r.getWidth() * captionShare)));
                               phonesOnToggle.setBounds(r);
                           }});
            all.push_back(captioned(phonesEqCaption, field(phonesEqBox)));
            break;
    }
    // Under every OUTPUT page: what plays, and what could not, in plain words.
    if (pages()[(size_t)page].category == Category::output)
    {
        all.push_back(gap(row / 2));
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
    for (auto& line : linesOf(shown))
        all.push_back(std::move(line));
    all.push_back(gap(row / 2));
    all.push_back(one(noteLabel));
    all.push_back(gap(margin));
    return all;
}

void SettingsPanel::buildTree()
{
    tree.setRootItemVisible(false);
    tree.setOpenCloseButtonsVisible(false);
    tree.setDefaultOpenness(true);
    tree.setMultiSelectEnabled(false);
    tree.setIndentSize(juce::roundToInt((float)treeRowHeight() * treeIndentPerRow));
    tree.setColour(juce::TreeView::backgroundColourId, palette::well);
    tree.setTitle("Settings pages");
    treeRoot = std::make_unique<TreeRoot>();
    for (const auto category : {Category::library, Category::play, Category::output, Category::separation})
    {
        auto header = std::make_unique<TreeNode>(*this, std::nullopt, category);
        headerNodes[(size_t)category] = header.get();
        for (const auto& info : pages())
            if (info.category == category)
            {
                auto node = std::make_unique<TreeNode>(*this, info.page, category);
                pageNodes[(size_t)info.page] = node.get();
                header->addSubItem(node.release());
            }
        treeRoot->addSubItem(header.release());
    }
    tree.setRootItem(treeRoot.get());
    for (auto* header : headerNodes)
        header->setOpen(true);

    // The page of the last opening; one this version does not know is the first. Shown, not saved again.
    const auto& word = store.get().settingsPage;
    for (const auto& info : pages())
        if (word == info.word)
            shown = info.page;
    pageNodes[(size_t)shown]->setSelected(true, true, juce::dontSendNotification);
}

juce::TreeViewItem& SettingsPanel::pageItem(Page page)
{
    return *pageNodes[(size_t)page];
}

juce::TreeViewItem& SettingsPanel::categoryItem(Category category)
{
    return *headerNodes[(size_t)category];
}

void SettingsPanel::showPage(Page page)
{
    shown = page;
    auto& node = pageItem(page);
    if (!node.isSelected())
        node.setSelected(true, true, juce::dontSendNotification);
    if (auto* header = node.getParentItem(); header != nullptr && !header->isOpen())
        header->setOpen(true);
    tree.scrollToKeepItemVisible(&node);
    const juce::String word(pages()[(size_t)page].word);
    if (store.get().settingsPage != word)
        store.update([&word](Settings& s) { s.settingsPage = word; });
    naturalHeightChanged();
    if (auto* scroller = findParentComponentOfClass<juce::Viewport>())
        scroller->setViewPosition(0, 0);
}

void SettingsPanel::showCategory(Category category)
{
    showPage(firstPageOf(category));
}

SettingsPanel::Category SettingsPanel::shownCategory() const
{
    return pages()[(size_t)shown].category;
}

int SettingsPanel::designedWidth()
{
    return rowHeight() * panelWidthInRows;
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
    auto area = getLocalBounds().withWidth(std::min(getWidth(), designedWidth())).reduced(margin, 0);
    rootList.setRowHeight(rowHeight());
    if (store.problem().isEmpty())
        storeProblem.setBounds({});
    // The other pages' lines are placed in no height first (a line can sit on several pages: what plays is under
    // every OUTPUT page), then the shown page's: a control is shown where it has room. One rule for every control,
    // no list of them to keep apart.
    for (const auto& info : pages())
        if (info.page != shown)
            for (const auto& line : linesOf(info.page))
                line.place(area.withHeight(0));
    for (const auto& line : lines())
        line.place(area.removeFromTop(line.height));
    for (auto* child : getChildren())
        child->setVisible(!child->getBounds().isEmpty());
    noticeLabel.setVisible(noticeShown() && shown == Page::server);
    noticeOkButton.setVisible(noticeShown() && shown == Page::server);
}

// The page in a vertical scroller: as wide as its side of the window (less the scroll bar when one is
// needed), as tall as the page or the window, whichever is more.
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

// VLC's arrangement: the tree of pages in the left fifth, a hairline, the page in the rest.
class SettingsWindow::Content : public juce::Component
{
public:
    explicit Content(SettingsPanel* panel) : tree(panel->pageTree()), scroller(panel)
    {
        addAndMakeVisible(tree);
        addAndMakeVisible(scroller);
    }

    // The tree is the panel's: it leaves this component before the scroller takes the panel with it.
    ~Content() override { removeChildComponent(&tree); }

    Scroller& pageScroller() { return scroller; }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(palette::panel);
        g.setColour(palette::outline);
        g.fillRect(tree.getRight(), 0, scroller.getX() - tree.getRight(), getHeight());
    }

    void resized() override
    {
        auto area = getLocalBounds();
        tree.setBounds(area.removeFromLeft(juce::roundToInt((float)area.getWidth() * treeShare)));
        area.removeFromLeft(1); // the hairline between the two
        scroller.setBounds(area);
    }

private:
    juce::TreeView& tree;
    Scroller scroller;
};

SettingsWindow::SettingsWindow(SettingsStore& store, TokenPlace place, ZoneOutputs* output, BlockControl* block)
    : juce::DocumentWindow("A3 Tunes Settings", palette::panel, juce::DocumentWindow::closeButton, false)
{
    setUsingNativeTitleBar(true);
    content = new SettingsPanel(store, std::move(place), output, block);
    auto* window = new Content(content);
    // The page keeps its designed width; the tree is a fifth of the whole, so the whole is the page's over four
    // fifths. Never more than the screen holds (1366x768 as much as 1920x1080).
    const auto pageWidth = SettingsPanel::designedWidth() + window->pageScroller().getScrollBarThickness() + 1;
    auto width = juce::roundToInt((float)pageWidth / (1.0f - treeShare));
    auto height = rowHeight() * openingRows;
    if (const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
    {
        width = std::min(width, display->userArea.getWidth() * 9 / 10);
        height = std::min(height, display->userArea.getHeight() * 9 / 10);
    }
    window->setSize(width, height);
    setContentOwned(window, true);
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
