// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "NewA3mkvDialog.h"

#include "DropPlan.h"
#include "ListRow.h"
#include "Palette.h"

#include <InputAudio.h>

#include <algorithm>

using trackedit::Field;

namespace
{
// Shares of the window's line (the TagEditor's dialog and the STEM page's grid).
constexpr float marginLines = 1.0f;     // around the box, over the page
constexpr float padLines = 0.6f;
constexpr float gapLines = 0.38f;
constexpr float headLines = 1.5f;
constexpr float captionLines = 1.1f;
constexpr float rowLines = 1.5f;        // a stem's row, the original's, the folder's
constexpr float keyLines = 1.9f;        // CANCEL and CREATE
constexpr float numberLines = 1.2f;
constexpr float chooseKeyLines = 4.6f, wideKeyLines = 6.5f;
constexpr float labelShare = 0.38f;     // of a stem row, after its number
constexpr float leftShare = 0.5f;       // the stems' column, of the box's width
constexpr float fieldLines = 1.3f, fieldGapLines = 0.3f, captionWidthLines = 3.85f, fieldColumnGapLines = 0.7f;
constexpr float titleFontLines = 0.75f, captionFontLines = 0.44f, textFontLines = 0.55f, smallFontLines = 0.42f,
                numberFontLines = 0.62f, letterLines = 0.5f;
constexpr float cornerLines = 0.33f, outlineLines = 0.08f;
constexpr float scrimAlpha = 0.72f;

int lines(int line, float count)
{
    return juce::roundToInt((float)line * count);
}

juce::FontOptions fontOf(int line, float count, bool bold = false)
{
    return juce::FontOptions((float)line * count, bold ? juce::Font::bold : juce::Font::plain);
}

void styleEditor(juce::TextEditor& editor)
{
    editor.setColour(juce::TextEditor::backgroundColourId, palette::background);
    editor.setColour(juce::TextEditor::outlineColourId, palette::outline);
    editor.setColour(juce::TextEditor::focusedOutlineColourId, palette::selected);
    editor.setColour(juce::TextEditor::textColourId, palette::text);
    editor.setColour(juce::TextEditor::highlightColourId, palette::outline);
    editor.setSelectAllWhenFocused(true);
    editor.setJustification(juce::Justification::centredLeft);
}

void styleKey(juce::TextButton& key, juce::Colour face, juce::Colour text)
{
    key.setColour(juce::TextButton::buttonColourId, face);
    key.setColour(juce::TextButton::textColourOffId, text);
}

juce::String nameOrNone(const juce::File& file, const juce::String& none)
{
    return file != juce::File() ? file.getFileName() : none;
}

juce::String audioPattern()
{
    return "*." + juce::StringArray::fromTokens(inputAudioExtensions, ";", {}).joinIntoString(";*.");
}

// What `text` would show for each field of a track holding `track`: TrackEdit's own words, so the dialog fills a
// field exactly as the grid shows it.
juce::String textOf(const a3t::TrackInfo& track, Field field)
{
    a3t::A3tData data;
    data.track = track;
    return TrackEdit(data).text(field);
}
} // namespace

// The TRACK fields' content inside the viewport: their editors, and the captions painted beside them.
class NewA3mkvDialog::Fields : public juce::Component
{
public:
    explicit Fields(NewA3mkvDialog& o) : owner(o) {}
    void paint(juce::Graphics& g) override
    {
        g.setFont(fontOf(owner.line, smallFontLines));
        g.setColour(palette::textDim);
        for (const auto& cell : owner.cells)
            g.drawText(trackedit::info(cell.field).name, cell.caption, juce::Justification::centredLeft, true);
    }

private:
    NewA3mkvDialog& owner;
};

// ---- Building -------------------------------------------------------------------------------------------------

NewA3mkvDialog::NewA3mkvDialog() : fieldsContent(std::make_unique<Fields>(*this))
{
    setVisible(false);
    setInterceptsMouseClicks(true, true); // the page under the scrim takes nothing
    makeStemRows();
    makeKey(stemsFolderButton, "FOLDER", [this] {
        chooseFolder("A folder holding the four stems", [this](const juce::File& f) { takeFolderOfStems(f); });
    });
    stemsFolderButton.setTooltip("A folder holding exactly four audio files: they fill the rows in path order");
    makeKey(originalButton, "CHOOSE", [this] {
        chooseFile("The mix (original), optional", [this](const juce::File& f) { setOriginal(f); });
    });
    makeKey(clearOriginalButton, "CLEAR", [this] { setOriginal({}); });
    makeKey(folderButton, "CHOOSE", [this] {
        chooseFolder("The library folder the set goes into", [this](const juce::File& f) { setFolder(f); });
    });
    makeKey(cancelButton, "CANCEL", [this] { cancel(); });
    makeKey(createButton, "CREATE", [this] { create(); });
    styleKey(createButton, palette::selected, palette::background);

    makeCells();
    fieldsView.setViewedComponent(fieldsContent.get(), false);
    fieldsView.setScrollBarsShown(true, false);
    addAndMakeVisible(fieldsView);

    job.onProgress = [this](const juce::String& line) { say(line); };
    job.onFinished = [this](const newa3mkv::Result& result) { finished(result); };
    showKeys();
}

NewA3mkvDialog::~NewA3mkvDialog()
{
    for (auto& row : stems)
        row.choose->setLookAndFeel(nullptr);
    for (auto* key : {&stemsFolderButton, &originalButton, &clearOriginalButton, &folderButton, &cancelButton, &createButton})
        key->setLookAndFeel(nullptr);
}

juce::TextButton& NewA3mkvDialog::makeKey(juce::TextButton& key, const juce::String& text, std::function<void()> action)
{
    key.setButtonText(text);
    key.setWantsKeyboardFocus(false);
    key.setLookAndFeel(&look);
    styleKey(key, palette::key, palette::text);
    key.onClick = std::move(action);
    addAndMakeVisible(key);
    return key;
}

void NewA3mkvDialog::makeStemRows()
{
    for (int s = 0; s < a3t::numStems; ++s)
    {
        auto& row = stems[(size_t)s];
        row.label = std::make_unique<juce::TextEditor>("label " + juce::String(s + 1));
        styleEditor(*row.label);
        row.label->setTextToShowWhenEmpty("no label", palette::textDim);
        addAndMakeVisible(*row.label);
        row.choose = std::make_unique<juce::TextButton>();
        makeKey(*row.choose, "CHOOSE", [this, s] {
            chooseFile("Stem " + juce::String(s + 1), [this, s](const juce::File& f) { setStem(s, f); });
        });
    }
}

void NewA3mkvDialog::makeCells()
{
    for (const auto& info : trackedit::fields())
    {
        Cell cell{info.field, {}, std::make_unique<juce::TextEditor>(info.name)};
        styleEditor(*cell.editor);
        fieldsContent->addAndMakeVisible(*cell.editor);
        cells.push_back(std::move(cell));
    }
    for (auto& cell : cells)
    {
        auto* c = &cell;
        c->editor->onReturnKey = [this, c] { commit(*c); };
        c->editor->onFocusLost = [this, c] { commit(*c); };
    }
}

// ---- The form -------------------------------------------------------------------------------------------------

void NewA3mkvDialog::setLineHeight(int lineHeight)
{
    if (lineHeight <= 0 || lineHeight == line)
        return;
    line = lineHeight;
    resized();
}

void NewA3mkvDialog::setLibraryFolders(const juce::Array<juce::File>& roots)
{
    if ((folder == juce::File() || !folder.isDirectory()) && !roots.isEmpty())
        folder = roots.getFirst();
    repaint();
}

void NewA3mkvDialog::open()
{
    edit = TrackEdit();
    defaults.clear();
    for (auto& row : stems)
    {
        row.file = juce::File();
        row.defaultLabel = {};
        row.label->clear();
    }
    original = juce::File();
    status = {};
    for (auto& cell : cells)
        cell.editor->setText(edit.text(cell.field), juce::dontSendNotification);
    showKeys();
    setVisible(true);
    toFront(false);
    repaint();
}

void NewA3mkvDialog::close()
{
    job.cancel();
    chooser.reset();
    setVisible(false);
}

void NewA3mkvDialog::setStem(int stem, const juce::File& file)
{
    if (stem < 0 || stem >= a3t::numStems)
        return;
    auto& row = stems[(size_t)stem];
    row.file = file;
    const auto label = file != juce::File() ? newa3mkv::defaultLabel(file) : juce::String();
    if (row.label->getText().isEmpty() || row.label->getText() == row.defaultLabel)
    {
        row.label->setText(label, juce::dontSendNotification);
        row.defaultLabel = label;
    }
    if (stem == 0 && original == juce::File())
        fillDefault(Field::title, newa3mkv::defaultTitle({}, file));
    showKeys();
    repaint();
}

void NewA3mkvDialog::setOriginal(const juce::File& file)
{
    original = file;
    if (file != juce::File())
    {
        const auto fromMix = newa3mkv::fieldsOfMix(file);
        for (const auto& info : trackedit::fields())
            if (const auto text = textOf(fromMix, info.field); text != TrackEdit().text(info.field))
                fillDefault(info.field, text);
    }
    showKeys();
    repaint();
}

void NewA3mkvDialog::setFolder(const juce::File& chosen)
{
    folder = chosen;
    repaint();
}

void NewA3mkvDialog::takeFolderOfStems(const juce::File& chosen)
{
    const auto found = collectDroppedAudio({chosen.getFullPathName()});
    if (found.size() != (size_t)a3t::numStems)
        return say(chosen.getFileName() + " holds " + juce::String((int)found.size())
                   + " audio files (WAV, AIFF, FLAC); a folder of exactly four fills the rows, else choose each stem");
    for (int s = 0; s < a3t::numStems; ++s)
        setStem(s, found[(size_t)s].file);
    say("The four stems of " + chosen.getFileName() + ", in path order");
}

void NewA3mkvDialog::typeLabel(int stem, const juce::String& text)
{
    if (stem >= 0 && stem < a3t::numStems)
        stems[(size_t)stem].label->setText(text, juce::dontSendNotification);
}

juce::TextEditor& NewA3mkvDialog::field(Field f)
{
    for (auto& cell : cells)
        if (cell.field == f)
            return *cell.editor;
    return *cells.front().editor;
}

void NewA3mkvDialog::typeInto(Field f, const juce::String& text)
{
    for (auto& cell : cells)
        if (cell.field == f)
        {
            cell.editor->setText(text, juce::dontSendNotification);
            commit(cell);
        }
}

void NewA3mkvDialog::commit(Cell& cell)
{
    const auto typed = cell.editor->getText();
    if (typed == edit.text(cell.field))
        return;
    if (const auto why = edit.setText(cell.field, typed); why.isNotEmpty())
        say(juce::String(trackedit::info(cell.field).name) + " not taken: " + why);
    defaults.erase(cell.field);
    cell.editor->setText(edit.text(cell.field), juce::dontSendNotification);
    repaint(); // the file name follows artist and title
}

// A value the user did not type: taken only by a field that is empty or still holds the last such value.
void NewA3mkvDialog::fillDefault(Field f, const juce::String& value)
{
    const auto now = edit.text(f);
    const auto filled = defaults.find(f);
    const auto untouched = now == TrackEdit().text(f) || (filled != defaults.end() && filled->second == now);
    if (!untouched || value.isEmpty() || !edit.setText(f, value).isEmpty())
        return;
    defaults[f] = edit.text(f);
    field(f).setText(edit.text(f), juce::dontSendNotification);
}

newa3mkv::Request NewA3mkvDialog::request() const
{
    newa3mkv::Request r;
    for (size_t s = 0; s < stems.size(); ++s)
    {
        r.stems[s] = stems[s].file;
        r.labels[s] = stems[s].label->getText().trim();
    }
    r.original = original;
    edit.applyTo(r.data);
    r.folder = folder;
    return r;
}

juce::String NewA3mkvDialog::fileNameText() const
{
    if (folder == juce::File())
        return "No library folder: CHOOSE one";
    const auto name = newa3mkv::fileNameFor(edit.text(Field::artist), edit.text(Field::title));
    return (name.isNotEmpty() ? name : juce::String("(type a title)")) + "  in  " + folder.getFullPathName();
}

// ---- Running ----------------------------------------------------------------------------------------------------

void NewA3mkvDialog::create()
{
    for (auto& cell : cells)
        commit(cell);
    if (busy() || !newa3mkv::hasAllStems(request()))
        return;
    job.start(request());
    say("Checking the files");
    showKeys();
}

void NewA3mkvDialog::cancel()
{
    if (!busy())
        return close();
    job.cancel();
    say("Cancelling: what is written goes");
}

void NewA3mkvDialog::finished(const newa3mkv::Result& result)
{
    showKeys();
    if (!result.ok)
        return say(result.message);
    close();
    if (onCreated)
        onCreated(result.file, result.message);
}

void NewA3mkvDialog::say(const juce::String& text)
{
    status = text;
    repaint(statusArea);
    if (onStatus)
        onStatus("NEW a3mkv: " + text);
}

void NewA3mkvDialog::showKeys()
{
    const auto idle = !busy();
    createButton.setEnabled(idle && newa3mkv::hasAllStems(request()));
    clearOriginalButton.setEnabled(idle && original != juce::File());
    for (auto* key : {&stemsFolderButton, &originalButton, &folderButton})
        key->setEnabled(idle);
    for (auto& row : stems)
        row.choose->setEnabled(idle);
}

void NewA3mkvDialog::chooseFile(const juce::String& title, std::function<void(const juce::File&)> take)
{
    const auto start = original != juce::File() ? original.getParentDirectory() : stems[0].file.getParentDirectory();
    chooser = std::make_unique<juce::FileChooser>(title, start, audioPattern());
    juce::Component::SafePointer<NewA3mkvDialog> self(this);
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                         [self, take = std::move(take)](const juce::FileChooser& chosen) {
                             if (self != nullptr && chosen.getResult() != juce::File())
                                 take(chosen.getResult());
                         });
}

void NewA3mkvDialog::chooseFolder(const juce::String& title, std::function<void(const juce::File&)> take)
{
    chooser = std::make_unique<juce::FileChooser>(title, folder);
    juce::Component::SafePointer<NewA3mkvDialog> self(this);
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                         [self, take = std::move(take)](const juce::FileChooser& chosen) {
                             if (self != nullptr && chosen.getResult() != juce::File())
                                 take(chosen.getResult());
                         });
}

// ---- Layout -----------------------------------------------------------------------------------------------------

void NewA3mkvDialog::resized()
{
    look.letterHeight = (float)line * letterLines;
    box = getLocalBounds().reduced(lines(line, marginLines));
    auto inner = box.reduced(lines(line, padLines));
    const auto gap = lines(line, gapLines);
    head = inner.removeFromTop(lines(line, headLines));

    auto bottom = inner.removeFromBottom(lines(line, keyLines));
    createButton.setBounds(bottom.removeFromRight(lines(line, wideKeyLines)));
    bottom.removeFromRight(gap);
    cancelButton.setBounds(bottom.removeFromRight(lines(line, wideKeyLines)));
    bottom.removeFromRight(gap);
    statusArea = bottom;
    inner.removeFromBottom(gap);

    layoutLeft(inner.removeFromLeft(juce::roundToInt((float)inner.getWidth() * leftShare)));
    inner.removeFromLeft(lines(line, padLines));
    trackCaption = inner.removeFromTop(lines(line, captionLines));
    fieldsView.setBounds(inner);
    layoutCells(inner.getWidth() - fieldsView.getScrollBarThickness());
}

void NewA3mkvDialog::layoutLeft(juce::Rectangle<int> area)
{
    const auto gap = lines(line, gapLines);
    const auto rowHeight = lines(line, rowLines);
    const auto chooseWidth = lines(line, chooseKeyLines);
    const auto row = [&] {
        area.removeFromTop(gap);
        return area.removeFromTop(rowHeight);
    };

    stemsCaption = area.removeFromTop(lines(line, captionLines));
    stemsFolderButton.setBounds(stemsCaption.removeFromRight(chooseWidth).reduced(0, gap / 4));
    area.removeFromTop(gap / 2);
    for (auto& stem : stems)
    {
        stem.row = area.removeFromTop(rowHeight + gap);
        auto r = stem.row.reduced(0, gap / 2);
        stem.number = r.removeFromLeft(lines(line, numberLines));
        stem.choose->setBounds(r.removeFromRight(chooseWidth));
        r.removeFromRight(gap);
        stem.label->setBounds(r.removeFromLeft(juce::roundToInt((float)r.getWidth() * labelShare)));
        stem.label->setFont(fontOf(line, textFontLines));
        r.removeFromLeft(gap);
        stem.name = r;
    }

    area.removeFromTop(gap);
    originalCaption = area.removeFromTop(lines(line, captionLines));
    auto r = row();
    clearOriginalButton.setBounds(r.removeFromRight(chooseWidth));
    r.removeFromRight(gap);
    originalButton.setBounds(r.removeFromRight(chooseWidth));
    r.removeFromRight(gap);
    originalName = r;

    area.removeFromTop(gap);
    intoCaption = area.removeFromTop(lines(line, captionLines));
    r = row();
    folderButton.setBounds(r.removeFromRight(chooseWidth));
    r.removeFromRight(gap);
    intoName = r;
}

void NewA3mkvDialog::layoutCells(int width)
{
    const auto columnGap = lines(line, fieldColumnGapLines);
    const auto half = (width - columnGap) / 2;
    const auto rowHeight = lines(line, fieldLines);
    const auto rowGap = lines(line, fieldGapLines);
    int y = 0;
    bool secondColumn = false;
    for (auto& cell : cells)
    {
        const auto wide = trackedit::info(cell.field).wide;
        if (wide && secondColumn)
            y += rowHeight + rowGap;
        const auto x = (!wide && secondColumn) ? half + columnGap : 0;
        juce::Rectangle<int> area(x, y, wide ? width : half, rowHeight);
        cell.caption = area.removeFromLeft(std::min(area.getWidth() / 2, lines(line, captionWidthLines)));
        cell.editor->setBounds(area);
        cell.editor->setFont(fontOf(line, textFontLines));
        secondColumn = !wide && !secondColumn;
        if (!secondColumn)
            y += rowHeight + rowGap;
    }
    fieldsContent->setSize(width, y + (secondColumn ? rowHeight : 0));
}

// ---- Painting ---------------------------------------------------------------------------------------------------

void NewA3mkvDialog::paint(juce::Graphics& g)
{
    g.fillAll(palette::background.withAlpha(scrimAlpha));
    const auto corner = (float)line * cornerLines;
    g.setColour(palette::panel);
    g.fillRoundedRectangle(box.toFloat(), corner);
    g.setColour(palette::selected);
    g.drawRoundedRectangle(box.toFloat().reduced(1.0f), corner, (float)line * outlineLines);

    auto title = head;
    g.setFont(fontOf(line, titleFontLines, true));
    g.setColour(palette::selected);
    g.drawText("NEW a3mkv", title.removeFromLeft(lines(line, wideKeyLines * 1.2f)), juce::Justification::centredLeft, false);
    g.setFont(fontOf(line, textFontLines));
    g.setColour(palette::textDim);
    g.drawText("Four finished stems, and the mix if you have it, become one set. Nothing is analysed: ANALYZE does that.",
               title, juce::Justification::centredLeft, true);

    paintLeft(g);
    g.setFont(fontOf(line, captionFontLines, true));
    g.setColour(palette::textDim);
    g.drawText("TRACK", trackCaption, juce::Justification::centredLeft, false);
    g.setFont(fontOf(line, textFontLines));
    g.setColour(palette::text);
    g.drawText(status, statusArea, juce::Justification::centredLeft, true);
}

void NewA3mkvDialog::paintLeft(juce::Graphics& g) const
{
    g.setFont(fontOf(line, captionFontLines, true));
    g.setColour(palette::textDim);
    g.drawText("STEMS (the labels are yours: what the four are is up to you)", stemsCaption,
               juce::Justification::centredLeft, true);
    g.drawText("ORIGINAL (the mix, optional)", originalCaption, juce::Justification::centredLeft, true);
    g.drawText("INTO", intoCaption, juce::Justification::centredLeft, true);

    for (int s = 0; s < a3t::numStems; ++s)
    {
        const auto& stem = stems[(size_t)s];
        const auto face = listrow::faceOf(false, false, stem.file != juce::File());
        g.setColour(face.ground);
        g.fillRect(stem.row);
        g.setFont(fontOf(line, numberFontLines, true));
        g.setColour(palette::stem(s));
        g.drawText(juce::String(s + 1), stem.number, juce::Justification::centred, false);
        g.setFont(fontOf(line, smallFontLines));
        g.setColour(face.ink);
        g.drawText(nameOrNone(stem.file, "no file"), stem.name, juce::Justification::centredLeft, true);
    }
    g.setColour(original != juce::File() ? palette::text : palette::textDim);
    g.drawText(nameOrNone(original, "none: the set gets a silent original"), originalName,
               juce::Justification::centredLeft, true);
    g.setColour(palette::text);
    g.drawText(fileNameText(), intoName, juce::Justification::centredLeft, true);
}
