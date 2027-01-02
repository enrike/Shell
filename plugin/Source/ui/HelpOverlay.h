// WireSampler — quick help (H / ?), plain text with upper-case section titles, as Lauki.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <JuceHeader.h>
#include "../ixi/look/IxiUiKit.h"

namespace shell
{

extern const char* const HELP_TEXT;

class HelpOverlay : public juce::Component
{
public:
    HelpOverlay();
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent& e) override { if (! panelArea.contains (e.getPosition())) setVisible (false); }
private:
    juce::Rectangle<int> panelArea;
    juce::TextEditor body;
    ixi::ui::StyledButton closeBtn { "Close", ixi::ui::StyledButton::dark(), 12.0f };
};

} // namespace shell
