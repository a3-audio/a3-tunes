// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Settings.h"
#include "SpeakerLayouts.h"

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
};

// The Settings window's content in four categories, a key each across the top (LIBRARY, OUTPUT,
// SEPARATION, PLAYBACK); one is shown at a time, LIBRARY at first, the last one again when the window
// opens again. What each holds:
//   LIBRARY     the folders (settings.json owns them): Add folder (an async chooser), Remove, Rescan
//   SEPARATION  a one-time notice (licences, privacy, cost; acknowledged once, saved); the provider
//               (help texts and cost preset); the server address, saved to separation.endpoint
//               (the file the CLI reads, one rule for http); the server token, one hidden field
//               saved through saveSeparationToken and cleared, never shown, never in settings.json;
//               Check connection (the server's info, asked off the message thread); the model set
//               with its licences; the cost estimate from the cost model; and, while prepare's old
//               path (--separator-tool) exists, the Modal token for it.
//   PLAYBACK    PREVIEW: 3D on at start, FULL | DECK at start (the transport keys stay; these are
//               defaults); and the Block (below, under OUTPUT's description).
//   OUTPUT      where the preview is heard: Phones (binaural) | Speakers, and the speaker layout
//               (a3-core's and Tunes' own, SpeakerLayouts.h). A choice is played at once
//               (SpeakerOutput) and saved only when it plays; one that cannot be played is said in
//               plain words and nothing changes. Without layouts it says so and Speakers is greyed.
//               The buttons show what plays, not what was asked for. While the speakers play on JACK
//               ports of their own, one row per output (named as the Core names its ports) with the
//               playback port it is linked to: by default output n on the graph's playback port n;
//               a choice links at once and is saved (the default is not: it follows the card). A
//               saved port that is not in the graph now stays chosen and is shown as missing.
//               Booth: the mix before MAIN on outputs of its own (SpeakerOutput.h), beside the phones or
//               the speakers; its layout (the default: the speaker layout's own booth as A3 Core, beside
//               the phones Main's pair; or any layout, decoded by a second decoder) with Edit... (the layout
//               editor on it), and its first channel (right after Main's, or a channel of its own).
//               Played at once while the Booth is on and saved when they play; while it is off only
//               remembered.
//               New layout... / Edit layout... open IEM's AllRADecoder editor in a window of its own
//               (LayoutEditor.h): a layout is designed there and saved among Tunes' own; A3 Core's
//               are only ever a start, never written. Delete layout... removes one of Tunes' own
//               after asking, naming its folder; A3 Core's and the one playing are never deleted.
//               Block: the audio block, 64 / 128 / 256 / 512 frames (64 marked over budget with two
//               decks), applied at once the way A3 Core's engine sets it on PipeWire (AudioBlock.h) and
//               saved once applied; the line under it is what the device runs, read twice a second,
//               or why the choice was refused.
// Every change is saved at once through the store; a store that may not write says so at the top.
// The owner hears about the folders (onRootsChanged, onRescan). The panel is taller than a window
// may be: SettingsWindow scrolls it.
class SpeakerOutput;
class LayoutEditorWindow;

class SettingsPanel : public juce::Component
{
public:
    // `output` null: the OUTPUT section only says it is not available here. `block` null, or not
    // attached to a device: the block says no device is open and cannot be chosen.
    SettingsPanel(SettingsStore&, TokenPlace, SpeakerOutput* output = nullptr, BlockControl* block = nullptr);
    ~SettingsPanel() override;

    enum class Category
    {
        library,
        output,
        separation,
        playback
    };
    static constexpr int categoryCount = 4;
    // The category shown (a key each across the top); the panel keeps it while the window is closed.
    void showCategory(Category);
    Category shownCategory() const { return shown; }
    juce::Button& categoryKey(Category category) { return *categoryKeys[(size_t)category]; }

    std::function<void()> onRootsChanged;
    std::function<void()> onRescan;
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
    void chooseOutput(OutputKind);
    // The Booth beside the phones (OutputSettings::booth): played first, saved only when it plays.
    void chooseBooth(bool on);
    bool boothShown() const;
    bool boothSelectable() const;
    // The Booth's layout (OutputSettings::boothLayout): index 0 is the default, then boothLayouts() in order;
    // its first channel: 0 right after Main's, else 1..n. Played at once while the Booth is on and saved
    // when they play; while it is off only remembered.
    void chooseBoothLayout(int index);
    void chooseBoothChannel(int channel);
    juce::StringArray boothLayoutChoices() const;
    juce::StringArray boothChannelChoices() const;
    int shownBoothLayout() const; // in boothLayoutChoices()
    int shownBoothChannel() const; // 0: right after Main's
    // Edit... beside the booth layout: the layout editor on it (never on the default).
    void pressEditBoothLayout();
    bool boothLayoutEditable() const;
    void chooseLayout(int index); // in layoutChoices()
    void choosePort(int row, const juce::String& peer); // in portRows(); empty: not linked
    // The audio block (AudioBlock.h): applied to the device at once, saved only when that worked; the
    // box goes back to what was when it did not.
    void chooseBlock(int frames);
    bool blockSelectable() const;
    juce::StringArray blockChoices() const;
    int shownBlock() const;
    // What the device runs now (BlockControl::status), or why the last choice was refused.
    juce::String blockStatus() const;
    // The playback ports walked again (the window is shown again: a card may have come or gone).
    void refreshOutput();
    // The layout editor: a new layout, or the one shown under Speaker layout as its start.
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
    OutputKind shownOutput() const;
    bool speakersSelectable() const;
    juce::StringArray layoutChoices() const;
    juce::String outputStatus() const;
    // The speakers' ports, a row each; empty unless they play on ports of their own.
    juce::StringArray portRows() const;
    // A row's choices as shown: "(not linked)", the playback ports, a chosen one not there now.
    juce::StringArray portChoices(int row) const;
    juce::String chosenPort(int row) const; // empty: not linked
    bool portsSelectable() const;
    std::vector<juce::ComboBox*> portBoxes() const;
    // The OUTPUT category, heading to its status lines (for its pictures).
    juce::Rectangle<int> outputArea() const;
    // The height the content needs at the panel's width (rows, not the window, decide it).
    int naturalHeight();

    void refreshTokenStatus();
    void paint(juce::Graphics&) override;
    void resized() override;

private:
    class Roots;
    struct Line
    {
        int height = 0;
        std::function<void(juce::Rectangle<int>)> place;
    };
    // The content shown: the category keys, the shown category's lines, the note line.
    std::vector<Line> lines();
    std::vector<Line> linesOf(Category);
    void say(const juce::String&);
    void showStore();
    void showSeparation();
    void showEndpoint(const juce::String& status);
    void checkFinished(const juce::String& endpoint, const juce::String& token,
                       const std::variant<ServiceInfo, ServiceError>& answer);
    void naturalHeightChanged();
    void showOutput();
    void showPorts();
    void showBlock();
    bool applyOutput(const OutputSettings&);
    const SpeakerLayout* shownLayout() const; // the one the layout box shows; null when none
    const SpeakerLayout* shownBoothLayoutEntry() const; // the booth layout box's; null for the default
    void showBooth();
    bool applyBooth(const OutputSettings& next, const juce::String& what);
    void openLayoutEditor(const SpeakerLayout* start);
    void layoutSaved(const juce::File& saved, bool replaced);
    void deleteLayout(const SpeakerLayout&);

    SettingsStore& store;
    TokenPlace place;
    std::unique_ptr<Roots> roots;
    std::unique_ptr<juce::FileChooser> chooser;

    juce::Label storeProblem, noteLabel;
    juce::Label libraryHeading{{}, "LIBRARY"}, separationHeading{{}, "SEPARATION"}, previewHeading{{}, "PREVIEW"};
    juce::ListBox rootList;
    juce::TextButton addButton{"Add folder..."}, removeButton{"Remove"}, rescanButton{"Rescan"};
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
    juce::ToggleButton previewOnToggle{"3D preview on at start"};
    juce::Label modeCaption{{}, "Preview mode at start"};
    juce::TextButton fullButton{"FULL"}, deckButton{"DECK"};
    SpeakerOutput* output = nullptr;
    BlockControl* block = nullptr;
    juce::Label blockCaption{{}, "Block"}, blockStatusLabel;
    juce::ComboBox blockBox;
    juce::TimedCallback blockTicker{[this] { showBlock(); }};
    std::vector<SpeakerLayout> shownLayouts;
    juce::Label outputHeading{{}, "OUTPUT"}, outputCaption{{}, "Heard on"}, layoutCaption{{}, "Speaker layout"},
        outputStatusLabel;
    juce::TextButton phonesButton{"Phones (binaural)"}, speakersButton{"Speakers"};
    juce::ToggleButton boothToggle{"Booth: the mix before MAIN, at BOOTH, on outputs of its own"};
    juce::Label boothLayoutCaption{{}, "Booth layout"}, boothChannelCaption{{}, "Booth channels"};
    juce::ComboBox boothLayoutBox, boothChannelBox;
    juce::TextButton editBoothLayoutButton{"Edit..."};
    std::vector<SpeakerLayout> shownBoothLayouts;
    juce::ComboBox layoutBox;
    juce::TextButton newLayoutButton{"New layout..."}, editLayoutButton{"Edit layout..."},
        deleteLayoutButton{"Delete layout..."};
    std::unique_ptr<LayoutEditorWindow> layoutWindow;
    struct PortRow
    {
        std::unique_ptr<juce::Label> caption;
        std::unique_ptr<juce::ComboBox> box;
        juce::StringArray peers; // the peer of the box's item id 2, 3, ...; id 1 is "(not linked)"
    };
    std::vector<PortRow> ports;
    juce::TextButton libraryKey{"LIBRARY"}, outputKey{"OUTPUT"}, separationKey{"SEPARATION"}, playbackKey{"PLAYBACK"};
    std::array<juce::TextButton*, categoryCount> categoryKeys{&libraryKey, &outputKey, &separationKey, &playbackKey};
    Category shown = Category::library;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SettingsPanel)
};

// The non-modal window around the panel, one per main window; closing hides it.
class SettingsWindow : public juce::DocumentWindow
{
public:
    SettingsWindow(SettingsStore&, TokenPlace, SpeakerOutput* output = nullptr, BlockControl* block = nullptr);
    SettingsPanel& panel() { return *content; }
    void closeButtonPressed() override;

private:
    class Scroller;
    SettingsPanel* content = nullptr; // owned by the scroller, which the window owns

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SettingsWindow)
};
