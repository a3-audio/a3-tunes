// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The tag editor (mockup tunes-tag-editor-2026-12-17): its hold key, its keyboard, the editor itself.
#include "UiTestImages.h"
#include "ui/HoldKey.h"
#include "ui/OnScreenKeyboard.h"
#include "ui/Palette.h"

#include <gtest/gtest.h>

namespace
{
struct Held
{
    HoldKey key{"HOLD TO DELETE"};
    double now = 0.0;
    int fired = 0;

    explicit Held(int holdMs)
    {
        key.setSize(400, 80);
        key.setHoldMs(holdMs);
        key.clock = [this] { return now; };
        key.onFire = [this] { ++fired; };
    }
};
} // namespace

TEST(HoldKey, FiresOnceWhenHeldThrough)
{
    Held h(1000);
    h.key.setState(juce::Button::buttonDown);
    h.now = 500.0;
    h.key.tick();
    EXPECT_EQ(h.fired, 0);
    EXPECT_NEAR(h.key.progress(), 0.5f, 0.01f);
    h.now = 1000.0;
    h.key.tick();
    EXPECT_EQ(h.fired, 1);
    h.now = 1500.0;
    h.key.tick();
    EXPECT_EQ(h.fired, 1) << "once a press";
    h.key.setState(juce::Button::buttonNormal);
    EXPECT_EQ(h.key.progress(), 0.0f);
    EXPECT_EQ(h.fired, 1) << "letting go does not fire again";
}

TEST(HoldKey, LettingGoEarlyDoesNothing)
{
    Held h(1000);
    h.key.setState(juce::Button::buttonDown);
    h.now = 900.0;
    h.key.tick();
    h.key.setState(juce::Button::buttonNormal);
    h.now = 2000.0;
    h.key.tick();
    EXPECT_EQ(h.fired, 0);
    EXPECT_EQ(h.key.progress(), 0.0f);
}

TEST(HoldKey, WithoutAHoldATapFires)
{
    Held h(0);
    h.key.triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil(30);
    EXPECT_EQ(h.fired, 1);
}

TEST(HoldKey, PaintsItsProgress)
{
    Held h(1000);
    h.key.setState(juce::Button::buttonDown);
    h.now = 500.0;
    h.key.tick();
    const auto image = h.key.createComponentSnapshot(h.key.getLocalBounds());
    const auto left = image.getPixelAt(20, 10), right = image.getPixelAt(380, 10);
    EXPECT_NE(left.getARGB(), right.getARGB()) << "the held half is filled";
}

TEST(OnScreenKeyboard, RowsAreTheMockups)
{
    const auto letters = keyboard::rows(false);
    ASSERT_EQ(letters.size(), 5u);
    EXPECT_EQ(letters[0].joinIntoString(""), "1234567890");
    EXPECT_EQ(letters[1].joinIntoString(""), "QWERTYUIOP");
    EXPECT_EQ(letters[2].joinIntoString(""), "ASDFGHJKL");
    EXPECT_EQ(letters[3][0], keyboard::shift);
    EXPECT_EQ(letters[3][letters[3].size() - 1], keyboard::del);
    EXPECT_EQ(letters[4], (juce::StringArray{keyboard::symbols, "-", keyboard::space, "&", keyboard::cancel, keyboard::ok}));
    for (const auto& row : keyboard::rows(true))
        EXPECT_FALSE(row.contains(",")) << "a tag holds no comma";
    EXPECT_GT(keyboard::widthOf(keyboard::space), keyboard::widthOf("Q"));
}

TEST(OnScreenKeyboard, TypesIntoTheField)
{
    juce::TextEditor field;
    OnScreenKeyboard keys;
    keys.setSize(1800, 400);
    keys.setTarget(&field);
    keys.press("V");
    keys.press("O");
    keys.press("C");
    EXPECT_EQ(field.getText(), "Voc") << "a name starts with a capital, then lower case";
    keys.press(keyboard::shift);
    EXPECT_TRUE(keys.shiftLit());
    keys.press("A");
    keys.press("L");
    EXPECT_EQ(field.getText(), "VocAl") << "SHIFT is for one letter";
    EXPECT_FALSE(keys.shiftLit());
    keys.press(keyboard::del);
    keys.press(keyboard::space);
    keys.press("-");
    EXPECT_EQ(field.getText(), "VocA -");
}

TEST(OnScreenKeyboard, OkAndCancelAskTheOwner)
{
    juce::TextEditor field;
    OnScreenKeyboard keys;
    keys.setSize(1800, 400);
    keys.setTarget(&field);
    int ok = 0, cancel = 0;
    keys.onOk = [&] { ++ok; };
    keys.onCancel = [&] { ++cancel; };
    keys.press(keyboard::ok);
    keys.press(keyboard::cancel);
    EXPECT_EQ(ok, 1);
    EXPECT_EQ(cancel, 1);
    ASSERT_NE(keys.key("Q"), nullptr);
    keys.press(keyboard::symbols);
    EXPECT_TRUE(keys.symbolLayer());
    EXPECT_EQ(keys.key("Q"), nullptr);
    EXPECT_NE(keys.key(keyboard::letters), nullptr);
}
