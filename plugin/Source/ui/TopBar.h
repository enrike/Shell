// WireSampler — top bar (template from Lauki): title, version, logo (the link to the site), hints, Play / Stop (as Slicer), master box
// (tempo / sampling badge, L/R meters, Vol), Rec WAV, Help, the panel and full screen icons. SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <JuceHeader.h>
#include "../ixi/look/IxiUiKit.h"

class ShellProcessor;

namespace shell
{

class VuMeter : public juce::Component, public juce::SettableTooltipClient
{
public:
    void update (float peakL, float peakR, double dtSec);   // linear peaks since the last read
    void resetMax();
    float maxDb (int ch) const { return chans[ch].max; }
    void paint (juce::Graphics&) override;
private:
    struct Ch { float disp = -90, hold = -90, max = -1000; double holdUntil = 0; };
    Ch chans[2];
    juce::String lastKey;
    float xOf (float db) const;
};

class TopBar : public juce::Component
{
public:
    explicit TopBar (ShellProcessor&);
    ~TopBar() override;
    void tick();                       // ~15 Hz from the editor
    void setInspectorVisible (bool on);
    std::function<void()> onHelp, onToggleInspector, onFullScreen;
    // for the tests
    bool fullScreenButtonShown() const { return fullBtn.isVisible(); }
    bool buttonsFit() const { return r0Left >= logo.getRight(); }
    bool isVersionShown() const { return showVersion; }
    int numbersShown() const { return (int) peakL.isVisible() + (int) volValue.isVisible() + (int) stateBadge.isVisible(); }

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void toggleRecording();
    void updatePeakButtons();
    void updatePlay();
    void layout (int without);   // how many of the numbers are left out
    bool showVersion = true;
    int r0Left = 0;   // where the right-hand group starts (layout)

    ShellProcessor& proc;
    ixi::ui::LogoLink logo;
    ixi::ui::Badge stateBadge;
    VuMeter vu;
    ixi::ui::StyledButton playBtn { "Play", ixi::ui::StyledButton::play() };
    bool shownPlaying = false;
    ixi::ui::StyledButton peakL { {}, ixi::ui::StyledButton::normal(), 10.0f, true },
                          peakR { {}, ixi::ui::StyledButton::normal(), 10.0f, true },
                          recBtn { "Rec WAV", ixi::ui::StyledButton::normal(), 12.0f },
                          helpBtn { "Help", ixi::ui::StyledButton::normal(), 12.0f },
                          panelBtn { {}, ixi::ui::StyledButton::normal(), 12.0f },
                          fullBtn { {}, ixi::ui::StyledButton::normal(), 12.0f };   // guide §3: the last two, icons without text
    ixi::ui::TextItem volLabel { ixi::ui::sans (10.0f), ixi::ui::slate700 },
                      volValue { ixi::ui::mono (10.0f), ixi::ui::slate700, juce::Justification::centredRight };
    juce::Slider masterVol { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> volAttach;
    juce::File lastRecFile;
    double lastTick = 0;
    bool recBlink = false, wasRecording = false;
    juce::Rectangle<int> masterBox, hintsArea;
    juce::String shownL, shownR;
};

} // namespace shell
