// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "AmbisonicChapter.h"
#include "DecksChapter.h"
#include "RowHover.h"
#include "Settings.h"
#include "SpeakerLayouts.h"
#include "ZoneChapter.h"
#include "ZoneLayout.h"

#include <HttpTransport.h>
#include <SeparationServer.h>

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <memory>
#include <variant>
#include <vector>

// Where the tokens and the server address live and what the environment says of them: the
// program's own, a test's temp home; and how a separation client is made (a test's fake).
struct TokenPlace
{
    juce::File home;                   // empty: nothing can be saved here
    juce::StringPairArray environment; // read for A3SEP_TOKEN and MODAL_TOKEN_ID / MODAL_TOKEN_SECRET
    SeparationClientFactory makeClient; // empty: the real client over libcurl
    // How the Discogs token test reaches Discogs (a test's fake); empty: libcurl.
    std::function<std::unique_ptr<HttpTransport>()> makeDiscogsWeb;
};

// The Settings window's pages, grouped in four categories (LIBRARY, PLAY, OUTPUT, SEPARATION) as a tree on the
// window's left (SettingsWindow); one page is shown at a time, Folders at first, the last one again when the window
// opens again, also after a restart. The panel is the page side: the shown page's controls, the others' hidden.
// What each category's pages hold:
//   LIBRARY     Folders (settings.json owns them): Add folder (an async chooser), Remove, Rescan;
//               Discogs: the personal access token for the metadata lookup, one masked field (Show reveals
//               what is typed), Save / Remove / Test, saved to ~/.config/a3-tunes/discogs.token where
//               `a3tunes enrich` reads it; never shown, never in settings.json. Test asks Discogs once,
//               off the message thread.
//   PLAY        Decks: a DecksChapter: Load Lock, the time a deck shows large, the end warning's two times.
//   SEPARATION  Server: a one-time notice (licences, privacy, cost; acknowledged once, saved); the provider
//               (help texts and cost preset); the server address, saved to separation.endpoint
//               (the file the CLI reads, one rule for http).
//               Server token: one hidden field saved through saveSeparationToken and cleared, never shown,
//               never in settings.json; Check connection (the server's info, asked off the message thread).
//               Models and cost: the model set with its licences; the cost estimate from the cost model.
//               Old path: while prepare's old path (--separator-tool) exists, the Modal token for it.
//   OUTPUT      six pages (plan 2026-12-09: chapters); every choice is applied to the outputs at once
//               (ZoneOutputs) and saved; what plays and what could not is said under each of them in plain words.
//               Processing: the audio block, 64 / 128 / 256 / 512 frames, applied the way A3 Core's
//                 engine sets it on PipeWire (AudioBlock.h), saved once applied, the line under it what
//                 the graph runs; At start: 3D on, FULL | DECK (the transport keys stay; these are defaults).
//               Ambisonic: an AmbisonicChapter: what encoders and decoders must agree on: the order of
//                 MAIN, BOOTH and PHONES (1 to 3), MAIN's and BOOTH's decoder weight (basic / max-rE /
//                 in-phase), Static Pan (SIDES, MONO, FRONT: what no 3D event moves), and to read the bus that makes, SN3D and ACN.
//               Speaker layouts: one box and New... / Edit... / Delete...: IEM's AllRADecoder editor in a
//                 window of its own (LayoutEditor.h), a layout saved among Tunes' own; A3 Core's are only
//                 ever a start, never written, never deleted; a layout a zone plays is not deleted.
//               MAIN and BOOTH: a ZoneChapter each (layout, Subwoofer, Crossover), each zone its own JACK
//                 client with its ports (main_sub, main_top_N; booth_...).
//               PHONES: the headphone curve (IEM BinauralDecoder's 23, or none) on the phones' own client.
//               Routing is PipeWire's: no device, channel or port choice here.
// Every change is saved at once through the store; a store that may not write says so at the top.
// The owner hears about the folders (onRootsChanged, onRescan). A page can be taller than a window
// may be: SettingsWindow scrolls it.
class ZoneOutputs;
class LayoutEditorWindow;

class SettingsPanel : public juce::Component
{
public:
    // `output` null: the OUTPUT section only says it is not available here. `block` null, or not
    // attached to a device: the block says no device is open and cannot be chosen.
    SettingsPanel(SettingsStore&, TokenPlace, ZoneOutputs* output = nullptr, BlockControl* block = nullptr);
    ~SettingsPanel() override;

    enum class Category
    {
        library,
        play,
        output,
        separation
    };
    static constexpr int categoryCount = 4;
    // The pages, a node each in the tree under their category's header, in this order.
    enum class Page
    {
        folders,
        discogs,
        decks,
        processing,
        ambisonic,
        layouts,
        main,
        booth,
        phones,
        server,
        serverToken,
        models,
        oldPath
    };
    static constexpr int pageCount = 13;
    struct PageInfo
    {
        Page page;
        Category category;
        const char* word; // what settings.json keeps ("output.main"); never names a secret
        const char* name; // the tree's node
    };
    // Every page, in the order of Page (and of the tree).
    static const std::array<PageInfo, pageCount>& pages();
    static Page firstPageOf(Category);
    static juce::String categoryName(Category); // the header's text: LIBRARY, PLAY, OUTPUT, SEPARATION

    // The page shown: the tree's node lit, the page alone on the right, scrolled to its top, and kept for the
    // next opening (settings.json, so also after a restart).
    void showPage(Page);
    Page shownPage() const { return shown; }
    // A category's first page (a header taken in the tree does the same).
    void showCategory(Category);
    Category shownCategory() const;
    // The tree of pages: owned here, shown by SettingsWindow left of the page.
    juce::TreeView& pageTree() { return tree; }
    RowHover& pageHover() { return hoveredPage; }
    juce::ListBox& folderList() { return rootList; }
    RowHover& folderHover() { return hoveredFolder; }
    juce::TreeViewItem& pageItem(Page);
    juce::TreeViewItem& categoryItem(Category);

    std::function<void()> onRootsChanged;
    std::function<void()> onRescan;
    std::function<void()> onTooltipsChanged; // the Hints toggle: the one TooltipWindow follows
    // The height the panel needs changed (the notice went, a problem line came).
    std::function<void()> onNaturalHeightChanged;

    // What the controls do, callable from a test; the chooser's result goes to addRoot.
    void pressAddFolder();
    void addRoot(const juce::File&);
    void selectRoot(int row);
    void pressRemove();
    void pressRescan();
    void enterToken(const juce::String& id, const juce::String& secret);
    void pressSaveToken();
    void chooseModels(const juce::String& set);
    void setPreviewOnAtStart(bool);
    void setShowTooltips(bool);
    void choosePreviewMode(PreviewMode);
    void chooseProvider(SeparationProvider);
    void enterEndpoint(const juce::String&);
    void pressSaveEndpoint();
    void enterSeparationToken(const juce::String&);
    void pressSaveSeparationToken();
    void pressCheckConnection(); // returns at once; the answer arrives on the message thread
    void chooseCostMode(CostModel::Mode);
    void enterPrice(const juce::String&); // as typed, then committed (Return or focus lost)
    void pressNoticeOk();
    // DISCOGS: the field as pasted; Show; Save, Remove and Test (Test returns at once, its answer arrives
    // on the message thread).
    void enterDiscogsToken(const juce::String&);
    void showDiscogsToken(bool);
    void pressSaveDiscogsToken();
    void pressRemoveDiscogsToken();
    void pressTestDiscogsToken();
    bool testingDiscogs() const { return discogsTestRunning; }
    // "No token", "Token saved", "Token works", "Token invalid or refused: <reason>", ...; never the value.
    juce::String discogsStatus() const;
    juce::String discogsFieldText() const;
    bool discogsFieldHides() const;
    // OUTPUT: each applied to the outputs at once and saved.
    void chooseOrder(OutputZone, int order);          // 1 to 3
    void chooseWeight(OutputZone, DecoderWeight); // MAIN or BOOTH
    void chooseStaticPan(StaticPan);
    void choosePhonesEq(const juce::String& iemName); // empty: none
    void choosePhonesOn(bool);
    bool phonesOnShown() const { return phonesOnToggle.getToggleState(); }
    // PLAY > Decks: each saved at once; the decks read the settings at their next refresh.
    void chooseLoadLock(bool);
    void chooseTimeMode(decktime::Mode);
    void chooseEndLimits(const decktime::Limits&);
    void chooseBendPercent(int);
    void chooseJumpBeats(int);
    DecksChapter& decksPage() { return decksChapter; }
    AmbisonicChapter& ambisonicPage() { return ambisonicChapter; }
    ZoneChapter& zoneChapter(OutputZone zone) { return zone == OutputZone::booth ? boothChapter : mainChapter; }
    // Speaker layouts: which one Edit... and Delete... act on (in layoutChoices()); it plays nowhere by this.
    void chooseLayout(int index);
    // The audio block (AudioBlock.h): applied to the device at once, saved only when that worked; the
    // box goes back to what was when it did not.
    void chooseBlock(int frames);
    bool blockSelectable() const;
    juce::StringArray blockChoices() const;
    int shownBlock() const;
    // What the device runs now (BlockControl::status), or why the last choice was refused.
    juce::String blockStatus() const;
    // The layouts and what plays walked again (the window is shown again).
    void refreshOutput();
    // The layout editor: a new layout, or the one shown under Speaker layouts as its start.
    void pressNewLayout();
    void pressEditLayout();
    // Asks (confirm) before it deletes the layout shown, one of Tunes' own only.
    void pressDeleteLayout();
    void closeLayoutEditor();
    LayoutEditorWindow* layoutEditor() const { return layoutWindow.get(); }
    bool layoutEditable() const;
    bool layoutDeletable() const;
    // How a question is asked: the question, then the answer (true: go ahead). By default an
    // asynchronous OK/Cancel box; a test answers itself.
    std::function<void(const juce::String& question, std::function<void(bool)> answer)> confirm;

    int rootCount() const;
    juce::String rootText(int row) const;
    juce::String tokenStatus() const;
    juce::String note() const; // the last thing this panel said (saved, refused, not saved)
    juce::String costText() const;
    bool secretFieldHides() const;
    // The texts the fields hold now (a test checks they are cleared after a save).
    juce::String idFieldText() const;
    juce::String secretFieldText() const;

    bool noticeShown() const;
    juce::String endpointFieldText() const;
    juce::String endpointStatus() const;
    juce::String privacyShown() const;
    juce::String separationTokenStatus() const;
    juce::String separationTokenFieldText() const;
    bool separationTokenFieldHides() const;
    bool checking() const { return checkRunning; }
    juce::String checkText() const;
    juce::String licenceText() const;
    juce::StringArray modelSetChoices() const;
    juce::String priceFieldText() const;
    bool priceFieldEnabled() const;
    juce::StringArray layoutChoices() const;
    juce::String outputStatus() const;
    juce::StringArray phonesEqChoices() const;
    juce::String shownPhonesEq() const; // IEM's name; empty: none
    bool previewOnShown() const;
    bool tooltipsShown() const;
    PreviewMode shownPreviewMode() const;
    // The Processing page, its heading to the status line (for its pictures).
    juce::Rectangle<int> outputArea() const;
    // The width the page is designed for: a wider window adds room beside it, not wider fields.
    static int designedWidth();
    // The height the content needs at the panel's width (rows, not the window, decide it).
    int naturalHeight();

    void refreshTokenStatus();
    void paint(juce::Graphics&) override;
    void resized() override;

private:
    class Roots;
    class TreeNode;
    struct Line
    {
        int height = 0;
        std::function<void(juce::Rectangle<int>)> place;
    };
    // The content shown: the store's problem, the shown page's lines, the note line.
    std::vector<Line> lines();
    std::vector<Line> linesOf(Page);
    void buildTree();
    void say(const juce::String&);
    void showStore();
    void showSeparation();
    void showEndpoint(const juce::String& status);
    void showDiscogsStatus();
    void discogsTestFinished(const juce::String& status);
    void checkFinished(const juce::String& endpoint, const juce::String& token,
                       const std::variant<ServiceInfo, ServiceError>& answer);
    void naturalHeightChanged();
    void showOutput();
    void showZones();
    void showBlock();
    void showDecks();
    void applyOutput(const OutputSettings&, const juce::String& what);
    void editZone(OutputZone, const std::function<void(ZoneSettings&)>& edit, const juce::String& what);
    const SpeakerLayout* shownLayout() const; // the one the layout box shows; null when none
    bool layoutPlays(const juce::File& layout) const;
    void openLayoutEditor(const SpeakerLayout* start);
    void layoutSaved(const juce::File& saved, bool replaced);
    void deleteLayout(const SpeakerLayout&);

    SettingsStore& store;
    TokenPlace place;
    std::unique_ptr<Roots> roots;
    std::unique_ptr<juce::FileChooser> chooser;

    juce::Label storeProblem, noteLabel;
    juce::Label libraryHeading{{}, "FOLDERS"}, separationHeading{{}, "SERVER"}, serverTokenHeading{{}, "SERVER TOKEN"},
        modelsHeading{{}, "MODELS AND COST"};
    juce::ListBox rootList;
    RowHover hoveredFolder{rootList};
    juce::TextButton addButton{"Add folder..."}, removeButton{"Remove"}, rescanButton{"Rescan"};
    juce::Label discogsHeading{{}, "DISCOGS"}, discogsCaption{{}, "Token"}, discogsStatusLabel;
    juce::TextEditor discogsField;
    juce::ToggleButton discogsShowToggle{"Show"};
    juce::TextButton saveDiscogsButton{"Save token"}, removeDiscogsButton{"Remove token"},
        testDiscogsButton{"Test token"};
    bool discogsTestRunning = false;
    juce::Label noticeLabel;
    juce::TextButton noticeOkButton{"OK, understood"};
    juce::Label providerCaption{{}, "Server runs on"}, endpointCaption{{}, "Server address"}, endpointStatusLabel,
        privacyLabel, separationTokenLabel, separationTokenCaption{{}, "Server token"}, checkLabel;
    juce::ComboBox providerBox;
    juce::TextEditor endpointField, separationTokenField;
    juce::TextButton saveEndpointButton{"Save"}, saveSeparationTokenButton{"Save token"},
        checkButton{"Check connection"};
    juce::Label modelsCaption{{}, "Model set"}, licenceLabel, costCaption{{}, "Cost estimate"}, costLabel;
    juce::ComboBox modelsBox, costModeBox;
    juce::TextEditor priceField;
    juce::String storedEndpoint; // what separation.endpoint holds; empty when none is set
    bool checkRunning = false;
    juce::Label oldPathHeading{{}, "OLD PATH: MODAL TOKEN (a3tunes prepare --separator-tool only)"};
    juce::Label tokenLabel, idCaption{{}, "Token id"}, secretCaption{{}, "Token secret"};
    juce::TextEditor idField, secretField;
    juce::TextButton saveTokenButton{"Save token"};
    ZoneOutputs* output = nullptr;
    BlockControl* block = nullptr;
    juce::Label processingHeading{{}, "PROCESSING"}, blockCaption{{}, "Block"}, blockStatusLabel,
        startCaption{{}, "At start"};
    juce::ComboBox blockBox;
    juce::TimedCallback blockTicker{[this] {
        showBlock();
        showDecks(); // a deck's time was tapped: the page follows
    }};
    juce::ToggleButton previewOnToggle{"3D on"};
    juce::ToggleButton tooltipsToggle{"Show tooltips"};
    juce::Label hintsCaption{{}, "Hints"};
    juce::TextButton fullButton{"FULL"}, deckButton{"DECK"};
    juce::Label layoutsHeading{{}, "SPEAKER LAYOUTS"};
    std::vector<SpeakerLayout> shownLayouts;
    juce::ComboBox layoutBox;
    juce::TextButton newLayoutButton{"New..."}, editLayoutButton{"Edit..."}, deleteLayoutButton{"Delete..."};
    std::unique_ptr<LayoutEditorWindow> layoutWindow;
    DecksChapter decksChapter;
    AmbisonicChapter ambisonicChapter;
    ZoneChapter mainChapter{"MAIN"}, boothChapter{"BOOTH"};
    juce::Label phonesHeading{{}, "PHONES"}, phonesEqCaption{{}, "Headphone curve"}, outputStatusLabel;
    juce::ToggleButton phonesOnToggle{"On"};
    juce::ComboBox phonesEqBox;
    juce::TreeView tree;
    RowHover hoveredPage{tree};
    std::unique_ptr<juce::TreeViewItem> treeRoot; // the destructor takes it out of the tree first
    std::array<TreeNode*, categoryCount> headerNodes{};
    std::array<TreeNode*, pageCount> pageNodes{};
    Page shown = Page::folders;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SettingsPanel)
};

// The non-modal window around the panel, one per main window; closing hides it. Its content is VLC's: the tree of
// pages in the left fifth, the shown page right of it, scrolled on its own when it is taller than the window.
class SettingsWindow : public juce::DocumentWindow
{
public:
    SettingsWindow(SettingsStore&, TokenPlace, ZoneOutputs* output = nullptr, BlockControl* block = nullptr);
    SettingsPanel& panel() { return *content; }
    void closeButtonPressed() override;

private:
    class Scroller;
    class Content;
    SettingsPanel* content = nullptr; // owned by the scroller, which the window's content owns

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SettingsWindow)
};
