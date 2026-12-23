// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "EditPage.h"
#include "NewA3mkvJob.h"
#include "TrackEdit.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <vector>

// NEW a3mkv, the STEM page's dialog over the page (the app's overlay: a scrim, one box in the panel's colour, keys in
// the editor's look). Four finished stems, and optionally the mix, become one new set in a library folder:
// - STEMS: a row a stem, its number in the colour of its index, a label field (the stem file's own name until the user
//   types one: what the four are is the user's to say), the file and CHOOSE; FOLDER takes a folder holding exactly
//   four audio files (path order);
// - ORIGINAL: the mix, optional (CHOOSE, CLEAR); its tags fill the fields that are still empty, its name the title;
// - TRACK: the same fields as the STEM page's TRACK grid (trackedit::fields, TrackEdit's checks), scrolled when the
//   box is too short;
// - INTO: the library folder (the first one at first; CHOOSE) and the file name, "<Artist> - <Title>.a3mkv";
// - a status line, CANCEL and CREATE (live only with the four stems).
// CREATE runs newa3mkv::create as a job (NewA3mkvJob); its lines show on the status line, CANCEL stops it. A refusal
// stays in the dialog; a set made closes it and goes to the owner (onCreated). Every size is a share of the line.
class NewA3mkvDialog : public juce::Component
{
public:
    NewA3mkvDialog();
    ~NewA3mkvDialog() override;

    void setLineHeight(int);
    // The library's folders: the first is the target until another is chosen.
    void setLibraryFolders(const juce::Array<juce::File>&);

    // A fresh form (the chosen folder stays).
    void open();
    void close();
    bool isOpen() const { return isVisible(); }

    // What the choosers do.
    void setStem(int stem, const juce::File&);
    void setOriginal(const juce::File&);
    void setFolder(const juce::File&);
    void takeFolderOfStems(const juce::File& folder);

    void typeLabel(int stem, const juce::String&);
    void typeInto(trackedit::Field, const juce::String&);

    newa3mkv::Request request() const;
    void create();
    // CANCEL: a running write is cancelled; else the dialog closes.
    void cancel();
    bool busy() const { return job.busy(); }

    juce::TextEditor& labelField(int stem) { return *stems[(size_t)stem].label; }
    juce::TextEditor& field(trackedit::Field);
    juce::TextButton& createKey() { return createButton; }
    juce::TextButton& cancelKey() { return cancelButton; }
    juce::TextButton& stemKey(int stem) { return *stems[(size_t)stem].choose; }
    juce::String statusText() const { return status; }
    juce::String fileNameText() const;
    juce::Rectangle<int> dialogArea() const { return box; }
    juce::Rectangle<int> stemNumberArea(int stem) const { return stems[(size_t)stem].number; }

    // A set was made: its file and what to say ("Created x.a3mkv. Run ANALYZE ...").
    std::function<void(const juce::File& created, const juce::String& message)> onCreated;
    // Every line the dialog says goes to the window's status line too.
    std::function<void(const juce::String&)> onStatus;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    struct StemRow
    {
        juce::File file;
        juce::String defaultLabel; // what the label field was filled with; a field still holding it follows the file
        std::unique_ptr<juce::TextEditor> label;
        std::unique_ptr<juce::TextButton> choose;
        juce::Rectangle<int> row, number, name;
    };
    struct Cell
    {
        trackedit::Field field;
        juce::Rectangle<int> caption;
        std::unique_ptr<juce::TextEditor> editor;
    };
    class Fields;

    juce::TextButton& makeKey(juce::TextButton&, const juce::String& text, std::function<void()> action);
    void makeStemRows();
    void makeCells();
    void commit(Cell&);
    void fillDefault(trackedit::Field, const juce::String& value);
    void say(const juce::String&);
    void showKeys();
    void chooseFile(const juce::String& title, std::function<void(const juce::File&)> take);
    void chooseFolder(const juce::String& title, std::function<void(const juce::File&)> take);
    void finished(const newa3mkv::Result&);
    void layoutLeft(juce::Rectangle<int> area);
    void layoutCells(int width);
    void paintLeft(juce::Graphics&) const;

    int line = 24;
    TrackEdit edit;
    std::map<trackedit::Field, juce::String> defaults; // what a field was filled with, not typed
    std::array<StemRow, a3t::numStems> stems;
    juce::File original, folder;
    juce::String status;

    editpage::KeyLook look;
    juce::TextButton stemsFolderButton, originalButton, clearOriginalButton, folderButton, cancelButton, createButton;
    std::vector<Cell> cells;
    std::unique_ptr<Fields> fieldsContent;
    juce::Viewport fieldsView;
    std::unique_ptr<juce::FileChooser> chooser;
    NewA3mkvJob job;

    // Painted areas.
    juce::Rectangle<int> box, head, stemsCaption, originalCaption, originalName, intoCaption, intoName, trackCaption,
        statusArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NewA3mkvDialog)
};
