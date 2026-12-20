// Goals.h - one click to point the whole autopilot at something.
//
// A goal sets which activities are on, who the squad picks fights with, and
// the doctrine. The player can still flip anything afterwards; the goal then
// reads "Custom".

#pragma once

namespace Goals
{
    enum Goal { CUSTOM, GET_STRONG, GET_RICH, CONQUER, EXPLORE, COUNT };

    Goal        Current();
    void        Apply(Goal g);
    void        Cycle();                 // next goal, skipping Custom
    void        MarkCustom();            // the player changed something by hand
    const char* Name(Goal g);            // button text, e.g. "Goal: Get strong"
    const char* Blurb(Goal g);           // one line on what it does
    int         DoctrineOf(Goal g);        // the Doctrine::Preset it uses, or -1
}
