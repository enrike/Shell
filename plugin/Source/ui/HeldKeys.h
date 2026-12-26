// Shell — is a key physically down right now? (from SpinDrum) Generalises ixi/snippets/SpaceKey.h (Lauki) to any key with
// an X keysym: on Linux JUCE only knows the key events it received, so auto-repeat would look like new presses
// (Space would toggle Play on and off while held). There we ask the X server.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#if JUCE_LINUX || JUCE_BSD
 #include <dlfcn.h>
#endif

namespace shell
{

/** keysym: for ASCII digits and lower-case letters it is the character itself ('0'..'9', 'e'). */
inline bool isKeyReallyDown (int keysym)
{
   #if JUCE_LINUX || JUCE_BSD
    struct X
    {
        using OpenFn = void* (*) (const char*);
        using KeymapFn = int (*) (void*, char*);
        using KeycodeFn = unsigned char (*) (void*, unsigned long);
        void* display = nullptr;
        KeymapFn queryKeymap = nullptr;
        KeycodeFn toKeycode = nullptr;
        X()
        {
            void* lib = dlopen ("libX11.so.6", RTLD_LAZY | RTLD_NOLOAD);
            if (lib == nullptr) return;
            auto open = (OpenFn) dlsym (lib, "XOpenDisplay");
            toKeycode = (KeycodeFn) dlsym (lib, "XKeysymToKeycode");
            queryKeymap = (KeymapFn) dlsym (lib, "XQueryKeymap");
            if (open != nullptr && toKeycode != nullptr && queryKeymap != nullptr) display = open (nullptr);
        }
    };
    static X x;
    if (x.display != nullptr)
    {
        const int code = x.toKeycode (x.display, (unsigned long) keysym);
        if (code > 0)
        {
            char keys[32] = {};
            x.queryKeymap (x.display, keys);
            return (keys[code >> 3] & (1 << (code & 7))) != 0;
        }
    }
   #endif
    return juce::KeyPress::isKeyCurrentlyDown (keysym);
}

/** Esc, for isKeyReallyDown: its X keysym on Linux, JUCE's code elsewhere. */
#if JUCE_LINUX || JUCE_BSD
constexpr int kEscapeKeysym = 0xff1b;
inline bool escapeReallyDown() { return isKeyReallyDown (kEscapeKeysym); }
#else
inline bool escapeReallyDown() { return isKeyReallyDown (juce::KeyPress::escapeKey); }
#endif

/** The key held while dragging to record a movement (a shape on the field, a vertex in the SHAPE card): M.
    Not Alt: on Linux most window managers take Alt + drag to move the window (owner, 2026-12-21). */
constexpr int kRecordMovementKey = 'm';
inline bool recordMovementKeyDown() { return isKeyReallyDown (kRecordMovementKey); }

} // namespace shell
