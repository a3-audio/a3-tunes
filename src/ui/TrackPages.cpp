// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "TrackPages.h"

namespace
{
// A file whose a3t.json can be edited: an .a3mkv that read as ok.
bool editable(const LoadedTrack* track)
{
    return track != nullptr && !track->originalOnly() && track->open.status == a3t::Status::ok;
}
} // namespace

TrackPages::TrackPages()
{
    const auto say = [this](const juce::String& text) {
        if (onStatus)
            onStatus(text);
    };
    const auto save = [this] {
        if (onSave)
            onSave();
    };
    stems.onStatus = say;
    grids.onStatus = say;
    stems.onSave = save;
    grids.onSave = save;
    stems.onRevert = [this] { revert(); };
    grids.onRevert = [this] { revert(); };
    stems.onEdited = [this] { edited(); };
    grids.onGridEdited = [this] {
        edited();
        if (onGridEdited)
            onGridEdited(selected);
    };
    grids.onSeek = [this](double seconds) {
        if (onSeek)
            onSeek(seconds);
    };
    cuesPage.onStatus = say;
    cuesPage.onSave = save;
    cuesPage.onSeek = grids.onSeek;
    cuesPage.onEdited = [this] {
        if (onPadsEdited)
            onPadsEdited(selected);
    };
    tagPage.onStatus = say;
    tagPage.onTagsChanged = [this](juce::StringArray myTags) {
        if (onTagsChanged)
            onTagsChanged(std::move(myTags));
    };
    tagPage.onEditTags = [this] {
        if (onEditTags)
            onEditTags();
    };
    editor.onClose = [this] {
        editor.setVisible(false);
        tagPage.setVisible(shown == Page::tags);
    };
    addAndMakeVisible(stems);
    addChildComponent(tagPage);
    addChildComponent(editor);
    addChildComponent(grids);
    addChildComponent(cuesPage);
}

void TrackPages::showPage(Page page)
{
    if (page != Page::tags)
        closeTagEditor();
    if (page == Page::tags && shown != Page::tags)
    {
        stems.commitTyping();
        showEditedTags();
    }
    shown = page;
    stems.setVisible(page == Page::stem);
    grids.setVisible(page == Page::grid);
    cuesPage.setVisible(page == Page::cue);
    tagPage.setVisible(page == Page::tags && !editor.isVisible());
    stems.refresh();
    grids.refresh();
    cuesPage.refresh();
    // The status line reports actions; on STEM it says how the stems were made.
    if (!onStatus)
        return;
    const auto& track = tracks[(size_t)selected];
    onStatus(page == Page::stem && track != nullptr ? trackedit::stemSourceText(track->open.data.stemSource)
                                                    : juce::String());
}

void TrackPages::setLineHeight(int line)
{
    stems.setLineHeight(line);
    grids.setLineHeight(line);
    cuesPage.setLineHeight(line);
    tagPage.setLineHeight(line);
    editor.setLineHeight(line);
}

void TrackPages::setTrack(int deck, std::shared_ptr<const LoadedTrack> track)
{
    if (deck < 0 || deck >= decks)
        return;
    tracks[(size_t)deck] = track;
    edits[(size_t)deck].reset();
    if (editable(track.get()))
        edits[(size_t)deck].emplace(track->open.data);
    if (deck == selected)
        showDeck();
}

void TrackPages::trackSaved(int deck, std::shared_ptr<const LoadedTrack> track)
{
    if (deck < 0 || deck >= decks)
        return;
    tracks[(size_t)deck] = std::move(track);
    if (deck == selected)
        showDeck();
}

void TrackPages::selectDeck(int deck)
{
    if (deck < 0 || deck >= decks || deck == selected)
        return;
    selected = deck;
    showDeck();
}

void TrackPages::showDeck()
{
    auto* shownEdit = edit();
    const auto& track = tracks[(size_t)selected];
    stems.setTrack(track, shownEdit);
    grids.setTrack(track, shownEdit);
    cuesPage.setTrack(track, shownEdit, shownEdit != nullptr ? padCues[(size_t)selected] : nullptr,
                      shownEdit != nullptr ? padLoops[(size_t)selected] : nullptr);
    tagPage.setTrack(track, shownEdit != nullptr && track->sidecar.state != RigSidecar::State::applied);
    showEditedTags();
    if (shown == Page::stem && isVisible() && onStatus && track != nullptr)
        onStatus(trackedit::stemSourceText(track->open.data.stemSource));
}

// Review M1: the TAGS page starts from the edit's MY TAGS (what STEM shows, saved or not), not from the file, so a tap
// writes an unsaved MY TAGS along instead of dropping it.
void TrackPages::showEditedTags()
{
    if (const auto* e = edit())
        tagPage.setMyTags(e->myTags());
}

void TrackPages::tagsSaved(const juce::StringArray& myTags)
{
    tagsSaved(selected, myTags);
}

void TrackPages::tagsSaved(int deck, const juce::StringArray& myTags)
{
    if (deck < 0 || deck >= decks)
        return;
    if (auto& e = edits[(size_t)deck])
        e->takeSavedMyTags(myTags);
    if (deck != selected)
        return;
    tagPage.setMyTags(myTags);
    stems.refresh();
}

void TrackPages::setPlayheadSeconds(double seconds)
{
    grids.setPlayheadSeconds(seconds);
    cuesPage.setPlayheadSeconds(seconds);
}

void TrackPages::setPads(int deck, HotCues* cues, LoopModel* loops)
{
    if (deck < 0 || deck >= decks)
        return;
    padCues[(size_t)deck] = cues;
    padLoops[(size_t)deck] = loops;
    if (deck == selected)
        showDeck();
}

void TrackPages::setQuantize(bool on)
{
    cuesPage.setQuantize(on);
}

void TrackPages::padsChanged()
{
    cuesPage.refresh();
}

void TrackPages::commitTyping()
{
    if (!isVisible())
        return;
    stems.commitTyping();
    grids.commitTyping();
    cuesPage.commitTyping();
}

bool TrackPages::dirty(int deck) const
{
    const auto* e = editOf(deck);
    return e != nullptr && e->dirty();
}

TrackEdit* TrackPages::edit()
{
    auto& e = edits[(size_t)selected];
    return e ? &*e : nullptr;
}

const TrackEdit* TrackPages::editOf(int deck) const
{
    if (deck < 0 || deck >= decks)
        return nullptr;
    const auto& e = edits[(size_t)deck];
    return e ? &*e : nullptr;
}

SaveResult TrackPages::save(const SaveBase& base)
{
    auto* e = edit();
    if (e == nullptr)
        return {"Not saved: this track is read-only", {}, {}};
    auto saved = saveTrackEdit(base, *e);
    if (saved.ok())
    {
        e->markSaved();
        stems.refresh();
        grids.refresh();
        cuesPage.refresh();
    }
    return saved;
}

void TrackPages::revert()
{
    auto* e = edit();
    if (e == nullptr || !e->dirty())
        return;
    const auto gridChanged = e->grid().dirty();
    e->revert();
    stems.refresh();
    grids.refresh();
    if (onStatus)
        onStatus("Reverted to the values the file holds");
    if (gridChanged && onGridEdited)
        onGridEdited(selected);
}

void TrackPages::edited()
{
    stems.refresh();
    grids.refresh();
    cuesPage.refresh(); // a grid edit moves the bars and beats the cues are counted in
}

void TrackPages::resized()
{
    stems.setBounds(getLocalBounds());
    grids.setBounds(getLocalBounds());
    cuesPage.setBounds(getLocalBounds());
    tagPage.setBounds(getLocalBounds());
    editor.setBounds(getLocalBounds());
}

void TrackPages::showTagEditor()
{
    if (!editor.isOpen())
        return;
    tagPage.setVisible(false);
    editor.setVisible(true);
}

void TrackPages::closeTagEditor()
{
    if (editor.isOpen())
        editor.done(); // its onClose shows the TAGS page again
    editor.setVisible(false);
}
