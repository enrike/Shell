// WireSampler — is it a click or a drag? What is still is dragged from 2 px on. What moves by itself has to be chased, so the pointer nearly always
// moves during a click on it (owner, 2026-12-30: "it nearly always ends up as a drag and it stops"): there a quick press is a click however far the
// pointer goes, and it is a drag once the button has been held for a moment and the pointer goes on moving.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace shell
{

class ClickOrDrag
{
public:
    static constexpr int HOLD_MS = 250;
    static constexpr float STILL_PX = 2.0f, MOVING_PX = 4.0f;

    void press (const juce::MouseEvent& e, bool itMoves)
    {
        from = e.position;
        at = e.eventTime;
        moves = itMoves;
        held = ! itMoves;
    }

    /** At each mouse drag, until it says yes. */
    bool isDrag (const juce::MouseEvent& e)
    {
        if (! held)
        {
            if ((e.eventTime - at).inMilliseconds() < HOLD_MS) return false;
            held = true;
            from = e.position;   // how far the pointer went during the click does not count
        }
        return e.position.getDistanceFrom (from) >= (moves ? MOVING_PX : STILL_PX);
    }

private:
    juce::Point<float> from;
    juce::Time at;
    bool moves = false, held = true;
};

} // namespace shell
