/*
    ixi audio — maximise button for the standalone window (from Slicer). SPDX-License-Identifier: GPL-3.0-or-later

    JUCE's StandaloneFilterWindow only has minimise + close. This adds maximise and makes
    "restore" go back to the size the window had before (some window managers, e.g. KDE, did not).

    In the editor:
        ixi::MaximiseButton maximise;                        // member
        void parentHierarchyChanged() override { maximise.attach (*this, processor.wrapperType); }
        // in a timer callback (any rate, e.g. the UI timer):
        maximise.remember (*this);

    Why asynchronous: parentHierarchyChanged runs while the window is still being built; changing
    the title bar then makes it lay itself out at its provisional size, which squeezes the editor
    down to its minimum size.
*/
#pragma once

#include <JuceHeader.h>

namespace ixi
{
class MaximiseButton
{
public:
    void attach (juce::Component& editor, juce::AudioProcessor::WrapperType wrapperType)
    {
        if (wrapperType != juce::AudioProcessor::wrapperType_Standalone || requested)
            return;   // plugin hosts own their windows
        if (editor.findParentComponentOfClass<juce::DocumentWindow>() == nullptr)
            return;
        requested = true;
        juce::MessageManager::callAsync ([this, safe = juce::Component::SafePointer<juce::Component> (&editor)]
        {
            if (safe == nullptr) return;
            auto* window = safe->findParentComponentOfClass<juce::DocumentWindow>();
            if (window == nullptr) return;
            if (window->getMaximiseButton() == nullptr)
                window->setTitleBarButtonsRequired (juce::DocumentWindow::allButtons, false);

            // Restore from our own record instead of the window's full-screen flag, which some window
            // managers / JUCE versions reset. onClick runs after JUCE's maximiseButtonPressed.
            if (auto* button = window->getMaximiseButton())
                button->onClick = [this, safe]
                {
                    if (safe == nullptr) return;
                    safe->grabKeyboardFocus();   // the click left it on the title bar: the shortcuts would not work
                    auto* win = safe->findParentComponentOfClass<juce::DocumentWindow>();
                    if (win == nullptr) return;
                    if (! maximised) { maximised = true; return; }
                    maximised = false;
                    win->setFullScreen (false);
                    if (! restoreBounds.isEmpty()) win->setBounds (restoreBounds);
                };
        });
    }

    /** Call regularly: records the window size while it is not maximised nor in full screen (FullScreen.h). */
    void remember (juce::Component& editor)
    {
        if (! requested || maximised || juce::Desktop::getInstance().getKioskModeComponent() != nullptr) return;
        if (auto* window = editor.findParentComponentOfClass<juce::DocumentWindow>())
            if (! window->isFullScreen())
                restoreBounds = window->getBounds();
    }

private:
    bool requested = false, maximised = false;
    juce::Rectangle<int> restoreBounds;
};
} // namespace ixi
