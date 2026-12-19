// Squads.h - which squad the autopilot drives, and the squads it spins off.
//
// The autopilot drives one squad: the one you have selected. When that squad
// grows past MaxLead() members, the newest arrivals split off into an escort
// squad that follows it around. Escorts the autopilot made are remembered and
// steered every tick.

#pragma once

class ActivePlatoon;

namespace Squads
{
    ActivePlatoon* Lead();                 // the selected player squad
    bool IsEscort(ActivePlatoon* p);
    int  MaxLead();

    void Tick(ActivePlatoon* lead, bool busy);          // splits when too big
    void Follow(ActivePlatoon* escort, ActivePlatoon* lead);

    // For the self-test: split the newest `count` members into a new escort.
    ActivePlatoon* Split(ActivePlatoon* lead, int count);
}
