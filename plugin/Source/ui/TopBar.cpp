// Shell — top bar. SPDX-License-Identifier: GPL-3.0-or-later
#include "TopBar.h"
#include "../PluginProcessor.h"
#include "BinaryData.h"

namespace shell
{
using namespace juce;
using namespace ixi::ui;

// ---------------------------------------------------------------- VuMeter (as Lauki)
static constexpr float VU_MIN = -48, VU_MAX = 6, VU_FLOOR = -90, VU_FALL = 22;
static constexpr double VU_HOLD_MS = 1500;

float VuMeter::xOf (float db) const
{
    const float left = 14, right = (float) getWidth() - 6;
    return left + (jlimit (VU_MIN, VU_MAX, db) - VU_MIN) / (VU_MAX - VU_MIN) * (right - left);
}

void VuMeter::update (float pl, float pr, double dt)
{
    const double now = Time::getMillisecondCounterHiRes();
    const float lv[2] = { pl > 0 ? 20.0f * std::log10 (pl) : VU_FLOOR, pr > 0 ? 20.0f * std::log10 (pr) : VU_FLOOR };
    for (int i = 0; i < 2; ++i)
    {
        auto& c = chans[i];
        const float v = std::max (VU_FLOOR, lv[i]);
        c.disp = v > c.disp ? v : std::max (VU_FLOOR, c.disp - VU_FALL * (float) dt);
        if (v >= c.hold) { c.hold = v; c.holdUntil = now + VU_HOLD_MS; }
        else if (now > c.holdUntil) c.hold = std::max (c.disp, c.hold - VU_FALL * (float) dt);
        if (v > c.max) c.max = v;
    }
    String key;
    for (auto& c : chans) key << roundToInt (xOf (c.disp)) << ":" << roundToInt (xOf (c.hold)) << (c.hold > 0 ? "!" : "") << "|";
    if (key != lastKey) { lastKey = key; repaint(); }
}

void VuMeter::resetMax()
{
    for (auto& c : chans) { c.max = -1000; c.hold = VU_FLOOR; }
    lastKey = {};
}

void VuMeter::paint (Graphics& g)
{
    const float left = 14, right = (float) getWidth() - 6, barH = 6;
    const float ys[2] = { 3, 13 };
    g.setFont (mono (7.5f));
    g.setColour (muted);
    g.drawText ("L", 2, (int) ys[0] - 2, 10, 10, Justification::centredLeft);
    g.drawText ("R", 2, (int) ys[1] - 2, 10, 10, Justification::centredLeft);
    ColourGradient grad (Colour (0xff15803d), xOf (-48), 0, Colour (0xffb91c1c), xOf (6), 0, false);
    const std::pair<float, uint32> stops[] = { { -18.f, 0xff22c55e }, { -9.f, 0xffa3e635 }, { -6.f, 0xfffacc15 }, { -3.f, 0xfffb923c }, { 0.f, 0xffef4444 } };
    for (auto& [db, col] : stops) grad.addColour ((xOf (db) - xOf (-48)) / (xOf (6) - xOf (-48)), Colour (col));
    for (int i = 0; i < 2; ++i)
    {
        const auto& c = chans[i];
        g.setColour (Colour (0xff171b22));
        g.fillRect (left, ys[i], right - left, barH);
        if (c.disp > VU_MIN)
        {
            g.setGradientFill (grad);
            g.fillRect (left, ys[i], std::max (0.0f, xOf (c.disp) - left), barH);
        }
        if (c.hold > VU_MIN)
        {
            g.setColour (c.hold > 0 ? Colour (0xfffecaca) : slate50);
            g.fillRect (xOf (c.hold) - 1, ys[i], 2.0f, barH);
        }
    }
    g.setColour (Colours::white.withAlpha (0.45f));
    g.fillRect ((float) roundToInt (xOf (0)), ys[0], 1.0f, ys[1] + barH - ys[0]);
    g.setColour (muted);
    for (float db : { -48.f, -24.f, -12.f, 0.f, 6.f })
    {
        const float x = jlimit (left + 5, right - 5, xOf (db));
        g.drawText (db > 0 ? "+" + String ((int) db) : String ((int) db), Rectangle<float> (x - 12, (float) getHeight() - 8, 24, 8), Justification::centred);
    }
}

// ---------------------------------------------------------------- TopBar
// Play / Stop icons (as Slicer)
static void playIcon (Graphics& g, Rectangle<float> r, Colour c)
{
    Path p;
    p.addTriangle (r.getX() + 2, r.getY() + 1, r.getX() + 2, r.getBottom() - 1, r.getRight() - 1, r.getCentreY());
    g.setColour (c); g.fillPath (p);
}

static void stopIcon (Graphics& g, Rectangle<float> r, Colour c)
{
    g.setColour (c); g.fillRect (r.reduced (2.0f));
}

TopBar::TopBar (ShellProcessor& p) : proc (p)
{
    site.setFont (sans (11.0f), false);
    site.setColour (HyperlinkButton::textColourId, muted);
    addAndMakeVisible (site);
    ixiLogo = ImageCache::getFromMemory (BinaryData::ixi_logo_png, BinaryData::ixi_logo_pngSize);
    playBtn.setTooltip ("Play / Stop (Space)");
    playBtn.setIcon (playIcon);
    playBtn.onClick = [this]
    {
        if (proc.engine.status.synced.load() != 0)
            proc.model.notifyToast ("Play follows the host's transport (Sync to host in SETTINGS & SESSIONS).");
        else proc.model.togglePlay();
        updatePlay();
    };
    addAndMakeVisible (playBtn);
    stateBadge.set ("120 BPM", Badge::Tone::neutral);
    addAndMakeVisible (stateBadge);
    addAndMakeVisible (vu);
    vu.setTooltip ("Master L/R meter in dBFS");
    for (auto* b : { &peakL, &peakR })
    {
        b->setTooltip ("Click to reset the peaks");
        b->onClick = [this] { vu.resetMax(); shownL = shownR = {}; updatePeakButtons(); };
        addAndMakeVisible (*b);
    }
    volLabel.setText ("Vol");
    addAndMakeVisible (volLabel);
    addAndMakeVisible (volValue);
    masterVol.setTooltip ("Master volume (-60 to +6 dB; double-click: 0 dB)");
    masterVol.setDoubleClickReturnValue (true, 0.0);
    addAndMakeVisible (masterVol);
    volAttach = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, "masterVolume", masterVol);
    masterVol.onValueChange = [this] { volValue.setText (formatDb ((float) masterVol.getValue())); };
    masterVol.onValueChange();

    recBtn.setTooltip ("Record the stereo master output to ~/Music/Shell/shell_YYYY_MM_DD_HH_MM_SS.wav (24-bit)");
    recBtn.onClick = [this] { toggleRecording(); };
    helpBtn.setTooltip ("Quick help (H or ?)");
    helpBtn.onClick = [this] { if (onHelp) onHelp(); };
    panelBtn.setTooltip ("Show or hide the right panel");
    panelBtn.onClick = [this] { if (onToggleInspector) onToggleInspector(); };
    fullBtn.setTooltip ("Only the field, without the top bar and the panel (V or F11). Esc comes back");
    fullBtn.onClick = [this] { if (onFullScreen) onFullScreen(); };
    for (auto* b : { &recBtn, &helpBtn, &panelBtn, &fullBtn }) addAndMakeVisible (*b);
    updatePeakButtons();
}

TopBar::~TopBar() { volAttach.reset(); }

void TopBar::setInspectorVisible (bool on) { panelBtn.setButtonText (on ? "Hide Panel" : "Show Panel"); }

void TopBar::toggleRecording()
{
    if (proc.isRecording())
    {
        if (proc.stopRecording() > 0) proc.model.notifyToast ("Recording saved to " + lastRecFile.getFullPathName());
        else proc.model.notifyToast ("Nothing was recorded.");
    }
    else
    {
        String err;
        if (! proc.startRecording (lastRecFile, err)) { proc.model.notifyToast ("Recording failed: " + err); return; }
        proc.model.notifyToast ("Recording to " + lastRecFile.getFileName());
    }
    tick();
}

void TopBar::updatePlay()
{
    const bool playing = proc.model.isPlaying();
    if (playing == shownPlaying) return;
    shownPlaying = playing;
    playBtn.setButtonText (playing ? "Stop" : "Play");
    playBtn.setStyle (playing ? StyledButton::stop() : StyledButton::play());
    playBtn.setIcon (playing ? stopIcon : playIcon);
}

void TopBar::updatePeakButtons()
{
    auto fmt = [] (float db) { return db <= -90 ? String::fromUTF8 ("-\xe2\x88\x9e") : String (db, 1); };
    const String l = "L " + fmt (vu.maxDb (0)), r = "R " + fmt (vu.maxDb (1));
    auto style = [] (float db) { auto s = StyledButton::normal(); if (db > 0) s.textColour = Colour (0xffdc2626); return s; };
    if (l != shownL) { shownL = l; peakL.setButtonText (l); peakL.setStyle (style (vu.maxDb (0))); }
    if (r != shownR) { shownR = r; peakR.setButtonText (r); peakR.setStyle (style (vu.maxDb (1))); }
}

void TopBar::tick()
{
    const double now = Time::getMillisecondCounterHiRes();
    const double dt = lastTick > 0 ? std::min (0.1, (now - lastTick) / 1000.0) : 0.066;
    lastTick = now;
    float l = 0, r = 0;
    proc.model.takePeaks (l, r);
    vu.update (l, r, dt);
    updatePeakButtons();

    // the sampler while it samples ("REC 3/8"), else the tempo (from the host when synced)
    const int slot = proc.model.recSlot();
    const bool synced = proc.engine.status.synced.load() != 0;
    if (proc.model.isSampling())
        stateBadge.set (slot >= 0 ? String::fromUTF8 ("\xe2\x97\x8f REC ") + String (slot + 1) + "/8" : String ("REC WAIT"), Badge::Tone::bad);
    else stateBadge.set (String (roundToInt (proc.model.bpmNow())) + (synced ? " BPM HOST" : " BPM"), Badge::Tone::neutral);
    stateBadge.setTooltip (proc.model.isSampling() ? "Sampling: the slot being recorded (R stops)"
                                                   : synced ? "Tempo from the host (Sync to host)" : "Tempo (drag the bpm on the field)");
    updatePlay();

    if (proc.isRecording())
    {
        recBlink = ! recBlink;
        const int secs = (int) proc.recordingSeconds();
        recBtn.setButtonText ("Stop Rec " + String (secs / 60).paddedLeft ('0', 2) + ":" + String (secs % 60).paddedLeft ('0', 2));
        recBtn.showDot = true;
        recBtn.dotVisible = recBlink;
        recBtn.setStyle (StyledButton::rec());
        wasRecording = true;
    }
    else if (wasRecording)
    {
        wasRecording = false;
        recBtn.setButtonText ("Rec WAV");
        recBtn.showDot = false;
        recBtn.setStyle (StyledButton::normal());
    }
}

void TopBar::paint (Graphics& g)
{
    g.fillAll (panel);
    g.setColour (line);
    g.fillRect (0, getHeight() - 1, getWidth(), 1);
    g.setColour (fg);
    g.setFont (sans (14.0f, true));
    g.drawText ("Shell", 14, 0, 44, getHeight(), Justification::centredLeft);
    g.setColour (muted);
    g.setFont (sans (11.0f));
    g.drawText ("v" + String (SHELL_VERSION), 58, 0, 50, getHeight(), Justification::centredLeft);
    if (ixiLogo.isValid() && ! logoArea.isEmpty())
        g.drawImage (ixiLogo, logoArea.toFloat(), RectanglePlacement::centred);
    g.setColour (Colours::white); g.fillRoundedRectangle (masterBox.toFloat(), 4.0f);
    g.setColour (line); g.drawRoundedRectangle (masterBox.toFloat().reduced (0.5f), 4.0f, 1.0f);
    if (! hintsArea.isEmpty())
    {
        g.setColour (muted);
        g.setFont (sans (11.0f));
        g.drawText (u8 ("Space Play \xc2\xb7 R Sample \xc2\xb7 Drag Move \xc2\xb7 M+drag Record path \xc2\xb7 Right click Menu \xc2\xb7 H Help"),
                    hintsArea, Justification::centredLeft, true);
    }
}

void TopBar::resized()
{
    // Full Screen only when the bar has room for it (guide §3): laid out with it, then without it if it does not fit
    for (const bool withFull : { true, false })
    {
        layout (withFull);
        if (! withFull || r0Left >= logoArea.getRight()) break;   // Play at least 8 px from the logo
    }
}

void TopBar::layout (bool withFull)
{
    fullBtn.setVisible (withFull);
    auto r = getLocalBounds().reduced (14, 0).withTrimmedBottom (1);
    const int h = 26, y = (getHeight() - h) / 2;
    auto place = [&] (Component& c, int w, int ch = 26) { c.setBounds (r.removeFromRight (w).withSizeKeepingCentre (w, ch)); r.removeFromRight (8); };
    if (withFull) place (fullBtn, 84);
    place (panelBtn, 92);
    place (helpBtn, 52);
    place (recBtn, 128);
    const int mw = 86 + 124 + 2 * 66 + 22 + 76 + 54 + 7 * 6;
    masterBox = r.removeFromRight (mw).withSizeKeepingCentre (mw, 32);
    r.removeFromRight (8);
    auto m = masterBox.reduced (6, 0);
    auto put = [&] (Component& c, int w, int ch) { c.setBounds (m.removeFromLeft (w).withSizeKeepingCentre (w, ch)); m.removeFromLeft (6); };
    put (stateBadge, 86, 16);
    put (vu, 124, 26);
    put (peakL, 66, 20);
    put (peakR, 66, 20);
    put (volLabel, 22, 20);
    put (masterVol, 76, 20);
    put (volValue, 54, 20);
    place (playBtn, 78);
    r0Left = r.getRight();   // Play's left edge - 8
    auto left = getLocalBounds().withTrimmedLeft (100);
    site.setBounds (left.removeFromLeft (110).withSizeKeepingCentre (110, h).withY (y));
    const int logoW = ixiLogo.isValid() ? roundToInt (20.0f * (float) ixiLogo.getWidth() / (float) ixiLogo.getHeight()) : 0;
    logoArea = left.removeFromLeft (logoW).withSizeKeepingCentre (logoW, 20);
    hintsArea = left.withRight (r.getRight()).withTrimmedLeft (12);
    if (hintsArea.getWidth() < 520) hintsArea = {};
}

} // namespace shell
