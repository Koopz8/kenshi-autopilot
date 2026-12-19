// Journey.h - the squad goes places (roadmap v1: "walk to a town, don't die").
//
// When nothing urgent is happening, the squad picks a town and travels there.
// Doctrine decides where: Curiosity pulls it toward places it hasn't seen and
// further away, Caution toward known, nearby, safe ones, Improvisation how
// much it rolls the dice instead of taking the top pick. Hostile towns are
// skipped. The brain's reflexes (Brain.h) always win: while the squad is
// fighting, running or treating someone, the journey waits, then resumes.

#pragma once

#include "Doctrine.h"
#include <string>

class ActivePlatoon;

namespace Journey
{
    void SetEnabled(bool on);
    bool Enabled();

    // Call from the tactical clock after Brain::Tick.
    void Tick(ActivePlatoon* squad, bool brainBusy);

    // For the panel: "Heading to Squin, 1,240 away" or "Resting in Squin".
    std::string Status();

    // A pure scoring function, so the self-test can check doctrine moves the
    // choice the way it should.
    struct Candidate
    {
        float distance;
        bool  discovered;
        bool  isTown;        // a real town, not an outpost or village
    };
    float Score(const Candidate& c, const Doctrine::Traits& t);

    // The town the squad is resting in right now, or NULL.
    void* RestingIn();
    bool  Travelling();                // on the road to a destination
    // Keep resting a while longer (trading, recruiting).
    void  ExtendRest(unsigned ms);

    // For the self-test.
    void*       Destination();
    std::string DestinationName();
    float       DistanceToDestination(ActivePlatoon* squad);
    void        ForceNewDestination();
    int         UnitTests(std::string& report);   // returns failures
}
