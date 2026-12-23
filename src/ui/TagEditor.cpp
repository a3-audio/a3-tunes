// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "TagEditor.h"

#include "ListRow.h"
#include "Palette.h"
#include "Surface.h"

#include <algorithm>

namespace
{
// Shares of the window's line (the mockup's 26 unit line).
constexpr float gapLines = 0.38f;
constexpr float padLines = 0.6f;
constexpr float headLines = 2.2f;      // the head row
constexpr float keyLines = 2.3f;       // a key
constexpr float captionLines = 1.3f;   // a column's caption row
constexpr float captionText = 0.55f;
constexpr float rowLines = 2.9f;       // a group row, a suggestion row
constexpr float tileLines = 3.5f;      // a tag tile
constexpr float nameText = 0.95f;      // a tile's or row's name
constexpr float countText = 0.6f;      // "37 tracks"
constexpr float arrowShare = 0.55f;    // ▲ ▼ keys, a share of the row's height
constexpr float swatchLines = 1.7f;
constexpr float groupsShare = 0.235f;  // the GROUPS column's share of the width
constexpr float foundShare = 0.235f;   // the FOUND column's
constexpr float titleText = 0.85f;     // EDIT TAGS
constexpr float headText_ = 0.68f;     // the head's summary
constexpr float bigName = 1.1f;        // the selected tag's name under the tiles
constexpr float fieldLines = 2.6f;     // the name field
constexpr float fieldText = 1.25f;
constexpr float namingTopShare = 0.42f; // what the lists keep while the keyboard is up
constexpr float dialogWidthShare = 0.55f;
constexpr float dialogLines = 16.0f;
constexpr float pickerLines = 12.0f;
constexpr float dialogName = 1.7f;
constexpr float dialogUsed = 1.25f;
constexpr float bodyText = 0.75f;
constexpr float cornerLines = 0.22f;
constexpr float outlineLines = 0.08f;  // the selected tile's outline
constexpr float dotLines = 0.42f;
constexpr float scrimAlpha = 0.72f;
constexpr float dashLines = 0.25f;
constexpr float countAlpha = 0.75f;    // a tile's count beside its name
constexpr float letterLines = 0.7f;    // the keys' letters
constexpr int tileColumns = 3, namingTileColumns = 5, pickerColumns = 3;
constexpr int deleteHoldMs = 1000;
constexpr int swatchCount = 6;

juce::String withThousands(int n)
{
    auto digits = juce::String(n);
    for (int i = digits.length() - 3; i > 0; i -= 3)
        digits = digits.substring(0, i) + "," + digits.substring(i);
    return digits;
}

juce::String tracksText(int n)
{
    return withThousands(n) + (n == 1 ? " track" : " tracks");
}

juce::String quoted(const juce::String& text)
{
    return "\"" + text + "\"";
}

juce::String unicode(const char* utf8)
{
    return juce::String(juce::CharPointer_UTF8(utf8));
}

juce::String dot()
{
    return unicode(" \xc2\xb7 ");
}

void paintDashed(juce::Graphics& g, juce::Rectangle<float> box, float corner, float dash, juce::Colour colour)
{
    juce::Path outline;
    outline.addRoundedRectangle(box, corner);
    const float pattern[] = {dash, dash * 0.6f};
    juce::Path dashed;
    juce::PathStrokeType(1.0f).createDashedStroke(dashed, outline, pattern, 2);
    g.setColour(colour);
    g.fillPath(dashed);
}

void style(juce::TextButton& key, juce::Colour face, juce::Colour text)
{
    key.setColour(juce::TextButton::buttonColourId, face);
    key.setColour(juce::TextButton::textColourOffId, text);
}
} // namespace

// A face painted by the editor (a group row, a tag tile, a swatch); a tap runs its action.
class TagEditor::Tile : public juce::Button
{
public:
    // The condition: enabled, under the mouse, held. What it stands for (lit, here) is the drawer's.
    using Draw = std::function<void(juce::Graphics&, juce::Rectangle<int>, keyface::Condition)>;
    explicit Tile(Draw drawIt) : juce::Button({}), draw(std::move(drawIt)) { setWantsKeyboardFocus(false); }
    void paintButton(juce::Graphics& g, bool over, bool down) override
    {
        keyface::Condition condition;
        condition.enabled = isEnabled();
        condition.over = over;
        condition.down = down;
        draw(g, getLocalBounds(), condition);
    }

private:
    Draw draw;
};

class TagEditor::Painted : public juce::Component
{
public:
    explicit Painted(std::function<void(juce::Graphics&)> drawIt) : draw(std::move(drawIt)) {}
    void paint(juce::Graphics& g) override { draw(g); }

private:
    std::function<void(juce::Graphics&)> draw;
};

// ---- Building -------------------------------------------------------------------------------------------------

TagEditor::TagEditor()
    : hoveredGroup(groupContent, [this](juce::Point<int> at) { return groupAt(at); },
                   [this](int row) {
                       if (row < (int)groupRows.size())
                           groupRows[(size_t)row]->repaint();
                   })
{
    rowContent = std::make_unique<Painted>([this](juce::Graphics& g) { paintRows(g); });
    overlay = std::make_unique<Painted>([this](juce::Graphics& g) { paintOverlay(g); });

    makeKey(back, unicode("\xe2\x97\x80 TAGS"), [this] { done(); });
    makeKey(undoButton, "UNDO", [this] { undo(); });
    makeKey(doneButton, "DONE", [this] { done(); });
    makeKey(manual, "MANUAL", [this] { setOrder(tags::Order::manual); });
    makeKey(az, unicode("A\xe2\x80\x93Z"), [this] { setOrder(tags::Order::az); });
    makeKey(mostUsed, "MOST USED", [this] { setOrder(tags::Order::mostUsed); });
    makeKey(renameGroupKey, "RENAME", [this] { startNaming(Naming::renameGroup); });
    makeKey(deleteGroupKey, "DELETE GROUP", [this] { askDeleteGroup(); });
    makeKey(newGroupKey, "+ NEW GROUP", [this] { startNaming(Naming::newGroup); });
    makeKey(renameTagKey, "RENAME", [this] { startNaming(Naming::renameTag); });
    makeKey(earlier, unicode("\xe2\x97\x80 EARLIER"), [this] { moveTag(-1); });
    makeKey(later, unicode("LATER \xe2\x96\xb6"), [this] { moveTag(1); });
    makeKey(moveTo, "MOVE TO GROUP", [this] { pick(Picking::moveTo); });
    makeKey(mergeKey, unicode("MERGE INTO \xe2\x80\xa6"), [this] { pick(Picking::mergeInto); });
    makeKey(deleteTagKey, "DELETE TAG", [this] { askDeleteTag(); });
    makeKey(addToKey, {}, [this] { pick(Picking::addTo); });
    makeKey(addAllButton, "ADD ALL", [this] { addAll(); });

    style(doneButton, palette::selected, palette::background);
    style(newGroupKey, palette::selected, palette::background);
    style(addAllButton, palette::original, palette::background);
    style(deleteGroupKey, palette::key, palette::deleteInk);
    style(deleteTagKey, palette::key, palette::deleteInk);
    newGroupKey.setTooltip("A new group of tags (e.g. Energy, Language, Venue)");
    undoButton.setTooltip("Takes back the last change, the tracks' tags included, until you leave this page");

    for (auto* view : {&groupView, &tileView, &rowView})
    {
        view->setScrollBarsShown(true, false);
        addAndMakeVisible(*view);
    }
    groupView.setViewedComponent(&groupContent, false);
    tileView.setViewedComponent(&tileContent, false);
    rowView.setViewedComponent(rowContent.get(), false);

    field.setColour(juce::TextEditor::backgroundColourId, palette::background);
    field.setColour(juce::TextEditor::textColourId, palette::text);
    field.setColour(juce::TextEditor::outlineColourId, palette::selected);
    field.setColour(juce::TextEditor::focusedOutlineColourId, palette::selected);
    field.setInputRestrictions(tags::maxNameLength, {});
    field.onReturnKey = [this] { confirmName(); };
    field.onEscapeKey = [this] { cancel(); };
    field.onTextChange = [this] {
        repaint();
        for (auto& tile : tiles)
            tile->repaint();
    };
    addChildComponent(field);
    keyboardPanel.setTarget(&field);
    keyboardPanel.onOk = [this] { post([this] { confirmName(); }); };
    keyboardPanel.onCancel = [this] { post([this] { cancel(); }); };
    addChildComponent(keyboardPanel);

    // The overlay's own keys: the delete dialog's, the merge question's, the list's CANCEL.
    holdToDelete.setHoldMs(deleteHoldMs);
    holdToDelete.onFire = [this] { deleteNow(); }; // the key is a member: a rebuild keeps it
    overlay->addAndMakeVisible(holdToDelete);
    for (auto* key : {&showTracks, &mergeInstead, &cancelKey, &mergeYes})
    {
        key->setWantsKeyboardFocus(false);
        key->setLookAndFeel(&look);
        style(*key, palette::key, palette::text);
        overlay->addAndMakeVisible(*key);
    }
    style(mergeInstead, palette::original, palette::background);
    style(mergeYes, palette::selected, palette::background);
    mergeInstead.setButtonText(unicode("MERGE INTO \xe2\x80\xa6 INSTEAD"));
    showTracks.onClick = [this] {
        post([this] {
            const auto shown = tag;
            cancel();
            if (onShowTracks)
                onShowTracks(shown);
        });
    };
    mergeInstead.onClick = [this] { post([this] { pick(Picking::mergeInto); }); };
    cancelKey.onClick = [this] { post([this] { cancel(); }); };
    mergeYes.onClick = [this] { post([this] { confirmMerge(); }); };
    addChildComponent(*overlay);
    rebuild();
}

TagEditor::~TagEditor()
{
    for (auto* key : {&back, &undoButton, &doneButton, &manual, &az, &mostUsed, &renameGroupKey, &deleteGroupKey,
                      &newGroupKey, &renameTagKey, &earlier, &later, &moveTo, &mergeKey, &deleteTagKey, &addToKey,
                      &addAllButton, &showTracks, &mergeInstead, &cancelKey, &mergeYes})
        key->setLookAndFeel(nullptr);
    for (auto* keys : {&upKeys, &downKeys, &choiceKeys})
        for (auto& key : *keys)
            key->setLookAndFeel(nullptr);
    for (auto& row : rows)
        for (auto* key : {row.add.get(), row.hide.get()})
            key->setLookAndFeel(nullptr);
}

// A key's tap is posted: what it causes may rebuild the keys, this one too.
void TagEditor::post(std::function<void()> action)
{
    juce::Component::SafePointer<TagEditor> self(this);
    juce::MessageManager::callAsync([self, action = std::move(action)] {
        if (self != nullptr)
            action();
    });
}

juce::TextButton& TagEditor::makeKey(juce::TextButton& key, const juce::String& text, std::function<void()> action)
{
    key.setButtonText(text);
    key.setWantsKeyboardFocus(false);
    key.setLookAndFeel(&look);
    style(key, palette::key, palette::text);
    key.onClick = [this, action = std::move(action)] { post(action); };
    addAndMakeVisible(key);
    return key;
}

std::unique_ptr<juce::TextButton> TagEditor::newKey(const juce::String& text, std::function<void()> action)
{
    auto key = std::make_unique<juce::TextButton>();
    key->setButtonText(text);
    key->setWantsKeyboardFocus(false);
    key->setLookAndFeel(&look);
    style(*key, palette::key, palette::text);
    key->onClick = [this, action = std::move(action)] { post(action); };
    return key;
}

std::unique_ptr<TagEditor::Tile> TagEditor::makeTile(Tile::Draw draw, std::function<void()> action, juce::Component& parent)
{
    auto tile = std::make_unique<Tile>(std::move(draw));
    tile->onClick = [this, action = std::move(action)] { post(action); };
    parent.addAndMakeVisible(*tile);
    return tile;
}

void TagEditor::setLineHeight(int newLine)
{
    if (newLine <= 0 || newLine == line)
        return;
    line = newLine;
    keyboardPanel.setLineHeight(line);
    resized();
}

// ---- The session ----------------------------------------------------------------------------------------------

void TagEditor::open(const tags::Vocabulary& words, tagedit::TrackWriter writer, tagedit::TrackRestorer restorer)
{
    session.emplace(words, std::move(writer), std::move(restorer));
    shownMode = Mode::overview;
    field.setText({}, false);
    tag = {};
    selectGroup(0);
}

void TagEditor::setLibrary(std::vector<juce::StringArray> myTags)
{
    library = std::move(myTags);
    if (!acting)
        rebuild();
}

const tags::Vocabulary& TagEditor::vocabulary() const
{
    static const tags::Vocabulary none(std::vector<tags::Group>{});
    return session ? session->vocabulary() : none;
}

void TagEditor::say(const juce::String& text) const
{
    if (onStatus)
        onStatus(text);
}

int TagEditor::usage(const juce::String& name) const
{
    return tags::usage(library, name);
}

int TagEditor::groupUsage(int index) const
{
    const auto& groups = vocabulary().groups();
    if (index < 0 || index >= (int)groups.size())
        return 0;
    const auto& names = groups[(size_t)index].tags;
    return (int)std::count_if(library.begin(), library.end(), [&names](const juce::StringArray& myTags) {
        return std::any_of(names.begin(), names.end(), [&myTags](const juce::String& t) { return tags::hasTag(myTags, t); });
    });
}

// One action: the keys are rebuilt once, after it (a writer that sets the library meanwhile waits for that).
void TagEditor::act(const std::function<void()>& action)
{
    if (!session)
        return;
    acting = true;
    action();
    acting = false;
    rebuild();
}

// The vocabulary changed: the selection stays valid, the owner keeps the vocabulary.
void TagEditor::changed()
{
    const auto& groups = vocabulary().groups();
    group = groups.empty() ? 0 : juce::jlimit(0, (int)groups.size() - 1, group);
    addTarget = groups.empty() ? 0 : juce::jlimit(0, (int)groups.size() - 1, addTarget);
    if (groups.empty())
        tag = {};
    else if (vocabulary().groupOf(tag) != group)
    {
        const auto shown = tags::ordered(groups[(size_t)group], library);
        tag = shown.isEmpty() ? juce::String() : shown[0];
    }
    else
        tag = vocabulary().spelling(tag);
    if (onVocabularyChanged)
        onVocabularyChanged(vocabulary());
}

void TagEditor::report(const tagedit::WriteReport& result, const juce::String& doneText)
{
    if (result.error.isNotEmpty())
        return say("Not done: " + result.error);
    auto text = doneText;
    if (!result.refused.isEmpty())
        text << dot() << "not changed: " << juce::String(result.refused.size())
             << (result.refused.size() == 1 ? " file (" : " files (") << result.refused.joinIntoString("; ") << ")";
    say(text);
}

void TagEditor::selectGroup(int index)
{
    const auto& groups = vocabulary().groups();
    if (groups.empty())
        return rebuild();
    group = juce::jlimit(0, (int)groups.size() - 1, index);
    addTarget = group;
    const auto shown = tags::ordered(groups[(size_t)group], library);
    tag = shown.isEmpty() ? juce::String() : shown[0];
    rebuild();
}

void TagEditor::selectTag(const juce::String& name)
{
    const auto holder = vocabulary().groupOf(name);
    if (holder < 0)
        return;
    group = holder;
    tag = vocabulary().spelling(name);
    rebuild();
}

void TagEditor::startNaming(Naming what)
{
    if (!session)
        return;
    if ((what == Naming::renameTag && tag.isEmpty()) || (what != Naming::newGroup && vocabulary().groups().empty()))
        return;
    naming = what;
    shownMode = Mode::naming;
    const auto& groups = vocabulary().groups();
    field.setText(what == Naming::renameTag     ? tag
                  : what == Naming::renameGroup ? groups[(size_t)group].name
                                                : juce::String(),
                  false);
    field.moveCaretToEnd();
    rebuild();
    if (isShowing())
        field.grabKeyboardFocus();
}

void TagEditor::confirmName()
{
    if (shownMode != Mode::naming || !session)
        return;
    const auto name = field.getText().trim();
    act([&] {
        juce::String why;
        switch (naming)
        {
            case Naming::newGroup:
                why = session->edit([&](tags::Vocabulary& v) { return v.addGroup(name); });
                if (why.isEmpty())
                {
                    group = addTarget = (int)vocabulary().groups().size() - 1;
                    tag = {};
                    say("New group " + name);
                }
                break;
            case Naming::renameGroup:
            {
                const auto old = vocabulary().groups()[(size_t)group].name;
                why = session->edit([&](tags::Vocabulary& v) { return v.renameGroup(group, name); });
                if (why.isEmpty())
                    say(old + " is now " + name);
                break;
            }
            case Naming::newTag:
                why = session->edit([&](tags::Vocabulary& v) { return v.addTag(group, name); });
                if (why.isEmpty())
                {
                    tag = name;
                    const auto n = usage(name);
                    say("New tag " + name + " in " + vocabulary().groups()[(size_t)group].name
                        + (n > 0 ? dot() + tracksText(n) + " have it already" : juce::String()));
                }
                break;
            case Naming::renameTag:
            {
                const auto plan = tagedit::planRename(vocabulary(), tag, name);
                if (plan.kind == tagedit::RenamePlan::Kind::refused)
                {
                    why = plan.why;
                    break;
                }
                if (plan.kind == tagedit::RenamePlan::Kind::merge)
                {
                    mergeFrom = tag;
                    mergeTo = plan.target;
                    shownMode = Mode::confirmMerge;
                    return;
                }
                if (plan.kind == tagedit::RenamePlan::Kind::rename)
                {
                    const auto old = tag;
                    const auto result = session->change({{tagedit::Change::Kind::rename, old, plan.target}});
                    why = result.error;
                    if (why.isEmpty())
                    {
                        tag = plan.target;
                        report(result, old + " is now " + plan.target + " on " + tracksText((int)result.before.size()));
                    }
                }
                break;
            }
        }
        if (why.isNotEmpty())
            return say("Not done: " + why);
        shownMode = Mode::overview;
        changed();
    });
}

void TagEditor::cancel()
{
    shownMode = Mode::overview;
    mergeFrom = mergeTo = {};
    rebuild();
}

void TagEditor::confirmMerge()
{
    if (shownMode != Mode::confirmMerge || !session)
        return;
    act([this] {
        const auto result = session->change({{tagedit::Change::Kind::merge, mergeFrom, mergeTo}});
        shownMode = Mode::overview;
        if (result.error.isEmpty())
            tag = mergeTo;
        report(result, mergeFrom + " merged into " + mergeTo + " on " + tracksText((int)result.before.size()));
        changed();
    });
}

void TagEditor::moveGroup(int index, int delta)
{
    act([&] {
        const auto why = session->edit(
            [&](tags::Vocabulary& v) { return v.moveGroup(index, delta) ? juce::String() : juce::String("at the end"); });
        if (why.isNotEmpty())
            return;
        if (group == index)
            group += delta;
        else if (group == index + delta)
            group -= delta;
        addTarget = group;
        changed();
    });
}

void TagEditor::moveTag(int delta)
{
    const auto& groups = vocabulary().groups();
    if (tag.isEmpty() || groups.empty() || groups[(size_t)group].order != tags::Order::manual)
        return;
    act([&] {
        const auto why = session->edit(
            [&](tags::Vocabulary& v) { return v.moveTag(tag, delta) ? juce::String() : juce::String("at the end"); });
        if (why.isEmpty())
            changed();
    });
}

void TagEditor::setOrder(tags::Order order)
{
    if (vocabulary().groups().empty())
        return;
    act([&] {
        session->edit([&](tags::Vocabulary& v) {
            v.setOrder(group, order);
            return juce::String();
        });
        changed();
    });
}

void TagEditor::setColour(int colour)
{
    if (vocabulary().groups().empty())
        return;
    act([&] {
        session->edit([&](tags::Vocabulary& v) {
            v.setColour(group, colour);
            return juce::String();
        });
        changed();
    });
}

void TagEditor::askDeleteTag()
{
    if (tag.isEmpty() || !session)
        return;
    deletingGroup = false;
    if (usage(tag) == 0)
        return deleteNow();
    shownMode = Mode::deleting;
    rebuild();
}

void TagEditor::askDeleteGroup()
{
    if (vocabulary().groups().empty() || !session)
        return;
    deletingGroup = true;
    if (groupUsage(group) == 0)
        return deleteNow();
    shownMode = Mode::deleting;
    rebuild();
}

void TagEditor::deleteNow()
{
    act([this] {
        shownMode = Mode::overview;
        if (deletingGroup)
        {
            const auto name = vocabulary().groups()[(size_t)group].name;
            const auto result = session->removeGroup(group);
            report(result, "Group " + name + " deleted" + dot() + tracksText((int)result.before.size()) + " changed");
        }
        else
        {
            const auto gone = tag;
            const auto result = session->change({{tagedit::Change::Kind::remove, gone, {}}});
            report(result, gone + " deleted from " + tracksText((int)result.before.size()));
        }
        deletingGroup = false;
        changed();
    });
}

void TagEditor::pick(Picking what)
{
    if (!session || vocabulary().groups().empty())
        return;
    if (what != Picking::addTo && tag.isEmpty())
        return;
    if (what == Picking::mergeInto && tagedit::mergeTargets(vocabulary(), tag).isEmpty())
    {
        shownMode = Mode::overview;
        rebuild();
        return say("No other tag in " + vocabulary().groups()[(size_t)group].name + " to merge " + tag + " into");
    }
    picking = what;
    shownMode = Mode::picking;
    rebuild();
}

juce::StringArray TagEditor::choices() const
{
    if (shownMode != Mode::picking)
        return {};
    if (picking == Picking::mergeInto)
        return tagedit::mergeTargets(vocabulary(), tag);
    juce::StringArray out;
    for (size_t g = 0; g < vocabulary().groups().size(); ++g)
        if (picking == Picking::addTo || (int)g != group)
            out.add(vocabulary().groups()[g].name);
    return out;
}

void TagEditor::choose(const juce::String& choice)
{
    if (shownMode != Mode::picking || !choices().contains(choice))
        return;
    act([&] {
        shownMode = Mode::overview;
        if (picking == Picking::addTo)
        {
            addTarget = vocabulary().groupNamed(choice);
            return;
        }
        if (picking == Picking::mergeInto)
        {
            const auto from = tag;
            const auto result = session->change({{tagedit::Change::Kind::merge, from, choice}});
            if (result.error.isEmpty())
                tag = choice;
            report(result, from + " merged into " + choice + " on " + tracksText((int)result.before.size()));
            changed();
            return;
        }
        const auto moved = tag;
        const auto why = session->edit([&](tags::Vocabulary& v) { return v.moveTagTo(moved, v.groupNamed(choice)); });
        if (why.isNotEmpty())
            return say("Not moved: " + why);
        say(moved + " moved to " + choice);
        tag = {};
        changed();
    });
}

juce::StringArray TagEditor::shownSuggestions() const
{
    juce::StringArray out;
    for (const auto& found : tagedit::librarySuggestions(vocabulary(), library))
        out.add(found.tag);
    return out;
}

juce::StringArray TagEditor::suggestionsShown() const
{
    return shownSuggestions();
}

void TagEditor::addSuggestion(const juce::String& name)
{
    if (vocabulary().groups().empty())
        return;
    act([&] {
        const auto why = session->edit([&](tags::Vocabulary& v) { return v.addTag(addTarget, name); });
        if (why.isNotEmpty())
            return say("Not added: " + why);
        say(name + " is a tag of " + vocabulary().groups()[(size_t)addTarget].name + " now" + dot()
            + tracksText(usage(name)) + " have it");
        changed();
    });
}

void TagEditor::hideSuggestion(const juce::String& name)
{
    act([&] {
        session->edit([&](tags::Vocabulary& v) {
            v.hide(name);
            return juce::String();
        });
        say(name + " is hidden from the suggestions (the tracks keep it)");
        changed();
    });
}

void TagEditor::addAll()
{
    const auto all = shownSuggestions();
    if (all.isEmpty() || vocabulary().groups().empty())
        return;
    act([&] {
        juce::StringArray skipped;
        const auto why = session->edit([&](tags::Vocabulary& v) {
            int added = 0;
            for (const auto& name : all)
                if (const auto refusal = v.addTag(addTarget, name); refusal.isEmpty())
                    ++added;
                else
                    skipped.add(name + ": " + refusal);
            return added > 0 ? juce::String() : juce::String("none could be added");
        });
        if (why.isNotEmpty())
            return say("Not added: " + skipped.joinIntoString("; "));
        say(juce::String(all.size() - skipped.size()) + " tags added to " + vocabulary().groups()[(size_t)addTarget].name
            + (skipped.isEmpty() ? juce::String() : dot() + "skipped: " + skipped.joinIntoString("; ")));
        changed();
    });
}

bool TagEditor::canUndo() const
{
    return session && session->canUndo();
}

void TagEditor::undo()
{
    if (!canUndo())
        return;
    act([this] {
        session->undo();
        shownMode = Mode::overview;
        say("Undone");
        changed();
    });
}

void TagEditor::done()
{
    session.reset();
    shownMode = Mode::overview;
    rebuild();
    if (onClose)
        onClose();
}

// ---- What is shown --------------------------------------------------------------------------------------------

int TagEditor::groupAt(juce::Point<int> at) const
{
    for (size_t row = 0; row < groupRows.size(); ++row)
        if (groupRows[row]->getBounds().contains(at))
            return (int)row;
    return RowHover::none;
}

juce::Button& TagEditor::groupRow(int index)
{
    return *groupRows[(size_t)index];
}

juce::StringArray TagEditor::shownTags() const
{
    const auto& groups = vocabulary().groups();
    if (groups.empty())
        return {};
    return tags::ordered(groups[(size_t)group], library);
}

int TagEditor::countShown(const juce::String& name) const
{
    return vocabulary().groupOf(name) == group ? usage(name) : -1;
}

juce::String TagEditor::headText() const
{
    int tagCount = 0;
    for (const auto& g : vocabulary().groups())
        tagCount += g.tags.size();
    const auto groupCount = (int)vocabulary().groups().size();
    return tracksText((int)library.size()) + dot() + juce::String(groupCount) + (groupCount == 1 ? " group" : " groups")
           + dot() + juce::String(tagCount) + (tagCount == 1 ? " tag" : " tags") + dot() + "changes save at once";
}

juce::String TagEditor::dialogText() const
{
    juce::StringArray lines;
    const auto& groups = vocabulary().groups();
    if (groups.empty())
        return {};
    if (shownMode == Mode::confirmMerge)
    {
        lines.add("MERGE TAGS");
        lines.add(mergeTo + " is a tag of " + groups[(size_t)group].name + " already.");
        lines.add("Merge " + mergeFrom + " into " + mergeTo + "? " + tracksText(usage(mergeFrom)) + " change to "
                  + mergeTo + "; " + mergeFrom + " is no longer a tag. UNDO takes it back until you leave this page.");
    }
    else if (shownMode == Mode::deleting && deletingGroup)
    {
        const auto& g = groups[(size_t)group];
        const auto n = groupUsage(group);
        lines.add("DELETE GROUP");
        lines.add(g.name + " with " + juce::String(g.tags.size()) + (g.tags.size() == 1 ? " tag" : " tags"));
        lines.add("Used by " + tracksText(n));
        lines.add("Its tags are removed from those " + tracksText(n)
                  + ". Their other tags and the audio files stay as they are. You can UNDO until you leave this page.");
    }
    else if (shownMode == Mode::deleting)
    {
        const auto n = usage(tag);
        lines.add("DELETE TAG");
        lines.add(tag + " in " + groups[(size_t)group].name);
        lines.add("Used by " + tracksText(n));
        lines.add("The tag is removed from those " + tracksText(n)
                  + ". Their other tags and the audio files stay as they are. You can UNDO until you leave this page.");
    }
    return lines.joinIntoString("\n");
}

juce::String TagEditor::nameCaptionText() const
{
    const auto& groups = vocabulary().groups();
    const auto groupName = groups.empty() ? juce::String() : quoted(groups[(size_t)group].name).toUpperCase();
    switch (naming)
    {
        case Naming::newGroup: return "NEW GROUP";
        case Naming::renameGroup: return "RENAME GROUP " + groupName;
        case Naming::newTag: return "NEW TAG IN " + groupName;
        case Naming::renameTag: return "RENAME TAG IN " + groupName;
    }
    return {};
}

void TagEditor::rebuild()
{
    for (auto* keys : {&upKeys, &downKeys, &choiceKeys})
        for (auto& key : *keys)
            key->setLookAndFeel(nullptr);
    for (auto& row : rows)
        for (auto* key : {row.add.get(), row.hide.get()})
            key->setLookAndFeel(nullptr);
    groupRows.clear();
    upKeys.clear();
    downKeys.clear();
    swatches.clear();
    tiles.clear();
    newTagTile.reset();
    rows.clear();
    choiceKeys.clear();

    const auto& groups = vocabulary().groups();
    const auto outline = [this](juce::Graphics& g, juce::Rectangle<int> box, juce::Colour colour) {
        g.setColour(colour);
        g.drawRoundedRectangle(box.toFloat().reduced((float)line * outlineLines / 2), (float)line * cornerLines,
                               (float)line * outlineLines);
    };
    // A name over its count ("14 tags", "37 tracks"), as rows and tiles show them.
    const auto twoLines = [this](juce::Graphics& g, juce::Rectangle<int> inner, const juce::String& name, bool bold,
                                 const juce::String& count, juce::Colour ink, juce::Colour countInk) {
        const auto nameBox = inner.removeFromTop(juce::roundToInt((float)inner.getHeight() * 0.6f));
        g.setColour(ink);
        g.setFont(juce::FontOptions((float)line * nameText, bold ? juce::Font::bold : juce::Font::plain));
        g.drawFittedText(name, nameBox, juce::Justification::bottomLeft, 1, 0.8f);
        g.setColour(countInk);
        g.setFont(juce::FontOptions((float)line * countText));
        g.drawText(count, inner, juce::Justification::topLeft, true);
    };

    for (size_t g = 0; g < groups.size(); ++g)
    {
        const auto index = (int)g;
        groupRows.push_back(makeTile(
            [this, index, twoLines](juce::Graphics& gr, juce::Rectangle<int> box, keyface::Condition) {
                const auto& all = vocabulary().groups();
                if (index >= (int)all.size())
                    return;
                const auto selected = index == group;
                const auto face = listrow::faceOf(selected, hoveredGroup.isOn(index));
                gr.fillAll(face.ground);
                auto inner = box.reduced(juce::roundToInt((float)line * padLines), 0);
                const auto dotSize = (float)line * dotLines;
                const auto dotBox = inner.removeFromLeft(juce::roundToInt(dotSize * 2.2f));
                if (const auto colour = vocabulary().colourOf(index); colour >= 0)
                {
                    gr.setColour(palette::tagGroup(colour));
                    gr.fillEllipse(dotBox.toFloat().withSizeKeepingCentre(dotSize, dotSize).withX((float)dotBox.getX()));
                }
                const auto n = all[(size_t)index].tags.size();
                twoLines(gr, inner, all[(size_t)index].name, selected, juce::String(n) + (n == 1 ? " tag" : " tags"),
                         face.ink, face.sideInk);
            },
            [this, index] { selectGroup(index); }, groupContent));
        auto up = newKey(unicode("\xe2\x96\xb2"), [this, index] { moveGroup(index, -1); });
        auto down = newKey(unicode("\xe2\x96\xbc"), [this, index] { moveGroup(index, 1); });
        up->setEnabled(index > 0);
        down->setEnabled(index + 1 < (int)groups.size());
        up->setTooltip("Earlier on the deck");
        down->setTooltip("Later on the deck");
        groupContent.addAndMakeVisible(*up);
        groupContent.addAndMakeVisible(*down);
        upKeys.push_back(std::move(up));
        downKeys.push_back(std::move(down));
    }

    for (int c = -1; c < swatchCount; ++c)
        swatches.push_back(makeTile(
            [this, c, outline](juce::Graphics& gr, juce::Rectangle<int> box, keyface::Condition) {
                const auto corner = (float)line * cornerLines;
                if (c < 0)
                {
                    paintDashed(gr, box.toFloat().reduced(1.0f), corner, (float)line * dashLines, palette::mark);
                    gr.setColour(palette::textDim);
                    gr.setFont(juce::FontOptions((float)line * countText * 0.85f));
                    gr.drawText("none", box, juce::Justification::centred, false);
                }
                else
                {
                    gr.setColour(palette::tagGroup(c));
                    gr.fillRoundedRectangle(box.toFloat().reduced((float)line * outlineLines * 1.5f), corner);
                }
                if (!vocabulary().groups().empty() && vocabulary().colourOf(group) == c)
                    outline(gr, box, palette::text);
            },
            [this, c] { setColour(c); }, *this));

    for (const auto& name : shownTags())
        tiles.push_back(makeTile(
            [this, name, twoLines](juce::Graphics& gr, juce::Rectangle<int> box, keyface::Condition key) {
                const auto selected = name == tag;
                const auto renaming = selected && shownMode == Mode::naming && naming == Naming::renameTag;
                key.lit = renaming;
                key.here = selected;
                const auto face = keyface::faceOf(keyface::stateOf(key), palette::lit);
                surface::paintKey(gr, box.toFloat(), face);
                const auto n = usage(name);
                twoLines(gr, box.reduced(juce::roundToInt((float)line * padLines), juce::roundToInt((float)line * padLines * 0.6f)),
                         renaming ? field.getText() : name, selected,
                         renaming ? "renaming, " + tracksText(n) + " follow" : tracksText(n), face.inkSeen(),
                         face.inkSeen().withMultipliedAlpha(countAlpha));
            },
            [this, name] { selectTag(name); }, tileContent));
    if (!groups.empty())
        newTagTile = makeTile(
            [this](juce::Graphics& gr, juce::Rectangle<int> box, keyface::Condition key) {
                // An empty place, a key only while it is touched (as the "+ tag" chip).
                const auto state = keyface::stateOf(key);
                if (state == keyface::State::idle)
                    paintDashed(gr, box.toFloat().reduced(1.0f), (float)line * cornerLines, (float)line * dashLines,
                                palette::selected.withAlpha(0.7f));
                else
                    surface::paintKey(gr, box.toFloat(), keyface::faceOf(state, {}));
                gr.setColour(palette::selected);
                gr.setFont(juce::FontOptions((float)line * nameText, juce::Font::bold));
                gr.drawText("+ NEW TAG", box, juce::Justification::centred, false);
            },
            [this] { startNaming(Naming::newTag); }, tileContent);

    for (const auto& name : shownSuggestions())
    {
        Row row;
        row.name = name;
        row.add = newKey("+ ADD", [this, name] { addSuggestion(name); });
        style(*row.add, palette::selected, palette::background);
        row.add->setTooltip("Make " + name + " a tag of the group below");
        row.hide = newKey("HIDE", [this, name] { hideSuggestion(name); });
        row.hide->setTooltip("Do not suggest " + name + " again (the tracks keep it)");
        rowContent->addAndMakeVisible(*row.add);
        rowContent->addAndMakeVisible(*row.hide);
        rows.push_back(std::move(row));
    }

    if (shownMode == Mode::picking)
        for (const auto& choice : choices())
        {
            auto key = newKey(choice, [this, choice] { choose(choice); });
            overlay->addAndMakeVisible(*key);
            choiceKeys.push_back(std::move(key));
        }

    showKeys();
    resized();
    repaint();
}

// Which keys are there and which may act, for the mode and the selection.
void TagEditor::showKeys()
{
    const auto isOpen_ = session.has_value();
    const auto& groups = vocabulary().groups();
    const auto hasGroup = isOpen_ && !groups.empty();
    const auto hasTag = hasGroup && tag.isNotEmpty();
    const auto overview = shownMode != Mode::naming;
    const auto manualOrder = hasGroup && groups[(size_t)group].order == tags::Order::manual;
    const auto shownList = shownTags();
    const auto at = shownList.indexOf(tag);

    for (auto* key : {&renameGroupKey, &deleteGroupKey, &newGroupKey, &renameTagKey, &earlier, &later, &moveTo,
                      &mergeKey, &deleteTagKey, &addToKey, &addAllButton})
        key->setVisible(overview);
    for (auto& s : swatches)
        s->setVisible(overview);
    rowView.setVisible(overview);

    undoButton.setEnabled(canUndo());
    renameGroupKey.setEnabled(hasGroup);
    deleteGroupKey.setEnabled(hasGroup);
    newGroupKey.setEnabled(isOpen_);
    renameTagKey.setEnabled(hasTag);
    earlier.setEnabled(hasTag && manualOrder && at > 0);
    later.setEnabled(hasTag && manualOrder && at >= 0 && at + 1 < shownList.size());
    for (auto* key : {&earlier, &later})
        key->setTooltip(manualOrder ? juce::String() : juce::String("ORDER: MANUAL to move a tag by hand"));
    moveTo.setEnabled(hasTag && groups.size() > 1);
    mergeKey.setEnabled(hasTag && !tagedit::mergeTargets(vocabulary(), tag).isEmpty());
    deleteTagKey.setEnabled(hasTag);
    addToKey.setButtonText(hasGroup ? groups[(size_t)addTarget].name + unicode(" \xe2\x96\xbe") : juce::String("no group"));
    addToKey.setEnabled(hasGroup);
    const auto found = (int)rows.size();
    addAllButton.setButtonText("ADD ALL " + juce::String(found));
    addAllButton.setEnabled(hasGroup && found > 0);
    for (auto* key : {&manual, &az, &mostUsed})
    {
        const auto order = key == &manual ? tags::Order::manual : key == &az ? tags::Order::az : tags::Order::mostUsed;
        const auto lit = hasGroup && groups[(size_t)group].order == order;
        key->setEnabled(hasGroup);
        key->setToggleState(lit, juce::dontSendNotification);
    }

    field.setVisible(shownMode == Mode::naming);
    keyboardPanel.setVisible(shownMode == Mode::naming);

    const auto dialogUp = shownMode == Mode::deleting || shownMode == Mode::confirmMerge || shownMode == Mode::picking;
    overlay->setVisible(dialogUp);
    if (dialogUp)
        overlay->toFront(false);
    const auto deleting = shownMode == Mode::deleting;
    holdToDelete.setVisible(deleting);
    holdToDelete.setButtonText(unicode("HOLD TO DELETE \xc2\xb7 1 s"));
    const auto n = deleting && !deletingGroup ? usage(tag) : 0;
    showTracks.setVisible(deleting && !deletingGroup);
    showTracks.setButtonText("SHOW THE " + withThousands(n) + (n == 1 ? " TRACK" : " TRACKS"));
    mergeInstead.setVisible(deleting && !deletingGroup && !tagedit::mergeTargets(vocabulary(), tag).isEmpty());
    mergeYes.setVisible(shownMode == Mode::confirmMerge);
    cancelKey.setVisible(dialogUp);
}

// ---- Layout ---------------------------------------------------------------------------------------------------

void TagEditor::resized()
{
    const auto gap = juce::roundToInt((float)line * gapLines);
    auto area = getLocalBounds().reduced(gap);
    head = area.removeFromTop(juce::roundToInt((float)line * headLines));
    {
        auto row = head.reduced(gap / 2);
        const auto keyWidth = juce::roundToInt((float)line * 4.5f);
        back.setBounds(row.removeFromLeft(keyWidth));
        doneButton.setBounds(row.removeFromRight(keyWidth));
        row.removeFromRight(gap);
        undoButton.setBounds(row.removeFromRight(juce::roundToInt((float)line * 3.5f)));
    }
    look.letterHeight = (float)line * letterLines;
    for (auto* view : {&groupView, &tileView, &rowView})
        view->setScrollBarThickness(juce::jmax(1, juce::roundToInt((float)line * gapLines)));
    area.removeFromTop(gap);
    overlay->setBounds(getLocalBounds());
    if (shownMode == Mode::naming)
        layoutNaming(area);
    else
        layoutOverview(area);
    layoutDialog();
}

void TagEditor::layoutGroups(juce::Rectangle<int> area)
{
    const auto gap = juce::roundToInt((float)line * gapLines);
    const auto rowHeight = juce::roundToInt((float)line * rowLines);
    groupView.setBounds(area);
    const auto total = (int)groupRows.size() * rowHeight;
    const auto width = area.getWidth() - (total > area.getHeight() ? groupView.getScrollBarThickness() : 0);
    const auto arrow = juce::roundToInt((float)rowHeight * arrowShare * 1.4f);
    const auto keyHeight = juce::roundToInt((float)rowHeight * arrowShare * 1.15f);
    int y = 0;
    for (size_t i = 0; i < groupRows.size(); ++i)
    {
        const juce::Rectangle<int> row(0, y, width, rowHeight);
        groupRows[i]->setBounds(row);
        auto keys = row.reduced(gap);
        downKeys[i]->setBounds(keys.removeFromRight(arrow).withSizeKeepingCentre(arrow, keyHeight));
        keys.removeFromRight(gap / 2);
        upKeys[i]->setBounds(keys.removeFromRight(arrow).withSizeKeepingCentre(arrow, keyHeight));
        upKeys[i]->toFront(false);
        downKeys[i]->toFront(false);
        y += rowHeight;
    }
    groupContent.setSize(width, y);
}

void TagEditor::layoutTiles(juce::Rectangle<int> area, int columns)
{
    const auto gap = juce::roundToInt((float)line * gapLines);
    const auto tileHeight = juce::roundToInt((float)line * tileLines);
    tileView.setBounds(area);
    const auto count = (int)tiles.size() + (newTagTile != nullptr ? 1 : 0);
    const auto rowsUsed = (count + columns - 1) / columns;
    const auto height = juce::jmax(0, rowsUsed * (tileHeight + gap) - gap);
    const auto width = area.getWidth() - (height > area.getHeight() ? tileView.getScrollBarThickness() : 0);
    const auto tileWidth = (width - gap * (columns - 1)) / juce::jmax(1, columns);
    for (int i = 0; i < count; ++i)
    {
        const juce::Rectangle<int> box((i % columns) * (tileWidth + gap), (i / columns) * (tileHeight + gap), tileWidth,
                                       tileHeight);
        if (i < (int)tiles.size())
            tiles[(size_t)i]->setBounds(box);
        else
            newTagTile->setBounds(box);
    }
    tileContent.setSize(width, height);
}

void TagEditor::layoutRows(juce::Rectangle<int> area)
{
    const auto gap = juce::roundToInt((float)line * gapLines);
    const auto rowHeight = juce::roundToInt((float)line * rowLines);
    rowView.setBounds(area);
    const auto total = (int)rows.size() * (rowHeight + gap / 2);
    const auto width = area.getWidth() - (total > area.getHeight() ? rowView.getScrollBarThickness() : 0);
    int y = 0;
    for (auto& row : rows)
    {
        auto box = juce::Rectangle<int>(0, y, width, rowHeight).reduced(gap);
        row.hide->setBounds(box.removeFromRight(juce::roundToInt((float)line * 3.0f)));
        box.removeFromRight(gap);
        row.add->setBounds(box.removeFromRight(juce::roundToInt((float)line * 3.6f)));
        y += rowHeight + gap / 2;
    }
    rowContent->setSize(width, y);
}

void TagEditor::layoutOverview(juce::Rectangle<int> area)
{
    const auto gap = juce::roundToInt((float)line * gapLines);
    const auto pad = juce::roundToInt((float)line * padLines);
    const auto keyHeight = juce::roundToInt((float)line * keyLines);
    const auto caption = juce::roundToInt((float)line * captionLines);
    const auto orderWidth = juce::roundToInt((float)line * 4.6f);

    groupsBox = area.removeFromLeft(juce::roundToInt((float)area.getWidth() * groupsShare));
    area.removeFromLeft(gap);
    foundBox = area.removeFromRight(juce::roundToInt((float)getWidth() * foundShare));
    area.removeFromRight(gap);
    tagsBox = area;

    // 1 GROUPS
    auto g = groupsBox.reduced(pad);
    groupCaption = g.removeFromTop(caption);
    g.removeFromTop(gap);
    newGroupKey.setBounds(g.removeFromBottom(keyHeight));
    g.removeFromBottom(gap);
    {
        auto keys = g.removeFromBottom(keyHeight);
        const auto half = (keys.getWidth() - gap) / 2;
        renameGroupKey.setBounds(keys.removeFromLeft(half));
        keys.removeFromLeft(gap);
        deleteGroupKey.setBounds(keys);
    }
    g.removeFromBottom(gap);
    {
        const auto strip = g.removeFromBottom(juce::roundToInt((float)line * swatchLines));
        const auto size = juce::jmin(strip.getHeight(), (strip.getWidth() - gap * swatchCount) / (swatchCount + 1));
        // "none" last, as in the mockup.
        for (size_t i = 0; i < swatches.size(); ++i)
        {
            const auto slot = i == 0 ? swatchCount : (int)i - 1;
            swatches[i]->setBounds(strip.getX() + slot * (size + gap), strip.getY(), size, size);
        }
        colourCaption = g.removeFromBottom(caption);
    }
    g.removeFromBottom(gap);
    layoutGroups(g);

    // 2 TAGS
    auto t = tagsBox.reduced(pad);
    {
        auto keys = t.removeFromTop(caption + gap);
        mostUsed.setBounds(keys.removeFromRight(orderWidth));
        az.setBounds(keys.removeFromRight(orderWidth));
        manual.setBounds(keys.removeFromRight(orderWidth));
        keys.removeFromRight(gap);
        orderCaption = keys.removeFromRight(juce::roundToInt((float)line * 3.0f));
        tagCaption = keys;
    }
    t.removeFromTop(gap);
    {
        auto keys = t.removeFromBottom(keyHeight);
        const auto half = (keys.getWidth() - gap) / 2;
        mergeKey.setBounds(keys.removeFromLeft(half));
        keys.removeFromLeft(gap);
        deleteTagKey.setBounds(keys);
    }
    t.removeFromBottom(gap);
    {
        auto keys = t.removeFromBottom(keyHeight);
        const auto quarter = (keys.getWidth() - 3 * gap) / 4;
        for (auto* key : {&renameTagKey, &earlier, &later, &moveTo})
        {
            key->setBounds(keys.removeFromLeft(quarter));
            keys.removeFromLeft(gap);
        }
    }
    t.removeFromBottom(gap);
    selectedLine = t.removeFromBottom(juce::roundToInt((float)line * (bigName + 0.9f)));
    t.removeFromBottom(gap);
    layoutTiles(t, tileColumns);

    // 3 FOUND
    auto f = foundBox.reduced(pad);
    foundCaption = f.removeFromTop(caption);
    foundNote = f.removeFromTop(juce::roundToInt((float)line * 1.6f));
    addAllButton.setBounds(f.removeFromBottom(keyHeight));
    f.removeFromBottom(gap);
    addToKey.setBounds(f.removeFromBottom(keyHeight));
    addCaption = f.removeFromBottom(caption);
    f.removeFromBottom(gap);
    layoutRows(f);
}

// Mockup 2: the lists keep the top, the found column gives way; the name strip and the keyboard take the bottom.
void TagEditor::layoutNaming(juce::Rectangle<int> area)
{
    const auto gap = juce::roundToInt((float)line * gapLines);
    const auto pad = juce::roundToInt((float)line * padLines);
    const auto caption = juce::roundToInt((float)line * captionLines);
    const auto orderWidth = juce::roundToInt((float)line * 4.6f);
    auto top = area.removeFromTop(juce::roundToInt((float)area.getHeight() * namingTopShare));
    area.removeFromTop(gap);

    groupsBox = top.removeFromLeft(juce::roundToInt((float)top.getWidth() * groupsShare));
    top.removeFromLeft(gap);
    tagsBox = top;
    foundBox = {};
    auto g = groupsBox.reduced(pad);
    groupCaption = g.removeFromTop(caption);
    g.removeFromTop(gap);
    layoutGroups(g);
    auto t = tagsBox.reduced(pad);
    auto keys = t.removeFromTop(caption + gap);
    mostUsed.setBounds(keys.removeFromRight(orderWidth));
    az.setBounds(keys.removeFromRight(orderWidth));
    manual.setBounds(keys.removeFromRight(orderWidth));
    keys.removeFromRight(gap);
    orderCaption = keys.removeFromRight(juce::roundToInt((float)line * 3.0f));
    tagCaption = keys;
    t.removeFromTop(gap);
    layoutTiles(t, namingTileColumns);

    auto strip = area.reduced(pad, 0);
    auto fieldRow = strip.removeFromTop(juce::roundToInt((float)line * fieldLines));
    nameCaption = fieldRow.removeFromLeft(juce::roundToInt((float)fieldRow.getWidth() * 0.1f));
    nameNote = fieldRow.removeFromRight(juce::roundToInt((float)fieldRow.getWidth() * 0.19f)).withTrimmedLeft(gap);
    field.setBounds(fieldRow);
    field.setFont(juce::FontOptions((float)line * fieldText));
    field.setIndents(pad, juce::jmax(0, (fieldRow.getHeight() - juce::roundToInt((float)line * fieldText * 1.2f)) / 2));
    field.applyFontToAllText(juce::FontOptions((float)line * fieldText));
    strip.removeFromTop(gap);
    keyboardPanel.setBounds(strip);
}

void TagEditor::layoutDialog()
{
    const auto gap = juce::roundToInt((float)line * gapLines);
    const auto pad = juce::roundToInt((float)line * padLines * 1.6f);
    const auto keyHeight = juce::roundToInt((float)line * keyLines);
    const auto isPicking = shownMode == Mode::picking;
    dialog = getLocalBounds().withSizeKeepingCentre(juce::roundToInt((float)getWidth() * dialogWidthShare),
                                                    juce::roundToInt((float)line * (isPicking ? pickerLines : dialogLines)));
    auto inner = dialog.reduced(pad);
    auto bottom = inner.removeFromBottom(juce::roundToInt((float)keyHeight * 1.4f));
    cancelKey.setBounds(bottom.removeFromRight(juce::roundToInt((float)bottom.getWidth() * 0.26f)));
    bottom.removeFromRight(gap);
    holdToDelete.setBounds(bottom);
    mergeYes.setBounds(bottom);
    inner.removeFromBottom(pad);
    auto keys = inner.removeFromBottom(keyHeight);
    showTracks.setBounds(keys.removeFromLeft(juce::roundToInt((float)keys.getWidth() * 0.43f)));
    keys.removeFromLeft(gap);
    mergeInstead.setBounds(keys.removeFromLeft(juce::roundToInt((float)keys.getWidth() * 0.9f)));

    if (!isPicking)
        return;
    auto list = dialog.reduced(pad).withTrimmedTop(juce::roundToInt((float)line * 2.0f));
    list.removeFromBottom(juce::roundToInt((float)keyHeight * 1.4f) + pad);
    const auto width = (list.getWidth() - gap * (pickerColumns - 1)) / pickerColumns;
    for (size_t i = 0; i < choiceKeys.size(); ++i)
        choiceKeys[i]->setBounds(list.getX() + (int)(i % pickerColumns) * (width + gap),
                                 list.getY() + (int)(i / pickerColumns) * (keyHeight + gap), width, keyHeight);
}

// ---- Painting -------------------------------------------------------------------------------------------------

void TagEditor::paint(juce::Graphics& g)
{
    g.fillAll(palette::background);
    const auto corner = (float)line * cornerLines;
    const auto pad = juce::roundToInt((float)line * padLines);
    const juce::Font captionFont(juce::FontOptions((float)line * captionText, juce::Font::bold));
    const juce::Font note(juce::FontOptions((float)line * countText));
    const auto box = [&](juce::Rectangle<int> r) {
        if (r.isEmpty())
            return;
        g.setColour(palette::panel);
        g.fillRoundedRectangle(r.toFloat(), corner);
        g.setColour(palette::outline);
        g.drawRoundedRectangle(r.toFloat().reduced(0.5f), corner, 1.0f);
    };
    const auto numbered = [&](juce::Rectangle<int> r, int number, const juce::String& text) {
        if (r.isEmpty())
            return;
        const auto circle = r.removeFromLeft(r.getHeight()).toFloat().reduced((float)r.getHeight() * 0.18f);
        g.setColour(palette::mark);
        g.fillEllipse(circle);
        g.setColour(palette::text);
        g.setFont(captionFont);
        g.drawText(juce::String(number), circle, juce::Justification::centred, false);
        r.removeFromLeft(pad / 2);
        g.setColour(palette::textDim);
        g.drawFittedText(text, r, juce::Justification::centredLeft, 1, 0.8f);
    };

    box(head);
    {
        auto row = head.withLeft(back.getRight() + pad).withRight(undoButton.getX() - pad);
        const juce::Font title(juce::FontOptions((float)line * titleText, juce::Font::bold));
        g.setColour(palette::selected);
        g.setFont(title);
        const auto titleWidth = juce::roundToInt(juce::GlyphArrangement::getStringWidth(title, "EDIT TAGS")) + pad;
        g.drawText("EDIT TAGS", row.removeFromLeft(titleWidth), juce::Justification::centredLeft, false);
        g.setColour(palette::textDim);
        g.setFont(juce::FontOptions((float)line * headText_));
        g.drawText(headText(), row, juce::Justification::centredLeft, true);
    }

    const auto& groups = vocabulary().groups();
    const auto groupName = groups.empty() ? juce::String() : groups[(size_t)group].name;
    box(groupsBox);
    g.setColour(palette::well);
    g.fillRect(groupView.getBounds());
    numbered(groupCaption, 1, "GROUPS" + dot() + "order = order on the deck");
    box(tagsBox);
    numbered(tagCaption, 2, "TAGS IN " + quoted(groupName).toUpperCase());
    g.setFont(captionFont);
    g.setColour(palette::textDim);
    g.drawText("ORDER", orderCaption, juce::Justification::centredRight, false);

    if (shownMode == Mode::naming)
    {
        g.setFont(captionFont);
        g.drawFittedText(nameCaptionText(), nameCaption, juce::Justification::centredLeft, 2, 0.8f);
        g.setFont(note);
        const auto text = naming == Naming::renameTag
                              ? "Changes the name on all " + tracksText(usage(tag))
                                    + ". Same name as another tag in this group would merge them: asked first."
                          : naming == Naming::newTag
                              ? juce::String("A new tag of this group. A name is unique across groups, no commas.")
                              : juce::String("A group's name, unique. Its place is its place on the deck.");
        g.drawFittedText(text, nameNote, juce::Justification::centredLeft, 3, 0.9f);
        return;
    }

    g.setFont(captionFont);
    g.setColour(palette::textDim);
    g.drawText("COLOUR OF " + quoted(groupName).toUpperCase(), colourCaption, juce::Justification::bottomLeft, true);

    // The selected tag under the tiles.
    auto sel = selectedLine;
    g.setColour(palette::outline);
    g.fillRect(sel.removeFromTop(1));
    if (tag.isNotEmpty())
    {
        const juce::Font big(juce::FontOptions((float)line * bigName, juce::Font::bold));
        g.setFont(big);
        g.setColour(palette::text);
        const auto width = juce::roundToInt(juce::GlyphArrangement::getStringWidth(big, tag)) + pad;
        g.drawText(tag, sel.removeFromLeft(width), juce::Justification::centredLeft, true);
        g.setFont(juce::FontOptions((float)line * 0.7f));
        g.setColour(palette::textDim);
        g.drawText("used by " + tracksText(usage(tag)) + dot() + "group " + groupName, sel, juce::Justification::centredLeft, true);
    }
    else
    {
        g.setFont(note);
        g.setColour(palette::textDim);
        g.drawText(groups.empty() ? juce::String("No group yet: + NEW GROUP") : "No tag in " + groupName + " yet: + NEW TAG",
                   sel, juce::Justification::centredLeft, true);
    }

    box(foundBox);
    numbered(foundCaption, 3, "FOUND IN YOUR LIBRARY, NOT YET A TAG");
    const auto freeTracks = (int)std::count_if(library.begin(), library.end(), [this](const juce::StringArray& myTags) {
        return !tags::freeTags(myTags, vocabulary()).isEmpty();
    });
    g.setFont(note);
    g.setColour(palette::textDim);
    g.drawFittedText("Free-text MY TAGS values on " + tracksText(freeTracks) + ". ADD makes a tag in "
                         + quoted(groups.empty() ? juce::String() : groups[(size_t)addTarget].name) + " and links those tracks.",
                     foundNote, juce::Justification::topLeft, 2, 0.9f);
    g.setFont(captionFont);
    g.drawText("ADD GOES TO GROUP", addCaption, juce::Justification::bottomLeft, false);
    if (rows.empty())
    {
        g.setFont(note);
        g.drawFittedText("Nothing found: every free text value is a tag or hidden",
                         rowView.getBounds().withHeight(line * 2), juce::Justification::topLeft, 2, 0.9f);
    }
}

void TagEditor::paintRows(juce::Graphics& g)
{
    const auto gap = juce::roundToInt((float)line * gapLines);
    const auto rowHeight = juce::roundToInt((float)line * rowLines);
    const auto pad = juce::roundToInt((float)line * padLines);
    const auto found = tagedit::librarySuggestions(vocabulary(), library);
    int y = 0;
    for (size_t i = 0; i < rows.size() && i < found.size(); ++i)
    {
        const juce::Rectangle<int> box(0, y, rowContent->getWidth(), rowHeight);
        g.setColour(palette::key);
        g.fillRoundedRectangle(box.toFloat(), (float)line * cornerLines);
        auto text = box.withRight(rows[i].add->getX()).reduced(pad, juce::roundToInt((float)pad * 0.6f));
        const auto nameBox = text.removeFromTop(juce::roundToInt((float)text.getHeight() * 0.6f));
        g.setColour(palette::text);
        g.setFont(juce::FontOptions((float)line * nameText));
        g.drawFittedText(found[i].tag, nameBox, juce::Justification::bottomLeft, 1, 0.8f);
        g.setColour(palette::textDim);
        g.setFont(juce::FontOptions((float)line * countText));
        g.drawText(tracksText(found[i].tracks), text, juce::Justification::topLeft, true);
        y += rowHeight + gap / 2;
    }
}

void TagEditor::paintOverlay(juce::Graphics& g)
{
    g.fillAll(palette::background.withAlpha(scrimAlpha));
    const auto corner = (float)line * cornerLines * 1.5f;
    const auto danger = shownMode == Mode::deleting;
    g.setColour(palette::panel);
    g.fillRoundedRectangle(dialog.toFloat(), corner);
    g.setColour(danger ? palette::rec : palette::selected);
    g.drawRoundedRectangle(dialog.toFloat().reduced(1.0f), corner, (float)line * outlineLines);

    const auto pad = juce::roundToInt((float)line * padLines * 1.6f);
    auto inner = dialog.reduced(pad);
    const juce::Font captionFont(juce::FontOptions((float)line * 0.65f, juce::Font::bold));

    if (shownMode == Mode::picking)
    {
        g.setFont(captionFont);
        g.setColour(palette::selected);
        const auto title = picking == Picking::mergeInto
                               ? "MERGE " + quoted(tag) + unicode(" INTO \xe2\x80\xa6") + dot() + "same group only"
                           : picking == Picking::moveTo ? "MOVE " + quoted(tag) + " TO GROUP"
                                                        : juce::String("ADD GOES TO GROUP");
        g.drawText(title, inner.removeFromTop(juce::roundToInt((float)line * 1.4f)), juce::Justification::centredLeft, true);
        return;
    }

    const auto lines = juce::StringArray::fromLines(dialogText());
    if (lines.size() < 3)
        return;
    g.setFont(captionFont);
    g.setColour(danger ? palette::rec : palette::selected);
    g.drawText(lines[0], inner.removeFromTop(juce::roundToInt((float)line * 1.2f)), juce::Justification::centredLeft, false);
    if (danger && lines.size() >= 4)
    {
        // "Vocal in Components": the name large, its group after it.
        const auto row = inner.removeFromTop(juce::roundToInt((float)line * dialogName * 1.3f));
        const auto name = deletingGroup ? vocabulary().groups()[(size_t)group].name : tag;
        const juce::Font big(juce::FontOptions((float)line * dialogName, juce::Font::bold));
        g.setFont(big);
        g.setColour(palette::text);
        const auto width = juce::roundToInt(juce::GlyphArrangement::getStringWidth(big, name)) + pad / 2;
        g.drawText(name, row.withWidth(width), juce::Justification::centredLeft, false);
        g.setFont(juce::FontOptions((float)line * 1.05f));
        g.setColour(palette::textDim);
        g.drawText(lines[1].substring(name.length()).trim(), row.withTrimmedLeft(width), juce::Justification::centredLeft, true);
        g.setFont(juce::FontOptions((float)line * dialogUsed, juce::Font::bold));
        g.setColour(palette::selected);
        g.drawText(lines[2], inner.removeFromTop(juce::roundToInt((float)line * dialogUsed * 1.5f)),
                   juce::Justification::centredLeft, false);
        g.setFont(juce::FontOptions((float)line * bodyText));
        g.setColour(palette::text);
        g.drawFittedText(lines[3], inner.removeFromTop(juce::roundToInt((float)line * 2.4f)), juce::Justification::topLeft, 3, 1.0f);
        return;
    }
    g.setFont(juce::FontOptions((float)line * 1.05f, juce::Font::bold));
    g.setColour(palette::text);
    g.drawFittedText(lines[1], inner.removeFromTop(juce::roundToInt((float)line * 1.8f)), juce::Justification::centredLeft, 1, 0.9f);
    g.setFont(juce::FontOptions((float)line * bodyText));
    g.drawFittedText(lines[2], inner.removeFromTop(juce::roundToInt((float)line * 3.0f)), juce::Justification::topLeft, 3, 1.0f);
}
