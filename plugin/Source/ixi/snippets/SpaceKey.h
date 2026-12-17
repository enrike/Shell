// ixi template (from Lauki) — is a key physically down right now? (Space here)
// On Linux JUCE only remembers the key events it received, so a lost key-up (seen with touchpads on KDE)
// left Space "held" (move mode stuck on). There we ask the X server itself; libX11 is already loaded by JUCE,
// so dlopen with RTLD_NOLOAD adds no link dependency. Elsewhere it falls back to JUCE.
// Usage: poll it from the editor timer while you think Space is held, and from keyStateChanged():
//   if (spaceDown && ! KeyPress::isKeyCurrentlyDown (KeyPress::spaceKey) && ! ixi::isSpaceReallyDown()) releaseSpace();
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#if JUCE_LINUX || JUCE_BSD
 #include <dlfcn.h>
#endif

namespace ixi
{

inline bool isSpaceReallyDown()
{
   #if JUCE_LINUX || JUCE_BSD
    struct X
    {
        using OpenFn = void* (*) (const char*);
        using KeymapFn = int (*) (void*, char*);
        using KeycodeFn = unsigned char (*) (void*, unsigned long);
        void* display = nullptr;
        KeymapFn queryKeymap = nullptr;
        int keycode = 0;
        X()
        {
            void* lib = dlopen ("libX11.so.6", RTLD_LAZY | RTLD_NOLOAD);
            if (lib == nullptr) return;
            auto open = (OpenFn) dlsym (lib, "XOpenDisplay");
            auto toKeycode = (KeycodeFn) dlsym (lib, "XKeysymToKeycode");
            queryKeymap = (KeymapFn) dlsym (lib, "XQueryKeymap");
            if (open == nullptr || toKeycode == nullptr || queryKeymap == nullptr) return;
            display = open (nullptr);
            if (display != nullptr) keycode = toKeycode (display, 0x20 /* XK_space */);
        }
    };
    static X x;
    if (x.display != nullptr && x.keycode > 0)
    {
        char keys[32] = {};
        x.queryKeymap (x.display, keys);
        return (keys[x.keycode >> 3] & (1 << (x.keycode & 7))) != 0;
    }
   #endif
    return juce::KeyPress::isKeyCurrentlyDown (juce::KeyPress::spaceKey);
}

} // namespace ixi
