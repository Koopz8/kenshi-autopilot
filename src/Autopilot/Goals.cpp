// Goals.cpp - see Goals.h.

#include "Goals.h"
#include "Activities.h"
#include "Hunt.h"
#include "Doctrine.h"
#include "Chronicle.h"

namespace Brain { void Narrate(const std::string& line); }

namespace Goals
{
namespace
{
    Goal g_goal = CUSTOM;

    struct Plan
    {
        bool travel, loot, recruit, trade, hunt, squads, slaving, conquest, training;
        Hunt::Targets targets;
        int preset;
    };

    // Retreat, medic, follow camera and escape stay on for every goal.
    const Plan kPlans[COUNT] =
    {
        //  travel loot  recr  trade hunt  squad slave conq  train  targets            doctrine
        { false, false, false, false, false, false, false, false, false, Hunt::T_ANY,      -1 },                         // custom
        { true,  true,  true,  true,  true,  true,  true,  false, true,  Hunt::T_FAIR,     ::Doctrine::PRESET_BALANCED },  // get strong
        { true,  true,  true,  true,  true,  true,  true,  false, false, Hunt::T_BOUNTIES, ::Doctrine::PRESET_MERCHANT },  // get rich
        { true,  true,  true,  true,  true,  true,  true,  true,  true,  Hunt::T_PATROLS,  ::Doctrine::PRESET_RECKLESS },  // conquer
        { true,  true,  true,  true,  false, true,  false, false, false, Hunt::T_ANY,      ::Doctrine::PRESET_SCAVENGER }, // explore
    };
}

Goal Current() { return g_goal; }
void MarkCustom() { g_goal = CUSTOM; }
int  DoctrineOf(Goal g) { return (g > CUSTOM && g < COUNT) ? kPlans[g].preset : -1; }

const char* Name(Goal g)
{
    switch (g)
    {
    case GET_STRONG: return "Goal: Get strong";
    case GET_RICH:   return "Goal: Get rich";
    case CONQUER:    return "Goal: Conquer";
    case EXPLORE:    return "Goal: Explore";
    default:         return "Goal: Custom";
    }
}

const char* Blurb(Goal g)
{
    switch (g)
    {
    case GET_STRONG: return "fair fights and training dummies";
    case GET_RICH:   return "loot, trade, sell captives and hunt bounties";
    case CONQUER:    return "fight patrols and take towns";
    case EXPLORE:    return "travel, loot and trade, no picked fights";
    default:         return "your own mix";
    }
}

void Apply(Goal g)
{
    if (g <= CUSTOM || g >= COUNT) { g_goal = CUSTOM; return; }
    const Plan& p = kPlans[g];
    Activities::Set(Activities::TRAVEL,   p.travel);
    Activities::Set(Activities::LOOT,     p.loot);
    Activities::Set(Activities::RECRUIT,  p.recruit);
    Activities::Set(Activities::TRADE,    p.trade);
    Activities::Set(Activities::HUNT,     p.hunt);
    Activities::Set(Activities::SQUADS,   p.squads);
    Activities::Set(Activities::SLAVING,  p.slaving);
    Activities::Set(Activities::CONQUEST, p.conquest);
    Activities::Set(Activities::TRAINING, p.training);
    Activities::Set(Activities::RETREAT, true);
    Activities::Set(Activities::MEDIC,   true);
    Activities::Set(Activities::ESCAPE,  true);
    Hunt::SetMode(p.targets);
    g_goal = g;
    Brain::Narrate(std::string("New goal: ") + (Name(g) + 6) + " (" + Blurb(g) + ")");
    Chronicle::Record(Chronicle::OTHER, std::string("The squad set out to ") + (Name(g) + 6));
}

void Cycle()
{
    Goal next = (Goal)((g_goal + 1) % COUNT);
    if (next == CUSTOM) next = GET_STRONG;
    Apply(next);
}
}
