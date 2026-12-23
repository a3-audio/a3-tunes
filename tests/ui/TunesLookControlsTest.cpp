// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// TunesLook's fields, combo boxes, menus, scrollbars, table header and tooltips, painted, and their pixels read.
#include "UiTestImages.h"
#include "ui/CuePage.h"
#include "ui/HotCues.h"
#include "ui/KeyFace.h"
#include "ui/LibraryList.h"
#include "ui/ListRow.h"
#include "ui/Palette.h"
#include "ui/TunesLook.h"

#include <gtest/gtest.h>

#include <functional>

namespace
{
using juce::Colour;
using juce::Image;
using juce::Rectangle;

constexpr int width = 160, height = 34;

TunesLook& look() { return dynamic_cast<TunesLook&>(juce::LookAndFeel::getDefaultLookAndFeel()); }

Image canvas(int w, int h, const std::function<void(juce::Graphics&)>& draw)
{
    Image image(Image::ARGB, w, h, true);
    juce::Graphics g(image);
    g.fillAll(palette::panel);
    draw(g);
    return image;
}

Image paint(juce::Component& part)
{
    return canvas(part.getWidth(), part.getHeight(), [&](auto& g) { part.paintEntireComponent(g, true); });
}

bool near(Colour a, Colour b, int most = 24)
{
    return std::abs(a.getRed() - b.getRed()) + std::abs(a.getGreen() - b.getGreen()) + std::abs(a.getBlue() - b.getBlue()) < most;
}

int count(const Image& image, Rectangle<int> area, const std::function<bool(Colour)>& wanted)
{
    int found = 0;
    for (int y = area.getY(); y < area.getBottom(); ++y)
        for (int x = area.getX(); x < area.getRight(); ++x)
            found += wanted(image.getPixelAt(x, y)) ? 1 : 0;
    return found;
}

float brightest(const Image& image, Rectangle<int> area)
{
    float most = 0.0f;
    count(image, area, [&](Colour c) {
        most = std::max(most, c.getBrightness());
        return false;
    });
    return most;
}

// The face of a key-like part: its colour near the top and near the bottom at `x`.
void expectFace(const Image& image, int x, keyface::State state, const char* what)
{
    const auto face = keyface::faceOf(state, {});
    EXPECT_TRUE(near(image.getPixelAt(x, 4), face.top)) << what << " top " << image.getPixelAt(x, 4).toString();
    EXPECT_TRUE(near(image.getPixelAt(x, image.getHeight() - 5), face.bottom))
        << what << " bottom " << image.getPixelAt(x, image.getHeight() - 5).toString();
}

void dress(juce::TextEditor& field, const juce::String& text)
{
    field.setSize(width, height);
    field.setJustification(juce::Justification::centredLeft);
    field.setTextToShowWhenEmpty("Search title, artist, tags", palette::textDim);
    field.setText(text, juce::dontSendNotification);
}

struct Box : juce::ComboBox
{
    Box()
    {
        setSize(width, height);
        addItemList({"1/4", "1/8", "1/16"}, 1);
        setSelectedId(3, juce::dontSendNotification);
    }
    Image picture(bool down = false)
    {
        return canvas(width, height, [&](auto& g) {
            look().drawComboBox(g, width, height, down, 0, 0, 0, 0, *this);
        });
    }
};

struct MenuRow
{
    bool ticked = false, highlighted = false, enabled = true;
    Colour ink{};
};

Image paintRow(const MenuRow& row)
{
    juce::PopupMenu::Item item("Artist");
    item.itemID = 1;
    item.isTicked = row.ticked;
    item.isEnabled = row.enabled;
    item.colour = row.ink;
    return canvas(width, height, [&](auto& g) {
        look().drawPopupMenuItemWithOptions(g, {width, height}, row.highlighted, item, {});
    });
}

// The row's ground is this, from its first to its last pixel column and row.
void expectRowGround(const Image& image, Colour ground, const char* what)
{
    for (const auto x : {0, width - 1})
        for (const auto y : {0, height / 2, height - 1})
            EXPECT_EQ(image.getPixelAt(x, y), ground) << what << " at " << x << ", " << y;
}

Image paintScrollbar(bool over, bool down, int thumb = 100, int thick = 10)
{
    juce::ScrollBar bar(true);
    return canvas(thick, 200, [&](auto& g) { look().drawScrollbar(g, bar, 0, 0, thick, 200, true, 20, thumb, over, down); });
}

struct Header : juce::TableHeaderComponent
{
    static constexpr int column = 100;
    Header()
    {
        setSize(3 * column, height);
        for (int id = 1; id <= 3; ++id)
            addColumn(id == 2 ? "Artist" : "Title", id, column, 30, -1, defaultFlags);
    }
    static Rectangle<int> at(int index) { return {index * column, 0, column, height}; }
};

Image paintColumn(bool over, bool down, int flags = 0)
{
    Header header;
    return canvas(Header::column, height, [&](auto& g) {
        look().drawTableHeaderColumn(g, header, "Artist", 2, Header::column, height, over, down, flags);
    });
}

juce::TableHeaderComponent* headerIn(juce::Component& parent)
{
    for (auto* child : parent.getChildren())
    {
        if (auto* header = dynamic_cast<juce::TableHeaderComponent*>(child))
            return header;
        if (auto* header = headerIn(*child))
            return header;
    }
    return nullptr;
}
} // namespace

// ---- fields ------------------------------------------------------------------------------------------------------

TEST(TunesLookControls, AFieldIsAWell)
{
    juce::TextEditor field;
    dress(field, {});
    const auto image = paint(field);
    EXPECT_EQ(image.getPixelAt(width - 10, height / 2), palette::well);
    EXPECT_EQ(image.getPixelAt(0, 0), palette::panel) << "round corners: the page shows";
    EXPECT_TRUE(near(image.getPixelAt(width / 2, height - 1), palette::panel.overlaidWith(palette::wellLip))) << "a light lip";
    EXPECT_GT(brightest(image, field.getLocalBounds().reduced(6)), 0.4f) << "the hint";
}

TEST(TunesLookControls, AFieldTypedIntoHasAThinLightLine)
{
    const Rectangle<float> area(0, 0, width, height);
    const auto picture = [&](bool typing, bool enabled) {
        return canvas(width, height, [&](auto& g) { TunesLook::paintFieldState(g, area, typing, enabled, false); });
    };
    const auto typing = picture(true, true);
    for (const auto point : {juce::Point<int>(width / 2, 0), {width / 2, height - 1}, {0, height / 2}, {width - 1, height / 2}})
        EXPECT_TRUE(near(typing.getPixelAt(point.x, point.y), palette::focusLine)) << point.toString();
    EXPECT_EQ(typing.getPixelAt(width / 2, 2), palette::panel) << "one pixel, not two";
    EXPECT_EQ(picture(false, true).getPixelAt(width / 2, 0), palette::panel) << "no line at rest";
}

// A well on a list's ground, as dark as itself: without a line nobody sees where to type.
TEST(TunesLookControls, AFieldInAListHasAQuietLineAtRest)
{
    juce::TextEditor field;
    dress(field, {});
    EXPECT_NE(paint(field).getPixelAt(0, height / 2), palette::outline) << "none on a page";
    field.getProperties().set(TunesLook::inList, true);
    const auto image = paint(field);
    for (const auto point : {juce::Point<int>(width / 2, 0), {width / 2, height - 1}, {0, height / 2}, {width - 1, height / 2}})
        EXPECT_TRUE(near(image.getPixelAt(point.x, point.y), palette::outline, 6)) << point.toString();
}

TEST(TunesLookControls, TheFieldsInTheListsSayThatTheyAre)
{
    LibraryList list;
    EXPECT_TRUE((bool)list.renameField().getProperties()[TunesLook::inList]);
    CuePage cues;
    for (int pad = 0; pad < HotCues::pads; ++pad)
        EXPECT_TRUE((bool)cues.nameField(pad).getProperties()[TunesLook::inList]) << pad;
}

TEST(TunesLookControls, ADisabledFieldsTextIsFaint)
{
    juce::TextEditor field;
    dress(field, "0.000306");
    const auto working = brightest(paint(field), field.getLocalBounds().reduced(6));
    field.setEnabled(false);
    const auto image = paint(field);
    EXPECT_LT(brightest(image, field.getLocalBounds().reduced(6)), working * 0.6f);
    EXPECT_TRUE(near(image.getPixelAt(width - 10, height / 2), palette::well));
}

// ---- combo boxes -------------------------------------------------------------------------------------------------

TEST(TunesLookControls, AComboBoxIsAKey)
{
    Box box;
    expectFace(box.picture(), 10, keyface::State::idle, "idle");
    expectFace(box.picture(true), 10, keyface::State::pressed, "held");
    const auto whole = paint(box);
    EXPECT_GT(brightest(whole, {2, 6, 50, height - 12}), 0.7f) << "its text";
    EXPECT_GT(brightest(whole, {width - 24, 6, 14, height - 12}), 0.7f) << "its arrow";
}

TEST(TunesLookControls, ADisabledComboBoxIsFlatAndFaint)
{
    Box box;
    box.setEnabled(false);
    const auto image = paint(box);
    EXPECT_EQ(image.getPixelAt(100, 4), image.getPixelAt(100, height - 5));
    EXPECT_LT(brightest(image, box.getLocalBounds()), 0.65f);
}

TEST(TunesLookControls, TheMouseIsOnTheComboBoxNotOnItsText)
{
    Box box;
    box.setVisible(true);
    EXPECT_EQ(box.getComponentAt(width / 4, height / 2), &box) << "else it never lights under the mouse";
}

// ---- menus -------------------------------------------------------------------------------------------------------

TEST(TunesLookControls, AMenuRowWearsTheListsSelector)
{
    expectRowGround(paintRow({}), listrow::faceOf(false).ground, "idle");
    expectRowGround(paintRow({.highlighted = true}), listrow::faceOf(false, true).ground, "under the mouse");
    expectRowGround(paintRow({.ticked = true}), listrow::faceOf(true).ground, "ticked");
    expectRowGround(paintRow({.ticked = true, .highlighted = true}), listrow::faceOf(true, true).ground, "ticked, under the mouse");
    expectRowGround(paintRow({.highlighted = true, .enabled = false}), listrow::faceOf(false, true, false).ground, "disabled");
}

TEST(TunesLookControls, AMenuRowsInkSaysItsState)
{
    const Rectangle<int> all(width, height);
    EXPECT_GT(brightest(paintRow({.ticked = true}), all), 0.95f) << "white on the selected row";
    const auto idle = brightest(paintRow({}), all);
    EXPECT_GT(idle, 0.8f);
    EXPECT_LT(idle, 0.9f);
    EXPECT_LT(brightest(paintRow({.enabled = false}), all), 0.5f);
    const auto coloured = paintRow({.ink = palette::stem(1)});
    EXPECT_GT(count(coloured, all, [](Colour c) { return near(c, palette::stem(1), 40); }), 5) << "COLOUR's own inks stay";
}

TEST(TunesLookControls, AMenusRowsReachItsEdgesAndALinePartsItFromThePage)
{
    EXPECT_EQ(look().getPopupMenuBorderSizeWithOptions({}), 0);
    struct Ground : juce::Component
    {
        void paint(juce::Graphics& g) override { look().drawPopupMenuBackgroundWithOptions(g, getWidth(), getHeight(), {}); }
    } menu;
    menu.setSize(width, 90);
    EXPECT_EQ(paint(menu).getPixelAt(width / 2, 45), palette::well);
    look().preparePopupMenuWindow(menu);
    const auto image = paint(menu);
    for (const auto point : {juce::Point<int>(0, 45), {width - 1, 45}, {width / 2, 0}, {width / 2, 89}})
        EXPECT_EQ(image.getPixelAt(point.x, point.y), palette::outline) << point.toString();
    EXPECT_EQ(image.getPixelAt(1, 45), palette::well);
}

// ---- scrollbars --------------------------------------------------------------------------------------------------

TEST(TunesLookControls, AScrollbarIsAWellWithARaisedThumb)
{
    const auto image = paintScrollbar(false, false);
    EXPECT_EQ(image.getPixelAt(5, 180), palette::well);
    const auto face = keyface::faceOf(keyface::State::idle, {});
    EXPECT_TRUE(near(image.getPixelAt(5, 25), face.top)) << image.getPixelAt(5, 25).toString();
    EXPECT_TRUE(near(image.getPixelAt(5, 114), face.bottom)) << image.getPixelAt(5, 114).toString();
    EXPECT_EQ(paintScrollbar(false, false, 0).getPixelAt(5, 25), palette::well) << "no room, no thumb";
}

TEST(TunesLookControls, AScrollbarsThumbSaysHoverAndHeld)
{
    const auto top = [](const Image& image) { return image.getPixelAt(5, 25).getBrightness(); };
    const auto bottom = [](const Image& image) { return image.getPixelAt(5, 114).getBrightness(); };
    EXPECT_GT(top(paintScrollbar(true, false)), top(paintScrollbar(false, false)));
    const auto held = paintScrollbar(true, true);
    EXPECT_LT(top(held), bottom(held));
}

// ---- the table's header ------------------------------------------------------------------------------------------

TEST(TunesLookControls, ATablesHeaderIsARaisedStrip)
{
    Header header;
    const auto image = paint(header);
    expectFace(image, Header::column - 10, keyface::State::idle, "header");
    EXPECT_EQ(image.getPixelAt(Header::column - 1, height / 2), palette::seat) << "between two columns";
    EXPECT_GT(image.getPixelAt(0, height / 2).getBrightness(), palette::seat.getBrightness()) << "the strip starts at the edge";
    const auto letters = brightest(image, Header::at(0).reduced(3));
    EXPECT_GT(letters, 0.6f);
    EXPECT_LT(letters, 0.8f) << "quieter than the rows";
}

TEST(TunesLookControls, TheSortedColumnIsWhiteWithAnArrowAfterItsName)
{
    using Columns = juce::TableHeaderComponent;
    const auto up = paintColumn(false, false, Columns::sortedForwards), down = paintColumn(false, false, Columns::sortedBackwards);
    const auto isWhite = [](Colour c) { return c.getBrightness() > 0.9f; };
    const auto font = juce::Font(juce::FontOptions((float)height * 0.5f, juce::Font::bold));
    const auto nameEnd = 4 + juce::GlyphArrangement::getStringWidthInt(font, "Artist") + 2;
    const Rectangle<int> after(nameEnd, 0, Header::column - 2 - nameEnd, height);
    EXPECT_GT(count(up, {4, 0, nameEnd - 4, height}, isWhite), 10);
    const auto above = count(up, after.withBottom(height / 2), isWhite), below = count(up, after.withTop(height / 2), isWhite);
    EXPECT_GT(below, above) << "forwards: it points up";
    EXPECT_GT(count(down, after.withBottom(height / 2), isWhite), count(down, after.withTop(height / 2), isWhite));
    EXPECT_EQ(count(paintColumn(false, false), after, isWhite), 0) << "no arrow on the others";
}

TEST(TunesLookControls, AHeadersColumnIsPressedLikeAKey)
{
    expectFace(paintColumn(true, false), Header::column - 10, keyface::State::hover, "hover");
    expectFace(paintColumn(true, true), Header::column - 10, keyface::State::pressed, "held");
}

// ---- tooltips ----------------------------------------------------------------------------------------------------

TEST(TunesLookControls, ATooltipIsALightPlateWithReadableWords)
{
    const juce::String words("SYNC: follow the other deck");
    const auto area = look().getTooltipBounds(words, {10, 10}, {0, 0, 800, 600}).withZeroOrigin();
    const auto image = canvas(area.getWidth(), area.getHeight(), [&](auto& g) {
        look().drawTooltip(g, words, area.getWidth(), area.getHeight());
    });
    EXPECT_EQ(image.getPixelAt(3, area.getHeight() / 2), palette::key);
    EXPECT_EQ(image.getPixelAt(0, area.getHeight() / 2), palette::outline);
    EXPECT_GT(image.getPixelAt(area.getWidth() / 2, 1).getBrightness(), palette::key.getBrightness()) << "the light top edge";
    EXPECT_EQ(image.getPixelAt(0, 0), palette::seat);
    EXPECT_GT(brightest(image, area.reduced(4)), 0.7f) << "its words";
}

// ---- the owners --------------------------------------------------------------------------------------------------

// The look says how a field or a box looks; an owner's own ground or outline would paint over it.
TEST(PaintRules, NoOwnerColoursAFieldOrABox)
{
    const auto folder = juce::File(A3TUNES_FIXTURES_DIR).getParentDirectory().getSiblingFile("src/ui");
    const auto files = folder.findChildFiles(juce::File::findFiles, false, "*.cpp");
    ASSERT_GT(files.size(), 50) << folder.getFullPathName();
    for (const auto& file : files)
        if (!file.getFileName().startsWith("TunesLook"))
            for (const auto* id : {"setColour(juce::TextEditor::", "setColour(juce::ComboBox::backgroundColourId",
                                   "setColour(juce::ComboBox::textColourId"})
                EXPECT_FALSE(file.loadFileAsString().contains(id)) << file.getFileName() << ": " << id;
}

TEST(TunesLookControls, TheLibraryWearsThem)
{
    LibraryList list;
    list.setSize(1366, 420);
    const auto image = paint(list);
    auto* header = headerIn(list);
    ASSERT_NE(header, nullptr);
    const auto strip = list.getLocalArea(header, header->getLocalBounds());
    const auto x = strip.getX() + header->getColumnPosition(0).getRight() - 8;
    EXPECT_GT(image.getPixelAt(x, strip.getY() + 3).getBrightness(), image.getPixelAt(x, strip.getBottom() - 4).getBrightness());
    const auto field = list.getLocalArea(&list.searchBox(), list.searchBox().getLocalBounds());
    EXPECT_EQ(image.getPixelAt(field.getRight() - 10, field.getCentreY()), palette::well);
}

// Not a check: every control in every state as controls.png and three times enlarged, when A3TUNES_TEST_PICTURES
// names a folder. The menu is laid out here as JUCE's window does it; a real one needs the screen.
TEST(TunesLookControls, PicturesWhenAsked)
{
    const auto folder = juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_PICTURES", {});
    if (folder.isEmpty())
        GTEST_SKIP() << "A3TUNES_TEST_PICTURES is not set";
    struct Menu : juce::Component
    {
        std::vector<std::pair<juce::PopupMenu::Item, bool>> rows; // and whether the mouse is on it
        juce::PopupMenu::Options options;
        int row = 24;

        Menu()
        {
            const auto add = [&](const char* text, bool ticked, bool over, bool enabled = true, Colour ink = {}) {
                juce::PopupMenu::Item item(text);
                item.itemID = 1;
                item.isTicked = ticked;
                item.isEnabled = enabled;
                item.colour = ink;
                rows.emplace_back(item, over);
            };
            add("Length", false, false);
            add("Genre", false, true);
            add("Artist", true, false);
            add("BPM", true, true);
            add("Title", true, false, false);
            add("Colour", false, false, true, palette::stem(1));
            add("Colour", false, true, true, palette::stem(2));
            const auto border = look().getPopupMenuBorderSizeWithOptions(options);
            setSize(150, (int)rows.size() * row + 2 * border);
            look().preparePopupMenuWindow(*this);
        }
        void paint(juce::Graphics& g) override
        {
            const auto border = look().getPopupMenuBorderSizeWithOptions(options);
            look().drawPopupMenuBackgroundWithOptions(g, getWidth(), getHeight(), options);
            auto area = getLocalBounds().reduced(border);
            for (const auto& [item, over] : rows)
                look().drawPopupMenuItemWithOptions(g, area.removeFromTop(row), over, item, options);
        }
    } menu;
    juce::TextEditor empty, filled, disabled;
    dress(empty, {});
    dress(filled, "night");
    dress(disabled, "0.000306");
    disabled.setEnabled(false);
    Box box, disabledBox;
    disabledBox.setEnabled(false);
    Header header;
    header.setSortColumnId(2, true);
    const auto typing = canvas(width, height, [&](auto& g) {
        filled.paintEntireComponent(g, true);
        TunesLook::paintFieldState(g, filled.getLocalBounds().toFloat(), true, true, false);
    });
    const juce::String words("SYNC: follow the other deck's tempo and beat");
    const auto tip = look().getTooltipBounds(words, {10, 10}, {0, 0, 1920, 1080}).withZeroOrigin();
    const auto sheet = canvas(760, 250, [&](auto& g) {
        int y = 10;
        for (const auto& image : {paint(empty), paint(filled), typing, paint(disabled)})
            g.drawImageAt(image, 10, std::exchange(y, y + 44));
        y = 10;
        for (const auto& image : {paint(box), box.picture(true), paint(disabledBox)})
            g.drawImageAt(image, 190, std::exchange(y, y + 44));
        g.drawImageAt(paint(menu), 370, 10);
        int x = 540;
        for (const auto& image : {paintScrollbar(false, false), paintScrollbar(true, false), paintScrollbar(true, true),
                                  paintScrollbar(false, false, 100, 8)})
            g.drawImageAt(image, std::exchange(x, x + 20), 10);
        g.drawImageAt(paint(header).getClippedImage({0, 0, 130, height}), 625, 10);
        g.drawImageAt(paint(header).getClippedImage({Header::column, 0, 130, height}), 625, 54);
        g.drawImageAt(paintColumn(true, false), 625, 98);
        g.drawImageAt(paintColumn(true, true), 625, 142);
        g.drawImageAt(canvas(tip.getWidth(), tip.getHeight(), [&](auto& t) { look().drawTooltip(t, words, tip.getWidth(), tip.getHeight()); }),
                      10, 215);
    });
    const auto write = [&](const Image& image, const juce::String& name) {
        const auto file = juce::File(folder).getChildFile(name);
        file.deleteFile();
        juce::FileOutputStream stream(file);
        ASSERT_TRUE(stream.openedOk());
        EXPECT_TRUE(juce::PNGImageFormat().writeImageToStream(image, stream));
    };
    write(sheet, "controls.png");
    write(sheet.rescaled(sheet.getWidth() * 3, sheet.getHeight() * 3, juce::Graphics::lowResamplingQuality), "controls@3x.png");
}
