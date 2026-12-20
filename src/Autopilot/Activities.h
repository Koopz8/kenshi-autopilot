// Activities.h - what the autopilot is allowed to do, one switch each.
//
// The Activities panel shows a button per entry, so the player picks what
// they want to watch. Every behaviour module checks its switch.

#pragma once

namespace Activities
{
    enum Id
    {
        RETREAT,     // pull out of a losing fight (Brain)
        MEDIC,       // revive the downed, patch up the wounded (Brain)
        TRAVEL,      // pick towns and walk there (Journey)
        LOOT,        // strip enemy bodies after a fight (Loot)
        RECRUIT,     // hire recruitable people nearby (Recruit)
        TRADE,       // sell loot at the shop when resting in town (Trade)
        HUNT,        // pick fights the squad thinks it can win (Hunt)
        SQUADS,      // split a big squad into escorts that follow (Squads)
        SLAVING,     // carry off knocked-out enemies to sell or turn in (Captives)
        CAMERA,      // the camera follows whoever is doing something interesting (Director)
        CONQUEST,    // march on hostile towns the squad can beat and take them (Conquest)
        ESCAPE,      // if enslaved: get stronger, break free, rally other prisoners (Captivity)
        TRAINING,    // hit training dummies when there's nothing else on (Training)
        FATE,        // moods, whims, grudges and goal changes (Fate)
        COUNT
    };

    bool        On(Id a);
    void        Set(Id a, bool on);
    void        Toggle(Id a);
    const char* Name(Id a);       // button label, e.g. "Looting"
}
