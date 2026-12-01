// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "SettingsWindow.h"

#include "Palette.h"

#include <ModalToken.h>
#include <Separator.h>

namespace
{
constexpr int modeGroup = 1;
// Shares of the panel's own size.
constexpr float marginPerRow = 0.7f;      // of a row: the margins do not grow with the window
constexpr float fieldInsetPerRow = 0.0625f; // of a row, above and below a field: it stays as tall as a button
constexpr float rowHeightPerFont = 1.9f;  // of the default font's height
constexpr float captionShare = 0.28f;     // of the width: the captions left of the fields
constexpr int listRows = 5;               // the folder list's height in rows
constexpr int panelRows = 22;             // the whole panel's height in rows, for the window
constexpr int panelWidthInRows = 24;      // its width, in the same rows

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

SettingsPanel::SettingsPanel(SettingsStore& store, TokenPlace place)
    : store(store), place(std::move(place)), roots(std::make_unique<Roots>(store))
{
    for (auto* heading : {&libraryHeading, &separationHeading, &previewHeading})
    {
        styleHeading(*heading);
        addAndMakeVisible(heading);
    }
    for (auto* caption : {&idCaption, &secretCaption, &modelsCaption, &modeCaption, &costLabel, &noteLabel})
    {
        styleCaption(*caption);
        addAndMakeVisible(caption);
    }
    storeProblem.setColour(juce::Label::textColourId, palette::selected);
    addAndMakeVisible(storeProblem);
    tokenLabel.setColour(juce::Label::textColourId, palette::text);
    addAndMakeVisible(tokenLabel);

    rootList.setModel(roots.get());
    rootList.setColour(juce::ListBox::backgroundColourId, palette::background);
    rootList.setColour(juce::ListBox::outlineColourId, palette::outline);
    rootList.setOutlineThickness(1);
    addAndMakeVisible(rootList);
    addButton.onClick = [this] { pressAddFolder(); };
    removeButton.onClick = [this] { pressRemove(); };
    rescanButton.onClick = [this] { pressRescan(); };
    for (auto* button : {&addButton, &removeButton, &rescanButton, &saveTokenButton})
        addAndMakeVisible(button);

    // The secret is hidden as it is typed; neither field is ever filled from a stored token.
    secretField.setPasswordCharacter((juce::juce_wchar)0x2022);
    for (auto* field : {&idField, &secretField})
    {
        field->setColour(juce::TextEditor::backgroundColourId, palette::background);
        field->setColour(juce::TextEditor::textColourId, palette::text);
        field->setColour(juce::TextEditor::outlineColourId, palette::outline);
        addAndMakeVisible(field);
    }
    idField.setTextToShowWhenEmpty("paste the token id (ak-...)", palette::textDim);
    secretField.setTextToShowWhenEmpty("paste the token secret (as-...)", palette::textDim);
    saveTokenButton.onClick = [this] { pressSaveToken(); };

    const auto sets = modelSetNames();
    for (int i = 0; i < sets.size(); ++i)
        modelsBox.addItem(sets[i], i + 1);
    modelsBox.onChange = [this] { chooseModels(modelsBox.getText()); };
    addAndMakeVisible(modelsBox);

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

    showStore();
    refreshTokenStatus();
    setSize(rowHeight() * panelWidthInRows, rowHeight() * panelRows);
}

SettingsPanel::~SettingsPanel()
{
    rootList.setModel(nullptr);
}

void SettingsPanel::showStore()
{
    const auto& settings = store.get();
    storeProblem.setText(store.problem(), juce::dontSendNotification);
    rootList.updateContent();
    rootList.repaint();
    modelsBox.setText(settings.models, juce::dontSendNotification);
    previewOnToggle.setToggleState(settings.previewOn, juce::dontSendNotification);
    (settings.previewMode == PreviewMode::deck ? deckButton : fullButton).setToggleState(true, juce::dontSendNotification);
    showCost();
}

void SettingsPanel::showCost()
{
    const auto cost = costFor(60.0, store.get().models);
    costLabel.setText(cost ? describeCostPerMinute(*cost) : juce::String(), juce::dontSendNotification);
}

void SettingsPanel::say(const juce::String& text)
{
    noteLabel.setText(text, juce::dontSendNotification);
    storeProblem.setText(store.problem(), juce::dontSendNotification);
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
    if (!checkpointRunsFor(set))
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

void SettingsPanel::refreshTokenStatus()
{
    juce::String problem;
    const auto source = tokenSource(place.environment, place.home, problem);
    tokenLabel.setText("Modal token: " + describeTokenSource(source, problem), juce::dontSendNotification);
}

void SettingsPanel::paint(juce::Graphics& g)
{
    g.fillAll(palette::panel);
}

void SettingsPanel::resized()
{
    const auto row = rowHeight();
    const auto margin = juce::roundToInt((float)row * marginPerRow);
    const auto fieldInset = (int)((float)row * fieldInsetPerRow);
    // The content keeps the width it was designed for: a full-screen window adds room, not wider fields.
    auto area = getLocalBounds().withWidth(std::min(getWidth(), row * panelWidthInRows)).reduced(margin);
    const auto line = [&area, row] { return area.removeFromTop(row); };
    const auto captioned = [&](juce::Label& caption) {
        auto r = line();
        caption.setBounds(r.removeFromLeft(juce::roundToInt((float)r.getWidth() * captionShare)));
        return r;
    };
    const auto buttonsIn = [margin](juce::Rectangle<int> r, std::initializer_list<juce::Button*> buttons) {
        const auto width = (r.getWidth() - margin * ((int)buttons.size() - 1)) / (int)buttons.size();
        for (auto* button : buttons)
        {
            button->setBounds(r.removeFromLeft(width));
            r.removeFromLeft(margin);
        }
    };

    storeProblem.setBounds(store.problem().isEmpty() ? juce::Rectangle<int>() : line());
    libraryHeading.setBounds(line());
    rootList.setRowHeight(row);
    rootList.setBounds(area.removeFromTop(row * listRows));
    area.removeFromTop(margin / 2);
    buttonsIn(line(), {&addButton, &removeButton, &rescanButton});

    area.removeFromTop(row / 2);
    separationHeading.setBounds(line());
    tokenLabel.setBounds(line());
    idField.setBounds(captioned(idCaption).reduced(0, fieldInset));
    secretField.setBounds(captioned(secretCaption).reduced(0, fieldInset));
    auto saveRow = line();
    saveTokenButton.setBounds(saveRow.removeFromRight(saveRow.getWidth() / 3));
    modelsBox.setBounds(captioned(modelsCaption).reduced(0, fieldInset));
    costLabel.setBounds(line());

    area.removeFromTop(row / 2);
    previewHeading.setBounds(line());
    previewOnToggle.setBounds(line());
    auto modeRow = captioned(modeCaption);
    buttonsIn(modeRow.removeFromLeft(modeRow.getWidth() / 2), {&fullButton, &deckButton});
    noteLabel.setBounds(area.removeFromBottom(row));
}

SettingsWindow::SettingsWindow(SettingsStore& store, TokenPlace place)
    : juce::DocumentWindow("A3 Tunes Settings", palette::panel, juce::DocumentWindow::closeButton, false)
{
    setUsingNativeTitleBar(true);
    content = new SettingsPanel(store, std::move(place));
    setContentOwned(content, true);
    setResizable(true, false);
}

void SettingsWindow::closeButtonPressed()
{
    setVisible(false);
}
