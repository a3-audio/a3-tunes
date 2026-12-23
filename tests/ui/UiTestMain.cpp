// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The GUI runner's main: components need JUCE's GUI side (message manager, fonts, desktop)
// alive for the whole run, so it is set up once here instead of per test.
#include "ui/TunesLook.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <gtest/gtest.h>

namespace
{
// A window on the desktop (the layout editor's) on an X server without a window manager (a bare
// `xvfb-run -a`): JUCE 9.0.3 looks atoms such as WM_PROTOCOLS and _NET_FRAME_EXTENTS up without
// creating them and then sets or reads a property named by atom 0. The server answers BadAtom. In the
// application JUCE's own X error handler swallows every error, but JUCE installs it only in a
// standalone app (JUCEApplicationBase::isStandaloneApp), and this runner is none: Xlib's default
// handler would end the process. Here only that error is ignored, BadAtom (5) on ChangeProperty (18)
// or GetProperty (20); any other X error still goes to Xlib's default handler.
struct XErrorEvent
{
    int type;
    void* display;
    unsigned long resourceId;
    unsigned long serial;
    unsigned char errorCode, requestCode, minorCode;
};
using XErrorHandler = int (*)(void*, XErrorEvent*);
XErrorHandler xlibDefault = nullptr;

int ignoreUnknownAtoms(void* display, XErrorEvent* event)
{
    constexpr unsigned char badAtom = 5, changeProperty = 18, getProperty = 20;
    if (event->errorCode == badAtom && (event->requestCode == changeProperty || event->requestCode == getProperty))
        return 0;
    return xlibDefault != nullptr ? xlibDefault(display, event) : 0;
}

void ignoreUnknownAtomsOnABareXServer()
{
    static juce::DynamicLibrary x11; // the libX11 JUCE loads too: one process-wide handler
    if (!x11.open("libX11.so.6"))
        return;
    using SetErrorHandler = XErrorHandler (*)(XErrorHandler);
    if (const auto setErrorHandler = (SetErrorHandler)x11.getFunction("XSetErrorHandler"))
        xlibDefault = setErrorHandler(ignoreUnknownAtoms); // Xlib hands back its default handler
}
} // namespace

int main(int argc, char** argv)
{
    testing::InitGoogleTest(&argc, argv);
    ignoreUnknownAtomsOnABareXServer();
    juce::ScopedJuceInitialiser_GUI gui;
    TunesLookAsDefault look; // as the app: a component in a test wears what the user sees
    return RUN_ALL_TESTS();
}
