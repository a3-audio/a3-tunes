// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The window's one SHIFT key: the latch's lit state.
#include "ui/ShiftKey.h"
#include "MessagePump.h"

#include <gtest/gtest.h>

TEST(ShiftKey, ATapArmsTheLatchAndTheKeyShowsIt)
{
    ShiftKey key;
    key.setSize(68, 38);
    EXPECT_EQ(key.getButtonText(), "SHIFT");
    key.triggerClick(); // a click is posted: the message loop delivers it
    uitest::pumpFor(20);
    EXPECT_TRUE(key.state().latched());
    EXPECT_TRUE(key.getToggleState()) << "lit while armed";
    EXPECT_TRUE(key.state().take(false));
    EXPECT_FALSE(key.getToggleState()) << "the press used it up: unlit";
    key.triggerClick();
    key.triggerClick();
    uitest::pumpFor(20);
    EXPECT_FALSE(key.state().latched()) << "a second tap clears it";
    EXPECT_FALSE(key.getToggleState());
}
