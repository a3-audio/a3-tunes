// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Settings.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>

// Where the token lives and what the environment says of it: the program's own, a test's temp home.
struct TokenPlace
{
    juce::File home;                   // empty: no token can be saved here
    juce::StringPairArray environment; // read for MODAL_TOKEN_ID / MODAL_TOKEN_SECRET
};

// The Settings window's content, three sections:
//   LIBRARY     the folders (settings.json owns them): Add folder (an async chooser), Remove, Rescan
//   SEPARATION  the Modal token: where it is found, two fields to paste id and secret (the secret
//               hidden), saved through saveToken and cleared; never shown, never in settings.json,
//               never on a status line. The model set prepare takes, with the cost per minute.
//   PREVIEW     3D on at start, FULL | DECK at start (the transport keys stay; these are defaults).
// Every change is saved at once through the store; a store that may not write says so at the top.
// The owner hears about the folders (onRootsChanged, onRescan).
class SettingsPanel : public juce::Component
{
public:
    SettingsPanel(SettingsStore&, TokenPlace);
    ~SettingsPanel() override;

    std::function<void()> onRootsChanged;
    std::function<void()> onRescan;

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

    int rootCount() const;
    juce::String rootText(int row) const;
    juce::String tokenStatus() const;
    juce::String note() const; // the last thing this panel said (saved, refused, not saved)
    juce::String costText() const;
    bool secretFieldHides() const;
    // The texts the fields hold now (a test checks they are cleared after a save).
    juce::String idFieldText() const;
    juce::String secretFieldText() const;

    void refreshTokenStatus();
    void paint(juce::Graphics&) override;
    void resized() override;

private:
    class Roots;
    void say(const juce::String&);
    void showStore();
    void showCost();

    SettingsStore& store;
    TokenPlace place;
    std::unique_ptr<Roots> roots;
    std::unique_ptr<juce::FileChooser> chooser;

    juce::Label storeProblem, noteLabel;
    juce::Label libraryHeading{{}, "LIBRARY"}, separationHeading{{}, "SEPARATION"}, previewHeading{{}, "PREVIEW"};
    juce::ListBox rootList;
    juce::TextButton addButton{"Add folder..."}, removeButton{"Remove"}, rescanButton{"Rescan"};
    juce::Label tokenLabel, idCaption{{}, "Token id"}, secretCaption{{}, "Token secret"};
    juce::TextEditor idField, secretField;
    juce::TextButton saveTokenButton{"Save token"};
    juce::Label modelsCaption{{}, "Model set"}, costLabel;
    juce::ComboBox modelsBox;
    juce::ToggleButton previewOnToggle{"3D preview on at start"};
    juce::Label modeCaption{{}, "Preview mode at start"};
    juce::TextButton fullButton{"FULL"}, deckButton{"DECK"};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SettingsPanel)
};

// The non-modal window around the panel, one per main window; closing hides it.
class SettingsWindow : public juce::DocumentWindow
{
public:
    SettingsWindow(SettingsStore&, TokenPlace);
    SettingsPanel& panel() { return *content; }
    void closeButtonPressed() override;

private:
    SettingsPanel* content = nullptr; // owned by the window

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SettingsWindow)
};
